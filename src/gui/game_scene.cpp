#include "core/game.h"
#include "griditem.h"
#include "unititem.h"
#include <QGraphicsRectItem>
#include <QGraphicsScene>
#include <QGraphicsTextItem>
#include <QtMath>

namespace {
constexpr qreal kZGrid = 0.0;
constexpr qreal kZUnit = 1.0;
constexpr qreal kZDraggingUnit = 2.0;
} // namespace

void Game::handleDragStarted(int unitId, const QPoint& sourceGrid, const QPointF&)
{
    if (m_phase != GamePhase::Prepare) {
        return;
    }

    Unit* unit = findUnitById(unitId);
    if (!unit || unit->owner() != UnitOwner::PlayerCtrl || unitAtGrid(sourceGrid) != unit) {
        return;
    }

    m_dragActive = true;
    m_activeUnitId = unitId;
    m_sourceGrid = sourceGrid;

    UnitItem* item = findUnitItem(unitId);
    if (item) {
        item->setZValue(kZDraggingUnit);
    }

    showDropHints(unitId, sourceGrid, QPoint(-1, -1));
}

void Game::handleDragMoved(int unitId, const QPoint&, const QPointF& scenePos)
{
    if (!m_dragActive) {
        return;
    }

    const QPoint target = worldToGrid(scenePos);
    showDropHints(unitId, m_sourceGrid, target);

    // Highlight sell zone when dragging over it
    if (m_sellZoneItem) {
        const bool overSellZone = m_sellZoneRect.contains(scenePos);
        m_sellZoneItem->setBrush(QBrush(overSellZone
            ? QColor(180, 40, 40, 220)
            : QColor(60, 25, 25, 180)));
        m_sellZoneItem->setPen(QPen(overSellZone
            ? QColor(255, 80, 80)
            : QColor(180, 60, 60), 2));

        // Update sell zone text with unit price when hovering
        if (m_sellZoneText) {
            if (overSellZone) {
                Unit* draggedUnit = findUnitById(unitId);
                if (draggedUnit) {
                    const int price = GameConstants::kUnitCost * draggedUnit->starLevel();
                    m_sellZoneText->setPlainText(
                        QStringLiteral("出售 %1 可获得 %2 金币").arg(draggedUnit->name()).arg(price));
                    const QRectF tr = m_sellZoneText->boundingRect();
                    m_sellZoneText->setPos(m_sellZoneRect.center().x() - tr.width() / 2,
                                           m_sellZoneRect.center().y() - tr.height() / 2);
                }
            } else {
                m_sellZoneText->setPlainText(QStringLiteral("将角色拖动到此处来出售"));
                const QRectF tr = m_sellZoneText->boundingRect();
                m_sellZoneText->setPos(m_sellZoneRect.center().x() - tr.width() / 2,
                                       m_sellZoneRect.center().y() - tr.height() / 2);
            }
        }
    }
}

void Game::handleDropCommand(int unitId, const QPoint&, const QPointF& scenePos)
{
    if (!m_dragActive) {
        return;
    }

    // Sell zone drop: sell the dragged unit
    if (m_sellZoneRect.contains(scenePos)) {
        clearGridHighlights();

        UnitItem* item = findUnitItem(m_activeUnitId);
        if (item) {
            item->setZValue(kZUnit);
        }

        m_dragActive = false;
        m_activeUnitId = -1;
        m_sourceGrid = QPoint(-1, -1);

        sellSelectedUnit(unitId);
        syncFromBoard();
        return;
    }

    const QPoint target = worldToGrid(scenePos);

    clearGridHighlights();
    if (canApplyDrop(unitId, m_sourceGrid, target)) {
        applyDrop(unitId, m_sourceGrid, target);
    }

    UnitItem* item = findUnitItem(m_activeUnitId);
    if (item) {
        item->setZValue(kZUnit);
    }

    m_dragActive = false;
    m_activeUnitId = -1;
    m_sourceGrid = QPoint(-1, -1);

    syncFromBoard();
}

void Game::handleUnitSelected(int unitId)
{
    if (!findUnitById(unitId)) {
        return;
    }

    m_selectedUnitId = unitId;
    for (UnitItem* item : m_unitItems) {
        if (item) {
            item->setSelectedActive(item->unitId() == m_selectedUnitId);
        }
    }
    updateInfoPanel();
}

GridItem* Game::findGridItem(const QPoint& gridPos) const
{
    for (GridItem* item : m_gridItems) {
        if (item && item->gridPos() == gridPos) {
            return item;
        }
    }
    return nullptr;
}

UnitItem* Game::findUnitItem(int unitId) const
{
    auto it = m_unitItemById.find(unitId);
    if (it == m_unitItemById.end()) {
        return nullptr;
    }
    return it->second;
}

void Game::clearGridHighlights()
{
    for (GridItem* item : m_gridItems) {
        if (!item) {
            continue;
        }
        item->setHoverActive(false);
        item->setDropActive(false);
    }
}

void Game::showDropHints(int unitId, const QPoint& source, const QPoint& hoverTarget)
{
    clearGridHighlights();

    for (GridItem* item : m_gridItems) {
        if (!item) {
            continue;
        }

        if (canApplyDrop(unitId, source, item->gridPos())) {
            item->setDropActive(true);
        }
    }

    GridItem* hovered = findGridItem(hoverTarget);
    if (hovered) {
        hovered->setHoverActive(true);
    }
}

void Game::clearScene()
{
    m_scene->clear();
    m_leftInfoPanel = nullptr;
    m_infoPanel = nullptr;
    m_sellZoneItem = nullptr;
    m_sellZoneText = nullptr;
    m_gridItems.clear();
    m_unitItems.clear();
    m_unitItemById.clear();
}

void Game::buildScene()
{
    clearScene();

    QRectF totalBounds;
    bool first = true;
    for (int row = 0; row < Board::ROWS; ++row) {
        for (int col = 0; col < Board::COLS; ++col) {
            GridItem* gridItem = new GridItem(row, col, cellRectPolygon(row, col));
            gridItem->setZValue(kZGrid);
            gridItem->setBaseColor(row < Board::ROWS / 2 ? QColor(80, 60, 60) : QColor(60, 60, 80));

            m_scene->addItem(gridItem);
            m_gridItems.push_back(gridItem);

            const QRectF bounds = gridItem->boundingRect();
            totalBounds = first ? bounds : totalBounds.united(bounds);
            first = false;
        }
    }

    for (int slot = 0; slot < m_benchSlotCount; ++slot) {
        GridItem* benchItem = new GridItem(Board::ROWS, slot, benchCellPolygon(slot));
        benchItem->setZValue(kZGrid);
        benchItem->setBaseColor(QColor(58, 78, 62));

        m_scene->addItem(benchItem);
        m_gridItems.push_back(benchItem);

        const QRectF bounds = benchItem->boundingRect();
        totalBounds = first ? bounds : totalBounds.united(bounds);
        first = false;
    }

    QFont labelFont;
    labelFont.setPointSize(10);
    labelFont.setBold(true);

    QGraphicsTextItem* enemyLabel = m_scene->addText(QStringLiteral("敌方半场"), labelFont);
    enemyLabel->setDefaultTextColor(QColor(230, 170, 170));
    enemyLabel->setZValue(kZGrid + 0.1);
    enemyLabel->setPos(0, -34);

    QGraphicsTextItem* playerLabel = m_scene->addText(QStringLiteral("玩家半场"), labelFont);
    playerLabel->setDefaultTextColor(QColor(170, 190, 255));
    playerLabel->setZValue(kZGrid + 0.1);
    playerLabel->setPos(0, gridToWorld(Board::ROWS / 2, 0).y() - 34);

    QGraphicsTextItem* benchLabel = m_scene->addText(QStringLiteral("备战区"), labelFont);
    benchLabel->setDefaultTextColor(QColor(170, 230, 180));
    benchLabel->setZValue(kZGrid + 0.1);
    benchLabel->setPos(0, benchToWorld(0).y() - 54);

    const QRectF leftPanelRect(-320.0, -40.0, 290.0, 360.0);
    QGraphicsRectItem* leftPanelBack =
        m_scene->addRect(leftPanelRect, QPen(QColor(88, 92, 100), 1), QBrush(QColor(29, 31, 36, 232)));
    leftPanelBack->setZValue(kZGrid + 0.05);

    QFont panelFont = labelFont;
    panelFont.setPointSize(9);
    panelFont.setBold(false);
    m_leftInfoPanel = m_scene->addText(QString(), panelFont);
    m_leftInfoPanel->setDefaultTextColor(QColor(235, 235, 235));
    m_leftInfoPanel->setTextWidth(leftPanelRect.width() - 24.0);
    m_leftInfoPanel->setZValue(kZGrid + 0.1);
    m_leftInfoPanel->setPos(leftPanelRect.left() + 12.0, leftPanelRect.top() + 10.0);

    const qreal panelX = gridToWorld(0, Board::COLS - 1).x() + 96.0;
    const QRectF panelRect(panelX, -40.0, 400.0, 700.0);
    QGraphicsRectItem* panelBack =
        m_scene->addRect(panelRect, QPen(QColor(88, 92, 100), 1), QBrush(QColor(29, 31, 36, 232)));
    panelBack->setZValue(kZGrid + 0.05);

    m_infoPanel = m_scene->addText(QString(), panelFont);
    m_infoPanel->setDefaultTextColor(QColor(235, 235, 235));
    m_infoPanel->setTextWidth(panelRect.width() - 24.0);
    m_infoPanel->setZValue(kZGrid + 0.1);
    m_infoPanel->setPos(panelRect.left() + 12.0, panelRect.top() + 10.0);
    updateInfoPanel();
    totalBounds = totalBounds.united(leftPanelRect).united(panelRect);

    for (Unit* unit : m_units) {
        UnitItem* unitItem = new UnitItem(unit);
        unitItem->setZValue(kZUnit);
        m_scene->addItem(unitItem);
        m_unitItems.push_back(unitItem);
        m_unitItemById[unit->id()] = unitItem;

        connect(unitItem, &UnitItem::unitSelected, this, &Game::handleUnitSelected);
        connect(unitItem, &UnitItem::dragStarted, this, &Game::handleDragStarted);
        connect(unitItem, &UnitItem::dragMoved, this, &Game::handleDragMoved);
        connect(unitItem, &UnitItem::dragDropped, this, &Game::handleDropCommand);
    }

    // Sell zone: drag-to-sell area aligned with left panel
    {
        const qreal pitch = m_cellSize + m_cellGap;
        const qreal zoneY = leftPanelRect.bottom() + 8 + 3.0 * pitch;
        m_sellZoneRect = QRectF(leftPanelRect.left(), zoneY, leftPanelRect.width(), 2.0 * pitch);
        QPen sellPen(QColor(180, 60, 60), 2);
        QBrush sellBrush(QColor(60, 25, 25, 180));
        m_sellZoneItem = m_scene->addRect(m_sellZoneRect, sellPen, sellBrush);
        m_sellZoneItem->setZValue(kZGrid + 0.05);

        QFont sellFont;
        sellFont.setPointSize(10);
        sellFont.setBold(false);
        m_sellZoneText = m_scene->addText(QStringLiteral("将角色拖动到此处来出售"), sellFont);
        m_sellZoneText->setDefaultTextColor(QColor(200, 100, 100));
        const QRectF textRect = m_sellZoneText->boundingRect();
        m_sellZoneText->setPos(m_sellZoneRect.center().x() - textRect.width() / 2,
                         m_sellZoneRect.center().y() - textRect.height() / 2);
        m_sellZoneText->setZValue(kZGrid + 0.1);
        totalBounds = totalBounds.united(m_sellZoneRect);
    }

    m_scene->setSceneRect(totalBounds.adjusted(-40, -40, 40, 40));
}

void Game::syncFromBoard()
{
    clearGridHighlights();

    for (UnitItem* item : m_unitItems) {
        if (!item || !item->unit()) {
            continue;
        }

        item->setDragEnabled(m_phase == GamePhase::Prepare && item->unit()->owner() == UnitOwner::PlayerCtrl);
        item->setSelectedActive(item->unitId() == m_selectedUnitId);

        const QPoint pos = item->unit()->position();
        if (!m_board.isValidPosition(pos) || m_board.getUnitAt(pos) != item->unit()) {
            if (item->unit()->state() == UnitState::Dead && m_board.isValidPosition(pos)) {
                if (item->deathAnimationFinished()) {
                    item->setVisible(false);
                    continue;
                }

                item->setVisible(true);
                item->setGridPos(pos);
                item->setPos(gridToWorld(pos.y(), pos.x()));
                item->setZValue(kZUnit - 0.1);
                continue;
            }

            const int benchSlot = benchIndexOf(item->unit());
            if (benchSlot < 0) {
                item->setVisible(false);
                continue;
            }

            item->setVisible(true);
            item->setGridPos(QPoint(benchSlot, Board::ROWS));
            item->setPos(benchToWorld(benchSlot));
            item->setZValue(kZUnit);
            continue;
        }

        item->setVisible(true);
        item->setGridPos(pos);
        item->setPos(gridToWorld(pos.y(), pos.x()));
        item->setZValue(kZUnit);
    }

    updateInfoPanel();
}

QPointF Game::gridToWorld(int row, int col) const
{
    const qreal pitch = m_cellSize + m_cellGap;
    const qreal x = col * pitch + m_cellSize * 0.5;
    const qreal y = row * pitch + m_cellSize * 0.5;
    return QPointF(x, y);
}

QPointF Game::benchToWorld(int slot) const
{
    const qreal pitch = m_cellSize + m_cellGap;
    const qreal x = slot * pitch + m_cellSize * 0.5;
    const qreal y = m_rows * pitch + m_benchGap + m_cellSize * 0.5;
    return QPointF(x, y);
}

QPoint Game::worldToGrid(const QPointF& world) const
{
    const qreal pitch = m_cellSize + m_cellGap;
    const int col = qFloor(world.x() / pitch);
    const int row = qFloor(world.y() / pitch);
    const QPoint gridPos(col, row);

    if (m_board.isValidPosition(gridPos)) {
        const QPointF center = gridToWorld(row, col);
        const QRectF cellRect(center.x() - m_cellSize * 0.5, center.y() - m_cellSize * 0.5, m_cellSize, m_cellSize);
        if (cellRect.contains(world)) {
            return gridPos;
        }
    }

    for (int slot = 0; slot < m_benchSlotCount; ++slot) {
        const QPointF center = benchToWorld(slot);
        const QRectF cellRect(center.x() - m_cellSize * 0.5, center.y() - m_cellSize * 0.5, m_cellSize, m_cellSize);
        if (cellRect.contains(world)) {
            return QPoint(slot, Board::ROWS);
        }
    }

    return QPoint(-1, -1);
}

QPolygonF Game::cellRectPolygon(int row, int col) const
{
    const QPointF center = gridToWorld(row, col);
    QPolygonF poly;
    poly.reserve(4);

    const qreal half = m_cellSize * 0.5;
    poly.append(QPointF(center.x() - half, center.y() - half));
    poly.append(QPointF(center.x() + half, center.y() - half));
    poly.append(QPointF(center.x() + half, center.y() + half));
    poly.append(QPointF(center.x() - half, center.y() + half));

    return poly;
}

QPolygonF Game::benchCellPolygon(int slot) const
{
    const QPointF center = benchToWorld(slot);
    QPolygonF poly;
    poly.reserve(4);

    const qreal half = m_cellSize * 0.5;
    poly.append(QPointF(center.x() - half, center.y() - half));
    poly.append(QPointF(center.x() + half, center.y() - half));
    poly.append(QPointF(center.x() + half, center.y() + half));
    poly.append(QPointF(center.x() - half, center.y() + half));

    return poly;
}
