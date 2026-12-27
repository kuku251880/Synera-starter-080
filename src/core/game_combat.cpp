#include "game.h"
#include "gui/battleoverlay.h"
#include "gui/unititem.h"
#include <QRandomGenerator>
#include <QTimer>
#include <algorithm>
#include <array>
#include <limits>

void Game::startCombat()
{
    if (m_phase != GamePhase::Prepare || m_combatTimer->isActive()) {
        return;
    }

    if (playerBoardUnitCount() == 0 || sideDefeated(UnitOwner::EnemyCtrl)) {
        m_lastResult = QStringLiteral("请先部署单位再开始战斗。");
        updateInfoPanel();
        return;
    }

    // Snapshot all player unit positions before combat mutates them
    m_preCombatPositions.clear();
    for (Unit* unit : m_units) {
        if (!unit || unit->owner() != UnitOwner::PlayerCtrl) continue;
        const QPoint pos = unit->position();
        if (m_board.isValidPosition(pos) && m_board.getUnitAt(pos) == unit) {
            m_preCombatPositions[unit->id()] = pos;
        } else if (isBenchPosition(pos)) {
            m_preCombatPositions[unit->id()] = pos;
        }
    }

    // Reset all combat state, apply traits
    refreshTraitBonuses();
    for (Unit* unit : m_units) {
        if (!unit) continue;
        if (unit->isAlive() && m_board.isValidPosition(unit->position()) &&
            m_board.getUnitAt(unit->position()) == unit) {
            unit->resetCombatState();
        }
    }

    m_phase = GamePhase::PreCombat;
    m_lastResult = QStringLiteral("准备战斗...");
    syncFromBoard();
    auto* overlay = new BattleOverlay(m_scene);
    connect(overlay, &BattleOverlay::finished, this, [this] {
        m_phase = GamePhase::Combat;
        m_lastResult = QStringLiteral("战斗进行中。");
        addLog(QStringLiteral("第%1轮战斗开始。").arg(m_player.currentRound()));
        m_combatTimer->start();
    });
    overlay->showCountdown();
    emit actionsChanged();
}

void Game::updateCombat()
{
    if (m_phase != GamePhase::Combat) {
        return;
    }//检查是否处于战斗阶段

    //第一次遍历所有棋子：初始化棋子状态
    for (Unit* unit : m_units) {
        if (!unit) {
            continue;
        }

        unit->setAttackCooldown(qMax(0, unit->attackCooldown() - 1));
        unit->setMoveCooldown(qMax(0, unit->moveCooldown() - 1));

        if (!unit->isAlive() && unit->state() != UnitState::Dead) {
            unit->setState(UnitState::Dead);
        }
    }

    //第二次遍历所有棋子：进行战斗时的状态刷新
    for (Unit* unit : m_units) {
        if (!unit || !unit->isAlive()) {
            continue;
        }//排除死掉的棋子

        const QPoint pos = unit->position();
        if (!m_board.isValidPosition(pos) || m_board.getUnitAt(pos) != unit) {
            continue;//检查棋子位置是否合法
        }

        Unit* target = nearestEnemyFor(unit);
        if (!target) {
            unit->setState(UnitState::Idle);
            continue;//寻敌
        }

        if (unit->mana() >= unit->maxMana()) {
            castSkill(unit, target);
            continue;
        }

        if (gridDistance(unit, target) <= unit->range()) {
            attackTarget(unit, target);
        } else {
            moveUnitToward(unit, target);
        }
    }

    //第三次遍历棋子：清除死亡棋子
    for (Unit* unit : m_units) {
        if (unit && unit->state() == UnitState::Dead) {
            const QPoint pos = unit->position();
            if (m_board.isValidPosition(pos) && m_board.getUnitAt(pos) == unit) {
                m_board.removeUnit(unit);
            }
        }
    }

    syncFromBoard();//刷新显示

    //判断胜负方
    if (sideDefeated(UnitOwner::EnemyCtrl)) {
        finishCombat(true);
    } else if (sideDefeated(UnitOwner::PlayerCtrl)) {
        finishCombat(false);
    }
}

Unit* Game::nearestEnemyFor(Unit* unit) const
{
    if (!unit || !unit->isAlive()) {
        return nullptr;
    }//依旧是安全检查，排除自身死去的棋子

    Unit* best = nullptr;
    int bestDistance = std::numeric_limits<int>::max();
    int bestHp = std::numeric_limits<int>::max();

    //循环
    for (Unit* candidate : m_units) {
        if (!candidate || !candidate->isAlive() || candidate->owner() == unit->owner()) {
            continue;
        }//安全检查，排除找到的死去的棋子或己方的棋子

        const QPoint candidatePos = candidate->position();
        if (!m_board.isValidPosition(candidatePos) || m_board.getUnitAt(candidatePos) != candidate) {
            continue;//判断目标棋子处于合法位置
        }

        const int distance = gridDistance(unit, candidate);
        if (distance < bestDistance ||//条件一：距离更近
            (distance == bestDistance && candidate->hp() < bestHp) ||//条件二：距离一样但血更少
            (distance == bestDistance && candidate->hp() == bestHp &&
             candidate->position().y() < (best ? best->position().y() : Board::ROWS)) ||
            (distance == bestDistance && candidate->hp() == bestHp && best &&
             candidate->position().y() == best->position().y() && candidate->position().x() < best->position().x())) {
            best = candidate;
            bestDistance = distance;
            bestHp = candidate->hp();
        }
    }

    return best;
}

int Game::gridDistance(Unit* a, Unit* b) const
{
    if (!a || !b) {
        return std::numeric_limits<int>::max();
    }

    return gridDistance(a->position(), b->position());
}

int Game::gridDistance(const QPoint& a, const QPoint& b) const
{
    return qAbs(a.x() - b.x()) + qAbs(a.y() - b.y());
}

QPoint Game::nextStepToward(Unit* unit, Unit* target) const
{
    if (!unit || !target) {
        return QPoint(-1, -1);
    }

    const QPoint from = unit->position();
    const QPoint targetPos = target->position();
    if (!m_board.isValidPosition(from) || !m_board.isValidPosition(targetPos)) {
        return from;
    }
    if (gridDistance(from, targetPos) <= unit->range()) {
        return from;
    }

    auto indexOf = [](const QPoint& pos) { return pos.y() * Board::COLS + pos.x(); };

    QVector<int> previous(Board::ROWS * Board::COLS, -1);
    QVector<bool> visited(Board::ROWS * Board::COLS, false);
    QVector<QPoint> queue;
    queue.reserve(Board::ROWS * Board::COLS);
    queue.append(from);
    visited[indexOf(from)] = true;

    const std::array<QPoint, 4> directions = {QPoint(1, 0), QPoint(-1, 0), QPoint(0, 1), QPoint(0, -1)};

    QPoint bestReachable = from;
    int bestDistance = gridDistance(from, targetPos);
    int foundIndex = -1;

    for (int head = 0; head < queue.size(); ++head) {
        const QPoint current = queue.at(head);
        const int currentDistance = gridDistance(current, targetPos);
        if (current != from && currentDistance < bestDistance) {
            bestReachable = current;
            bestDistance = currentDistance;
        }
        if (current != from && currentDistance <= unit->range()) {
            foundIndex = indexOf(current);
            break;
        }

        QVector<QPoint> orderedNeighbors;
        orderedNeighbors.reserve(4);
        for (const QPoint& direction : directions) {
            orderedNeighbors.append(current + direction);
        }
        std::sort(orderedNeighbors.begin(), orderedNeighbors.end(),
                  [this, targetPos](const QPoint& a, const QPoint& b) {
                      return gridDistance(a, targetPos) < gridDistance(b, targetPos);
                  });

        for (const QPoint& next : orderedNeighbors) {
            if (!m_board.isValidPosition(next)) {
                continue;
            }

            const int nextIndex = indexOf(next);
            if (visited[nextIndex] || m_board.hasUnitAt(next)) {
                continue;
            }

            visited[nextIndex] = true;
            previous[nextIndex] = indexOf(current);
            queue.append(next);
        }
    }

    int destination = foundIndex >= 0 ? foundIndex : indexOf(bestReachable);
    if (destination == indexOf(from)) {
        return from;
    }

    while (previous[destination] != indexOf(from) && previous[destination] >= 0) {
        destination = previous[destination];
    }

    return QPoint(destination % Board::COLS, destination / Board::COLS);
}

void Game::moveUnitToward(Unit* unit, Unit* target)
{
    if (!unit || !target || unit->moveCooldown() > 0) {
        return;
    }

    const QPoint from = unit->position();
    const QPoint next = nextStepToward(unit, target);
    if (next == from) {
        unit->setState(UnitState::Idle);
        unit->setMoveCooldown(GameConstants::kMoveCooldown);
        return;
    }

    m_board.removeUnit(unit);
    m_board.addUnit(unit, next);
    unit->setState(UnitState::Moving);
    unit->setMoveCooldown(GameConstants::kMoveCooldown);

    // Smooth movement animation
    {
        UnitItem* moverItem = findUnitItem(unit->id());
        if (moverItem) {
            moverItem->setGridPos(next);
            const QPointF targetWorld = gridToWorld(next.y(), next.x());
            moverItem->animateMoveTo(targetWorld, 200);
        }
    }
}

void Game::attackTarget(Unit* unit, Unit* target)
{
    if (!unit || !target || unit->attackCooldown() > 0) {
        if (unit) {
            unit->setState(UnitState::Idle);
        }
        return;
    }

    unit->setState(UnitState::Attacking);
    unit->setAttackCooldown(unit->attackInterval());
    unit->setMana(qMin(unit->maxMana(), unit->mana() + GameConstants::kManaGainPerAttack + unit->traitManaGainBonus()));

    // Visual feedback: attacker flash & target damage flash
    {
        UnitItem* attackerItem = findUnitItem(unit->id());
        if (attackerItem) attackerItem->flashAttack();
    }

    applyDamage(target, unit->atk());
    addLog(QStringLiteral("%1攻击%2，造成%3伤害。").arg(unit->name(), target->name()).arg(unit->atk()));

    if (target->isAlive() && unit->traitExtraStrikeChance() > 0 &&
        QRandomGenerator::global()->bounded(100) < unit->traitExtraStrikeChance()) {
        const int bonusDamage = qMax(1, unit->atk() / 2);
        applyDamage(target, bonusDamage);
        addLog(QStringLiteral("%1触发游侠连击，追加%2伤害。").arg(unit->name()).arg(bonusDamage));
    }
}

void Game::castSkill(Unit* unit, Unit* target)
{
    if (!unit || !target || !unit->skill()) {
        return;
    }

    unit->setState(UnitState::Casting);
    unit->setMana(0);
    unit->setAttackCooldown(unit->attackInterval());

    // Visual feedback: caster flashes bright on skill activation
    {
        UnitItem* casterItem = findUnitItem(unit->id());
        if (casterItem) {
            casterItem->flashAttack();
        }
    }

    // Flash callback for skills
    auto flashFn = [this](Unit* u) {
        UnitItem* ui = findUnitItem(u->id());
        if (ui) ui->flashAttack();
    };

    unit->skill()->cast(
        unit, target, m_units, [this](Unit* damagedUnit, int damage) { applyDamage(damagedUnit, damage); },
        [this](const QPoint& a, const QPoint& b) { return gridDistance(a, b); },
        [this](const QString& message) { addLog(message); },
        flashFn);
}

void Game::applyDamage(Unit* target, int damage)
{
    if (!target || !target->isAlive()) {
        return;
    }

    target->setHp(qMax(0, target->hp() - damage));

    // Visual damage flash on target
    {
        UnitItem* targetItem = findUnitItem(target->id());
        if (targetItem) targetItem->flashDamage();
    }

    if (target->hp() <= 0) {
        target->setState(UnitState::Dead);
        addLog(QStringLiteral("%1阵亡。").arg(target->name()));
    }
}

bool Game::sideDefeated(UnitOwner owner) const
{
    for (Unit* unit : m_units) {
        if (!unit || unit->owner() != owner || !unit->isAlive()) {
            continue;
        }

        const QPoint pos = unit->position();
        if (m_board.isValidPosition(pos) && m_board.getUnitAt(pos) == unit) {
            return false;
        }
    }

    return true;
}

void Game::finishCombat(bool playerWon)
{
    m_combatTimer->stop();

    const int interest = interestGold();
    Equipment reward;
    int streakBonus;

    if (playerWon) {
        m_player.setWinStreak(m_player.winStreak() + 1);
        m_player.setLossStreak(0);
        streakBonus = streakBonusGold(true);
        reward = randomEquipment();
        m_player.setGold(m_player.gold() + GameConstants::kVictoryGold + interest + streakBonus);
        m_equipmentPool.append(reward);
        m_lastResult = QStringLiteral("胜利！基础+%1，利息+%2，连胜+%3，掉落%4。")
                           .arg(GameConstants::kVictoryGold)
                           .arg(interest)
                           .arg(streakBonus)
                           .arg(reward.name());
        addLog(m_lastResult);
        unlockAchievement(QStringLiteral("初战告捷"));
        // 在显示结果前完成整轮结算。此时存档也应包含下一轮的商店和一次性事件奖励。
        m_player.setCurrentRound(m_player.currentRound() + 1);
        rollShop();
        updateRoundEvent();
    } else {
        m_player.setLossStreak(m_player.lossStreak() + 1);
        m_player.setWinStreak(0);
        streakBonus = streakBonusGold(false);
        m_player.setGold(m_player.gold() + GameConstants::kLossGold + interest + streakBonus);
        m_player.setHp(qMax(0, m_player.hp() - GameConstants::kHpLossOnDefeat));
        m_lastResult = QStringLiteral("失败，生命-10，基础+%1，利息+%2，连败补偿+%3。")
                           .arg(GameConstants::kLossGold)
                           .arg(interest)
                           .arg(streakBonus);
        addLog(m_lastResult);
    }

    m_phase = GamePhase::PostCombat;
    auto* overlay = new BattleOverlay(m_scene);
    connect(overlay, &BattleOverlay::finished, this, &Game::finishResultDisplay);
    overlay->showResult(playerWon, interest, streakBonus, playerWon ? reward.name() : QString());
    checkAchievements();
    syncFromBoard();
}
