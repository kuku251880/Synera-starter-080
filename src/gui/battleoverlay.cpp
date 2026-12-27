#include "battleoverlay.h"
#include "core/gameconstants.h"
#include <QGraphicsScene>
#include <QGraphicsTextItem>
#include <QPainter>
#include <QRandomGenerator>
#include <QTimer>
#include <QVariantAnimation>
#include <cmath>

BattleOverlay::BattleOverlay(QGraphicsScene* scene) : m_bounds(scene->sceneRect())
{
    setZValue(5.0);
    scene->addItem(this);
}

void BattleOverlay::paint(QPainter* painter, const QStyleOptionGraphicsItem*, QWidget*)
{
    painter->fillRect(m_bounds, QColor(0, 0, 0, m_opacity));
}

void BattleOverlay::finish()
{
    hide();
    deleteLater();
    emit finished();
}

void BattleOverlay::showCountdown()
{
    auto* label = new QGraphicsTextItem(this);
    label->setDefaultTextColor(QColor(255, 218, 107));
    const auto display = [this, label](int value) {
        QFont font;
        font.setBold(true);
        font.setPointSize(value ? 64 : 36);
        label->setFont(font);
        label->setPlainText(value ? QString::number(value) : QStringLiteral("战斗开始!"));
        label->setPos(m_bounds.center() - label->boundingRect().center());
    };
    display(3);
    QTimer::singleShot(700, this, [display] { display(2); });
    QTimer::singleShot(1400, this, [display] { display(1); });
    QTimer::singleShot(2100, this, [display] { display(0); });
    QTimer::singleShot(2500, this, &BattleOverlay::finish);
}

void BattleOverlay::showResult(bool playerWon, int interest, int streakBonus, const QString& reward)
{
    m_opacity = 150;
    const QPointF center = m_bounds.center();
    QRectF cardRect(0, 0, 340, 240);
    cardRect.moveCenter(center);
    auto* card = new QGraphicsRectItem(cardRect, this);
    card->setPen(QPen(QColor(255, 218, 107, 200), 2.5));
    card->setBrush(QColor(25, 20, 35, 240));
    card->setTransformOriginPoint(center);

    QStringList lines;
    if (playerWon) {
        lines << QStringLiteral("★  胜  利  ★");
        lines << QStringLiteral("基础奖励  +%1").arg(GameConstants::kVictoryGold);
        if (interest > 0)   lines << QStringLiteral("利息       +%1").arg(interest);
        if (streakBonus > 0) lines << QStringLiteral("连胜奖金  +%1").arg(streakBonus);
        lines << QStringLiteral("装备掉落  %1").arg(reward);
    } else {
        lines << QStringLiteral("●  失  败  ●");
        lines << QStringLiteral("生命 -%1").arg(GameConstants::kHpLossOnDefeat);
        lines << QStringLiteral("基础金币  +%1").arg(GameConstants::kLossGold);
        if (interest > 0)   lines << QStringLiteral("利息       +%1").arg(interest);
        if (streakBonus > 0) lines << QStringLiteral("连败补偿  +%1").arg(streakBonus);
    }

    const QColor titleColor = playerWon ? QColor(255, 218, 107) : QColor(230, 92, 92);
    const QColor detailColor(210, 210, 210);

    QString html = QStringLiteral(
        "<div style='text-align:center; font-size:32pt; font-weight:bold; color:%1; margin-bottom:12px;'>%2</div>")
        .arg(titleColor.name(), lines.at(0).toHtmlEscaped());

    for (int i = 1; i < lines.size(); ++i) {
        html += QStringLiteral(
            "<div style='text-align:center; color:%1; font-size:14pt; margin-top:3px;'>%2</div>")
            .arg(detailColor.name(), lines.at(i).toHtmlEscaped());
    }

    auto* label = new QGraphicsTextItem(this);
    label->setHtml(html);
    label->setTextWidth(cardRect.width() - 20);
    label->setPos(center - label->boundingRect().center());

    struct Particle {
        QGraphicsEllipseItem* dot;
        QPointF direction;
        qreal start;
        qreal distance;
    };
    QVector<Particle> particles;
    auto* rng = QRandomGenerator::global();
    for (int i = 0; i < 40; ++i) {
        auto* dot = new QGraphicsEllipseItem(-3, -3, 6, 6, this);
        dot->setPen(Qt::NoPen);
        dot->setBrush(titleColor);
        const qreal angle = 2.0 * std::acos(-1.0) * rng->generateDouble();
        particles.append({dot, QPointF(std::cos(angle), std::sin(angle)), rng->bounded(60.0),
                          qreal(rng->bounded(40, 120))});
    }

    auto* animation = new QVariantAnimation(this);
    animation->setDuration(480);
    animation->setEasingCurve(QEasingCurve::OutCubic);
    connect(animation, &QVariantAnimation::valueChanged, this, [=](const QVariant& value) {
        const qreal progress = value.toReal();
        card->setScale(0.6 + 0.4 * progress);
        label->setOpacity(progress);
        for (const Particle& p : particles) {
            p.dot->setPos(center + p.direction * (p.start + p.distance * progress));
            p.dot->setOpacity(0.8 * progress);
        }
    });
    animation->setStartValue(0.0);
    animation->setEndValue(1.0);
    animation->start();
    QTimer::singleShot(2800, this, &BattleOverlay::finish);
}
