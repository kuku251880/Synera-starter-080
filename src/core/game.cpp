#include "game.h"
#include <QGraphicsScene>
#include <QTimer>

Game::Game(QObject* parent)
    : QObject(parent), m_benchSlots(GameConstants::kBenchSlotCount, nullptr),
      m_shopSlots(GameConstants::kShopSlotCount), m_scene(new QGraphicsScene(this)),
      m_leftInfoPanel(nullptr), m_infoPanel(nullptr), m_combatTimer(new QTimer(this)), m_dragActive(false),
      m_activeUnitId(-1), m_selectedUnitId(-1), m_sourceGrid(-1, -1), m_phase(GamePhase::Prepare),
      m_lastResult(QStringLiteral("请布置你的阵容。")), m_currentEvent(QStringLiteral("无")), m_eventRewardRound(0),
      m_rows(Board::ROWS), m_benchSlotCount(GameConstants::kBenchSlotCount), m_cellSize(GameConstants::kCellSize), m_cellGap(GameConstants::kCellGap), m_benchGap(GameConstants::kBenchGap)
{
    m_combatTimer->setInterval(GameConstants::kCombatTickIntervalMs);
    connect(m_combatTimer, &QTimer::timeout, this, &Game::updateCombat);
}

Game::~Game()
{
    clearScene();
    qDeleteAll(m_units);
}

void Game::initialize()
{
    reset();
}

void Game::clearSession()
{
    m_combatTimer->stop();
    // 场景持有棋子视图、倒计时和结算浮层，必须先于其引用的棋子销毁。
    clearScene();
    m_board.clear();
    m_benchSlots.fill(nullptr, m_benchSlotCount);
    m_preCombatPositions.clear();
    qDeleteAll(m_units);
    m_units.clear();
    m_player = Player();
    m_shopSlots.fill(QString(), GameConstants::kShopSlotCount);
    m_equipmentPool.clear();
    m_achievements.clear();
    m_logs.clear();
    m_eventRewardRound = 0;
    m_dragActive = false;
    m_activeUnitId = -1;
    m_sourceGrid = QPoint(-1, -1);
    m_selectedUnitId = -1;
    m_phase = GamePhase::Prepare;
}

void Game::reset()
{
    clearSession();
    m_lastResult = QStringLiteral("请布置你的阵容。");
    createStarterUnitsIfNeeded();
    rollShop();
    updateRoundEvent();
    setupRoundBoard();
    buildScene();
    enterPlanningOrGameOver();
    addLog(QStringLiteral("新游戏开始。"));
}

void Game::finishResultDisplay()
{
    setupRoundBoard(true);
    m_preCombatPositions.clear();
    enterPlanningOrGameOver();
}

void Game::enterPlanningOrGameOver()
{
    m_phase = m_player.hp() > 0 ? GamePhase::Prepare : GamePhase::GameOver;
    if (m_phase == GamePhase::GameOver) {
        m_lastResult = QStringLiteral("生命已耗尽，本局结束。请选择“重置”或“读取”。");
        addLog(m_lastResult);
    }
    syncFromBoard();
    emit actionsChanged();
}

void Game::deployEnemies()
{
    const QPoint positions[] = {QPoint(5, 0), QPoint(6, 0)};
    int deployed = 0;
    for (Unit* unit : m_units) {
        if (unit && unit->owner() == UnitOwner::EnemyCtrl && deployed < GameConstants::kEnemyDeployCount) {
            unit->resetCombatState();
            m_board.addUnit(unit, positions[deployed++]);
        }
    }
}

void Game::setupRoundBoard(bool preservePlayerLayout)
{
    m_board.clear();
    m_benchSlots.fill(nullptr, m_benchSlotCount);
    generateEnemyRound(m_player.currentRound());
    deployEnemies();

    int starter = 0;
    for (Unit* unit : m_units) {
        if (!unit || unit->owner() != UnitOwner::PlayerCtrl) {
            continue;
        }
        unit->clearTraitBonuses();
        unit->resetCombatState();
        // 开局前三名上场。之后按开战前快照还原，保留玩家空出的备战格。
        QPoint pos(-1, -1);
        if (preservePlayerLayout) {
            pos = m_preCombatPositions.value(unit->id(), pos);
        } else if (starter < 3) {
            pos = QPoint(starter++, Board::ROWS - 1);
        }
        if (isBoardPosition(pos) && m_board.isPlayerHalf(pos) && !m_board.hasUnitAt(pos)) {
            m_board.addUnit(unit, pos);
        } else if (isBenchPosition(pos) && !m_benchSlots.at(pos.x())) {
            m_benchSlots[pos.x()] = unit;
            unit->setPosition(pos);
        } else {
            addUnitToBench(unit);
        }
    }
}

void Game::createStarterUnitsIfNeeded()
{
    if (!m_units.isEmpty()) {
        return;
    }

    auto addPlayerUnit = [this](Unit* unit) {
        m_units.append(unit);
        m_player.addUnit(unit->id());
        if (m_selectedUnitId < 0) {
            m_selectedUnitId = unit->id();
        }
    };

    const QStringList starterUnits = unitPool().mid(0, 5);
    for (const QString& unitName : starterUnits) {
        addPlayerUnit(createUnitFromTemplate(unitName, UnitOwner::PlayerCtrl));
    }
}

Unit* Game::createUnitFromTemplate(const QString& name, UnitOwner owner) const
{
    return Unit::create(name, owner);
}

Unit* Game::findUnitById(int unitId) const
{
    for (Unit* unit : m_units) {
        if (unit && unit->id() == unitId) {
            return unit;
        }
    }
    return nullptr;
}

int Game::benchIndexOf(Unit* unit) const
{
    if (!unit) {
        return -1;
    }

    for (int i = 0; i < m_benchSlots.size(); ++i) {
        if (m_benchSlots.at(i) == unit) {
            return i;
        }
    }

    return -1;
}

Unit* Game::unitAtGrid(const QPoint& gridPos) const
{
    if (isBoardPosition(gridPos)) {
        return m_board.getUnitAt(gridPos);
    }

    if (isBenchPosition(gridPos)) {
        return m_benchSlots.at(gridPos.x());
    }

    return nullptr;
}

int Game::playerBoardUnitCount() const
{
    int count = 0;
    for (Unit* unit : m_units) {
        if (!unit || unit->owner() != UnitOwner::PlayerCtrl) {
            continue;
        }

        const QPoint pos = unit->position();
        if (m_board.isValidPosition(pos) && m_board.getUnitAt(pos) == unit) {
            ++count;
        }
    }

    return count;
}

bool Game::isBoardPosition(const QPoint& gridPos) const
{
    return m_board.isValidPosition(gridPos);
}

bool Game::isBenchPosition(const QPoint& gridPos) const
{
    return gridPos.y() == Board::ROWS && gridPos.x() >= 0 && gridPos.x() < m_benchSlotCount;
}

bool Game::canApplyDrop(int unitId, const QPoint& source, const QPoint& target) const
{
    if (m_phase != GamePhase::Prepare) {
        return false;
    }

    Unit* unit = findUnitById(unitId);
    if (!unit || unit->owner() != UnitOwner::PlayerCtrl) {
        return false;
    }

    if (source == target || unitAtGrid(source) != unit) {
        return false;
    }

    if (isBoardPosition(target)) {
        if (!m_board.isPlayerHalf(target) || m_board.hasUnitAt(target)) {
            return false;
        }

        if (isBenchPosition(source) && playerBoardUnitCount() >= m_player.populationLimit()) {
            return false;
        }

        return true;
    }

    if (isBenchPosition(target)) {
        return m_benchSlots.at(target.x()) == nullptr;
    }

    return false;
}

void Game::applyDrop(int unitId, const QPoint& source, const QPoint& target)
{
    Unit* unit = findUnitById(unitId);
    if (!unit) {
        return;
    }

    if (isBoardPosition(source)) {
        m_board.removeUnit(unit);
    } else if (isBenchPosition(source)) {
        m_benchSlots[source.x()] = nullptr;
    }

    if (isBoardPosition(target)) {
        m_board.addUnit(unit, target);
    } else if (isBenchPosition(target)) {
        m_benchSlots[target.x()] = unit;
        unit->setPosition(target);
    }
}

void Game::unlockAchievement(const QString& name)
{
    if (name.isEmpty() || m_achievements.contains(name)) {
        return;
    }

    m_achievements.append(name);
    addLog(QStringLiteral("解锁成就：%1。").arg(name));
}

void Game::checkAchievements()
{
    if (m_player.gold() >= GameConstants::kGoldSaveThreshold) {
        unlockAchievement(QStringLiteral("小有积蓄"));
    }
    if (m_player.level() >= GameConstants::kLevelUpThreshold) {
        unlockAchievement(QStringLiteral("扩编成军"));
    }
    if (m_player.winStreak() >= GameConstants::kStreakAchievementThreshold) {
        unlockAchievement(QStringLiteral("连胜经济"));
    }
    if (m_player.lossStreak() >= GameConstants::kStreakAchievementThreshold) {
        unlockAchievement(QStringLiteral("韧性经营"));
    }

    for (Unit* unit : m_units) {
        if (!unit || unit->owner() != UnitOwner::PlayerCtrl) {
            continue;
        }
        if (unit->starLevel() >= 2) {
            unlockAchievement(QStringLiteral("初次升星"));
        }
        if (!unit->equipmentNames().isEmpty()) {
            unlockAchievement(QStringLiteral("装备上身"));
        }
    }
}
