#include "core/VirtualSceneBuilder.hpp"
#include "core/LayoutHelpers.hpp"

#include <algorithm>
#include <map>
#include <queue>
#include <regex>
#include <set>
#include <unordered_map>
#include <unordered_set>

namespace cviz {

using namespace detail;

namespace {

struct SplitName {
    std::string ownerVar;
    std::string fieldName;
    bool hasOwner = false;
};

struct BuiltComponent {
    LayoutMode kind = LayoutMode::Array;
    std::string displayLabel;
    std::string varName;
    std::string ownerVar;
    std::string shortName;
    std::string statusSummary;
    bool isPlainHelperArray = false;
    bool isPointerGraph = false;
    bool isHeapSingle = false;
    bool explicitlyOverridden = false;
    int frameRank = 0;
    size_t origOrder = 0;

    GraphData graph;
    std::map<std::string, std::vector<std::string>> pointers;
    LayoutResult layout;
};

SplitName splitMemberName(const std::string& name) {
    const size_t arrowPos = name.rfind("->");
    const size_t dotPos = name.rfind('.');
    if (arrowPos != std::string::npos && (dotPos == std::string::npos || arrowPos + 2 > dotPos + 1)) {
        return {name.substr(0, arrowPos), name.substr(arrowPos + 2), true};
    }
    if (dotPos != std::string::npos) {
        return {name.substr(0, dotPos), name.substr(dotPos + 1), true};
    }
    return {"", name, false};
}

std::string stripScopeFromTag(const std::string& tag) {
    const size_t dot = tag.find('.');
    return (dot == std::string::npos) ? tag : tag.substr(dot + 1);
}

bool isWrapperOnlyNode(const TraceStep& step, const std::string& addr) {
    auto it = step.graph.nodes.find(addr);
    if (it == step.graph.nodes.end()) return false;
    if (!it->second.nullEdges.empty()) return false;
    for (const auto& e : step.graph.edges) {
        if (e.from == addr || e.to == addr) return false;
    }
    return true;
}

// Lower stack frame rank = outermost caller (main = 0, callee = 1, ...; globals = -1).
std::unordered_map<std::string, int> buildFrameRanks(const TraceStep& step) {
    std::unordered_map<std::string, int> ranks;
    const int n = static_cast<int>(step.stack.size());
    for (int i = 0; i < n; ++i) {
        const std::string& fn = step.stack[static_cast<size_t>(i)].func;
        const int rank = (n - 1) - i;
        if (!ranks.contains(fn)) ranks[fn] = rank;
    }
    return ranks;
}

int scopeRank(const std::unordered_map<std::string, int>& ranks, const std::string& scope) {
    if (scope.empty() || scope == "global") return -1;
    if (auto it = ranks.find(scope); it != ranks.end()) return it->second;
    return 0;
}

std::string resolveOwnerAddress(
    const TraceStep& step,
    const std::string& scope,
    const SplitName& split
) {
    if (!split.hasOwner || split.ownerVar.empty()) return {};

    const std::string scoped = scope.empty() ? split.ownerVar : (scope + "." + split.ownerVar);
    for (const auto& [addr, tags] : step.pointers) {
        for (const auto& t : tags) {
            if (t == scoped) return addr;
        }
    }
    for (const auto& [addr, tags] : step.pointers) {
        for (const auto& t : tags) {
            if (t == split.ownerVar || stripScopeFromTag(t) == split.ownerVar) return addr;
        }
    }

    // Fallback for synthetic/minimal steps with a single wrapper-only struct node and no pointer tags.
    std::string fallback;
    int matches = 0;
    for (const auto& [addr, node] : step.graph.nodes) {
        if (!isWrapperOnlyNode(step, addr)) continue;
        if (node.findField(split.fieldName).has_value()) {
            fallback = addr;
            ++matches;
        }
    }
    return (matches == 1) ? fallback : std::string{};
}

std::string makeStableIdPrefix(
    const char* kind,
    const std::string& ownerAddr,
    const std::string& fieldName,
    const std::string& fallbackName
) {
    if (!ownerAddr.empty()) {
        return std::string(kind) + ":" + ownerAddr + ":" + fieldName + ":";
    }
    return std::string(kind) + ":" + fallbackName + ":";
}

std::optional<LayoutMode> findVarOverride(
    const std::map<std::string, LayoutMode>& overrides,
    std::initializer_list<std::string> candidates
) {
    if (overrides.empty()) return std::nullopt;
    for (const auto& c : candidates) {
        if (c.empty()) continue;
        if (auto it = overrides.find(c); it != overrides.end()) return it->second;
    }
    for (const auto& c : candidates) {
        if (c.empty()) continue;
        const std::string cl = toLowerAscii(c);
        for (const auto& [k, m] : overrides) {
            if (toLowerAscii(k) == cl) return m;
        }
    }
    return std::nullopt;
}

bool matchesNameSet(
    const std::unordered_set<std::string>& lowerSet,
    std::initializer_list<std::string> candidates
) {
    if (lowerSet.empty()) return false;
    for (const auto& c : candidates) {
        if (!c.empty() && lowerSet.contains(toLowerAscii(c))) return true;
    }
    return false;
}

bool isPointerLayoutMode(LayoutMode m) {
    return m == LayoutMode::Binary || m == LayoutMode::Nary || m == LayoutMode::Graph;
}

const char* modeShortName(LayoutMode m) {
    switch (m) {
        case LayoutMode::Binary: return "Binary Tree";
        case LayoutMode::Nary: return "N-ary Tree";
        case LayoutMode::Heap: return "Heap";
        case LayoutMode::Graph: return "List / Graph";
        case LayoutMode::Array: return "Array";
        case LayoutMode::Stack: return "Stack";
        case LayoutMode::Queue: return "Queue";
        case LayoutMode::HashTable: return "Hash Table";
        case LayoutMode::Grid2D: return "Grid 2D";
        case LayoutMode::MultiArray: return "Multi-Array";
        case LayoutMode::Auto: return "Auto";
    }
    return "Structure";
}

constexpr double kSectionHeaderOffsetY = -48.0;

std::string shortDisplayName(const std::string& fullName, const std::string& ownerVar) {
    if (!ownerVar.empty()) return ownerVar;
    return stripVarPrefix(fullName);
}

BuiltComponent buildArrayComponent(
    const ArraySlice& arr,
    const std::string& ownerAddr,
    const SplitName& split,
    const TraceStep& step
) {
    const auto ints = collectOwnerInts(step, arr.scope, ownerAddr);
    const int n = static_cast<int>(arr.values.size());
    int activeLen = n;
    if (auto sz = findIntByKeys(ints, {"size", "len", "length", "n", "count"})) {
        if (*sz > 0 && *sz <= n) activeLen = *sz;
    }

    BuiltComponent comp;
    comp.kind = LayoutMode::Array;
    comp.varName = arr.name;
    comp.ownerVar = split.ownerVar;
    comp.shortName = shortDisplayName(arr.name, split.ownerVar);
    comp.displayLabel = comp.shortName + " (" + std::to_string(activeLen) + ")";
    comp.statusSummary = "Array: " + comp.shortName + "[0.." + std::to_string(std::max(0, activeLen - 1)) + "]";
    comp.layout.effectiveMode = LayoutMode::Array;

    static constexpr const char* kIndexMarkers[] = {
        "i", "j", "k", "l", "r", "low", "mid", "high", "left", "right", "pivot", "minIdx", "maxIdx", "idx"
    };

    constexpr double cellH = 62.0;
    constexpr double gap = 12.0;
    const std::string idPrefix = makeStableIdPrefix("arr", ownerAddr, split.fieldName, arr.name);

    comp.layout.sectionLabels.push_back({0.0, kSectionHeaderOffsetY, comp.displayLabel});

    double curX = 0.0;
    for (int i = 0; i < n; ++i) {
        const std::string id = idPrefix + std::to_string(i);
        const std::string& val = arr.values[static_cast<size_t>(i)];
        const double cellW = std::clamp(val.size() * 9.5 + 32.0, 74.0, 210.0);

        GraphNode node;
        node.addr = "[" + std::to_string(i) + "]";
        node.type = arr.name;
        node.fields = {{"val", val}, {"idx", std::to_string(i)}};
        comp.graph.nodes[id] = std::move(node);
        comp.graph.roots.push_back(id);

        comp.layout.positions[id] = {curX, 0.0, cellW, cellH, 0};
        curX += cellW + gap;
        if (i >= activeLen) {
            comp.layout.dimmedNodes.insert(id);
        }

        if (ownerAddr.empty()) {
            for (const char* mk : kIndexMarkers) {
                if (auto it = ints.find(mk); it != ints.end() && it->second == i) {
                    comp.pointers[id].push_back(std::string(mk) + "=" + std::to_string(i));
                }
            }
        }
    }

    recomputeBoundsAndLevels(comp.layout);
    return comp;
}

BuiltComponent buildStackComponent(
    const ArraySlice& arr,
    const std::string& ownerAddr,
    const SplitName& split,
    const TraceStep& step
) {
    const auto ints = collectOwnerInts(step, arr.scope, ownerAddr);
    const int n = static_cast<int>(arr.values.size());
    int cap = n;
    if (auto c = findIntByKeys(ints, {"capacity", "cap"})) {
        if (*c > 0 && *c <= n) cap = *c;
    }

    int top = -1;
    if (auto t = findIntByKeys(ints, {"top", "sp"})) {
        top = std::clamp(*t, -1, cap - 1);
    } else if (auto sz = findIntByKeys(ints, {"size", "len", "count"})) {
        top = std::clamp(*sz - 1, -1, cap - 1);
    } else {
        top = cap - 1;
    }

    BuiltComponent comp;
    comp.kind = LayoutMode::Stack;
    comp.varName = arr.name;
    comp.ownerVar = split.ownerVar;
    comp.shortName = shortDisplayName(arr.name, split.ownerVar);
    comp.displayLabel = "Stack: " + comp.shortName + " (top=" + std::to_string(top) + ")";
    comp.statusSummary = "Stack: " + comp.shortName + " • top=" + std::to_string(top) + " / cap=" + std::to_string(cap);
    comp.layout.effectiveMode = LayoutMode::Stack;

    double cellW = 112.0;
    for (int i = 0; i < cap; ++i) {
        cellW = std::max(cellW, std::clamp(arr.values[static_cast<size_t>(i)].size() * 9.5 + 40.0, 112.0, 220.0));
    }
    constexpr double cellH = 52.0;
    constexpr double gap = 10.0;
    const std::string idPrefix = makeStableIdPrefix("stack", ownerAddr, split.fieldName, arr.name);

    comp.layout.sectionLabels.push_back({0.0, kSectionHeaderOffsetY, comp.displayLabel});

    for (int i = 0; i < cap; ++i) {
        const std::string id = idPrefix + std::to_string(i);
        GraphNode node;
        node.addr = "[" + std::to_string(i) + "]";
        node.type = "slot[" + std::to_string(i) + "]";
        node.fields = {{"val", arr.values[static_cast<size_t>(i)]}};
        comp.graph.nodes[id] = std::move(node);
        comp.graph.roots.push_back(id);

        const int rowFromTop = (cap - 1) - i;
        comp.layout.positions[id] = {0.0, rowFromTop * (cellH + gap), cellW, cellH, rowFromTop};

        if (i > top) {
            comp.layout.dimmedNodes.insert(id);
        }
        if (i == top) {
            comp.pointers[id].push_back("top=" + std::to_string(top));
            comp.layout.nodeAccentColors[id] = "#34d399";
        }
    }

    recomputeBoundsAndLevels(comp.layout);
    return comp;
}

BuiltComponent buildQueueComponent(
    const ArraySlice& arr,
    const std::string& ownerAddr,
    const SplitName& split,
    const TraceStep& step
) {
    const auto ints = collectOwnerInts(step, arr.scope, ownerAddr);
    const int n = static_cast<int>(arr.values.size());
    int cap = n;
    if (auto c = findIntByKeys(ints, {"capacity", "cap"})) {
        if (*c > 0 && *c <= n) cap = *c;
    }

    const int front = findIntByKeys(ints, {"front", "head", "f"}).value_or(0);
    const int rear = findIntByKeys(ints, {"rear", "tail", "back", "r"}).value_or(cap - 1);
    const std::optional<int> sizeOpt = findIntByKeys(ints, {"size", "count", "len"});

    BuiltComponent comp;
    comp.kind = LayoutMode::Queue;
    comp.varName = arr.name;
    comp.ownerVar = split.ownerVar;
    comp.shortName = shortDisplayName(arr.name, split.ownerVar);
    comp.displayLabel = "Queue: " + comp.shortName + " (front=" + std::to_string(front) + ", rear=" + std::to_string(rear) + ")";
    comp.statusSummary = "Queue: " + comp.shortName + " • front=" + std::to_string(front) + " rear=" + std::to_string(rear);
    comp.layout.effectiveMode = LayoutMode::Queue;

    constexpr double cellH = 62.0;
    constexpr double gap = 12.0;
    const std::string idPrefix = makeStableIdPrefix("queue", ownerAddr, split.fieldName, arr.name);

    comp.layout.sectionLabels.push_back({0.0, kSectionHeaderOffsetY, comp.displayLabel});

    auto isSlotActive = [&](int idx) -> bool {
        if (sizeOpt.has_value()) {
            if (*sizeOpt <= 0) return false;
            if (*sizeOpt >= cap) return true;
            for (int k = 0; k < *sizeOpt; ++k) {
                if ((front + k) % cap == idx) return true;
            }
            return false;
        }
        if (front < 0 || rear < 0 || front >= cap || rear >= cap) return false;
        if (front <= rear) return idx >= front && idx <= rear;
        return idx >= front || idx <= rear;
    };

    double curX = 0.0;
    for (int i = 0; i < cap; ++i) {
        const std::string id = idPrefix + std::to_string(i);
        const std::string& val = arr.values[static_cast<size_t>(i)];
        const double cellW = std::clamp(val.size() * 9.5 + 34.0, 78.0, 210.0);

        GraphNode node;
        node.addr = "[" + std::to_string(i) + "]";
        node.type = "slot[" + std::to_string(i) + "]";
        node.fields = {{"val", val}};
        comp.graph.nodes[id] = std::move(node);
        comp.graph.roots.push_back(id);

        comp.layout.positions[id] = {curX, 0.0, cellW, cellH, 0};
        curX += cellW + gap;

        if (!isSlotActive(i)) {
            comp.layout.dimmedNodes.insert(id);
        }
        if (i == front && (!sizeOpt.has_value() || *sizeOpt > 0)) {
            comp.pointers[id].push_back("front=" + std::to_string(front));
            comp.layout.nodeAccentColors[id] = "#38bdf8";
        }
        if (i == rear && (!sizeOpt.has_value() || *sizeOpt > 0)) {
            comp.pointers[id].push_back("rear=" + std::to_string(rear));
            comp.layout.nodeAccentColors[id] = "#c084fc";
        }
    }

    if (front >= 0 && rear >= 0 && front < cap && rear < cap && rear < front &&
        (!sizeOpt.has_value() || *sizeOpt > 0)) {
        comp.layout.edges.push_back({
            idPrefix + std::to_string(cap - 1),
            idPrefix + "0",
            "wrap",
            false,
            false,
            true,
            true,
            "#c084fc",
        });
    }

    recomputeBoundsAndLevels(comp.layout);
    return comp;
}

BuiltComponent buildOpenHashComponent(
    const ArraySlice& arr,
    const std::string& ownerAddr,
    const SplitName& split
) {
    BuiltComponent comp;
    comp.kind = LayoutMode::HashTable;
    comp.varName = arr.name;
    comp.ownerVar = split.ownerVar;
    comp.shortName = shortDisplayName(arr.name, split.ownerVar);
    comp.displayLabel = "Hash Table: " + comp.shortName;
    comp.statusSummary = "Hash Table: " + comp.shortName + "[" + std::to_string(arr.values.size()) + "]";
    comp.layout.effectiveMode = LayoutMode::HashTable;

    constexpr double cellW = 84.0;
    constexpr double cellH = 60.0;
    constexpr double gap = 10.0;
    const std::string idPrefix = makeStableIdPrefix("hash", ownerAddr, split.fieldName, arr.name);

    comp.layout.sectionLabels.push_back({0.0, kSectionHeaderOffsetY, comp.displayLabel});
    for (int i = 0; i < static_cast<int>(arr.values.size()); ++i) {
        const std::string id = idPrefix + std::to_string(i);
        const std::string& val = arr.values[static_cast<size_t>(i)];
        GraphNode node;
        node.addr = "[" + std::to_string(i) + "]";
        node.type = "slot[" + std::to_string(i) + "]";
        node.fields = {{"val", val}};
        comp.graph.nodes[id] = std::move(node);
        comp.graph.roots.push_back(id);
        comp.layout.positions[id] = {i * (cellW + gap), 0.0, cellW, cellH, 0};
        if (val == "-1" || val == "0" || val == "EMPTY") {
            comp.layout.dimmedNodes.insert(id);
        }
    }

    recomputeBoundsAndLevels(comp.layout);
    return comp;
}

BuiltComponent buildHeapComponent(
    const ArraySlice& arr,
    const std::string& ownerAddr,
    const SplitName& split,
    const TraceStep& step,
    const AppSettings& settings
) {
    const int totalLen = static_cast<int>(arr.values.size());
    int activeLen = totalLen;
    const auto ints = collectOwnerInts(step, arr.scope, ownerAddr);
    if (auto sz = findIntByKeys(ints, {"heapSize", "heap_size", "size", "len", "count", "n"})) {
        if (*sz >= 0 && *sz <= totalLen) activeLen = *sz;
    }

    BuiltComponent comp;
    comp.kind = LayoutMode::Heap;
    comp.isHeapSingle = true;
    comp.varName = arr.name;
    comp.ownerVar = split.ownerVar;
    comp.shortName = shortDisplayName(arr.name, split.ownerVar);
    comp.displayLabel = "Heap: " + arr.name + " (" + std::to_string(activeLen) + "/" + std::to_string(totalLen) + ")";
    comp.statusSummary = "Heap Tree: " + arr.name + "[0.." +
                         std::to_string(std::max(0, activeLen - 1)) + "] (" +
                         std::to_string(activeLen) + " / " + std::to_string(totalLen) + ")";

    const std::string idPrefix = makeStableIdPrefix("heap", ownerAddr, split.fieldName, arr.name);
    for (int i = 0; i < activeLen; ++i) {
        const std::string id = idPrefix + std::to_string(i);
        GraphNode node;
        node.addr = "[" + std::to_string(i) + "]";
        node.type = arr.name + "[" + std::to_string(i) + "]";
        node.fields = {{"val", arr.values[static_cast<size_t>(i)]}, {"idx", std::to_string(i)}};
        comp.graph.nodes[id] = std::move(node);

        const int l = 2 * i + 1;
        const int r = 2 * i + 2;
        if (l < activeLen) comp.graph.edges.push_back({id, idPrefix + std::to_string(l), "left"});
        if (r < activeLen) comp.graph.edges.push_back({id, idPrefix + std::to_string(r), "right"});
    }

    if (activeLen > 0) {
        const std::string rootId = idPrefix + "0";
        comp.graph.roots.push_back(rootId);
        comp.pointers[rootId] = {arr.name + "[0] (root)"};
    }

    std::map<std::string, NodeSize> sizes;
    for (const auto& [id, node] : comp.graph.nodes) {
        sizes[id] = estimateNodeSize(node, settings);
    }
    AppSettings binSettings = settings;
    binSettings.layoutMode = LayoutMode::Binary;
    comp.layout = LayoutEngine::compute(comp.graph, binSettings, sizes);
    comp.layout.effectiveMode = LayoutMode::Heap;
    return comp;
}

BuiltComponent buildGrid2DComponent(
    const GridSlice& grid,
    const std::string& ownerAddr,
    const SplitName& split,
    const TraceStep& step
) {
    const auto ints = collectOwnerInts(step, grid.scope, ownerAddr);
    const std::optional<int> curR = findIntByKeys(ints, {"r", "row", "i", "y"});
    const std::optional<int> curC = findIntByKeys(ints, {"c", "col", "j", "x"});

    BuiltComponent comp;
    comp.kind = LayoutMode::Grid2D;
    comp.varName = grid.name;
    comp.ownerVar = split.ownerVar;
    comp.shortName = shortDisplayName(grid.name, split.ownerVar);
    comp.displayLabel = "2D Grid: " + comp.shortName + " [" + std::to_string(grid.rows) + "x" + std::to_string(grid.cols) + "]";
    comp.statusSummary = "Grid2D: " + comp.shortName + "[" + std::to_string(grid.rows) + "][" + std::to_string(grid.cols) + "]";
    comp.layout.effectiveMode = LayoutMode::Grid2D;

    double cellW = 62.0;
    for (const auto& rVec : grid.values) {
        for (const auto& cVal : rVec) {
            cellW = std::max(cellW, std::clamp(cVal.size() * 9.5 + 26.0, 62.0, 160.0));
        }
    }
    constexpr double cellH = 52.0;
    constexpr double gap = 6.0;
    const std::string idPrefix = makeStableIdPrefix("grid", ownerAddr, split.fieldName, grid.name);

    comp.layout.sectionLabels.push_back({0.0, kSectionHeaderOffsetY, comp.displayLabel});

    for (int r = 0; r < grid.rows; ++r) {
        for (int c = 0; c < grid.cols; ++c) {
            const std::string id = idPrefix + std::to_string(r) + ":" + std::to_string(c);
            const std::string val = (r < static_cast<int>(grid.values.size()) &&
                                     c < static_cast<int>(grid.values[static_cast<size_t>(r)].size()))
                                        ? grid.values[static_cast<size_t>(r)][static_cast<size_t>(c)]
                                        : "?";
            GraphNode node;
            node.addr = "(" + std::to_string(r) + "," + std::to_string(c) + ")";
            node.type = grid.name;
            node.fields = {{"v", val}};
            comp.graph.nodes[id] = std::move(node);
            comp.graph.roots.push_back(id);
            comp.layout.positions[id] = {c * (cellW + gap), r * (cellH + gap), cellW, cellH, r};

            if (curR.has_value() && curC.has_value() && *curR == r && *curC == c) {
                comp.pointers[id].push_back("(" + std::to_string(r) + "," + std::to_string(c) + ")");
                comp.layout.nodeAccentColors[id] = "#fbbf24";
            }
        }
    }

    recomputeBoundsAndLevels(comp.layout);
    return comp;
}

std::optional<BuiltComponent> buildChainingHashComponent(
    const TraceStep& step,
    std::unordered_set<std::string>& consumedNodes
) {
    static const std::regex kBucketRe(R"((?:^|\.)([A-Za-z_][A-Za-z0-9_]*)\[(\d+)\]$)");
    std::map<int, std::string> bucketHeads;
    std::string bucketArrayName = "buckets";

    for (const auto& [addr, tags] : step.pointers) {
        if (!step.graph.nodes.contains(addr)) continue;
        for (const auto& tag : tags) {
            std::smatch m;
            if (std::regex_search(tag, m, kBucketRe)) {
                const std::string nameLower = toLowerAscii(m[1].str());
                if (nameLower.find("bucket") != std::string::npos ||
                    nameLower.find("table") != std::string::npos ||
                    nameLower.find("ht") != std::string::npos) {
                    bucketArrayName = m[1].str();
                    bucketHeads[std::stoi(m[2].str())] = addr;
                }
            }
        }
    }

    if (bucketHeads.empty() || step.graph.nodes.empty()) return std::nullopt;

    BuiltComponent comp;
    comp.kind = LayoutMode::HashTable;
    comp.varName = bucketArrayName;
    comp.shortName = bucketArrayName;
    comp.layout.effectiveMode = LayoutMode::HashTable;

    const int maxIdx = bucketHeads.rbegin()->first;
    const int numBuckets = std::max(maxIdx + 1, static_cast<int>(bucketHeads.size()));
    comp.displayLabel = "Hash Table: " + bucketArrayName + "[" + std::to_string(numBuckets) + "]";

    std::unordered_map<std::string, std::string> nextOf;
    for (const auto& e : step.graph.edges) {
        if (!isBackLabel(e.label) && !nextOf.contains(e.from)) {
            nextOf[e.from] = e.to;
        }
    }

    constexpr double bW = 72.0;
    constexpr double bH = 54.0;
    constexpr double rowStepY = 82.0;
    constexpr double hGap = 54.0;

    comp.layout.sectionLabels.push_back({0.0, kSectionHeaderOffsetY, comp.displayLabel});

    std::unordered_set<std::string> placed;
    for (int b = 0; b < numBuckets; ++b) {
        const std::string bid = "bucket:" + std::to_string(b);
        GraphNode bNode;
        bNode.addr = "[" + std::to_string(b) + "]";
        bNode.type = bucketArrayName;
        bNode.fields = {{"bucket", std::to_string(b)}};
        comp.graph.nodes[bid] = std::move(bNode);
        comp.graph.roots.push_back(bid);

        const double y = b * rowStepY;
        comp.layout.positions[bid] = {0.0, y, bW, bH, b};

        auto bit = bucketHeads.find(b);
        if (bit == bucketHeads.end()) {
            comp.layout.dimmedNodes.insert(bid);
            continue;
        }

        std::string cur = bit->second;
        double x = bW + hGap;
        std::string prevId = bid;
        std::string prevLabel = "head";

        while (!cur.empty() && !placed.contains(cur) && step.graph.nodes.contains(cur)) {
            placed.insert(cur);
            consumedNodes.insert(cur);
            const auto& origNode = step.graph.nodes.at(cur);
            comp.graph.nodes[cur] = origNode;
            if (auto pit = step.pointers.find(cur); pit != step.pointers.end()) {
                comp.pointers[cur] = pit->second;
            }
            const NodeSize sz = estimateNodeSize(origNode, AppSettings{});
            comp.layout.positions[cur] = {x, y - (sz.height - bH) / 2.0, sz.width, sz.height, b};
            comp.layout.edges.push_back({prevId, cur, prevLabel, false, true, false, false, {}});

            x += sz.width + hGap;
            prevId = cur;
            prevLabel = "next";
            auto nit = nextOf.find(cur);
            cur = (nit != nextOf.end()) ? nit->second : "";
        }
    }

    recomputeBoundsAndLevels(comp.layout);
    comp.statusSummary = "Hash Table (Chaining): " + std::to_string(numBuckets) + " buckets • " +
                         std::to_string(placed.size()) + " entries";
    return comp;
}

std::optional<BuiltComponent> buildMultiArrayComponent(
    const std::vector<const StructArraySlice*>& structSlices,
    const std::vector<const ArraySlice*>& primSlices,
    const AppSettings& settings
) {
    if (structSlices.empty() && primSlices.empty()) return std::nullopt;

    BuiltComponent comp;
    comp.kind = LayoutMode::MultiArray;
    comp.layout.effectiveMode = LayoutMode::MultiArray;

    struct RowMeta {
        std::string shortName;
        int len = 0;
        std::vector<std::string> cellIds;
        bool isStruct = false;
        const StructArraySlice* structSlice = nullptr;
        const ArraySlice* primSlice = nullptr;
    };

    std::vector<RowMeta> rows;
    std::unordered_map<std::string, RowMeta*> rowLookup;

    for (const auto* sa : structSlices) {
        if (sa->elements.empty()) continue;
        RowMeta rm;
        rm.shortName = stripVarPrefix(sa->name);
        rm.len = static_cast<int>(sa->elements.size());
        rm.isStruct = true;
        rm.structSlice = sa;
        rows.push_back(std::move(rm));
    }
    for (const auto* pa : primSlices) {
        if (pa->values.empty()) continue;
        RowMeta rm;
        rm.shortName = stripVarPrefix(pa->name);
        rm.len = static_cast<int>(pa->values.size());
        rm.isStruct = false;
        rm.primSlice = pa;
        rows.push_back(std::move(rm));
    }

    if (rows.empty()) return std::nullopt;

    comp.shortName = rows.front().shortName;
    comp.varName = rows.front().shortName;
    comp.displayLabel = "Multi-Array (" + std::to_string(rows.size()) + ")";

    constexpr double gapX = 12.0;
    constexpr double rowGapY = 64.0;
    double curY = 0.0;

    for (size_t rIdx = 0; rIdx < rows.size(); ++rIdx) {
        auto& rm = rows[rIdx];
        comp.layout.sectionLabels.push_back({0.0, curY - 24.0, rm.shortName + "[" + std::to_string(rm.len) + "]"});

        double curX = 0.0;
        double maxRowH = 64.0;

        for (int i = 0; i < rm.len; ++i) {
            const std::string id = "multi:" + rm.shortName + ":" + std::to_string(i);
            rm.cellIds.push_back(id);

            GraphNode node;
            node.addr = "[" + std::to_string(i) + "]";
            if (rm.isStruct) {
                node.type = rm.shortName + "[" + std::to_string(i) + "]";
                node.fields = rm.structSlice->elements[static_cast<size_t>(i)].fields;
            } else {
                node.type = rm.shortName;
                node.fields = {{"val", rm.primSlice->values[static_cast<size_t>(i)]}};
            }

            AppSettings cellSettings = settings;
            cellSettings.showAddresses = true;
            const NodeSize sz = estimateNodeSize(node, cellSettings);
            maxRowH = std::max(maxRowH, sz.height);

            comp.graph.nodes[id] = std::move(node);
            comp.graph.roots.push_back(id);
            comp.layout.positions[id] = {curX, curY, sz.width, sz.height, static_cast<int>(rIdx)};
            curX += sz.width + gapX;
        }
        curY += maxRowH + rowGapY;
    }

    for (auto& rm : rows) {
        rowLookup[toLowerAscii(rm.shortName)] = &rm;
        if (rm.isStruct) {
            rowLookup[toLowerAscii(rm.structSlice->name)] = &rm;
        } else {
            rowLookup[toLowerAscii(rm.primSlice->name)] = &rm;
        }
    }

    for (const auto& rule : settings.indexLinkRules) {
        auto srcIt = rowLookup.find(toLowerAscii(rule.sourceArray));
        auto dstIt = rowLookup.find(toLowerAscii(rule.targetArray));
        if (srcIt == rowLookup.end() || dstIt == rowLookup.end()) continue;

        const RowMeta* src = srcIt->second;
        const RowMeta* dst = dstIt->second;

        for (int i = 0; i < src->len; ++i) {
            std::optional<std::string> rawIdx;
            if (src->isStruct) {
                const auto& elem = src->structSlice->elements[static_cast<size_t>(i)];
                if (!rule.sourceField.empty()) {
                    rawIdx = elem.findField(rule.sourceField);
                } else if (!elem.fields.empty()) {
                    rawIdx = elem.fields.front().second;
                }
            } else {
                rawIdx = src->primSlice->values[static_cast<size_t>(i)];
            }

            if (!rawIdx.has_value()) continue;
            auto targetIdx = parseStrictInt(*rawIdx);
            if (!targetIdx.has_value()) continue;
            if (*targetIdx < 0 || *targetIdx >= dst->len) continue;
            if (src == dst && *targetIdx == i) continue;

            const std::string& fromId = src->cellIds[static_cast<size_t>(i)];
            const std::string& toId = dst->cellIds[static_cast<size_t>(*targetIdx)];
            const std::string lbl = rule.sourceField.empty()
                                        ? ("→[" + std::to_string(*targetIdx) + "]")
                                        : (rule.sourceField + "→" + std::to_string(*targetIdx));
            comp.layout.edges.push_back({
                fromId,
                toId,
                lbl,
                false,
                false,
                src == dst,
                true,
                rule.colorHex.empty() ? "#38bdf8" : rule.colorHex,
            });
        }
    }

    recomputeBoundsAndLevels(comp.layout);
    comp.statusSummary = "Multi-Array: " + std::to_string(rows.size()) + " array(s) • " +
                         std::to_string(comp.layout.edges.size()) + " index link(s)";
    return comp;
}

bool arrayMatchesLinkRules(
    const std::string& fullName,
    const std::string& shortName,
    const std::vector<IndexLinkRule>& rules
) {
    const std::string fl = toLowerAscii(fullName);
    const std::string sl = toLowerAscii(shortName);
    for (const auto& r : rules) {
        const std::string src = toLowerAscii(r.sourceArray);
        const std::string dst = toLowerAscii(r.targetArray);
        if (src == fl || src == sl || dst == fl || dst == sl) return true;
    }
    return false;
}

void translateLayout(LayoutResult& layout, double dx, double dy) {
    for (auto& [_, pos] : layout.positions) {
        pos.x += dx;
        pos.y += dy;
    }
    for (auto& sl : layout.sectionLabels) {
        sl.x += dx;
        sl.y += dy;
    }
}

LayoutBounds nodeOnlyBounds(const LayoutResult& layout) {
    double minX = std::numeric_limits<double>::infinity();
    double minY = std::numeric_limits<double>::infinity();
    double maxX = -std::numeric_limits<double>::infinity();
    double maxY = -std::numeric_limits<double>::infinity();
    for (const auto& [_, pos] : layout.positions) {
        minX = std::min(minX, pos.x);
        minY = std::min(minY, pos.y);
        maxX = std::max(maxX, pos.x + pos.width);
        maxY = std::max(maxY, pos.y + pos.height);
    }
    if (!std::isfinite(minX)) return {0.0, 0.0, 0.0, 0.0, 1.0, 1.0};
    return {minX, minY, maxX, maxY, std::max(1.0, maxX - minX), std::max(1.0, maxY - minY)};
}

} // namespace

std::optional<VirtualHeapResult> buildVirtualHeapGraph(const TraceStep& step) {
    if (step.arrays.empty()) return std::nullopt;

    const ArraySlice* chosen = nullptr;
    for (const auto& a : step.arrays) {
        const std::string lower = toLowerAscii(a.name);
        if (lower.find("heap") != std::string::npos ||
            lower.find("pq") != std::string::npos ||
            lower.find("tree") != std::string::npos ||
            lower.find("seg") != std::string::npos) {
            if (!a.values.empty()) {
                chosen = &a;
                break;
            }
        }
    }
    if (!chosen) {
        for (const auto& a : step.arrays) {
            if (!a.values.empty()) {
                chosen = &a;
                break;
            }
        }
    }
    if (!chosen || chosen->values.empty()) return std::nullopt;

    const int totalLen = static_cast<int>(chosen->values.size());
    int activeLen = totalLen;

    const auto ints = collectScopeInts(step, chosen->scope);
    if (auto sz = findIntByKeys(ints, {"heapSize", "heap_size", "size", "len", "count", "n"})) {
        if (*sz >= 0 && *sz <= totalLen) activeLen = *sz;
    }

    VirtualHeapResult res;
    res.arrayName = chosen->name;
    res.activeLen = activeLen;
    res.totalLen = totalLen;

    for (int i = 0; i < activeLen; ++i) {
        const std::string id = "heap:" + chosen->name + ":" + std::to_string(i);
        GraphNode node;
        node.addr = "[" + std::to_string(i) + "]";
        node.type = chosen->name + "[" + std::to_string(i) + "]";
        node.fields = {{"val", chosen->values[static_cast<size_t>(i)]}, {"idx", std::to_string(i)}};
        res.graph.nodes[id] = std::move(node);

        const int l = 2 * i + 1;
        const int r = 2 * i + 2;
        if (l < activeLen) res.graph.edges.push_back({id, "heap:" + chosen->name + ":" + std::to_string(l), "left"});
        if (r < activeLen) res.graph.edges.push_back({id, "heap:" + chosen->name + ":" + std::to_string(r), "right"});
    }

    if (activeLen > 0) {
        const std::string rootId = "heap:" + chosen->name + ":0";
        res.graph.roots.push_back(rootId);
        res.pointers[rootId] = {chosen->name + "[0] (root)"};
    }
    return res;
}

std::optional<VirtualSceneResult> buildVirtualScene(
    const TraceStep& step,
    const AppSettings& settings,
    std::optional<LayoutMode> previousMode
) {
    const auto frameRanks = buildFrameRanks(step);

    std::unordered_set<std::string> hiddenSet;
    for (const auto& h : settings.hiddenEdges) {
        if (!h.empty()) hiddenSet.insert(toLowerAscii(h));
    }
    std::unordered_set<std::string> shownSet;
    for (const auto& sv : settings.shownVars) {
        if (!sv.empty()) shownSet.insert(toLowerAscii(sv));
    }

    // 1. Gather slices in outermost-first order (main before callees) and deduplicate aliases.
    struct IndexedArray {
        const ArraySlice* slice = nullptr;
        SplitName split;
        std::string ownerAddr;
        int rank = 0;
        size_t origIdx = 0;
    };
    struct IndexedGrid {
        const GridSlice* slice = nullptr;
        SplitName split;
        std::string ownerAddr;
        int rank = 0;
        size_t origIdx = 0;
    };
    struct IndexedStructArray {
        const StructArraySlice* slice = nullptr;
        SplitName split;
        std::string ownerAddr;
        int rank = 0;
        size_t origIdx = 0;
    };

    std::vector<IndexedArray> rawArrays;
    rawArrays.reserve(step.arrays.size());
    for (size_t i = 0; i < step.arrays.size(); ++i) {
        const auto& a = step.arrays[i];
        if (a.values.empty()) continue;
        SplitName sp = splitMemberName(a.name);
        std::string addr = resolveOwnerAddress(step, a.scope, sp);
        rawArrays.push_back({&a, std::move(sp), std::move(addr), scopeRank(frameRanks, a.scope), i});
    }
    std::stable_sort(rawArrays.begin(), rawArrays.end(), [](const auto& a, const auto& b) {
        if (a.rank != b.rank) return a.rank < b.rank;
        return a.origIdx < b.origIdx;
    });

    std::unordered_set<std::string> seenArrayKeys;
    std::vector<IndexedArray> dedupArrays;
    std::unordered_set<std::string> consumedNodes;
    for (auto& ia : rawArrays) {
        const std::string key = !ia.ownerAddr.empty()
                                    ? (ia.ownerAddr + "|" + ia.split.fieldName)
                                    : ("|" + ia.slice->scope + "|" + ia.slice->name);
        if (!seenArrayKeys.insert(key).second) continue;
        if (!ia.ownerAddr.empty() && isWrapperOnlyNode(step, ia.ownerAddr)) {
            consumedNodes.insert(ia.ownerAddr);
        }
        dedupArrays.push_back(std::move(ia));
    }

    std::vector<IndexedGrid> rawGrids;
    for (size_t i = 0; i < step.grids.size(); ++i) {
        const auto& g = step.grids[i];
        if (g.rows <= 0 || g.cols <= 0) continue;
        SplitName sp = splitMemberName(g.name);
        std::string addr = resolveOwnerAddress(step, g.scope, sp);
        rawGrids.push_back({&g, std::move(sp), std::move(addr), scopeRank(frameRanks, g.scope), i});
    }
    std::stable_sort(rawGrids.begin(), rawGrids.end(), [](const auto& a, const auto& b) {
        if (a.rank != b.rank) return a.rank < b.rank;
        return a.origIdx < b.origIdx;
    });

    std::unordered_set<std::string> seenGridKeys;
    std::vector<IndexedGrid> dedupGrids;
    for (auto& ig : rawGrids) {
        const std::string key = !ig.ownerAddr.empty()
                                    ? (ig.ownerAddr + "|" + ig.split.fieldName)
                                    : ("|" + ig.slice->scope + "|" + ig.slice->name);
        if (!seenGridKeys.insert(key).second) continue;
        if (!ig.ownerAddr.empty() && isWrapperOnlyNode(step, ig.ownerAddr)) {
            consumedNodes.insert(ig.ownerAddr);
        }
        dedupGrids.push_back(std::move(ig));
    }

    std::vector<IndexedStructArray> rawStructArrays;
    for (size_t i = 0; i < step.structArrays.size(); ++i) {
        const auto& sa = step.structArrays[i];
        if (sa.elements.empty()) continue;
        SplitName sp = splitMemberName(sa.name);
        std::string addr = resolveOwnerAddress(step, sa.scope, sp);
        rawStructArrays.push_back({&sa, std::move(sp), std::move(addr), scopeRank(frameRanks, sa.scope), i});
    }
    std::stable_sort(rawStructArrays.begin(), rawStructArrays.end(), [](const auto& a, const auto& b) {
        if (a.rank != b.rank) return a.rank < b.rank;
        return a.origIdx < b.origIdx;
    });

    std::unordered_set<std::string> seenStructArrKeys;
    std::vector<IndexedStructArray> dedupStructArrays;
    for (auto& isa : rawStructArrays) {
        const std::string key = !isa.ownerAddr.empty()
                                    ? (isa.ownerAddr + "|" + isa.split.fieldName)
                                    : ("|" + isa.slice->scope + "|" + isa.slice->name);
        if (!seenStructArrKeys.insert(key).second) continue;
        if (!isa.ownerAddr.empty() && isWrapperOnlyNode(step, isa.ownerAddr)) {
            consumedNodes.insert(isa.ownerAddr);
        }
        dedupStructArrays.push_back(std::move(isa));
    }

    // Check which scopes already have an explicit named/struct-owned stack/queue/heap.
    // This prevents frame-level `top`/`front`/`rear` from reclassifying unrelated plain arrays.
    std::unordered_set<std::string> scopesWithRichArray;
    for (const auto& ia : dedupArrays) {
        const std::string nl = toLowerAscii(ia.slice->name);
        if (!ia.ownerAddr.empty() ||
            nl.find("heap") != std::string::npos || nl.find("pq") != std::string::npos ||
            nl.find("seg") != std::string::npos || nl.find("tree") != std::string::npos ||
            nl.find("stack") != std::string::npos || nl.find("queue") != std::string::npos ||
            nl.find("deque") != std::string::npos || nl.find("ring") != std::string::npos ||
            nl.find("hash") != std::string::npos || nl.find("bucket") != std::string::npos) {
            scopesWithRichArray.insert(ia.slice->scope);
        }
    }

    std::vector<BuiltComponent> components;
    size_t nextOrder = 0;

    // 2. Chaining Hash Table (buckets[i] -> next)
    if (auto ht = buildChainingHashComponent(step, consumedNodes)) {
        ht->frameRank = -1;
        ht->origOrder = nextOrder++;
        components.push_back(std::move(*ht));
    }

    // 3. Linked Multi-Array (struct arrays or arrays referenced by @cviz link)
    std::vector<const StructArraySlice*> multiStructs;
    std::vector<const ArraySlice*> multiPrims;
    std::vector<IndexedArray> standaloneArrays;
    const bool forceLegacyMulti = (settings.layoutMode == LayoutMode::MultiArray);

    for (const auto& isa : dedupStructArrays) {
        const std::string shortN = stripVarPrefix(isa.slice->name);
        if (matchesNameSet(hiddenSet, {isa.slice->name, isa.split.ownerVar, shortN}) &&
            !matchesNameSet(shownSet, {isa.slice->name, isa.split.ownerVar, shortN})) {
            continue;
        }
        multiStructs.push_back(isa.slice);
    }

    for (auto& ia : dedupArrays) {
        const std::string shortN = shortDisplayName(ia.slice->name, ia.split.ownerVar);
        const bool isLinked = arrayMatchesLinkRules(ia.slice->name, shortN, settings.indexLinkRules) ||
                              arrayMatchesLinkRules(ia.slice->name, ia.split.fieldName, settings.indexLinkRules);
        const bool hasVarOvr = findVarOverride(
            settings.varLayoutOverrides, {ia.slice->name, ia.split.ownerVar, ia.split.fieldName}
        ).has_value();

        if (!hasVarOvr && (forceLegacyMulti || isLinked)) {
            if (matchesNameSet(hiddenSet, {ia.slice->name, ia.split.ownerVar, shortN}) &&
                !matchesNameSet(shownSet, {ia.slice->name, ia.split.ownerVar, shortN})) {
                continue;
            }
            multiPrims.push_back(ia.slice);
        } else {
            standaloneArrays.push_back(std::move(ia));
        }
    }

    if (!multiStructs.empty() || !multiPrims.empty()) {
        if (auto ma = buildMultiArrayComponent(multiStructs, multiPrims, settings)) {
            ma->frameRank = 0;
            ma->origOrder = nextOrder++;
            components.push_back(std::move(*ma));
        }
    }

    // 4. 2D Grids
    for (const auto& ig : dedupGrids) {
        const std::string shortN = shortDisplayName(ig.slice->name, ig.split.ownerVar);
        if (matchesNameSet(hiddenSet, {ig.slice->name, ig.split.ownerVar, shortN}) &&
            !matchesNameSet(shownSet, {ig.slice->name, ig.split.ownerVar, shortN})) {
            continue;
        }
        BuiltComponent gc = buildGrid2DComponent(*ig.slice, ig.ownerAddr, ig.split, step);
        gc.frameRank = ig.rank;
        gc.origOrder = nextOrder++;
        components.push_back(std::move(gc));
    }

    // 5. Standalone Arrays classified independently per owner
    for (const auto& ia : standaloneArrays) {
        const std::string shortN = shortDisplayName(ia.slice->name, ia.split.ownerVar);
        const bool explicitShow = matchesNameSet(shownSet, {ia.slice->name, ia.split.ownerVar, ia.split.fieldName, shortN});
        if (matchesNameSet(hiddenSet, {ia.slice->name, ia.split.ownerVar, ia.split.fieldName, shortN}) && !explicitShow) {
            continue;
        }

        const auto varOvr = findVarOverride(
            settings.varLayoutOverrides, {ia.slice->name, ia.split.ownerVar, ia.split.fieldName}
        );

        std::string ownerTypeLower;
        if (!ia.ownerAddr.empty()) {
            if (auto nit = step.graph.nodes.find(ia.ownerAddr); nit != step.graph.nodes.end()) {
                ownerTypeLower = toLowerAscii(nit->second.type);
            }
        }
        const std::string nameLower = toLowerAscii(ia.slice->name);
        const bool allowFrameIntHeuristics = !ia.ownerAddr.empty() || !scopesWithRichArray.contains(ia.slice->scope);
        const auto ints = allowFrameIntHeuristics
                              ? collectOwnerInts(step, ia.slice->scope, ia.ownerAddr)
                              : std::map<std::string, int>{};

        LayoutMode kind = LayoutMode::Array;
        bool explicitlyOverridden = false;
        if (varOvr.has_value()) {
            kind = *varOvr;
            explicitlyOverridden = true;
        } else if (settings.layoutMode != LayoutMode::Auto && !isPointerLayoutMode(settings.layoutMode)) {
            kind = settings.layoutMode;
            explicitlyOverridden = true;
        } else {
            if (nameLower.find("heap") != std::string::npos || nameLower.find("pq") != std::string::npos ||
                nameLower.find("seg") != std::string::npos || nameLower.find("tree") != std::string::npos ||
                ownerTypeLower.find("heap") != std::string::npos || ownerTypeLower.find("pq") != std::string::npos) {
                kind = LayoutMode::Heap;
            } else if (nameLower.find("stack") != std::string::npos || ownerTypeLower.find("stack") != std::string::npos ||
                       findIntByKeys(ints, {"top", "sp"}).has_value()) {
                kind = LayoutMode::Stack;
            } else if (nameLower.find("queue") != std::string::npos || nameLower.find("deque") != std::string::npos ||
                       nameLower.find("ring") != std::string::npos || ownerTypeLower.find("queue") != std::string::npos ||
                       ownerTypeLower.find("deque") != std::string::npos ||
                       (findIntByKeys(ints, {"front", "head"}).has_value() &&
                        findIntByKeys(ints, {"rear", "tail"}).has_value())) {
                kind = LayoutMode::Queue;
            } else if (nameLower.find("hash") != std::string::npos || nameLower.find("bucket") != std::string::npos ||
                       ownerTypeLower.find("hash") != std::string::npos) {
                kind = LayoutMode::HashTable;
            } else {
                kind = LayoutMode::Array;
            }
        }

        BuiltComponent comp;
        switch (kind) {
            case LayoutMode::Heap:
                comp = buildHeapComponent(*ia.slice, ia.ownerAddr, ia.split, step, settings);
                break;
            case LayoutMode::Stack:
                comp = buildStackComponent(*ia.slice, ia.ownerAddr, ia.split, step);
                break;
            case LayoutMode::Queue:
                comp = buildQueueComponent(*ia.slice, ia.ownerAddr, ia.split, step);
                break;
            case LayoutMode::HashTable:
                comp = buildOpenHashComponent(*ia.slice, ia.ownerAddr, ia.split);
                break;
            default:
                comp = buildArrayComponent(*ia.slice, ia.ownerAddr, ia.split, step);
                comp.isPlainHelperArray = ia.ownerAddr.empty() && !explicitShow && !varOvr.has_value();
                break;
        }
        comp.explicitlyOverridden = explicitlyOverridden;
        comp.frameRank = ia.rank;
        comp.origOrder = nextOrder++;
        components.push_back(std::move(comp));
    }

    // 6. Split remaining pointer-graph nodes into independent connected components.
    std::vector<std::string> remainingNodes;
    std::unordered_set<std::string> remainingSet;
    for (const auto& [addr, _] : step.graph.nodes) {
        if (!consumedNodes.contains(addr)) {
            remainingNodes.push_back(addr);
            remainingSet.insert(addr);
        }
    }

    bool anyPointerCompHiddenOrOverridden = false;
    std::vector<BuiltComponent> pointerComponents;
    if (!remainingNodes.empty()) {
        std::unordered_set<std::string> hiddenEdgeExact;
        for (const auto& h : settings.hiddenEdges) {
            if (!h.empty()) hiddenEdgeExact.insert(h);
        }

        std::unordered_map<std::string, std::vector<std::string>> undirAdj;
        for (const auto& id : remainingNodes) undirAdj[id] = {};
        std::vector<GraphEdge> liveEdges;
        for (const auto& e : step.graph.edges) {
            if (remainingSet.contains(e.from) && remainingSet.contains(e.to) &&
                !hiddenEdgeExact.contains(e.label)) {
                liveEdges.push_back(e);
                if (e.from != e.to) {
                    undirAdj[e.from].push_back(e.to);
                    undirAdj[e.to].push_back(e.from);
                }
            }
        }

        std::vector<std::string> seedOrder;
        std::unordered_set<std::string> seedSeen;
        for (const auto& r : step.graph.roots) {
            if (remainingSet.contains(r) && seedSeen.insert(r).second) seedOrder.push_back(r);
        }
        for (const auto& id : remainingNodes) {
            if (seedSeen.insert(id).second) seedOrder.push_back(id);
        }

        std::unordered_set<std::string> visited;
        for (const auto& seed : seedOrder) {
            if (visited.contains(seed)) continue;

            std::vector<std::string> compIds;
            std::unordered_set<std::string> compIdSet;
            std::queue<std::string> q;
            q.push(seed);
            visited.insert(seed);
            while (!q.empty()) {
                const std::string u = q.front();
                q.pop();
                compIds.push_back(u);
                compIdSet.insert(u);
                for (const auto& v : undirAdj[u]) {
                    if (visited.insert(v).second) q.push(v);
                }
            }

            GraphData subGraph;
            for (const auto& r : step.graph.roots) {
                if (compIdSet.contains(r)) subGraph.roots.push_back(r);
            }
            for (const auto& id : compIds) {
                subGraph.nodes[id] = step.graph.nodes.at(id);
            }
            std::vector<GraphEdge> subEdges;
            for (const auto& e : liveEdges) {
                if (compIdSet.contains(e.from) && compIdSet.contains(e.to)) {
                    subGraph.edges.push_back(e);
                    subEdges.push_back(e);
                }
            }

            // Pick outermost root pointer tag (e.g. main.root -> "root") for naming & overrides.
            std::string rootVar;
            int bestRank = 999999;
            std::vector<std::string> allTagsInComp;
            for (const auto& id : compIds) {
                auto pit = step.pointers.find(id);
                if (pit == step.pointers.end()) continue;
                for (const auto& tag : pit->second) {
                    const std::string shortTag = stripScopeFromTag(tag);
                    allTagsInComp.push_back(shortTag);
                    const size_t dot = tag.find('.');
                    const int r = (dot == std::string::npos) ? 0 : scopeRank(frameRanks, tag.substr(0, dot));
                    if (r < bestRank) {
                        bestRank = r;
                        rootVar = shortTag;
                    }
                }
            }
            if (rootVar.empty()) {
                rootVar = subGraph.nodes.at(compIds.front()).type;
            }

            const bool explicitShow = matchesNameSet(shownSet, {rootVar});
            bool compHidden = !explicitShow && matchesNameSet(hiddenSet, {rootVar});
            if (!compHidden && !explicitShow && !allTagsInComp.empty()) {
                bool allHidden = true;
                for (const auto& t : allTagsInComp) {
                    if (!matchesNameSet(hiddenSet, {t})) {
                        allHidden = false;
                        break;
                    }
                }
                if (allHidden) compHidden = true;
            }
            if (compHidden) {
                anyPointerCompHiddenOrOverridden = true;
                continue;
            }

            const auto varOvr = findVarOverride(settings.varLayoutOverrides, {rootVar});
            if (varOvr.has_value()) anyPointerCompHiddenOrOverridden = true;

            AppSettings compSettings = settings;
            if (varOvr.has_value() && isPointerLayoutMode(*varOvr)) {
                compSettings.layoutMode = *varOvr;
            } else if (!isPointerLayoutMode(settings.layoutMode)) {
                compSettings.layoutMode = LayoutMode::Auto;
            }

            std::map<std::string, NodeSize> compSizes;
            for (const auto& [id, node] : subGraph.nodes) {
                compSizes[id] = estimateNodeSize(node, compSettings);
            }

            BuiltComponent pc;
            pc.isPointerGraph = true;
            pc.explicitlyOverridden = varOvr.has_value();
            pc.varName = rootVar;
            pc.shortName = rootVar;
            pc.frameRank = (bestRank == 999999) ? 0 : bestRank;
            pc.origOrder = nextOrder++;
            pc.graph = std::move(subGraph);
            for (const auto& id : compIds) {
                if (auto pit = step.pointers.find(id); pit != step.pointers.end()) {
                    pc.pointers[id] = pit->second;
                }
            }
            pc.layout = LayoutEngine::compute(pc.graph, compSettings, compSizes, previousMode);
            pc.kind = pc.layout.effectiveMode;
            pc.displayLabel = std::string(modeShortName(pc.kind)) + ": " + rootVar;
            pc.statusSummary = pc.displayLabel;
            pointerComponents.push_back(std::move(pc));
        }
    }

    for (auto& pc : pointerComponents) {
        components.push_back(std::move(pc));
    }

    // 7. Context-aware helper array hiding: auto-hide plain local arrays once a richer structure exists.
    int richCount = 0;
    for (const auto& c : components) {
        if (!c.isPlainHelperArray) ++richCount;
    }
    if (richCount > 0) {
        components.erase(
            std::remove_if(components.begin(), components.end(), [](const BuiltComponent& c) {
                return c.isPlainHelperArray;
            }),
            components.end()
        );
    }

    // Prevent an empty intermediate tree step from hijacking to a plain helper array (e.g. keys[]).
    if (richCount == 0 && !components.empty() &&
        step.graph.nodes.empty() &&
        settings.layoutMode == LayoutMode::Auto &&
        previousMode.has_value() && isPointerLayoutMode(*previousMode)) {
        bool anyExplicit = false;
        for (const auto& c : components) {
            if (!c.isPlainHelperArray || c.explicitlyOverridden) {
                anyExplicit = true;
                break;
            }
        }
        if (!anyExplicit) return std::nullopt;
    }

    if (components.empty()) return std::nullopt;

    // Keep components stably ordered outermost-frame first (main left -> callees right).
    std::stable_sort(components.begin(), components.end(), [](const BuiltComponent& a, const BuiltComponent& b) {
        if (a.frameRank != b.frameRank) return a.frameRank < b.frameRank;
        return a.origOrder < b.origOrder;
    });

    // 8. Single-component fast path preserves exact legacy behavior and hysteresis.
    if (components.size() == 1) {
        auto& c = components.front();
        if (c.isPointerGraph && !anyPointerCompHiddenOrOverridden) {
            return std::nullopt;
        }
        VirtualSceneResult out;
        out.graph = std::move(c.graph);
        out.pointers = std::move(c.pointers);
        out.statusBanner = c.statusSummary;
        if (c.isHeapSingle) {
            out.useBinaryLayout = true;
            return out;
        }
        out.precomputedLayout = std::move(c.layout);
        return out;
    }

    // 9. Multi-component Adaptive Horizontal Flow Packer (80px gap, wrap > 1000px).
    constexpr double hGap = 80.0;
    constexpr double rowGap = 88.0;
    constexpr double maxRowWidth = 1000.0;

    VirtualSceneResult out;
    LayoutResult packed;
    packed.isComposite = true;
    packed.effectiveMode = components.front().kind;

    double curX = 0.0;
    double curY = 0.0;
    double rowMaxH = 0.0;

    std::string banner = "Composite (" + std::to_string(components.size()) + "): ";
    const size_t maxBannerItems = 4;

    for (size_t i = 0; i < components.size(); ++i) {
        auto& c = components[i];
        const LayoutBounds nb = nodeOnlyBounds(c.layout);
        const double compW = nb.width;
        const double compH = nb.height + (c.layout.sectionLabels.empty() ? -kSectionHeaderOffsetY : 0.0);

        if (curX > 0.0 && curX + hGap + compW > maxRowWidth) {
            curX = 0.0;
            curY += rowMaxH + rowGap;
            rowMaxH = 0.0;
        } else if (curX > 0.0) {
            curX += hGap;
        }

        const double dx = curX - nb.minX;
        const double dy = curY - nb.minY;
        translateLayout(c.layout, dx, dy);

        if (c.layout.sectionLabels.empty()) {
            packed.sectionLabels.push_back({curX, curY + kSectionHeaderOffsetY, c.displayLabel});
        } else {
            for (auto& sl : c.layout.sectionLabels) packed.sectionLabels.push_back(std::move(sl));
        }

        for (auto& [id, node] : c.graph.nodes) out.graph.nodes[id] = std::move(node);
        for (auto& r : c.graph.roots) out.graph.roots.push_back(std::move(r));
        for (auto& e : c.graph.edges) out.graph.edges.push_back(std::move(e));
        for (auto& [id, tags] : c.pointers) out.pointers[id] = std::move(tags);

        for (auto& [id, pos] : c.layout.positions) packed.positions[id] = std::move(pos);
        for (auto& e : c.layout.edges) packed.edges.push_back(std::move(e));
        for (const auto& id : c.layout.dimmedNodes) packed.dimmedNodes.insert(id);
        for (auto& [id, col] : c.layout.nodeAccentColors) packed.nodeAccentColors[id] = std::move(col);

        if (i < maxBannerItems) {
            if (i > 0) banner += " • ";
            banner += std::string(modeShortName(c.kind)) + " " + c.shortName;
        }

        curX += compW;
        rowMaxH = std::max(rowMaxH, compH);
    }

    if (components.size() > maxBannerItems) {
        banner += " • +" + std::to_string(components.size() - maxBannerItems);
    }

    recomputeBoundsAndLevels(packed);
    out.precomputedLayout = std::move(packed);
    out.statusBanner = std::move(banner);
    return out;
}

} // namespace cviz
