#include "ui/AppSettingsStore.hpp"
#include "ui/AsmDock.hpp"
#include "ui/CallStackDock.hpp"
#include "ui/CodeEditorDock.hpp"
#include "ui/CodeHeaderBar.hpp"
#include "ui/ConsoleVarsDock.hpp"
#include "ui/DsIslandItem.hpp"
#include "ui/RegistersDock.hpp"
#include "ui/StructXRayDock.hpp"
#include "ui/WingOverlayManager.hpp"
#include "ui/WorldCanvasView.hpp"

#include <QApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QMainWindow>
#include <QTimer>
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

} // namespace

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    testDefaultAndAllBottomFit();
    testNarrowCardAndHugeBottomPrefsNeverCollideWithCode();
    testCloseAllReopenPermutationsAndResizeCycle();
    testAllFourSidesSimultaneouslyAndTopWithTallRight();
    testWindowResizeWithFourWingsAndManualZoom();
    testManualZoomThenToggleWingsAndCompactViewport();
    std::printf("All layout_tests passed!\n");
    return 0;
}
