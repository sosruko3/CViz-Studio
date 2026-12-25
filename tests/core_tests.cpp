#include "core/AsmParser.hpp"
#include "core/ColorRules.hpp"
#include "core/CostAnalyzer.hpp"
#include "core/DirectivesParser.hpp"
#include "core/IslandPlacementEngine.hpp"
#include "core/LayoutEngine.hpp"
#include "core/StructXRay.hpp"
#include "core/TimelineChapterAnalyzer.hpp"
#include "core/TraceHistoryAnalyzer.hpp"
#include "core/TraceModel.hpp"
#include "core/VirtualSceneBuilder.hpp"

#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <iostream>
#include <map>

using namespace cviz;

namespace {

GraphNode mkNode(const std::string& addr, int val, const std::string& color = "") {
    GraphNode n;
    n.addr = addr;
    n.type = "Node";
    n.fields.push_back({"data", std::to_string(val)});
    if (!color.empty()) {
        n.fields.push_back({"color", color});
    }
    return n;
}

std::map<std::string, NodeSize> makeSizes(const GraphData& g, const AppSettings& s) {
    std::map<std::string, NodeSize> out;
    for (const auto& [addr, node] : g.nodes) {
        out[addr] = estimateNodeSize(node, s);
    }
    return out;
}

void testBinaryInorderLayout() {
    GraphData g;
    g.roots = {"0x2"};
    g.nodes["0x1"] = mkNode("0x1", 10);
    g.nodes["0x2"] = mkNode("0x2", 20);
    g.nodes["0x3"] = mkNode("0x3", 30);
    g.edges = {
        {"0x2", "0x1", "left"},
        {"0x2", "0x3", "right"},
    };

    AppSettings s;
    s.layoutMode = LayoutMode::Auto;
    auto res = LayoutEngine::compute(g, s, makeSizes(g, s));
    assert(res.effectiveMode == LayoutMode::Binary);
    assert(res.positions["0x1"].x < res.positions["0x2"].x);
    assert(res.positions["0x2"].x < res.positions["0x3"].x);
    assert(res.positions["0x2"].level == 0);
    assert(res.positions["0x1"].level == 1);
    assert(res.positions["0x3"].level == 1);
}

void testDllToBstMorphAndHysteresis() {
    AppSettings s;
    s.layoutMode = LayoutMode::Auto;

    GraphData dll;
    dll.roots = {"0x1"};
    dll.nodes["0x1"] = mkNode("0x1", 10);
    dll.nodes["0x2"] = mkNode("0x2", 20);
    dll.nodes["0x3"] = mkNode("0x3", 30);
    dll.nodes["0x4"] = mkNode("0x4", 40);
    dll.edges = {
        {"0x1", "0x2", "right"},
        {"0x2", "0x1", "left"},
        {"0x2", "0x3", "right"},
        {"0x3", "0x2", "left"},
        {"0x3", "0x4", "right"},
        {"0x4", "0x3", "left"},
    };

    auto r1 = LayoutEngine::compute(dll, s, makeSizes(dll, s));
    assert(r1.effectiveMode == LayoutMode::Graph);
    assert(r1.positions["0x1"].y == r1.positions["0x2"].y);
    assert(r1.positions["0x1"].x < r1.positions["0x2"].x);
    assert(r1.positions["0x3"].x < r1.positions["0x4"].x);

    GraphData hybrid;
    hybrid.roots = {"0x2", "0x1"};
    hybrid.nodes = dll.nodes;
    hybrid.edges = {
        {"0x2", "0x1", "left"},
        {"0x2", "0x3", "right"},
        {"0x3", "0x2", "left"},
        {"0x3", "0x4", "right"},
        {"0x4", "0x3", "left"},
    };
    auto r2 = LayoutEngine::compute(hybrid, s, makeSizes(hybrid, s), r1.effectiveMode);
    assert(r2.effectiveMode == LayoutMode::Binary);
    assert(r2.positions.size() == 4);

    GraphData partialReverse;
    partialReverse.roots = {"0x2"};
    partialReverse.nodes = dll.nodes;
    partialReverse.edges = {
        {"0x1", "0x2", "right"},
        {"0x2", "0x1", "left"},
        {"0x2", "0x3", "right"},
        {"0x3", "0x4", "right"},
    };
    auto r3 = LayoutEngine::compute(partialReverse, s, makeSizes(partialReverse, s), LayoutMode::Binary);
    assert(r3.effectiveMode == LayoutMode::Binary);

    GraphData bst;
    bst.roots = {"0x2"};
    bst.nodes = dll.nodes;
    bst.edges = {
        {"0x2", "0x1", "left"},
        {"0x2", "0x3", "right"},
        {"0x3", "0x4", "right"},
    };
    auto r4 = LayoutEngine::compute(bst, s, makeSizes(bst, s), r3.effectiveMode);
    assert(r4.effectiveMode == LayoutMode::Binary);
    assert(r4.positions["0x1"].x < r4.positions["0x2"].x);
    assert(r4.positions["0x2"].x < r4.positions["0x3"].x);
}

void testNaryAndVirtualHeap() {
    GraphData trie;
    trie.roots = {"0x1"};
    trie.nodes["0x1"] = mkNode("0x1", 0);
    trie.nodes["0x2"] = mkNode("0x2", 1);
    trie.nodes["0x3"] = mkNode("0x3", 2);
    trie.edges = {
        {"0x1", "0x2", "children[0]"},
        {"0x1", "0x3", "children[2]"},
    };
    AppSettings s;
    auto rTrie = LayoutEngine::compute(trie, s, makeSizes(trie, s));
    assert(rTrie.effectiveMode == LayoutMode::Nary);
    assert(rTrie.positions["0x2"].x < rTrie.positions["0x3"].x);

    TraceStep step;
    step.arrays.push_back({"heap", "main", {"10", "20", "30", "40"}});
    StackFrame f;
    f.func = "main";
    f.locals["size"] = "3";
    step.stack.push_back(f);

    auto vh = buildVirtualHeapGraph(step);
    assert(vh.has_value());
    assert(vh->activeLen == 3);
    assert(vh->graph.nodes.size() == 3);
    assert(vh->graph.edges.size() == 2);
}

void testColorRules() {
    GraphNode r = mkNode("0x1", 40, "'R'");
    GraphNode b = mkNode("0x2", 20, "'B'");
    AppSettings s;
    auto c1 = evaluateColorRules(r, s.colorRules);
    auto c2 = evaluateColorRules(b, s.colorRules);
    assert(c1.has_value() && *c1 == "#ef4444");
    assert(c2.has_value() && *c2 == "#334155");

    std::vector<ColorRule> numRules = {{"data", ">=", "40", "#10b981"}};
    assert(evaluateColorRules(r, numRules).has_value());
    assert(!evaluateColorRules(b, numRules).has_value());
}

void testDirectivesParser() {
    const std::string code = R"(
        // @cviz layout multiarray
        // @cviz link slots.index -> dense #38bdf8
        // @cviz link erase -> slots #fbbf24
        // @cviz color isEnd == 1 #10b981
        // @cviz primary key
        // @cviz hide parent, prev
        int x = 0; // not a directive
    )";
    auto parsed = DirectivesParser::parseText(code);
    assert(parsed.layoutMode == LayoutMode::MultiArray);
    assert(parsed.primaryField == "key");
    assert(parsed.hiddenEdges.size() == 2);
    assert(parsed.colorRules.size() == 1);
    assert(parsed.indexLinkRules.size() == 2);
    assert(parsed.indexLinkRules[0].sourceArray == "slots");
    assert(parsed.indexLinkRules[0].sourceField == "index");
    assert(parsed.indexLinkRules[0].targetArray == "dense");
    assert(parsed.indexLinkRules[1].sourceField.empty());
    assert(parsed.indexLinkRules[1].targetArray == "slots");
}

void testMilestone2VirtualScenes() {
    AppSettings s;
    s.layoutMode = LayoutMode::Auto;

    // 1. Array with i/j index markers
    {
        TraceStep st;
        st.arrays.push_back({"nums", "main", {"5", "2", "9", "1"}});
        StackFrame f;
        f.func = "main";
        f.locals["i"] = "1";
        f.locals["pivot"] = "3";
        st.stack.push_back(f);

        auto vs = buildVirtualScene(st, s);
        assert(vs.has_value() && vs->precomputedLayout.has_value());
        assert(vs->precomputedLayout->effectiveMode == LayoutMode::Array);
        assert(vs->pointers["arr:nums:1"].size() == 1);
        assert(vs->pointers["arr:nums:3"].size() == 1);
    }

    // 2. Stack with top = 1, capacity = 4 -> slots 2, 3 dimmed
    {
        TraceStep st;
        st.arrays.push_back({"s->array", "main", {"10", "25", "0", "0"}});
        StackFrame f;
        f.func = "main";
        f.locals["top"] = "1";
        f.locals["capacity"] = "4";
        st.stack.push_back(f);

        auto vs = buildVirtualScene(st, s);
        assert(vs.has_value() && vs->precomputedLayout.has_value());
        assert(vs->precomputedLayout->effectiveMode == LayoutMode::Stack);
        assert(vs->precomputedLayout->dimmedNodes.contains("stack:s->array:2"));
        assert(vs->precomputedLayout->dimmedNodes.contains("stack:s->array:3"));
        assert(!vs->precomputedLayout->dimmedNodes.contains("stack:s->array:1"));
        assert(vs->precomputedLayout->positions["stack:s->array:3"].y < vs->precomputedLayout->positions["stack:s->array:0"].y);
    }

    // 3. Circular Queue wrap-around (front=3, rear=1 in cap=4 -> slot 2 is inactive, wrap edge added)
    {
        TraceStep st;
        st.arrays.push_back({"queue", "main", {"40", "50", "0", "30"}});
        StackFrame f;
        f.func = "main";
        f.locals["front"] = "3";
        f.locals["rear"] = "1";
        st.stack.push_back(f);

        auto vs = buildVirtualScene(st, s);
        assert(vs.has_value() && vs->precomputedLayout.has_value());
        assert(vs->precomputedLayout->effectiveMode == LayoutMode::Queue);
        assert(vs->precomputedLayout->dimmedNodes.contains("queue:queue:2"));
        assert(!vs->precomputedLayout->dimmedNodes.contains("queue:queue:0"));
        assert(!vs->precomputedLayout->dimmedNodes.contains("queue:queue:3"));
        assert(vs->precomputedLayout->edges.size() == 1);
        assert(vs->precomputedLayout->edges[0].isIndexLink);
    }

    // 4. HashTable chaining (buckets[i] -> next)
    {
        TraceStep st;
        st.graph.roots = {"0xA", "0xB"};
        st.graph.nodes["0xA"] = mkNode("0xA", 11);
        st.graph.nodes["0xB"] = mkNode("0xB", 21);
        st.graph.edges.push_back({"0xA", "0xB", "next"});
        st.pointers["0xA"] = {"main.buckets[1]"};

        auto vs = buildVirtualScene(st, s);
        assert(vs.has_value() && vs->precomputedLayout.has_value());
        assert(vs->precomputedLayout->effectiveMode == LayoutMode::HashTable);
        assert(vs->precomputedLayout->positions.contains("bucket:0"));
        assert(vs->precomputedLayout->positions.contains("bucket:1"));
        assert(vs->precomputedLayout->positions["0xA"].x > vs->precomputedLayout->positions["bucket:1"].x);
        assert(vs->precomputedLayout->positions["0xB"].x > vs->precomputedLayout->positions["0xA"].x);
    }

    // 5. Grid2D with (r, c) cursor
    {
        TraceStep st;
        GridSlice g;
        g.name = "grid";
        g.scope = "main";
        g.rows = 2;
        g.cols = 3;
        g.values = {{"1", "2", "3"}, {"4", "5", "6"}};
        st.grids.push_back(std::move(g));
        StackFrame f;
        f.func = "main";
        f.locals["r"] = "1";
        f.locals["c"] = "2";
        st.stack.push_back(f);

        auto vs = buildVirtualScene(st, s);
        assert(vs.has_value() && vs->precomputedLayout.has_value());
        assert(vs->precomputedLayout->effectiveMode == LayoutMode::Grid2D);
        assert(vs->precomputedLayout->positions.size() == 6);
        assert(vs->pointers["grid:grid:1:2"].size() == 1);
    }

    // 6. MultiArray Slot Map (slots.index -> dense, erase -> slots)
    {
        TraceStep st;
        StructArraySlice slots;
        slots.name = "slots";
        slots.scope = "main";
        slots.elementType = "Slot";
        slots.elements = {
            {{{"index", "0"}, {"gen", "1"}}},
            {{{"index", "1"}, {"gen", "2"}}},
        };
        st.structArrays.push_back(std::move(slots));
        st.arrays.push_back({"dense", "main", {"100", "200"}});
        st.arrays.push_back({"erase", "main", {"0", "1"}});

        AppSettings smSettings = s;
        smSettings.indexLinkRules = {
            {"slots", "index", "dense", "#38bdf8"},
            {"erase", "", "slots", "#fbbf24"},
        };

        auto vs = buildVirtualScene(st, smSettings);
        assert(vs.has_value() && vs->precomputedLayout.has_value());
        assert(vs->precomputedLayout->effectiveMode == LayoutMode::MultiArray);
        assert(vs->precomputedLayout->positions.size() == 6);
        assert(vs->precomputedLayout->edges.size() == 4);
    }

    // 7. Wrapper Stack *s struct (0 edges, 0 nullEdges) + s->array auto-detects vertical Stack!
    {
        TraceStep st;
        GraphNode wrapper;
        wrapper.addr = "0x404010";
        wrapper.type = "Stack";
        wrapper.fields = {{"capacity", "4"}, {"top", "1"}, {"array", "0x404050"}};
        st.graph.roots = {"0x404010"};
        st.graph.nodes["0x404010"] = wrapper;
        st.arrays.push_back({"s->array", "main", {"10", "20", "0", "0"}});

        auto vs = buildVirtualScene(st, s);
        assert(vs.has_value() && vs->precomputedLayout.has_value());
        assert(vs->precomputedLayout->effectiveMode == LayoutMode::Stack);
        assert(vs->precomputedLayout->positions.size() == 4);
    }

    // 8. Empty tree after Binary mode does NOT hijack to helper array keys[]
    {
        TraceStep st;
        st.arrays.push_back({"keys", "main", {"40", "20", "60"}});
        auto vs = buildVirtualScene(st, s, LayoutMode::Binary);
        assert(!vs.has_value());
    }

    // 9. Wide numbers in Array mode never overlap horizontally
    {
        TraceStep st;
        st.arrays.push_back({"nums", "main", {"-1960487111", "-926298084"}});
        auto vs = buildVirtualScene(st, s);
        assert(vs.has_value() && vs->precomputedLayout.has_value());
        const auto& p0 = vs->precomputedLayout->positions["arr:nums:0"];
        const auto& p1 = vs->precomputedLayout->positions["arr:nums:1"];
        assert(p0.x + p0.width < p1.x);
    }
}

void testMilestone3CoreAnalyzers() {
    // 1. AsmParser: handles both llvm-objdump (; comments) and GNU objdump, filters CRT
    const std::string rawObjdump = R"(
/tmp/bin: file format elf64-x86-64

Disassembly of section .text:

0000000000401000 <_start>:
; _start():
  401000:      endbr64

0000000000401120 <add>:
; add():
; /home/dev/demo.c:1
  401120:      push rbp
  401121:      mov rbp, rsp
; /home/dev/demo.c:2 (discriminator 1)
  401124:      mov eax, dword ptr [rbp - 0x4]
  401127:      ret
)";
    AsmUnit asmUnit = AsmParser::parseObjdump(rawObjdump, {"/home/dev/demo.c"}, "-O0");
    assert(asmUnit.available);
    assert(asmUnit.functions.size() == 1);
    assert(asmUnit.functions[0].name == "add");
    assert(asmUnit.functions[0].instructions.size() == 4);
    assert(asmUnit.functions[0].instructions[2].line == 2);
    auto hitAddr = AsmParser::findByAddress(asmUnit, "0x0000000000401124");
    assert(hitAddr.has_value() && hitAddr->funcIdx == 0 && hitAddr->insnIdx == 2);
    auto hitLine = AsmParser::findByLine(asmUnit, "/home/dev/demo.c", 2);
    assert(hitLine.size() == 2);

    // 1b. AsmParser: Mach-O ARM64 leading-underscore stripping, stub section & SDK header filtering
    const std::string rawMachO = R"(
/tmp/cviz_bin: file format mach-o arm64

Disassembly of section __TEXT,__text:

0000000100000400 <_helper>:
; /Applications/Xcode.app/Contents/Developer/SDKs/MacOSX.sdk/usr/include/stdio.h:10
 100000400:      nop
; /Users/dev/demo.c:3
 100000404:      add w0, w0, #1
 100000408:      ret

0000000100000410 <_main>:
; /Users/dev/demo.c:7
 100000410:      bl 0x100000400 <_helper>
; /Users/dev/demo.c:8
 100000414:      ret

Disassembly of section __TEXT,__stubs:

0000000100000500 <_printf>:
; /Users/dev/demo.c:9
 100000500:      br x16
)";
    AsmUnit machUnit = AsmParser::parseObjdump(rawMachO, {"/Users/dev/demo.c"}, "-O0");
    assert(machUnit.available);
    assert(machUnit.functions.size() == 2);
    assert(machUnit.functions[0].name == "helper");
    assert(machUnit.functions[1].name == "main");
    assert(machUnit.functions[0].instructions[0].line == 0);
    assert(machUnit.functions[0].instructions[1].line == 3);
    auto machAddr = AsmParser::findByAddress(machUnit, "0x100000404");
    assert(machAddr.has_value() && machAddr->funcIdx == 0 && machAddr->insnIdx == 1);
    auto machLine = AsmParser::findByLine(machUnit, "/Users/dev/demo.c", 7);
    assert(machLine.size() == 1 && machLine[0].funcIdx == 1);

    // 2. StructXRay: computes internal + tail padding and optimal field reorder
    StructLayoutInfo badlyPacked;
    badlyPacked.name = "BadNode";
    badlyPacked.totalSize = 24;
    badlyPacked.alignment = 8;
    badlyPacked.fields = {
        {"tag", "char", 0, 1, 1},
        {"next", "BadNode *", 8, 8, 8},
        {"flag", "char", 16, 1, 1},
    };
    StructXRayAnalysis xray = StructXRay::analyze(badlyPacked);
    assert(xray.totalSize == 24);
    assert(xray.fieldBytes == 10);
    assert(xray.paddingBytes == 14);
    assert(xray.optimalTotalSize == 16);
    assert(xray.bytesSaved == 8);
    assert(xray.optimalOrder[0].name == "next");

    // 3. CostAnalyzer: steps, depth, peak heap, leaks, pointer derefs, line heat
    TraceResult tr;
    tr.filePath = "/home/dev/bst.c";
    tr.sourceLines = {
        "Node* makeNode(int v) {",
        "  Node* n = malloc(sizeof(Node));",
        "  n->data = v;",
        "  return *(&n);",
        "}",
    };
    TraceStep s1;
    s1.step = 0; s1.event = "step"; s1.file = "/home/dev/bst.c"; s1.line = 3;
    StackFrame fr1; fr1.func = "makeNode"; fr1.file = "/home/dev/bst.c"; fr1.line = 3;
    StackFrame fr2; fr2.func = "main"; fr2.file = "/home/dev/bst.c"; fr2.line = 10;
    s1.stack.push_back(fr1);
    s1.stack.push_back(fr2);
    s1.memory.liveBytes = 24; s1.memory.peakBytes = 24; s1.memory.totalAllocs = 1;
    TraceStep s2 = s1;
    s2.step = 1; s2.line = 4;
    s2.memory.liveBytes = 48; s2.memory.peakBytes = 48; s2.memory.totalAllocs = 2;
    TraceStep s3;
    s3.step = 2; s3.event = "exit"; s3.file = "/home/dev/bst.c"; s3.line = 4;
    s3.memory.liveBytes = 24; s3.memory.peakBytes = 48; s3.memory.totalAllocs = 2; s3.memory.totalFrees = 1;
    s3.memory.activeLeaks.push_back({"0x405010", 24, "/home/dev/bst.c", 2, 0});
    tr.steps = {s1, s2, s3};

    CostSummary cs = CostAnalyzer::analyze(tr);
    assert(cs.totalSteps == 2);
    assert(cs.maxStackDepth == 2);
    assert(cs.peakHeapBytes == 48);
    assert(cs.leakedCount == 1);
    assert(cs.leakedBytes == 24);
    assert(cs.estPointerDerefs == 2); // line 3: n->data (1), line 4: *(&n) (1)
    assert(cs.hotLines.size() == 2);
    assert(CostAnalyzer::countPointerDerefsInLine("Node *p = a * b; /* p->next */") == 0);
    assert(CostAnalyzer::countPointerDerefsInLine("cur = cur->left->right;") == 2);
}

void testTier1TraceHistoryAnalyzer() {
    AppSettings s;

    // 1. Heap node lifecycle + address reuse isolation
    TraceResult tr;
    tr.filePath = "/home/dev/list.c";
    TraceStep t0;
    t0.step = 0; t0.file = "/home/dev/list.c"; t0.line = 10;
    t0.graph.roots = {"0x405010"};
    t0.graph.nodes["0x405010"] = mkNode("0x405010", 1);

    TraceStep t1 = t0;
    t1.step = 1; t1.line = 12;
    t1.graph.nodes["0x405020"] = mkNode("0x405020", 10);
    t1.graph.edges.push_back({"0x405010", "0x405020", "next"});
    t1.memory.activeLeaks.push_back({"0x405020", 16, "/home/dev/list.c", 11, 1});

    TraceStep t2 = t1;
    t2.step = 2; t2.line = 15;
    t2.graph.nodes["0x405020"] = mkNode("0x405020", 42); // value changed 10 -> 42

    TraceStep t3 = t0; // 0x405020 freed at step 3
    t3.step = 3; t3.line = 18;

    TraceStep t4 = t0; // address 0x405020 reused by a completely new malloc at step 4
    t4.step = 4; t4.line = 22;
    t4.graph.nodes["0x405020"] = mkNode("0x405020", 999);
    t4.graph.edges.push_back({"0x405010", "0x405020", "next"});
    t4.memory.activeLeaks.push_back({"0x405020", 16, "/home/dev/list.c", 22, 4});

    tr.steps = {t0, t1, t2, t3, t4};

    auto hFirst = TraceHistoryAnalyzer::analyzeNodeHistory(tr, s, "0x405020", 2);
    assert(hFirst.has_value());
    assert(hFirst->allocStep == 1);
    assert(hFirst->allocLine == 11);
    assert(hFirst->freeStep == 3);
    assert(hFirst->markers.size() == 3); // Alloc(1), Mutation(2), Free(3)
    assert(hFirst->markers[0].kind == TimelineMarkerKind::Alloc);
    assert(hFirst->markers[1].kind == TimelineMarkerKind::Mutation);
    assert(hFirst->markers[2].kind == TimelineMarkerKind::Free);

    auto hReused = TraceHistoryAnalyzer::analyzeNodeHistory(tr, s, "0x405020", 4);
    assert(hReused.has_value());
    assert(hReused->allocStep == 4);
    assert(hReused->freeStep == -1);
    assert(hReused->markers.size() == 1);

    // 2. Virtual array bucket lifecycle across steps
    TraceResult arrTr;
    TraceStep a0; a0.step = 0; a0.arrays.push_back({"nums", "main", {"5", "10", "20"}});
    TraceStep a1; a1.step = 1; a1.arrays.push_back({"nums", "main", {"5", "77", "20"}});
    arrTr.steps = {a0, a1};
    auto hArr = TraceHistoryAnalyzer::analyzeNodeHistory(arrTr, s, "arr:nums:1", 1);
    assert(hArr.has_value());
    assert(hArr->allocStep == 0);
    assert(hArr->changeSteps.size() == 2); // step 0 (alloc), step 1 (10 -> 77)

    // 3. Shortest root path + direct incoming/outgoing + 2-cycle safety
    GraphData bst;
    bst.roots = {"0x1"};
    bst.nodes["0x1"] = mkNode("0x1", 50);
    bst.nodes["0x2"] = mkNode("0x2", 25);
    bst.nodes["0x3"] = mkNode("0x3", 75);
    bst.nodes["0x4"] = mkNode("0x4", 10);
    bst.nodes["0x5"] = mkNode("0x5", 90);
    bst.edges = {
        {"0x1", "0x2", "left"},
        {"0x1", "0x3", "right"},
        {"0x2", "0x4", "left"},
        {"0x4", "0x2", "prev"}, // 2-cycle back-link
        {"0x3", "0x5", "right"},
    };
    LayoutResult layout = LayoutEngine::compute(bst, s, makeSizes(bst, s));
    SelectionHighlight hl = TraceHistoryAnalyzer::computeNodeHighlight(bst, layout, "0x4");
    assert(hl.presentInCurrentStep);
    assert(hl.brightNodes.contains("0x1"));
    assert(hl.brightNodes.contains("0x2"));
    assert(hl.brightNodes.contains("0x4"));
    assert(!hl.brightNodes.contains("0x3"));
    assert(!hl.brightNodes.contains("0x5"));
    assert(hl.pathEdgeKeys.contains(TraceHistoryAnalyzer::edgeKeyString("0x1", "left", "0x2")));
    assert(hl.pathEdgeKeys.contains(TraceHistoryAnalyzer::edgeKeyString("0x2", "left", "0x4")));
    assert(hl.directEdgeKeys.contains(TraceHistoryAnalyzer::edgeKeyString("0x4", "prev", "0x2")));

    // Absent node stops dimming
    SelectionHighlight absentHl = TraceHistoryAnalyzer::computeNodeHighlight(bst, layout, "0xdead");
    assert(!absentHl.presentInCurrentStep);

    // 4. Edge rewire history
    EdgeHistory eh = TraceHistoryAnalyzer::analyzeEdgeHistory(tr, s, "0x405010", "next", "0x405020", 2);
    assert(eh.lastWiredStep == 1);
    assert(eh.rewireSteps.size() == 3); // step 1 wired, step 3 -> NULL, step 4 rewired
}

void testTimelineChapterAnalyzer() {
    auto mkStep = [](int idx, const std::string& topFunc, std::vector<std::string> callStack, int line, const std::string& ev = "step") {
        TraceStep s;
        s.step = idx;
        s.func = topFunc;
        s.line = line;
        s.event = ev;
        for (const auto& fn : callStack) {
            StackFrame fr;
            fr.func = fn;
            fr.line = line;
            s.stack.push_back(fr);
        }
        return s;
    };

    TraceResult tr;
    tr.steps = {
        mkStep(0, "main", {"main"}, 100),
        mkStep(1, "main", {"main"}, 101),
        mkStep(2, "main", {"main"}, 102),
        mkStep(3, "insert", {"insert", "main"}, 20),
        mkStep(4, "newNode", {"newNode", "insert", "main"}, 10),
        mkStep(5, "insert", {"insert", "main"}, 22),
        mkStep(6, "main", {"main"}, 103), // 1-step bridge between insert calls
        mkStep(7, "insert", {"insert", "main"}, 20),
        mkStep(8, "insert", {"insert", "insert", "main"}, 24),
        mkStep(9, "main", {"main"}, 104), // 1-step bridge between insert calls
        mkStep(10, "insert", {"insert", "main"}, 20),
        mkStep(11, "newNode", {"newNode", "insert", "main"}, 10),
        mkStep(12, "main", {"main"}, 105), // 1-step dispatch sliver before innerP
        mkStep(13, "innerP", {"innerP", "main"}, 50),
        mkStep(14, "innerP", {"innerP", "innerP", "main"}, 52),
        mkStep(15, "freeTree", {"freeTree", "main"}, 70, "sigsegv"),
    };

    const TimelineAnalysis ta = TimelineChapterAnalyzer::analyze(tr);
    assert(ta.chapters.size() == 4);
    assert(ta.chapters[0].funcName == "main" && ta.chapters[0].startStep == 0 && ta.chapters[0].endStep == 2);
    assert(ta.chapters[1].funcName == "insert" && ta.chapters[1].callCount == 3 && ta.chapters[1].startStep == 3 && ta.chapters[1].endStep == 11);
    assert(ta.chapters[2].funcName == "innerP" && ta.chapters[2].startStep == 12 && ta.chapters[2].endStep == 14);
    assert(ta.chapters[3].funcName == "freeTree" && ta.chapters[3].hasCrash);
    assert(ta.crashStep == 15);

    assert(TimelineChapterAnalyzer::prevChapterStep(ta, 8) == 3);
    assert(TimelineChapterAnalyzer::prevChapterStep(ta, 3) == 0);
    assert(TimelineChapterAnalyzer::nextChapterStep(ta, 3) == 12);
    assert(TimelineChapterAnalyzer::stepOverIndex(tr, 3) == 5);
    assert(TimelineChapterAnalyzer::stepOutIndex(tr, 4) == 5);

    // Single-function main-only trace falls back to 1 chapter
    TraceResult mainOnly;
    mainOnly.steps = {
        mkStep(0, "main", {"main"}, 5),
        mkStep(1, "main", {"main"}, 6),
        mkStep(2, "main", {"main"}, 7, "exit"),
    };
    const TimelineAnalysis single = TimelineChapterAnalyzer::analyze(mainOnly);
    assert(single.chapters.size() == 1 && single.chapters[0].funcName == "main");
}

void testIslandPlacementEngine() {
    auto noOverlap = [](const WorldRect& c, const std::vector<WorldRect>& existing, double gx, double gy) {
        for (const auto& r : existing) {
            const bool ov = c.left() < r.right() + gx - 0.5 &&
                            c.right() + gx - 0.5 > r.left() &&
                            c.top() < r.bottom() + gy - 0.5 &&
                            c.bottom() + gy - 0.5 > r.top();
            if (ov) return false;
        }
        return true;
    };

    // 1. Empty world centers on viewport or returns origin
    PlacementRequest emptyReq;
    const WorldPoint p0 = IslandPlacementEngine::suggestPosition(emptyReq);
    assert(p0.x == 0.0 && p0.y == 0.0);

    // 2. Second island on widescreen goes right of anchor with clean gap
    PlacementRequest r1;
    r1.existingRects = {{0, 0, 580, 400}};
    r1.anchorRect = {0, 0, 580, 400};
    r1.hasAnchor = true;
    r1.viewportRect = {-200, -200, 1600, 1000};
    r1.hasViewport = true;
    const WorldPoint p1 = IslandPlacementEngine::suggestPosition(r1);
    assert(p1.x >= 580.0 + 90.0 - 0.5);
    assert(noOverlap({p1.x, p1.y, 580, 400}, r1.existingRects, 90.0, 115.0));

    // 3. Multi-island 2D cluster stays compact rather than growing into an endless line
    std::vector<WorldRect> cluster = {{0, 0, 580, 400}};
    for (int i = 0; i < 5; ++i) {
        PlacementRequest req;
        req.existingRects = cluster;
        req.anchorRect = cluster.front();
        req.hasAnchor = true;
        req.viewportRect = {-1000, -800, 2800, 1900};
        req.hasViewport = true;
        const WorldPoint pt = IslandPlacementEngine::suggestPosition(req);
        const WorldRect placed{pt.x, pt.y, 580, 400};
        assert(noOverlap(placed, cluster, 90.0, 115.0));
        cluster.push_back(placed);
    }
    double maxRight = 0.0;
    for (const auto& r : cluster) maxRight = std::max(maxRight, r.right());
    assert(maxRight < 2100.0); // Clustered in 2D, not 6x wide horizontal row

    // 4. Respects viewport visibility when right side is off-screen
    PlacementRequest visReq;
    visReq.existingRects = {{0, 0, 580, 400}};
    visReq.anchorRect = {0, 0, 580, 400};
    visReq.hasAnchor = true;
    visReq.viewportRect = {-800, -100, 1450, 700}; // right pocket (670..1250) is mostly off-screen
    visReq.hasViewport = true;
    const WorldPoint pVis = IslandPlacementEngine::suggestPosition(visReq);
    assert(pVis.x < 0.0); // Chooses open left pocket visible in viewport
}

void testArm64ObjdumpParsing() {
    const std::string arm64Objdump = R"(
cviz_bin:     file format elf64-littleaarch64

Disassembly of section .text:

00000000004006a0 <insert>:
insert():
/tmp/bst_demo.c:12
  4006a0:       stp     x29, x30, [sp, #-32]!
  4006a4:       mov     x29, sp
/tmp/bst_demo.c:13
  4006a8:       str     x0, [sp, #24]
  4006ac:       ldr     x8, [sp, #24]
  4006b0:       cbnz    x8, 4006bc <insert+0x1c>
/tmp/bst_demo.c:14
  4006b4:       bl      400640 <newNode>
  4006bc:       ldp     x29, x30, [sp], #32
  4006c0:       ret

00000000004006c4 <main>:
; /tmp/bst_demo.c:25
  4006c4:       stp     x29, x30, [sp, #-16]!
  4006c8:       mov     w0, #0x0
  4006cc:       ldp     x29, x30, [sp], #16
  4006d0:       ret
)";

    const AsmUnit unit = AsmParser::parseObjdump(arm64Objdump, {"/tmp/bst_demo.c"}, "-O0");
    assert(unit.available);
    assert(unit.functions.size() == 2);
    assert(unit.functions[0].name == "insert");
    assert(unit.functions[0].instructions.size() == 8);
    assert(unit.functions[0].instructions[0].addrHex == "0x4006a0");
    assert(unit.functions[0].instructions[0].line == 12);
    assert(unit.functions[0].instructions[2].line == 13);
    assert(unit.functions[1].name == "main");
    assert(unit.functions[1].instructions.size() == 4);
    assert(unit.functions[1].instructions[0].line == 25);

    const auto byPc = AsmParser::findByAddress(unit, "0x00000000004006b4");
    assert(byPc.has_value());
    assert(byPc->funcIdx == 0 && byPc->insnIdx == 5);
}

void testPeCoffObjdumpParsing() {
    const std::string peObjdump = R"(
cviz_bin.exe:     file format pei-x86-64

Disassembly of section .text:

0000000140001000 <mainCRTStartup>:
C:\msys64\ucrt64\include\stdio.h:42
   140001000:   sub    rsp, 0x28
   140001004:   call   140001450 <main>

0000000140001100 <__main>:
   140001100:   ret

0000000140001120 <___chkstk_ms>:
   140001120:   ret

0000000140001140 <__mingw_init>:
   140001140:   ret

0000000140001200 <unrelatedHelper>:
C:\other\demo.c:20
   140001200:   mov    eax, 0x1
   140001205:   ret

0000000140001450 <main>:
main():
C:\Users\Dev\demo.c:12
   140001450:   push   rbp
   140001451:   mov    rbp, rsp
C:\dir\file.c:12:5
C:/users/dev/demo.c:13 (discriminator 1)
   140001454:   mov    ecx, 0x1
C:\msys64\ucrt64\include\stdio.h:42
   140001459:   call   140002000 <puts>
C:\Program Files (x86)\App\demo.c:14
   14000145e:   mov    eax, 0x0
C:\other\demo.c:20
   140001463:   nop
   140001464:   pop    rbp
   140001465:   ret
)";

    const AsmUnit unit = AsmParser::parseObjdump(
        peObjdump,
        {R"(C:\Users\Dev\demo.c)", R"(C:\Program Files (x86)\App\demo.c)"},
        "-O0"
    );
    assert(unit.available);
    // All 4 MinGW CRT wrappers and unrelatedHelper (C:\other\demo.c:20) must be skipped.
    assert(unit.functions.size() == 1);
    const AsmFunction& mainFn = unit.functions[0];
    assert(mainFn.name == "main");
    assert(mainFn.instructions.size() == 8);

    // Ensure "C:\dir\file.c:12:5" was NOT parsed as a fake instruction at 0xc.
    assert(!AsmParser::findByAddress(unit, "0xc").has_value());
    for (const auto& insn : mainFn.instructions) {
        assert(insn.addrHex != "0xc");
    }

    assert(mainFn.instructions[0].addrHex == "0x140001450");
    assert(mainFn.instructions[0].line == 12);
    assert(mainFn.instructions[2].addrHex == "0x140001454");
    assert(mainFn.instructions[2].line == 13);

    // System header line inside main() must be cleared out.
    assert(mainFn.instructions[3].addrHex == "0x140001459");
    assert(mainFn.instructions[3].file.empty());
    assert(mainFn.instructions[3].line == 0);

    // Path containing "(x86)" must survive trailing-annotation stripping.
    assert(mainFn.instructions[4].addrHex == "0x14000145e");
    assert(mainFn.instructions[4].line == 14);
    assert(mainFn.instructions[4].file == "C:/Program Files (x86)/App/demo.c");

    // Case-insensitive & mixed-slash lookup.
    const auto hit12 = AsmParser::findByLine(unit, "c:/users/dev/demo.c", 12);
    assert(hit12.size() == 2);
    assert(hit12[0].funcIdx == 0 && hit12[0].insnIdx == 0);
    assert(hit12[1].funcIdx == 0 && hit12[1].insnIdx == 1);

    const auto hit13 = AsmParser::findByLine(unit, R"(C:\USERS\DEV\DEMO.C)", 13);
    assert(hit13.size() == 1);
    assert(hit13[0].insnIdx == 2);

    const auto hit14 = AsmParser::findByLine(unit, "c:/program files (x86)/app/demo.c", 14);
    assert(hit14.size() == 1);
    assert(hit14[0].insnIdx == 4);

    // Unrelated parent directory sharing basename must NOT match.
    const auto hitOther = AsmParser::findByLine(unit, R"(C:\Users\Dev\demo.c)", 20);
    assert(hitOther.empty());
}

void testDirectivesParserPerVar() {
    const std::string code = R"(
        // @cviz layout multiarray
        // @cviz layout Q queue
        // @cviz layout A stack
        // @cviz show vals, tmp
        // @cviz hide prev, vals
    )";
    auto parsed = DirectivesParser::parseText(code);
    assert(parsed.layoutMode == LayoutMode::MultiArray);
    assert(parsed.varLayoutOverrides.size() == 2);
    assert(parsed.varLayoutOverrides["Q"] == LayoutMode::Queue);
    assert(parsed.varLayoutOverrides["A"] == LayoutMode::Stack);
    assert(parsed.shownVars.size() == 2);
    assert(parsed.shownVars[0] == "vals");
    assert(parsed.shownVars[1] == "tmp");
    assert(parsed.hiddenEdges.size() == 2);

    IslandSettings base;
    auto merged = DirectivesParser::applyTo(base, parsed);
    assert(merged.varLayoutOverrides.at("Q") == LayoutMode::Queue);
    assert(merged.shownVars.size() == 2);
}

void testMultiStructureStackAndQueue() {
    // Matches workspace/main/main.c while stepping inside enqueue(q, val) called from main().
    TraceStep st;

    StackFrame fEnqueue;
    fEnqueue.func = "enqueue";
    fEnqueue.args["q"] = "0x2000";
    fEnqueue.args["value"] = "5";

    StackFrame fMain;
    fMain.func = "main";
    fMain.locals["S"] = "0x1000";
    fMain.locals["Q"] = "0x2000";

    // Newest frame first (same order emitted by gdb_tracer.py / lldb_tracer.py).
    st.stack = {fEnqueue, fMain};

    GraphNode sNode;
    sNode.addr = "0x1000";
    sNode.type = "stack";
    sNode.fields = {{"top", "4"}, {"capacity", "5"}, {"array", "0x1100"}};
    GraphNode qNode;
    qNode.addr = "0x2000";
    qNode.type = "queue";
    qNode.fields = {{"front", "0"}, {"rear", "4"}, {"size", "0"}, {"capacity", "5"}, {"array", "0x2100"}};
    st.graph.roots = {"0x1000", "0x2000"};
    st.graph.nodes["0x1000"] = sNode;
    st.graph.nodes["0x2000"] = qNode;
    st.pointers["0x1000"] = {"main.S"};
    st.pointers["0x2000"] = {"enqueue.q", "main.Q"};

    // Tracer emits callee frame arrays BEFORE main's arrays.
    st.arrays.push_back({"q->array", "enqueue", {"0", "0", "0", "0", "0"}});
    st.arrays.push_back({"S->array", "main", {"1", "2", "3", "4", "5"}});
    st.arrays.push_back({"vals", "main", {"1", "2", "3", "4", "5"}});
    st.arrays.push_back({"Q->array", "main", {"0", "0", "0", "0", "0"}});

    AppSettings s;
    auto vs = buildVirtualScene(st, s);
    assert(vs.has_value() && vs->precomputedLayout.has_value());
    const auto& layout = *vs->precomputedLayout;
    assert(layout.isComposite);
    // 5 stack slots + 5 queue slots; vals auto-hidden; q->array deduplicated onto Q->array.
    assert(layout.positions.size() == 10);
    assert(layout.positions.contains("stack:0x1000:array:0"));
    assert(layout.positions.contains("queue:0x2000:array:0"));
    assert(!layout.positions.contains("arr:vals:0"));
    // Stack S stays active; empty Queue Q shows all 5 capacity slots dimmed.
    assert(!layout.dimmedNodes.contains("stack:0x1000:array:4"));
    assert(layout.dimmedNodes.contains("queue:0x2000:array:0"));
    assert(layout.dimmedNodes.contains("queue:0x2000:array:4"));
    // Outermost-first ordering pins Stack S to the LEFT of Queue Q even inside enqueue().
    const auto& sPos = layout.positions.at("stack:0x1000:array:0");
    const auto& qPos = layout.positions.at("queue:0x2000:array:0");
    assert(sPos.x + sPos.width < qPos.x);
    // Section labels keep outermost main names ("Stack: S", "Queue: Q"), not "q->array".
    assert(layout.sectionLabels.size() == 2);
    assert(layout.sectionLabels[0].text == "Stack: S (top=4)");
    assert(layout.sectionLabels[1].text == "Queue: Q (front=0, rear=4)");
    // Headers sit above the pointer badge pill lane (pills occupy y = -24 .. -6).
    assert(layout.sectionLabels[0].y <= -40.0);
    assert(layout.sectionLabels[1].y <= -40.0);

    // Same Stack node IDs persist when aliased as "src" in a helper function.
    TraceStep st2 = st;
    st2.stack[0].func = "stackToQueue";
    st2.pointers["0x1000"] = {"stackToQueue.src"};
    st2.arrays = {{"src->array", "stackToQueue", {"1", "2", "3", "4", "0"}}};
    auto vs2 = buildVirtualScene(st2, s);
    assert(vs2.has_value());
    assert(vs2->precomputedLayout->positions.contains("stack:0x1000:array:0"));
}

void testHelperArrayVisibilityAndOverrides() {
    TraceStep st;
    GraphNode sNode;
    sNode.addr = "0x1000";
    sNode.type = "stack";
    sNode.fields = {{"top", "1"}, {"capacity", "3"}};
    st.graph.roots = {"0x1000"};
    st.graph.nodes["0x1000"] = sNode;
    st.pointers["0x1000"] = {"main.S"};
    st.arrays.push_back({"S->array", "main", {"10", "20", "0"}});
    st.arrays.push_back({"vals", "main", {"1", "2"}});
    st.arrays.push_back({"A", "main", {"7", "8"}});

    AppSettings s;
    // Default: vals and A are auto-hidden because Stack S is present.
    auto vsHidden = buildVirtualScene(st, s);
    assert(vsHidden.has_value() && vsHidden->precomputedLayout.has_value());
    assert(!vsHidden->precomputedLayout->isComposite);
    assert(vsHidden->precomputedLayout->positions.size() == 3);

    // // @cviz show vals -> vals reappears alongside Stack S.
    s.shownVars = {"vals"};
    auto vsShown = buildVirtualScene(st, s);
    assert(vsShown.has_value() && vsShown->precomputedLayout->isComposite);
    assert(vsShown->precomputedLayout->positions.contains("arr:vals:0"));
    assert(!vsShown->precomputedLayout->positions.contains("arr:A:0"));

    // // @cviz layout A stack -> A promotes to a vertical Stack component.
    s.varLayoutOverrides["A"] = LayoutMode::Stack;
    auto vsOverride = buildVirtualScene(st, s);
    assert(vsOverride.has_value() && vsOverride->precomputedLayout->isComposite);
    assert(vsOverride->precomputedLayout->positions.contains("stack:A:0"));

    // // @cviz hide S -> S is hidden.
    s.hiddenEdges = {"S"};
    auto vsHideS = buildVirtualScene(st, s);
    assert(vsHideS.has_value() && !vsHideS->precomputedLayout->positions.contains("stack:0x1000:array:0"));
}

void testMultiPointerAndMixedComposite() {
    TraceStep st;
    // Disconnected Linked List (head) + Binary Tree (root) + Queue (Q)
    st.graph.roots = {"0xL1", "0xT2", "0xQ"};
    st.graph.nodes["0xL1"] = mkNode("0xL1", 1);
    st.graph.nodes["0xL2"] = mkNode("0xL2", 2);
    st.graph.nodes["0xL3"] = mkNode("0xL3", 3);
    st.graph.edges.push_back({"0xL1", "0xL2", "next"});
    st.graph.edges.push_back({"0xL2", "0xL3", "next"});

    st.graph.nodes["0xT1"] = mkNode("0xT1", 10);
    st.graph.nodes["0xT2"] = mkNode("0xT2", 20);
    st.graph.nodes["0xT3"] = mkNode("0xT3", 30);
    st.graph.edges.push_back({"0xT2", "0xT1", "left"});
    st.graph.edges.push_back({"0xT2", "0xT3", "right"});

    GraphNode qNode;
    qNode.addr = "0xQ";
    qNode.type = "queue";
    qNode.fields = {{"front", "0"}, {"rear", "5"}, {"size", "6"}, {"capacity", "6"}};
    st.graph.nodes["0xQ"] = qNode;
    st.pointers["0xL1"] = {"main.head"};
    st.pointers["0xT2"] = {"main.root"};
    st.pointers["0xQ"] = {"main.Q"};
    st.arrays.push_back({"Q->array", "main", {"10", "20", "30", "40", "50", "60"}});

    AppSettings s;
    auto vs = buildVirtualScene(st, s);
    assert(vs.has_value() && vs->precomputedLayout.has_value());
    const auto& layout = *vs->precomputedLayout;
    assert(layout.isComposite);
    assert(layout.positions.size() == 12); // 3 list + 3 tree + 6 queue
    // Linked list nodes sit on the same horizontal row.
    assert(layout.positions.at("0xL1").y == layout.positions.at("0xL2").y);
    assert(layout.positions.at("0xL1").x < layout.positions.at("0xL2").x);
    // BST nodes classify independently as inorder binary tree.
    assert(layout.positions.at("0xT1").x < layout.positions.at("0xT2").x);
    assert(layout.positions.at("0xT2").x < layout.positions.at("0xT3").x);
    assert(layout.positions.at("0xT2").y < layout.positions.at("0xT1").y);
    // Total width exceeds 1000px so at least one component wraps to a second row.
    double minY = 1e9, maxY = -1e9;
    for (const auto& [_, p] : layout.positions) {
        minY = std::min(minY, p.y);
        maxY = std::max(maxY, p.y);
    }
    assert(maxY > minY + 120.0);
}

} // namespace

int main() {
    testBinaryInorderLayout();
    testDllToBstMorphAndHysteresis();
    testNaryAndVirtualHeap();
    testColorRules();
    testDirectivesParser();
    testDirectivesParserPerVar();
    testMilestone2VirtualScenes();
    testMultiStructureStackAndQueue();
    testHelperArrayVisibilityAndOverrides();
    testMultiPointerAndMixedComposite();
    testMilestone3CoreAnalyzers();
    testTier1TraceHistoryAnalyzer();
    testTimelineChapterAnalyzer();
    testIslandPlacementEngine();
    testArm64ObjdumpParsing();
    testPeCoffObjdumpParsing();
    std::cout << "All core_tests passed!\n";
    return 0;
}
