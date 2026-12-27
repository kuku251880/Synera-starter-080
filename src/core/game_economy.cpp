#include "game.h"
#include <QRandomGenerator>

void Game::buyShopUnit(int slot)
{
    if (m_phase != GamePhase::Prepare || slot < 0 || slot >= m_shopSlots.size()) {
        return;
    }

    const QString unitName = m_shopSlots.at(slot);
    if (unitName.isEmpty()) {
        m_lastResult = QStringLiteral("这个商店位置已经为空。");
        updateInfoPanel();
        return;
    }

    if (m_player.gold() < GameConstants::kUnitCost) {
        m_lastResult = QStringLiteral("金币不足。");
        updateInfoPanel();
        return;
    }

    Unit* unit = createUnitFromTemplate(unitName, UnitOwner::PlayerCtrl);
    if (!addUnitToBench(unit)) {
        delete unit;
        m_lastResult = QStringLiteral("备战区已满。");
        updateInfoPanel();
        return;
    }

    m_player.setGold(m_player.gold() - GameConstants::kUnitCost);
    m_units.append(unit);
    m_player.addUnit(unit->id());
    m_shopSlots[slot].clear();
    m_selectedUnitId = unit->id();
    addLog(QStringLiteral("购买了%1。").arg(unit->name()));
    tryMergeUnits();
    checkAchievements();
    buildScene();
    syncFromBoard();
}

void Game::rerollShop()
{
    if (m_phase != GamePhase::Prepare) {
        return;
    }

    if (m_player.gold() < GameConstants::kRerollCost) {
        m_lastResult = QStringLiteral("金币不足，无法刷新商店。");
        updateInfoPanel();
        return;
    }

    m_player.setGold(m_player.gold() - GameConstants::kRerollCost);
    rollShop();
    m_lastResult = QStringLiteral("商店已刷新。");
    addLog(QStringLiteral("刷新商店，花费%1金币。").arg(GameConstants::kRerollCost));
    checkAchievements();
    updateInfoPanel();
}

void Game::levelUp()
{
    if (m_phase != GamePhase::Prepare) {
        return;
    }

    if (m_player.level() >= GameConstants::kMaxLevel) {
        m_lastResult = QStringLiteral("已经达到最高等级。");
        updateInfoPanel();
        return;
    }
    if (m_player.gold() < GameConstants::levelUpCost(m_player.level())) {
        m_lastResult = QStringLiteral("金币不足，无法升级。");
        updateInfoPanel();
        return;
    }

    m_player.setGold(m_player.gold() - GameConstants::levelUpCost(m_player.level()));
    m_player.setLevel(m_player.level() + 1);
    m_player.setPopulationLimit(qMin(GameConstants::kMaxPopulation, m_player.populationLimit() + 1));
    m_lastResult = QStringLiteral("升级成功，人口上限提升。");
    addLog(QStringLiteral("升级到%1级，人口上限为%2。").arg(m_player.level()).arg(m_player.populationLimit()));
    checkAchievements();
    updateInfoPanel();
}

void Game::equipSelectedUnit()
{
    if (m_phase != GamePhase::Prepare || m_equipmentPool.isEmpty()) {
        m_lastResult = QStringLiteral("当前没有可用装备。");
        updateInfoPanel();
        return;
    }

    Unit* unit = findUnitById(m_selectedUnitId);
    if (!unit || unit->owner() != UnitOwner::PlayerCtrl) {
        m_lastResult = QStringLiteral("请先选择一个己方单位。");
        updateInfoPanel();
        return;
    }

    if (unit->equipmentNames().size() >= GameConstants::kMaxEquipmentPerUnit) {
        m_lastResult = QStringLiteral("该单位装备数量已满。");
        updateInfoPanel();
        return;
    }

    Equipment equipment = m_equipmentPool.takeFirst();
    equipment.applyTo(unit);
    m_lastResult = QStringLiteral("已给%1装备%2。").arg(unit->name(), equipment.name());
    addLog(m_lastResult);
    checkAchievements();
    syncFromBoard();
}

void Game::sellSelectedUnit(int unitId)
{
    if (m_phase != GamePhase::Prepare) {
        return;
    }

    const int targetId = (unitId >= 0) ? unitId : m_selectedUnitId;
    Unit* unit = findUnitById(targetId);
    if (!unit || unit->owner() != UnitOwner::PlayerCtrl) {
        m_lastResult = QStringLiteral("请先选择一个己方单位来出售。");
        updateInfoPanel();
        return;
    }

    const int sellPrice = GameConstants::kUnitCost * unit->starLevel();
    const QString unitName = unit->name();

    const QPoint pos = unit->position();
    if (m_board.isValidPosition(pos) && m_board.getUnitAt(pos) == unit) {
        m_board.removeUnit(unit);
    } else {
        const int benchSlot = benchIndexOf(unit);
        if (benchSlot >= 0) {
            m_benchSlots[benchSlot] = nullptr;
        }
    }

    m_player.removeUnit(unit->id());
    m_units.removeOne(unit);
    delete unit;

    m_player.setGold(m_player.gold() + sellPrice);
    m_selectedUnitId = -1;
    m_lastResult = QStringLiteral("出售了%1，获得%2金币。").arg(unitName).arg(sellPrice);
    addLog(m_lastResult);
    checkAchievements();
    buildScene();
    syncFromBoard();
}

QString Game::unitInfoForName(const QString& name) const
{
    // Build a temporary Unit via the factory to read stats; never added to the game.
    std::unique_ptr<Unit> probe(Unit::create(name, UnitOwner::PlayerCtrl));
    if (!probe || probe->name() != name) {
        // Fallback: check if the name matches a subtype that changes its display name
        for (const QString& candidate : {
                 QStringLiteral("战士"), QStringLiteral("弓手"), QStringLiteral("法师"),
                 QStringLiteral("预备兵"), QStringLiteral("守卫"),
                 QStringLiteral("敌方战士"), QStringLiteral("敌方弓手")
             }) {
            probe.reset(Unit::create(candidate, UnitOwner::PlayerCtrl));
            if (probe && probe->name() == name) break;
            if (probe && probe->typeName() == name) break;
        }
    }

    if (probe) {
        QStringList parts;
        parts << QStringLiteral("生命:%1").arg(probe->baseMaxHp());
        parts << QStringLiteral("攻击:%1").arg(probe->baseAtk());
        parts << QStringLiteral("射程:%1").arg(probe->baseRange());
        parts << QStringLiteral("法力:%1").arg(probe->baseMaxMana());
        parts << QStringLiteral("技能:%1").arg(skillName(probe->skillType()));
        parts << QStringLiteral("羁绊:%1").arg(probe->traits().join(QLatin1Char('/')));
        parts << QStringLiteral("购买:%1金").arg(GameConstants::kUnitCost);
        return parts.join(QStringLiteral("  "));
    }
    return QString();
}

QStringList Game::unitPool() const
{
    return {
        QStringLiteral("战士"),
        QStringLiteral("弓手"),
        QStringLiteral("法师"),
        QStringLiteral("预备兵"),
        QStringLiteral("守卫"),
    };
}

void Game::rollShop()
{
    const QStringList pool = unitPool();
    for (int i = 0; i < GameConstants::kShopSlotCount; ++i) {
        const int index = QRandomGenerator::global()->bounded(pool.size());
        m_shopSlots[i] = pool.at(index);
    }
}

int Game::firstEmptyBenchSlot() const
{
    for (int i = 0; i < m_benchSlots.size(); ++i) {
        if (!m_benchSlots.at(i)) {
            return i;
        }
    }
    return -1;
}

bool Game::addUnitToBench(Unit* unit)
{
    if (!unit) {
        return false;
    }

    const int slot = firstEmptyBenchSlot();
    if (slot < 0) {
        return false;
    }

    m_benchSlots[slot] = unit;
    unit->setPosition(QPoint(slot, Board::ROWS));
    return true;
}

void Game::tryMergeUnits()
{
    bool merged = true;
    while (merged) {
        merged = false;
        QHash<QString, QList<Unit*>> groups;

        for (Unit* unit : m_units) {
            if (!unit || unit->owner() != UnitOwner::PlayerCtrl || unit->starLevel() >= GameConstants::kMaxStarLevel) {
                continue;
            }
            groups[unit->name() + QStringLiteral("#") + QString::number(unit->starLevel())].append(unit);
        }

        for (auto it = groups.begin(); it != groups.end(); ++it) {
            QList<Unit*> candidates = it.value();
            if (candidates.size() < 3) {
                continue;
            }

            Unit* keep = candidates.at(0);
            upgradeUnitStar(keep);

            for (int i = 1; i < 3; ++i) {
                Unit* removed = candidates.at(i);
                m_board.removeUnit(removed);
                const int benchSlot = benchIndexOf(removed);
                if (benchSlot >= 0) {
                    m_benchSlots[benchSlot] = nullptr;
                }
                m_player.removeUnit(removed->id());
                m_units.removeOne(removed);
                delete removed;
            }

            m_selectedUnitId = keep->id();
            m_lastResult = QStringLiteral("%1升到%2星。").arg(keep->name()).arg(keep->starLevel());
            merged = true;
            break;
        }
    }
}

void Game::upgradeUnitStar(Unit* unit)
{
    if (!unit) {
        return;
    }

    // 属性分层机制：baseMaxHp/baseAtk 只存储永久累计的基础数值
    // （包含初始模板 + 之前的升星奖励 + 穿戴的装备属性），这与存放在
    // 临时口袋 m_traitMaxHpBonus / m_traitAtkBonus 中的“临时羁绊加成”是死死分开的。
    // 棋子升星时，系统只等比放大这个基础数值，从而完美维持游戏设计的乘法成长曲线。
    unit->setStarLevel(unit->starLevel() + 1);
    unit->setMaxHp(unit->baseMaxHp() * GameConstants::kStarUpFactorNumerator / GameConstants::kStarUpFactorDenominator);
    unit->setHp(unit->baseMaxHp());
    unit->setAtk(unit->baseAtk() * GameConstants::kStarUpFactorNumerator / GameConstants::kStarUpFactorDenominator);
}

Equipment Game::randomEquipment() const
{
    const int roll = QRandomGenerator::global()->bounded(4);
    return Equipment(static_cast<EquipmentType>(roll));
}

int Game::interestGold() const
{
    return qMin(GameConstants::kInterestMax, m_player.gold() / GameConstants::kInterestDivisor);
}

int Game::streakBonusGold(bool playerWon) const
{
    const int streak = playerWon ? m_player.winStreak() : m_player.lossStreak();
    if (streak < GameConstants::kStreakThreshold) {
        return 0;
    }
    return qMin(playerWon ? GameConstants::kWinStreakBonusCap : GameConstants::kLossStreakBonusCap, streak - 1);
}
