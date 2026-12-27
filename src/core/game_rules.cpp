#include "game.h"
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <algorithm>

namespace {
struct TraitThreshold
{
    int count;
    QString description;
    int teamAtkBonus;
    int traitMaxHpBonus;
    int traitRangeBonus;
    int traitMaxManaBonus;
    int traitManaGainBonus;
    int traitSkillAmpPercent;
    int traitExtraStrikeChance;
};

struct TraitRule
{
    QString name;
    QVector<TraitThreshold> thresholds;
};

struct ActiveTraitBonus
{
    QString name;
    int count;
    TraitThreshold threshold;
};

struct RoundEvent
{
    QString key;
    QString description;
    int every;
    int priority;
    int goldBonus;
};

struct EnemyRoundTemplate
{
    QString name;
    int baseMaxHp;
    int baseAtk;
    int hpGrowth;
    int atkGrowth;
    int eliteMaxHpBonus;
    int eliteAtkBonus;
};

QString projectRelativeFilePath(const QString& relativePath)
{
    const QString appDir = QCoreApplication::applicationDirPath();
    const QString roots[] = {
        appDir,
        QFileInfo(appDir + QStringLiteral("/..")).canonicalFilePath(),
        QFileInfo(appDir + QStringLiteral("/../..")).canonicalFilePath(),
    };

    for (const QString& root : roots) {
        if (root.isEmpty()) {
            continue;
        }

        const QFileInfo candidate(root + QStringLiteral("/") + relativePath);
        if (candidate.exists()) {
            return candidate.canonicalFilePath();
        }
    }
    return QString();
}

QVector<TraitRule> defaultTraitRules()
{
    return {
        {QStringLiteral("人类"),
         {{2, QStringLiteral("全队攻击+10"), 10, 0, 0, 0, 0, 0, 0},
          {4, QStringLiteral("全队攻击+25"), 25, 0, 0, 0, 0, 0, 0}}},
        {QStringLiteral("前排"),
         {{2, QStringLiteral("前排生命+120"), 0, 120, 0, 0, 0, 0, 0},
          {3, QStringLiteral("前排生命+240"), 0, 240, 0, 0, 0, 0, 0}}},
        {QStringLiteral("游侠"), {{2, QStringLiteral("普攻35%连击"), 0, 0, 0, 0, 0, 0, 35}}},
        {QStringLiteral("奥术"), {{2, QStringLiteral("技能+25%，法力更快"), 0, 0, 0, -10, 10, 25, 0}}},
    };
}

QVector<TraitRule> loadTraitRules()
{
    const QString path = projectRelativeFilePath(QStringLiteral("data/traits.json"));
    if (path.isEmpty()) {
        return defaultTraitRules();
    }

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return defaultTraitRules();
    }

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        return defaultTraitRules();
    }

    QVector<TraitRule> rules;
    const QJsonArray traitArray = document.object().value(QStringLiteral("traits")).toArray();
    for (const QJsonValue& traitValue : traitArray) {
        const QJsonObject traitObject = traitValue.toObject();
        TraitRule rule;
        rule.name = traitObject.value(QStringLiteral("name")).toString();
        if (rule.name.isEmpty()) {
            continue;
        }

        const QJsonArray thresholdArray = traitObject.value(QStringLiteral("thresholds")).toArray();
        for (const QJsonValue& thresholdValue : thresholdArray) {
            const QJsonObject thresholdObject = thresholdValue.toObject();
            TraitThreshold threshold;
            threshold.count = thresholdObject.value(QStringLiteral("count")).toInt(0);
            threshold.description = thresholdObject.value(QStringLiteral("description")).toString();
            threshold.teamAtkBonus = thresholdObject.value(QStringLiteral("teamAtkBonus")).toInt(0);
            threshold.traitMaxHpBonus = thresholdObject.value(QStringLiteral("traitMaxHpBonus")).toInt(0);
            threshold.traitRangeBonus = thresholdObject.value(QStringLiteral("traitRangeBonus")).toInt(0);
            threshold.traitMaxManaBonus = thresholdObject.value(QStringLiteral("traitMaxManaBonus")).toInt(0);
            threshold.traitManaGainBonus = thresholdObject.value(QStringLiteral("traitManaGainBonus")).toInt(0);
            threshold.traitSkillAmpPercent = thresholdObject.value(QStringLiteral("traitSkillAmpPercent")).toInt(0);
            threshold.traitExtraStrikeChance = thresholdObject.value(QStringLiteral("traitExtraStrikeChance")).toInt(0);
            if (threshold.count > 0) {
                rule.thresholds.append(threshold);
            }
        }

        if (!rule.thresholds.isEmpty()) {
            std::sort(rule.thresholds.begin(), rule.thresholds.end(),
                      [](const TraitThreshold& a, const TraitThreshold& b) { return a.count < b.count; });
            rules.append(rule);
        }
    }

    return rules.isEmpty() ? defaultTraitRules() : rules;
}

const QVector<TraitRule>& traitRules()
{
    static const QVector<TraitRule> rules = loadTraitRules();
    return rules;
}

QVector<ActiveTraitBonus> activeTraitBonuses(const QHash<QString, int>& counts)
{
    QVector<ActiveTraitBonus> active;
    for (const TraitRule& rule : traitRules()) {
        const int count = counts.value(rule.name);
        const TraitThreshold* selected = nullptr;
        for (const TraitThreshold& threshold : rule.thresholds) {
            if (count >= threshold.count) {
                selected = &threshold;
            }
        }
        if (selected) {
            active.append({rule.name, count, *selected});
        }
    }
    return active;
}

QVector<RoundEvent> defaultRoundEvents()
{
    return {
        {QStringLiteral("elite"), QStringLiteral("精英来袭：本轮敌人属性提升。"), 5, 20, 0},
        {QStringLiteral("harvest"), QStringLiteral("丰收回合：准备阶段额外获得3金币。"), 3, 10, 3},
    };
}

QVector<RoundEvent> loadRoundEvents()
{
    const QString path = projectRelativeFilePath(QStringLiteral("data/events.json"));
    if (path.isEmpty()) {
        return defaultRoundEvents();
    }

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return defaultRoundEvents();
    }

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        return defaultRoundEvents();
    }

    QVector<RoundEvent> events;
    const QJsonArray eventArray = document.object().value(QStringLiteral("events")).toArray();
    for (const QJsonValue& value : eventArray) {
        const QJsonObject object = value.toObject();
        RoundEvent event;
        event.key = object.value(QStringLiteral("key")).toString();
        event.description = object.value(QStringLiteral("description")).toString();
        event.every = object.value(QStringLiteral("every")).toInt(0);
        event.priority = object.value(QStringLiteral("priority")).toInt(0);
        event.goldBonus = object.value(QStringLiteral("goldBonus")).toInt(0);
        if (!event.key.isEmpty() && !event.description.isEmpty() && event.every > 0) {
            events.append(event);
        }
    }
    return events.isEmpty() ? defaultRoundEvents() : events;
}

const QVector<RoundEvent>& roundEvents()
{
    static const QVector<RoundEvent> events = loadRoundEvents();
    return events;
}

RoundEvent roundEventForRound(int round)
{
    RoundEvent selected;
    selected.key = QStringLiteral("none");
    selected.description = QStringLiteral("无");
    selected.every = 0;
    selected.priority = -1;
    selected.goldBonus = 0;

    if (round <= 0) {
        return selected;
    }

    for (const RoundEvent& event : roundEvents()) {
        if (event.every <= 0 || round % event.every != 0 || event.priority < selected.priority) {
            continue;
        }
        selected = event;
    }
    return selected;
}

QVector<EnemyRoundTemplate> defaultEnemyRoundTemplates()
{
    return {
        {QStringLiteral("敌方战士"), 120, 15, 20, 2, 80, 5},
        {QStringLiteral("敌方弓手"), 85, 18, 20, 2, 60, 5},
    };
}

QVector<EnemyRoundTemplate> loadEnemyRoundTemplates()
{
    const QString path = projectRelativeFilePath(QStringLiteral("data/enemy_waves.json"));
    if (path.isEmpty()) {
        return defaultEnemyRoundTemplates();
    }

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return defaultEnemyRoundTemplates();
    }

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        return defaultEnemyRoundTemplates();
    }

    QVector<EnemyRoundTemplate> enemies;
    const QJsonArray enemyArray = document.object().value(QStringLiteral("enemies")).toArray();
    for (const QJsonValue& value : enemyArray) {
        const QJsonObject object = value.toObject();
        EnemyRoundTemplate enemy;
        enemy.name = object.value(QStringLiteral("name")).toString();
        enemy.baseMaxHp = object.value(QStringLiteral("baseMaxHp")).toInt(100);
        enemy.baseAtk = object.value(QStringLiteral("baseAtk")).toInt(10);
        enemy.hpGrowth = object.value(QStringLiteral("hpGrowth")).toInt(0);
        enemy.atkGrowth = object.value(QStringLiteral("atkGrowth")).toInt(0);
        enemy.eliteMaxHpBonus = object.value(QStringLiteral("eliteMaxHpBonus")).toInt(0);
        enemy.eliteAtkBonus = object.value(QStringLiteral("eliteAtkBonus")).toInt(0);
        if (!enemy.name.isEmpty()) {
            enemies.append(enemy);
        }
    }
    return enemies.isEmpty() ? defaultEnemyRoundTemplates() : enemies;
}

const QVector<EnemyRoundTemplate>& enemyRoundTemplates()
{
    static const QVector<EnemyRoundTemplate> enemies = loadEnemyRoundTemplates();
    return enemies;
}

} // namespace

QHash<QString, int> Game::traitCounts() const
{
    QHash<QString, int> counts;
    for (Unit* unit : m_units) {
        if (!unit || unit->owner() != UnitOwner::PlayerCtrl || !unit->isAlive()) {
            continue;
        }

        const QPoint pos = unit->position();
        if (!m_board.isValidPosition(pos) || m_board.getUnitAt(pos) != unit) {
            continue;
        }

        for (const QString& trait : unit->traits()) {
            counts[trait] += 1;
        }
    }
    return counts;
}

void Game::refreshTraitBonuses()
{
    for (Unit* unit : m_units) {
        if (unit) {
            unit->clearTraitBonuses();
        }
    }//遍历所有棋子

    const QVector<ActiveTraitBonus> activeBonuses = activeTraitBonuses(traitCounts());
    int teamAtkBonus = 0;
    for (const ActiveTraitBonus& bonus : activeBonuses) {
        teamAtkBonus += bonus.threshold.teamAtkBonus;
    }

    for (Unit* unit : m_units) {
        if (!unit || unit->owner() != UnitOwner::PlayerCtrl) {
            continue;
        }

        const QPoint pos = unit->position();
        if (!m_board.isValidPosition(pos) || m_board.getUnitAt(pos) != unit) {
            continue;
        }

        int maxHpBonus = 0;
        int atkBonus = teamAtkBonus;
        int rangeBonus = 0;
        int maxManaBonus = 0;
        int manaGainBonus = 0;
        int skillAmpPercent = 0;
        int extraStrikeChance = 0;

        for (const ActiveTraitBonus& bonus : activeBonuses) {
            if (!unit->traits().contains(bonus.name)) {
                continue;
            }

            maxHpBonus += bonus.threshold.traitMaxHpBonus;
            rangeBonus += bonus.threshold.traitRangeBonus;
            maxManaBonus += bonus.threshold.traitMaxManaBonus;
            manaGainBonus += bonus.threshold.traitManaGainBonus;
            skillAmpPercent += bonus.threshold.traitSkillAmpPercent;
            extraStrikeChance = qMax(extraStrikeChance, bonus.threshold.traitExtraStrikeChance);
        }

        unit->setTraitBonuses(maxHpBonus, atkBonus, rangeBonus, maxManaBonus, manaGainBonus, skillAmpPercent,
                              extraStrikeChance);
    }
}

QString Game::activeTraitsText() const
{
    const QHash<QString, int> counts = traitCounts();
    QStringList active;

    for (const ActiveTraitBonus& bonus : activeTraitBonuses(counts)) {
        active << QStringLiteral("%1×%2：%3").arg(bonus.name).arg(bonus.count).arg(bonus.threshold.description);
    }

    return active.isEmpty() ? QStringLiteral("无") : active.join(QStringLiteral("，"));
}

void Game::generateEnemyRound(int round)
{
    auto findEnemyByName = [this](const QString& name) -> Unit* {
        for (Unit* unit : m_units) {
            if (unit && unit->owner() == UnitOwner::EnemyCtrl && unit->name() == name) {
                return unit;
            }
        }
        return nullptr;
    };

    const bool eliteRound = roundEventForRound(round).key == QStringLiteral("elite");
    for (const EnemyRoundTemplate& enemyTemplate : enemyRoundTemplates()) {
        Unit* enemy = findEnemyByName(enemyTemplate.name);
        if (!enemy) {
            enemy = createUnitFromTemplate(enemyTemplate.name, UnitOwner::EnemyCtrl);
            m_units.append(enemy);
        }

        const int roundOffset = qMax(0, round - 1);
        const int eliteHp = eliteRound ? enemyTemplate.eliteMaxHpBonus : 0;
        const int eliteAtk = eliteRound ? enemyTemplate.eliteAtkBonus : 0;
        enemy->setMaxHp(enemyTemplate.baseMaxHp + roundOffset * enemyTemplate.hpGrowth + eliteHp);
        enemy->setHp(enemy->maxHp());
        enemy->setAtk(enemyTemplate.baseAtk + roundOffset * enemyTemplate.atkGrowth + eliteAtk);
        enemy->setMana(0);
    }
}

QString Game::currentEventForRound(int round) const
{
    return roundEventForRound(round).description;
}

void Game::updateRoundEvent()
{
    m_currentEvent = currentEventForRound(m_player.currentRound());
    if (m_currentEvent == QStringLiteral("无") || m_eventRewardRound == m_player.currentRound()) {
        return;
    }

    m_eventRewardRound = m_player.currentRound();
    addLog(QStringLiteral("触发事件：%1").arg(m_currentEvent));

    const RoundEvent event = roundEventForRound(m_player.currentRound());
    if (event.goldBonus > 0) {
        m_player.setGold(m_player.gold() + event.goldBonus);
        addLog(QStringLiteral("事件奖励：金币+%1。").arg(event.goldBonus));
        checkAchievements();
    }
}
