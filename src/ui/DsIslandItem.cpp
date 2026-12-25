#include "ui/DsIslandItem.hpp"
#include "core/AsmParser.hpp"
#include "core/ColorRules.hpp"
#include "core/VirtualSceneBuilder.hpp"
#include "ui/IconFactory.hpp"
#include "ui/IslandEdgeRenderer.hpp"
#include "ui/ThemeColor.hpp"

#include <QCursor>
#include <QEasingCurve>
#include <QFont>
#include <QFontMetricsF>
#include <QGraphicsScene>
#include <QGraphicsSceneContextMenuEvent>
#include <QGraphicsSceneHoverEvent>
#include <QGraphicsSceneMouseEvent>
#include <QGraphicsView>
#include <QPainter>
#include <QPainterPath>
#include <QStyleOptionGraphicsItem>
#include <algorithm>
#include <set>
#include <unordered_set>

namespace cviz {

DsIslandItem::DsIslandItem(QString islandId, QGraphicsItem* parent)
    : QGraphicsObject(parent), islandId_(std::move(islandId)) {
    setAcceptedMouseButtons(Qt::LeftButton);
    setAcceptHoverEvents(true);

    contentClip_ = new QGraphicsRectItem(this);
    contentClip_->setPen(Qt::NoPen);
    contentClip_->setBrush(Qt::NoBrush);
    contentClip_->setZValue(1.0);

    contentRoot_ = new QGraphicsRectItem(contentClip_);
    contentRoot_->setPen(Qt::NoPen);
    contentRoot_->setBrush(Qt::NoBrush);
    updateContentTransform();
}

void DsIslandItem::setTitle(const QString& title) {
    title_ = title;
    update();
}

void DsIslandItem::setUnpinnable(bool unpinnable) {
    if (unpinnable_ == unpinnable) return;
    unpinnable_ = unpinnable;
    update();
}

void DsIslandItem::setFrameSize(const QSizeF& sz, bool updateResting) {
    const QSizeF clamped(std::clamp(sz.width(), 300.0, 1400.0), std::clamp(sz.height(), 210.0, 1000.0));
    if (updateResting) {
        restingFrameSize_ = clamped;
        expanded_ = false;
    }
    if (frameSize_ == clamped) return;
    prepareGeometryChange();
    frameSize_ = clamped;
    updateContentTransform();
    update();
    emit visualGeometryChanged(islandId_);
}

void DsIslandItem::setExpandedFrame(bool expanded, const QSizeF& expandedSize) {
    if (expanded) {
        if (!expanded_) restingFrameSize_ = frameSize_;
        expanded_ = true;
        setFrameSize(expandedSize, false);
    } else {
        expanded_ = false;
        setFrameSize(restingFrameSize_, false);
    }
}

void DsIslandItem::setContentZoom(qreal zoom, bool autoFit) {
    contentZoom_ = std::clamp(zoom, 0.22, 2.50);
    autoFitContent_ = autoFit;
    if (autoFit) {
        contentPanOffset_ = QPointF(0.0, 0.0);
    }
    updateContentTransform();
    update();
}

void DsIslandItem::zoomContentAround(qreal factor, const QPointF& islandLocalAnchor) {
    if (!framed_) return;
    const QRectF clipRect = contentClipRect();
    if (clipRect.isEmpty()) return;
    const QRectF avail = clipRect.adjusted(8.0, 8.0, -8.0, -8.0);
    const qreal oldS = std::max<qreal>(contentZoom_, 0.01);
    const qreal newS = std::clamp(oldS * factor, 0.22, 2.50);
    const qreal ratio = newS / oldS;

    // Keep the content point directly under islandLocalAnchor stationary while scaling
    contentPanOffset_ = (islandLocalAnchor - avail.center()) * (1.0 - ratio) + contentPanOffset_ * ratio;
    contentZoom_ = newS;
    autoFitContent_ = false;
    updateContentTransform();
    update();
}

void DsIslandItem::panContentBy(const QPointF& islandLocalDelta) {
    if (!framed_ || islandLocalDelta.isNull()) return;
    contentPanOffset_ += islandLocalDelta;
    autoFitContent_ = false;
    updateContentTransform();
    update();
}

bool DsIslandItem::isContentPointInside(const QPointF& islandLocalPos) const {
    return framed_ && contentClipRect().contains(islandLocalPos);
}

void DsIslandItem::setInteriorOpacityPercent(int percent) {
    const int clamped = std::clamp(percent, 0, 100);
    if (interiorOpacityPercent_ == clamped) return;
    interiorOpacityPercent_ = clamped;
    update();
}

void DsIslandItem::setActive(bool active) {
    if (active_ == active) return;
    active_ = active;
    if (!active_) {
        embeddedStripWidthScene_ = 0.0;
    }
    setZValue(active ? 5.0 : 1.0);
    setOpacity((inactiveDimmed_ && !active_) ? 0.55 : 1.0);
    update();
}

void DsIslandItem::setInactiveDimmed(bool dimmed) {
    if (inactiveDimmed_ == dimmed) return;
    inactiveDimmed_ = dimmed;
    setOpacity((inactiveDimmed_ && !active_) ? 0.55 : 1.0);
}

void DsIslandItem::setStepBadge(int, int totalSteps, bool loading, bool hasError) {
    stepCount_ = std::max(0, totalSteps);
    hasError_ = hasError;
    if (loading) {
        stepBadgeText_ = QStringLiteral("Tracing…");
    } else if (hasError) {
        stepBadgeText_ = QStringLiteral("Error");
    } else {
        stepBadgeText_.clear();
    }
    update();
}

void DsIslandItem::setCostPill(const QString& text, bool show, bool hasLeaks) {
    const bool prevVisible = framed_ && showCostPill_ && !costPillText_.isEmpty();
    costPillText_ = text;
    showCostPill_ = show;
    costHasLeaks_ = hasLeaks;
    const bool nextVisible = framed_ && showCostPill_ && !costPillText_.isEmpty();
    if (prevVisible != nextVisible) {
        updateContentTransform();
    }
    update();
}

QRectF DsIslandItem::localFrameRect() const {
    if (!framed_) return contentBoundsRect().adjusted(-20.0, -20.0, 20.0, 20.0);
    return QRectF(0.0, 0.0, frameSize_.width(), frameSize_.height());
}

QRectF DsIslandItem::titleBarRect() const {
    const QRectF r = localFrameRect();
    return QRectF(r.left(), r.top(), r.width(), 38.0);
}

QRectF DsIslandItem::closeButtonRect() const {
    if (!unpinnable_) return QRectF();
    const QRectF tb = titleBarRect();
    return QRectF(tb.right() - 32.0, tb.top() + 6.0, 28.0, 26.0);
}

QRectF DsIslandItem::fitButtonRect() const {
    const QRectF tb = titleBarRect();
    if (!unpinnable_) {
        return QRectF(tb.right() - 32.0, tb.top() + 6.0, 28.0, 26.0);
    }
    const QRectF c = closeButtonRect();
    return QRectF(c.left() - 32.0, c.top(), 28.0, 26.0);
}

QRectF DsIslandItem::contentClipRect() const {
    if (!framed_) return {};
    const qreal bottomPad = (showCostPill_ && !costPillText_.isEmpty()) ? 22.0 : 0.0;
    return QRectF(2.0, 39.0, frameSize_.width() - 4.0, std::max<qreal>(40.0, frameSize_.height() - 41.0 - bottomPad));
}

QRectF DsIslandItem::resizeGripRect() const {
    const QRectF r = localFrameRect();
    return QRectF(r.right() - 20.0, r.bottom() - 20.0, 20.0, 20.0);
}

DsIslandItem::HoverZone DsIslandItem::hitTest(const QPointF& p) const {
    if (!framed_) return HoverZone::None;
    bool showMiniControls = active_;
    if (!showMiniControls && scene() && !scene()->views().isEmpty()) {
        showMiniControls = (scene()->views().first()->transform().m11() >= 0.60);
    }
    if (showMiniControls) {
        if (unpinnable_ && closeButtonRect().contains(p)) return HoverZone::BtnClose;
        if (fitButtonRect().contains(p)) return HoverZone::BtnFit;
    }
    if (resizeGripRect().contains(p)) return HoverZone::ResizeGrip;
    if (titleBarRect().contains(p)) return HoverZone::TitleBar;
    return HoverZone::None;
}

QRectF DsIslandItem::boundingRect() const {
    return localFrameRect().adjusted(-12.0, -12.0, 12.0, 12.0);
}

QRectF DsIslandItem::frameRectScene() const {
    return mapRectToScene(localFrameRect());
}

QRectF DsIslandItem::titleBarSceneRect() const {
    return mapRectToScene(titleBarRect());
}

QPointF DsIslandItem::titleButtonsLeftScenePos() const {
    const QRectF fitR = fitButtonRect();
    const QRectF tb = titleBarRect();
    return mapToScene(QPointF(fitR.left(), tb.center().y()));
}

void DsIslandItem::setEmbeddedStripWidthScene(qreal widthScene) {
    const qreal clamped = std::max<qreal>(0.0, widthScene);
    if (std::abs(embeddedStripWidthScene_ - clamped) <= 0.5) return;
    embeddedStripWidthScene_ = clamped;
    update();
}

void DsIslandItem::updateContentTransform() {
    if (!framed_) {
        contentClip_->setFlag(QGraphicsItem::ItemClipsChildrenToShape, false);
        contentClip_->setRect(QRectF());
        contentRoot_->setScale(1.0);
        contentRoot_->setPos(0.0, 0.0);
        return;
    }

    const QRectF clipRect = contentClipRect();
    contentClip_->setRect(clipRect);
    contentClip_->setFlag(QGraphicsItem::ItemClipsChildrenToShape, true);

    if (nodes_.empty()) {
        contentRoot_->setScale(1.0);
        contentRoot_->setPos(clipRect.topLeft() + contentPanOffset_);
        return;
    }

    const QRectF avail = clipRect.adjusted(8.0, 8.0, -8.0, -8.0);
    const QRectF b = contentBoundsRect().adjusted(-14.0, -16.0, 14.0, 14.0);

    qreal s = contentZoom_;
    if (autoFitContent_ && b.width() > 1.0 && b.height() > 1.0) {
        s = std::clamp(std::min(avail.width() / b.width(), avail.height() / b.height()), 0.24, 1.30);
        contentZoom_ = s;
        contentPanOffset_ = QPointF(0.0, 0.0);
    }
    contentRoot_->setScale(s);
    contentRoot_->setPos(avail.center() - b.center() * s + contentPanOffset_);
}

void DsIslandItem::paint(QPainter* painter, const QStyleOptionGraphicsItem* option, QWidget*) {
    if (!framed_) return;

    painter->setRenderHint(QPainter::Antialiasing, true);
    const QRectF r = localFrameRect();
    const QRectF tb = titleBarRect();

    QColor bg = themeColor(theme_, "islandBg", QColor("#0f172a"));
    bg.setAlpha(static_cast<int>(std::lround(interiorOpacityPercent_ * 255.0 / 100.0)));
    const QColor border = active_
        ? themeColor(theme_, "accent", QColor("#38bdf8"))
        : themeColor(theme_, "islandBorder", QColor("#293a57"));

    if (active_) {
        QColor glow = border;
        glow.setAlpha(45);
        painter->setPen(QPen(glow, 6.0));
        painter->setBrush(Qt::NoBrush);
        painter->drawRoundedRect(r.adjusted(-2, -2, 2, 2), 14.0, 14.0);
    }

    painter->setPen(QPen(border, active_ ? 2.0 : 1.3));
    painter->setBrush(bg);
    painter->drawRoundedRect(r, 12.0, 12.0);

    // Title bar background (crisp/opaque so header text & strip stay readable over any grid)
    painter->save();
    QPainterPath tbClip;
    tbClip.addRoundedRect(r, 12.0, 12.0);
    painter->setClipPath(tbClip);
    QColor tbFill = themeColor(theme_, "bg2", QColor("#182235"));
    tbFill.setAlpha(242);
    painter->fillRect(tb, tbFill);
    painter->setPen(QPen(border, 1.0));
    painter->drawLine(tb.bottomLeft(), tb.bottomRight());
    painter->restore();

    // Mini buttons in title bar (Fit / Close)
    auto drawMiniBtn = [&](const QRectF& br, UiIcon icon, bool hovered, bool accentActive = false, bool danger = false) {
        QColor fill = themeColor(theme_, "bg3");
        QColor bdr = themeColor(theme_, "borderStrong");
        QColor fg = themeColor(theme_, "text1");
        if (accentActive) {
            fill = themeColor(theme_, "accentStrong");
            bdr = themeColor(theme_, "accent");
            fg = themeOnColor(theme_, "onAccentStrong", fill);
        }
        if (hovered) {
            fill = danger ? themeColor(theme_, "red") : themeColor(theme_, "accent");
            bdr = fill;
            fg = themeOnColor(theme_, danger ? "onRed" : "onAccent", fill);
        }
        painter->setPen(QPen(bdr, 1.0));
        painter->setBrush(fill);
        painter->drawRoundedRect(br, 5.0, 5.0);
        const QRectF iconR(br.center().x() - 7.5, br.center().y() - 7.5, 15.0, 15.0);
        paintUiIcon(painter, icon, iconR, fg);
    };

    const qreal lod = option ? option->levelOfDetailFromTransform(painter->worldTransform()) : 1.0;
    const bool showMiniControls = active_ || lod >= 0.60;

    const QRectF fitR = fitButtonRect();
    const QRectF closeR = closeButtonRect();

    if (showMiniControls) {
        drawMiniBtn(fitR, UiIcon::Scan, hoverZone_ == HoverZone::BtnFit, autoFitContent_);
        if (unpinnable_) {
            drawMiniBtn(closeR, UiIcon::Close, hoverZone_ == HoverZone::BtnClose, false, true);
        }
    }

    // Transient status badge (Tracing… / Error) left of embedded strip (or Fit button)
    const qreal stripReserve = (active_ && embeddedStripWidthScene_ > 0.5)
                                   ? (embeddedStripWidthScene_ + 6.0)
                                   : 0.0;
    const qreal rightEdgeForText = showMiniControls ? (fitR.left() - stripReserve) : (tb.right() - 8.0);
    const QRectF badgeArea(rightEdgeForText - 62.0, tb.top() + 6.0, 56.0, 24.0);
    const bool drawBadge = showMiniControls && !stepBadgeText_.isEmpty() && badgeArea.left() > tb.left() + 56.0;
    if (drawBadge) {
        QFont badgeFont("JetBrains Mono", 8, QFont::Bold);
        painter->setFont(badgeFont);
        painter->setPen(hasError_ ? themeColor(theme_, "red", QColor("#ef4444"))
                                  : themeColor(theme_, "accent", QColor("#38bdf8")));
        painter->drawText(badgeArea, Qt::AlignVCenter | Qt::AlignRight, stepBadgeText_);
    }

    // Title text
    QFont titleFont("Inter", 9, QFont::Bold);
    painter->setFont(titleFont);
    painter->setPen(themeColor(theme_, "text0", QColor("#f1f5f9")));
    const qreal titleRight = drawBadge ? (badgeArea.left() - 4.0) : (rightEdgeForText - 8.0);
    const QRectF textArea(tb.left() + 12.0, tb.top(), std::max(24.0, titleRight - tb.left() - 12.0), tb.height());
    const QFontMetricsF fm(titleFont);
    painter->drawText(textArea, Qt::AlignVCenter | Qt::AlignLeft,
                      fm.elidedText(title_, Qt::ElideRight, textArea.width()));

    // Empty message inside framed island
    if (nodes_.empty()) {
        QFont emptyF("Inter", 10);
        painter->setFont(emptyF);
        painter->setPen(themeColor(theme_, "text2"));
        const QString msg = hasError_ ? "Compile error — click to inspect" : "No visible nodes at this step";
        painter->drawText(QRectF(r.left() + 12.0, tb.bottom(), r.width() - 24.0, r.bottom() - tb.bottom()),
                          Qt::AlignCenter, msg);
    }

    // Bottom-right resize grip
    const QRectF grip = resizeGripRect();
    const QColor gripCol = (hoverZone_ == HoverZone::ResizeGrip || dragKind_ == DragKind::ResizeFrame)
                               ? themeColor(theme_, "accent")
                               : themeColor(theme_, "text2");

    // Optional compact Cost & Leaks pill along bottom bar of framed island
    if (showCostPill_ && !costPillText_.isEmpty()) {
        const QRectF pillBar(r.left() + 1.0, r.bottom() - 22.0, r.width() - 2.0, 21.0);
        painter->save();
        QPainterPath pillClip;
        pillClip.addRoundedRect(r, 12.0, 12.0);
        painter->setClipPath(pillClip);
        QColor pillFill = themeColor(theme_, "bg2", QColor("#182235"));
        pillFill.setAlpha(242);
        painter->fillRect(pillBar, pillFill);
        painter->setPen(QPen(border, 1.0));
        painter->drawLine(pillBar.topLeft(), pillBar.topRight());
        QFont pf("JetBrains Mono", 8);
        painter->setFont(pf);
        painter->setPen(costHasLeaks_ ? themeColor(theme_, "red", QColor("#ef4444"))
                                      : themeColor(theme_, "text2", QColor("#94a3b8")));
        const QRectF textR(pillBar.left() + 10.0, pillBar.top(), pillBar.width() - 34.0, pillBar.height());
        const QFontMetricsF pfm(pf);
        painter->drawText(textR, Qt::AlignVCenter | Qt::AlignLeft,
                          pfm.elidedText(costPillText_, Qt::ElideRight, textR.width()));
        painter->restore();
    }

    painter->setPen(QPen(gripCol, 1.6));
    painter->drawLine(QPointF(grip.right() - 13, grip.bottom() - 4), QPointF(grip.right() - 4, grip.bottom() - 13));
    painter->drawLine(QPointF(grip.right() - 8, grip.bottom() - 4), QPointF(grip.right() - 4, grip.bottom() - 8));
}

void DsIslandItem::hoverMoveEvent(QGraphicsSceneHoverEvent* event) {
    const HoverZone next = hitTest(event->pos());
    if (next != hoverZone_) {
        hoverZone_ = next;
        update();
    }

    auto clearEdgeHover = [&]() {
        if (hoveredEdge_.has_value()) {
            hoveredEdge_.reset();
            updateEdgePaths();
        }
    };

    switch (hoverZone_) {
        case HoverZone::BtnClose:
        case HoverZone::BtnFit:
            clearEdgeHover();
            setCursor(Qt::PointingHandCursor);
            break;
        case HoverZone::ResizeGrip:
            clearEdgeHover();
            setCursor(Qt::SizeFDiagCursor);
            break;
        case HoverZone::TitleBar:
            clearEdgeHover();
            setCursor(Qt::OpenHandCursor);
            break;
        case HoverZone::None:
            if (hitTestNode(event->pos())) {
                clearEdgeHover();
                setCursor(Qt::PointingHandCursor);
            } else if (const RenderedEdgeHit* eh = hitTestEdge(event->pos())) {
                setCursor(Qt::PointingHandCursor);
                const EdgeKey key{eh->from, eh->label, eh->to};
                if (!hoveredEdge_.has_value() || !(*hoveredEdge_ == key)) {
                    hoveredEdge_ = key;
                    updateEdgePaths();
                }
            } else if (framed_ && active_ && contentClipRect().contains(event->pos())) {
                clearEdgeHover();
                setCursor(Qt::OpenHandCursor);
            } else {
                clearEdgeHover();
                setCursor(Qt::ArrowCursor);
            }
            break;
    }
    QGraphicsObject::hoverMoveEvent(event);
}

void DsIslandItem::hoverLeaveEvent(QGraphicsSceneHoverEvent* event) {
    if (hoverZone_ != HoverZone::None) {
        hoverZone_ = HoverZone::None;
        update();
    }
    if (hoveredEdge_.has_value()) {
        hoveredEdge_.reset();
        updateEdgePaths();
    }
    unsetCursor();
    QGraphicsObject::hoverLeaveEvent(event);
}

void DsIslandItem::mousePressEvent(QGraphicsSceneMouseEvent* event) {
    if (event->button() != Qt::LeftButton) {
        QGraphicsObject::mousePressEvent(event);
        return;
    }

    if (framed_) {
        const HoverZone hz = hitTest(event->pos());
        if (hz == HoverZone::BtnClose) {
            event->accept();
            emit unpinRequested(islandId_);
            return;
        }
        if (hz == HoverZone::BtnFit) {
            emit selected(islandId_);
            setContentZoom(1.0, true);
            emit geometryChanged(islandId_);
            event->accept();
            return;
        }
        if (hz == HoverZone::ResizeGrip) {
            emit selected(islandId_);
            dragKind_ = DragKind::ResizeFrame;
            dragStartScenePos_ = event->scenePos();
            dragStartFrameSize_ = frameSize_;
            setCursor(Qt::SizeFDiagCursor);
            event->accept();
            return;
        }
        if (hz == HoverZone::TitleBar) {
            dragKind_ = DragKind::Move;
            dragStartScenePos_ = event->scenePos();
            dragStartItemPos_ = pos();
            moveDragMoved_ = false;
            setCursor(Qt::ClosedHandCursor);
            event->accept();
            return;
        }
    }

    emit selected(islandId_);

    // Check if click landed directly on any NodeCardItem (both single & framed modes)
    if (NodeCardItem* hitNode = hitTestNode(event->pos())) {
        emit nodeClicked(islandId_, hitNode->address(), hitNode->nodeType());
        if (framed_) {
            event->accept();
            return;
        }
        event->ignore();
        return;
    }

    // Check if click landed on an edge arrow / label pill
    if (const RenderedEdgeHit* eh = hitTestEdge(event->pos())) {
        emit edgeClicked(
            islandId_,
            QString::fromStdString(eh->from),
            QString::fromStdString(eh->label),
            QString::fromStdString(eh->to)
        );
        if (framed_) {
            event->accept();
            return;
        }
        event->ignore();
        return;
    }

    if (framed_ && active_ && contentClipRect().contains(event->pos())) {
        dragKind_ = DragKind::PanContent;
        dragStartLocalPos_ = event->pos();
        dragStartPanOffset_ = contentPanOffset_;
        panDragMoved_ = false;
        setCursor(Qt::ClosedHandCursor);
        event->accept();
        return;
    }

    if (framed_ && localFrameRect().contains(event->pos())) {
        emit selectionCleared(islandId_);
        event->accept();
        return;
    }
    event->ignore();
}

void DsIslandItem::mouseMoveEvent(QGraphicsSceneMouseEvent* event) {
    if (dragKind_ == DragKind::PanContent) {
        const QPointF delta = event->pos() - dragStartLocalPos_;
        if (delta.manhattanLength() > 3.0) {
            panDragMoved_ = true;
            autoFitContent_ = false;
            contentPanOffset_ = dragStartPanOffset_ + delta;
            updateContentTransform();
            update();
        }
        event->accept();
        return;
    }
    if (dragKind_ == DragKind::Move) {
        const QPointF delta = event->scenePos() - dragStartScenePos_;
        if (moveDragMoved_ || delta.manhattanLength() > 3.0) {
            moveDragMoved_ = true;
            setPos(dragStartItemPos_ + delta);
            emit visualGeometryChanged(islandId_);
        }
        event->accept();
        return;
    }
    if (dragKind_ == DragKind::ResizeFrame) {
        const QPointF delta = event->scenePos() - dragStartScenePos_;
        setFrameSize(QSizeF(dragStartFrameSize_.width() + delta.x(), dragStartFrameSize_.height() + delta.y()), true);
        event->accept();
        return;
    }
    QGraphicsObject::mouseMoveEvent(event);
}

void DsIslandItem::mouseReleaseEvent(QGraphicsSceneMouseEvent* event) {
    if (dragKind_ != DragKind::None) {
        const DragKind kind = dragKind_;
        dragKind_ = DragKind::None;
        if (kind == DragKind::PanContent) {
            setCursor((framed_ && active_ && contentClipRect().contains(event->pos())) ? Qt::OpenHandCursor : Qt::ArrowCursor);
            if (!panDragMoved_) {
                emit selectionCleared(islandId_);
            }
        } else if (kind == DragKind::Move) {
            setCursor(Qt::OpenHandCursor);
            if (!moveDragMoved_) {
                emit selected(islandId_);
            } else {
                emit geometryChanged(islandId_);
            }
        } else {
            manualFrameLocked_ = true;
            setCursor(Qt::SizeFDiagCursor);
            emit geometryChanged(islandId_);
        }
        event->accept();
        return;
    }
    QGraphicsObject::mouseReleaseEvent(event);
}

void DsIslandItem::mouseDoubleClickEvent(QGraphicsSceneMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        if (hitTest(event->pos()) == HoverZone::None) {
            if (NodeCardItem* hitNode = hitTestNode(event->pos())) {
                emit nodeDoubleClicked(islandId_, hitNode->address());
                event->accept();
                return;
            }
            if (const RenderedEdgeHit* eh = hitTestEdge(event->pos())) {
                emit edgeDoubleClicked(
                    islandId_,
                    QString::fromStdString(eh->from),
                    QString::fromStdString(eh->label),
                    QString::fromStdString(eh->to)
                );
                event->accept();
                return;
            }
        }
        if (framed_ && localFrameRect().contains(event->pos())) {
            if (hitTest(event->pos()) == HoverZone::None || hitTest(event->pos()) == HoverZone::TitleBar) {
                emit focusRequested(islandId_);
                event->accept();
                return;
            }
        }
    }
    QGraphicsObject::mouseDoubleClickEvent(event);
}

void DsIslandItem::contextMenuEvent(QGraphicsSceneContextMenuEvent* event) {
    if (framed_ && titleBarRect().contains(event->pos())) {
        emit titleBarContextMenuRequested(islandId_, event->screenPos());
        event->accept();
        return;
    }
    QGraphicsObject::contextMenuEvent(event);
}

void DsIslandItem::setTheme(const Theme& theme) {
    theme_ = theme;
    for (auto& [_, ns] : nodes_) {
        if (ns.item) ns.item->setTheme(theme);
    }
    rebuildStaticDecorations();
    updateEdgePaths();
    update();
}

void DsIslandItem::prepareForRemoval() {
    anim_.stop();
    dragKind_ = DragKind::None;
    hoverZone_ = HoverZone::None;
    hoveredEdge_.reset();
}

void DsIslandItem::clearScene() {
    anim_.stop();
    for (auto* it : edgeItems_) delete it;
    for (auto* it : nullItems_) delete it;
    for (auto* it : levelItems_) delete it;
    edgeItems_.clear();
    nullItems_.clear();
    levelItems_.clear();

    for (auto& [_, ns] : nodes_) {
        delete ns.item;
    }
    nodes_.clear();
    edgeHits_.clear();
    currentLayout_ = {};
    currentGraph_ = {};
    selectionHighlight_.reset();
    hoveredEdge_.reset();
    prevAutoMode_.reset();
    contentPanOffset_ = QPointF(0.0, 0.0);
    autoFitContent_ = true;
    statusText_.clear();
    prepareGeometryChange();
    updateContentTransform();
    update();
}

QRectF DsIslandItem::contentBoundsRect() const {
    const auto& b = currentLayout_.bounds;
    if (nodes_.empty()) return QRectF(0, 0, 240, 120);
    return QRectF(b.minX, b.minY, b.width, b.height);
}

LayoutResult DsIslandItem::applyStep(
    const TraceStep* step,
    const TraceStep* prevStep,
    const AppSettings& settings,
    bool animate
) {
    lastSettings_ = settings;
    if (!step) {
        clearScene();
        return {};
    }

    GraphData graph = step->graph;
    std::map<std::string, std::vector<std::string>> pointers = step->pointers;
    std::optional<LayoutResult> precomputed;
    std::optional<VirtualSceneResult> vscene = buildVirtualScene(*step, settings, prevAutoMode_);
    bool forceBinaryForHeap = false;

    if (vscene.has_value()) {
        graph = std::move(vscene->graph);
        pointers = std::move(vscene->pointers);
        precomputed = std::move(vscene->precomputedLayout);
        forceBinaryForHeap = vscene->useBinaryLayout;
    }

    if (graph.nodes.empty()) {
        clearScene();
        statusText_ = vscene.has_value() ? QString::fromStdString(vscene->statusBanner) : QString("0 nodes");
        return {};
    }

    std::map<std::string, NodeSize> nodeSizes;
    for (const auto& [addr, node] : graph.nodes) {
        nodeSizes[addr] = estimateNodeSize(node, settings);
    }

    LayoutResult layout;
    if (precomputed.has_value()) {
        layout = std::move(*precomputed);
        for (const auto& [id, pos] : layout.positions) {
            nodeSizes[id] = {pos.width, pos.height, graph.nodes[id].fields.size() <= 1 || !settings.showAllFields};
        }
        if (layout.isComposite) {
            prevAutoMode_.reset();
        }
    } else {
        AppSettings effectiveSettings = settings;
        if (forceBinaryForHeap) effectiveSettings.layoutMode = LayoutMode::Binary;
        layout = LayoutEngine::compute(graph, effectiveSettings, nodeSizes, prevAutoMode_);
        if (effectiveSettings.layoutMode == LayoutMode::Auto) {
            prevAutoMode_ = layout.effectiveMode;
        } else {
            prevAutoMode_.reset();
        }
    }

    effectiveMode_ = layout.effectiveMode;
    currentLayout_ = layout;
    currentGraph_ = graph;

    if (vscene.has_value() && !vscene->statusBanner.empty()) {
        statusText_ = QString::fromStdString(vscene->statusBanner);
    } else {
        const char* modeName = "Binary";
        switch (layout.effectiveMode) {
            case LayoutMode::Binary: modeName = "Binary"; break;
            case LayoutMode::Nary: modeName = "N-ary"; break;
            case LayoutMode::Heap: modeName = "Heap"; break;
            case LayoutMode::Graph: modeName = "Graph / List"; break;
            case LayoutMode::Array: modeName = "Array"; break;
            case LayoutMode::Stack: modeName = "Stack"; break;
            case LayoutMode::Queue: modeName = "Queue"; break;
            case LayoutMode::HashTable: modeName = "Hash Table"; break;
            case LayoutMode::Grid2D: modeName = "Grid 2D"; break;
            case LayoutMode::MultiArray: modeName = "Multi-Array"; break;
            case LayoutMode::Auto: modeName = "Auto"; break;
        }
        statusText_ = QString("Layout: %1 • %2 node%3 • %4 edge%5")
                          .arg(modeName)
                          .arg(graph.nodes.size())
                          .arg(graph.nodes.size() == 1 ? "" : "s")
                          .arg(layout.edges.size())
                          .arg(layout.edges.size() == 1 ? "" : "s");
    }

    GraphData prevGraph;
    if (prevStep) {
        if (auto pv = buildVirtualScene(*prevStep, settings, prevAutoMode_)) {
            prevGraph = std::move(pv->graph);
        } else {
            prevGraph = prevStep->graph;
        }
    }

    for (auto it = nodes_.begin(); it != nodes_.end();) {
        if (!graph.nodes.contains(it->first)) {
            delete it->second.item;
            it = nodes_.erase(it);
        } else {
            ++it;
        }
    }

    anim_.stop();
    bool anyMoved = false;

    std::unordered_set<std::string> leakedAddrs;
    if (step->event == "exit") {
        for (const auto& ha : step->memory.activeLeaks) {
            const std::string norm = AsmParser::normalizeAddrHex(ha.addr);
            if (!norm.empty()) leakedAddrs.insert(norm);
        }
    }

    for (const auto& [addr, node] : graph.nodes) {
        const auto posIt = layout.positions.find(addr);
        const NodePosition pos = (posIt != layout.positions.end()) ? posIt->second : NodePosition{};
        const QPointF target(pos.x, pos.y);
        const NodeSize sz = nodeSizes[addr];

        QStringList tags;
        if (auto pit = pointers.find(addr); pit != pointers.end()) {
            for (const auto& t : pit->second) tags.push_back(QString::fromStdString(t));
        }

        std::optional<QColor> customColor;
        if (auto accIt = layout.nodeAccentColors.find(addr); accIt != layout.nodeAccentColors.end()) {
            QColor qc(QString::fromStdString(accIt->second));
            if (qc.isValid()) customColor = qc;
        } else if (auto cHex = evaluateColorRules(node, settings.colorRules)) {
            QColor qc(QString::fromStdString(*cHex));
            if (qc.isValid()) customColor = qc;
        }

        const bool isDimmed = layout.dimmedNodes.contains(addr);

        bool isNew = false;
        bool isChanged = false;
        std::set<std::string> changedFields;
        if (prevStep) {
            auto prevIt = prevGraph.nodes.find(addr);
            if (prevIt == prevGraph.nodes.end()) {
                isNew = true;
            } else {
                for (const auto& [fk, fv] : node.fields) {
                    auto pf = prevIt->second.findField(fk);
                    if (!pf.has_value() || *pf != fv) {
                        changedFields.insert(fk);
                        isChanged = true;
                    }
                }
            }
        }

        const bool isLeaked = !leakedAddrs.empty() && leakedAddrs.contains(AsmParser::normalizeAddrHex(addr));

        auto existing = nodes_.find(addr);
        if (existing == nodes_.end()) {
            auto* card = new NodeCardItem(QString::fromStdString(addr), contentRoot_);
            card->updateData(node, sz, settings, theme_, tags, customColor, isNew, isChanged, isDimmed, changedFields, isLeaked);
            card->setPos(target);
            nodes_[addr] = {card, target, target, QSizeF(sz.width, sz.height)};
        } else {
            existing->second.item->updateData(
                node, sz, settings, theme_, tags, customColor, isNew, isChanged, isDimmed, changedFields, isLeaked
            );
            existing->second.startPos = existing->second.item->pos();
            existing->second.targetPos = target;
            existing->second.size = QSizeF(sz.width, sz.height);
            if (existing->second.startPos != target) anyMoved = true;
        }
    }

    prepareGeometryChange();
    rebuildStaticDecorations();
    updateContentTransform();
    applySelectionToNodes();
    update();

    if (animate && anyMoved) {
        updateEdgePaths();
        QWidget* targetView = (scene() && !scene()->views().isEmpty()) ? scene()->views().first() : nullptr;
        anim_.setTargetWidget(targetView);
        anim_.start(
            240,
            [this](qreal t) {
                for (auto& [_, ns] : nodes_) {
                    const QPointF p = ns.startPos + (ns.targetPos - ns.startPos) * t;
                    ns.item->setPos(p);
                }
                updateEdgePaths();
            },
            [this]() {
                for (auto& [_, ns] : nodes_) {
                    ns.item->setPos(ns.targetPos);
                }
                updateEdgePaths();
            }
        );
    } else {
        for (auto& [_, ns] : nodes_) {
            ns.item->setPos(ns.targetPos);
        }
        updateEdgePaths();
    }

    return layout;
}

NodeCardItem* DsIslandItem::hitTestNode(const QPointF& islandLocalPos) const {
    if (framed_ && !contentClip_->rect().contains(islandLocalPos)) {
        return nullptr;
    }
    for (const auto& [addr, ns] : nodes_) {
        if (!ns.item) continue;
        const QPointF lp = ns.item->mapFromItem(this, islandLocalPos);
        if (QRectF(QPointF(0.0, 0.0), ns.item->cardSize()).contains(lp)) {
            return ns.item;
        }
    }
    return nullptr;
}

const RenderedEdgeHit* DsIslandItem::hitTestEdge(const QPointF& islandLocalPos) const {
    if (framed_ && !contentClip_->rect().contains(islandLocalPos)) {
        return nullptr;
    }
    const QPointF contentPt = contentRoot_->mapFromItem(this, islandLocalPos);
    for (auto it = edgeHits_.rbegin(); it != edgeHits_.rend(); ++it) {
        if (it->hitArea.contains(contentPt)) {
            return &(*it);
        }
    }
    return nullptr;
}

void DsIslandItem::setSelectionHighlight(const std::optional<SelectionHighlight>& highlight) {
    selectionHighlight_ = highlight;
    applySelectionToNodes();
    updateEdgePaths();
}

void DsIslandItem::applySelectionToNodes() {
    const bool dimUnrelated = selectionHighlight_.has_value() && selectionHighlight_->presentInCurrentStep;
    for (const auto& [addr, ns] : nodes_) {
        if (!ns.item) continue;
        if (!dimUnrelated) {
            ns.item->setSelectionState(false, false);
        } else {
            const bool isPrimary = (!selectionHighlight_->primaryNode.empty() && addr == selectionHighlight_->primaryNode);
            const bool isBright = selectionHighlight_->brightNodes.contains(addr);
            ns.item->setSelectionState(isPrimary, !isBright);
        }
    }
}

void DsIslandItem::rebuildStaticDecorations() {
    IslandEdgeRenderer::rebuildStaticDecorations(
        contentRoot_, currentLayout_, lastSettings_, theme_, levelItems_
    );
}

void DsIslandItem::updateEdgePaths() {
    std::map<std::string, QRectF> nodeRects;
    for (const auto& [addr, ns] : nodes_) {
        if (ns.item) nodeRects[addr] = QRectF(ns.item->pos(), ns.size);
    }
    IslandEdgeRenderer::rebuildEdgesAndNulls(
        contentRoot_,
        currentLayout_,
        currentGraph_,
        nodeRects,
        lastSettings_,
        theme_,
        edgeItems_,
        nullItems_,
        &edgeHits_,
        selectionHighlight_.has_value() ? &(*selectionHighlight_) : nullptr,
        hoveredEdge_.has_value() ? &(*hoveredEdge_) : nullptr
    );
}

} // namespace cviz
