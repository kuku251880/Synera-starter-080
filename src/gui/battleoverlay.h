#pragma once

#include <QGraphicsObject>

// 倒计时和结算卡片随场景销毁，所有延迟回调都以浮层为上下文。
class BattleOverlay final : public QGraphicsObject
{
    Q_OBJECT

public:
    explicit BattleOverlay(QGraphicsScene* scene);
    void showCountdown();
    void showResult(bool won, int interest, int streakBonus, const QString& reward);

    QRectF boundingRect() const override { return m_bounds; }
    void paint(QPainter* painter, const QStyleOptionGraphicsItem*, QWidget*) override;

signals:
    void finished();

private:
    void finish();
    QRectF m_bounds;
    int m_opacity = 120;
};
