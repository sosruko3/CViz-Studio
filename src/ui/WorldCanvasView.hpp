#pragma once

#include "backend/ThemeManager.hpp"
#include "core/LayoutEngine.hpp"
#include "core/TraceModel.hpp"
#include "ui/CanvasSelectionHud.hpp"
#include "ui/DsIslandItem.hpp"
#include "ui/GhostIslandItem.hpp"
#include "ui/InlineNameEditor.hpp"
#include "ui/PerfOverlayWidget.hpp"
#include "ui/SmoothAnimator.hpp"
#include "ui/WingOverlayManager.hpp"
#include "ui/WorldMinimapWidget.hpp"

#include <QElapsedTimer>
#include <QFrame>
#include <QGraphicsScene>
#include <QGraphicsView>
#include <QLabel>
#include <QMap>
#include <QPushButton>
#include <QTimer>

namespace cviz {

class WorldCanvasView final : public QGraphicsView {
    Q_OBJECT
public:
    explicit WorldCanvasView(QWidget* parent = nullptr);

    void setTheme(const Theme& theme);
    void setInputSensitivity(double multiplier);
    double inputSensitivity() const { return inputSensitivity_; }
    void setScrollMode(CanvasScrollMode mode);
    CanvasScrollMode scrollMode() const { return scrollMode_; }
    void setIslandOpacityPercent(int percent);
    int islandOpacityPercent() const { return islandOpacityPercent_; }

    DsIslandItem* addOrGetIsland(const QString& id, const QString& title, const QString& targetPath);
    DsIslandItem* island(const QString& id) const;
    QList<DsIslandItem*> allIslands() const { return islands_.values(); }
    void removeIsland(const QString& id);
    void clearIslands();

    void setActiveIsland(const QString& id);
    QString activeIslandId() const { return activeIslandId_; }
    void setLastFocusedIslandId(const QString& id);
    QPointF suggestNextIslandPos() const;

    void beginIslandCreationPreview(const QString& title, const QString& subtitle, bool smooth = true);
    void updateIslandCreationPreview(const QString& title, const QString& subtitle);
    void endIslandCreationPreview(bool restoreCamera, bool smooth = true);
    bool isIslandCreationPreviewActive() const { return ghostIsland_ != nullptr; }
    QPointF creationGhostPos() const;
    GhostIslandItem* ghostIsland() const { return ghostIsland_; }

    void setMinimapEnabled(bool enabled);
    bool isMinimapEnabled() const { return minimapEnabled_; }
    void setPerfHudVisible(bool visible);
    bool isPerfHudVisible() const { return perfHud_ && perfHud_->isVisible(); }

    void renderActiveState(
        const QString& islandId,
        const TraceStep* step,
        const TraceStep* prevStep,
        const AppSettings& settings,
        const CompileError* compileError,
        bool isNewTrace
    );

    void renderIslandSnapshot(
        const QString& islandId,
        const TraceStep* step,
        const AppSettings& settings,
        bool hasError
    );

    QRectF currentCameraRect() const;
    void setCameraRect(const QRectF& rect);
    CanvasSelectionHud* selectionHud() const { return selectionHud_; }
    WingOverlayManager* wings() const { return wings_; }
    IslandActionStrip* actionStrip() const { return wings_ ? wings_->actionStrip() : nullptr; }
    IslandMiniPlayer* miniPlayer() const { return wings_ ? wings_->miniPlayer() : nullptr; }

    void toggleExpandActiveIsland();
    void zoomByStep(int direction);
    void repositionOverlays();

    void beginInlineIslandRename(
        const QString& islandId,
        const QString& initialName,
        bool selectBasenameOnly,
        InlineNameEditor::Validator validator
    );
    void showInlineIslandDeleteConfirm(const QString& islandId, const QString& label);
    bool cancelInlineActions();
    InlineNameEditor* islandRenameEditor() const { return islandRenameEdit_; }

public slots:
    void fitActiveIsland(bool smooth = true);
    void autoPanForWingChange(int wingIndex, bool opened);

signals:
    void islandSelected(const QString& islandId);
    void islandUnpinRequested(const QString& islandId);
    void islandContextMenuRequested(const QString& islandId, const QPoint& globalPos);
    void islandRenameCommitted(const QString& islandId, const QString& newRawName);
    void islandDeleteConfirmed(const QString& islandId);
    void worldGeometryChanged();
    void emptyCanvasClicked();
    void zoomedOutUnfocusRequested();
    void zoomedInFocusRequested(const QString& islandId);
    void minimapIslandActivated(const QString& islandId);
    void backToContentRequested(const QString& islandId);
    void nodeClicked(const QString& islandId, const QString& nodeAddr, const QString& structName);
    void nodeDoubleClicked(const QString& islandId, const QString& nodeAddr);
    void edgeClicked(const QString& islandId, const QString& from, const QString& label, const QString& to);
    void edgeDoubleClicked(const QString& islandId, const QString& from, const QString& label, const QString& to);
    void selectionCleared(const QString& islandId);
    void creationGhostDoubleClicked();

protected:
    bool viewportEvent(QEvent* event) override;
    void drawBackground(QPainter* painter, const QRectF& rect) override;
    void paintEvent(QPaintEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void showEvent(QShowEvent* event) override;

private:
    void panViewportBy(const QPointF& logicalDelta);
    void applyCursorZoom(const QPointF& cursorViewPos, qreal factor);
    void applyCamera(qreal scale, const QPointF& sceneCenter);
    void animateCameraTo(qreal targetScale, const QPointF& targetCenter, bool smooth);
    QPointF computeBalancedSceneCenter(const QRectF& cardSceneRect, qreal scale) const;
    void fitRect(const QRectF& targetRect, bool smooth);
    void fitRectWithMargins(const QRectF& cardSceneRect, const QMargins& marginsPx, bool smooth);
    void refitActiveIsland(bool smooth, bool resetManualFrame);
    void refreshIslandFrames();
    void updateInactiveDimming();
    void positionCornerHuds();
    void updateVoidPillAndMinimap();
    void showOverlayMessage(const QString& title, const QString& subtitle, bool isError);
    void hideOverlayMessage();
    void styleInlineDeletePill();

    QGraphicsScene scene_;
    QMap<QString, DsIslandItem*> islands_;
    QMap<QString, int> minimapColorSlots_;
    int nextColorSlot_ = 0;
    QString activeIslandId_;
    QString lastFocusedIslandId_;
    Theme theme_;
    int islandOpacityPercent_ = 30;
    bool minimapEnabled_ = true;

    bool autoFitEnabled_ = true;
    bool pendingFitActive_ = false;
    bool hasFittedTrace_ = false;
    QString lastBoundsKey_;

    bool panning_ = false;
    bool pressedOnInteractiveItem_ = false;
    QPoint panStart_;
    QPoint panStartScroll_;
    QPointF panRemainder_;
    double inputSensitivity_ = 1.0;
    CanvasScrollMode scrollMode_ = CanvasScrollMode::Auto;

    QTimer resizeDebounce_;
    QElapsedTimer zoomFocusCooldownTimer_;
    SmoothAnimator camAnim_{this};
    qreal camStartScale_ = 1.0;
    qreal camTargetScale_ = 1.0;
    qreal focusedBaselineScale_ = 1.0;
    QPointF camStartCenter_;
    QPointF camTargetCenter_;

    CanvasSelectionHud* selectionHud_ = nullptr;
    PerfOverlayWidget* perfHud_ = nullptr;
    QElapsedTimer frameDtTimer_;
    double lastOverlayMs_ = 0.0;
    WingOverlayManager* wings_ = nullptr;
    WorldMinimapWidget* minimap_ = nullptr;
    QPushButton* backToContentBtn_ = nullptr;
    QString voidReturnTargetId_;
    QWidget* emptyOverlay_ = nullptr;
    QLabel* emptyTitle_ = nullptr;
    QLabel* emptySub_ = nullptr;

    GhostIslandItem* ghostIsland_ = nullptr;
    bool hasPreCreateCam_ = false;
    qreal preCreateScale_ = 1.0;
    QPointF preCreateCenter_;
    bool preCreateAutoFit_ = true;

    InlineNameEditor* islandRenameEdit_ = nullptr;
    QString renamingIslandId_;
    QFrame* deletePill_ = nullptr;
    QLabel* deletePillLbl_ = nullptr;
    QPushButton* deletePillConfirmBtn_ = nullptr;
    QPushButton* deletePillCancelBtn_ = nullptr;
    QString deletingIslandId_;
};

} // namespace cviz
