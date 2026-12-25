#include "ui/WorldCanvasView.hpp"
#include "core/IslandPlacementEngine.hpp"
#include "ui/IconFactory.hpp"
#include "ui/ThemeColor.hpp"

#include <QHBoxLayout>
#include <QInputDevice>
#include <QMouseEvent>
#include <QNativeGestureEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QResizeEvent>
#include <QScrollBar>
#include <QShowEvent>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

namespace cviz {

WorldCanvasView::WorldCanvasView(QWidget* parent)
    : QGraphicsView(parent) {
    setScene(&scene_);
    scene_.setSceneRect(-25000, -25000, 50000, 50000);

    setRenderHint(QPainter::Antialiasing, true);
    setRenderHint(QPainter::TextAntialiasing, true);
    setTransformationAnchor(QGraphicsView::NoAnchor);
    setResizeAnchor(QGraphicsView::AnchorViewCenter);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setViewportUpdateMode(QGraphicsView::SmartViewportUpdate);
    setCursor(Qt::ArrowCursor);

    resizeDebounce_.setSingleShot(true);
    resizeDebounce_.setInterval(120);
    connect(&resizeDebounce_, &QTimer::timeout, this, [this]() {
        if (!autoFitEnabled_ || activeIslandId_.isEmpty()) return;
        refitActiveIsland(true, false);
    });

    camAnim_.setTargetWidget(this);

    selectionHud_ = new CanvasSelectionHud(this);
    selectionHud_->move(12, 12);

    perfHud_ = new PerfOverlayWidget(this);
    perfHud_->hide();

    wings_ = new WingOverlayManager(this, this);
    connect(wings_, &WingOverlayManager::wingStateChanged, this, [this](const WingLayoutState&) {
        updateInactiveDimming();
        repositionOverlays();
    });
    connect(wings_->actionStrip(), &IslandActionStrip::stripSizeChanged, this, &WorldCanvasView::repositionOverlays);
    connect(wings_, &WingOverlayManager::wingVisibilityAutoPanRequested, this, &WorldCanvasView::autoPanForWingChange);

    minimap_ = new WorldMinimapWidget(viewport());
    minimap_->hide();
    connect(minimap_, &WorldMinimapWidget::islandActivated, this, &WorldCanvasView::minimapIslandActivated);
    connect(minimap_, &WorldMinimapWidget::cameraPanRequested, this, [this](const QPointF& scenePt) {
        autoFitEnabled_ = false;
        camAnim_.stop();
        applyCamera(transform().m11(), scenePt);
    });

    backToContentBtn_ = new QPushButton(viewport());
    backToContentBtn_->setObjectName("BackToContentPill");
    backToContentBtn_->setIconSize(QSize(13, 13));
    backToContentBtn_->setIcon(makeUiIcon(UiIcon::CornerUpLeft, themeColor(theme_, "text0", QColor("#f8fafc")), 13));
    backToContentBtn_->setCursor(Qt::PointingHandCursor);
    backToContentBtn_->hide();
    connect(backToContentBtn_, &QPushButton::clicked, this, [this]() {
        if (!voidReturnTargetId_.isEmpty()) {
            emit backToContentRequested(voidReturnTargetId_);
        }
    });

    emptyOverlay_ = new QWidget(this);
    emptyOverlay_->setAttribute(Qt::WA_TransparentForMouseEvents);
    auto* lay = new QVBoxLayout(emptyOverlay_);
    lay->setAlignment(Qt::AlignCenter);
    emptyTitle_ = new QLabel(emptyOverlay_);
    emptyTitle_->setAlignment(Qt::AlignCenter);
    emptyTitle_->setStyleSheet("font-size: 15px; font-weight: 600;");
    emptySub_ = new QLabel(emptyOverlay_);
    emptySub_->setAlignment(Qt::AlignCenter);
    emptySub_->setWordWrap(true);
    emptySub_->setMaximumWidth(380);
    lay->addWidget(emptyTitle_);
    lay->addWidget(emptySub_);
    emptyOverlay_->hide();

    // Viewport-anchored inline rename & delete confirm overlays for islands (zero popups)
    islandRenameEdit_ = new InlineNameEditor(viewport());
    connect(islandRenameEdit_, &InlineNameEditor::committed, this, [this](const QString& newText) {
        const QString iid = renamingIslandId_;
        renamingIslandId_.clear();
        if (!iid.isEmpty()) emit islandRenameCommitted(iid, newText);
    });
    connect(islandRenameEdit_, &InlineNameEditor::cancelled, this, [this]() {
        renamingIslandId_.clear();
    });

    deletePill_ = new QFrame(viewport());
    deletePill_->setObjectName("IslandDeleteConfirmPill");
    auto* pillLay = new QHBoxLayout(deletePill_);
    pillLay->setContentsMargins(10, 5, 8, 5);
    pillLay->setSpacing(6);
    deletePillLbl_ = new QLabel(deletePill_);
    deletePillConfirmBtn_ = new QPushButton("Delete", deletePill_);
    deletePillConfirmBtn_->setObjectName("DangerPillButton");
    deletePillConfirmBtn_->setCursor(Qt::PointingHandCursor);
    deletePillCancelBtn_ = new QPushButton("Cancel", deletePill_);
    deletePillCancelBtn_->setCursor(Qt::PointingHandCursor);
    pillLay->addWidget(deletePillLbl_);
    pillLay->addWidget(deletePillConfirmBtn_);
    pillLay->addWidget(deletePillCancelBtn_);
    deletePill_->hide();
    connect(deletePillConfirmBtn_, &QPushButton::clicked, this, [this]() {
        const QString iid = deletingIslandId_;
        deletingIslandId_.clear();
        deletePill_->hide();
        if (!iid.isEmpty()) emit islandDeleteConfirmed(iid);
    });
    connect(deletePillCancelBtn_, &QPushButton::clicked, this, [this]() {
        deletingIslandId_.clear();
        deletePill_->hide();
    });
}

DsIslandItem* WorldCanvasView::addOrGetIsland(const QString& id, const QString& title, const QString& targetPath) {
    if (auto* existing = islands_.value(id, nullptr)) {
        existing->setTitle(title);
        existing->setTargetPath(targetPath);
        return existing;
    }
    auto* item = new DsIslandItem(id);
    item->setTitle(title);
    item->setTargetPath(targetPath);
    item->setTheme(theme_);
    item->setInteriorOpacityPercent(islandOpacityPercent_);
    scene_.addItem(item);
    islands_.insert(id, item);
    if (!minimapColorSlots_.contains(id)) {
        minimapColorSlots_.insert(id, nextColorSlot_++);
    }

    connect(item, &DsIslandItem::selected, this, [this](const QString& iid) {
        if (iid != activeIslandId_) {
            setActiveIsland(iid);
            emit islandSelected(iid);
        }
    });
    connect(item, &DsIslandItem::focusRequested, this, [this](const QString& iid) {
        setActiveIsland(iid);
        fitActiveIsland(true);
    });
    connect(item, &DsIslandItem::unpinRequested, this, &WorldCanvasView::islandUnpinRequested);
    connect(item, &DsIslandItem::titleBarContextMenuRequested, this, &WorldCanvasView::islandContextMenuRequested);
    connect(item, &DsIslandItem::geometryChanged, this, [this](const QString&) {
        repositionOverlays();
        emit worldGeometryChanged();
    });
    connect(item, &DsIslandItem::visualGeometryChanged, this, [this](const QString& iid) {
        if (iid == activeIslandId_) repositionOverlays();
    });
    connect(item, &DsIslandItem::nodeClicked, this, [this](const QString& iid, const QString& addr, const QString& sname) {
        pressedOnInteractiveItem_ = true;
        emit nodeClicked(iid, addr, sname);
    });
    connect(item, &DsIslandItem::nodeDoubleClicked, this, [this](const QString& iid, const QString& addr) {
        pressedOnInteractiveItem_ = true;
        emit nodeDoubleClicked(iid, addr);
    });
    connect(item, &DsIslandItem::edgeClicked, this, [this](const QString& iid, const QString& from, const QString& label, const QString& to) {
        pressedOnInteractiveItem_ = true;
        emit edgeClicked(iid, from, label, to);
    });
    connect(item, &DsIslandItem::edgeDoubleClicked, this, [this](const QString& iid, const QString& from, const QString& label, const QString& to) {
        pressedOnInteractiveItem_ = true;
        emit edgeDoubleClicked(iid, from, label, to);
    });
    connect(item, &DsIslandItem::selectionCleared, this, [this](const QString& iid) {
        pressedOnInteractiveItem_ = true;
        emit selectionCleared(iid);
    });

    refreshIslandFrames();
    return item;
}

DsIslandItem* WorldCanvasView::island(const QString& id) const {
    return islands_.value(id, nullptr);
}

void WorldCanvasView::removeIsland(const QString& id) {
    if (renamingIslandId_ == id || deletingIslandId_ == id) {
        cancelInlineActions();
    }
    auto* item = islands_.take(id);
    if (!item) return;
    minimapColorSlots_.remove(id);
    item->prepareForRemoval();
    // Disconnect and defer delete: this may run synchronously inside item's own mousePressEvent (e.g. X button).
    item->disconnect(this);
    scene_.removeItem(item);
    item->deleteLater();
    if (activeIslandId_ == id) activeIslandId_.clear();
    if (lastFocusedIslandId_ == id) {
        lastFocusedIslandId_ = islands_.isEmpty() ? QString() : islands_.keys().first();
    }
    refreshIslandFrames();
    repositionOverlays();
}

void WorldCanvasView::clearIslands() {
    cancelInlineActions();
    camAnim_.stop();
    endIslandCreationPreview(false, false);
    for (auto* it : islands_) {
        it->prepareForRemoval();
        it->disconnect(this);
        scene_.removeItem(it);
        it->deleteLater();
    }
    islands_.clear();
    minimapColorSlots_.clear();
    nextColorSlot_ = 0;
    activeIslandId_.clear();
    lastFocusedIslandId_.clear();
    hideOverlayMessage();
    repositionOverlays();
}

void WorldCanvasView::setActiveIsland(const QString& id) {
    const QString prevId = activeIslandId_;
    activeIslandId_ = id;
    if (!prevId.isEmpty() && prevId != id) {
        if (DsIslandItem* prevIsl = islands_.value(prevId, nullptr)) {
            if (!prevIsl->isExpanded() && prevIsl->frameSize() != prevIsl->restingFrameSize()) {
                prevIsl->setFrameSize(prevIsl->restingFrameSize(), false);
            }
        }
    }
    if (!id.isEmpty() && islands_.contains(id)) {
        lastFocusedIslandId_ = id;
        focusedBaselineScale_ = std::max<qreal>(0.45, transform().m11());
    }
    for (auto it = islands_.begin(); it != islands_.end(); ++it) {
        it.value()->setActive(!id.isEmpty() && it.key() == id);
    }
    updateInactiveDimming();
    repositionOverlays();
}

void WorldCanvasView::setLastFocusedIslandId(const QString& id) {
    if (islands_.contains(id)) {
        lastFocusedIslandId_ = id;
        repositionOverlays();
    }
}

void WorldCanvasView::setMinimapEnabled(bool enabled) {
    if (minimapEnabled_ == enabled) return;
    minimapEnabled_ = enabled;
    repositionOverlays();
}

void WorldCanvasView::setPerfHudVisible(bool visible) {
    if (!perfHud_) return;
    perfHud_->setVisible(visible);
    if (visible) {
        perfHud_->setTargetRefreshHz(camAnim_.refreshHz());
        frameDtTimer_.invalidate();
        positionCornerHuds();
        perfHud_->raise();
    }
}

void WorldCanvasView::refreshIslandFrames() {
    const bool unpinnable = islands_.size() > 1;
    for (auto* it : islands_) {
        it->setUnpinnable(unpinnable);
    }
}

void WorldCanvasView::updateInactiveDimming() {
    const bool dimInactive = wings_ && wings_->isAnyWingOpen() && islands_.size() > 1;
    for (auto* it : islands_) {
        it->setInactiveDimmed(dimInactive);
    }
}

void WorldCanvasView::repositionOverlays() {
    const bool trackPerf = perfHud_ && perfHud_->isVisible();
    QElapsedTimer ovTimer;
    if (trackPerf) ovTimer.start();

    if (wings_) {
        wings_->reposition(activeIslandId_.isEmpty() ? nullptr : islands_.value(activeIslandId_, nullptr));
    }
    updateVoidPillAndMinimap();
    if (trackPerf) {
        lastOverlayMs_ = ovTimer.nsecsElapsed() / 1e6;
    }
}

void WorldCanvasView::updateVoidPillAndMinimap() {
    const QRect vp = viewport()->rect();
    if (vp.width() <= 0 || vp.height() <= 0) return;

    if (minimap_) {
        const bool showMini = minimapEnabled_ && activeIslandId_.isEmpty() && !islands_.isEmpty();
        if (showMini) {
            QVector<MinimapIslandEntry> entries;
            entries.reserve(islands_.size());
            for (auto it = islands_.cbegin(); it != islands_.cend(); ++it) {
                const DsIslandItem* item = it.value();
                if (!item) continue;
                entries.push_back(MinimapIslandEntry{
                    item->islandId(),
                    item->title(),
                    item->isFramed() ? item->frameRectScene() : item->mapRectToScene(item->contentBoundsRect()),
                    item->stepCount(),
                    minimapColorSlots_.value(item->islandId(), 0),
                    item->islandId() == lastFocusedIslandId_,
                });
            }
            minimap_->updateSnapshot(entries, currentCameraRect());
            minimap_->move(std::max(10, vp.width() - minimap_->width() - 14),
                           std::max(10, vp.height() - minimap_->height() - 14));
            minimap_->show();
            minimap_->raise();
        } else {
            minimap_->hide();
        }
    }

    if (backToContentBtn_) {
        if (islands_.isEmpty()) {
            backToContentBtn_->hide();
            return;
        }
        const QRectF visibleScene = currentCameraRect();
        bool anyVisible = false;
        DsIslandItem* nearest = nullptr;
        qreal bestDistSq = 0.0;
        const QPointF camCenter = visibleScene.center();

        for (auto* item : islands_) {
            if (!item) continue;
            const QRectF r = item->isFramed() ? item->frameRectScene() : item->mapRectToScene(item->contentBoundsRect());
            if (r.intersects(visibleScene)) {
                anyVisible = true;
                break;
            }
            const QPointF d = r.center() - camCenter;
            const qreal distSq = d.x() * d.x() + d.y() * d.y();
            if (!nearest || distSq < bestDistSq) {
                nearest = item;
                bestDistSq = distSq;
            }
        }

        if (!anyVisible && nearest) {
            DsIslandItem* target = nullptr;
            if (!activeIslandId_.isEmpty()) target = islands_.value(activeIslandId_, nullptr);
            if (!target && !lastFocusedIslandId_.isEmpty()) target = islands_.value(lastFocusedIslandId_, nullptr);
            if (!target) target = nearest;

            voidReturnTargetId_ = target->islandId();
            backToContentBtn_->setText(QString("Back to %1").arg(target->title()));
            backToContentBtn_->adjustSize();
            const int bx = std::max(12, (vp.width() - backToContentBtn_->width()) / 2);
            const int by = std::max(12, vp.height() - backToContentBtn_->height() - 22);
            backToContentBtn_->move(bx, by);
            backToContentBtn_->show();
            backToContentBtn_->raise();
        } else {
            voidReturnTargetId_.clear();
            backToContentBtn_->hide();
        }
    }
}

void WorldCanvasView::positionCornerHuds() {
    if (selectionHud_) {
        selectionHud_->setMaximumWidth(std::max(240, std::min(560, width() - 24)));
        selectionHud_->move(12, 12);
        selectionHud_->raise();
    }
    if (perfHud_ && perfHud_->isVisible()) {
        const int py = (selectionHud_ && selectionHud_->isVisible())
                           ? (selectionHud_->y() + selectionHud_->height() + 8)
                           : 12;
        if (perfHud_->x() != 12 || perfHud_->y() != py) {
            perfHud_->move(12, py);
        }
        perfHud_->setTargetRefreshHz(camAnim_.refreshHz());
        perfHud_->raise();
    }
}

QPointF WorldCanvasView::suggestNextIslandPos() const {
    PlacementRequest req;
    for (auto* it : islands_) {
        const QRectF r = it->frameRectScene();
        req.existingRects.push_back({r.x(), r.y(), r.width(), r.height()});
    }
    const QString anchorId = !activeIslandId_.isEmpty() ? activeIslandId_ : lastFocusedIslandId_;
    if (DsIslandItem* anchor = islands_.value(anchorId, nullptr)) {
        const QRectF ar = anchor->frameRectScene();
        req.anchorRect = {ar.x(), ar.y(), ar.width(), ar.height()};
        req.hasAnchor = true;
    }
    const QRectF vp = currentCameraRect();
    if (!vp.isEmpty()) {
        req.viewportRect = {vp.x(), vp.y(), vp.width(), vp.height()};
        req.hasViewport = true;
    }
    const WorldPoint pt = IslandPlacementEngine::suggestPosition(req);
    return QPointF(pt.x, pt.y);
}

void WorldCanvasView::beginIslandCreationPreview(const QString& title, const QString& subtitle, bool smooth) {
    const qreal curScale = std::max<qreal>(0.15, transform().m11());
    if (!ghostIsland_) {
        preCreateScale_ = curScale;
        preCreateCenter_ = currentCameraRect().center();
        preCreateAutoFit_ = autoFitEnabled_;
        hasPreCreateCam_ = true;

        ghostIsland_ = new GhostIslandItem();
        ghostIsland_->setZValue(90.0);
        ghostIsland_->setTheme(theme_);
        scene_.addItem(ghostIsland_);
        connect(ghostIsland_, &GhostIslandItem::doubleClicked, this, &WorldCanvasView::creationGhostDoubleClicked);
    }

    const QPointF ghostPos = suggestNextIslandPos();
    ghostIsland_->setPos(ghostPos);
    ghostIsland_->setPreviewInfo(title, subtitle);

    if (viewport()->width() <= 0 || viewport()->height() <= 0) {
        repositionOverlays();
        return;
    }

    const QRectF ghostRect(ghostPos.x(), ghostPos.y(), GhostIslandItem::kWidth, GhostIslandItem::kHeight);
    QRectF contextRect = ghostRect;

    const QString anchorId = !activeIslandId_.isEmpty() ? activeIslandId_ : lastFocusedIslandId_;
    DsIslandItem* anchor = islands_.value(anchorId, nullptr);
    if (!anchor && !islands_.isEmpty()) {
        qreal bestD = 1e18;
        for (auto* it : islands_) {
            const qreal d = QLineF(it->frameRectScene().center(), ghostRect.center()).length();
            if (d < bestD) {
                bestD = d;
                anchor = it;
            }
        }
    }
    if (anchor) {
        contextRect = contextRect.united(anchor->frameRectScene());
    }

    constexpr qreal kMinCreateScale = 0.36;
    constexpr qreal kMaxCreateScale = 0.82;
    const qreal availW = std::max<qreal>(260.0, viewport()->width() - 120.0);
    const qreal availH = std::max<qreal>(200.0, viewport()->height() - 150.0);
    const qreal rawContextScale = std::min(availW / contextRect.width(), availH / contextRect.height());
    const qreal fitScale = std::clamp(rawContextScale, kMinCreateScale, kMaxCreateScale);

    const QRectF vpScene = currentCameraRect();
    const bool ghostComfortablyVisible = vpScene.width() > ghostRect.width() + 40.0 &&
                                         vpScene.height() > ghostRect.height() + 60.0 &&
                                         vpScene.adjusted(20.0, 44.0, -20.0, -20.0).contains(ghostRect);

    if (curScale > kMaxCreateScale) {
        autoFitEnabled_ = false;
        animateCameraTo(fitScale, contextRect.center(), smooth);
    } else if (curScale < kMinCreateScale) {
        autoFitEnabled_ = false;
        const qreal gentleIn = std::min(fitScale, std::clamp(curScale * 1.45, kMinCreateScale, 0.56));
        animateCameraTo(gentleIn, contextRect.center(), smooth);
    } else if (!ghostComfortablyVisible) {
        autoFitEnabled_ = false;
        animateCameraTo(curScale, contextRect.center(), smooth);
    }

    repositionOverlays();
}

void WorldCanvasView::updateIslandCreationPreview(const QString& title, const QString& subtitle) {
    if (ghostIsland_) {
        ghostIsland_->setPreviewInfo(title, subtitle);
    }
}

QPointF WorldCanvasView::creationGhostPos() const {
    return ghostIsland_ ? ghostIsland_->pos() : suggestNextIslandPos();
}

void WorldCanvasView::endIslandCreationPreview(bool restoreCamera, bool smooth) {
    if (ghostIsland_) {
        scene_.removeItem(ghostIsland_);
        delete ghostIsland_;
        ghostIsland_ = nullptr;
    }
    if (restoreCamera && hasPreCreateCam_) {
        autoFitEnabled_ = preCreateAutoFit_;
        animateCameraTo(preCreateScale_, preCreateCenter_, smooth);
    }
    hasPreCreateCam_ = false;
    repositionOverlays();
}

void WorldCanvasView::setTheme(const Theme& theme) {
    theme_ = theme;
    for (auto* it : islands_) {
        it->setTheme(theme);
    }
    if (ghostIsland_) {
        ghostIsland_->setTheme(theme);
    }
    if (selectionHud_) {
        selectionHud_->setTheme(theme);
    }
    if (perfHud_) {
        perfHud_->setTheme(theme);
    }
    if (wings_) {
        wings_->applyTheme(theme);
    }
    if (minimap_) {
        minimap_->setTheme(theme);
    }
    if (backToContentBtn_) {
        backToContentBtn_->setIcon(makeUiIcon(UiIcon::CornerUpLeft, themeColor(theme, "text0", QColor("#f8fafc")), 13));
    }
    if (islandRenameEdit_) {
        islandRenameEdit_->applyTheme(theme);
    }
    styleInlineDeletePill();
    viewport()->update();
}

void WorldCanvasView::setIslandOpacityPercent(int percent) {
    islandOpacityPercent_ = std::clamp(percent, 0, 100);
    for (auto* it : islands_) {
        it->setInteriorOpacityPercent(islandOpacityPercent_);
    }
}

void WorldCanvasView::drawBackground(QPainter* painter, const QRectF& rect) {
    painter->fillRect(rect, themeColor(theme_, "canvasBg", QColor("#090d16")));

    const qreal gridSize = 48.0;
    const QColor gridCol = themeColor(theme_, "canvasGrid", QColor("#162033"));
    painter->setPen(QPen(gridCol, 1.0));

    const qreal left = std::floor(rect.left() / gridSize) * gridSize;
    const qreal top = std::floor(rect.top() / gridSize) * gridSize;
    for (qreal x = left; x < rect.right(); x += gridSize) {
        painter->drawLine(QPointF(x, rect.top()), QPointF(x, rect.bottom()));
    }
    for (qreal y = top; y < rect.bottom(); y += gridSize) {
        painter->drawLine(QPointF(rect.left(), y), QPointF(rect.right(), y));
    }
}

void WorldCanvasView::paintEvent(QPaintEvent* event) {
    if (!perfHud_ || !perfHud_->isVisible()) {
        QGraphicsView::paintEvent(event);
        return;
    }

    // Ignore partial viewport damage caused by PerfOverlayWidget repainting itself
    const QRect r = event->rect();
    const QRect pGeo = perfHud_->geometry().adjusted(-2, -2, 2, 2);
    if (r.width() <= pGeo.width() && r.height() <= pGeo.height() && pGeo.contains(r)) {
        QGraphicsView::paintEvent(event);
        return;
    }

    const int py = (selectionHud_ && selectionHud_->isVisible())
                       ? (selectionHud_->y() + selectionHud_->height() + 8)
                       : 12;
    if (perfHud_->x() != 12 || perfHud_->y() != py) {
        perfHud_->move(12, py);
    }

    QElapsedTimer pt;
    pt.start();
    QGraphicsView::paintEvent(event);
    const double paintMs = pt.nsecsElapsed() / 1e6;
    double dtMs = 8.33;
    if (frameDtTimer_.isValid()) {
        dtMs = frameDtTimer_.nsecsElapsed() / 1e6;
        frameDtTimer_.restart();
    } else {
        frameDtTimer_.start();
    }
    perfHud_->recordFrame(paintMs, lastOverlayMs_, dtMs);
}

void WorldCanvasView::showOverlayMessage(const QString& title, const QString& subtitle, bool isError) {
    emptyTitle_->setText(title);
    emptySub_->setText(subtitle);
    const QColor tCol = isError ? themeColor(theme_, "red", QColor("#ef4444")) : themeColor(theme_, "text0");
    emptyTitle_->setStyleSheet(QString("font-size: 15px; font-weight: 700; color: %1;").arg(tCol.name()));
    emptySub_->setStyleSheet(QString("font-size: 12px; color: %1;").arg(themeColor(theme_, "text2").name()));
    emptyOverlay_->setGeometry(rect());
    emptyOverlay_->show();
}

void WorldCanvasView::hideOverlayMessage() {
    emptyOverlay_->hide();
}

void WorldCanvasView::renderActiveState(
    const QString& islandId,
    const TraceStep* step,
    const TraceStep* prevStep,
    const AppSettings& settings,
    const CompileError* compileError,
    bool isNewTrace
) {
    DsIslandItem* isl = islands_.value(islandId, nullptr);
    if (!isl) return;

    refreshIslandFrames();
    const bool singleMode = (islands_.size() <= 1);

    if (isNewTrace && singleMode) {
        hasFittedTrace_ = false;
        autoFitEnabled_ = true;
        lastBoundsKey_.clear();
    }

    if (compileError) {
        isl->clearScene();
        hideOverlayMessage();
        repositionOverlays();
        return;
    }

    isl->applyStep(step, prevStep, settings, !isNewTrace);
    hideOverlayMessage();

    if (singleMode && !hasFittedTrace_) {
        hasFittedTrace_ = true;
        fitActiveIsland(false);
    }
    repositionOverlays();
}

void WorldCanvasView::renderIslandSnapshot(
    const QString& islandId,
    const TraceStep* step,
    const AppSettings& settings,
    bool hasError
) {
    DsIslandItem* isl = islands_.value(islandId, nullptr);
    if (!isl) return;
    refreshIslandFrames();
    if (hasError || !step) {
        isl->clearScene();
    } else {
        isl->applyStep(step, nullptr, settings, false);
    }
}

void WorldCanvasView::applyCamera(qreal scale, const QPointF& sceneCenter) {
    const qreal clamped = std::clamp(scale, 0.15, 3.0);
    setTransform(QTransform::fromScale(clamped, clamped));
    centerOn(sceneCenter);
    repositionOverlays();
}

void WorldCanvasView::animateCameraTo(qreal targetScale, const QPointF& targetCenter, bool smooth) {
    const qreal clampedScale = std::clamp(targetScale, 0.15, 3.0);
    camAnim_.stop();
    if (!smooth) {
        applyCamera(clampedScale, targetCenter);
        return;
    }
    camStartScale_ = std::max<qreal>(0.15, transform().m11());
    camStartCenter_ = currentCameraRect().center();
    camTargetScale_ = clampedScale;
    camTargetCenter_ = targetCenter;
    camAnim_.setTargetWidget(this);
    camAnim_.start(
        260,
        [this](qreal t) {
            const qreal ratio = std::max<qreal>(0.01, camTargetScale_) / std::max<qreal>(0.01, camStartScale_);
            const qreal s = camStartScale_ * std::pow(ratio, t);
            const QPointF c = camStartCenter_ + (camTargetCenter_ - camStartCenter_) * t;
            applyCamera(s, c);
        },
        [this]() {
            if (camTargetScale_ > 0.0) {
                applyCamera(camTargetScale_, camTargetCenter_);
            }
        }
    );
}

QPointF WorldCanvasView::computeBalancedSceneCenter(const QRectF& cardSceneRect, qreal scale) const {
    const QRect vp = viewport()->rect();
    const QRect safeVp = vp.adjusted(3, 3, -3, -3);
    const qreal s = std::max<qreal>(0.15, scale);
    const qreal cardW = cardSceneRect.width() * s;
    const qreal cardH = cardSceneRect.height() * s;

    qreal desiredCardCx = safeVp.center().x();
    qreal desiredCardCy = safeVp.center().y();

    if (wings_) {
        const QRect hypoCard(0, 0, qRound(cardW), qRound(cardH));
        const QRect hypoUnion = wings_->computeOpenUnionRect(hypoCard);
        const qreal offX = hypoUnion.center().x() - hypoCard.center().x();
        const qreal offY = hypoUnion.center().y() - hypoCard.center().y();
        desiredCardCx = safeVp.center().x() - offX;
        desiredCardCy = safeVp.center().y() - offY;
    }

    if (cardW <= safeVp.width()) {
        desiredCardCx = std::clamp(desiredCardCx, safeVp.left() + cardW * 0.5, safeVp.right() - cardW * 0.5);
    } else {
        desiredCardCx = safeVp.center().x();
    }
    if (cardH <= safeVp.height()) {
        desiredCardCy = std::clamp(desiredCardCy, safeVp.top() + cardH * 0.5, safeVp.bottom() - cardH * 0.5);
    } else {
        desiredCardCy = safeVp.center().y();
    }

    return QPointF(
        cardSceneRect.center().x() + (vp.width() * 0.5 - desiredCardCx) / s,
        cardSceneRect.center().y() + (vp.height() * 0.5 - desiredCardCy) / s
    );
}

void WorldCanvasView::fitRect(const QRectF& targetRect, bool smooth) {
    if (targetRect.isEmpty() || viewport()->width() <= 0 || viewport()->height() <= 0) return;
    const QRectF padded = targetRect.adjusted(-64.0, -64.0, 64.0, 64.0);
    const qreal sx = viewport()->width() / padded.width();
    const qreal sy = viewport()->height() / padded.height();
    const qreal targetScale = std::clamp(std::min(sx, sy), 0.15, 1.0);
    animateCameraTo(targetScale, padded.center(), smooth);
}

void WorldCanvasView::fitRectWithMargins(const QRectF& cardSceneRect, const QMargins& marginsPx, bool smooth) {
    if (cardSceneRect.isEmpty() || viewport()->width() <= 0 || viewport()->height() <= 0) return;

    const QRect vp = viewport()->rect();
    const QRect safeVp = vp.adjusted(3, 3, -3, -3);
    const qreal availW = std::max(260.0, static_cast<qreal>(safeVp.width() - marginsPx.left() - marginsPx.right()));
    const qreal availH = std::max(200.0, static_cast<qreal>(safeVp.height() - marginsPx.top() - marginsPx.bottom()));

    // Fill optimal space cleanly between open flanks (soft 1.45x ceiling keeps HiDPI chrome crisp)
    const qreal rawScale = std::min(availW / cardSceneRect.width(), availH / cardSceneRect.height());
    const qreal targetScale = std::clamp(rawScale, 0.45, 1.45);
    if (!activeIslandId_.isEmpty()) {
        focusedBaselineScale_ = targetScale;
    }

    animateCameraTo(targetScale, computeBalancedSceneCenter(cardSceneRect, targetScale), smooth);
}

void WorldCanvasView::refitActiveIsland(bool smooth, bool resetManualFrame) {
    autoFitEnabled_ = true;
    const QString targetId = activeIslandId_.isEmpty() ? lastFocusedIslandId_ : activeIslandId_;
    DsIslandItem* isl = islands_.value(targetId, nullptr);
    if (!isl && !islands_.isEmpty()) isl = islands_.first();
    if (!isl) return;
    if (!isVisible()) {
        pendingFitActive_ = true;
        return;
    }
    pendingFitActive_ = false;
    if (resetManualFrame) {
        isl->setManualFrameLocked(false);
    }

    if (wings_) {
        if (!wings_->isAnyWingOpen()) {
            if (!isl->isExpanded() && !isl->isManualFrameLocked()) {
                isl->setFrameSize(isl->restingFrameSize(), false);
            }
            const QRect vp = viewport()->rect();
            const qreal availW = std::max(260.0, vp.width() * 0.65);
            const qreal availH = std::max(200.0, vp.height() * 0.65);
            const QRectF cardScene = isl->frameRectScene();
            const qreal targetScale = std::clamp(
                std::min(availW / cardScene.width(), availH / cardScene.height()),
                0.45,
                1.45
            );
            animateCameraTo(targetScale, computeBalancedSceneCenter(cardScene, targetScale), smooth);
            return;
        }

        const QMargins marginsPx = wings_->computeWingsMarginsPx();
        const QRect safeVp = viewport()->rect().adjusted(3, 3, -3, -3);
        const qreal availW = std::max(260.0, static_cast<qreal>(safeVp.width() - marginsPx.left() - marginsPx.right()));
        const qreal availH = std::max(200.0, static_cast<qreal>(safeVp.height() - marginsPx.top() - marginsPx.bottom()));

        if (!isl->isExpanded() && !isl->isManualFrameLocked()) {
            const QSizeF baseSize = isl->restingFrameSize();
            const qreal minScaleForFrame = std::max({0.45, availW / 1360.0, availH / 960.0});
            const qreal maxScale = std::max(1.45, minScaleForFrame);
            const qreal baseScale = std::clamp(
                std::min(availW / baseSize.width(), availH / baseSize.height()),
                minScaleForFrame,
                maxScale
            );
            const qreal adaptedW = std::clamp(availW / baseScale, 340.0, 1360.0);
            const qreal adaptedH = std::clamp(availH / baseScale, 220.0, 960.0);
            isl->setFrameSize(QSizeF(adaptedW, adaptedH), false);
        }
        fitRectWithMargins(isl->frameRectScene(), marginsPx, smooth);
    } else {
        fitRect(isl->frameRectScene(), smooth);
    }
}

void WorldCanvasView::fitActiveIsland(bool smooth) {
    refitActiveIsland(smooth, true);
}

void WorldCanvasView::autoPanForWingChange(int /*wingIndex*/, bool opened) {
    if (activeIslandId_.isEmpty()) return;
    DsIslandItem* isl = islands_.value(activeIslandId_, nullptr);
    if (!isl || !wings_ || !isVisible()) return;

    if (autoFitEnabled_) {
        refitActiveIsland(true, false);
        return;
    }

    const QRectF cardScene = isl->frameRectScene();
    const QRect vp = viewport()->rect();
    const QRect safeVp = vp.adjusted(3, 3, -3, -3);
    const qreal curScale = std::clamp(transform().m11(), 0.45, 3.0);

    if (!opened) {
        // Gentle pan-only re-center when closing a wing (keep user's exact zoom)
        animateCameraTo(curScale, computeBalancedSceneCenter(cardScene, curScale), true);
        return;
    }

    const QRect cardPx = mapFromScene(cardScene).boundingRect();
    const QRect unionPx = wings_->computeOpenUnionRect(cardPx);
    if (safeVp.contains(unionPx)) {
        return; // Already cleanly visible: zero camera jump
    }

    // Check if union fits at curScale; only scale down (never zoom in above curScale)
    const QMargins m = wings_->computeWingsMarginsPx();
    const qreal availW = std::max(260.0, static_cast<qreal>(safeVp.width() - m.left() - m.right()));
    const qreal availH = std::max(200.0, static_cast<qreal>(safeVp.height() - m.top() - m.bottom()));
    const qreal fitScale = std::clamp(
        std::min(availW / cardScene.width(), availH / cardScene.height()),
        0.45,
        std::min<qreal>(curScale, 1.45)
    );
    const qreal s = (unionPx.width() <= safeVp.width() && unionPx.height() <= safeVp.height()) ? curScale : fitScale;
    animateCameraTo(s, computeBalancedSceneCenter(cardScene, s), true);
}

void WorldCanvasView::zoomByStep(int direction) {
    if (direction == 0 || !viewport()) return;
    const qreal factor = (direction > 0) ? 1.15 : (1.0 / 1.15);
    if (!activeIslandId_.isEmpty()) {
        if (DsIslandItem* activeIsl = islands_.value(activeIslandId_, nullptr)) {
            const QSizeF sz = activeIsl->frameSize();
            activeIsl->zoomContentAround(factor, QPointF(sz.width() * 0.5, sz.height() * 0.5));
            return;
        }
    }
    const QPointF center = viewport()->rect().center();
    applyCursorZoom(center, factor);
}

void WorldCanvasView::toggleExpandActiveIsland() {
    DsIslandItem* isl = islands_.value(activeIslandId_, nullptr);
    if (!isl) return;
    if (isl->isExpanded()) {
        isl->setExpandedFrame(false);
        repositionOverlays();
        return;
    }
    const QMargins m = wings_ ? wings_->computeWingsMarginsPx() : QMargins(24, 48, 24, 56);
    const qreal s = std::max(0.42, transform().m11());
    const qreal targetPxW = std::max(380.0, viewport()->width() - m.left() - m.right() - 28.0);
    const qreal targetPxH = std::max(280.0, viewport()->height() - m.top() - m.bottom() - 28.0);
    isl->setExpandedFrame(true, QSizeF(targetPxW / s, targetPxH / s));
    fitActiveIsland(true);
}

QRectF WorldCanvasView::currentCameraRect() const {
    return mapToScene(viewport()->rect()).boundingRect();
}

void WorldCanvasView::setCameraRect(const QRectF& rect) {
    if (rect.isEmpty() || viewport()->width() <= 0 || viewport()->height() <= 0) return;
    autoFitEnabled_ = false;
    camAnim_.stop();
    const qreal sx = viewport()->width() / rect.width();
    const qreal sy = viewport()->height() / rect.height();
    applyCamera(std::min(sx, sy), rect.center());
}

void WorldCanvasView::setInputSensitivity(double multiplier) {
    inputSensitivity_ = std::clamp(multiplier, 0.5, 2.0);
}

void WorldCanvasView::setScrollMode(CanvasScrollMode mode) {
    scrollMode_ = mode;
}

bool WorldCanvasView::viewportEvent(QEvent* event) {
    if (event->type() == QEvent::NativeGesture) {
        auto* ng = static_cast<QNativeGestureEvent*>(event);
        const Qt::NativeGestureType gtype = ng->gestureType();
        if (gtype == Qt::BeginNativeGesture || gtype == Qt::EndNativeGesture) {
            event->accept();
            return true;
        }
        if (gtype == Qt::ZoomNativeGesture) {
            const qreal factor = std::clamp(1.0 + ng->value() * inputSensitivity_, 0.5, 2.0);
            if (!qFuzzyCompare(factor, 1.0)) {
                applyCursorZoom(ng->position(), factor);
            }
            event->accept();
            return true;
        }
    }
    return QGraphicsView::viewportEvent(event);
}

void WorldCanvasView::panViewportBy(const QPointF& logicalDelta) {
    if (logicalDelta.isNull()) return;
    autoFitEnabled_ = false;
    camAnim_.stop();

    panRemainder_ += logicalDelta;
    const int stepX = static_cast<int>(std::trunc(panRemainder_.x()));
    const int stepY = static_cast<int>(std::trunc(panRemainder_.y()));
    panRemainder_ -= QPointF(stepX, stepY);

    if (stepX != 0) horizontalScrollBar()->setValue(horizontalScrollBar()->value() - stepX);
    if (stepY != 0) verticalScrollBar()->setValue(verticalScrollBar()->value() - stepY);
    repositionOverlays();
}

void WorldCanvasView::applyCursorZoom(const QPointF& cursorViewPos, qreal factor) {
    if (zoomFocusCooldownTimer_.isValid() && zoomFocusCooldownTimer_.elapsed() < 280) {
        return;
    }

    if (!activeIslandId_.isEmpty()) {
        if (DsIslandItem* activeIsl = islands_.value(activeIslandId_, nullptr)) {
            const QPointF scenePos = mapToScene(cursorViewPos.toPoint());
            const QPointF localPos = activeIsl->mapFromScene(scenePos);
            if (activeIsl->isContentPointInside(localPos)) {
                activeIsl->zoomContentAround(factor, localPos);
                return;
            }
        }
    }

    autoFitEnabled_ = false;
    camAnim_.stop();

    const qreal currentScale = transform().m11();
    const qreal maxScale = activeIslandId_.isEmpty()
        ? 3.0
        : std::max<qreal>(1.20, focusedBaselineScale_);
    const qreal nextScale = std::clamp(currentScale * factor, 0.15, maxScale);

    const QPointF sceneBefore = mapToScene(cursorViewPos.toPoint());

    setTransform(QTransform::fromScale(nextScale, nextScale));

    const QPointF newViewPos = mapFromScene(sceneBefore);
    const QPointF viewDelta = newViewPos - cursorViewPos;
    horizontalScrollBar()->setValue(horizontalScrollBar()->value() + qRound(viewDelta.x()));
    verticalScrollBar()->setValue(verticalScrollBar()->value() + qRound(viewDelta.y()));

    // Auto-unfocus into World Explore mode before the focused card shrinks far beneath 1:1 wings
    if (factor < 1.0 && !activeIslandId_.isEmpty()) {
        const qreal unfocusThreshold = std::min<qreal>(0.78, focusedBaselineScale_ * 0.82);
        if (nextScale < unfocusThreshold) {
            emit zoomedOutUnfocusRequested();
            return;
        }
    }

    // Auto-focus when zooming into an island in World Explore mode (hysteresis above 0.78x unfocus)
    if (factor > 1.0 && activeIslandId_.isEmpty() && !ghostIsland_) {
        DsIslandItem* hitIsland = nullptr;
        for (auto* item : islands_) {
            if (!item || !item->frameRectScene().contains(sceneBefore)) continue;
            if (!hitIsland || item->zValue() > hitIsland->zValue()) {
                hitIsland = item;
            }
        }
        if (hitIsland) {
            const QRectF frameScene = hitIsland->frameRectScene();
            const QSize vpSize = viewport()->size();
            const qreal pxW = frameScene.width() * nextScale;
            const qreal pxH = frameScene.height() * nextScale;
            const bool scaleHit = (nextScale >= 0.92);
            const bool coverageHit =
                (nextScale >= 0.80) &&
                vpSize.width() > 0 && vpSize.height() > 0 &&
                (pxW >= vpSize.width() * 0.55 || pxH >= vpSize.height() * 0.55);
            if (scaleHit || coverageHit) {
                zoomFocusCooldownTimer_.start();
                emit zoomedInFocusRequested(hitIsland->islandId());
                if (activeIslandId_.isEmpty()) {
                    repositionOverlays();
                }
                return;
            }
        }
    }

    repositionOverlays();
}

namespace {

enum class ScrollIntent {
    Pan2D,
    Zoom,
};

ScrollIntent classifyWheelIntent(
    CanvasScrollMode mode,
    Qt::MouseEventSource source,
    Qt::ScrollPhase phase,
    bool ctrlPressed
) {
    if (ctrlPressed) return ScrollIntent::Zoom;
    if (mode == CanvasScrollMode::MouseZoom) return ScrollIntent::Zoom;
    if (mode == CanvasScrollMode::TrackpadPan) return ScrollIntent::Pan2D;
    // Auto: Wayland (Qt 6.11 & 6.12 LTS) + macOS set MouseEventSynthesizedBySystem and/or
    // ScrollPhase != NoScrollPhase exclusively for trackpad/continuous gestures.
    // Never check hasPixelDelta() here—Qt 6.12 Wayland populates pixelDelta for physical mice too.
    const bool isTrackpadGesture =
        (source == Qt::MouseEventSynthesizedBySystem) || (phase != Qt::NoScrollPhase);
    return isTrackpadGesture ? ScrollIntent::Pan2D : ScrollIntent::Zoom;
}

} // namespace

void WorldCanvasView::wheelEvent(QWheelEvent* event) {
    const Qt::ScrollPhase phase = event->phase();
    if (phase == Qt::ScrollBegin || phase == Qt::ScrollEnd) {
        panRemainder_ = QPointF();
        if (event->pixelDelta().isNull() && event->angleDelta().isNull()) {
            event->accept();
            return;
        }
    }

    const bool isZoomModifier = (event->modifiers() & Qt::ControlModifier) != 0;
    const ScrollIntent intent = classifyWheelIntent(scrollMode_, event->source(), phase, isZoomModifier);

    if (intent == ScrollIntent::Pan2D) {
        QPointF panDelta = event->hasPixelDelta()
            ? QPointF(event->pixelDelta())
            : QPointF(event->angleDelta()) * 0.5;
        if (panDelta.isNull()) {
            event->accept();
            return;
        }
        panDelta *= inputSensitivity_;

        if (!activeIslandId_.isEmpty()) {
            if (DsIslandItem* activeIsl = islands_.value(activeIslandId_, nullptr)) {
                const QPointF scenePos = mapToScene(event->position().toPoint());
                const QPointF localPos = activeIsl->mapFromScene(scenePos);
                if (activeIsl->isContentPointInside(localPos)) {
                    const qreal viewScale = std::max<qreal>(0.01, transform().m11());
                    activeIsl->panContentBy(panDelta / viewScale);
                    event->accept();
                    return;
                }
            }
        }
        panViewportBy(panDelta);
        event->accept();
        return;
    }

    // Zoom path: mouse wheel (discrete or high-res) or Ctrl+Scroll (Windows/X11 pinch)
    if (phase == Qt::ScrollMomentum) {
        event->accept();
        return;
    }

    qreal delta = event->angleDelta().y();
    if (delta == 0.0 && event->hasPixelDelta()) {
        delta = event->pixelDelta().y() * 2.0;
    }
    if (delta == 0.0) {
        event->accept();
        return;
    }

    bool insideActiveIsland = false;
    if (!activeIslandId_.isEmpty()) {
        if (DsIslandItem* activeIsl = islands_.value(activeIslandId_, nullptr)) {
            const QPointF scenePos = mapToScene(event->position().toPoint());
            insideActiveIsland = activeIsl->isContentPointInside(activeIsl->mapFromScene(scenePos));
        }
    }

    const qreal base = insideActiveIsland ? 1.15 : 1.12;
    const qreal steps = (delta / 120.0) * inputSensitivity_;
    const qreal factor = std::pow(base, steps);
    applyCursorZoom(event->position(), factor);
    event->accept();
}

void WorldCanvasView::styleInlineDeletePill() {
    if (!deletePill_) return;
    const QColor red = themeColor(theme_, "red", QColor("#ef4444"));
    const QColor bg = themeColor(theme_, "bg1", QColor("#111827"));
    const QColor text0 = themeColor(theme_, "text0", QColor("#f1f5f9"));
    const QColor dangerFg = contrastForeground(red);
    deletePill_->setStyleSheet(QStringLiteral(
        "QFrame#IslandDeleteConfirmPill { background-color: %1; border: 1.5px solid %2; border-radius: 6px; }"
        "QFrame#IslandDeleteConfirmPill QLabel { color: %3; font-size: 12px; }"
        "QPushButton#DangerPillButton { background-color: %2; color: %4; border: none; "
        "border-radius: 4px; padding: 3px 10px; font-weight: 600; }"
        "QPushButton#DangerPillButton:hover { background-color: %5; }"
    ).arg(bg.name(), red.name(), text0.name(), dangerFg.name(), red.lighter(112).name()));
}

void WorldCanvasView::beginInlineIslandRename(
    const QString& islandId,
    const QString& initialName,
    bool selectBasenameOnly,
    InlineNameEditor::Validator validator
) {
    auto* item = islands_.value(islandId, nullptr);
    if (!item || !islandRenameEdit_) return;
    cancelInlineActions();
    renamingIslandId_ = islandId;

    const QRectF tbScene = item->titleBarSceneRect();
    const QPoint tl = mapFromScene(tbScene.topLeft());
    const QPoint br = mapFromScene(tbScene.bottomRight());
    const int vpW = std::max(200, viewport()->width());
    const int vpH = std::max(80, viewport()->height());
    const int w = std::clamp(br.x() - tl.x() - 48, 170, std::min(320, vpW - 16));
    const int h = 26;
    const int x = std::clamp(tl.x() + 8, 8, std::max(8, vpW - w - 8));
    const int y = std::clamp(tl.y() + std::max(0, (br.y() - tl.y() - h) / 2), 8, std::max(8, vpH - h - 8));
    islandRenameEdit_->setGeometry(x, y, w, h);
    islandRenameEdit_->beginEdit(initialName, selectBasenameOnly, std::move(validator), {}, true);
}

void WorldCanvasView::showInlineIslandDeleteConfirm(const QString& islandId, const QString& label) {
    auto* item = islands_.value(islandId, nullptr);
    if (!item || !deletePill_) return;
    cancelInlineActions();
    deletingIslandId_ = islandId;

    deletePillLbl_->setText(QStringLiteral("Delete %1 permanently?").arg(label));
    styleInlineDeletePill();
    deletePill_->adjustSize();

    const QRectF tbScene = item->titleBarSceneRect();
    const QPoint tl = mapFromScene(tbScene.topLeft());
    const int vpW = std::max(240, viewport()->width());
    const int vpH = std::max(80, viewport()->height());
    const int w = deletePill_->width();
    const int h = deletePill_->height();
    const int x = std::clamp(tl.x() + 6, 8, std::max(8, vpW - w - 8));
    const int y = std::clamp(tl.y() + 2, 8, std::max(8, vpH - h - 8));
    deletePill_->move(x, y);
    deletePill_->show();
    deletePill_->raise();
}

bool WorldCanvasView::cancelInlineActions() {
    bool did = false;
    if (islandRenameEdit_ && islandRenameEdit_->isEditing()) {
        renamingIslandId_.clear();
        islandRenameEdit_->cancelEdit();
        did = true;
    }
    if (deletePill_ && deletePill_->isVisible()) {
        deletingIslandId_.clear();
        deletePill_->hide();
        did = true;
    }
    return did;
}

void WorldCanvasView::mousePressEvent(QMouseEvent* event) {
    cancelInlineActions();
    pressedOnInteractiveItem_ = false;
    if (event->button() == Qt::MiddleButton) {
        panning_ = true;
        panStart_ = event->pos();
        panStartScroll_ = QPoint(horizontalScrollBar()->value(), verticalScrollBar()->value());
        setCursor(Qt::ClosedHandCursor);
        event->accept();
        return;
    }

    // Let framed islands handle titlebar drag / scale grip / close button first
    QGraphicsView::mousePressEvent(event);
    if (event->isAccepted()) return;

    if (event->button() == Qt::LeftButton) {
        panning_ = true;
        panStart_ = event->pos();
        panStartScroll_ = QPoint(horizontalScrollBar()->value(), verticalScrollBar()->value());
        setCursor(Qt::ClosedHandCursor);
        event->accept();
    }
}

void WorldCanvasView::mouseMoveEvent(QMouseEvent* event) {
    if (panning_) {
        const QPoint delta = event->pos() - panStart_;
        if (delta.manhattanLength() > 3) {
            autoFitEnabled_ = false;
            camAnim_.stop();
        }
        horizontalScrollBar()->setValue(panStartScroll_.x() - delta.x());
        verticalScrollBar()->setValue(panStartScroll_.y() - delta.y());
        repositionOverlays();
        event->accept();
        return;
    }
    QGraphicsView::mouseMoveEvent(event);
}

void WorldCanvasView::mouseReleaseEvent(QMouseEvent* event) {
    if (panning_ && (event->button() == Qt::LeftButton || event->button() == Qt::MiddleButton)) {
        const QPoint delta = event->pos() - panStart_;
        panning_ = false;
        setCursor(Qt::ArrowCursor);
        if (event->button() == Qt::LeftButton && !pressedOnInteractiveItem_ && delta.manhattanLength() <= 3) {
            emit emptyCanvasClicked();
        }
        event->accept();
        return;
    }
    QGraphicsView::mouseReleaseEvent(event);
}

void WorldCanvasView::mouseDoubleClickEvent(QMouseEvent* event) {
    QGraphicsView::mouseDoubleClickEvent(event);
    if (event->isAccepted()) return;

    if (event->button() == Qt::LeftButton) {
        fitActiveIsland(true);
        event->accept();
    }
}

void WorldCanvasView::resizeEvent(QResizeEvent* event) {
    QGraphicsView::resizeEvent(event);
    positionCornerHuds();
    repositionOverlays();
    if (emptyOverlay_ && emptyOverlay_->isVisible()) {
        emptyOverlay_->setGeometry(rect());
    }
    resizeDebounce_.start();
}

void WorldCanvasView::showEvent(QShowEvent* event) {
    QGraphicsView::showEvent(event);
    positionCornerHuds();
    if (pendingFitActive_) {
        QTimer::singleShot(0, this, [this]() {
            if (pendingFitActive_ && isVisible()) {
                fitActiveIsland(false);
            }
        });
    } else {
        QTimer::singleShot(0, this, [this]() {
            if (isVisible()) repositionOverlays();
        });
    }
}

} // namespace cviz
