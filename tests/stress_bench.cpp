#include "backend/ThemeManager.hpp"
#include "core/CostAnalyzer.hpp"
#include "core/LayoutEngine.hpp"
#include "core/TraceHistoryAnalyzer.hpp"
#include "core/TraceModel.hpp"
#include "ui/AsmDock.hpp"
#include "ui/CallStackDock.hpp"
#include "ui/CodeEditorDock.hpp"
#include "ui/CodeHeaderBar.hpp"
#include "ui/ConsoleVarsDock.hpp"
#include "ui/DsIslandItem.hpp"
#include "ui/RegistersDock.hpp"
#include "ui/StructXRayDock.hpp"
#include "ui/WorldCanvasView.hpp"

#include <QApplication>
#include <QElapsedTimer>
#include <QImage>
#include <QPainter>
#include <QProcess>
#include <QFile>
#include <algorithm>
#include <cstdio>
#include <vector>

using namespace cviz;

namespace {

struct Stats {
    double p50 = 0;
    double p95 = 0;
    double max = 0;
};

Stats computeStats(std::vector<double> v) {
    if (v.empty()) return {};
    std::sort(v.begin(), v.end());
    auto at = [&](double q) {
        const size_t idx = std::min(v.size() - 1, static_cast<size_t>(v.size() * q));
        return v[idx];
    };
    return {at(0.50), at(0.95), v.back()};
}

TraceResult buildTreeTrace(int maxNodes, int totalSteps) {
    TraceResult tr;
    tr.filePath = "/tmp/stress_bst.c";
    tr.steps.reserve(static_cast<size_t>(totalSteps));

    for (int s = 0; s < totalSteps; ++s) {
        TraceStep step;
        step.step = s;
        step.file = tr.filePath;
        step.line = 20 + (s % 25);
        step.func = (s % 3 == 0) ? "insert" : "main";
        step.event = (s == totalSteps - 1) ? "exit" : "line";

        StackFrame f0;
        f0.func = "main";
        f0.file = tr.filePath;
        f0.line = 45;
        f0.rsp = "0x7fffffffe100";
        f0.rbp = "0x7fffffffe140";
        step.stack.push_back(f0);

        const int curN = std::clamp(1 + (s * maxNodes) / std::max(1, totalSteps - 1), 1, maxNodes);
        for (int i = 0; i < curN; ++i) {
            const std::string addr = "0x50" + std::to_string(1000 + i * 32);
            GraphNode node;
            node.addr = addr;
            node.type = "Node";
            node.fields.push_back({"data", std::to_string((i * 37 + 13) % 999)});
            step.graph.nodes[addr] = std::move(node);
            if (i > 0) {
                const std::string parent = "0x50" + std::to_string(1000 + ((i - 1) / 2) * 32);
                step.graph.edges.push_back({parent, addr, (i % 2 == 1) ? "left" : "right"});
            }
            step.memory.activeLeaks.push_back({addr, 24, tr.filePath, 18, i});
        }
        step.graph.roots = {"0x501000"};
        step.memory.liveBytes = curN * 24;
        step.memory.liveCount = curN;
        step.memory.peakBytes = maxNodes * 24;
        tr.steps.push_back(std::move(step));
    }
    return tr;
}

void renderHiDpi(QWidget* w, QImage& fb) {
    fb.fill(Qt::transparent);
    QPainter p(&fb);
    p.scale(2.0, 2.0);
    w->render(&p);
}

} // namespace

int main(int argc, char* argv[]) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);

    const QString root = QStringLiteral(CVIZ_SOURCE_DIR);
    ThemeManager themeMgr(root + "/themes", root + "/resources/style.qss.in");
    const Theme theme = themeMgr.currentTheme();

    std::printf("=== CViz Studio Stress Benchmark (2880x1800 @ 2.0x HiDPI, 120Hz budget = 8.33ms) ===\n\n");

    // 1. Core Stress (400 steps, 80 nodes)
    {
        const TraceResult tr = buildTreeTrace(80, 400);
        AppSettings settings;
        settings.layoutMode = LayoutMode::Auto;

        QElapsedTimer t;
        t.start();
        const CostSummary cs = CostAnalyzer::analyze(tr);
        const double costMs = t.nsecsElapsed() / 1e6;

        t.restart();
        const auto hist = TraceHistoryAnalyzer::analyzeNodeHistory(tr, settings, "0x501000", 399);
        const double histMs = t.nsecsElapsed() / 1e6;
        (void)hist;

        const GraphData& g80 = tr.steps.back().graph;
        std::map<std::string, NodeSize> sizes;
        for (const auto& [addr, n] : g80.nodes) sizes[addr] = estimateNodeSize(n, settings);
        std::vector<double> layoutTimes;
        for (int i = 0; i < 60; ++i) {
            t.restart();
            auto res = LayoutEngine::compute(g80, settings, sizes);
            (void)res;
            layoutTimes.push_back(t.nsecsElapsed() / 1e6);
        }
        const auto ls = computeStats(layoutTimes);
        std::printf("[1] Core (400 steps, 80 nodes): CostAnalyzer=%.2fms | History=%.2fms | LayoutEngine p50=%.2fms p95=%.2fms max=%.2fms (totalSteps=%d)\n",
                    costMs, histMs, ls.p50, ls.p95, ls.max, cs.totalSteps);
    }

    // Build shared UI harness (1440x900 logical -> 2880x1800 backing)
    WorldCanvasView view;
    view.setTheme(theme);
    view.resize(1440, 900);
    view.show();

    auto* stack = new CallStackDock(&view);
    auto* regs = new RegistersDock(&view);
    auto* code = new CodeEditorDock(&view);
    auto* conv = new ConsoleVarsDock(&view);
    auto* asmd = new AsmDock(&view);
    auto* xray = new StructXRayDock(&view);
    auto* chdr = new CodeHeaderBar(&view);
    view.wings()->setupPanels(stack, regs, code, conv, asmd, xray, chdr);

    AppSettings settings;
    const TraceResult tr80 = buildTreeTrace(80, 200);
    auto* isl = view.addOrGetIsland("island-1", "stress_80.c", "/tmp/stress_bst.c");
    isl->setFrameSize(QSizeF(600, 520));
    view.setActiveIsland("island-1");

    QImage fb(2880, 1800, QImage::Format_ARGB32_Premultiplied);
    fb.setDevicePixelRatio(1.0);

    // 2. 4x Playback / Step Stress (80 nodes)
    {
        std::vector<double> stepMs, paintMs;
        QElapsedTimer t;
        for (int i = 0; i < 120; ++i) {
            const int idx = std::min(199, 80 + i);
            t.restart();
            isl->applyStep(&tr80.steps[static_cast<size_t>(idx)], &tr80.steps[static_cast<size_t>(idx - 1)], settings, false);
            view.repositionOverlays();
            stepMs.push_back(t.nsecsElapsed() / 1e6);

            t.restart();
            renderHiDpi(&view, fb);
            paintMs.push_back(t.nsecsElapsed() / 1e6);
        }
        const auto ss = computeStats(stepMs);
        const auto ps = computeStats(paintMs);
        std::printf("[2] 4x Step Playback (80 nodes): applyStep p50=%.2fms p95=%.2fms max=%.2fms | Paint@2880x1800 p50=%.2fms p95=%.2fms max=%.2fms\n",
                    ss.p50, ss.p95, ss.max, ps.p50, ps.p95, ps.max);
    }

    // 3. Active Island Drag with All 4 Wings Open (80 nodes)
    {
        view.wings()->setWingOpen(0, true, false);
        view.wings()->setWingOpen(1, true, false);
        view.wings()->setWingOpen(2, true, false);
        view.wings()->setWingOpen(3, true, false);
        view.fitActiveIsland(false);

        std::vector<double> ovlyMs, paintMs;
        QElapsedTimer t;
        for (int i = 0; i < 120; ++i) {
            t.restart();
            isl->setPos((i % 20) * 3.0, (i % 12) * 2.0);
            view.repositionOverlays();
            ovlyMs.push_back(t.nsecsElapsed() / 1e6);

            t.restart();
            renderHiDpi(&view, fb);
            paintMs.push_back(t.nsecsElapsed() / 1e6);
        }
        const auto os = computeStats(ovlyMs);
        const auto ps = computeStats(paintMs);
        std::printf("[3] Drag w/ 3 Wings Open (80 nodes): Ovly p50=%.2fms p95=%.2fms max=%.2fms | Paint@2880x1800 p50=%.2fms p95=%.2fms max=%.2fms\n",
                    os.p50, os.p95, os.max, ps.p50, ps.p95, ps.max);
    }

    // 4. No-Active-Island World Explore Pan + Minimap (6 islands, ~180 nodes)
    {
        view.wings()->collapseAllWings();
        const TraceResult tr30 = buildTreeTrace(30, 30);
        for (int k = 2; k <= 6; ++k) {
            const QString id = QString("island-%1").arg(k);
            auto* extra = view.addOrGetIsland(id, QString("ds_%1.c").arg(k), "/tmp/stress_bst.c");
            extra->setPos((k - 1) * 650.0, ((k % 2) == 0) ? 180.0 : -120.0);
            extra->setFrameSize(QSizeF(540, 380));
            extra->applyStep(&tr30.steps.back(), nullptr, settings, false);
        }
        view.setActiveIsland(QString()); // No active island -> Minimap visible
        view.setMinimapEnabled(true);

        std::vector<double> ovlyMs, paintMs;
        QElapsedTimer t;
        for (int i = 0; i < 120; ++i) {
            t.restart();
            view.centerOn(600.0 + i * 8.0, 120.0 + (i % 15) * 4.0);
            view.repositionOverlays();
            ovlyMs.push_back(t.nsecsElapsed() / 1e6);

            t.restart();
            renderHiDpi(&view, fb);
            paintMs.push_back(t.nsecsElapsed() / 1e6);
        }
        const auto os = computeStats(ovlyMs);
        const auto ps = computeStats(paintMs);
        std::printf("[4] World Explore Pan + Minimap (6 islands, ~230 nodes): Ovly p50=%.2fms p95=%.2fms max=%.2fms | Paint@2880x1800 p50=%.2fms p95=%.2fms max=%.2fms\n",
                    os.p50, os.p95, os.max, ps.p50, ps.p95, ps.max);
    }

    // 5. End-to-End clang + gdb_tracer.py + llvm-objdump (80-node BST)
    {
        const QString srcPath = "/tmp/cviz_stress_bst80.c";
        const QString binPath = "/tmp/cviz_stress_bst80.out";
        const QString outJson = "/tmp/cviz_stress_bst80.json";
        QFile f(srcPath);
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            f.write(
                "#include <stdlib.h>\n"
                "typedef struct Node { int data; struct Node *left, *right; } Node;\n"
                "Node* insert(Node* r, int x) {\n"
                "  if (!r) { Node* n = (Node*)malloc(sizeof(Node)); n->data = x; n->left = n->right = NULL; return n; }\n"
                "  if (x < r->data) r->left = insert(r->left, x); else r->right = insert(r->right, x);\n"
                "  return r;\n"
                "}\n"
                "int main(void) {\n"
                "  Node* root = NULL;\n"
                "  for (int i = 1; i <= 80; ++i) root = insert(root, (i * 37) % 101);\n"
                "  return root ? 0 : 1;\n"
                "}\n"
            );
            f.close();
        }

        QElapsedTimer t;
        t.start();
        QProcess cc;
        cc.start("clang", {"-std=c17", "-O0", "-g", "-include", root + "/resources/tracer/unbuf.h", srcPath, "-o", binPath});
        cc.waitForFinished(10000);
        const double ccMs = t.nsecsElapsed() / 1e6;

        t.restart();
        QProcess gdb;
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert("CVIZ_SRC", srcPath);
        env.insert("CVIZ_OUT", outJson);
        env.insert("CVIZ_STDOUT", "/tmp/cviz_stress_bst80.stdout");
        env.insert("CVIZ_MEMLOG", "/tmp/cviz_stress_bst80.mem");
        env.insert("CVIZ_MAX_STEPS", "400");
        env.insert("CVIZ_MAX_NODES", "80");
        gdb.setProcessEnvironment(env);
        gdb.start("gdb", {"-q", "-batch", "-ex", "source " + root + "/resources/tracer/gdb_tracer.py", binPath});
        gdb.waitForFinished(15000);
        const double gdbMs = t.nsecsElapsed() / 1e6;

        t.restart();
        QProcess obj;
        obj.start("llvm-objdump", {"-d", "-l", "-M", "intel", binPath});
        obj.waitForFinished(5000);
        const double objMs = t.nsecsElapsed() / 1e6;

        const double jsonKb = QFile(outJson).size() / 1024.0;
        std::printf("[5] E2E 80-Node BST Pipeline (capped 400 steps): clang=%.1fms | gdb=%.1fms (%.1f KB JSON) | objdump=%.1fms | total=%.1fms\n",
                    ccMs, gdbMs, jsonKb, objMs, ccMs + gdbMs + objMs);

        for (const QString& p : {srcPath, binPath, outJson, QString("/tmp/cviz_stress_bst80.stdout"), QString("/tmp/cviz_stress_bst80.mem")}) {
            QFile::remove(p);
        }
    }

    return 0;
}
