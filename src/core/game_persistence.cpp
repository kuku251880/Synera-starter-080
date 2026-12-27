#include "game.h"
#include "savegame.h"
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <stdexcept>

namespace {
std::runtime_error makeRuntimeError(const QString& message)
{
    return std::runtime_error(message.toUtf8().constData());
}
} // namespace

QString Game::saveFileName(int slot) const
{
    return QStringLiteral("savegame_%1.json").arg(qBound(1, slot, 3));
}

QString Game::legacySaveFileName(int slot) const
{
    return QStringLiteral("savegame_%1.txt").arg(qBound(1, slot, 3));
}

bool Game::hasSaveSlot(int slot) const
{
    return QFile::exists(saveFileName(slot)) || QFile::exists(legacySaveFileName(slot));
}

QString Game::saveSlotTimeText(int slot) const
{
    QFileInfo info(saveFileName(slot));
    if (!info.exists()) {
        info.setFile(legacySaveFileName(slot));
    }
    if (!info.exists()) {
        return QStringLiteral("未保存");
    }

    return info.lastModified().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
}

void Game::saveGame()
{
    saveGame(1);
}

void Game::saveGame(int slot)
{
    try {
        const int normalizedSlot = qBound(1, slot, 3);
        QSaveFile file(saveFileName(normalizedSlot));
        if (!file.open(QIODevice::WriteOnly)) {
            throw makeRuntimeError(QStringLiteral("无法打开存档文件。"));
        }

        QJsonObject root;
        root.insert(QStringLiteral("format"), QStringLiteral("SyneraSave"));
        root.insert(QStringLiteral("version"), SaveGame::CurrentVersion);
        root.insert(QStringLiteral("savedAt"), QDateTime::currentDateTime().toString(Qt::ISODate));

        QJsonObject playerObject;
        playerObject.insert(QStringLiteral("hp"), m_player.hp());
        playerObject.insert(QStringLiteral("gold"), m_player.gold());
        playerObject.insert(QStringLiteral("level"), m_player.level());
        playerObject.insert(QStringLiteral("populationLimit"), m_player.populationLimit());
        playerObject.insert(QStringLiteral("currentRound"), m_player.currentRound());
        playerObject.insert(QStringLiteral("winStreak"), m_player.winStreak());
        playerObject.insert(QStringLiteral("lossStreak"), m_player.lossStreak());
        root.insert(QStringLiteral("player"), playerObject);

        root.insert(QStringLiteral("shop"), QJsonArray::fromStringList(m_shopSlots));

        QJsonArray equipmentArray;
        for (const Equipment& equipment : m_equipmentPool) {
            equipmentArray.append(equipment.name());
        }
        root.insert(QStringLiteral("equipment"), equipmentArray);
        root.insert(QStringLiteral("achievements"), QJsonArray::fromStringList(m_achievements));

        // 读档从布阵阶段恢复。倒计时、战斗和结算期间，棋盘上可能有移动或已阵亡的单位。
        const bool useFormation = !m_preCombatPositions.isEmpty();
        QJsonArray unitArray;
        for (Unit* unit : m_units) {
            if (!unit || unit->owner() == UnitOwner::EnemyCtrl) {
                continue;
            }

            QJsonObject unitObject;
            unitObject.insert(QStringLiteral("name"), unit->name());
            unitObject.insert(QStringLiteral("starLevel"), unit->starLevel());

            // Compute equipment-free base stats so that equipment can be
            // cleanly re-applied on load.  Subtracts total equipment bonuses
            // from the stored base values.
            int cleanMaxHp = unit->baseMaxHp();
            int cleanAtk = unit->baseAtk();
            int cleanRange = unit->baseRange();
            int cleanMaxMana = unit->baseMaxMana();
            int cleanAttackInterval = unit->attackInterval();
            int cleanHp = useFormation ? unit->baseMaxHp() : unit->hp();
            for (const QString& eqName : unit->equipmentNames()) {
                Equipment eq = Equipment::fromName(eqName);
                cleanMaxHp -= eq.maxHpBonus();
                cleanAtk -= eq.atkBonus();
                cleanMaxMana -= eq.maxManaBonus();
                cleanAttackInterval -= eq.attackIntervalBonus();
                cleanHp -= eq.hpBonus();
            }

            unitObject.insert(QStringLiteral("hp"), qMin(qMax(0, cleanHp), qMax(1, cleanMaxHp)));
            unitObject.insert(QStringLiteral("maxHp"), qMax(1, cleanMaxHp));
            unitObject.insert(QStringLiteral("atk"), cleanAtk);
            unitObject.insert(QStringLiteral("range"), cleanRange);
            unitObject.insert(QStringLiteral("maxMana"), cleanMaxMana);
            unitObject.insert(QStringLiteral("mana"), useFormation ? 0 : qMin(unit->mana(), qMax(20, cleanMaxMana)));
            unitObject.insert(QStringLiteral("attackInterval"), qMax(2, cleanAttackInterval));
            unitObject.insert(QStringLiteral("skillType"), SaveGame::skillKey(unit->skillType()));
            unitObject.insert(QStringLiteral("traits"), QJsonArray::fromStringList(unit->traits()));
            unitObject.insert(QStringLiteral("equipmentNames"), QJsonArray::fromStringList(unit->equipmentNames()));

            QJsonObject locationObject;
            const QPoint pos = useFormation ? m_preCombatPositions.value(unit->id(), QPoint(-1, -1)) : unit->position();
            if (!useFormation && unitAtGrid(pos) != unit) {
                throw makeRuntimeError(QStringLiteral("棋子站位与棋盘不一致。"));
            }
            if (isBoardPosition(pos) && m_board.isPlayerHalf(pos)) {
                locationObject.insert(QStringLiteral("type"), QStringLiteral("board"));
                locationObject.insert(QStringLiteral("x"), pos.x());
                locationObject.insert(QStringLiteral("y"), pos.y());
            } else if (isBenchPosition(pos)) {
                locationObject.insert(QStringLiteral("type"), QStringLiteral("bench"));
                locationObject.insert(QStringLiteral("slot"), pos.x());
            } else {
                throw makeRuntimeError(QStringLiteral("找不到棋子的原始站位。"));
            }
            unitObject.insert(QStringLiteral("location"), locationObject);

            unitArray.append(unitObject);
        }
        root.insert(QStringLiteral("units"), unitArray);

        const QByteArray saveData = QJsonDocument(root).toJson(QJsonDocument::Indented);
        if (file.write(saveData) != saveData.size() || !file.commit()) {
            throw makeRuntimeError(QStringLiteral("写入存档文件失败：%1").arg(file.errorString()));
        }

        m_lastResult = QStringLiteral("已保存到存档 %1。").arg(normalizedSlot);
        addLog(QStringLiteral("保存游戏到存档 %1。").arg(normalizedSlot));
        updateInfoPanel();
    } catch (const std::exception& error) {
        m_lastResult = QStringLiteral("保存失败：%1").arg(QString::fromUtf8(error.what()));
        updateInfoPanel();
    } catch (...) {
        m_lastResult = QStringLiteral("保存失败：未知错误。");
        updateInfoPanel();
    }
}

void Game::loadGame()
{
    loadGame(1);
}

void Game::loadGame(int slot)
{
    try {
        const int normalizedSlot = qBound(1, slot, 3);
        const QString jsonPath = saveFileName(normalizedSlot);
        const bool legacy = !QFile::exists(jsonPath);
        const QString selectedPath = legacy ? legacySaveFileName(normalizedSlot) : jsonPath;
        QFile file(selectedPath);
        if (!file.open(QIODevice::ReadOnly)) {
            throw makeRuntimeError(QStringLiteral("没有找到存档 %1。").arg(normalizedSlot));
        }

        const QByteArray saveData = file.readAll();
        if (file.error() != QFileDevice::NoError) {
            throw makeRuntimeError(QStringLiteral("读取存档文件失败：%1").arg(file.errorString()));
        }

        // 此前均为只读操作。解析失败时原对局、棋子视图和计时器仍然有效。
        auto loaded = SaveGame::decode(saveData, legacy, unitPool());
        clearSession();
        m_player = std::move(loaded.player);
        m_board = std::move(loaded.board);
        m_benchSlots = std::move(loaded.bench);
        m_shopSlots = std::move(loaded.shop);
        m_equipmentPool = std::move(loaded.equipment);
        m_achievements = std::move(loaded.achievements);
        for (auto& unit : loaded.units) {
            m_units.append(unit.get());
            unit.release();
        }
        finalizeLoadedGame(normalizedSlot);
    } catch (const std::exception& error) {
        m_lastResult = QStringLiteral("读取存档失败：%1").arg(QString::fromUtf8(error.what()));
        updateInfoPanel();
    } catch (...) {
        m_lastResult = QStringLiteral("读取存档失败：未知错误。");
        updateInfoPanel();
    }
}

void Game::finalizeLoadedGame(int slot)
{
    m_eventRewardRound = m_player.currentRound();
    m_currentEvent = currentEventForRound(m_player.currentRound());
    generateEnemyRound(m_player.currentRound());
    deployEnemies();

    m_lastResult = QStringLiteral("存档 %1 读取完成。").arg(slot);
    addLog(QStringLiteral("读取存档 %1。").arg(slot));
    checkAchievements();
    buildScene();
    enterPlanningOrGameOver();
}
