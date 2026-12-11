#include "core/VirtualSceneBuilder.hpp"
#include "core/LayoutHelpers.hpp"

#include <algorithm>
#include <regex>
#include <unordered_map>
#include <unordered_set>

namespace cviz {

using namespace detail;

namespace {

const ArraySlice* pickBestArray(const TraceStep& step, std::initializer_list<const char*> preferredKeywords) {
    for (const char* kw : preferredKeywords) {
        for (const auto& a : step.arrays) {
            if (!a.values.empty() && toLowerAscii(a.name).find(kw) != std::string::npos) {
                return &a;
            }
        }
    }
    for (const auto& a : step.arrays) {
        if (!a.values.empty()) return &a;
    }
    return nullptr;
}

std::optional<VirtualSceneResult> buildArrayScene(const TraceStep& step) {
    const ArraySlice* arr = pickBestArray(step, {"arr", "nums", "vec", "data"});
    if (!arr) return std::nullopt;

    const auto ints = collectScopeInts(step, arr->scope);
    const int n = static_cast<int>(arr->values.size());
    int activeLen = n;
    if (auto sz = findIntByKeys(ints, {"size", "len", "length", "n", "count"})) {
        if (*sz > 0 && *sz <= n) activeLen = *sz;
    }

    VirtualSceneResult res;
    LayoutResult layout;
    layout.effectiveMode = LayoutMode::Array;

    static constexpr const char* kIndexMarkers[] = {
        "i", "j", "k", "l", "r", "low", "mid", "high", "left", "right", "pivot", "minIdx", "maxIdx", "idx"
    };

    constexpr double cellH = 62.0;
    constexpr double gap = 12.0;

    layout.sectionLabels.push_back({0.0, -28.0, arr->name + " (" + std::to_string(activeLen) + ")"});

    double curX = 0.0;
    for (int i = 0; i < n; ++i) {
        const std::string id = "arr:" + arr->name + ":" + std::to_string(i);
        const std::string& val = arr->values[static_cast<size_t>(i)];
        const double cellW = std::clamp(val.size() * 9.5 + 32.0, 74.0, 210.0);

        GraphNode node;
        node.addr = "[" + std::to_string(i) + "]";
        node.type = arr->name;
        node.fields = {{"val", val}, {"idx", std::to_string(i)}};
        res.graph.nodes[id] = std::move(node);
        res.graph.roots.push_back(id);

        layout.positions[id] = {curX, 0.0, cellW, cellH, 0};
        curX += cellW + gap;
        if (i >= activeLen) {
            layout.dimmedNodes.insert(id);
        }

        for (const char* mk : kIndexMarkers) {
            if (auto it = ints.find(mk); it != ints.end() && it->second == i) {
                res.pointers[id].push_back(std::string(mk) + "=" + std::to_string(i));
            }
        }
    }

    recomputeBoundsAndLevels(layout);
    res.precomputedLayout = std::move(layout);
    res.statusBanner = "Array: " + arr->name + "[0.." + std::to_string(std::max(0, activeLen - 1)) + "]";
    return res;
}

std::optional<VirtualSceneResult> buildStackScene(const TraceStep& step) {
    const ArraySlice* arr = pickBestArray(step, {"stack", "st", "array", "data"});
    if (!arr) return std::nullopt;

    const auto ints = collectScopeInts(step, arr->scope);
    const int n = static_cast<int>(arr->values.size());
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

    VirtualSceneResult res;
    LayoutResult layout;
    layout.effectiveMode = LayoutMode::Stack;

    double cellW = 112.0;
    for (int i = 0; i < cap; ++i) {
        cellW = std::max(cellW, std::clamp(arr->values[static_cast<size_t>(i)].size() * 9.5 + 40.0, 112.0, 220.0));
    }
    constexpr double cellH = 52.0;
    constexpr double gap = 10.0;

    layout.sectionLabels.push_back({0.0, -28.0, "Stack: " + arr->name + " (top=" + std::to_string(top) + ")"});

    for (int i = 0; i < cap; ++i) {
        const std::string id = "stack:" + arr->name + ":" + std::to_string(i);
        GraphNode node;
        node.addr = "[" + std::to_string(i) + "]";
        node.type = "slot[" + std::to_string(i) + "]";
        node.fields = {{"val", arr->values[static_cast<size_t>(i)]}};
        res.graph.nodes[id] = std::move(node);
        res.graph.roots.push_back(id);

        const int rowFromTop = (cap - 1) - i;
        layout.positions[id] = {0.0, rowFromTop * (cellH + gap), cellW, cellH, rowFromTop};

        if (i > top) {
            layout.dimmedNodes.insert(id);
        }
        if (i == top) {
            res.pointers[id].push_back("top=" + std::to_string(top));
            layout.nodeAccentColors[id] = "#34d399";
        }
    }

    recomputeBoundsAndLevels(layout);
    res.precomputedLayout = std::move(layout);
    res.statusBanner = "Stack: " + arr->name + " • top=" + std::to_string(top) + " / cap=" + std::to_string(cap);
    return res;
}

std::optional<VirtualSceneResult> buildQueueScene(const TraceStep& step) {
    const ArraySlice* arr = pickBestArray(step, {"queue", "q", "buf", "ring", "data", "array"});
    if (!arr) return std::nullopt;

    const auto ints = collectScopeInts(step, arr->scope);
    const int n = static_cast<int>(arr->values.size());
    int cap = n;
    if (auto c = findIntByKeys(ints, {"capacity", "cap"})) {
        if (*c > 0 && *c <= n) cap = *c;
    }

    const int front = findIntByKeys(ints, {"front", "head", "f"}).value_or(0);
    const int rear = findIntByKeys(ints, {"rear", "tail", "back", "r"}).value_or(cap - 1);
    const std::optional<int> sizeOpt = findIntByKeys(ints, {"size", "count", "len"});

    VirtualSceneResult res;
    LayoutResult layout;
    layout.effectiveMode = LayoutMode::Queue;

    constexpr double cellH = 62.0;
    constexpr double gap = 12.0;

    layout.sectionLabels.push_back({
        0.0, -28.0,
        "Queue: " + arr->name + " (front=" + std::to_string(front) + ", rear=" + std::to_string(rear) + ")"
    });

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
        const std::string id = "queue:" + arr->name + ":" + std::to_string(i);
        const std::string& val = arr->values[static_cast<size_t>(i)];
        const double cellW = std::clamp(val.size() * 9.5 + 34.0, 78.0, 210.0);

        GraphNode node;
        node.addr = "[" + std::to_string(i) + "]";
        node.type = "slot[" + std::to_string(i) + "]";
        node.fields = {{"val", val}};
        res.graph.nodes[id] = std::move(node);
        res.graph.roots.push_back(id);

        layout.positions[id] = {curX, 0.0, cellW, cellH, 0};
        curX += cellW + gap;

        if (!isSlotActive(i)) {
            layout.dimmedNodes.insert(id);
        }
        if (i == front && (!sizeOpt.has_value() || *sizeOpt > 0)) {
            res.pointers[id].push_back("front=" + std::to_string(front));
            layout.nodeAccentColors[id] = "#38bdf8";
        }
        if (i == rear && (!sizeOpt.has_value() || *sizeOpt > 0)) {
            res.pointers[id].push_back("rear=" + std::to_string(rear));
            layout.nodeAccentColors[id] = "#c084fc";
        }
    }

    if (front >= 0 && rear >= 0 && front < cap && rear < cap && rear < front &&
        (!sizeOpt.has_value() || *sizeOpt > 0)) {
        layout.edges.push_back({
            "queue:" + arr->name + ":" + std::to_string(cap - 1),
            "queue:" + arr->name + ":0",
            "wrap",
            false,
            false,
            true,
            true,
            "#c084fc",
        });
    }

    recomputeBoundsAndLevels(layout);
    res.precomputedLayout = std::move(layout);
    res.statusBanner = "Queue: " + arr->name + " • front=" + std::to_string(front) + " rear=" + std::to_string(rear);
    return res;
}

std::optional<VirtualSceneResult> buildHashTableScene(const TraceStep& step) {
    static const std::regex kBucketRe(R"((?:^|\.)([A-Za-z_][A-Za-z0-9_]*)\[(\d+)\]$)");
    std::map<int, std::string> bucketHeads;
    std::string bucketArrayName = "buckets";

    for (const auto& [addr, tags] : step.pointers) {
        for (const auto& tag : tags) {
            std::smatch m;
            if (std::regex_search(tag, m, kBucketRe)) {
                bucketArrayName = m[1].str();
                int idx = std::stoi(m[2].str());
                bucketHeads[idx] = addr;
            }
        }
    }

    if (!bucketHeads.empty() && !step.graph.nodes.empty()) {
        VirtualSceneResult res;
        res.graph = step.graph;
        res.pointers = step.pointers;

        LayoutResult layout;
        layout.effectiveMode = LayoutMode::HashTable;

        const int maxIdx = bucketHeads.rbegin()->first;
        const int numBuckets = std::max(maxIdx + 1, static_cast<int>(bucketHeads.size()));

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

        layout.sectionLabels.push_back({0.0, -28.0, "Hash Table: " + bucketArrayName + "[" + std::to_string(numBuckets) + "]"});

        std::unordered_set<std::string> placed;
        for (int b = 0; b < numBuckets; ++b) {
            const std::string bid = "bucket:" + std::to_string(b);
            GraphNode bNode;
            bNode.addr = "[" + std::to_string(b) + "]";
            bNode.type = bucketArrayName;
            bNode.fields = {{"bucket", std::to_string(b)}};
            res.graph.nodes[bid] = std::move(bNode);
            res.graph.roots.push_back(bid);

            const double y = b * rowStepY;
            layout.positions[bid] = {0.0, y, bW, bH, b};

            auto bit = bucketHeads.find(b);
            if (bit == bucketHeads.end()) {
                layout.dimmedNodes.insert(bid);
                continue;
            }

            std::string cur = bit->second;
            double x = bW + hGap;
            std::string prevId = bid;
            std::string prevLabel = "head";

            while (!cur.empty() && !placed.contains(cur) && res.graph.nodes.contains(cur)) {
                placed.insert(cur);
                const NodeSize sz = estimateNodeSize(res.graph.nodes[cur], AppSettings{});
                layout.positions[cur] = {x, y - (sz.height - bH) / 2.0, sz.width, sz.height, b};
                layout.edges.push_back({prevId, cur, prevLabel, false, true, false, false, {}});

                x += sz.width + hGap;
                prevId = cur;
                prevLabel = "next";
                auto nit = nextOf.find(cur);
                cur = (nit != nextOf.end()) ? nit->second : "";
            }
        }

        recomputeBoundsAndLevels(layout);
        res.precomputedLayout = std::move(layout);
        res.statusBanner = "Hash Table (Chaining): " + std::to_string(numBuckets) + " buckets • " +
                           std::to_string(step.graph.nodes.size()) + " entries";
        return res;
    }

    const ArraySlice* arr = pickBestArray(step, {"hash", "table", "ht", "buckets", "slots"});
    if (!arr) return std::nullopt;

    VirtualSceneResult res;
    LayoutResult layout;
    layout.effectiveMode = LayoutMode::HashTable;
    constexpr double cellW = 84.0;
    constexpr double cellH = 60.0;
    constexpr double gap = 10.0;

    layout.sectionLabels.push_back({0.0, -28.0, "Hash Table (Open Addressing): " + arr->name});
    for (int i = 0; i < static_cast<int>(arr->values.size()); ++i) {
        const std::string id = "hash:" + arr->name + ":" + std::to_string(i);
        const std::string& val = arr->values[static_cast<size_t>(i)];
        GraphNode node;
        node.addr = "[" + std::to_string(i) + "]";
        node.type = "slot[" + std::to_string(i) + "]";
        node.fields = {{"val", val}};
        res.graph.nodes[id] = std::move(node);
        res.graph.roots.push_back(id);
        layout.positions[id] = {i * (cellW + gap), 0.0, cellW, cellH, 0};
        if (val == "-1" || val == "0" || val == "EMPTY") {
            layout.dimmedNodes.insert(id);
        }
    }

    recomputeBoundsAndLevels(layout);
    res.precomputedLayout = std::move(layout);
    res.statusBanner = "Hash Table: " + arr->name + "[" + std::to_string(arr->values.size()) + "]";
    return res;
}

std::optional<VirtualSceneResult> buildGrid2DScene(const TraceStep& step) {
    if (step.grids.empty()) return std::nullopt;
    const GridSlice& grid = step.grids.front();
    if (grid.rows <= 0 || grid.cols <= 0) return std::nullopt;

    const auto ints = collectScopeInts(step, grid.scope);
    const std::optional<int> curR = findIntByKeys(ints, {"r", "row", "i", "y"});
    const std::optional<int> curC = findIntByKeys(ints, {"c", "col", "j", "x"});

    VirtualSceneResult res;
    LayoutResult layout;
    layout.effectiveMode = LayoutMode::Grid2D;

    double cellW = 62.0;
    for (const auto& rVec : grid.values) {
        for (const auto& cVal : rVec) {
            cellW = std::max(cellW, std::clamp(cVal.size() * 9.5 + 26.0, 62.0, 160.0));
        }
    }
    constexpr double cellH = 52.0;
    constexpr double gap = 6.0;

    layout.sectionLabels.push_back({
        0.0, -28.0,
        "2D Grid: " + grid.name + " [" + std::to_string(grid.rows) + "x" + std::to_string(grid.cols) + "]"
    });

    for (int r = 0; r < grid.rows; ++r) {
        for (int c = 0; c < grid.cols; ++c) {
            const std::string id = "grid:" + grid.name + ":" + std::to_string(r) + ":" + std::to_string(c);
            const std::string val = (r < static_cast<int>(grid.values.size()) &&
                                     c < static_cast<int>(grid.values[static_cast<size_t>(r)].size()))
                                        ? grid.values[static_cast<size_t>(r)][static_cast<size_t>(c)]
                                        : "?";
            GraphNode node;
            node.addr = "(" + std::to_string(r) + "," + std::to_string(c) + ")";
            node.type = grid.name;
            node.fields = {{"v", val}};
            res.graph.nodes[id] = std::move(node);
            res.graph.roots.push_back(id);
            layout.positions[id] = {c * (cellW + gap), r * (cellH + gap), cellW, cellH, r};

            if (curR.has_value() && curC.has_value() && *curR == r && *curC == c) {
                res.pointers[id].push_back("(" + std::to_string(r) + "," + std::to_string(c) + ")");
                layout.nodeAccentColors[id] = "#fbbf24";
            }
        }
    }

    recomputeBoundsAndLevels(layout);
    res.precomputedLayout = std::move(layout);
    res.statusBanner = "Grid2D: " + grid.name + "[" + std::to_string(grid.rows) + "][" + std::to_string(grid.cols) + "]";
    return res;
}

std::optional<VirtualSceneResult> buildMultiArrayScene(const TraceStep& step, const AppSettings& settings) {
    if (step.arrays.empty() && step.structArrays.empty()) return std::nullopt;

    VirtualSceneResult res;
    LayoutResult layout;
    layout.effectiveMode = LayoutMode::MultiArray;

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

    for (const auto& sa : step.structArrays) {
        if (sa.elements.empty()) continue;
        RowMeta rm;
        rm.shortName = stripVarPrefix(sa.name);
        rm.len = static_cast<int>(sa.elements.size());
        rm.isStruct = true;
        rm.structSlice = &sa;
        rows.push_back(std::move(rm));
    }
    for (const auto& pa : step.arrays) {
        if (pa.values.empty()) continue;
        RowMeta rm;
        rm.shortName = stripVarPrefix(pa.name);
        rm.len = static_cast<int>(pa.values.size());
        rm.isStruct = false;
        rm.primSlice = &pa;
        rows.push_back(std::move(rm));
    }

    if (rows.empty()) return std::nullopt;

    constexpr double gapX = 12.0;
    constexpr double rowGapY = 64.0;
    double curY = 0.0;

    for (size_t rIdx = 0; rIdx < rows.size(); ++rIdx) {
        auto& rm = rows[rIdx];
        layout.sectionLabels.push_back({0.0, curY - 24.0, rm.shortName + "[" + std::to_string(rm.len) + "]"});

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

            res.graph.nodes[id] = std::move(node);
            res.graph.roots.push_back(id);
            layout.positions[id] = {curX, curY, sz.width, sz.height, static_cast<int>(rIdx)};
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
            layout.edges.push_back({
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

    recomputeBoundsAndLevels(layout);
    res.precomputedLayout = std::move(layout);
    res.statusBanner = "Multi-Array: " + std::to_string(rows.size()) + " array(s) • " +
                       std::to_string(layout.edges.size()) + " index link(s)";
    return res;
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
    LayoutMode mode = settings.layoutMode;

    auto isWrapperOnlyGraph = [](const GraphData& g) {
        if (g.nodes.empty()) return true;
        if (!g.edges.empty()) return false;
        for (const auto& [_, n] : g.nodes) {
            if (!n.nullEdges.empty()) return false;
        }
        return true;
    };

    if (mode == LayoutMode::Auto) {
        if (!settings.indexLinkRules.empty() || !step.structArrays.empty()) {
            mode = LayoutMode::MultiArray;
        } else if (isWrapperOnlyGraph(step.graph)) {
            const bool wasPointerGraph =
                step.graph.nodes.empty() &&
                previousMode.has_value() &&
                (*previousMode == LayoutMode::Binary ||
                 *previousMode == LayoutMode::Nary ||
                 *previousMode == LayoutMode::Graph);

            if (wasPointerGraph) {
                return std::nullopt;
            }

            if (!step.grids.empty()) {
                mode = LayoutMode::Grid2D;
            } else if (!step.arrays.empty()) {
                const auto& firstArr = step.arrays.front();
                const std::string arrLower = toLowerAscii(firstArr.name);
                const auto ints = collectScopeInts(step, firstArr.scope);
                if (arrLower.find("heap") != std::string::npos || arrLower.find("pq") != std::string::npos ||
                    arrLower.find("seg") != std::string::npos || arrLower.find("tree") != std::string::npos) {
                    mode = LayoutMode::Heap;
                } else if (arrLower.find("stack") != std::string::npos ||
                           findIntByKeys(ints, {"top", "sp"}).has_value()) {
                    mode = LayoutMode::Stack;
                } else if (arrLower.find("queue") != std::string::npos ||
                           (findIntByKeys(ints, {"front", "head"}).has_value() &&
                            findIntByKeys(ints, {"rear", "tail"}).has_value())) {
                    mode = LayoutMode::Queue;
                } else if (arrLower.find("hash") != std::string::npos || arrLower.find("bucket") != std::string::npos) {
                    mode = LayoutMode::HashTable;
                } else if (step.arrays.size() > 1) {
                    mode = LayoutMode::MultiArray;
                } else {
                    mode = LayoutMode::Array;
                }
            }
        } else {
            for (const auto& [_, tags] : step.pointers) {
                for (const auto& t : tags) {
                    const std::string tl = toLowerAscii(t);
                    if ((tl.find("bucket") != std::string::npos || tl.find("table[") != std::string::npos ||
                         tl.find("ht[") != std::string::npos) && tl.find('[') != std::string::npos) {
                        mode = LayoutMode::HashTable;
                        break;
                    }
                }
                if (mode == LayoutMode::HashTable) break;
            }
        }
    }

    switch (mode) {
        case LayoutMode::Heap: {
            auto vh = buildVirtualHeapGraph(step);
            if (!vh.has_value()) return std::nullopt;
            VirtualSceneResult out;
            out.graph = std::move(vh->graph);
            out.pointers = std::move(vh->pointers);
            out.useBinaryLayout = true;
            out.statusBanner = "Heap Tree: " + vh->arrayName + "[0.." +
                               std::to_string(std::max(0, vh->activeLen - 1)) + "] (" +
                               std::to_string(vh->activeLen) + " / " + std::to_string(vh->totalLen) + ")";
            return out;
        }
        case LayoutMode::Array:
            return buildArrayScene(step);
        case LayoutMode::Stack:
            return buildStackScene(step);
        case LayoutMode::Queue:
            return buildQueueScene(step);
        case LayoutMode::HashTable:
            return buildHashTableScene(step);
        case LayoutMode::Grid2D:
            return buildGrid2DScene(step);
        case LayoutMode::MultiArray:
            return buildMultiArrayScene(step, settings);
        default:
            return std::nullopt;
    }
}

} // namespace cviz
