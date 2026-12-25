#include "backend/AppPaths.hpp"
#include "backend/CompilerRunner.hpp"
#include "backend/GdbPythonTracer.hpp"
#include "backend/LldbPythonTracer.hpp"
#include "backend/StarterTemplates.hpp"
#include "backend/WorkspaceManager.hpp"
#include "core/TimelineChapterAnalyzer.hpp"
#include "ui/AppSettingsStore.hpp"
#include "ui/AsmDock.hpp"
#include "ui/CallStackDock.hpp"
#include "ui/CodeEditorDock.hpp"
#include "ui/CodeHeaderBar.hpp"
#include "ui/ConsoleVarsDock.hpp"
#include "ui/DsIslandItem.hpp"
#include "ui/IconFactory.hpp"
#include "ui/IslandActionStrip.hpp"
#include "ui/IslandMiniPlayer.hpp"
#include "ui/RegistersDock.hpp"
#include "ui/SettingsDialog.hpp"
#include "ui/ShortcutManager.hpp"
#include "ui/StructXRayDock.hpp"
#include "ui/WingOverlayManager.hpp"
#include "ui/WorldCanvasView.hpp"

#include <QApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QHeaderView>
#include <QInputDevice>
#include <QKeyEvent>
#include <QLabel>
#include <QListWidget>
#include <QMainWindow>
#include <QMenu>
#include <QMouseEvent>
#include <QNativeGestureEvent>
#include <QPointingDevice>
#include <QScrollBar>
#include <QStandardPaths>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <QWheelEvent>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

using namespace cviz;

#define CHECK(cond)                                                                      \
    do {                                                                                 \
        if (!(cond)) {                                                                   \
            std::fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, #cond);       \
            std::abort();                                                                \
        }                                                                                \
    } while (0)

namespace {

struct TestHarness {
    QMainWindow win;
    WorldCanvasView* view = nullptr;
    DsIslandItem* isl = nullptr;

    explicit TestHarness(int w = 1440, int h = 900) {
        view = new WorldCanvasView(&win);
        win.setCentralWidget(view);
        win.resize(w, h);

        auto* chdr = new CodeHeaderBar(&win);
        auto* code = new CodeEditorDock(&win);
        auto* stack = new CallStackDock(&win);
        auto* conv = new ConsoleVarsDock(&win);
        auto* regs = new RegistersDock(&win);
        auto* asmd = new AsmDock(&win);
        auto* xray = new StructXRayDock(&win);
        view->wings()->setupPanels(stack, regs, code, conv, asmd, xray, chdr);

        isl = view->addOrGetIsland("island-1", "bst_demo.c", "/tmp/bst_demo.c");
        view->setActiveIsland("island-1");

        win.show();
        QApplication::processEvents();
    }

    void settle(int steps = 12) {
        for (int i = 0; i < steps; ++i) {
            QEventLoop loop;
            QTimer::singleShot(30, &loop, &QEventLoop::quit);
            loop.exec();
            QApplication::processEvents();
        }
        view->repositionOverlays();
    }

    QRect cardRectPx() const {
        return view->mapFromScene(isl->frameRectScene()).boundingRect();
    }

    void assertNoWingOverlapsAndBottomBounded(const char* ctx) const {
        auto* mgr = view->wings();
        const QRect vp = view->viewport()->rect();
        const QRect card = cardRectPx();
        const auto& st = mgr->wingState();

        std::vector<QRect> openRects;
        for (int i = 0; i < kNumWings; ++i) {
            WingShellWidget* w = mgr->wing(i);
            if (!mgr->isWingOpen(i)) {
                CHECK(!w->isVisible());
                continue;
            }
            const QRect r = w->geometry();
            if (!r.isValid() || r.width() <= 0 || r.height() <= 0) {
                std::fprintf(stderr, "FAIL (%s): invalid rect for wing %d\n", ctx, i);
                std::abort();
            }
            // No overlap with active island card
            if (r.intersects(card)) {
                std::fprintf(stderr, "FAIL (%s): wing %d (%d,%d %dx%d) overlaps card (%d,%d %dx%d)\n",
                             ctx, i, r.x(), r.y(), r.width(), r.height(),
                             card.x(), card.y(), card.width(), card.height());
                std::abort();
            }
            // No overlap with fused mini-player
            if (auto* mp = mgr->miniPlayer(); mp && mp->isVisible() && r.intersects(mp->geometry())) {
                std::fprintf(stderr, "FAIL (%s): wing %d overlaps miniPlayer\n", ctx, i);
                std::abort();
            }
            // Bottom / Top wings must stay bounded horizontally inside [card.left(), card.right()]
            const WingSide side = st.wings[static_cast<size_t>(i)].side;
            if (side == WingSide::Bottom || side == WingSide::Top) {
                if (r.left() < card.left() || r.right() > card.right()) {
                    std::fprintf(stderr,
                                 "FAIL (%s): horizontal wing %d [%d..%d] exceeds card [%d..%d]\n",
                                 ctx, i, r.left(), r.right(), card.left(), card.right());
                    std::abort();
                }
            }
            // Must fit within viewport bounds
            if (!vp.adjusted(-1, -1, 1, 1).contains(r)) {
                std::fprintf(stderr,
                             "FAIL (%s): wing %d (%d,%d %dx%d) spills outside viewport (%dx%d)\n",
                             ctx, i, r.x(), r.y(), r.width(), r.height(), vp.width(), vp.height());
                std::abort();
            }
            // Must not overlap any sibling open wing
            for (const QRect& prev : openRects) {
                if (r.intersects(prev)) {
                    std::fprintf(stderr,
                                 "FAIL (%s): wing %d (%d,%d %dx%d) overlaps sibling (%d,%d %dx%d)\n",
                                 ctx, i, r.x(), r.y(), r.width(), r.height(),
                                 prev.x(), prev.y(), prev.width(), prev.height());
                    std::abort();
                }
            }
            openRects.push_back(r);
        }
    }
};

void testDefaultAndAllBottomFit() {
    TestHarness h(1440, 900);
    h.view->wings()->setWingState(WingLayoutState::defaults());
    h.view->fitActiveIsland(false);
    h.settle(2);
    h.assertNoWingOverlapsAndBottomBounded("default-launch");

    // Open all 3 Bottom wings (0, 2, 3) alongside Code (1)
    h.view->wings()->setWingOpen(0, true, true);
    h.view->wings()->setWingOpen(2, true, true);
    h.view->wings()->setWingOpen(3, true, true);
    h.settle();
    h.assertNoWingOverlapsAndBottomBounded("all-4-open-default-card");

    // Option B horizontal utilization check: open union (Island + Code) must fill >= 96% of viewport width
    const QRect vp = h.view->viewport()->rect();
    const QRect unionPx = h.view->wings()->computeOpenUnionRect(h.cardRectPx());
    CHECK(unionPx.width() >= (vp.width() * 96) / 100);
    CHECK(h.isl->restingFrameSize() == QSizeF(580.0, 400.0));

    // Unfocusing back to World Explore must restore restingFrameSize_ cleanly
    h.view->setActiveIsland(QString());
    CHECK(h.isl->frameSize() == h.isl->restingFrameSize());
    h.view->setActiveIsland("island-1");
    h.view->fitActiveIsland(false);
    h.settle(2);
    h.assertNoWingOverlapsAndBottomBounded("refocus-after-unfocus");
}

void testNarrowCardAndHugeBottomPrefsNeverCollideWithCode() {
    TestHarness h(1440, 900);
    WingLayoutState st = WingLayoutState::defaults();
    st.wings[0].open = true;
    st.wings[0].width = 600;
    st.wings[1].open = true;
    st.wings[1].width = 450;
    st.wings[2].open = true;
    st.wings[2].width = 600;
    st.wings[3].open = true;
    st.wings[3].width = 600;
    h.isl->setFrameSize(QSizeF(580.0, 520.0)); // Squarer/taller card like user screenshot
    h.view->wings()->setWingState(st);
    h.view->fitActiveIsland(false);
    h.settle(2);
    h.assertNoWingOverlapsAndBottomBounded("narrow-squarer-card-huge-bottom-widths");
}

void testCloseAllReopenPermutationsAndResizeCycle() {
    TestHarness h(1440, 900);
    h.isl->setFrameSize(QSizeF(720.0, 460.0));
    h.view->wings()->setWingState(WingLayoutState::defaults());
    h.view->fitActiveIsland(false);
    h.settle(2);

    // 1. Open all 4 wings
    for (int i = 0; i < 4; ++i) h.view->wings()->setWingOpen(i, true, true);
    h.settle();
    h.assertNoWingOverlapsAndBottomBounded("cycle-open-all");

    // 2. Resize bottom wings + Code taller, then trigger resizeFinished -> auto-fit
    QMetaObject::invokeMethod(h.view->wings()->wing(2), "outerResized", Q_ARG(QSize, QSize(420, 270)), Q_ARG(bool, true), Q_ARG(bool, true));
    QMetaObject::invokeMethod(h.view->wings()->wing(3), "outerResized", Q_ARG(QSize, QSize(420, 270)), Q_ARG(bool, true), Q_ARG(bool, true));
    QMetaObject::invokeMethod(h.view->wings()->wing(1), "outerResized", Q_ARG(QSize, QSize(460, 740)), Q_ARG(bool, true), Q_ARG(bool, true));
    QMetaObject::invokeMethod(h.view->wings()->wing(1), "resizeFinished");
    h.settle();
    h.assertNoWingOverlapsAndBottomBounded("cycle-after-resize");

    // 2b. Vertical-only resize on compressed bottom wing must preserve preferred width
    const int prefWBeforeVert = h.view->wings()->wingState().wings[2].width;
    QMetaObject::invokeMethod(h.view->wings()->wing(2), "outerResized", Q_ARG(QSize, QSize(220, 230)), Q_ARG(bool, false), Q_ARG(bool, true));
    CHECK(h.view->wings()->wingState().wings[2].width == prefWBeforeVert);
    CHECK(h.view->wings()->wingState().wings[2].height == 230);

    // 3. Collapse all wings (0), verify clean expansion, then reopen in reverse order
    h.view->wings()->collapseAllWings();
    h.settle();
    h.assertNoWingOverlapsAndBottomBounded("cycle-after-collapse-all");

    const std::array<int, 4> reverseOrder{3, 2, 0, 1};
    for (int idx : reverseOrder) {
        h.view->wings()->setWingOpen(idx, true, true);
        h.settle();
        h.assertNoWingOverlapsAndBottomBounded("cycle-reopen-reverse");
    }

    // 4. Close Code, resize remaining, reopen Code
    h.view->wings()->setWingOpen(1, false, true);
    h.settle();
    h.assertNoWingOverlapsAndBottomBounded("cycle-code-closed");

    h.view->wings()->setWingOpen(1, true, true);
    h.settle();
    h.assertNoWingOverlapsAndBottomBounded("cycle-code-reopened");
}

void testAllFourSidesSimultaneouslyAndTopWithTallRight() {
    TestHarness h(1440, 900);
    WingLayoutState st = WingLayoutState::defaults();
    st.wings[0] = WingSlotState{true, WingSide::Left, 0, 260, 380};
    st.wings[1] = WingSlotState{true, WingSide::Right, 0, 420, 720};
    st.wings[2] = WingSlotState{true, WingSide::Top, 0, 420, 190};
    st.wings[3] = WingSlotState{true, WingSide::Bottom, 0, 420, 220};
    h.view->wings()->setWingState(st);
    h.view->fitActiveIsland(false);
    h.settle(2);
    h.assertNoWingOverlapsAndBottomBounded("all-4-sides-simultaneous");
}

void testWindowResizeWithFourWingsAndManualZoom() {
    TestHarness h(1440, 900);
    h.view->wings()->setWingState(WingLayoutState::defaults());
    for (int i = 0; i < 4; ++i) h.view->wings()->setWingOpen(i, true, true);
    h.settle();
    h.assertNoWingOverlapsAndBottomBounded("resize-1440x900");

    // Shrink window -> resize debounce -> verify bounded
    h.win.resize(1160, 740);
    h.settle(14);
    h.assertNoWingOverlapsAndBottomBounded("resize-1160x740");

    // Grow window back -> resize debounce -> verify bounded
    h.win.resize(1600, 960);
    h.settle(14);
    h.assertNoWingOverlapsAndBottomBounded("resize-1600x960");
}

void testManualZoomThenToggleWingsAndCompactViewport() {
    TestHarness h(1200, 760);
    h.view->wings()->setWingState(WingLayoutState::defaults());
    h.view->fitActiveIsland(false);
    h.settle(2);

    // Simulate user zooming/panning manually (disables autoFitEnabled_) then opening all wings
    h.view->setCameraRect(QRectF(-120, -100, 620, 420));
    for (int i = 0; i < 4; ++i) h.view->wings()->setWingOpen(i, true, true);
    h.settle();
    h.assertNoWingOverlapsAndBottomBounded("manual-zoom-open-all-compact-vp");

    // Re-enable Fit (F)
    h.view->fitActiveIsland(true);
    h.settle();
    h.assertNoWingOverlapsAndBottomBounded("refit-after-manual-zoom-compact-vp");
}

void testMaxHorizontalFillAcrossLayouts() {
    auto verifyCase = [](const char* name, int vpW, int vpH, const WingLayoutState& st, const QSizeF& restingSz = QSizeF(580.0, 400.0)) {
        TestHarness h(vpW, vpH);
        h.isl->setFrameSize(restingSz, true);
        h.view->wings()->setWingState(st);
        h.view->fitActiveIsland(false);
        h.settle(2);
        h.assertNoWingOverlapsAndBottomBounded(name);

        const QRect vp = h.view->viewport()->rect();
        const QRect card = h.cardRectPx();
        const QRect unionPx = h.view->wings()->computeOpenUnionRect(card);
        const int leftGap = unionPx.left() - vp.left();
        const int rightGap = vp.right() - unionPx.right();
        const double fillPct = (100.0 * unionPx.width()) / std::max(1, vp.width());
        std::printf("[max-horiz] %-34s vp=%dx%d | union=[%d..%d] w=%d (%.1f%%) | leftGap=%d rightGap=%d\n",
                    name, vp.width(), vp.height(), unionPx.left(), unionPx.right(),
                    unionPx.width(), fillPct, leftGap, rightGap);

        if (h.view->wings()->isAnyWingOpen()) {
            CHECK(fillPct >= 96.0);
        } else {
            CHECK(fillPct >= 50.0 && fillPct <= 75.0);
            CHECK(leftGap >= 150 && rightGap >= 150);
            CHECK(h.isl->frameSize() == h.isl->restingFrameSize());
        }
        CHECK(leftGap >= 0 && rightGap >= 0);

        // If Code (wing 1) is open alone on Right with autoExtendHeight, it reaches viewport bottom
        if (h.view->wings()->isWingOpen(1) &&
            h.view->wings()->wingState().wings[1].autoExtendHeight) {
            const QRect codeGeo = h.view->wings()->wing(1)->geometry();
            CHECK(vp.bottom() - codeGeo.bottom() <= 5);
        }

        // If >= 2 wings share Bottom, row must sit flush from card.left() to card.right()
        std::vector<QRect> botRects;
        for (int i = 0; i < kNumWings; ++i) {
            const auto& sl = h.view->wings()->wingState().wings[static_cast<size_t>(i)];
            if (sl.open && sl.side == WingSide::Bottom) {
                botRects.push_back(h.view->wings()->wing(i)->geometry());
            }
        }
        if (botRects.size() >= 2) {
            std::sort(botRects.begin(), botRects.end(), [](const QRect& a, const QRect& b) {
                return a.left() < b.left();
            });
            CHECK(botRects.front().left() == card.left());
            CHECK(botRects.back().right() == card.right());
        }
    };

    // 1. Default (Code open on Right)
    verifyCase("1440x900-code-only", 1440, 900, WingLayoutState::defaults());

    // 2. Code + 3 Bottom wings (standard 250px bottom)
    {
        WingLayoutState st = WingLayoutState::defaults();
        st.wings[0].open = true;
        st.wings[2].open = true;
        st.wings[3].open = true;
        verifyCase("1440x900-code+3bottom-250", 1440, 900, st);
    }

    // 3. Code + tall Bottom wings (280px height — previously caused ~75px horizontal void)
    {
        WingLayoutState st = WingLayoutState::defaults();
        st.wings[0] = WingSlotState{true, WingSide::Bottom, 0, 260, 280};
        st.wings[2] = WingSlotState{true, WingSide::Bottom, 1, 360, 280};
        st.wings[3] = WingSlotState{true, WingSide::Bottom, 2, 360, 280};
        verifyCase("1440x900-code+3bottom-280", 1440, 900, st);
    }

    // 4. All wings closed (Island only + collapsed notches)
    {
        WingLayoutState st = WingLayoutState::defaults();
        for (auto& w : st.wings) w.open = false;
        verifyCase("1440x900-all-closed", 1440, 900, st);
    }

    // 5. Left + Right + 2 Bottom wings
    {
        WingLayoutState st = WingLayoutState::defaults();
        st.wings[0] = WingSlotState{true, WingSide::Left, 0, 260, 420, false};
        st.wings[1] = WingSlotState{true, WingSide::Right, 0, 435, 640, true};
        st.wings[2] = WingSlotState{true, WingSide::Bottom, 0, 340, 240, false};
        st.wings[3] = WingSlotState{true, WingSide::Bottom, 1, 340, 240, false};
        verifyCase("1440x900-left+right+2bottom", 1440, 900, st);
    }

    // 6. Compact 1280x720 viewport with Code + 3 Bottom wings
    {
        WingLayoutState st = WingLayoutState::defaults();
        st.wings[0] = WingSlotState{true, WingSide::Bottom, 0, 220, 210, false};
        st.wings[1] = WingSlotState{true, WingSide::Right, 0, 400, 560, true};
        st.wings[2] = WingSlotState{true, WingSide::Bottom, 1, 300, 210, false};
        st.wings[3] = WingSlotState{true, WingSide::Bottom, 2, 300, 210, false};
        verifyCase("1280x720-code+3bottom", 1280, 720, st);
    }

    // 7. Full HD 1920x1080 viewport with Code + 3 Bottom wings
    {
        WingLayoutState st = WingLayoutState::defaults();
        st.wings[0] = WingSlotState{true, WingSide::Bottom, 0, 280, 280, false};
        st.wings[1] = WingSlotState{true, WingSide::Right, 0, 480, 740, true};
        st.wings[2] = WingSlotState{true, WingSide::Bottom, 1, 420, 280, false};
        st.wings[3] = WingSlotState{true, WingSide::Bottom, 2, 420, 280, false};
        verifyCase("1920x1080-code+3bottom", 1920, 1080, st);
    }

    // 8. Large restingFrameSize from world.json (1321.4 x 874.8) — must not hit 1360 clamp and shrink
    {
        WingLayoutState st = WingLayoutState::defaults();
        st.wings[0].open = true;
        st.wings[2].open = true;
        st.wings[3].open = true;
        verifyCase("1440x900-large-resting-1321x875", 1440, 900, st, QSizeF(1321.4, 874.8));
    }

    // 9. Smallest restingFrameSize (300 x 210)
    {
        WingLayoutState st = WingLayoutState::defaults();
        st.wings[0].open = true;
        st.wings[2].open = true;
        st.wings[3].open = true;
        verifyCase("1440x900-small-resting-300x210", 1440, 900, st, QSizeF(300.0, 210.0));
    }

    // 10. 2 small Bottom wings (220 + 240) must expand flush to card.right()
    {
        WingLayoutState st = WingLayoutState::defaults();
        st.wings[0] = WingSlotState{true, WingSide::Bottom, 0, 220, 240, false};
        st.wings[2] = WingSlotState{true, WingSide::Bottom, 1, 240, 240, false};
        verifyCase("1440x900-code+2bottom-expand", 1440, 900, st);
    }
}

void testSplitDividerTradingAndCodeAutoHeight() {
    TestHarness h(1440, 900);
    h.view->wings()->setWingState(WingLayoutState::defaults());
    h.view->wings()->setWingOpen(0, true, false);
    h.view->wings()->setWingOpen(2, true, false);
    h.view->wings()->setWingOpen(3, true, false);
    h.view->fitActiveIsland(false);
    h.settle(2);

    const int w0Before = h.view->wings()->wing(0)->width();
    const int w2Before = h.view->wings()->wing(2)->width();
    const int w3Before = h.view->wings()->wing(3)->width();
    const QRect cardBefore = h.cardRectPx();

    // Inner divider drag between Wing 0 and Wing 2: Wing 0 grows +50px, Wing 2 shrinks -50px, Wing 3 unchanged
    QMetaObject::invokeMethod(h.view->wings()->wing(0), "resizeStarted");
    QMetaObject::invokeMethod(h.view->wings()->wing(0), "outerResized",
                              Q_ARG(QSize, QSize(w0Before + 50, 250)), Q_ARG(bool, true), Q_ARG(bool, false));
    QMetaObject::invokeMethod(h.view->wings()->wing(0), "resizeFinished");
    h.settle(2);

    CHECK(h.view->wings()->wing(0)->width() == w0Before + 50);
    CHECK(h.view->wings()->wing(2)->width() == w2Before - 50);
    CHECK(h.view->wings()->wing(3)->width() == w3Before);
    CHECK(h.view->wings()->wing(3)->geometry().right() == cardBefore.right());

    // Width-only drag on Code preserves autoExtendHeight; height drag disables it; resetLayout restores it
    QMetaObject::invokeMethod(h.view->wings()->wing(1), "resizeStarted");
    QMetaObject::invokeMethod(h.view->wings()->wing(1), "outerResized",
                              Q_ARG(QSize, QSize(460, 890)), Q_ARG(bool, true), Q_ARG(bool, false));
    QMetaObject::invokeMethod(h.view->wings()->wing(1), "resizeFinished");
    CHECK(h.view->wings()->wingState().wings[1].autoExtendHeight);

    QMetaObject::invokeMethod(h.view->wings()->wing(1), "resizeStarted");
    QMetaObject::invokeMethod(h.view->wings()->wing(1), "outerResized",
                              Q_ARG(QSize, QSize(460, 520)), Q_ARG(bool, false), Q_ARG(bool, true));
    QMetaObject::invokeMethod(h.view->wings()->wing(1), "resizeFinished");
    CHECK(!h.view->wings()->wingState().wings[1].autoExtendHeight);
    CHECK(h.view->wings()->wing(1)->height() == 520);

    h.view->wings()->resetLayout();
    CHECK(h.view->wings()->wingState().wings[1].autoExtendHeight);
}

void testConsoleVarsDockAutoSizing() {
    ConsoleVarsDock dock;
    dock.resize(280, 200);
    dock.show();
    QApplication::processEvents();

    auto* consoleBox = dock.findChild<QPlainTextEdit*>();
    auto* varsList = dock.findChild<QListWidget*>();
    CHECK(consoleBox != nullptr && varsList != nullptr);

    // 1. Multi-line stdout with empty Locals -> Console expands to fit lines (~69px for 4 lines, ~105px+ for 8 lines)
    TraceStep exitedStep;
    exitedStep.stdoutText = "1\t3\t4\t5\n10\t15\t200\t4564\n99\t100\n200\t300\n";
    dock.renderStep(&exitedStep, nullptr, 0, false);
    QApplication::processEvents();
    CHECK(consoleBox->isVisible());
    CHECK(consoleBox->height() >= 64);

    exitedStep.stdoutText += "5\n6\n7\n8\n";
    dock.renderStep(&exitedStep, nullptr, 0, false);
    QApplication::processEvents();
    CHECK(consoleBox->height() >= 95);

    // 2. Stdout with populated Locals -> Console still fits >= 2 lines (>= 48px) and Locals stays visible
    TraceStep activeStep;
    activeStep.stdoutText = "line1\nline2\n";
    StackFrame fr;
    fr.func = "insert";
    fr.args["x"] = "15";
    fr.locals["root"] = "0x404010";
    activeStep.stack.push_back(fr);
    dock.renderStep(&activeStep, nullptr, 0, false);
    QApplication::processEvents();
    CHECK(consoleBox->isVisible());
    CHECK(consoleBox->height() >= 48);
    CHECK(varsList->height() >= 60);
}

void testTitlebarDragWithoutActivateAndZoomThreshold() {
    TestHarness h;
    h.settle();

    // 1.1: Unfocus into No-Active-Island mode, drag island titlebar >3px -> moves without activating
    h.view->setActiveIsland("");
    h.settle(4);
    CHECK(h.view->activeIslandId().isEmpty());

    int selectedCount = 0;
    QObject::connect(h.isl, &DsIslandItem::selected, [&](const QString&) { ++selectedCount; });

    const QPointF startPos = h.isl->pos();
    const QPoint pressPt = h.view->mapFromScene(startPos + QPointF(80.0, 14.0));
    const QPoint dragPt = pressPt + QPoint(45, 30);

    {
        QMouseEvent evPress(QEvent::MouseButtonPress, pressPt, h.view->viewport()->mapToGlobal(pressPt),
                            Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(h.view->viewport(), &evPress);
        QMouseEvent evMove(QEvent::MouseMove, dragPt, h.view->viewport()->mapToGlobal(dragPt),
                           Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(h.view->viewport(), &evMove);
        QMouseEvent evRel(QEvent::MouseButtonRelease, dragPt, h.view->viewport()->mapToGlobal(dragPt),
                          Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(h.view->viewport(), &evRel);
    }
    QApplication::processEvents();
    CHECK(selectedCount == 0);
    CHECK(h.view->activeIslandId().isEmpty());
    CHECK((h.isl->pos() - startPos).manhattanLength() > 20.0);

    // Clean click (<=3px) on the titlebar DOES activate
    const QPoint clickPt = h.view->mapFromScene(h.isl->pos() + QPointF(80.0, 14.0));
    {
        QMouseEvent evPress(QEvent::MouseButtonPress, clickPt, h.view->viewport()->mapToGlobal(clickPt),
                            Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(h.view->viewport(), &evPress);
        QMouseEvent evRel(QEvent::MouseButtonRelease, clickPt + QPoint(1, 1),
                          h.view->viewport()->mapToGlobal(clickPt + QPoint(1, 1)),
                          Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(h.view->viewport(), &evRel);
    }
    QApplication::processEvents();
    CHECK(selectedCount == 1);

    // 1.2: Option A clean zoom separation: auto-unfocus at <0.78x (0.85x stays focused; <0.78x emits unfocus)
    h.view->setActiveIsland("island-1");
    h.settle(6);
    int unfocusCount = 0;
    QObject::connect(h.view, &WorldCanvasView::zoomedOutUnfocusRequested, [&]() { ++unfocusCount; });

    const QPointF cursorPos(12.0, 12.0);
    while (h.view->transform().m11() > 0.85) {
        QWheelEvent w(cursorPos, h.view->viewport()->mapToGlobal(cursorPos.toPoint()),
                      QPoint(), QPoint(0, -120), Qt::NoButton, Qt::ControlModifier,
                      Qt::NoScrollPhase, false);
        QApplication::sendEvent(h.view->viewport(), &w);
    }
    CHECK(h.view->transform().m11() >= 0.78);
    CHECK(unfocusCount == 0);

    while (unfocusCount == 0 && h.view->transform().m11() > 0.20) {
        QWheelEvent w(cursorPos, h.view->viewport()->mapToGlobal(cursorPos.toPoint()),
                      QPoint(), QPoint(0, -120), Qt::NoButton, Qt::ControlModifier,
                      Qt::NoScrollPhase, false);
        QApplication::sendEvent(h.view->viewport(), &w);
    }
    CHECK(unfocusCount >= 1);
    CHECK(h.view->transform().m11() < 0.78);

    // Focused-mode world zoom-in is clamped to max(1.20x, fitted baseline), while zoomByStep zooms interior graph
    h.view->setActiveIsland("island-1");
    h.view->fitActiveIsland(false);
    h.settle(4);
    const qreal baselineAfterFit = h.view->transform().m11();
    for (int i = 0; i < 12; ++i) {
        QWheelEvent w(cursorPos, h.view->viewport()->mapToGlobal(cursorPos.toPoint()),
                      QPoint(), QPoint(0, 120), Qt::NoButton, Qt::ControlModifier,
                      Qt::NoScrollPhase, false);
        QApplication::sendEvent(h.view->viewport(), &w);
    }
    CHECK(h.view->transform().m11() <= std::max<qreal>(1.201, baselineAfterFit + 0.001));

    const QSizeF frameBefore = h.isl->frameSize();
    const qreal contentBefore = h.isl->contentZoom();
    h.view->zoomByStep(1);
    CHECK(h.isl->contentZoom() > contentBefore);
    CHECK(h.isl->frameSize() == frameBefore);

    // World Explore mode hides wings & MiniPlayer together and docks ActionStrip top-right
    h.view->setActiveIsland("");
    h.settle(4);
    CHECK(!h.view->wings()->miniPlayer()->isVisible());
    CHECK(!h.view->wings()->wing(1)->isVisible());
    CHECK(!h.view->actionStrip()->isEmbeddedMode());
}

void testTouchpadPanPinchAndMouseWheel() {
    TestHarness h;
    h.settle();

    QPointingDevice touchpad("Test TouchPad", 99, QInputDevice::DeviceType::TouchPad,
                             QPointingDevice::PointerType::Finger,
                             QInputDevice::Capability::Position | QInputDevice::Capability::Scroll,
                             5, 0);
    QPointingDevice mouse("Test Mouse", 98, QInputDevice::DeviceType::Mouse,
                          QPointingDevice::PointerType::Generic,
                          QInputDevice::Capability::Position | QInputDevice::Capability::Scroll,
                          1, 0);

    // 1) World Explore 2-finger touchpad swipe pans World Map in X/Y without changing zoom scale
    h.view->setActiveIsland("");
    h.settle(4);
    const QPointF outsidePt(40.0, 40.0);
    const QPointF outsideGpt = h.view->viewport()->mapToGlobal(outsidePt.toPoint());
    const qreal s0 = h.view->transform().m11();
    const int hx0 = h.view->horizontalScrollBar()->value();
    const int hy0 = h.view->verticalScrollBar()->value();

    {
        QWheelEvent b(outsidePt, outsideGpt, QPoint(), QPoint(), Qt::NoButton,
                      Qt::NoModifier, Qt::ScrollBegin, false,
                      Qt::MouseEventSynthesizedBySystem, &touchpad);
        QApplication::sendEvent(h.view->viewport(), &b);
        CHECK(b.isAccepted());
    }
    for (int i = 0; i < 10; ++i) {
        QWheelEvent ev(outsidePt, outsideGpt, QPoint(12, -16), QPoint(8, -11), Qt::NoButton,
                       Qt::NoModifier, Qt::ScrollUpdate, false,
                       Qt::MouseEventSynthesizedBySystem, &touchpad);
        QApplication::sendEvent(h.view->viewport(), &ev);
        CHECK(ev.isAccepted());
    }
    {
        QWheelEvent mom(outsidePt, outsideGpt, QPoint(5, -5), QPoint(3, -3), Qt::NoButton,
                        Qt::NoModifier, Qt::ScrollMomentum, false,
                        Qt::MouseEventSynthesizedBySystem, &touchpad);
        QApplication::sendEvent(h.view->viewport(), &mom);
        CHECK(mom.isAccepted());

        QWheelEvent endEv(outsidePt, outsideGpt, QPoint(), QPoint(), Qt::NoButton,
                          Qt::NoModifier, Qt::ScrollEnd, false,
                          Qt::MouseEventSynthesizedBySystem, &touchpad);
        QApplication::sendEvent(h.view->viewport(), &endEv);
        CHECK(endEv.isAccepted());
    }
    CHECK(std::abs(h.view->transform().m11() - s0) < 1e-6);
    CHECK(h.view->horizontalScrollBar()->value() < hx0 - 100);
    CHECK(h.view->verticalScrollBar()->value() > hy0 + 140);

    // 2) Pure pixelDelta event (angleDelta == 0) also pans cleanly
    const int hyPure0 = h.view->verticalScrollBar()->value();
    {
        QWheelEvent pureEv(outsidePt, outsideGpt, QPoint(0, 25), QPoint(0, 0), Qt::NoButton,
                           Qt::NoModifier, Qt::ScrollUpdate, false,
                           Qt::MouseEventSynthesizedBySystem, &touchpad);
        QApplication::sendEvent(h.view->viewport(), &pureEv);
        CHECK(pureEv.isAccepted());
    }
    CHECK(h.view->verticalScrollBar()->value() == hyPure0 - 25);

    // 3) Ctrl + micro-delta touchpad zoom (20 * -6 = -120 = 1 notch -> ~1/1.12x, not 88% drop)
    //    and ScrollMomentum is ignored for zoom
    h.view->setCameraRect(QRectF(-400, -300, 800, 600));
    QApplication::processEvents();
    const qreal sCtrl0 = h.view->transform().m11();
    for (int i = 0; i < 20; ++i) {
        QWheelEvent ev(outsidePt, outsideGpt, QPoint(0, -4), QPoint(0, -6), Qt::NoButton,
                       Qt::ControlModifier, Qt::ScrollUpdate, false,
                       Qt::MouseEventSynthesizedBySystem, &touchpad);
        QApplication::sendEvent(h.view->viewport(), &ev);
    }
    const qreal sCtrl1 = h.view->transform().m11();
    CHECK(std::abs(sCtrl1 - (sCtrl0 / 1.12)) < 0.02);
    {
        QWheelEvent momZoom(outsidePt, outsideGpt, QPoint(0, -20), QPoint(0, -60), Qt::NoButton,
                            Qt::ControlModifier, Qt::ScrollMomentum, false,
                            Qt::MouseEventSynthesizedBySystem, &touchpad);
        QApplication::sendEvent(h.view->viewport(), &momZoom);
        CHECK(momZoom.isAccepted());
        CHECK(std::abs(h.view->transform().m11() - sCtrl1) < 1e-6);
    }

    // 4) Inside active island: 2-finger swipe pans inner graph; Pinch zooms inner graph
    h.view->setActiveIsland("island-1");
    h.settle(6);
    const QPoint islandBodyPt = h.view->mapFromScene(h.isl->pos() + QPointF(160.0, 140.0));
    const QPointF islandBodyPtF(islandBodyPt);
    const QPointF islandBodyGpt(h.view->viewport()->mapToGlobal(islandBodyPt));
    const qreal worldScaleBefore = h.view->transform().m11();
    const QPointF innerPan0 = h.isl->contentPanOffset();
    {
        QWheelEvent innerPanEv(islandBodyPtF, islandBodyGpt, QPoint(24, 14), QPoint(18, 10),
                               Qt::NoButton, Qt::NoModifier, Qt::ScrollUpdate, false,
                               Qt::MouseEventSynthesizedBySystem, &touchpad);
        QApplication::sendEvent(h.view->viewport(), &innerPanEv);
        CHECK(innerPanEv.isAccepted());
    }
    CHECK(std::abs(h.view->transform().m11() - worldScaleBefore) < 1e-6);
    CHECK((h.isl->contentPanOffset() - innerPan0).manhattanLength() > 20.0);

    const qreal innerZoom0 = h.isl->contentZoom();
    {
        QNativeGestureEvent innerPinch(Qt::ZoomNativeGesture, &touchpad, 2,
                                       islandBodyPtF, islandBodyPtF, islandBodyGpt,
                                       0.20, QPointF(), 0);
        QApplication::sendEvent(h.view->viewport(), &innerPinch);
        CHECK(innerPinch.isAccepted());
    }
    CHECK(std::abs(h.view->transform().m11() - worldScaleBefore) < 1e-6);
    CHECK(std::abs(h.isl->contentZoom() - innerZoom0 * 1.20) < 0.02);

    // 5) Pinch on titlebar / outside zooms World Map (within focused cap) and respects 0.78x auto-unfocus
    h.view->setCameraRect(QRectF(-400, -250, 1500, 940)); // ~0.95x
    h.view->setActiveIsland("island-1");
    h.settle(4);
    const QPoint titlePt = h.view->mapFromScene(h.isl->pos() + QPointF(120.0, 14.0));
    const QPointF titlePtF(titlePt);
    const QPointF titleGpt(h.view->viewport()->mapToGlobal(titlePt));
    int unfocusCount = 0;
    QObject::connect(h.view, &WorldCanvasView::zoomedOutUnfocusRequested, [&]() { ++unfocusCount; });
    const qreal worldZoom0 = h.view->transform().m11();
    {
        QNativeGestureEvent worldPinchIn(Qt::ZoomNativeGesture, &touchpad, 2,
                                         titlePtF, titlePtF, titleGpt,
                                         0.15, QPointF(), 0);
        QApplication::sendEvent(h.view->viewport(), &worldPinchIn);
        CHECK(worldPinchIn.isAccepted());
    }
    CHECK(std::abs(h.view->transform().m11() - worldZoom0 * 1.15) < 0.02);
    for (int i = 0; i < 6 && unfocusCount == 0; ++i) {
        QNativeGestureEvent worldPinchOut(Qt::ZoomNativeGesture, &touchpad, 2,
                                          titlePtF, titlePtF, titleGpt,
                                          -0.25, QPointF(), 0);
        QApplication::sendEvent(h.view->viewport(), &worldPinchOut);
    }
    CHECK(unfocusCount == 1);

    // 6) Discrete 120-delta mouse wheel zooms World Map outside (1.12x) and inner graph inside (1.15x)
    h.view->setCameraRect(QRectF(-400, -250, 1500, 940)); // ~0.95x
    h.view->setActiveIsland("island-1");
    h.settle(6);
    const qreal mouseWorld0 = h.view->transform().m11();
    {
        QWheelEvent mw(outsidePt, outsideGpt, QPoint(), QPoint(0, 120), Qt::NoButton,
                       Qt::NoModifier, Qt::NoScrollPhase, false,
                       Qt::MouseEventNotSynthesized, &mouse);
        QApplication::sendEvent(h.view->viewport(), &mw);
        CHECK(mw.isAccepted());
    }
    CHECK(std::abs(h.view->transform().m11() - mouseWorld0 * 1.12) < 0.01);

    // 6b) Real Qt6 Wayland physical mouse wheel: qt6-wayland passes the seat's TouchPad device
    //     for ALL pointer events, with pixelDelta=(0,0), NoScrollPhase, MouseEventNotSynthesized.
    //     Must ZOOM (not pan!).
    h.view->setActiveIsland("");
    h.settle(4);
    const qreal wlMouse0 = h.view->transform().m11();
    const int wlMouseHy0 = h.view->verticalScrollBar()->value();
    {
        QWheelEvent wlMouse(outsidePt, outsideGpt, QPoint(0, 0), QPoint(0, -120), Qt::NoButton,
                            Qt::NoModifier, Qt::NoScrollPhase, false,
                            Qt::MouseEventNotSynthesized, &touchpad);
        QApplication::sendEvent(h.view->viewport(), &wlMouse);
        CHECK(wlMouse.isAccepted());
    }
    CHECK(std::abs(h.view->transform().m11() - (wlMouse0 / 1.12)) < 0.01);
    (void)wlMouseHy0;

    // 6c) High-res Wayland mouse wheel (axis_value120 = -15, TouchPad seat device, no pixelDelta)
    const qreal wlHiRes0 = h.view->transform().m11();
    {
        QWheelEvent wlHiRes(outsidePt, outsideGpt, QPoint(0, 0), QPoint(0, -15), Qt::NoButton,
                            Qt::NoModifier, Qt::NoScrollPhase, false,
                            Qt::MouseEventNotSynthesized, &touchpad);
        QApplication::sendEvent(h.view->viewport(), &wlHiRes);
        CHECK(wlHiRes.isAccepted());
    }
    CHECK(std::abs(h.view->transform().m11() - wlHiRes0 * std::pow(1.12, -15.0 / 120.0)) < 0.005);

    // 6d) Qt 6.12 LTS Wayland physical mouse wheel: non-zero pixelDelta=(-15), angleDelta=(-120),
    //     NoScrollPhase, MouseEventNotSynthesized, TouchPad seat device. Must ZOOM, not Y-pan!
    const qreal wl612Scale0 = h.view->transform().m11();
    {
        QWheelEvent wl612Mouse(outsidePt, outsideGpt, QPoint(0, -15), QPoint(0, -120), Qt::NoButton,
                               Qt::NoModifier, Qt::NoScrollPhase, false,
                               Qt::MouseEventNotSynthesized, &touchpad);
        QApplication::sendEvent(h.view->viewport(), &wl612Mouse);
        CHECK(wl612Mouse.isAccepted());
    }
    CHECK(std::abs(h.view->transform().m11() - (wl612Scale0 / 1.12)) < 0.01);

    // 6e) Explicit CanvasScrollMode overrides (MouseZoom vs TrackpadPan + Ctrl+Scroll)
    h.view->setScrollMode(CanvasScrollMode::MouseZoom);
    const qreal forceZoom0 = h.view->transform().m11();
    {
        QWheelEvent tpEv(outsidePt, outsideGpt, QPoint(0, 15), QPoint(0, 120), Qt::NoButton,
                         Qt::NoModifier, Qt::ScrollUpdate, false,
                         Qt::MouseEventSynthesizedBySystem, &touchpad);
        QApplication::sendEvent(h.view->viewport(), &tpEv);
    }
    CHECK(std::abs(h.view->transform().m11() - forceZoom0 * 1.12) < 0.01);

    h.view->setScrollMode(CanvasScrollMode::TrackpadPan);
    const qreal forcePanScale0 = h.view->transform().m11();
    const int forcePanY0 = h.view->verticalScrollBar()->value();
    {
        // Windows Precision Touchpad style: NotSynthesized + NoScrollPhase + no pixelDelta
        QWheelEvent winTp(outsidePt, outsideGpt, QPoint(0, 0), QPoint(0, 40), Qt::NoButton,
                          Qt::NoModifier, Qt::NoScrollPhase, false,
                          Qt::MouseEventNotSynthesized, &mouse);
        QApplication::sendEvent(h.view->viewport(), &winTp);
    }
    CHECK(std::abs(h.view->transform().m11() - forcePanScale0) < 1e-6);
    CHECK(h.view->verticalScrollBar()->value() == forcePanY0 - 20);
    {
        // Ctrl+Scroll still zooms even in TrackpadPan mode
        QWheelEvent ctrlZoom(outsidePt, outsideGpt, QPoint(0, 0), QPoint(0, 120), Qt::NoButton,
                             Qt::ControlModifier, Qt::NoScrollPhase, false,
                             Qt::MouseEventNotSynthesized, &mouse);
        QApplication::sendEvent(h.view->viewport(), &ctrlZoom);
    }
    CHECK(std::abs(h.view->transform().m11() - forcePanScale0 * 1.12) < 0.01);
    h.view->setScrollMode(CanvasScrollMode::Auto);

    // 7) Pinch over an open WingShellWidget is blocked and does not zoom World Map
    h.view->setActiveIsland("island-1");
    h.view->wings()->setWingOpen(2, true);
    h.settle(6);
    WingShellWidget* codeWing = h.view->wings()->wing(2);
    CHECK(codeWing && codeWing->isVisible());
    const qreal lockedWorldScale = h.view->transform().m11();
    {
        const QPointF wingCenter(codeWing->width() / 2.0, codeWing->height() / 2.0);
        const QPointF wingGlobal = codeWing->mapToGlobal(wingCenter.toPoint());
        QNativeGestureEvent wingPinch(Qt::ZoomNativeGesture, &touchpad, 2,
                                      wingCenter, wingCenter, wingGlobal,
                                      0.25, QPointF(), 0);
        QApplication::sendEvent(codeWing, &wingPinch);
        CHECK(wingPinch.isAccepted());
    }
    CHECK(std::abs(h.view->transform().m11() - lockedWorldScale) < 1e-6);

    // 8) Input sensitivity multiplier scales pan delta (2.0x -> 2x scroll step)
    h.view->setActiveIsland("");
    h.settle(4);
    h.view->setInputSensitivity(2.0);
    const int hySens0 = h.view->verticalScrollBar()->value();
    {
        QWheelEvent evSens(outsidePt, outsideGpt, QPoint(0, 10), QPoint(0, 10), Qt::NoButton,
                           Qt::NoModifier, Qt::ScrollUpdate, false,
                           Qt::MouseEventSynthesizedBySystem, &touchpad);
        QApplication::sendEvent(h.view->viewport(), &evSens);
    }
    CHECK(h.view->verticalScrollBar()->value() == hySens0 - 20);
}

void testShortcutManagerAndSettingsTab() {
    // 1) All catalog specs are well-formed
    const auto& specs = ShortcutManager::allShortcuts();
    CHECK(!specs.isEmpty());
    for (const auto& sp : specs) {
        CHECK(!sp.category.isEmpty() && !sp.keys.isEmpty() && !sp.scope.isEmpty() && !sp.description.isEmpty());
    }

    QMainWindow win;
    auto* center = new QWidget(&win);
    win.setCentralWidget(center);
    center->setFocusPolicy(Qt::StrongFocus);
    auto* code = new CodeEditorDock(center);
    auto* findEdit = new QLineEdit(code); // simulates FindReplaceBar child line edit
    auto* btn = new QPushButton("Btn", center);
    win.show();
    win.activateWindow();
    center->setFocus();
    QApplication::processEvents();

    ShortcutManager mgr(&win);
    mgr.setCodeWidget(code);

    std::vector<int> wingsToggled;
    std::vector<int> flippedDuals;
    std::vector<int> steps;
    std::vector<int> zooms;
    std::vector<int> cycles;
    std::vector<int> chapters;
    int settingsCnt = 0, newFileCnt = 0, resetCnt = 0, speedCnt = 0;
    int fitCnt = 0, collapseCnt = 0, playCnt = 0, runCnt = 0, edEscCnt = 0;
    int stepOverCnt = 0, stepOutCnt = 0;

    QObject::connect(&mgr, &ShortcutManager::toggleWingRequested, [&](int i) { wingsToggled.push_back(i); });
    QObject::connect(&mgr, &ShortcutManager::flipDualWingRequested, [&](int i) { flippedDuals.push_back(i); });
    QObject::connect(&mgr, &ShortcutManager::stepDeltaRequested, [&](int d) { steps.push_back(d); });
    QObject::connect(&mgr, &ShortcutManager::chapterJumpRequested, [&](int d) { chapters.push_back(d); });
    QObject::connect(&mgr, &ShortcutManager::stepOverRequested, [&]() { ++stepOverCnt; });
    QObject::connect(&mgr, &ShortcutManager::stepOutRequested, [&]() { ++stepOutCnt; });
    QObject::connect(&mgr, &ShortcutManager::zoomDeltaRequested, [&](int d) { zooms.push_back(d); });
    QObject::connect(&mgr, &ShortcutManager::cycleIslandRequested, [&](int d) { cycles.push_back(d); });
    QObject::connect(&mgr, &ShortcutManager::openSettingsRequested, [&]() { ++settingsCnt; });
    QObject::connect(&mgr, &ShortcutManager::newFileRequested, [&]() { ++newFileCnt; });
    QObject::connect(&mgr, &ShortcutManager::resetLayoutRequested, [&]() { ++resetCnt; });
    QObject::connect(&mgr, &ShortcutManager::cycleSpeedRequested, [&]() { ++speedCnt; });
    QObject::connect(&mgr, &ShortcutManager::fitActiveIslandRequested, [&]() { ++fitCnt; });
    QObject::connect(&mgr, &ShortcutManager::collapseAllWingsRequested, [&]() { ++collapseCnt; });
    QObject::connect(&mgr, &ShortcutManager::togglePlayRequested, [&]() { ++playCnt; });
    QObject::connect(&mgr, &ShortcutManager::runOrCancelRequested, [&]() { ++runCnt; });
    QObject::connect(&mgr, &ShortcutManager::editorEscapeRequested, [&]() { ++edEscCnt; });

    auto sendKey = [&](QWidget* target, int k, Qt::KeyboardModifiers m = Qt::NoModifier) {
        QKeyEvent ev(QEvent::KeyPress, k, m);
        QApplication::sendEvent(target, &ev);
    };

    // 2) Wing order: 1->0 (Inspector), 2->2 (Console), 3->3 (ASM/XRay), 4->1 (Code)
    sendKey(center, Qt::Key_1);
    sendKey(center, Qt::Key_2);
    sendKey(center, Qt::Key_3);
    sendKey(center, Qt::Key_4);
    CHECK((wingsToggled == std::vector<int>{0, 2, 3, 1}));

    // 3) New World + Global shortcuts
    sendKey(center, Qt::Key_G);
    sendKey(center, Qt::Key_X);
    CHECK((flippedDuals == std::vector<int>{0, 3}));

    sendKey(center, Qt::Key_S);
    CHECK(speedCnt == 1);
    sendKey(center, Qt::Key_N);
    sendKey(center, Qt::Key_N, Qt::ControlModifier);
    CHECK(newFileCnt == 2);
    sendKey(center, Qt::Key_Comma, Qt::ControlModifier);
    CHECK(settingsCnt == 1);
    sendKey(center, Qt::Key_L, Qt::ControlModifier | Qt::ShiftModifier);
    CHECK(resetCnt == 1);

    sendKey(center, Qt::Key_Equal, Qt::ControlModifier);
    sendKey(center, Qt::Key_Minus, Qt::ControlModifier);
    CHECK((zooms == std::vector<int>{1, -1}));

    sendKey(center, Qt::Key_0, Qt::ControlModifier);
    CHECK(fitCnt == 1);
    sendKey(center, Qt::Key_0, Qt::ControlModifier | Qt::ShiftModifier);
    CHECK(collapseCnt == 1);

    sendKey(center, Qt::Key_F7);
    sendKey(center, Qt::Key_F8);
    sendKey(center, Qt::Key_F7, Qt::ShiftModifier);
    sendKey(center, Qt::Key_F8, Qt::ShiftModifier);
    sendKey(center, Qt::Key_Left, Qt::ShiftModifier);
    sendKey(center, Qt::Key_Right, Qt::ShiftModifier);
    CHECK((steps == std::vector<int>{-1, 1, -10, 10, -10, 10}));

    sendKey(center, Qt::Key_Tab);
    sendKey(center, Qt::Key_Backtab, Qt::ShiftModifier);
    CHECK((cycles == std::vector<int>{1, -1}));

    sendKey(center, Qt::Key_BracketLeft);
    sendKey(center, Qt::Key_BracketRight);
    CHECK((chapters == std::vector<int>{-1, 1}));
    sendKey(center, Qt::Key_F10);
    sendKey(center, Qt::Key_F10, Qt::ShiftModifier);
    CHECK(stepOverCnt == 1 && stepOutCnt == 1);

    // 4) Input / button guards
    btn->setFocus();
    QApplication::processEvents();
    sendKey(btn, Qt::Key_Space);
    CHECK(playCnt == 0);

    findEdit->setFocus();
    QApplication::processEvents();
    sendKey(findEdit, Qt::Key_Escape);
    sendKey(findEdit, Qt::Key_Left, Qt::AltModifier);
    CHECK(edEscCnt == 0);

    code->editorWidget()->setFocus();
    QApplication::processEvents();
    sendKey(code->editorWidget(), Qt::Key_R, Qt::ControlModifier);
    CHECK(runCnt == 1);
    sendKey(code->editorWidget(), Qt::Key_Left, Qt::AltModifier);
    sendKey(code->editorWidget(), Qt::Key_BracketLeft);
    CHECK(steps.size() == 6); // Alt+Left stays with editor, not stolen
    CHECK(chapters.size() == 2); // '[' stays with editor, not stolen

    // 5) SettingsDialog has a Shortcuts tab populated with all specs
    AppSettings appSet;
    SettingsDialog dlg(appSet, LangStandard::Auto, 30, {}, {}, {}, {});
    auto* tabs = dlg.findChild<QTabWidget*>();
    CHECK(tabs != nullptr && tabs->count() >= 4);
    int scIdx = -1;
    for (int i = 0; i < tabs->count(); ++i) {
        if (tabs->tabText(i) == "Shortcuts") scIdx = i;
    }
    CHECK(scIdx >= 0);
    auto* scTable = tabs->widget(scIdx)->findChild<QTableWidget*>();
    CHECK(scTable != nullptr && scTable->rowCount() == specs.size());
    CHECK(scTable->wordWrap());
    for (int col = 0; col < scTable->columnCount(); ++col) {
        CHECK(scTable->horizontalHeader()->sectionResizeMode(col) == QHeaderView::Interactive);
    }
    for (int r = 0; r < scTable->rowCount(); ++r) {
        CHECK(scTable->item(r, 1) != nullptr && !scTable->item(r, 1)->toolTip().isEmpty());
    }
}

void testExternalStarterTemplates() {
    const QString tplDir = QStringLiteral(CVIZ_SOURCE_DIR) + "/resources/templates";
    const QVector<StarterTemplate> templates = loadStarterTemplates(tplDir);
    CHECK(templates.size() == 12);
    CHECK(templates[0].id == "blank_c");
    CHECK(templates[1].id == "blank_cpp");

    bool sawMultiProj = false;
    bool sawMultiProjCpp = false;
    for (const auto& t : templates) {
        CHECK(!t.id.isEmpty());
        CHECK(!t.label.isEmpty());
        CHECK(!t.defaultExt.isEmpty());
        if (t.id == "multi_proj") sawMultiProj = true;
        else if (t.id == "multi_proj_cpp") sawMultiProjCpp = true;
        else CHECK(!t.code.isEmpty());
    }
    CHECK(sawMultiProj && sawMultiProjCpp);

    const auto multiFiles = loadMultiFileStarter(tplDir);
    CHECK(multiFiles.size() == 3);
    CHECK(multiFiles[0].first == "list_helper.h" && !multiFiles[0].second.isEmpty());
    CHECK(multiFiles[1].first == "list_helper.c" && !multiFiles[1].second.isEmpty());
    CHECK(multiFiles[2].first == "main.c" && !multiFiles[2].second.isEmpty());

    const auto multiCppFiles = loadMultiFileStarter(tplDir, "multi_proj_cpp");
    CHECK(multiCppFiles.size() == 3);
    CHECK(multiCppFiles[0].first == "list_helper.hpp" && !multiCppFiles[0].second.isEmpty());
    CHECK(multiCppFiles[1].first == "list_helper.cpp" && !multiCppFiles[1].second.isEmpty());
    CHECK(multiCppFiles[2].first == "main.cpp" && !multiCppFiles[2].second.isEmpty());

    // Fallback when directory is missing
    const auto fallback = loadStarterTemplates("/nonexistent/cviz/templates");
    CHECK(fallback.size() == defaultStarterTemplates().size());
    const auto multiFallback = loadMultiFileStarter("/nonexistent/cviz/templates");
    CHECK(multiFallback.size() == multiFileStarterFiles().size());
}

void testMacroTimelineMiniPlayer() {
    QWidget host;
    host.resize(620, 220);
    auto* player = new IslandMiniPlayer(&host);
    player->setGeometry(20, 120, 560, 32);
    host.show();
    QApplication::processEvents();

    auto mkStep = [](int idx, const std::string& fn, std::vector<std::string> st, int line, const std::string& ev = "step") {
        TraceStep s;
        s.step = idx;
        s.func = fn;
        s.line = line;
        s.event = ev;
        for (const auto& f : st) s.stack.push_back({f, "", line, "", "", {}, {}, {}, {}});
        return s;
    };

    TraceResult tr;
    tr.steps = {
        mkStep(0, "main", {"main"}, 10),
        mkStep(1, "insert", {"insert", "main"}, 20),
        mkStep(2, "newNode", {"newNode", "insert", "main"}, 5),
        mkStep(3, "main", {"main"}, 11),
        mkStep(4, "insert", {"insert", "main"}, 20),
        mkStep(5, "freeTree", {"freeTree", "main"}, 30, "sigsegv"),
    };
    const TimelineAnalysis ta = TimelineChapterAnalyzer::analyze(tr);
    player->setTimelineAnalysis(&ta);
    player->updatePlayback(2, 6, false, 1.0);
    QApplication::processEvents();

    // Offscreen paint sanity check
    CHECK(!player->grab().isNull());

    // Hover pill formatting on nested helper & crash step
    player->previewStepForTest(2);
    CHECK(player->isHoverPreviewVisible());
    CHECK(player->hoverPreviewText().contains("insert (×2)"));
    CHECK(player->hoverPreviewText().contains("newNode() L5"));

    player->previewStepForTest(5);
    CHECK(player->hoverPreviewText().contains("SIGSEGV"));

    // Direct click-to-seek on slider seeks straight toward clicked X
    int scrubbedTo = -1;
    QObject::connect(player, &IslandMiniPlayer::stepScrubbed, [&](int s) { scrubbedTo = s; });
    auto* slider = player->findChild<QSlider*>();
    CHECK(slider != nullptr);
    const QPointF clickPt(slider->width() - 10, slider->height() * 0.5);
    QMouseEvent press(QEvent::MouseButtonPress, clickPt, slider->mapToGlobal(clickPt),
                      Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(slider, &press);
    CHECK(scrubbedTo == 5);

    player->setTimelineAnalysis(nullptr);
    CHECK(!player->isHoverPreviewVisible());
}

void testSpatialIslandCreationPreview() {
    TestHarness h;
    h.settle(12);

    auto* strip = h.view->actionStrip();
    auto* mgr = h.view->wings();
    CHECK(strip != nullptr && mgr != nullptr);

    // 1) [+] button is always leftmost on IslandActionStrip (even when Run button is shown)
    strip->setShowRunButton(true);
    strip->setEmbeddedMode(false);
    QApplication::processEvents();
    auto* stripLay = qobject_cast<QHBoxLayout*>(strip->layout());
    CHECK(stripLay != nullptr && stripLay->itemAt(0)->widget() == strip->addButton());

    // 2) Code wing open before preview; zoomed in > 0.68x
    mgr->setWingOpen(1, true, false);
    h.settle(12);
    CHECK(mgr->wing(1)->isVisible());
    const qreal zoomedInScale = h.view->transform().m11();
    CHECK(zoomedInScale > 0.68);

    const QVector<StarterTemplate> tpls = {
        {"blank_c", "Blank C17 File (.c)", ".c", "int main(){return 0;}"},
        {"blank_cpp", "Blank C++20 File (.cpp)", ".cpp", "int main(){return 0;}"},
        {"bst", "Binary Search Tree (.c)", ".c", "int main(){return 0;}"},
        {"cpp_bst", "C++20 BST (.cpp)", ".cpp", "int main(){return 0;}"},
        {"multi_proj", "Multi-File C Project", "proj", ""},
        {"multi_proj_cpp", "Multi-File C++ Project", "proj", ""},
    };
    const QList<QPair<QString, QString>> unpinned = {
        {"existing.c", "/tmp/existing.c"},
    };

    mgr->setCreationPreviewMuted(true);
    strip->enterCreationMode(tpls, unpinned, "sketch");
    const CreationDraft d0 = strip->currentCreationDraft();
    // Combined Blank C/C++ is at index 0 and resolves .c vs .cpp by filename
    CHECK(d0.templateId == "blank_c" && d0.extension == ".c" && d0.displayTitle == "sketch.c");
    strip->creationNameEdit()->setText("graph.cpp");
    const CreationDraft dCpp = strip->currentCreationDraft();
    CHECK(dCpp.templateId == "blank_cpp" && dCpp.extension == ".cpp" && dCpp.displayTitle == "graph.cpp");
    strip->creationNameEdit()->setText("sketch.c");

    // Combined Multi-File Project resolves multi_proj vs multi_proj_cpp by extension
    int multiIdx = -1;
    for (int i = 0; i < strip->creationSourceCombo()->count(); ++i) {
        if (strip->creationSourceCombo()->itemText(i).contains("Multi-File")) {
            multiIdx = i;
            break;
        }
    }
    CHECK(multiIdx > 0);
    strip->creationSourceCombo()->setCurrentIndex(multiIdx);
    CHECK(strip->currentCreationDraft().templateId == "multi_proj");
    strip->creationNameEdit()->setText("app.cpp");
    CHECK(strip->currentCreationDraft().templateId == "multi_proj_cpp");
    CHECK(strip->currentCreationDraft().fileName == "app");
    strip->creationSourceCombo()->setCurrentIndex(0);
    strip->creationNameEdit()->setText("sketch.c");

    h.view->beginIslandCreationPreview(d0.displayTitle, d0.badgeSubtitle, false);
    QApplication::processEvents();

    // Wings hidden for unobstructed World preview while open state preserved; strip floats top-right
    CHECK(!mgr->wing(1)->isVisible());
    CHECK(mgr->isWingOpen(1));
    CHECK(!strip->isEmbeddedMode());
    CHECK(strip->geometry().right() <= h.view->viewport()->width());
    CHECK(h.view->isIslandCreationPreviewActive());

    // Camera zoomed out softly into [0.36, 0.82] band
    const qreal previewScale = h.view->transform().m11();
    CHECK(previewScale >= 0.36 - 0.01 && previewScale <= 0.82 + 0.01);

    // Ghost sits cleanly separated from existing island (no overlap)
    const QPointF gp = h.view->creationGhostPos();
    const QRectF ghostR(gp.x(), gp.y(), GhostIslandItem::kWidth, GhostIslandItem::kHeight);
    CHECK(!ghostR.intersects(h.isl->frameRectScene().adjusted(-80, -80, 80, 80)));

    // Switching source combo to existing unpinned file locks name; switching back re-enables
    const int existIdx = strip->creationSourceCombo()->count() - 1;
    strip->creationSourceCombo()->setCurrentIndex(existIdx);
    CHECK(!strip->creationNameEdit()->isEnabled());
    strip->creationSourceCombo()->setCurrentIndex(0);
    CHECK(strip->creationNameEdit()->isEnabled());

    // Light optional nudge updates ghost pos cleanly
    if (auto* g = h.view->ghostIsland()) {
        g->setPos(gp + QPointF(40.0, 20.0));
        CHECK(h.view->creationGhostPos() == gp + QPointF(40.0, 20.0));
    }

    // Cancel restores exact zoom scale and open wings
    strip->exitCreationMode();
    h.view->endIslandCreationPreview(true, false);
    mgr->setCreationPreviewMuted(false);
    QApplication::processEvents();
    CHECK(!h.view->isIslandCreationPreviewActive());
    CHECK(std::abs(h.view->transform().m11() - zoomedInScale) < 0.02);
    CHECK(mgr->wing(1)->isVisible());

    // 3) Zoomed way out (< 0.36x) zooms gently inward (not jumping above 0.56x)
    h.view->setCameraRect(QRectF(-2500.0, -1800.0, 6200.0, 4200.0));
    CHECK(h.view->transform().m11() < 0.36);
    h.view->beginIslandCreationPreview("sketch.c", "Blank C17 File (.c)", false);
    CHECK(h.view->transform().m11() >= 0.36 - 0.01 && h.view->transform().m11() <= 0.56 + 0.01);
    h.view->endIslandCreationPreview(true, false);
}

void testSvgIconFactory() {
    QTemporaryDir tmp;
    CHECK(tmp.isValid());

    // Minimal Lucide-style SVG using currentColor
    const QByteArray plusSvg =
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"24\" height=\"24\" viewBox=\"0 0 24 24\" "
        "fill=\"none\" stroke=\"currentColor\" stroke-width=\"2\" stroke-linecap=\"round\" stroke-linejoin=\"round\">"
        "<path d=\"M5 12h14\"/><path d=\"M12 5v14\"/></svg>";
    QFile f(tmp.filePath("plus.svg"));
    CHECK(f.open(QIODevice::WriteOnly));
    f.write(plusSvg);
    f.close();

    setUiIconsDir(tmp.path());

    // 1) Reactive RGB tinting from currentColor
    const QColor green("#22c55e");
    const QPixmap pm = makeUiIconPixmap(UiIcon::Plus, green, 16);
    CHECK(!pm.isNull() && pm.devicePixelRatio() >= 2.0);
    const QImage img = pm.toImage().convertToFormat(QImage::Format_ARGB32);
    int tintedPixels = 0;
    for (int y = 0; y < img.height(); ++y) {
        for (int x = 0; x < img.width(); ++x) {
            const QColor px = img.pixelColor(x, y);
            if (px.alpha() > 200) {
                CHECK(std::abs(px.red() - green.red()) <= 8);
                CHECK(std::abs(px.green() - green.green()) <= 8);
                CHECK(std::abs(px.blue() - green.blue()) <= 8);
                ++tintedPixels;
            }
        }
    }
    CHECK(tintedPixels > 10);

    // 2) Partial alpha applied cleanly via QPainter opacity
    QColor semi("#38bdf8");
    semi.setAlpha(128);
    const QImage semiImg = makeUiIconPixmap(UiIcon::Plus, semi, 16).toImage().convertToFormat(QImage::Format_ARGB32);
    int maxAlpha = 0;
    for (int y = 0; y < semiImg.height(); ++y) {
        for (int x = 0; x < semiImg.width(); ++x) {
            maxAlpha = std::max(maxAlpha, semiImg.pixelColor(x, y).alpha());
        }
    }
    CHECK(maxAlpha >= 100 && maxAlpha <= 145);

    // 3) Direct vector paintUiIcon() onto a QImage
    QImage canvas(32, 32, QImage::Format_ARGB32_Premultiplied);
    canvas.fill(Qt::transparent);
    {
        QPainter p(&canvas);
        CHECK(paintUiIcon(&p, UiIcon::Plus, QRectF(4, 4, 24, 24), QColor("#f59e0b")));
    }
    int painted = 0;
    for (int y = 0; y < canvas.height(); ++y) {
        for (int x = 0; x < canvas.width(); ++x) {
            if (canvas.pixelColor(x, y).alpha() > 150) ++painted;
        }
    }
    CHECK(painted > 10);

    // 4) Missing SVG gracefully falls back to QPainter glyph
    const QPixmap fb = makeUiIconPixmap(UiIcon::Settings, QColor("#e2e8f0"), 16);
    CHECK(!fb.isNull());
    CHECK(makeUiIconPixmapByName("does_not_exist", QColor("#e2e8f0"), 16).isNull());

    // Restore default project icons directory and verify all 24 Lucide SVGs + LICENSE load cleanly
    const QString iconsDir = QStringLiteral(CVIZ_SOURCE_DIR) + "/resources/icons/ui";
    setUiIconsDir(iconsDir);
    CHECK(QFileInfo::exists(iconsDir + "/LICENSE"));

    const std::array<UiIcon, 24> allIcons = {
        UiIcon::Plus, UiIcon::Play, UiIcon::Stop, UiIcon::Pause,
        UiIcon::Minimap, UiIcon::World, UiIcon::ViewEye, UiIcon::Fullscreen,
        UiIcon::FullscreenExit, UiIcon::Settings, UiIcon::ChevronLeft, UiIcon::ChevronRight,
        UiIcon::ChevronUp, UiIcon::ChevronDown, UiIcon::ArrowUp, UiIcon::ArrowDown,
        UiIcon::Close, UiIcon::GripVertical, UiIcon::Zap, UiIcon::Check,
        UiIcon::CornerUpLeft, UiIcon::Copy, UiIcon::Trash, UiIcon::Scan,
    };
    for (UiIcon ic : allIcons) {
        const QPixmap rendered = makeUiIconPixmapByName(uiIconName(ic), QColor("#cbd5e1"), 15);
        CHECK(!rendered.isNull());
    }

    // 5) Playback speed cycles 1x -> 2x -> 4x -> 1x (no 0.5x)
    IslandMiniPlayer mp;
    std::vector<double> speeds;
    QObject::connect(&mp, &IslandMiniPlayer::speedChanged, [&](double s) { speeds.push_back(s); });
    mp.updatePlayback(0, 10, false, 1.0);
    mp.cycleSpeed();
    mp.cycleSpeed();
    mp.cycleSpeed();
    CHECK((speeds == std::vector<double>{2.0, 4.0, 1.0}));

    // 6) Clicking/toggling Minimap button immediately re-tints icon between text1 and onAccentStrong
    Theme brightAccentDark;
    brightAccentDark.isDark = true;
    brightAccentDark.colors["text1"] = "#ebdbb2";
    brightAccentDark.colors["accentStrong"] = "#fabd2f";
    brightAccentDark.colors["onAccentStrong"] = "#1d2021";
    IslandActionStrip strip;
    strip.applyTheme(brightAccentDark);
    auto* mapBtn = strip.minimapButton();
    CHECK(mapBtn != nullptr);

    auto avgOpaqueLuminance = [](const QIcon& icon) {
        const QImage im = icon.pixmap(15, 15).toImage().convertToFormat(QImage::Format_ARGB32);
        double sum = 0.0;
        int cnt = 0;
        for (int y = 0; y < im.height(); ++y) {
            for (int x = 0; x < im.width(); ++x) {
                const QColor px = im.pixelColor(x, y);
                if (px.alpha() > 160) {
                    sum += 0.299 * px.red() + 0.587 * px.green() + 0.114 * px.blue();
                    ++cnt;
                }
            }
        }
        return cnt > 0 ? (sum / cnt) : -1.0;
    };

    mapBtn->setChecked(false);
    const double uncheckedLum = avgOpaqueLuminance(mapBtn->icon());
    mapBtn->click(); // toggles to true via user click path
    CHECK(mapBtn->isChecked());
    const double checkedLum = avgOpaqueLuminance(mapBtn->icon());
    CHECK(uncheckedLum > 160.0); // light text1 when unchecked
    CHECK(checkedLum >= 0.0 && checkedLum < 80.0); // dark onAccentStrong when checked
}

void testZoomInAutoFocusIsland() {
    TestHarness h(1440, 900);
    h.settle();

    QPointingDevice mouse("Test Mouse", 97, QInputDevice::DeviceType::Mouse,
                          QPointingDevice::PointerType::Generic,
                          QInputDevice::Capability::Position | QInputDevice::Capability::Scroll,
                          1, 0);

    QStringList focusedIds;
    QObject::connect(h.view, &WorldCanvasView::zoomedInFocusRequested, h.view,
                     [&focusedIds, &h](const QString& iid) {
                         focusedIds.push_back(iid);
                         h.view->setActiveIsland(iid);
                         h.view->fitActiveIsland(false);
                     });

    auto sendWheelZoomIn = [&](const QPointF& viewPt) {
        QWheelEvent ev(viewPt, h.view->viewport()->mapToGlobal(viewPt.toPoint()),
                       QPoint(), QPoint(0, 120), Qt::NoButton, Qt::NoModifier,
                       Qt::NoScrollPhase, false, Qt::MouseEventNotSynthesized, &mouse);
        QApplication::sendEvent(h.view->viewport(), &ev);
        CHECK(ev.isAccepted());
    };

    // 1) Zooming in over empty canvas past 0.90x in World Explore mode must NOT auto-focus
    h.view->setActiveIsland("");
    h.isl->setPos(0, 0);
    h.isl->setFrameSize(QSizeF(580, 400), true);
    h.view->setCameraRect(QRectF(-2000, -1200, 3600, 2250)); // ~0.40x
    h.settle(4);
    const QPointF emptyPt(20.0, 20.0);
    for (int i = 0; i < 12; ++i) {
        sendWheelZoomIn(emptyPt);
    }
    CHECK(h.view->transform().m11() >= 0.95);
    CHECK(focusedIds.isEmpty());
    CHECK(h.view->activeIslandId().isEmpty());

    // 2) Zooming in over a default (580x400) island triggers auto-focus once crossing 0.90x,
    //    and immediate leftover ticks during cooldown do not overshoot into interior zoom.
    h.view->setCameraRect(QRectF(-1500, -900, 3600, 2250)); // ~0.40x centered near island
    h.settle(4);
    const QPointF islCenterView = h.view->mapFromScene(h.isl->frameRectScene().center());
    for (int i = 0; i < 12 && focusedIds.isEmpty(); ++i) {
        sendWheelZoomIn(islCenterView);
    }
    CHECK(focusedIds.size() == 1);
    CHECK(focusedIds.first() == "island-1");
    CHECK(h.view->activeIslandId() == "island-1");

    const qreal contentZoomRightAfterFocus = h.isl->contentZoom();
    const QPointF insideActiveView = h.view->mapFromScene(h.isl->frameRectScene().center());
    sendWheelZoomIn(insideActiveView);
    sendWheelZoomIn(insideActiveView);
    CHECK(std::abs(h.isl->contentZoom() - contentZoomRightAfterFocus) < 1e-6);

    // 3) Large island (1200x800 on 1440x900) triggers via >=55% viewport coverage before 0.92x
    TestHarness hLarge(1440, 900);
    hLarge.settle();
    QStringList largeFocused;
    qreal scaleAtTrigger = 0.0;
    QObject::connect(hLarge.view, &WorldCanvasView::zoomedInFocusRequested, hLarge.view,
                     [&largeFocused, &scaleAtTrigger, &hLarge](const QString& iid) {
                         largeFocused.push_back(iid);
                         scaleAtTrigger = hLarge.view->transform().m11();
                         hLarge.view->setActiveIsland(iid);
                     });
    hLarge.view->setActiveIsland("");
    hLarge.isl->setPos(0, 0);
    hLarge.isl->setFrameSize(QSizeF(1200, 800), true);
    hLarge.view->setCameraRect(QRectF(-1200, -725, 3600, 2250)); // ~0.40x
    hLarge.settle(4);
    const QPointF largeCenterView = hLarge.view->mapFromScene(hLarge.isl->frameRectScene().center());
    for (int i = 0; i < 10 && largeFocused.isEmpty(); ++i) {
        QWheelEvent ev(largeCenterView, hLarge.view->viewport()->mapToGlobal(largeCenterView.toPoint()),
                       QPoint(), QPoint(0, 120), Qt::NoButton, Qt::NoModifier,
                       Qt::NoScrollPhase, false, Qt::MouseEventNotSynthesized, &mouse);
        QApplication::sendEvent(hLarge.view->viewport(), &ev);
    }
    CHECK(largeFocused.size() == 1);
    CHECK(scaleAtTrigger >= 0.80 && scaleAtTrigger < 0.92);

    // 4) Island creation preview suppresses zoom-in auto-focus
    TestHarness hCreate(1440, 900);
    hCreate.settle();
    int createFocusCount = 0;
    QObject::connect(hCreate.view, &WorldCanvasView::zoomedInFocusRequested, hCreate.view,
                     [&createFocusCount](const QString&) { ++createFocusCount; });
    hCreate.view->setActiveIsland("");
    hCreate.isl->setPos(0, 0);
    hCreate.isl->setFrameSize(QSizeF(580, 400), true);
    hCreate.view->beginIslandCreationPreview("sketch.c", "Blank C", false);
    hCreate.view->setCameraRect(QRectF(-1500, -900, 3600, 2250));
    hCreate.settle(4);
    const QPointF createIslPt = hCreate.view->mapFromScene(hCreate.isl->frameRectScene().center());
    for (int i = 0; i < 12; ++i) {
        QWheelEvent ev(createIslPt, hCreate.view->viewport()->mapToGlobal(createIslPt.toPoint()),
                       QPoint(), QPoint(0, 120), Qt::NoButton, Qt::NoModifier,
                       Qt::NoScrollPhase, false, Qt::MouseEventNotSynthesized, &mouse);
        QApplication::sendEvent(hCreate.view->viewport(), &ev);
    }
    CHECK(hCreate.view->transform().m11() >= 0.95);
    CHECK(createFocusCount == 0);
    hCreate.view->endIslandCreationPreview(false, false);
}

void testArm64DocksAndLinuxPortability() {
    // 1) RegistersDock ARM64 rendering, NZCV decoding, and clicking 'pc' -> ripActivated
    RegistersDock regDock;
    QString activatedPc;
    QObject::connect(&regDock, &RegistersDock::ripActivated, &regDock,
                     [&activatedPc](const QString& hex) { activatedPc = hex; });

    TraceStep armStep;
    armStep.step = 3;
    armStep.line = 14;
    armStep.file = "/tmp/bst_demo.c";
    armStep.func = "insert";
    armStep.registers = {
        {"pc", "0x4006b4"},
        {"sp", "0xffffffffe100"},
        {"x29", "0xffffffffe120"},
        {"x30", "0x4006c8"},
        {"x0", "0x2a"},
        {"cpsr", "0x60000000"}, // Z + C flags
    };
    StackFrame armFrame;
    armFrame.func = "insert";
    armFrame.file = "/tmp/bst_demo.c";
    armFrame.line = 14;
    armFrame.rsp = "0xffffffffe100";
    armFrame.rbp = "0xffffffffe120";
    armStep.stack.push_back(armFrame);

    regDock.renderStep(&armStep, nullptr);
    auto* regTbl = regDock.findChild<QTableWidget*>();
    CHECK(regTbl != nullptr);
    CHECK(regTbl->rowCount() == 6);
    CHECK(regTbl->item(0, 0)->text() == "pc");
    CHECK(regTbl->item(1, 0)->text() == "sp");
    CHECK(regTbl->item(2, 0)->text() == "x29");
    CHECK(regTbl->item(3, 0)->text() == "x30");
    CHECK(regTbl->item(4, 0)->text() == "x0");
    CHECK(regTbl->item(4, 2)->text().contains("AAPCS64"));
    CHECK(regTbl->item(5, 0)->text() == "cpsr");
    CHECK(regTbl->item(5, 2)->text() == "Z C");

    emit regTbl->cellClicked(0, 0);
    CHECK(activatedPc == "0x4006b4");

    // 2) CallStackDock shows 'sp=' and 'SP=... FP=...' on ARM64
    CallStackDock csDock;
    csDock.renderStep(&armStep, 0);
    auto* csList = csDock.findChild<QListWidget*>();
    CHECK(csList != nullptr && csList->count() == 1);
    CHECK(csList->item(0)->text().contains("sp=0x..e100"));
    CHECK(csList->item(0)->toolTip().contains("SP=0xffffffffe100"));
    CHECK(csList->item(0)->toolTip().contains("FP=0xffffffffe120"));

    // 3) AsmDock switches header to "ARM64 Instruction" and highlights active 'pc' row
    AsmDock asmDock;
    AsmUnit armUnit;
    armUnit.optLevel = "-O0";
    armUnit.arch = "arm64";
    armUnit.available = true;
    AsmFunction fn;
    fn.name = "insert";
    fn.instructions = {
        {"0x4006a0", "stp x29, x30, [sp, #-32]!", "/tmp/bst_demo.c", 12},
        {"0x4006b4", "bl 400640 <newNode>", "/tmp/bst_demo.c", 14},
    };
    armUnit.functions.push_back(fn);
    asmDock.setTraceAsm("hash-arm64", armUnit, nullptr);
    asmDock.renderStep(&armStep);
    auto* asmStack = asmDock.findChild<QStackedWidget*>();
    CHECK(asmStack != nullptr);
    auto* flatTbl = qobject_cast<QTableWidget*>(asmStack->widget(1));
    CHECK(flatTbl != nullptr);
    CHECK(flatTbl->horizontalHeaderItem(2)->text() == "ARM64 Instruction");
    // Row 0 is function header, row 1 is 0x4006a0, row 2 is 0x4006b4 (active pc gets ▶ marker)
    CHECK(flatTbl->rowCount() == 3);
    CHECK(flatTbl->item(2, 0)->text().contains(QStringLiteral("▶")));

    // 4) AppPaths resolution precedence & first-run workspace seeding
    QTemporaryDir tmpRoot;
    CHECK(tmpRoot.isValid());
    const QDir rootDir(tmpRoot.path());

    // Prefix layout: <prefix>/bin and <prefix>/share/cviz-studio/{themes,resources}
    CHECK(rootDir.mkpath("prefix/bin"));
    CHECK(rootDir.mkpath("prefix/share/cviz-studio/themes"));
    CHECK(rootDir.mkpath("prefix/share/cviz-studio/resources"));
    const QString resolvedPrefix = AppPaths::resolveAssetRoot(
        rootDir.filePath("prefix/bin"), {}, rootDir.filePath("nonexistent_src"));
    CHECK(resolvedPrefix == QDir(rootDir.filePath("prefix/share/cviz-studio")).absolutePath());

    // Portable layout (<appDir>/{themes,resources}) wins over ../share/cviz-studio
    CHECK(rootDir.mkpath("portable/themes"));
    CHECK(rootDir.mkpath("portable/resources"));
    const QString resolvedPortable = AppPaths::resolveAssetRoot(
        rootDir.filePath("portable"), {}, rootDir.filePath("nonexistent_src"));
    CHECK(resolvedPortable == QDir(rootDir.filePath("portable")).absolutePath());

    // Workspace precedence: CLI override wins; portable/installed falls back to XDG cviz-studio/workspace
    const QString cliWs = AppPaths::resolveWorkspaceDir(
        rootDir.filePath("portable"), resolvedPortable, rootDir.filePath("custom_ws"), {}, {});
    CHECK(cliWs == QDir(rootDir.filePath("custom_ws")).absolutePath());

    const QString xdgWs = AppPaths::resolveWorkspaceDir(
        rootDir.filePath("portable"), resolvedPortable, {}, {}, rootDir.filePath("other_dev_src"));
    CHECK(xdgWs.endsWith("/cviz-studio/workspace"));

    // First-run seeding populates an empty workspace from resources/templates and is idempotent
    const QString freshWs = rootDir.filePath("fresh_ws");
    const QString tplDir = QStringLiteral(CVIZ_SOURCE_DIR) + "/resources/templates";
    CHECK(AppPaths::seedWorkspaceIfEmpty(freshWs, tplDir));
    CHECK(QFileInfo::exists(freshWs + "/bst_demo.c"));
    CHECK(!AppPaths::seedWorkspaceIfEmpty(freshWs, tplDir));

    // 5) Real host compile & disassemble smoke test (checks arch stamping + objdump parsing)
    const QString srcPath = rootDir.filePath("smoke.c");
    {
        QFile f(srcPath);
        CHECK(f.open(QIODevice::WriteOnly));
        f.write("int add_two(int a, int b) { return a + b; }\nint main(void) { return add_two(1, 2) - 3; }\n");
    }
    CompilerRunner runner(QStringLiteral(CVIZ_SOURCE_DIR) + "/resources/tracer/unbuf.h", {});
    StopSource stopSrc;
#ifdef Q_OS_WIN
    const QString binPath = rootDir.filePath("smoke_bin.exe");
#else
    const QString binPath = rootDir.filePath("smoke_bin");
#endif
    const CompileOutcome comp = runner.compile({srcPath}, rootDir.path(), binPath, LangStandard::C17, 15000, stopSrc.get_token());
    if (!comp.ok) {
        std::fprintf(stderr, "smoke.c compile failed (cancelled=%d): %s\n",
                     comp.cancelled ? 1 : 0,
                     comp.error ? comp.error->raw.c_str() : "(none)");
    }
    CHECK(comp.ok);
    const AsmUnit hostAsm = runner.disassembleBinary(binPath, {srcPath}, QStringLiteral("-O0"));
    CHECK(hostAsm.available);
    CHECK(hostAsm.arch == CompilerRunner::hostArch());
    CHECK(!hostAsm.functions.empty());
}

void testWindowsCompatibility() {
    // 1) CompilerRunner::parseDiagnostics() with Windows drive paths & CRLF line endings
    const QString winStderr = QStringLiteral(
        "C:\\proj\\main.c:12:5: error: expected ';' before 'return'\r\n"
        "C:/proj/main.c:3:1: fatal error: missing.h: No such file or directory\r\n"
        "C:\\proj\\main.c:7:2: warning: unused variable 'x'\r\n"
    );
    const auto diags = CompilerRunner::parseDiagnostics(winStderr);
    CHECK(diags.size() == 2);
    CHECK(diags[0].line == 12);
    CHECK(diags[0].col == 5);
    CHECK(diags[0].message == "expected ';' before 'return'");
    CHECK(diags[0].file.find("main.c") != std::string::npos);
    CHECK(diags[1].line == 3);
    CHECK(diags[1].col == 1);
    CHECK(diags[1].message == "missing.h: No such file or directory");
    CHECK(diags[1].file.find("main.c") != std::string::npos);

    // 2) WorkspaceManager::resolveSafePath() (via createTargetFromTemplate) rejects Windows reserved names
    QTemporaryDir tmpWs;
    CHECK(tmpWs.isValid());
    WorkspaceManager ws(tmpWs.path(), QStringLiteral(CVIZ_SOURCE_DIR) + "/resources/templates");
    const std::vector<QString> reservedNames = {"CON", "nul.c", "COM1.cpp", "aux", "lpt9.c"};
    for (const QString& badName : reservedNames) {
        QString created;
        QString err;
        const bool ok = ws.createTargetFromTemplate(badName, "blank_c", &created, &err);
        CHECK(!ok);
        CHECK(created.isEmpty());
        CHECK(!err.isEmpty());
    }
    // Dots-only "proj" name must be rejected.
    {
        QString created;
        QString err;
        CHECK(!ws.createTargetFromTemplate("...", "multi_proj", &created, &err));
        CHECK(created.isEmpty());
    }
    // NOTE: trailing-dot "proj" name ("foo.") is currently stripped to "foo" per #11
    // rather than rejected; verify created path has no trailing dot.
    {
        QString created;
        QString err;
        const bool ok = ws.createTargetFromTemplate("foo.", "multi_proj", &created, &err);
        CHECK(ok);
        CHECK(!created.endsWith('.'));
        CHECK(QFileInfo(created).fileName() == "foo");
    }

    // 3) RegistersDock::setTargetAbi("win64") vs "sysv"
    RegistersDock regDock;
    TraceStep x64Step;
    x64Step.step = 1;
    x64Step.line = 10;
    x64Step.file = "/tmp/demo.c";
    x64Step.func = "fn";
    x64Step.registers = {
        {"rip", "0x401000"},
        {"rcx", "0x1"},
        {"rdx", "0x2"},
        {"r8",  "0x3"},
        {"r9",  "0x4"},
        {"rdi", "0x5"},
        {"rsi", "0x6"},
    };
    auto findRegNote = [&regDock](const QString& name) -> QString {
        auto* tbl = regDock.findChild<QTableWidget*>();
        CHECK(tbl != nullptr);
        for (int r = 0; r < tbl->rowCount(); ++r) {
            if (tbl->item(r, 0) && tbl->item(r, 0)->text() == name) {
                return tbl->item(r, 2) ? tbl->item(r, 2)->text() : QString();
            }
        }
        CHECK(false);
        return QString();
    };

    regDock.setTargetAbi("win64");
    regDock.renderStep(&x64Step, nullptr);
    CHECK(findRegNote("rcx") == "Arg 1 (Win64 ABI)");
    CHECK(findRegNote("rdx") == "Arg 2 (Win64 ABI)");
    CHECK(findRegNote("r8")  == "Arg 3 (Win64 ABI)");
    CHECK(findRegNote("r9")  == "Arg 4 (Win64 ABI)");
    CHECK(!findRegNote("rdi").contains("SysV"));
    CHECK(!findRegNote("rsi").contains("SysV"));

    regDock.setTargetAbi("sysv");
    regDock.renderStep(&x64Step, nullptr);
    CHECK(findRegNote("rdi") == "Arg 1 (SysV ABI)");
    CHECK(findRegNote("rsi") == "Arg 2 (SysV ABI)");
    CHECK(findRegNote("rdx") == "Arg 3 (SysV ABI)");
    CHECK(findRegNote("rcx") == "Arg 4 (SysV ABI)");
    CHECK(!findRegNote("r8").contains("Win64"));
    CHECK(!findRegNote("r9").contains("Win64"));
}

void testEndToEndCppStlTrace() {
#ifdef Q_OS_MACOS
    QString dbgExe = QStandardPaths::findExecutable("lldb");
    if (dbgExe.isEmpty() && QFileInfo::exists("/usr/bin/lldb")) {
        dbgExe = QStringLiteral("/usr/bin/lldb");
    }
#else
    const QString dbgExe = QStandardPaths::findExecutable("gdb");
#endif
    const bool hasCpp = !QStandardPaths::findExecutable("clang++").isEmpty() ||
                        !QStandardPaths::findExecutable("g++").isEmpty();
    if (dbgExe.isEmpty() || !hasCpp) {
        return;
    }

    QTemporaryDir tmpDir;
    CHECK(tmpDir.isValid());
    const QString srcPath = tmpDir.filePath("stl_smoke.cpp");
    {
        QFile f(srcPath);
        CHECK(f.open(QIODevice::WriteOnly));
        f.write(
            "#include <memory>\n"
            "#include <string>\n"
            "#include <vector>\n"
            "struct StlNode {\n"
            "    int val;\n"
            "    StlNode* next;\n"
            "};\n"
            "int main() {\n"
            "    std::vector<int> nums = {10, 20, 30};\n"
            "    std::string s_short = \"hello\";\n"
            "    std::string s_long = \"long_heap_string_for_sso_test_12345\";\n"
            "    auto root = std::make_unique<StlNode>(StlNode{42, nullptr});\n"
            "    int done = static_cast<int>(nums.size()) + root->val;\n"
            "    return done - 45;\n"
            "}\n"
        );
    }

    const QString root = QStringLiteral(CVIZ_SOURCE_DIR);
#ifdef Q_OS_MACOS
    LldbPythonTracer tracer(
        root + "/resources/tracer/lldb_tracer.py",
        root + "/resources/tracer/unbuf.h",
        root + "/resources/tracer/cviz_cpp_memhook.cpp",
        tmpDir.path()
    );
#else
    GdbPythonTracer tracer(
        root + "/resources/tracer/gdb_tracer.py",
        root + "/resources/tracer/unbuf.h",
        root + "/resources/tracer/cviz_cpp_memhook.cpp",
        tmpDir.path()
    );
#endif

    TraceRequest req;
    req.filePath = srcPath.toStdString();
    req.standard = LangStandard::Cpp20;
    req.maxSteps = 120;
    req.maxNodes = 32;
    req.timeoutMs = 15000;

    StopSource stopSrc;
    const TraceResult res = tracer.trace(req, stopSrc.get_token());
    CHECK(!res.compileError.has_value());
    CHECK(!res.steps.empty());
    CHECK(res.arch == CompilerRunner::hostArch());

    // Verify vector, short/long std::string (libstdc++ or libc++), and unique_ptr graph node extraction.
    bool sawVector = false;
    bool sawShortStr = false;
    bool sawLongStr = false;
    bool sawNode = false;
    for (const auto& st : res.steps) {
        for (const auto& arr : st.arrays) {
            if (arr.name == "nums" && arr.values == std::vector<std::string>{"10", "20", "30"}) {
                sawVector = true;
            }
        }
        if (!st.stack.empty()) {
            const auto& locs = st.stack.front().locals;
            if (auto it = locs.find("s_short"); it != locs.end() && it->second == "\"hello\"") {
                sawShortStr = true;
            }
            if (auto it = locs.find("s_long"); it != locs.end() &&
                it->second == "\"long_heap_string_for_sso_test_12345\"") {
                sawLongStr = true;
            }
        }
        for (const auto& [addr, node] : st.graph.nodes) {
            (void)addr;
            if (node.type.find("StlNode") != std::string::npos &&
                node.findField("val") == std::optional<std::string>("42")) {
                sawNode = true;
            }
        }
    }
    if (!(sawVector && sawShortStr && sawLongStr && sawNode)) {
        std::fprintf(stderr,
                     "STL trace diagnostic: steps=%zu arch=%s abi=%s truncated=%d "
                     "sawVector=%d sawShortStr=%d sawLongStr=%d sawNode=%d\n",
                     res.steps.size(), res.arch.c_str(), res.abi.c_str(),
                     res.truncated ? 1 : 0, sawVector ? 1 : 0, sawShortStr ? 1 : 0,
                     sawLongStr ? 1 : 0, sawNode ? 1 : 0);
        for (size_t i = 0; i < res.steps.size() && i < 12; ++i) {
            const auto& st = res.steps[i];
            std::fprintf(stderr, "  step[%zu] line=%d func=%s event=%s err='%s' arrays=[",
                         i, st.line, st.func.c_str(), st.event.c_str(), st.errorMsg.c_str());
            for (size_t ai = 0; ai < st.arrays.size(); ++ai) {
                if (ai > 0) std::fprintf(stderr, ", ");
                std::fprintf(stderr, "%s:[", st.arrays[ai].name.c_str());
                for (size_t vi = 0; vi < st.arrays[ai].values.size(); ++vi) {
                    if (vi > 0) std::fprintf(stderr, ",");
                    std::fprintf(stderr, "%s", st.arrays[ai].values[vi].c_str());
                }
                std::fprintf(stderr, "]");
            }
            std::fprintf(stderr, "] nodes=%zu", st.graph.nodes.size());
            if (!st.stack.empty()) {
                std::fprintf(stderr, " locals={");
                for (const auto& [k, v] : st.stack.front().locals) {
                    std::fprintf(stderr, "%s=%s, ", k.c_str(), v.c_str());
                }
                std::fprintf(stderr, "}");
            }
            std::fprintf(stderr, "\n");
        }
    }
    CHECK(sawVector);
    CHECK(sawShortStr);
    CHECK(sawLongStr);
    CHECK(sawNode);
}

void testTreeSitterHighlightingAndFolding() {
    CodeEditorDock dock;
    auto* ed = dock.editorWidget();
    auto* lex = dock.lexer();
    CHECK(ed != nullptr);
    CHECK(lex != nullptr);

    // 1) Verify every style ID 0..StyleCount-1 has a non-empty description & all 21 themes apply cleanly
    for (int s = 0; s < TreeSitterCppLexer::StyleCount; ++s) {
        CHECK(!lex->description(s).isEmpty());
    }
    CHECK(lex->description(TreeSitterCppLexer::StyleCount).isEmpty());

    ThemeManager tm(
        QStringLiteral(CVIZ_SOURCE_DIR) + "/themes",
        QStringLiteral(CVIZ_SOURCE_DIR) + "/resources/style.qss.in"
    );
    CHECK(!tm.availableThemes().isEmpty());
    for (const Theme& t : tm.availableThemes()) {
        dock.applyTheme(t);
        CHECK(lex->font(TreeSitterCppLexer::LineComment).italic());
        CHECK(lex->font(TreeSitterCppLexer::BlockComment).italic());
        CHECK(lex->font(TreeSitterCppLexer::DirectiveComment).bold());
        CHECK(!lex->font(TreeSitterCppLexer::Keyword).bold());
    }

    // Verify margin heat (140) and inline annotation (160) offsets remain isolated
    CHECK(ed->SendScintilla(QsciScintillaBase::SCI_MARGINGETSTYLEOFFSET) == 140L);
    CHECK(ed->SendScintilla(QsciScintillaBase::SCI_ANNOTATIONGETSTYLEOFFSET) == 160L);

    auto styleAtSubstr = [ed](const QString& needle, int offsetWithin = 0) -> int {
        const QByteArray raw = ed->text().toUtf8();
        const QByteArray target = needle.toUtf8();
        const qsizetype pos = raw.indexOf(target);
        CHECK(pos >= 0);
        return static_cast<int>(ed->SendScintilla(
            QsciScintillaBase::SCI_GETSTYLEAT,
            static_cast<unsigned long>(pos + offsetWithin)
        ));
    };

    // 2) Full C++20 token classification, directives, format specifiers, escapes, UTF-8 alignment & folding
    const QString cppSrc = QString::fromUtf8(
        "#include <vector>\n"
        "#define MAX_NODES 64\n"
        "// @cviz layout binary\n"
        "/* multi-line\n"
        "   block comment with çğıöşü */\n"
        "struct Node {\n"
        "  int val;\n"
        "  Node* next;\n"
        "};\n"
        "int make_node(Node* n) {\n"
        "  std::vector<int> xs;\n"
        "  xs.push_back(42);\n"
        "  // normal line comment: çğıöşü\n"
        "  const char* braceStr = \"{\";\n"
        "  if (n != nullptr && true) {\n"
        "    printf(\"val=%d\\n\", n->val);\n"
        "  } else {\n"
        "    return static_cast<int>(MAX_NODES);\n"
        "  }\n"
        "  return 0;\n"
        "}\n"
    );
    dock.loadTargetFiles("ts_cpp", {{"/tmp/demo.cpp", cppSrc}});
    ed->recolor();

    CHECK(lex->languageMode() == TreeSitterCppLexer::LanguageMode::Cpp);
    CHECK(styleAtSubstr("#include") == TreeSitterCppLexer::PreProcessor);
    CHECK(styleAtSubstr("<vector>") == TreeSitterCppLexer::String);
    CHECK(styleAtSubstr("#define") == TreeSitterCppLexer::PreProcessor);
    CHECK(styleAtSubstr("MAX_NODES") == TreeSitterCppLexer::Macro);
    CHECK(styleAtSubstr("64") == TreeSitterCppLexer::Number);
    CHECK(styleAtSubstr("// @cviz") == TreeSitterCppLexer::LineComment);
    CHECK(styleAtSubstr("@cviz layout binary") == TreeSitterCppLexer::DirectiveComment);
    CHECK(styleAtSubstr("/* multi-line") == TreeSitterCppLexer::BlockComment);
    CHECK(styleAtSubstr("struct Node") == TreeSitterCppLexer::Keyword);
    CHECK(styleAtSubstr("Node* next") == TreeSitterCppLexer::Type);
    CHECK(styleAtSubstr("make_node(") == TreeSitterCppLexer::Function);
    CHECK(styleAtSubstr("std::vector") == TreeSitterCppLexer::Namespace);
    CHECK(styleAtSubstr("::vector") == TreeSitterCppLexer::Operator);
    CHECK(styleAtSubstr("vector<int>") == TreeSitterCppLexer::Type);
    CHECK(styleAtSubstr("push_back(") == TreeSitterCppLexer::Function);
    CHECK(styleAtSubstr("42") == TreeSitterCppLexer::Number);
    CHECK(styleAtSubstr("// normal") == TreeSitterCppLexer::LineComment);
    // Token after multi-byte Turkish UTF-8 text must still align on exact byte offsets
    CHECK(styleAtSubstr("const char*") == TreeSitterCppLexer::Keyword);
    CHECK(styleAtSubstr("nullptr") == TreeSitterCppLexer::Number);
    CHECK(styleAtSubstr("true") == TreeSitterCppLexer::Number);
    CHECK(styleAtSubstr("printf(") == TreeSitterCppLexer::Function);
    CHECK(styleAtSubstr("val=%d") == TreeSitterCppLexer::String);
    CHECK(styleAtSubstr("%d") == TreeSitterCppLexer::FormatSpecifier);
    CHECK(styleAtSubstr("\\n") == TreeSitterCppLexer::EscapeSequence);
    CHECK(styleAtSubstr("->val") == TreeSitterCppLexer::Operator);
    CHECK(styleAtSubstr("->val", 2) == TreeSitterCppLexer::Field);
    CHECK(styleAtSubstr("static_cast") == TreeSitterCppLexer::Keyword);

    // AST-based code folding checks
    constexpr int kBase = QsciScintillaBase::SC_FOLDLEVELBASE;
    constexpr int kHeader = QsciScintillaBase::SC_FOLDLEVELHEADERFLAG;
    constexpr int kMask = QsciScintillaBase::SC_FOLDLEVELNUMBERMASK;
    auto foldAt = [ed](int line) -> int {
        return static_cast<int>(ed->SendScintilla(
            QsciScintillaBase::SCI_GETFOLDLEVEL,
            static_cast<unsigned long>(line)
        ));
    };
    // Line 3: multi-line `/* ...` comment opens a fold header
    CHECK((foldAt(3) & kHeader) != 0);
    // Line 5: `struct Node {` opens a fold header, line 6 is deeper
    CHECK((foldAt(5) & kHeader) != 0);
    CHECK((foldAt(6) & kMask) == kBase + 1);
    // Line 9: `int make_node(Node* n) {` opens a fold header
    CHECK((foldAt(9) & kHeader) != 0);
    // Line 13: `const char* braceStr = "{";` has `{` inside string -> MUST NOT open a fold!
    CHECK((foldAt(13) & kHeader) == 0);
    CHECK((foldAt(14) & kMask) == kBase + 1);
    // Line 14 (`if (...) {`) opens nested fold; line 16 (`} else {`) drops back and opens else fold
    CHECK((foldAt(14) & kHeader) != 0);
    CHECK((foldAt(15) & kMask) == kBase + 2);
    CHECK((foldAt(16) & kHeader) != 0);
    CHECK((foldAt(16) & kMask) == kBase + 1);
    CHECK((foldAt(17) & kMask) == kBase + 2);

    // 3) Context-aware C vs C++ switching (.c, .cpp, .h)
    CHECK(TreeSitterCppLexer::detectLanguageForFile("/tmp/a.c", {"/tmp/a.c"}, "int x;") ==
          TreeSitterCppLexer::LanguageMode::C);
    CHECK(TreeSitterCppLexer::detectLanguageForFile("/tmp/a.h", {"/tmp/a.c", "/tmp/a.h"}, "struct S { int x; };") ==
          TreeSitterCppLexer::LanguageMode::C);
    CHECK(TreeSitterCppLexer::detectLanguageForFile("/tmp/a.h", {"/tmp/main.cpp", "/tmp/a.h"}, "struct S { int x; };") ==
          TreeSitterCppLexer::LanguageMode::Cpp);
    CHECK(TreeSitterCppLexer::detectLanguageForFile("/tmp/a.h", {"/tmp/a.h"}, "namespace demo { class X {}; }") ==
          TreeSitterCppLexer::LanguageMode::Cpp);

    dock.loadTargetFiles("ts_c", {{"/tmp/plain.c", "int main(void) {\n  int new = 1;\n  return new;\n}\n"}});
    ed->recolor();
    CHECK(lex->languageMode() == TreeSitterCppLexer::LanguageMode::C);
    CHECK(styleAtSubstr("new = 1") == TreeSitterCppLexer::Default);

    // 4) CxxCodeEditor smart auto-pair suppression inside comments/strings vs active in code
    dock.loadTargetFiles("ts_pair", {{"/tmp/pair.cpp", "// comment \nint x = ;\n"}});
    ed->recolor();
    ed->setCursorPosition(0, 11);
    QKeyEvent lparenInComment(QEvent::KeyPress, Qt::Key_ParenLeft, Qt::NoModifier, "(");
    QApplication::sendEvent(ed, &lparenInComment);
    CHECK(ed->text(0).trimmed() == "// comment ("); // no auto-inserted ')'

    ed->setCursorPosition(1, 8);
    QKeyEvent lparenInCode(QEvent::KeyPress, Qt::Key_ParenLeft, Qt::NoModifier, "(");
    QApplication::sendEvent(ed, &lparenInCode);
    CHECK(ed->text(1).trimmed() == "int x = ();"); // auto-inserted ')'
}

void testFileManagementOperations() {
    QTemporaryDir tmpWs;
    CHECK(tmpWs.isValid());
    const QString tplDir = QStringLiteral(CVIZ_SOURCE_DIR) + "/resources/templates";
    WorkspaceManager ws(tmpWs.path(), tplDir);

    int externalModCount = 0;
    QObject::connect(&ws, &WorkspaceManager::fileModifiedExternally, [&externalModCount]() {
        ++externalModCount;
    });

    // 1) Standalone target rename: normal, .c -> .cpp, case-only, and invalid/reserved rejections
    QString createdC;
    QString err;
    CHECK(ws.createTargetFromTemplate("demo.c", "blank_c", &createdC, &err));
    CHECK(QFileInfo::exists(createdC));

    QString renamedC;
    CHECK(ws.renameTarget(createdC, "alpha", &renamedC, &err)); // omits ext -> keeps .c
    CHECK(QFileInfo(renamedC).fileName() == "alpha.c");
    CHECK(!QFileInfo::exists(createdC));
    CHECK(QFileInfo::exists(renamedC));

    // Case-only rename (alpha.c -> Alpha.c)
    QString casedC;
    CHECK(ws.renameTarget(renamedC, "Alpha.c", &casedC, &err));
    CHECK(QFileInfo(casedC).fileName() == "Alpha.c");
    CHECK(QFileInfo::exists(casedC));

    // Extension switch (.c -> .cpp)
    QString switchedCpp;
    CHECK(ws.renameTarget(casedC, "alpha_cpp.cpp", &switchedCpp, &err));
    CHECK(QFileInfo(switchedCpp).fileName() == "alpha_cpp.cpp");
    CHECK(QFileInfo::exists(switchedCpp));

    // Reject invalid/reserved/bad-extension/collision names
    CHECK(!ws.renameTarget(switchedCpp, "CON.c", nullptr, &err));
    CHECK(!ws.renameTarget(switchedCpp, "notes.txt", nullptr, &err));
    CHECK(!ws.renameTarget(switchedCpp, "sub/file.c", nullptr, &err));
    CHECK(!ws.renameTarget(switchedCpp, ".hidden.c", nullptr, &err));

    QString secondC;
    CHECK(ws.createTargetFromTemplate("other.c", "blank_c", &secondC, &err));
    CHECK(!ws.renameTarget(switchedCpp, "other.c", nullptr, &err));

    // 2) Multi-file project folder rename + internal header rename with #include rewrite
    QString projDir;
    CHECK(ws.createTargetFromTemplate("my_list", "multi_proj", &projDir, &err));
    CHECK(ws.isProjectFolder(projDir));
    CHECK(ws.setActiveTarget(projDir));

    QString renamedProj;
    CHECK(ws.renameTarget(projDir, "queue_proj", &renamedProj, &err));
    CHECK(QFileInfo(renamedProj).fileName() == "queue_proj");
    CHECK(ws.isProjectFolder(renamedProj));
    CHECK(ws.activeTarget() == renamedProj);

    const QString oldHeader = QDir(renamedProj).filePath("list_helper.h");
    const QString mainFile = QDir(renamedProj).filePath("main.c");
    const QString helperC = QDir(renamedProj).filePath("list_helper.c");
    CHECK(QFileInfo::exists(oldHeader));

    QString newHeader;
    QStringList updatedSiblings;
    CHECK(ws.renameProjectFile(renamedProj, oldHeader, "queue_ops.h", true, &newHeader, &updatedSiblings, &err));
    CHECK(QFileInfo(newHeader).fileName() == "queue_ops.h");
    CHECK(updatedSiblings.size() == 2);
    CHECK(ws.readFileContent(mainFile).contains("#include \"queue_ops.h\""));
    CHECK(!ws.readFileContent(mainFile).contains("#include \"list_helper.h\""));
    CHECK(ws.readFileContent(helperC).contains("#include \"queue_ops.h\""));

    // 3) Add & delete files inside project (including starter content & last-source guard)
    QString addedHeader;
    CHECK(ws.createProjectFile(renamedProj, "node_types.h", &addedHeader, &err));
    CHECK(ws.readFileContent(addedHeader).startsWith("#pragma once"));

    QString addedSource;
    CHECK(ws.createProjectFile(renamedProj, "node_types.c", &addedSource, &err));
    CHECK(ws.readFileContent(addedSource).contains("#include \"node_types.h\""));

    CHECK(ws.deleteProjectFile(renamedProj, addedSource, &err));
    CHECK(ws.deleteProjectFile(renamedProj, helperC, &err));
    // Now main.c is the only compilable source file -> cannot delete or rename to .h!
    CHECK(!ws.canDeleteProjectFile(renamedProj, mainFile));
    CHECK(!ws.deleteProjectFile(renamedProj, mainFile, &err));
    CHECK(!ws.renameProjectFile(renamedProj, mainFile, "main.h", false, nullptr, nullptr, &err));

    // Pump event loop past watcher debounce -> zero false external-edit notifications
    QEventLoop waitLoop;
    QTimer::singleShot(180, &waitLoop, &QEventLoop::quit);
    waitLoop.exec();
    CHECK(externalModCount == 0);

    // 4) InlineNameEditor live visual validation & commit/block behavior
    InlineNameEditor inlineEd;
    QString committedVal;
    int cancelCount = 0;
    QObject::connect(&inlineEd, &InlineNameEditor::committed, [&committedVal](const QString& v) {
        committedVal = v;
    });
    QObject::connect(&inlineEd, &InlineNameEditor::cancelled, [&cancelCount]() {
        ++cancelCount;
    });

    inlineEd.beginEdit(
        "list_helper.h",
        true,
        [&ws, &renamedProj, &newHeader](const QString& cand) -> QString {
            QString vErr;
            return ws.validateProjectFileRename(renamedProj, newHeader, cand, nullptr, &vErr) ? QString() : vErr;
        }
    );
    CHECK(inlineEd.selectedText() == "list_helper");
    CHECK(!inlineEd.isInvalid());

    // Invalid extension turns editor invalid and blocks Enter commit
    inlineEd.setText("bad.txt");
    CHECK(inlineEd.isInvalid());
    QKeyEvent enterBad(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
    QApplication::sendEvent(&inlineEd, &enterBad);
    CHECK(inlineEd.isEditing());
    CHECK(committedVal.isEmpty());

    // Valid name clears invalid state and commits on Enter
    inlineEd.setText("queue_v2.h");
    CHECK(!inlineEd.isInvalid());
    QKeyEvent enterOk(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
    QApplication::sendEvent(&inlineEd, &enterOk);
    CHECK(!inlineEd.isEditing());
    CHECK(committedVal == "queue_v2.h");

    // 5) CodeEditorDock incremental tab updates + TreeSitter language mode update
    CodeEditorDock dock;
    dock.loadTargetFiles(
        ws.displayName(renamedProj),
        {{mainFile, ws.readFileContent(mainFile)}, {newHeader, ws.readFileContent(newHeader)}},
        true
    );
    CHECK(dock.lexer()->languageMode() == TreeSitterCppLexer::LanguageMode::C);
    const QString renamedCppMain = QDir(renamedProj).filePath("main.cpp");
    dock.applyProjectFileRenamed(mainFile, renamedCppMain, {});
    CHECK(dock.currentFilePath() == renamedCppMain);
    CHECK(dock.lexer()->languageMode() == TreeSitterCppLexer::LanguageMode::Cpp);

    const QString extraH = QDir(renamedProj).filePath("extra.hpp");
    dock.applyProjectFileAdded(extraH, "#pragma once\n\n");
    CHECK(dock.currentFilePath() == extraH);
    dock.applyProjectFileRemoved(extraH);
    CHECK(dock.currentFilePath() != extraH);

    // 6) Delete standalone file and project folder targets
    CHECK(ws.deleteTarget(switchedCpp, &err));
    CHECK(!QFileInfo::exists(switchedCpp));
    CHECK(ws.deleteTarget(renamedProj, &err));
    CHECK(!QFileInfo::exists(renamedProj));
}

void testPairedProjectTabsAndReorder() {
    QTemporaryDir tmpProj;
    CHECK(tmpProj.isValid());
    const QDir projDir(tmpProj.path());
    const QString mainC = QFileInfo(projDir.filePath("main.c")).absoluteFilePath();
    const QString queueC = QFileInfo(projDir.filePath("queue.c")).absoluteFilePath();
    const QString queueH = QFileInfo(projDir.filePath("queue.h")).absoluteFilePath();
    const QString stackC = QFileInfo(projDir.filePath("stack.c")).absoluteFilePath();
    const QString stackH = QFileInfo(projDir.filePath("stack.h")).absoluteFilePath();
    const QString typesH = QFileInfo(projDir.filePath("types.h")).absoluteFilePath();

    CodeEditorDock dock;
    dock.loadTargetFiles(
        "p_pair/ (project)",
        {
            {mainC, "int main(void) { return 0; }\n"},
            {queueC, "#include \"queue.h\"\nint q_push(int x) { return x; }\n"},
            {queueH, "#pragma once\nint q_push(int x);\n"},
            {stackC, "#include \"stack.h\"\nint s_push(int x) { return x; }\n"},
            {stackH, "#pragma once\nint s_push(int x);\n"},
            {typesH, "#pragma once\ntypedef struct { int v; } Pair;\n"},
        },
        true
    );

    // 1) 6 files collapse into 4 visual tabs: [main.c] [queue.c|.h] [stack.c|.h] [types.h]
    CHECK(dock.visualTabCount() == 4);
    CHECK(dock.fileTabBar()->count() == 4);
    CHECK(dock.fileTabBar()->isMovable());
    CHECK(dock.slotOrderKeys() == QStringList({"main", "queue", "stack", "types"}));
    CHECK(dock.currentFilePath() == mainC);

    // 2) Partner pill exists on paired tabs (queue=1, stack=2) and not on unpaired (main=0, types=3)
    CHECK(dock.fileTabBar()->tabButton(0, QTabBar::RightSide) == nullptr);
    auto* queuePill = qobject_cast<QPushButton*>(dock.fileTabBar()->tabButton(1, QTabBar::RightSide));
    auto* stackPill = qobject_cast<QPushButton*>(dock.fileTabBar()->tabButton(2, QTabBar::RightSide));
    CHECK(queuePill != nullptr);
    CHECK(stackPill != nullptr);
    CHECK(dock.fileTabBar()->tabButton(3, QTabBar::RightSide) == nullptr);
    CHECK(queuePill->text() == ".h");

    // Clicking partner pill flips straight to queue.h in 1 click, pill updates to ".c"
    queuePill->click();
    CHECK(dock.currentFilePath() == queueH);
    CHECK(queuePill->text() == ".c");

    // Alt+O helper toggles back to queue.c and again to queue.h
    CHECK(dock.toggleHeaderSource());
    CHECK(dock.currentFilePath() == queueC);
    CHECK(queuePill->text() == ".h");
    CHECK(dock.toggleHeaderSource());
    CHECK(dock.currentFilePath() == queueH);

    // 3) Drag-reorder tabs via QTabBar::moveTab() updates slotOrderKeys & emits projectTabOrderChanged
    QStringList lastEmittedOrder;
    QObject::connect(&dock, &CodeEditorDock::projectTabOrderChanged, [&lastEmittedOrder](const QStringList& keys) {
        lastEmittedOrder = keys;
    });
    dock.fileTabBar()->moveTab(2, 1); // move stack before queue -> main, stack, queue, types
    CHECK(dock.slotOrderKeys() == QStringList({"main", "stack", "queue", "types"}));
    CHECK(lastEmittedOrder == QStringList({"main", "stack", "queue", "types"}));

    // Clicking queue's pill AFTER drag-reordering still flips queue (no stale index capture!)
    queuePill->click();
    CHECK(dock.currentFilePath() == queueC);

    // 4) Renaming one half of a pair splits it; renaming the other half re-pairs them
    const QString fifoH = QFileInfo(projDir.filePath("fifo.h")).absoluteFilePath();
    const QString fifoC = QFileInfo(projDir.filePath("fifo.c")).absoluteFilePath();
    dock.applyProjectFileRenamed(queueH, fifoH, {});
    CHECK(dock.visualTabCount() == 5); // queue.c and fifo.h are now separate tabs
    dock.applyProjectFileRenamed(queueC, fifoC, {});
    CHECK(dock.visualTabCount() == 4); // fifo.c + fifo.h automatically re-paired!

    // 5) Persisting & restoring custom slot order via AppSettingsStore (isolated from user's ~/.config)
    QTemporaryDir tmpCfg;
    CHECK(tmpCfg.isValid());
    QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, tmpCfg.path());
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, tmpCfg.path());

    const QString testProjKey = "__cviz_unit_test_tab_order__";
    const QStringList savedOrder = {"types", "stack", "main", "queue"};
    AppSettingsStore::saveProjectTabOrder(testProjKey, savedOrder);
    const QStringList loadedOrder = AppSettingsStore::loadProjectTabOrder(testProjKey);
    CHECK(loadedOrder == savedOrder);

    dock.loadTargetFiles(
        "p_pair/ (project)",
        {
            {mainC, "int main(void) { return 0; }\n"},
            {queueC, "int q(void) { return 0; }\n"},
            {queueH, "#pragma once\n"},
            {stackC, "int s(void) { return 0; }\n"},
            {stackH, "#pragma once\n"},
            {typesH, "#pragma once\n"},
        },
        true,
        loadedOrder
    );
    CHECK(dock.slotOrderKeys() == savedOrder);
    AppSettingsStore::removeProjectTabOrder(testProjKey);
    CHECK(AppSettingsStore::loadProjectTabOrder(testProjKey).isEmpty());
}

void testIslandUnpinDoesNotCrash() {
    WorldCanvasView canvas;
    canvas.resize(1200, 800);
    canvas.show();
    QApplication::processEvents();

    auto* i1 = canvas.addOrGetIsland("island-1", "a.c", "/tmp/a.c");
    auto* i2 = canvas.addOrGetIsland("island-2", "b.c", "/tmp/b.c");
    i1->setPos(0, 0);
    i1->setFrameSize(QSizeF(400, 300));
    i2->setPos(460, 0);
    i2->setFrameSize(QSizeF(400, 300));
    canvas.setActiveIsland("island-1");
    canvas.setCameraRect(QRectF(-40, -40, 960, 420));
    QApplication::processEvents();

    int unpinCount = 0;
    QObject::connect(&canvas, &WorldCanvasView::islandUnpinRequested, [&](const QString& id) {
        ++unpinCount;
        canvas.removeIsland(id);
    });

    // Hit the exact center of island-2's X button (tb.right() - 32 + 14, tb.top() + 6 + 13)
    const QRectF tb2 = i2->titleBarSceneRect();
    const QPointF closeCenterScene(tb2.right() - 18.0, tb2.top() + 19.0);
    const QPoint vpPt = canvas.mapFromScene(closeCenterScene);

    // Rapid double-click must remove island-2 cleanly exactly once without UAF crash
    QMouseEvent press1(QEvent::MouseButtonPress, vpPt, vpPt, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QMouseEvent release1(QEvent::MouseButtonRelease, vpPt, vpPt, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    QMouseEvent press2(QEvent::MouseButtonDblClick, vpPt, vpPt, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QMouseEvent release2(QEvent::MouseButtonRelease, vpPt, vpPt, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(canvas.viewport(), &press1);
    QApplication::sendEvent(canvas.viewport(), &release1);
    QApplication::sendEvent(canvas.viewport(), &press2);
    QApplication::sendEvent(canvas.viewport(), &release2);

    CHECK(unpinCount == 1);
    CHECK(canvas.island("island-2") == nullptr);
    CHECK(canvas.island("island-1") != nullptr);
    CHECK(canvas.allIslands().size() == 1);

    // Flush deferred delete under ASan/UBSan to verify clean teardown
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QApplication::processEvents();
    CHECK(canvas.allIslands().size() == 1);
}

void testCompositeIslandAndUiCleanup() {
    // 1) DsIslandItem renders composite Stack + Queue without overlapping nodes or L0/L1 guides.
    QGraphicsScene scene;
    DsIslandItem island("comp-1");
    scene.addItem(&island);

    TraceStep st;
    GraphNode sNode;
    sNode.addr = "0x1000";
    sNode.type = "stack";
    sNode.fields = {{"top", "2"}, {"capacity", "3"}};
    GraphNode qNode;
    qNode.addr = "0x2000";
    qNode.type = "queue";
    qNode.fields = {{"front", "0"}, {"rear", "1"}, {"size", "2"}, {"capacity", "3"}};
    st.graph.roots = {"0x1000", "0x2000"};
    st.graph.nodes["0x1000"] = sNode;
    st.graph.nodes["0x2000"] = qNode;
    st.pointers["0x1000"] = {"main.S"};
    st.pointers["0x2000"] = {"main.Q"};
    st.arrays.push_back({"S->array", "main", {"1", "2", "3"}});
    st.arrays.push_back({"Q->array", "main", {"10", "20", "0"}});

    AppSettings settings;
    const LayoutResult layout = island.applyStep(&st, nullptr, settings, false);
    CHECK(layout.isComposite);
    CHECK(layout.positions.size() == 6);
    CHECK(layout.sectionLabels.size() == 2);

    // No two node rects may overlap.
    std::vector<QRectF> rects;
    for (const auto& [_, pos] : layout.positions) {
        rects.emplace_back(pos.x, pos.y, pos.width, pos.height);
    }
    for (size_t i = 0; i < rects.size(); ++i) {
        for (size_t j = i + 1; j < rects.size(); ++j) {
            CHECK(!rects[i].intersects(rects[j]));
        }
    }

    // No L0/L1 guide pills rendered in composite mode.
    for (const auto* item : island.childItems()) {
        for (const auto* sub : item->childItems()) {
            if (auto* txt = qgraphicsitem_cast<const QGraphicsSimpleTextItem*>(sub)) {
                CHECK(!txt->text().startsWith("L0") && !txt->text().startsWith("L1"));
            }
        }
    }

    // 2) IslandActionStrip View menu has no manual "Layout Mode" submenu.
    IslandActionStrip strip;
    for (auto* menu : strip.findChildren<QMenu*>()) {
        CHECK(menu->title() != "Layout Mode");
        for (auto* act : menu->actions()) {
            CHECK(act->text() != "Layout Mode");
        }
    }

    // 3) SettingsDialog has no "Layout Mode:" row.
    SettingsDialog dlg(settings, LangStandard::Auto, 30, {}, {}, {}, {});
    for (auto* lbl : dlg.findChildren<QLabel*>()) {
        CHECK(lbl->text() != "Layout Mode:");
    }
}

} // namespace

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    setUiIconsDir(QStringLiteral(CVIZ_SOURCE_DIR) + "/resources/icons/ui");
    testDefaultAndAllBottomFit();
    testMaxHorizontalFillAcrossLayouts();
    testSplitDividerTradingAndCodeAutoHeight();
    testNarrowCardAndHugeBottomPrefsNeverCollideWithCode();
    testCloseAllReopenPermutationsAndResizeCycle();
    testAllFourSidesSimultaneouslyAndTopWithTallRight();
    testWindowResizeWithFourWingsAndManualZoom();
    testManualZoomThenToggleWingsAndCompactViewport();
    testConsoleVarsDockAutoSizing();
    testTitlebarDragWithoutActivateAndZoomThreshold();
    testTouchpadPanPinchAndMouseWheel();
    testShortcutManagerAndSettingsTab();
    testExternalStarterTemplates();
    testMacroTimelineMiniPlayer();
    testSpatialIslandCreationPreview();
    testSvgIconFactory();
    testZoomInAutoFocusIsland();
    testArm64DocksAndLinuxPortability();
    testWindowsCompatibility();
    testEndToEndCppStlTrace();
    testTreeSitterHighlightingAndFolding();
    testFileManagementOperations();
    testPairedProjectTabsAndReorder();
    testIslandUnpinDoesNotCrash();
    testCompositeIslandAndUiCleanup();
    std::printf("All layout_tests passed!\n");
    return 0;
}
