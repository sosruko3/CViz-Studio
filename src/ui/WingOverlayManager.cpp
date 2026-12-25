#include "ui/WingOverlayManager.hpp"
#include "ui/AsmDock.hpp"
#include "ui/CallStackDock.hpp"
#include "ui/CodeEditorDock.hpp"
#include "ui/ConsoleVarsDock.hpp"
#include "ui/RegistersDock.hpp"
#include "ui/StructXRayDock.hpp"
#include "ui/ThemeColor.hpp"

#include <QApplication>
#include <QPainter>
#include <QPaintEvent>
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace cviz {

class WingDropPreview final : public QWidget {
public:
    explicit WingDropPreview(QWidget* parent = nullptr)
        : QWidget(parent) {
        setObjectName("WingDropPreview");
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_TranslucentBackground);
        hide();
    }

    void setAccentColor(const QColor& c) {
        accent_ = c;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        QColor fill = accent_;
        fill.setAlpha(40);
        QColor stroke = accent_;
        stroke.setAlpha(210);
        p.setBrush(fill);
        p.setPen(QPen(stroke, 2.0, Qt::DashLine));
        p.drawRoundedRect(QRectF(rect()).adjusted(1.5, 1.5, -1.5, -1.5), 9.0, 9.0);
    }

private:
    QColor accent_{"#38bdf8"};
};

namespace {

constexpr int kOpenWingGapPx = 6;

bool isHorizontalSide(WingSide s) {
    return s == WingSide::Bottom || s == WingSide::Top;
}

constexpr std::array<int, kNumWings> kWingShortcutNums{1, 4, 2, 3};

QString notchTextFor(int index, WingSide side) {
    const QString n = QString::number(kWingShortcutNums[static_cast<size_t>(index)]);
    switch (side) {
        case WingSide::Left: return "‹ " + n;
        case WingSide::Right: return n + " ›";
        case WingSide::Bottom: return "⌄ " + n;
        case WingSide::Top: return "⌃ " + n;
    }
    return n;
}

QSize notchSizeFor(WingSide side) {
    return isHorizontalSide(side) ? QSize(42, 22) : QSize(22, 42);
}

constexpr std::array<const char*, kNumWings> kNotchTips{
    "Toggle Call Stack / Registers wing (1)",
    "Toggle C / C++ Source wing (4)",
    "Toggle Console & Variables wing (2)",
    "Toggle ASM / Struct X-Ray wing (3)",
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
    : QObject(parent), view_(view), state_(WingLayoutState::defaults()) {
    saveDebounceTimer_.setSingleShot(true);
    saveDebounceTimer_.setInterval(400);
    connect(&saveDebounceTimer_, &QTimer::timeout, this, &WingOverlayManager::flushPendingSave);

    QWidget* vp = view_->viewport();

    miniPlayer_ = new IslandMiniPlayer(vp);
    miniPlayer_->hide();

    actionStrip_ = new IslandActionStrip(vp);
    actionStrip_->show();

    dropPreview_ = new WingDropPreview(vp);

    wings_[0] = new WingShellWidget(state_.wings[0].side, "1", 200, vp);
    wings_[1] = new WingShellWidget(state_.wings[1].side, "4", 300, vp);
    wings_[2] = new WingShellWidget(state_.wings[2].side, "2", 200, vp);
    wings_[3] = new WingShellWidget(state_.wings[3].side, "3", 200, vp);

    for (int i = 0; i < kNumWings; ++i) {
        wings_[static_cast<size_t>(i)]->hide();

        auto* notch = new QPushButton(notchTextFor(i, state_.wings[static_cast<size_t>(i)].side), vp);
        notch->setObjectName("WingNotch");
        notch->setCheckable(true);
        notch->setToolTip(QString::fromUtf8(kNotchTips[static_cast<size_t>(i)]));
        notch->setCursor(Qt::PointingHandCursor);
        notch->setFixedSize(notchSizeFor(state_.wings[static_cast<size_t>(i)].side));
        notch->hide();
        notches_[static_cast<size_t>(i)] = notch;

        connect(notch, &QPushButton::clicked, this, [this, i]() {
            toggleWing(i);
        });
        connect(wings_[static_cast<size_t>(i)], &WingShellWidget::collapseRequested, this, [this, i]() {
            setWingOpen(i, false, true);
        });
        connect(wings_[static_cast<size_t>(i)], &WingShellWidget::resizeStarted, this, [this, i]() {
            onWingResizeStarted(i);
        });
        connect(wings_[static_cast<size_t>(i)], &WingShellWidget::outerResized, this, [this, i](const QSize& sz, bool widthEdited, bool heightEdited) {
            auto& slot = state_.wings[static_cast<size_t>(i)];
            if (widthEdited) {
                if (isHorizontalSide(slot.side) && dragStartRowIndices_.size() >= 2) {
                    size_t pos = dragStartRowIndices_.size();
                    for (size_t k = 0; k < dragStartRowIndices_.size(); ++k) {
                        if (dragStartRowIndices_[k] == i) {
                            pos = k;
                            break;
                        }
                    }
                    if (pos + 1 < dragStartRowIndices_.size()) {
                        const int sibIdx = dragStartRowIndices_[pos + 1];
                        const int pairBudget = dragStartRowWidths_[pos] + dragStartRowWidths_[pos + 1];
                        const int minW = (i == 1) ? 260 : 160;
                        const int sibMinW = (sibIdx == 1) ? 260 : 160;
                        const int clampedW = std::clamp(sz.width(), minW, std::max(minW, pairBudget - sibMinW));
                        const int sibNextW = pairBudget - clampedW;
                        for (size_t k = 0; k < dragStartRowIndices_.size(); ++k) {
                            const int wIdx = dragStartRowIndices_[k];
                            if (k == pos) state_.wings[static_cast<size_t>(wIdx)].width = clampedW;
                            else if (k == pos + 1) state_.wings[static_cast<size_t>(wIdx)].width = sibNextW;
                            else state_.wings[static_cast<size_t>(wIdx)].width = dragStartRowWidths_[k];
                        }
                    }
                } else {
                    int nextW = sz.width();
                    if (isHorizontalSide(slot.side) && view_ && lastActiveIsland_) {
                        const QRect cardRect = view_->mapFromScene(lastActiveIsland_->frameRectScene()).boundingRect();
                        int sibCount = 0;
                        for (int k = 0; k < kNumWings; ++k) {
                            if (k != i && state_.wings[static_cast<size_t>(k)].open &&
                                state_.wings[static_cast<size_t>(k)].side == slot.side) {
                                ++sibCount;
                            }
                        }
                        const int minW = (i == 1) ? 300 : 200;
                        const int sibReserve = sibCount * (160 + kOpenWingGapPx);
                        const int maxAllowed = std::max(minW, cardRect.width() - sibReserve);
                        nextW = std::min(nextW, maxAllowed);
                    }
                    slot.width = nextW;
                }
            }
            if (heightEdited) {
                slot.height = sz.height();
                slot.autoExtendHeight = false;
            }
            emit wingStateChanged(state_);
        });
        connect(wings_[static_cast<size_t>(i)], &WingShellWidget::resizeFinished, this, [this]() {
            dragStartRowIndices_.clear();
            dragStartRowWidths_.clear();
            scheduleSaveState();
            emit wingVisibilityAutoPanRequested(-1, true);
        });
        connect(wings_[static_cast<size_t>(i)], &WingShellWidget::headerDragStarted, this, [this, i]() {
            onHeaderDragStarted(i);
        });
        connect(wings_[static_cast<size_t>(i)], &WingShellWidget::headerDragMoved, this, [this, i](const QPoint& gp) {
            onHeaderDragMoved(i, gp);
        });
        connect(wings_[static_cast<size_t>(i)], &WingShellWidget::headerDragFinished, this, [this, i](const QPoint& gp) {
            onHeaderDragFinished(i, gp);
        });
        connect(wings_[static_cast<size_t>(i)], &WingShellWidget::headerDragCancelled, this, [this, i]() {
            onHeaderDragCancelled(i);
        });
    }

    connect(wings_[0], &WingShellWidget::tabChanged, this, [this](int idx) {
        state_.callStackTab = idx;
        scheduleSaveState();
    });
    connect(wings_[3], &WingShellWidget::tabChanged, this, [this](int idx) {
        state_.asmTab = idx;
        scheduleSaveState();
    });
}

void WingOverlayManager::setupPanels(
    CallStackDock* callStack,
    RegistersDock* registers,
    CodeEditorDock* codeEditor,
    ConsoleVarsDock* consoleVars,
    AsmDock* asmPanel,
    StructXRayDock* structXRay,
    QWidget* codeHeaderWidget
) {
    wings_[0]->addTab("Call Stack", callStack);
    wings_[0]->addTab("Registers", registers);
    wings_[1]->addTab("C / C++ Source", codeEditor);
    if (codeHeaderWidget) {
        wings_[1]->setCustomHeaderWidget(codeHeaderWidget);
    }
    wings_[2]->addTab("Console & Variables", consoleVars);
    wings_[3]->addTab("ASM", asmPanel);
    wings_[3]->addTab("Struct X-Ray", structXRay);
}

WingShellWidget* WingOverlayManager::wing(int index) const {
    if (index < 0 || index >= kNumWings) return nullptr;
    return wings_[static_cast<size_t>(index)];
}

void WingOverlayManager::setWingState(const WingLayoutState& state) {
    state_ = state;
    normalizeSideOrders(state_);
    wings_[0]->setCurrentTabIndex(state_.callStackTab);
    wings_[3]->setCurrentTabIndex(state_.asmTab);
    syncWingSides();
    syncNotchStates();
    emit wingStateChanged(state_);
}

void WingOverlayManager::resetLayout() {
    cancelActiveDrag();
    state_ = WingLayoutState::defaults();
    syncWingSides();
    syncNotchStates();
    scheduleSaveState();
    emit wingStateChanged(state_);
    emit wingVisibilityAutoPanRequested(-1, true);
}

bool WingOverlayManager::isWingOpen(int index) const {
    if (index < 0 || index >= kNumWings) return false;
    return state_.wings[static_cast<size_t>(index)].open;
}

bool WingOverlayManager::isAnyWingOpen() const {
    for (const auto& s : state_.wings) {
        if (s.open) return true;
    }
    return false;
}

void WingOverlayManager::setWingOpen(int index, bool open, bool requestAutoPan) {
    if (index < 0 || index >= kNumWings) return;
    if (isWingOpen(index) == open) return;

    if (!open) {
        if (draggingWingIdx_ == index) {
            cancelActiveDrag();
        }
        releaseFocusIfOwned(wings_[static_cast<size_t>(index)]);
    }

    state_.wings[static_cast<size_t>(index)].open = open;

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
    cancelActiveDrag();
    if (!isAnyWingOpen()) return;
    for (int i = 0; i < kNumWings; ++i) {
        releaseFocusIfOwned(wings_[static_cast<size_t>(i)]);
        state_.wings[static_cast<size_t>(i)].open = false;
    }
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
    if (wingIndex < 0 || wingIndex >= kNumWings) return;
    wings_[static_cast<size_t>(wingIndex)]->setCurrentTabIndex(tabIndex);
    if (!isWingOpen(wingIndex)) {
        setWingOpen(wingIndex, true, true);
    }
}

void WingOverlayManager::toggleSubTab(int wingIndex) {
    if (wingIndex != 0 && wingIndex != 3) return;
    const int cur = (wingIndex == 0) ? state_.callStackTab : state_.asmTab;
    openSubTab(wingIndex, cur == 0 ? 1 : 0);
}

void WingOverlayManager::applyTheme(const Theme& theme) {
    miniPlayer_->applyTheme(theme);
    actionStrip_->applyTheme(theme);
    for (int i = 0; i < kNumWings; ++i) {
        if (wings_[static_cast<size_t>(i)]) {
            wings_[static_cast<size_t>(i)]->applyTheme(theme);
        }
    }
    if (dropPreview_) {
        dropPreview_->setAccentColor(themeColor(theme, "accent", QColor("#38bdf8")));
    }
}

void WingOverlayManager::syncWingSides() {
    for (int i = 0; i < kNumWings; ++i) {
        const WingSide side = state_.wings[static_cast<size_t>(i)].side;
        wings_[static_cast<size_t>(i)]->setSide(side);
        notches_[static_cast<size_t>(i)]->setText(notchTextFor(i, side));
        notches_[static_cast<size_t>(i)]->setFixedSize(notchSizeFor(side));
    }
}

void WingOverlayManager::syncNotchStates() {
    for (int i = 0; i < kNumWings; ++i) {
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

std::array<QRect, kNumWings> WingOverlayManager::computeAllWingRects(
    const WingLayoutState& st,
    const QRect& cardRect,
    int vpW,
    int vpH,
    bool clampToViewport,
    int ignoreIdx
) {
    std::array<QRect, kNumWings> out{};
    const int maxWingW = std::max(240, vpW - 24);
    const int maxWingH = std::max(160, vpH - 24);
    const bool showPlayer = cardRect.width() >= 220;
    const int bottomAnchorY = showPlayer ? (cardRect.bottom() + 2 + 32) : cardRect.bottom();

    // Left and Right flanks: stack vertically from cardRect.top()
    for (int sideInt = 0; sideInt < 2; ++sideInt) {
        const auto side = static_cast<WingSide>(sideInt);
        std::vector<int> list;
        for (int i = 0; i < kNumWings; ++i) {
            const auto& slot = st.wings[static_cast<size_t>(i)];
            if (i != ignoreIdx && slot.open && slot.side == side) {
                list.push_back(i);
            }
        }
        std::sort(list.begin(), list.end(), [&](int a, int b) {
            const int oa = st.wings[static_cast<size_t>(a)].order;
            const int ob = st.wings[static_cast<size_t>(b)].order;
            return (oa != ob) ? (oa < ob) : (a < b);
        });

        int curY = cardRect.top();
        const int nVert = static_cast<int>(list.size());
        for (int idx : list) {
            const auto& slot = st.wings[static_cast<size_t>(idx)];
            int w = std::min(slot.width, maxWingW);
            int h = std::min(slot.height, maxWingH);
            if (clampToViewport) {
                const int maxAvailH = std::max(120, vpH - 4 - curY);
                if (nVert == 1 && slot.autoExtendHeight) {
                    h = maxAvailH;
                } else {
                    h = std::min(h, maxAvailH);
                }
                if (side == WingSide::Left) {
                    w = std::min(w, std::max(160, cardRect.left() - kOpenWingGapPx - 4));
                } else {
                    w = std::min(w, std::max(160, vpW - 4 - (cardRect.right() + kOpenWingGapPx + 1)));
                }
            }
            const int x = (side == WingSide::Left)
                              ? (cardRect.left() - kOpenWingGapPx - w)
                              : (cardRect.right() + kOpenWingGapPx + 1);
            out[static_cast<size_t>(idx)] = QRect(x, curY, w, h);
            curY += h + kOpenWingGapPx;
        }
    }

    // Bottom and Top side-by-side rows: strictly bounded within [cardRect.left(), cardRect.right()],
    // and when >= 2 open wings share a side, flush-fill from cardRect.left() to cardRect.right()
    for (int sideInt = 2; sideInt < 4; ++sideInt) {
        const auto side = static_cast<WingSide>(sideInt);
        std::vector<int> list;
        for (int i = 0; i < kNumWings; ++i) {
            const auto& slot = st.wings[static_cast<size_t>(i)];
            if (i != ignoreIdx && slot.open && slot.side == side) {
                list.push_back(i);
            }
        }
        std::sort(list.begin(), list.end(), [&](int a, int b) {
            const int oa = st.wings[static_cast<size_t>(a)].order;
            const int ob = st.wings[static_cast<size_t>(b)].order;
            return (oa != ob) ? (oa < ob) : (a < b);
        });
        if (list.empty()) continue;

        const int n = static_cast<int>(list.size());
        const int gapsW = (n - 1) * kOpenWingGapPx;
        const int availRowW = std::max(n * 120, cardRect.width() - gapsW);

        std::vector<int> widths(static_cast<size_t>(n));
        int sumPrefW = 0;
        for (int k = 0; k < n; ++k) {
            const int pw = std::min(st.wings[static_cast<size_t>(list[static_cast<size_t>(k)])].width, maxWingW);
            widths[static_cast<size_t>(k)] = pw;
            sumPrefW += pw;
        }

        if (sumPrefW > availRowW) {
            const int floorW = std::min(160, availRowW / n);
            const int extraAvail = std::max(0, availRowW - n * floorW);
            int sumExcess = 0;
            for (int k = 0; k < n; ++k) {
                sumExcess += std::max(0, widths[static_cast<size_t>(k)] - floorW);
            }
            int usedW = 0;
            for (int k = 0; k < n; ++k) {
                if (k == n - 1) {
                    widths[static_cast<size_t>(k)] = std::max(floorW, availRowW - usedW);
                } else {
                    const int ex = std::max(0, widths[static_cast<size_t>(k)] - floorW);
                    const int add = (sumExcess > 0) ? ((extraAvail * ex) / sumExcess) : (extraAvail / n);
                    widths[static_cast<size_t>(k)] = floorW + add;
                    usedW += widths[static_cast<size_t>(k)];
                }
            }
        } else if (n >= 2 && sumPrefW < availRowW && sumPrefW > 0) {
            // Expand proportionally so >= 2 horizontal wings sit flush at cardRect.right()
            int usedW = 0;
            for (int k = 0; k < n; ++k) {
                if (k == n - 1) {
                    widths[static_cast<size_t>(k)] = std::max(120, availRowW - usedW);
                } else {
                    const int scaled = std::max(120, (widths[static_cast<size_t>(k)] * availRowW) / sumPrefW);
                    widths[static_cast<size_t>(k)] = scaled;
                    usedW += scaled;
                }
            }
        }

        int curX = cardRect.left();
        for (int k = 0; k < n; ++k) {
            const int idx = list[static_cast<size_t>(k)];
            const auto& slot = st.wings[static_cast<size_t>(idx)];
            const int w = widths[static_cast<size_t>(k)];
            int h = std::min(slot.height, maxWingH);
            if (clampToViewport) {
                if (side == WingSide::Bottom) {
                    h = std::min(h, std::max(120, vpH - 4 - (bottomAnchorY + kOpenWingGapPx)));
                } else {
                    h = std::min(h, std::max(120, cardRect.top() - kOpenWingGapPx - 4));
                }
            }
            const int y = (side == WingSide::Bottom)
                              ? (bottomAnchorY + kOpenWingGapPx)
                              : (cardRect.top() - kOpenWingGapPx - h);
            out[static_cast<size_t>(idx)] = QRect(curX, y, w, h);
            curX += w + kOpenWingGapPx;
        }
    }
    return out;
}

WingSlotState WingOverlayManager::adaptSlotForSide(
    WingSlotState slot,
    int wingIdx,
    WingSide newSide,
    int vpW,
    int vpH
) {
    const WingSide oldSide = slot.side;
    slot.side = newSide;
    if (isHorizontalSide(oldSide) == isHorizontalSide(newSide)) {
        return slot;
    }

    if (isHorizontalSide(newSide)) {
        const int maxH = std::max(220, vpH / 3);
        const int maxW = std::max(360, (vpW * 55) / 100);
        const int prefW = (wingIdx == 1) ? 480 : ((wingIdx == 0) ? 240 : 340);
        slot.width = std::clamp(std::max(slot.width, prefW), 220, maxW);
        slot.height = std::clamp(std::min(slot.height, 250), 170, maxH);
    } else {
        const int minW = (wingIdx == 1) ? 300 : 200;
        const int prefW = (wingIdx == 1) ? 435 : 320;
        slot.width = std::clamp(std::min(slot.width, prefW), minW, 560);
        slot.height = std::clamp(std::max(slot.height, (wingIdx == 1) ? 580 : 320), 220, std::max(300, vpH - 180));
    }
    return slot;
}

void WingOverlayManager::normalizeSideOrders(WingLayoutState& st, int preferredIdx) {
    for (int sideInt = 0; sideInt < 4; ++sideInt) {
        const auto side = static_cast<WingSide>(sideInt);
        std::vector<int> indices;
        for (int i = 0; i < kNumWings; ++i) {
            if (st.wings[static_cast<size_t>(i)].side == side) {
                indices.push_back(i);
            }
        }
        std::sort(indices.begin(), indices.end(), [&](int a, int b) {
            const int oa = st.wings[static_cast<size_t>(a)].order;
            const int ob = st.wings[static_cast<size_t>(b)].order;
            if (oa != ob) return oa < ob;
            if (a == preferredIdx) return true;
            if (b == preferredIdx) return false;
            return a < b;
        });
        for (int k = 0; k < static_cast<int>(indices.size()); ++k) {
            st.wings[static_cast<size_t>(indices[static_cast<size_t>(k)])].order = k;
        }
    }
}

WingOverlayManager::DropTarget WingOverlayManager::computeDropTarget(
    int wingIdx,
    const QPoint& globalPos,
    const QRect& cardRect
) const {
    DropTarget res;
    if (!view_) return res;
    const QPoint p = view_->viewport()->mapFromGlobal(globalPos);
    const QPointF c = QRectF(cardRect).center();
    const qreal hw = std::max(80.0, cardRect.width() * 0.5);
    const qreal hh = std::max(70.0, cardRect.height() * 0.5);

    const qreal nx = (p.x() - c.x()) / hw;
    const qreal ny = (p.y() - c.y()) / hh;
    if (std::abs(nx) >= std::abs(ny)) {
        res.side = (nx < 0.0) ? WingSide::Left : WingSide::Right;
    } else {
        res.side = (ny < 0.0) ? WingSide::Top : WingSide::Bottom;
    }

    const QRect vp = view_->viewport()->rect();
    const auto siblingRects = computeAllWingRects(state_, cardRect, vp.width(), vp.height(), true, wingIdx);
    int orderPos = 0;
    for (int i = 0; i < kNumWings; ++i) {
        if (i == wingIdx) continue;
        const auto& slot = state_.wings[static_cast<size_t>(i)];
        if (!slot.open || slot.side != res.side) continue;
        const QRect& sr = siblingRects[static_cast<size_t>(i)];
        if (isHorizontalSide(res.side)) {
            if (p.x() > sr.center().x()) ++orderPos;
        } else {
            if (p.y() > sr.center().y()) ++orderPos;
        }
    }
    res.order = orderPos;
    return res;
}

WingLayoutState WingOverlayManager::previewStateForDrop(
    int wingIdx,
    const DropTarget& target,
    int vpW,
    int vpH
) const {
    WingLayoutState sim = state_;
    WingSlotState& moved = sim.wings[static_cast<size_t>(wingIdx)];
    moved = adaptSlotForSide(moved, wingIdx, target.side, vpW, vpH);
    moved.open = true;

    std::vector<int> sibs;
    for (int i = 0; i < kNumWings; ++i) {
        if (i != wingIdx && sim.wings[static_cast<size_t>(i)].side == target.side) {
            sibs.push_back(i);
        }
    }
    std::sort(sibs.begin(), sibs.end(), [&](int a, int b) {
        const int oa = sim.wings[static_cast<size_t>(a)].order;
        const int ob = sim.wings[static_cast<size_t>(b)].order;
        return (oa != ob) ? (oa < ob) : (a < b);
    });
    const int clampedOrder = std::clamp(target.order, 0, static_cast<int>(sibs.size()));
    sibs.insert(sibs.begin() + clampedOrder, wingIdx);
    for (int k = 0; k < static_cast<int>(sibs.size()); ++k) {
        sim.wings[static_cast<size_t>(sibs[static_cast<size_t>(k)])].order = k;
    }
    return sim;
}

void WingOverlayManager::onHeaderDragStarted(int index) {
    draggingWingIdx_ = index;
    if (dropPreview_) {
        dropPreview_->hide();
    }
}

void WingOverlayManager::onHeaderDragMoved(int index, const QPoint& globalPos) {
    if (!view_ || !lastActiveIsland_ || !dropPreview_) return;
    draggingWingIdx_ = index;

    const QRect vp = view_->viewport()->rect();
    const QRect cardRect = view_->mapFromScene(lastActiveIsland_->frameRectScene()).boundingRect();
    const DropTarget target = computeDropTarget(index, globalPos, cardRect);
    const WingLayoutState sim = previewStateForDrop(index, target, vp.width(), vp.height());
    const auto rects = computeAllWingRects(sim, cardRect, vp.width(), vp.height(), true, -1);
    const QRect previewRect = rects[static_cast<size_t>(index)];

    setGeometryIfChanged(dropPreview_, previewRect);
    if (!dropPreview_->isVisible()) {
        dropPreview_->show();
    }
    dropPreview_->raise();
    if (auto* w = wing(index)) {
        w->raise();
    }
}

void WingOverlayManager::onHeaderDragFinished(int index, const QPoint& globalPos) {
    const bool hadIsland = (view_ && lastActiveIsland_);
    const QRect vp = view_ ? view_->viewport()->rect() : QRect(0, 0, 1440, 900);

    if (hadIsland) {
        const QRect cardRect = view_->mapFromScene(lastActiveIsland_->frameRectScene()).boundingRect();
        const DropTarget target = computeDropTarget(index, globalPos, cardRect);
        state_ = previewStateForDrop(index, target, vp.width(), vp.height());
        syncWingSides();
        syncNotchStates();
        scheduleSaveState();
    }

    draggingWingIdx_ = -1;
    if (dropPreview_) dropPreview_->hide();

    emit wingStateChanged(state_);
    if (hadIsland) {
        emit wingVisibilityAutoPanRequested(index, true);
    }
}

void WingOverlayManager::onHeaderDragCancelled(int) {
    draggingWingIdx_ = -1;
    if (dropPreview_) dropPreview_->hide();
    reposition(lastActiveIsland_);
}

void WingOverlayManager::onWingResizeStarted(int index) {
    dragStartRowIndices_.clear();
    dragStartRowWidths_.clear();
    if (index < 0 || index >= kNumWings || !view_ || !lastActiveIsland_) return;

    const WingSide side = state_.wings[static_cast<size_t>(index)].side;
    if (!isHorizontalSide(side)) return;

    std::vector<int> list;
    for (int i = 0; i < kNumWings; ++i) {
        const auto& slot = state_.wings[static_cast<size_t>(i)];
        if (slot.open && slot.side == side) {
            list.push_back(i);
        }
    }
    if (list.size() < 2) return;

    std::sort(list.begin(), list.end(), [&](int a, int b) {
        const int oa = state_.wings[static_cast<size_t>(a)].order;
        const int ob = state_.wings[static_cast<size_t>(b)].order;
        return (oa != ob) ? (oa < ob) : (a < b);
    });

    const QRect vp = view_->viewport()->rect();
    const QRect cardRect = view_->mapFromScene(lastActiveIsland_->frameRectScene()).boundingRect();
    const auto rects = computeAllWingRects(state_, cardRect, vp.width(), vp.height(), true);
    dragStartRowIndices_ = std::move(list);
    dragStartRowWidths_.reserve(dragStartRowIndices_.size());
    for (int wIdx : dragStartRowIndices_) {
        dragStartRowWidths_.push_back(rects[static_cast<size_t>(wIdx)].width());
    }
}

void WingOverlayManager::cancelActiveDrag() {
    if (draggingWingIdx_ < 0) return;
    const int idx = draggingWingIdx_;
    draggingWingIdx_ = -1;
    if (dropPreview_) dropPreview_->hide();
    if (WingShellWidget* w = wing(idx)) {
        w->cancelHeaderDrag();
    }
    reposition(lastActiveIsland_);
}

void WingOverlayManager::setCreationPreviewMuted(bool muted) {
    if (creationPreviewMuted_ == muted) return;
    creationPreviewMuted_ = muted;
    reposition(lastActiveIsland_);
}

QRect WingOverlayManager::computeOpenUnionRect(const QRect& cardRect) const {
    QRect u = cardRect;
    const bool showPlayer = cardRect.width() >= 220;
    const QRect mpRect(cardRect.left(), cardRect.bottom() + 2, cardRect.width(), 32);
    if (showPlayer) {
        u = u.united(mpRect);
    }
    const int vpW = view_ ? view_->viewport()->width() : 1440;
    const int vpH = view_ ? view_->viewport()->height() : 900;
    const auto rects = computeAllWingRects(state_, cardRect, vpW, vpH, false);
    for (int i = 0; i < kNumWings; ++i) {
        if (state_.wings[static_cast<size_t>(i)].open) {
            u = u.united(rects[static_cast<size_t>(i)]);
        }
    }
    return u;
}

void WingOverlayManager::reposition(DsIslandItem* activeIsland) {
    lastActiveIsland_ = activeIsland;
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

    const bool creationOpen = creationPreviewMuted_ || (actionStrip_ && actionStrip_->isCreationMode());
    const QRect cardRect = activeIsland ? view_->mapFromScene(activeIsland->frameRectScene()).boundingRect() : QRect();
    const bool cardTooSmall =
        !activeIsland ||
        scale < 0.45 ||
        vp.width() < 200 ||
        vp.height() < 150 ||
        cardRect.width() < 300 ||
        cardRect.height() < 180;
    if (cardTooSmall || creationOpen) {
        if (draggingWingIdx_ >= 0) cancelActiveDrag();
        if (activeIsland) activeIsland->setEmbeddedStripWidthScene(0.0);
        if (!creationOpen) {
            releaseFocusIfOwned(wings_[1]);
        }
        miniPlayer_->hide();
        if (dropPreview_) dropPreview_->hide();
        for (int i = 0; i < kNumWings; ++i) {
            wings_[static_cast<size_t>(i)]->hide();
            notches_[static_cast<size_t>(i)]->hide();
        }
        placeActionStripFallback(true);
        return;
    }

    if (!cardRect.intersects(vp.adjusted(-20, -20, 20, 20))) {
        if (draggingWingIdx_ >= 0) cancelActiveDrag();
        activeIsland->setEmbeddedStripWidthScene(0.0);
        releaseFocusIfOwned(wings_[1]);
        miniPlayer_->hide();
        if (dropPreview_) dropPreview_->hide();
        for (int i = 0; i < kNumWings; ++i) {
            wings_[static_cast<size_t>(i)]->hide();
            notches_[static_cast<size_t>(i)]->hide();
        }
        placeActionStripFallback(true);
        return;
    }

    // Embed IslandActionStrip inside active card's titlebar directly left of [Fit][×]
    const bool showRunInStrip = !state_.wings[1].open;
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

    // Unified visibility: once past the cardTooSmall guard above, MiniPlayer stays paired with wings.
    const bool showPlayer = true;
    const QRect mpRect(cardRect.left(), cardRect.bottom() + 2, cardRect.width(), 32);
    setGeometryIfChanged(miniPlayer_, mpRect);
    if (!miniPlayer_->isVisible()) miniPlayer_->show();

    const int vpW = vp.width();
    const int vpH = vp.height();
    const auto wingRects = computeAllWingRects(state_, cardRect, vpW, vpH, true);

    std::array<QRect, kNumWings> notchRects{};
    const int bottomAnchorY = showPlayer ? (cardRect.bottom() + 2 + 32) : cardRect.bottom();

    for (int sideInt = 0; sideInt < 4; ++sideInt) {
        const auto side = static_cast<WingSide>(sideInt);
        std::vector<int> closedList;
        std::vector<int> openList;
        for (int i = 0; i < kNumWings; ++i) {
            const auto& slot = state_.wings[static_cast<size_t>(i)];
            if (slot.side != side) continue;
            if (slot.open) openList.push_back(i);
            else closedList.push_back(i);
        }
        auto sortByOrder = [&](int a, int b) {
            const int oa = state_.wings[static_cast<size_t>(a)].order;
            const int ob = state_.wings[static_cast<size_t>(b)].order;
            return (oa != ob) ? (oa < ob) : (a < b);
        };
        std::sort(openList.begin(), openList.end(), sortByOrder);
        std::sort(closedList.begin(), closedList.end(), sortByOrder);
        if (closedList.empty()) continue;

        const QSize nSz = notchSizeFor(side);
        if (side == WingSide::Left || side == WingSide::Right) {
            const int nx = (side == WingSide::Left) ? (cardRect.left() - nSz.width()) : (cardRect.right() + 1);
            const int n = static_cast<int>(closedList.size());
            const int groupH = n * nSz.height() + (n - 1) * kOpenWingGapPx;
            int startY = cardRect.center().y() - groupH / 2;
            if (!openList.empty()) {
                const QRect& lastOpen = wingRects[static_cast<size_t>(openList.back())];
                const int afterY = lastOpen.bottom() + 9;
                if (afterY + groupH <= vpH - 4) {
                    startY = afterY;
                } else {
                    const int outerX = (side == WingSide::Left)
                                           ? std::max(2, lastOpen.left() - nSz.width())
                                           : std::min(vpW - nSz.width() - 2, lastOpen.right() + 1);
                    for (int k = 0; k < n; ++k) {
                        const int ny = std::clamp(lastOpen.top() + 8 + k * (nSz.height() + kOpenWingGapPx), 4, std::max(4, vpH - nSz.height() - 4));
                        notchRects[static_cast<size_t>(closedList[static_cast<size_t>(k)])] = QRect(outerX, ny, nSz.width(), nSz.height());
                    }
                    continue;
                }
            }
            for (int k = 0; k < n; ++k) {
                const int ny = std::clamp(startY + k * (nSz.height() + kOpenWingGapPx), 4, std::max(4, vpH - nSz.height() - 4));
                const int cx = std::clamp(nx, 2, std::max(2, vpW - nSz.width() - 2));
                notchRects[static_cast<size_t>(closedList[static_cast<size_t>(k)])] = QRect(cx, ny, nSz.width(), nSz.height());
            }
        } else {
            const int ny = (side == WingSide::Bottom) ? (bottomAnchorY + 2) : (cardRect.top() - nSz.height() - 1);
            const int n = static_cast<int>(closedList.size());
            const int groupW = n * nSz.width() + (n - 1) * kOpenWingGapPx;
            int startX = cardRect.center().x() - groupW / 2;
            if (!openList.empty()) {
                const QRect& lastOpen = wingRects[static_cast<size_t>(openList.back())];
                const int afterX = lastOpen.right() + 9;
                if (afterX + groupW <= cardRect.right() + 1) {
                    startX = afterX;
                } else {
                    const int outerY = (side == WingSide::Bottom)
                                           ? std::min(vpH - nSz.height() - 2, lastOpen.bottom() + 1)
                                           : std::max(2, lastOpen.top() - nSz.height());
                    for (int k = 0; k < n; ++k) {
                        const int nx = std::clamp(lastOpen.left() + 8 + k * (nSz.width() + kOpenWingGapPx), 4, std::max(4, vpW - nSz.width() - 4));
                        notchRects[static_cast<size_t>(closedList[static_cast<size_t>(k)])] = QRect(nx, outerY, nSz.width(), nSz.height());
                    }
                    continue;
                }
            }
            for (int k = 0; k < n; ++k) {
                const int nx = std::clamp(startX + k * (nSz.width() + kOpenWingGapPx), 4, std::max(4, vpW - nSz.width() - 4));
                const int cy = std::clamp(ny, 2, std::max(2, vpH - nSz.height() - 2));
                notchRects[static_cast<size_t>(closedList[static_cast<size_t>(k)])] = QRect(nx, cy, nSz.width(), nSz.height());
            }
        }
    }

    for (int i = 0; i < kNumWings; ++i) {
        QPushButton* notch = notches_[static_cast<size_t>(i)];
        WingShellWidget* w = wings_[static_cast<size_t>(i)];
        const auto& slot = state_.wings[static_cast<size_t>(i)];

        bool lockRight = false;
        if (slot.open && isHorizontalSide(slot.side)) {
            int countSame = 0;
            int maxOrder = -1;
            int maxOrderIdx = -1;
            for (int k = 0; k < kNumWings; ++k) {
                const auto& ks = state_.wings[static_cast<size_t>(k)];
                if (ks.open && ks.side == slot.side) {
                    ++countSame;
                    if (ks.order > maxOrder || (ks.order == maxOrder && k > maxOrderIdx)) {
                        maxOrder = ks.order;
                        maxOrderIdx = k;
                    }
                }
            }
            lockRight = (countSame >= 2 && maxOrderIdx == i);
        }
        w->setRightResizeLocked(lockRight);

        if (isWingOpen(i)) {
            if (notch->isVisible()) notch->hide();
            if (i != draggingWingIdx_) {
                setGeometryIfChanged(w, wingRects[static_cast<size_t>(i)]);
            }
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
    const QRect hypoCard(0, 0, 580, 400);
    const int vpW = view_ ? view_->viewport()->width() : 1440;
    const int vpH = view_ ? view_->viewport()->height() : 900;
    const auto rects = computeAllWingRects(state_, hypoCard, vpW, vpH, false);

    int left = 0;
    int right = 0;
    int top = 0;
    int bottom = 34; // MiniPlayer (32px + 2px gap)

    for (int i = 0; i < kNumWings; ++i) {
        const auto& slot = state_.wings[static_cast<size_t>(i)];
        const QRect& r = rects[static_cast<size_t>(i)];
        if (slot.open) {
            switch (slot.side) {
                case WingSide::Left:
                    left = std::max(left, hypoCard.left() - r.left());
                    break;
                case WingSide::Right:
                    right = std::max(right, r.right() - hypoCard.right());
                    break;
                case WingSide::Top:
                    top = std::max(top, hypoCard.top() - r.top());
                    break;
                case WingSide::Bottom:
                    bottom = std::max(bottom, r.bottom() - hypoCard.bottom());
                    break;
            }
        } else {
            if (slot.side == WingSide::Left) left = std::max(left, 24);
            else if (slot.side == WingSide::Right) right = std::max(right, 25);
            else if (slot.side == WingSide::Top) top = std::max(top, 26);
            else if (slot.side == WingSide::Bottom) bottom = std::max(bottom, 60);
        }
    }
    return QMargins(left, top, right, bottom);
}

bool WingOverlayManager::openFootprintFitsViewport(const DsIslandItem* activeIsland) const {
    if (!view_ || !activeIsland) return true;
    const QRect vp = view_->viewport()->rect().adjusted(3, 3, -3, -3);
    const QRect cardRect = view_->mapFromScene(activeIsland->frameRectScene()).boundingRect();
    return vp.contains(computeOpenUnionRect(cardRect));
}

} // namespace cviz
