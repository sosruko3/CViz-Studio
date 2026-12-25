#pragma once

#include "backend/ThemeManager.hpp"
#include "core/LayoutEngine.hpp"
#include "core/TraceHistoryAnalyzer.hpp"
#include "core/TraceModel.hpp"
#include "ui/IslandEdgeRenderer.hpp"
#include "ui/NodeCardItem.hpp"
#include "ui/SmoothAnimator.hpp"

#include <QGraphicsObject>
#include <QGraphicsRectItem>
#include <map>
#include <optional>
#include <vector>

namespace cviz {

/**
 * Container QGraphicsObject representing one Data Structure Island on the World Map.
 * - Fixed, resizable frame (frameSize_) at crisp 1:1 UI scale when framed.
 * - Clipped internal contentRoot_ with automatic fit or per-island zoom (- / Fit / +).
 * - Proper native hover cursors (Arrow, OpenHand, ClosedHand, PointingHand, SizeFDiag).
 * - Single centralized QVariantAnimation interpolating all nodes and edges in lockstep.
 */
class DsIslandItem final : public QGraphicsObject {
    Q_OBJECT
public:
    explicit DsIslandItem(QString islandId, QGraphicsItem* parent = nullptr);

    QRectF boundingRect() const override;
    void paint(QPainter* painter, const QStyleOptionGraphicsItem* option, QWidget* widget) override;

    const QString& islandId() const { return islandId_; }
    void setTitle(const QString& title);
    QString title() const { return title_; }

    void setTargetPath(const QString& path) { targetPath_ = path; }
    QString targetPath() const { return targetPath_; }

    void setUnpinnable(bool unpinnable);
    bool isFramed() const { return framed_; }

    void setFrameSize(const QSizeF& sz, bool updateResting = true);
    QSizeF frameSize() const { return frameSize_; }
    QSizeF restingFrameSize() const { return restingFrameSize_; }
    bool isExpanded() const { return expanded_; }
    void setExpandedFrame(bool expanded, const QSizeF& expandedSize = {});
    bool isManualFrameLocked() const { return manualFrameLocked_; }
    void setManualFrameLocked(bool locked) { manualFrameLocked_ = locked; }

    void setContentZoom(qreal zoom, bool autoFit);
    void zoomContentAround(qreal factor, const QPointF& islandLocalAnchor);
    void panContentBy(const QPointF& islandLocalDelta);
    qreal contentZoom() const { return contentZoom_; }
    QPointF contentPanOffset() const { return contentPanOffset_; }
    bool isAutoFitContent() const { return autoFitContent_; }
    bool isContentPointInside(const QPointF& islandLocalPos) const;

    void setInteriorOpacityPercent(int percent);
    int interiorOpacityPercent() const { return interiorOpacityPercent_; }

    void setActive(bool active);
    bool isActive() const { return active_; }
    void setInactiveDimmed(bool dimmed);

    void setStepBadge(int stepIdx, int totalSteps, bool loading = false, bool hasError = false);
    int stepCount() const { return stepCount_; }
    void setCostPill(const QString& text, bool show, bool hasLeaks);

    void setTheme(const Theme& theme);
    void clearScene();
    void prepareForRemoval();

    LayoutResult applyStep(
        const TraceStep* step,
        const TraceStep* prevStep,
        const AppSettings& settings,
        bool animate
    );

    QRectF contentBoundsRect() const;
    QRectF frameRectScene() const;
    QRectF titleBarSceneRect() const;
    QPointF titleButtonsLeftScenePos() const;
    void setEmbeddedStripWidthScene(qreal widthScene);
    LayoutMode effectiveMode() const { return effectiveMode_; }
    QString statusText() const { return statusText_; }
    const GraphData& currentGraph() const { return currentGraph_; }
    const LayoutResult& currentLayout() const { return currentLayout_; }
    void setSelectionHighlight(const std::optional<SelectionHighlight>& highlight);

signals:
    void selected(const QString& islandId);
    void focusRequested(const QString& islandId);
    void unpinRequested(const QString& islandId);
    void titleBarContextMenuRequested(const QString& islandId, const QPoint& globalPos);
    void geometryChanged(const QString& islandId);
    void visualGeometryChanged(const QString& islandId);
    void nodeClicked(const QString& islandId, const QString& nodeAddr, const QString& structName);
    void nodeDoubleClicked(const QString& islandId, const QString& nodeAddr);
    void edgeClicked(const QString& islandId, const QString& from, const QString& label, const QString& to);
    void edgeDoubleClicked(const QString& islandId, const QString& from, const QString& label, const QString& to);
    void selectionCleared(const QString& islandId);

protected:
    void hoverMoveEvent(QGraphicsSceneHoverEvent* event) override;
    void hoverLeaveEvent(QGraphicsSceneHoverEvent* event) override;
    void mousePressEvent(QGraphicsSceneMouseEvent* event) override;
    void mouseMoveEvent(QGraphicsSceneMouseEvent* event) override;
    void mouseReleaseEvent(QGraphicsSceneMouseEvent* event) override;
    void mouseDoubleClickEvent(QGraphicsSceneMouseEvent* event) override;
    void contextMenuEvent(QGraphicsSceneContextMenuEvent* event) override;

private:
    struct AnimNodeState {
        NodeCardItem* item = nullptr;
        QPointF startPos;
        QPointF targetPos;
        QSizeF size;
    };

    enum class DragKind {
        None,
        Move,
        ResizeFrame,
        PanContent,
    };

    enum class HoverZone {
        None,
        TitleBar,
        BtnFit,
        BtnClose,
        ResizeGrip,
    };

    QRectF contentClipRect() const;
    QRectF localFrameRect() const;
    QRectF titleBarRect() const;
    QRectF closeButtonRect() const;
    QRectF fitButtonRect() const;
    QRectF resizeGripRect() const;
    HoverZone hitTest(const QPointF& p) const;

    void updateContentTransform();
    void rebuildStaticDecorations();
    void updateEdgePaths();
    void applySelectionToNodes();
    NodeCardItem* hitTestNode(const QPointF& islandLocalPos) const;
    const RenderedEdgeHit* hitTestEdge(const QPointF& islandLocalPos) const;

    QString islandId_;
    QString title_;
    QString targetPath_;
    QString stepBadgeText_;
    int stepCount_ = 0;
    bool framed_ = true;
    bool unpinnable_ = false;
    bool active_ = true;
    bool inactiveDimmed_ = false;
    bool expanded_ = false;
    bool manualFrameLocked_ = false;
    bool hasError_ = false;
    bool showCostPill_ = true;
    bool costHasLeaks_ = false;
    QString costPillText_;

    QSizeF frameSize_{580.0, 400.0};
    QSizeF restingFrameSize_{580.0, 400.0};
    qreal contentZoom_ = 1.0;
    QPointF contentPanOffset_{0.0, 0.0};
    bool autoFitContent_ = true;
    int interiorOpacityPercent_ = 30;
    qreal embeddedStripWidthScene_ = 0.0;

    HoverZone hoverZone_ = HoverZone::None;
    DragKind dragKind_ = DragKind::None;
    QPointF dragStartScenePos_;
    QPointF dragStartItemPos_;
    QPointF dragStartLocalPos_;
    QPointF dragStartPanOffset_;
    bool panDragMoved_ = false;
    bool moveDragMoved_ = false;
    QSizeF dragStartFrameSize_;

    QGraphicsRectItem* contentClip_ = nullptr;
    QGraphicsRectItem* contentRoot_ = nullptr;

    Theme theme_;
    AppSettings lastSettings_;
    std::optional<LayoutMode> prevAutoMode_;
    LayoutMode effectiveMode_ = LayoutMode::Binary;
    LayoutResult currentLayout_;
    GraphData currentGraph_;
    QString statusText_;

    std::map<std::string, AnimNodeState> nodes_;
    std::vector<QGraphicsItem*> edgeItems_;
    std::vector<RenderedEdgeHit> edgeHits_;
    std::vector<QGraphicsItem*> nullItems_;
    std::vector<QGraphicsItem*> levelItems_;

    std::optional<SelectionHighlight> selectionHighlight_;
    std::optional<EdgeKey> hoveredEdge_;
    SmoothAnimator anim_{this};
};

} // namespace cviz
