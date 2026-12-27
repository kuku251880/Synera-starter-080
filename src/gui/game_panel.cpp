#include "core/game.h"
#include <QGraphicsTextItem>

namespace {
LogCategory inferLogCategory(const QString& message)
{
    if (message.contains(QStringLiteral("保存")) || message.contains(QStringLiteral("读取"))) {
        return LogCategory::SaveLoad;
    }
    if (message.contains(QStringLiteral("释放"))) {
        return LogCategory::Skill;
    }
    if (message.contains(QStringLiteral("攻击")) || message.contains(QStringLiteral("伤害")) ||
        message.contains(QStringLiteral("阵亡")) || message.contains(QStringLiteral("胜利")) ||
        message.contains(QStringLiteral("失败"))) {
        return LogCategory::Combat;
    }
    if (message.contains(QStringLiteral("金币")) || message.contains(QStringLiteral("购买")) ||
        message.contains(QStringLiteral("刷新商店")) || message.contains(QStringLiteral("升级"))) {
        return LogCategory::Economy;
    }
    if (message.contains(QStringLiteral("羁绊")) || message.contains(QStringLiteral("成就"))) {
        return LogCategory::Trait;
    }
    return LogCategory::System;
}

QString logCategoryText(LogCategory category)
{
    switch (category) {
    case LogCategory::System:
        return QStringLiteral("系统");
    case LogCategory::Combat:
        return QStringLiteral("战斗");
    case LogCategory::Skill:
        return QStringLiteral("技能");
    case LogCategory::Economy:
        return QStringLiteral("经济");
    case LogCategory::SaveLoad:
        return QStringLiteral("存档");
    case LogCategory::Trait:
        return QStringLiteral("羁绊");
    }
    return QStringLiteral("系统");
}

QString logCategoryColor(LogCategory category)
{
    switch (category) {
    case LogCategory::System:
        return QStringLiteral("#9fa6b2");
    case LogCategory::Combat:
        return QStringLiteral("#f08c74");
    case LogCategory::Skill:
        return QStringLiteral("#a78bfa");
    case LogCategory::Economy:
        return QStringLiteral("#ffd36a");
    case LogCategory::SaveLoad:
        return QStringLiteral("#58c28d");
    case LogCategory::Trait:
        return QStringLiteral("#64d2ff");
    }
    return QStringLiteral("#9fa6b2");
}
} // namespace

void Game::addLog(const QString& message, LogCategory category)
{
    if (message.isEmpty()) {
        return;
    }

    const LogCategory inferredCategory = inferLogCategory(message);
    m_logs.prepend({message, category == LogCategory::System ? inferredCategory : category});
    while (m_logs.size() > GameConstants::kMaxLogCount) {
        m_logs.removeLast();
    }
    updateInfoPanel();
}

QString Game::phaseName() const
{
    switch (m_phase) {
    case GamePhase::Prepare:
        return QStringLiteral("准备");
    case GamePhase::PreCombat:
        return QStringLiteral("准备战斗");
    case GamePhase::Combat:
        return QStringLiteral("战斗");
    case GamePhase::PostCombat:
        return QStringLiteral("战斗结束");
    case GamePhase::Resolve:
        return QStringLiteral("结算");
    case GamePhase::GameOver:
        return QStringLiteral("本局结束");
    }
    return QStringLiteral("未知");
}

QString Game::stateName(UnitState state) const
{
    switch (state) {
    case UnitState::Idle:
        return QStringLiteral("待机");
    case UnitState::Moving:
        return QStringLiteral("移动");
    case UnitState::Attacking:
        return QStringLiteral("攻击");
    case UnitState::Casting:
        return QStringLiteral("施法");
    case UnitState::Dead:
        return QStringLiteral("死亡");
    }
    return QStringLiteral("未知");
}

QString Game::skillName(SkillType skillType) const
{
    std::unique_ptr<Skill> skill = createSkill(skillType);
    return skill->name();
}

void Game::updateInfoPanel()
{
    if (!m_leftInfoPanel || !m_infoPanel) {
        return;
    }

    auto safe = [](const QString& value) { return value.toHtmlEscaped(); };
    auto badge = [](const QString& text, const QString& color) {
        return QStringLiteral("<span style='color:%1; font-weight:700;'>%2</span>").arg(color, text.toHtmlEscaped());
    };
    auto metric = [](const QString& label, const QString& value, const QString& color) {
        return QStringLiteral("<td width='50%' style='padding:3px 5px;'>"
                              "<span style='color:#9fa6b2;'>%1</span><br/>"
                              "<span style='color:%3; font-size:12pt; font-weight:700;'>%2</span>"
                              "</td>")
            .arg(label.toHtmlEscaped(), value.toHtmlEscaped(), color);
    };
    auto section = [](const QString& title, const QString& body, const QString& accentColor) {
        return QStringLiteral(
                   "<table width='100%' cellspacing='0' cellpadding='0' "
                   "style='margin-top:7px; border:1px solid #434852;'>"
                   "<tr><td bgcolor='#30343c' style='padding:4px 6px; color:%3; font-weight:700;'>%1</td></tr>"
                   "<tr><td bgcolor='#24272d' style='padding:6px;'>%2</td></tr>"
                   "</table>")
            .arg(title.toHtmlEscaped(), body, accentColor);
    };

    const Unit* selected = findUnitById(m_selectedUnitId);
    QString selectedHtml = QStringLiteral("<span style='color:#8f96a3;'>点击一个己方单位来选中（装备/出售）</span>");

    if (selected) {
        const QString ownerText =
            selected->owner() == UnitOwner::PlayerCtrl ? QStringLiteral("己方") : QStringLiteral("敌方");
        const QString ownerColor =
            selected->owner() == UnitOwner::PlayerCtrl ? QStringLiteral("#8fb3ff") : QStringLiteral("#ff918f");
        QStringList bonusParts;
        if (selected->traitSkillAmpPercent() > 0) {
            bonusParts << badge(QStringLiteral("技能+%1%").arg(selected->traitSkillAmpPercent()),
                                QStringLiteral("#d9b8ff"));
        }
        if (selected->traitExtraStrikeChance() > 0) {
            bonusParts << badge(QStringLiteral("连击%1%").arg(selected->traitExtraStrikeChance()),
                                QStringLiteral("#ffd36a"));
        }
        if (selected->traitManaGainBonus() > 0) {
            bonusParts << badge(QStringLiteral("回蓝+%1").arg(selected->traitManaGainBonus()),
                                QStringLiteral("#7dc7ff"));
        }

        QStringList selectedRows;
        selectedRows << QStringLiteral("<tr>%1%2</tr>")
                            .arg(metric(QStringLiteral("生命"),
                                        QStringLiteral("%1/%2").arg(selected->hp()).arg(selected->maxHp()),
                                        QStringLiteral("#80d98f")),
                                 metric(QStringLiteral("法力"),
                                        QStringLiteral("%1/%2").arg(selected->mana()).arg(selected->maxMana()),
                                        QStringLiteral("#78b9ff")));
        selectedRows << QStringLiteral("<tr>%1%2</tr>")
                            .arg(metric(QStringLiteral("攻击"), QString::number(selected->atk()),
                                        QStringLiteral("#ffd36a")),
                                 metric(QStringLiteral("射程"), QString::number(selected->range()),
                                        QStringLiteral("#d8dce4")));

        selectedHtml =
            QStringLiteral("<div style='font-size:11pt; font-weight:700;'>%1 "
                           "<span style='color:%2; font-size:9pt;'>%3</span></div>"
                           "<div style='color:#aeb5c1; margin-top:2px;'>%4星 · %5 · %6</div>"
                           "<table width='100%' cellspacing='0' cellpadding='0' style='margin-top:5px;'>%7</table>"
                           "<div style='margin-top:4px; color:#aeb5c1;'>羁绊：%8</div>"
                           "<div style='margin-top:2px; color:#aeb5c1;'>加成：%9</div>"
                           "<div style='margin-top:2px; color:#aeb5c1;'>装备：%10</div>")
                .arg(safe(selected->name()), ownerColor, safe(ownerText), QString::number(selected->starLevel()),
                     safe(stateName(selected->state())), safe(skillName(selected->skillType())),
                     selectedRows.join(QString()), safe(selected->traits().join(QStringLiteral("，"))),
                     bonusParts.isEmpty() ? QStringLiteral("<span style='color:#8f96a3;'>无</span>")
                                          : bonusParts.join(QStringLiteral("，")),
                     selected->equipmentNames().isEmpty()
                         ? QStringLiteral("<span style='color:#8f96a3;'>无</span>")
                         : safe(selected->equipmentNames().join(QStringLiteral("，"))));
    }

    int benchUsed = 0;
    for (Unit* unit : m_benchSlots) {
        if (unit) {
            ++benchUsed;
        }
    }

    QStringList shopRows;
    for (int i = 0; i < GameConstants::kShopSlotCount; ++i) {
        const QString unitName = m_shopSlots.at(i);
        const QString slotText =
            unitName.isEmpty()
                ? QStringLiteral("<span style='color:#8f96a3;'>已售出</span>")
               : QStringLiteral("<span style='color:#f2f4f8;'>%1</span> <span style='color:#ffd36a;'>%2金</span>")
                      .arg(safe(unitName))
                      .arg(GameConstants::kUnitCost);
        shopRows << QStringLiteral("<tr><td width='22' style='color:#9fa6b2;'>%1.</td>"
                                   "<td style='padding:2px 0;'>%2</td></tr>")
                        .arg(i + 1)
                        .arg(slotText);
    }

    QStringList equipmentLines;
    for (const Equipment& equipment : m_equipmentPool) {
        equipmentLines << QStringLiteral(
                              "%1 <span style='color:%2;'>[%3]</span> <span style='color:#9fa6b2;'>%4</span>")
                              .arg(safe(equipment.name()), equipment.rarityColor(), safe(equipment.rarity()),
                                   safe(equipment.description()));
    }
    QStringList visibleEquipment = equipmentLines.mid(0, 3);
    if (equipmentLines.size() > visibleEquipment.size()) {
        visibleEquipment << QStringLiteral("<span style='color:#8f96a3;'>还有%1件...</span>")
                                .arg(equipmentLines.size() - visibleEquipment.size());
    }

    QStringList visibleAchievements = m_achievements.mid(0, 4);
    for (QString& achievement : visibleAchievements) {
        achievement = safe(achievement);
    }
    if (m_achievements.size() > visibleAchievements.size()) {
        visibleAchievements << QStringLiteral("<span style='color:#8f96a3;'>还有%1项...</span>")
                                   .arg(m_achievements.size() - visibleAchievements.size());
    }
    const QString achievementsText = visibleAchievements.isEmpty()
                                         ? QStringLiteral("<span style='color:#8f96a3;'>无</span>")
                                         : visibleAchievements.join(QStringLiteral("，"));

    QStringList visibleLogs;
    const int visibleLogCount = qMin(5, m_logs.size());
    for (int i = 0; i < visibleLogCount; ++i) {
        const GameLog& log = m_logs.at(i);
        visibleLogs << QStringLiteral("<span style='color:%1; font-weight:700;'>[%2]</span> %3")
                           .arg(logCategoryColor(log.category), safe(logCategoryText(log.category)), safe(log.message));
    }
    const QString logsText = visibleLogs.isEmpty()
                                 ? QStringLiteral("<span style='color:#8f96a3;'>暂无</span>")
                                 : QStringLiteral("<div style='line-height:125%; color:#c4cad4;'>%1</div>")
                                       .arg(visibleLogs.join(QStringLiteral("<br/>")));

    QString phaseColor = QStringLiteral("#a78bfa");
    if (m_phase == GamePhase::Prepare) {
        phaseColor = QStringLiteral("#58c28d");
    } else if (m_phase == GamePhase::Combat) {
        phaseColor = QStringLiteral("#e0a447");
    } else if (m_phase == GamePhase::GameOver) {
        phaseColor = QStringLiteral("#ff918f");
    }
    const QString resultColor = (m_phase == GamePhase::Combat || m_phase == GamePhase::PreCombat)
        ? QStringLiteral("#f1d18a") : QStringLiteral("#d9dde6");

    const QString globalBody =
        QStringLiteral("<table width='100%' cellspacing='0' cellpadding='0'>"
                       "<tr>%1%2</tr>"
                       "</table>"
                       "<div style='margin-top:5px; color:%3;'>%4</div>"
                       "<div style='margin-top:2px; color:#9fa6b2;'>事件：%5</div>")
            .arg(metric(QStringLiteral("阶段"), phaseName(), phaseColor),
                 metric(QStringLiteral("轮次"), QString::number(m_player.currentRound()), QStringLiteral("#d8dce4")),
                 resultColor, safe(m_lastResult), safe(m_currentEvent));

    const QString playerMetrics =
        QStringLiteral("<table width='100%' cellspacing='0' cellpadding='0'>"
                       "<tr>%1%2</tr>"
                       "<tr>%3%4</tr>"
                       "<tr>%5%6</tr>"
                       "</table>")
            .arg(metric(QStringLiteral("生命"), QString::number(m_player.hp()), QStringLiteral("#ff918f")),
                 metric(QStringLiteral("金币"), QString::number(m_player.gold()), QStringLiteral("#ffd36a")),
                 metric(QStringLiteral("等级"), QString::number(m_player.level()), QStringLiteral("#d8dce4")),
                 metric(QStringLiteral("轮次"), QString::number(m_player.currentRound()), QStringLiteral("#d8dce4")),
                 metric(QStringLiteral("上阵"),
                        QStringLiteral("%1/%2").arg(playerBoardUnitCount()).arg(m_player.populationLimit()),
                        QStringLiteral("#8fb3ff")),
                 metric(QStringLiteral("备战区"), QStringLiteral("%1/%2").arg(benchUsed).arg(m_benchSlotCount),
                        QStringLiteral("#8fd9a2")));

    const QString economyBody =
        QStringLiteral("<div style='color:#aeb5c1;'>利息 <span style='color:#ffd36a;'>+%1</span> · 连胜/连败 "
                       "<span style='color:#f2f4f8;'>%2/%3</span></div>"
                       "<table width='100%' cellspacing='0' cellpadding='0' style='margin-top:4px;'>%4</table>"
                       "<div style='margin-top:5px; color:#aeb5c1;'>羁绊（仅棋盘）：%5</div>"
                       "<div style='margin-top:2px; color:#aeb5c1;'>装备池：%6</div>"
                       "<div style='margin-top:2px; color:#aeb5c1;'>成就：%7</div>")
            .arg(interestGold())
            .arg(m_player.winStreak())
            .arg(m_player.lossStreak())
            .arg(shopRows.join(QString()))
            .arg(safe(activeTraitsText()))
            .arg(visibleEquipment.isEmpty() ? QStringLiteral("<span style='color:#8f96a3;'>无</span>")
                                            : visibleEquipment.join(QStringLiteral("，")))
            .arg(achievementsText);

    const QString leftHtml = QStringLiteral("<html><body style='font-family:\"Microsoft YaHei\",\"Segoe "
                                            "UI\",sans-serif; font-size:9pt; color:#eef1f6;'>"
                                            "%1"
                                            "%2"
                                            "</body></html>")
                                 .arg(section(QStringLiteral("全局"), globalBody, phaseColor),
                                      section(QStringLiteral("玩家状态"), playerMetrics, QStringLiteral("#8fb3ff")));

    const QString rightHtml = QStringLiteral("<html><body style='font-family:\"Microsoft YaHei\",\"Segoe "
                                             "UI\",sans-serif; font-size:9pt; color:#eef1f6;'>"
                                             "%1"
                                             "%2"
                                             "%3"
                                             "</body></html>")
                                  .arg(section(QStringLiteral("运营"), economyBody, QStringLiteral("#ffd36a")),
                                       section(QStringLiteral("最近日志"), logsText, QStringLiteral("#8fd9a2")),
                                       section(QStringLiteral("选中单位"), selectedHtml, QStringLiteral("#c8b6ff")));

    m_leftInfoPanel->setHtml(leftHtml);
    m_infoPanel->setHtml(rightHtml);
}
