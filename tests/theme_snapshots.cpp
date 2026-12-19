#include "backend/ThemeManager.hpp"
#include "core/StructXRay.hpp"
#include "ui/AsmDock.hpp"
#include "ui/CallStackDock.hpp"
#include "ui/CodeEditorDock.hpp"
#include "ui/CodeHeaderBar.hpp"
#include "ui/ConsoleVarsDock.hpp"
#include "ui/DsIslandItem.hpp"
#include "ui/IconFactory.hpp"
#include "ui/RegistersDock.hpp"
#include "ui/StructXRayDock.hpp"
#include "ui/WingOverlayManager.hpp"
#include "ui/WorldCanvasView.hpp"

#include <QApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMainWindow>
#include <QPixmap>
#include <QTimer>
#include <cstdio>

using namespace cviz;

namespace {

void pump(int ms = 35) {
    QEventLoop loop;
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    loop.exec();
    QApplication::processEvents();
}

} // namespace

int main(int argc, char** argv) {
    QApplication app(argc, argv);

    const QString root = QString::fromUtf8(CVIZ_SOURCE_DIR);
    cviz::setUiIconsDir(root + "/resources/icons/ui");
    const QString outDirPath = (argc > 1) ? QString::fromUtf8(argv[1]) : QStringLiteral("/tmp/cviz_theme_previews");
    QDir().mkpath(outDirPath);

    ThemeManager themes(root + "/themes", root + "/resources/style.qss.in");

    QMainWindow win;
    auto* view = new WorldCanvasView(&win);
    win.setCentralWidget(view);
    win.resize(1280, 800);

    auto* chdr = new CodeHeaderBar(&win);
    auto* code = new CodeEditorDock(&win);
    auto* stack = new CallStackDock(&win);
    auto* conv = new ConsoleVarsDock(&win);
    auto* regs = new RegistersDock(&win);
    auto* asmd = new AsmDock(&win);
    auto* xray = new StructXRayDock(&win);
    view->wings()->setupPanels(stack, regs, code, conv, asmd, xray, chdr);

    // Open standard bottom + right wings to showcase all chrome, buttons, code, canvas, and docks
    view->wings()->setWingOpen(2, true); // Code (Right)
    view->wings()->setWingOpen(0, true); // Call Stack (Bottom)
    view->wings()->setWingOpen(1, true); // Console / Variables (Bottom)
    view->wings()->setWingOpen(3, true); // ASM / Struct X-Ray (Bottom)

    DsIslandItem* isl = view->addOrGetIsland("bst", "bst_demo.c", "/tmp/bst_demo.c");
    view->setActiveIsland("bst");

    const QString sampleCode = QStringLiteral(
        "#include <stdio.h>\n"
        "#include <stdlib.h>\n"
        "\n"
        "typedef struct Node {\n"
        "    int data;\n"
        "    struct Node* left;\n"
        "    struct Node* right;\n"
        "    struct Node* parent;\n"
        "} Node;\n"
        "\n"
        "Node* insert(Node* root, int x) {\n"
        "    if (root == NULL) return newNode(x);\n"
        "    if (x < root->data) {\n"
        "        // Follow left subtree\n"
        "        root->left = insert(root->left, x);\n"
        "    } else {\n"
        "        root->right = insert(root->right, x);\n"
        "    }\n"
        "    return root;\n"
        "}\n"
    );
    code->loadTargetFiles("bst_demo.c", {{"/tmp/bst_demo.c", sampleCode}});
    code->setExecutionLocation("/tmp/bst_demo.c", 15, false);

    TraceStep prevStep;
    prevStep.step = 13;
    prevStep.line = 14;
    prevStep.func = "insert";
    {
        GraphNode n1{"0x404010", "Node", {{"data", "4"}, {"left", "0x404050"}, {"right", "0x404030"}}, {}};
        GraphNode n2{"0x404050", "Node", {{"data", "3"}}, {"left", "right"}};
        GraphNode n3{"0x404030", "Node", {{"data", "10"}, {"parent", "0x404010"}}, {"left", "right"}};
        prevStep.graph.roots = {"0x404010"};
        prevStep.graph.nodes[n1.addr] = n1;
        prevStep.graph.nodes[n2.addr] = n2;
        prevStep.graph.nodes[n3.addr] = n3;
        prevStep.graph.edges = {
            {"0x404010", "0x404050", "left"},
            {"0x404010", "0x404030", "right"},
            {"0x404030", "0x404010", "parent"},
        };
        StackFrame f0;
        f0.func = "insert";
        f0.line = 14;
        f0.rsp = "0x7fffffffe010";
        f0.args["x"] = "15";
        f0.locals["root"] = "0x404030";
        prevStep.stack.push_back(f0);
    }

    TraceStep step = prevStep;
    step.step = 14;
    step.line = 15;
    step.stdoutText = "1\t3\t4\t5\n10\t15\t200\n";
    {
        GraphNode n4{"0x404090", "Node", {{"data", "15"}, {"parent", "0x404030"}}, {"left", "right"}};
        step.graph.nodes[n4.addr] = n4;
        step.graph.nodes["0x404030"].fields.push_back({"right", "0x404090"});
        step.graph.edges.push_back({"0x404030", "0x404090", "right"});
        step.graph.edges.push_back({"0x404090", "0x404030", "parent"});
        step.pointers["main.root"] = {"0x404010"};
        step.pointers["insert.cur"] = {"0x404030"};
        step.pointers["new.node"] = {"0x404090"};
        step.memory.liveBytes = 128;
        step.memory.peakBytes = 128;
        step.memory.activeLeaks = {{"0x404050", 32, "/tmp/bst_demo.c", 11, 5}};
        StackFrame fMain;
        fMain.func = "main";
        fMain.line = 22;
        fMain.rsp = "0x7fffffffe040";
        fMain.locals["root"] = "0x404010";
        step.stack.front().line = 15;
        step.stack.front().args["x"] = "15";
        step.stack.front().locals["root"] = "0x404030";
        step.stack.front().locals["next"] = "0x404090";
        step.stack.front().locals["sentinel"] = "NULL";
        step.stack.push_back(fMain);
    }

    AsmUnit asmUnit;
    asmUnit.available = true;
    AsmFunction af;
    af.name = "insert";
    af.instructions = {
        {"0x401480", "push rbp", "/tmp/bst_demo.c", 12},
        {"0x401484", "mov rax, qword ptr [rbp-8]", "/tmp/bst_demo.c", 15},
        {"0x401488", "call newNode", "/tmp/bst_demo.c", 17},
        {"0x40148d", "ret", "/tmp/bst_demo.c", 19},
    };
    asmUnit.functions.push_back(af);
    asmd->setTraceAsm("demo", asmUnit, &asmUnit);

    AppSettings settings;
    settings.showNulls = true;
    settings.showLevels = true;
    settings.showAddresses = true;
    settings.showPointerTags = true;
    settings.showCostPills = true;

    isl->applyStep(&step, &prevStep, settings, false);
    isl->setStepBadge(14, 42, false, false);
    isl->setCostPill("42 steps • depth 3 • peak 128B • 1 leak", true, true);

    stack->renderStep(&step, 0);
    conv->renderStep(&step, &prevStep, 0, false);
    asmd->renderStep(&step);

    StructLayoutInfo sl;
    sl.name = "Node";
    sl.totalSize = 32;
    sl.alignment = 8;
    sl.fields = {
        {"data", "int", 0, 4, 4},
        {"left", "Node*", 8, 8, 8},
        {"right", "Node*", 16, 8, 8},
        {"parent", "Node*", 24, 8, 8},
    };
    xray->setStructLayouts({{"Node", sl}});

    win.show();
    pump(60);
    view->repositionOverlays();
    view->fitActiveIsland(false);
    pump(60);

    QJsonArray manifest;
    const auto list = themes.availableThemes();
    for (const auto& t : list) {
        themes.setTheme(t.id);
        const auto& cur = themes.currentTheme();
        app.setStyleSheet(themes.renderedQss());
        view->setTheme(cur);
        chdr->applyTheme(cur);
        code->applyTheme(cur);
        stack->applyTheme(cur);
        conv->applyTheme(cur);
        asmd->applyTheme(cur);
        xray->applyTheme(cur);
        regs->applyTheme(cur);
        win.update();
        pump(40);

        const QString pngPath = outDirPath + "/" + cur.id + ".png";
        win.grab().save(pngPath, "PNG");

        QJsonObject obj;
        obj["id"] = cur.id;
        obj["name"] = cur.name;
        obj["isDark"] = cur.isDark;
        obj["png"] = pngPath;
        manifest.append(obj);
    }

    QFile mf(outDirPath + "/manifest.json");
    if (mf.open(QIODevice::WriteOnly)) {
        mf.write(QJsonDocument(manifest).toJson(QJsonDocument::Indented));
    }
    std::printf("Rendered %d theme snapshots to %s\n", static_cast<int>(list.size()), outDirPath.toUtf8().constData());
    return 0;
}
