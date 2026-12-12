#include "ui/WingOverlayManager.hpp"
#include "ui/AsmDock.hpp"
#include "ui/CodeEditorDock.hpp"
#include "ui/InspectorDock.hpp"
#include "ui/RegistersDock.hpp"
#include "ui/StructXRayDock.hpp"

#include <QApplication>
#include <algorithm>
#include <array>

namespace cviz {

namespace {

constexpr int kOpenWingGapPx = 6;
constexpr std::array<const char*, 3> kNotchLabels{"‹ 1", "2 ›", "‹ 3"};
constexpr std::array<const char*, 3> kNotchTips{
    "Toggle Inspector / Registers wing (1)",
    "Toggle C / C++ Source wing (2)",
    "Toggle x86-64 ASM / Struct X-Ray wing (3)",
};

void setGeometryIfChanged(QWidget* w, const QRect& r) {
    if (w && w->geometry() != r) {
        w->setGeometry(r);
    }
}

void moveIfChanged(QWidget* w, int x, int y) {
    if (w && (w->x() != x || w->y() != y)) {
        w->move(x, y);
    }
}

} // namespace

WingOverlayManager::WingOverlayManager(QGraphicsView* view, QObject* parent)
    : QObject(parent), view_(view) {
    saveDebounceTimer_.setSingleShot(true);
    saveDebounceTimer_.setInterval(400);
    connect(&saveDebounceTimer_, &QTimer::timeout, this, &WingOverlayManager::flushPendingSave);

    QWidget* vp = view_->viewport();

    miniPlayer_ = new IslandMiniPlayer(vp);
    miniPlayer_->hide();

    actionStrip_ = new IslandActionStrip(vp);
    actionStrip_->show();

    wings_[0] = new WingShellWidget(WingShellWidget::Side::Left, "1", vp);
    wings_[1] = new WingShellWidget(WingShellWidget::Side::Right, "2", vp);
    wings_[2] = new WingShellWidget(WingShellWidget::Side::Left, "3", vp);

    for (int i = 0; i < 3; ++i) {
        wings_[static_cast<size_t>(i)]->hide();

        auto* notch = new QPushButton(QString::fromUtf8(kNotchLabels[static_cast<size_t>(i)]), vp);
        notch->setObjectName("WingNotch");
        notch->setCheckable(true);
        notch->setToolTip(QString::fromUtf8(kNotchTips[static_cast<size_t>(i)]));
        notch->setCursor(Qt::PointingHandCursor);
        notch->setFixedSize(22, 42);
        notch->hide();
        notches_[static_cast<size_t>(i)] = notch;

        connect(notch, &QPushButton::clicked, this, [this, i]() {
            toggleWing(i);
        });
        connect(wings_[static_cast<size_t>(i)], &WingShellWidget::collapseRequested, this, [this, i]() {
            setWingOpen(i, false, true);
        });
        connect(wings_[static_cast<size_t>(i)], &WingShellWidget::outerResized, this, [this, i](const QSize& sz) {
            if (i == 0) {
                state_.widthLeft = sz.width();
                state_.heightLeft = sz.height();
            } else if (i == 1) {
                state_.widthRight = sz.width();
                state_.heightRight = sz.height();
            } else if (i == 2) {
                state_.widthLeft = sz.width();
                state_.heightLowerLeft = sz.height();
            }
            emit wingStateChanged(state_);
        });
        connect(wings_[static_cast<size_t>(i)], &WingShellWidget::resizeFinished, this, [this]() {
            scheduleSaveState();
        });
    }

    connect(wings_[0], &WingShellWidget::tabChanged, this, [this](int idx) {
        state_.leftTab = idx;
        scheduleSaveState();
    });
    connect(wings_[2], &WingShellWidget::tabChanged, this, [this](int idx) {
        state_.lowerLeftTab = idx;
        scheduleSaveState();
    });
}

void WingOverlayManager::setupPanels(
    InspectorDock* inspector,
    RegistersDock* registers,
    CodeEditorDock* codeEditor,
    AsmDock* asmPanel,
    StructXRayDock* structXRay,
    QWidget* codeHeaderWidget
) {
    wings_[0]->addTab("Inspector", inspector);
    wings_[0]->addTab("Registers", registers);
    wings_[1]->addTab("C / C++ Source", codeEditor);
    if (codeHeaderWidget) {
        wings_[1]->setCustomHeaderWidget(codeHeaderWidget);
    }
    wings_[2]->addTab("x86-64 ASM", asmPanel);
    wings_[2]->addTab("Struct X-Ray", structXRay);
}

WingShellWidget* WingOverlayManager::wing(int index) const {
    if (index < 0 || index >= 3) return nullptr;
    return wings_[static_cast<size_t>(index)];
}

void WingOverlayManager::setWingState(const WingLayoutState& state) {
    state_ = state;
    wings_[0]->setCurrentTabIndex(state_.leftTab);
    wings_[2]->setCurrentTabIndex(state_.lowerLeftTab);
    syncNotchStates();
    emit wingStateChanged(state_);
}

bool WingOverlayManager::isWingOpen(int index) const {
    switch (index) {
        case 0: return state_.openLeft;
        case 1: return state_.openRight;
        case 2: return state_.openLowerLeft;
        default: return false;
    }
}

bool WingOverlayManager::isAnyWingOpen() const {
    return state_.openLeft || state_.openRight || state_.openLowerLeft;
}

void WingOverlayManager::setWingOpen(int index, bool open, bool requestAutoPan) {
    if (index < 0 || index >= 3) return;
    if (isWingOpen(index) == open) return;

    if (!open) {
        releaseFocusIfOwned(wings_[static_cast<size_t>(index)]);
    }

    switch (index) {
        case 0: state_.openLeft = open; break;
        case 1: state_.openRight = open; break;
        case 2: state_.openLowerLeft = open; break;
    }

    syncNotchStates();
    scheduleSaveState();
    emit wingStateChanged(state_);
    if (requestAutoPan) {
        emit wingVisibilityAutoPanRequested(index, open);
    }
}

void WingOverlayManager::toggleWing(int index) {
    setWingOpen(index, !isWingOpen(index), true);
}

void WingOverlayManager::collapseAllWings() {
    if (!isAnyWingOpen()) return;
    for (int i = 0; i < 3; ++i) {
        releaseFocusIfOwned(wings_[static_cast<size_t>(i)]);
    }
    state_.openLeft = false;
    state_.openRight = false;
    state_.openLowerLeft = false;
    syncNotchStates();
    scheduleSaveState();
    emit wingStateChanged(state_);
    emit wingVisibilityAutoPanRequested(-1, false);
}

void WingOverlayManager::scheduleSaveState() {
    saveDebounceTimer_.start();
}

void WingOverlayManager::flushPendingSave() {
    if (saveDebounceTimer_.isActive()) {
        saveDebounceTimer_.stop();
    }
    AppSettingsStore::saveWingState(state_);
}

void WingOverlayManager::openSubTab(int wingIndex, int tabIndex) {
    if (wingIndex < 0 || wingIndex >= 3) return;
    wings_[static_cast<size_t>(wingIndex)]->setCurrentTabIndex(tabIndex);
    if (!isWingOpen(wingIndex)) {
        setWingOpen(wingIndex, true, true);
    }
}

void WingOverlayManager::applyTheme(const Theme& theme) {
    miniPlayer_->applyTheme(theme);
    actionStrip_->applyTheme(theme);
}

void WingOverlayManager::syncNotchStates() {
    for (int i = 0; i < 3; ++i) {
        notches_[static_cast<size_t>(i)]->blockSignals(true);
        notches_[static_cast<size_t>(i)]->setChecked(isWingOpen(i));
        notches_[static_cast<size_t>(i)]->blockSignals(false);
    }
}

void WingOverlayManager::releaseFocusIfOwned(QWidget* w) {
    if (!w || !view_) return;
    QWidget* fw = QApplication::focusWidget();
    if (fw && (fw == w || w->isAncestorOf(fw))) {
        view_->setFocus(Qt::OtherFocusReason);
    }
}

QRect WingOverlayManager::computeWingRect(int index, const QRect& cardRect, int vpH) const {
    const int maxWingH = std::max(160, vpH - 24);
    const int hLeft = std::min(state_.heightLeft, maxWingH);
    const int hLowerLeft = std::min(state_.heightLowerLeft, maxWingH);
    const int hRight = std::min(state_.heightRight, maxWingH);

    const int leftX = cardRect.left() - kOpenWingGapPx - state_.widthLeft;
    if (index == 0) {
        return QRect(leftX, cardRect.top(), state_.widthLeft, hLeft);
    }
    if (index == 1) {
        return QRect(cardRect.right() + kOpenWingGapPx + 1, cardRect.top(), state_.widthRight, hRight);
    }

    // Index 2 (Lower-Left): stacks 6px below Wing 1 when open; slides cleanly to cardRect.top() when Wing 1 is closed
    // Keep its true saved height (hLowerLeft) so panning/zooming never stretches or squishes it dynamically
    const int y = state_.openLeft ? (cardRect.top() + hLeft + kOpenWingGapPx) : cardRect.top();
    return QRect(leftX, y, state_.widthLeft, hLowerLeft);
}

QRect WingOverlayManager::computeOpenUnionRect(const QRect& cardRect) const {
    QRect u = cardRect;
    const bool showPlayer = cardRect.width() >= 220;
    const QRect mpRect(cardRect.left(), cardRect.bottom() + 2, cardRect.width(), 32);
    if (showPlayer) {
        u = u.united(mpRect);
    }
    const int vpH = view_ ? view_->viewport()->height() : 900;
    for (int i = 0; i < 3; ++i) {
        if (isWingOpen(i)) {
            u = u.united(computeWingRect(i, cardRect, vpH));
        }
    }
    return u;
}

void WingOverlayManager::reposition(DsIslandItem* activeIsland) {
    if (!view_) return;
    const QRect vp = view_->viewport()->rect();
    const qreal scale = view_->transform().m11();

    auto placeActionStripFallback = [&](bool showRun) {
        const bool wasHidden = !actionStrip_->isVisible();
        const bool modeChanged = !stripFallbackActive_;
        actionStrip_->setShowRunButton(showRun);
        actionStrip_->setEmbeddedMode(false);
        stripFallbackActive_ = true;
        const int sx = std::max(8, vp.width() - actionStrip_->width() - 12);
        moveIfChanged(actionStrip_, sx, 10);
        if (wasHidden) actionStrip_->show();
        if (wasHidden || modeChanged) actionStrip_->raise();
    };

    if (!activeIsland || scale < 0.35 || vp.width() < 200 || vp.height() < 150) {
        if (activeIsland) activeIsland->setEmbeddedStripWidthScene(0.0);
        releaseFocusIfOwned(wings_[1]);
        miniPlayer_->hide();
        for (int i = 0; i < 3; ++i) {
            wings_[static_cast<size_t>(i)]->hide();
            notches_[static_cast<size_t>(i)]->hide();
        }
        placeActionStripFallback(true);
        return;
    }

    const QRect cardRect = view_->mapFromScene(activeIsland->frameRectScene()).boundingRect();
    if (!cardRect.intersects(vp.adjusted(-20, -20, 20, 20))) {
        activeIsland->setEmbeddedStripWidthScene(0.0);
        releaseFocusIfOwned(wings_[1]);
        miniPlayer_->hide();
        for (int i = 0; i < 3; ++i) {
            wings_[static_cast<size_t>(i)]->hide();
            notches_[static_cast<size_t>(i)]->hide();
        }
        placeActionStripFallback(true);
        return;
    }

    // Embed IslandActionStrip inside active card's titlebar directly left of [Fit][×]
    const bool showRunInStrip = !state_.openRight;
    const QRect tbRectPx = view_->mapFromScene(activeIsland->titleBarSceneRect()).boundingRect();
    const QPoint buttonsLeftPx = view_->mapFromScene(activeIsland->titleButtonsLeftScenePos());
    const int estEmbeddedW = showRunInStrip ? 236 : 202;
    const int estEmbeddedH = 26;
    const int availTitleW = (buttonsLeftPx.x() - 6) - (cardRect.left() + 36);
    const int estSx = buttonsLeftPx.x() - estEmbeddedW - 6;
    const int estSy = tbRectPx.center().y() - estEmbeddedH / 2;

    const bool canEmbed =
        tbRectPx.height() >= 20 &&
        availTitleW >= estEmbeddedW &&
        estSx >= 4 &&
        (buttonsLeftPx.x() - 6) <= (vp.width() - 4) &&
        estSy >= 2 &&
        (estSy + estEmbeddedH) <= (vp.height() - 4);

    if (canEmbed) {
        const bool wasHidden = !actionStrip_->isVisible();
        const bool modeChanged = stripFallbackActive_;
        actionStrip_->setShowRunButton(showRunInStrip);
        actionStrip_->setEmbeddedMode(true);
        stripFallbackActive_ = false;
        const int sw = actionStrip_->width();
        const int sh = actionStrip_->height();
        const int sx = buttonsLeftPx.x() - sw - 6;
        const int sy = tbRectPx.center().y() - sh / 2;
        moveIfChanged(actionStrip_, sx, sy);
        if (wasHidden) actionStrip_->show();
        if (wasHidden || modeChanged) actionStrip_->raise();
        activeIsland->setEmbeddedStripWidthScene((sw + 8.0) / std::max<qreal>(scale, 0.01));
    } else {
        activeIsland->setEmbeddedStripWidthScene(0.0);
        placeActionStripFallback(showRunInStrip);
    }

    const bool showPlayer = cardRect.width() >= 220;
    const QRect mpRect(cardRect.left(), cardRect.bottom() + 2, cardRect.width(), 32);
    if (showPlayer) {
        setGeometryIfChanged(miniPlayer_, mpRect);
        if (!miniPlayer_->isVisible()) miniPlayer_->show();
    } else if (miniPlayer_->isVisible()) {
        miniPlayer_->hide();
    }

    const int vpH = vp.height();
    const std::array<QRect, 3> wingRects{
        computeWingRect(0, cardRect, vpH),
        computeWingRect(1, cardRect, vpH),
        computeWingRect(2, cardRect, vpH),
    };

    const int cy = cardRect.center().y();
    QRect notch0Rect(cardRect.left() - 22, cy - 46, 22, 42);
    QRect notch2Rect(cardRect.left() - 22, cy + 4, 22, 42);
    const QRect notch1Rect(cardRect.right() + 1, cy - 21, 22, 42);

    if (state_.openLeft && !state_.openLowerLeft) {
        // Wing 1 open, Wing 3 closed: place ‹ 3 cleanly below Wing 1 along card left, or outer-left near bottom
        const int yBelow = wingRects[0].bottom() + 8;
        if (yBelow + 44 <= vpH - 4) {
            notch2Rect = QRect(cardRect.left() - 22, yBelow, 22, 42);
        } else {
            notch2Rect = QRect(std::max(2, wingRects[0].left() - 22), std::max(8, wingRects[0].bottom() - 46), 22, 42);
        }
    } else if (!state_.openLeft && state_.openLowerLeft) {
        // Wing 1 closed, Wing 3 open (slid up to cardRect.top()): place ‹ 1 cleanly below Wing 3 or outer-left near top
        const int yBelow = wingRects[2].bottom() + 8;
        if (yBelow + 44 <= vpH - 4) {
            notch0Rect = QRect(cardRect.left() - 22, yBelow, 22, 42);
        } else {
            notch0Rect = QRect(std::max(2, wingRects[2].left() - 22), std::max(8, wingRects[2].top() + 8), 22, 42);
        }
    }

    const std::array<QRect, 3> notchRects{notch0Rect, notch1Rect, notch2Rect};

    for (int i = 0; i < 3; ++i) {
        QPushButton* notch = notches_[static_cast<size_t>(i)];
        WingShellWidget* w = wings_[static_cast<size_t>(i)];
        if (isWingOpen(i)) {
            if (notch->isVisible()) notch->hide();
            setGeometryIfChanged(w, wingRects[static_cast<size_t>(i)]);
            if (!w->isVisible()) w->show();
        } else {
            if (w->isVisible()) {
                releaseFocusIfOwned(w);
                w->hide();
            }
            const bool notchWasHidden = !notch->isVisible();
            setGeometryIfChanged(notch, notchRects[static_cast<size_t>(i)]);
            if (notchWasHidden) {
                notch->show();
                notch->raise();
            }
        }
    }
}

QMargins WingOverlayManager::computeWingsMarginsPx() const {
    const bool anyLeft = state_.openLeft || state_.openLowerLeft;
    const int left = anyLeft ? (state_.widthLeft + kOpenWingGapPx) : 24;
    const int right = state_.openRight ? (state_.widthRight + kOpenWingGapPx + 1) : 25;
    const int top = 0;     // Outer viewport margin handled once in WorldCanvasView
    const int bottom = 36; // MiniPlayer (32px + 2px gap + 2px pad); zero bottom wings
    return QMargins(left, top, right, bottom);
}

bool WingOverlayManager::openFootprintFitsViewport(const DsIslandItem* activeIsland) const {
    if (!view_ || !activeIsland) return true;
    const QRect vp = view_->viewport()->rect().adjusted(12, 12, -12, -12);
    const QRect cardRect = view_->mapFromScene(activeIsland->frameRectScene()).boundingRect();
    return vp.contains(computeOpenUnionRect(cardRect));
}

} // namespace cviz
