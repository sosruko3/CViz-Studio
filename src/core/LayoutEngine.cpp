#include "core/LayoutEngine.hpp"
#include "core/ColorRules.hpp"
#include "core/LayoutHelpers.hpp"

#include <algorithm>
#include <cmath>
#include <queue>
#include <unordered_map>
#include <unordered_set>

namespace cviz {

using namespace detail;

namespace {

std::vector<std::string> getOrderedRoots(const GraphData& graph) {
    std::vector<std::string> roots;
    std::unordered_set<std::string> seen;

    for (const auto& r : graph.roots) {
        if (graph.nodes.contains(r) && !seen.contains(r)) {
            roots.push_back(r);
            seen.insert(r);
        }
    }
    for (const auto& [id, _] : graph.nodes) {
        if (!seen.contains(id)) {
            roots.push_back(id);
            seen.insert(id);
        }
    }
    return roots;
}

LayoutResult finalizeResult(
    LayoutMode mode,
    std::map<std::string, NodePosition> positions,
    const std::vector<GraphEdge>& visibleEdges,
    const std::unordered_set<std::string>& treeEdgeSet
) {
    LayoutResult res;
    res.effectiveMode = mode;
    res.positions = std::move(positions);

    for (const auto& e : visibleEdges) {
        const std::string key = edgeKey(e);
        const bool isSelfLoop = (e.from == e.to);
        const bool isTreeEdge = treeEdgeSet.contains(key);
        bool goesUp = false;
        auto itFrom = res.positions.find(e.from);
        auto itTo = res.positions.find(e.to);
        if (itFrom != res.positions.end() && itTo != res.positions.end()) {
            goesUp = itTo->second.level <= itFrom->second.level;
        }
        const bool isBack = !isTreeEdge && (isBackLabel(e.label) || goesUp || isSelfLoop);
        res.edges.push_back({e.from, e.to, e.label, isSelfLoop, isTreeEdge, isBack, false, {}});
    }

    recomputeBoundsAndLevels(res);
    return res;
}

LayoutResult layoutBinary(
    const GraphData& graph,
    const std::vector<GraphEdge>& visibleEdges,
    const std::map<std::string, NodeSize>& nodeSizes
) {
    const auto orderedRoots = getOrderedRoots(graph);
    std::unordered_map<std::string, std::vector<GraphEdge>> outByNode;
    for (const auto& [id, _] : graph.nodes) outByNode[id] = {};
    for (const auto& e : visibleEdges) {
        if (e.from != e.to && !isBackLabel(e.label)) {
            outByNode[e.from].push_back(e);
        }
    }

    struct BinChildren {
        std::string left;
        std::string right;
        std::vector<std::string> extra;
    };

    std::unordered_set<std::string> visited;
    std::unordered_set<std::string> treeEdgeSet;
    std::unordered_map<std::string, BinChildren> childrenMap;
    std::vector<std::string> componentRoots;

    auto buildSpanning = [&](const std::string& rootId) {
        std::queue<std::string> q;
        q.push(rootId);
        visited.insert(rootId);
        while (!q.empty()) {
            const std::string u = q.front();
            q.pop();

            const auto& outgoing = outByNode[u];
            std::optional<GraphEdge> leftEdge;
            std::optional<GraphEdge> rightEdge;
            std::vector<GraphEdge> extra;

            for (const auto& e : outgoing) {
                if (visited.contains(e.to)) continue;
                if (!leftEdge.has_value() && isLeftLabel(e.label)) leftEdge = e;
                else if (!rightEdge.has_value() && isRightLabel(e.label)) rightEdge = e;
                else extra.push_back(e);
            }

            if (!leftEdge.has_value() && !extra.empty()) {
                leftEdge = extra.front();
                extra.erase(extra.begin());
            }
            if (!rightEdge.has_value() && !extra.empty()) {
                rightEdge = extra.front();
                extra.erase(extra.begin());
            }

            BinChildren entry;
            if (leftEdge.has_value() && !visited.contains(leftEdge->to)) {
                visited.insert(leftEdge->to);
                entry.left = leftEdge->to;
                treeEdgeSet.insert(edgeKey(*leftEdge));
                q.push(leftEdge->to);
            }
            if (rightEdge.has_value() && !visited.contains(rightEdge->to)) {
                visited.insert(rightEdge->to);
                entry.right = rightEdge->to;
                treeEdgeSet.insert(edgeKey(*rightEdge));
                q.push(rightEdge->to);
            }
            for (const auto& ex : extra) {
                if (!visited.contains(ex.to)) {
                    visited.insert(ex.to);
                    entry.extra.push_back(ex.to);
                    treeEdgeSet.insert(edgeKey(ex));
                    q.push(ex.to);
                }
            }
            childrenMap[u] = std::move(entry);
        }
    };

    for (const auto& r : orderedRoots) {
        if (!visited.contains(r)) {
            componentRoots.push_back(r);
            buildSpanning(r);
        }
    }

    const double levelStepY = maxNodeHeight(nodeSizes) + 78.0;
    constexpr double hGap = 36.0;
    constexpr double compGap = 96.0;

    std::map<std::string, NodePosition> positions;
    double xCursor = 0.0;

    auto placeInorder = [&](auto& self, const std::string& u, int depth) -> void {
        const auto it = childrenMap.find(u);
        if (it != childrenMap.end() && !it->second.left.empty()) {
            self(self, it->second.left, depth + 1);
        }

        const NodeSize sz = sizeOrDefault(nodeSizes, u);
        positions[u] = {xCursor, depth * levelStepY, sz.width, sz.height, depth};
        xCursor += sz.width + hGap;

        if (it != childrenMap.end()) {
            if (!it->second.right.empty()) self(self, it->second.right, depth + 1);
            for (const auto& ex : it->second.extra) self(self, ex, depth + 1);
        }
    };

    for (size_t i = 0; i < componentRoots.size(); ++i) {
        if (i > 0) xCursor += compGap;
        placeInorder(placeInorder, componentRoots[i], 0);
    }

    return finalizeResult(LayoutMode::Binary, std::move(positions), visibleEdges, treeEdgeSet);
}

LayoutResult layoutNary(
    const GraphData& graph,
    const std::vector<GraphEdge>& visibleEdges,
    const std::map<std::string, NodeSize>& nodeSizes
) {
    const auto orderedRoots = getOrderedRoots(graph);
    std::unordered_map<std::string, std::vector<GraphEdge>> outByNode;
    for (const auto& [id, _] : graph.nodes) outByNode[id] = {};
    for (const auto& e : visibleEdges) {
        if (e.from != e.to && !isBackLabel(e.label)) outByNode[e.from].push_back(e);
    }

    std::unordered_set<std::string> visited;
    std::unordered_set<std::string> treeEdgeSet;
    std::unordered_map<std::string, std::vector<std::string>> childrenMap;
    std::vector<std::string> componentRoots;

    auto buildTree = [&](const std::string& rootId) {
        std::queue<std::string> q;
        q.push(rootId);
        visited.insert(rootId);
        while (!q.empty()) {
            const std::string u = q.front();
            q.pop();
            std::vector<std::string> ch;
            for (const auto& e : outByNode[u]) {
                if (!visited.contains(e.to)) {
                    visited.insert(e.to);
                    ch.push_back(e.to);
                    treeEdgeSet.insert(edgeKey(e));
                    q.push(e.to);
                }
            }
            childrenMap[u] = std::move(ch);
        }
    };

    for (const auto& r : orderedRoots) {
        if (!visited.contains(r)) {
            componentRoots.push_back(r);
            buildTree(r);
        }
    }

    const double levelStepY = maxNodeHeight(nodeSizes) + 80.0;
    constexpr double hGap = 38.0;
    constexpr double compGap = 96.0;

    std::unordered_map<std::string, double> subWidth;
    auto measure = [&](auto& self, const std::string& u) -> double {
        const NodeSize sz = sizeOrDefault(nodeSizes, u);
        const auto& ch = childrenMap[u];
        if (ch.empty()) {
            subWidth[u] = sz.width;
            return sz.width;
        }
        double total = 0.0;
        for (size_t i = 0; i < ch.size(); ++i) {
            if (i > 0) total += hGap;
            total += self(self, ch[i]);
        }
        const double w = std::max(sz.width, total);
        subWidth[u] = w;
        return w;
    };

    std::map<std::string, NodePosition> positions;
    auto assign = [&](auto& self, const std::string& u, double leftX, int depth) -> void {
        const NodeSize sz = sizeOrDefault(nodeSizes, u);
        const double w = subWidth.contains(u) ? subWidth[u] : sz.width;
        const double x = leftX + (w - sz.width) / 2.0;
        const double y = depth * levelStepY;
        positions[u] = {x, y, sz.width, sz.height, depth};

        const auto& ch = childrenMap[u];
        if (ch.empty()) return;
        double childrenTotal = 0.0;
        for (size_t i = 0; i < ch.size(); ++i) {
            if (i > 0) childrenTotal += hGap;
            childrenTotal += subWidth.contains(ch[i]) ? subWidth[ch[i]] : 88.0;
        }
        double curX = leftX + (w - childrenTotal) / 2.0;
        for (const auto& c : ch) {
            self(self, c, curX, depth + 1);
            curX += (subWidth.contains(c) ? subWidth[c] : 88.0) + hGap;
        }
    };

    double cursorX = 0.0;
    for (size_t i = 0; i < componentRoots.size(); ++i) {
        if (i > 0) cursorX += compGap;
        const double w = measure(measure, componentRoots[i]);
        assign(assign, componentRoots[i], cursorX, 0);
        cursorX += w;
    }

    return finalizeResult(LayoutMode::Nary, std::move(positions), visibleEdges, treeEdgeSet);
}

LayoutResult layoutGraph(
    const GraphData& graph,
    const std::vector<GraphEdge>& visibleEdges,
    const std::map<std::string, NodeSize>& nodeSizes,
    bool forceDllChainMode = false
) {
    const auto orderedRoots = getOrderedRoots(graph);
    std::vector<GraphEdge> structural;
    for (const auto& e : visibleEdges) {
        if (e.from == e.to) continue;
        if (forceDllChainMode) {
            if (isRightLabel(e.label) || isNextLabel(e.label)) structural.push_back(e);
        } else if (!isBackLabel(e.label)) {
            structural.push_back(e);
        }
    }

    std::unordered_map<std::string, std::vector<GraphEdge>> outByNode;
    for (const auto& [id, _] : graph.nodes) outByNode[id] = {};
    for (const auto& e : structural) outByNode[e.from].push_back(e);

    size_t maxOut = 0;
    for (const auto& [_, edges] : outByNode) maxOut = std::max(maxOut, edges.size());

    std::unordered_set<std::string> treeEdgeSet;
    std::map<std::string, NodePosition> positions;
    const double maxH = maxNodeHeight(nodeSizes);

    if (maxOut <= 1) {
        std::unordered_set<std::string> visited;
        constexpr double hGap = 72.0;
        const double rowStepY = maxH + 88.0;
        int row = 0;

        for (const auto& r : orderedRoots) {
            if (visited.contains(r)) continue;
            std::string cur = r;
            double x = 0.0;
            int col = 0;
            while (!cur.empty() && !visited.contains(cur)) {
                visited.insert(cur);
                const NodeSize sz = sizeOrDefault(nodeSizes, cur);
                positions[cur] = {x, row * rowStepY, sz.width, sz.height, col};
                x += sz.width + hGap;
                ++col;
                const auto& out = outByNode[cur];
                if (!out.empty() && !visited.contains(out.front().to)) {
                    treeEdgeSet.insert(edgeKey(out.front()));
                    cur = out.front().to;
                } else {
                    cur.clear();
                }
            }
            ++row;
        }
        return finalizeResult(LayoutMode::Graph, std::move(positions), visibleEdges, treeEdgeSet);
    }

    std::unordered_set<std::string> visited;
    std::map<int, std::vector<std::string>> layers;
    std::unordered_map<std::string, std::vector<std::string>> parentsMap;

    for (const auto& r : orderedRoots) {
        if (visited.contains(r)) continue;
        std::queue<std::pair<std::string, int>> q;
        q.push({r, 0});
        visited.insert(r);
        while (!q.empty()) {
            auto [id, lvl] = q.front();
            q.pop();
            layers[lvl].push_back(id);
            for (const auto& e : outByNode[id]) {
                parentsMap[e.to].push_back(id);
                if (!visited.contains(e.to)) {
                    visited.insert(e.to);
                    treeEdgeSet.insert(edgeKey(e));
                    q.push({e.to, lvl + 1});
                }
            }
        }
    }

    const double levelStepY = maxH + 86.0;
    constexpr double hGap = 52.0;
    std::unordered_map<std::string, double> xCenterMap;

    for (auto& [lvl, ids] : layers) {
        if (lvl > 0) {
            std::sort(ids.begin(), ids.end(), [&](const std::string& a, const std::string& b) {
                auto avgParentX = [&](const std::string& id) {
                    double sum = 0.0;
                    int cnt = 0;
                    for (const auto& p : parentsMap[id]) {
                        if (auto it = xCenterMap.find(p); it != xCenterMap.end()) {
                            sum += it->second;
                            ++cnt;
                        }
                    }
                    return cnt > 0 ? (sum / cnt) : 0.0;
                };
                return avgParentX(a) < avgParentX(b);
            });
        }

        double totalW = 0.0;
        for (size_t i = 0; i < ids.size(); ++i) {
            const NodeSize sz = sizeOrDefault(nodeSizes, ids[i]);
            totalW += sz.width + (i > 0 ? hGap : 0.0);
        }

        double x = -totalW / 2.0;
        for (const auto& id : ids) {
            const NodeSize sz = sizeOrDefault(nodeSizes, id);
            positions[id] = {x, lvl * levelStepY, sz.width, sz.height, lvl};
            xCenterMap[id] = x + sz.width / 2.0;
            x += sz.width + hGap;
        }
    }

    return finalizeResult(LayoutMode::Graph, std::move(positions), visibleEdges, treeEdgeSet);
}

} // namespace

NodeSize estimateNodeSize(const GraphNode& node, const AppSettings& settings) {
    const size_t nFields = node.fields.size();
    const bool compact = (nFields <= 1) || !settings.showAllFields;
    const double addrMinWidth = settings.showAddresses
        ? (static_cast<double>(node.addr.size()) * 7.2 + 28.0)
        : 0.0;

    if (compact) {
        auto primaryKey = resolvePrimaryField(node, settings.primaryField);
        std::string valStr = node.type.empty() ? "?" : node.type;
        if (primaryKey.has_value()) {
            if (auto fv = node.findField(*primaryKey)) {
                valStr = *fv;
            }
        }
        const double contentW = std::max(valStr.size() * 10.0 + 44.0, addrMinWidth);
        const double width = std::clamp(contentW, 72.0, 220.0);
        const double height = settings.showAddresses ? 78.0 : 64.0;
        return {width, height, true};
    }

    size_t maxRowChars = (node.type.empty() ? 4 : node.type.size()) + 6;
    for (const auto& [k, v] : node.fields) {
        maxRowChars = std::max(maxRowChars, k.size() + v.size() + 4);
    }
    const double contentW = std::max(maxRowChars * 7.6 + 34.0, addrMinWidth);
    const double width = std::clamp(contentW, 132.0, 260.0);
    const double headerH = settings.showAddresses ? 44.0 : 30.0;
    const double rowsH = static_cast<double>(nFields) * 22.0 + 12.0;
    return {width, headerH + rowsH, false};
}

bool LayoutEngine::isLeftRightDllChain(const GraphData& graph, const std::vector<GraphEdge>& visibleEdges) {
    if (graph.nodes.size() < 2) return false;

    std::unordered_map<std::string, std::string> rightTarget;
    std::unordered_map<std::string, std::string> leftTarget;
    std::unordered_map<std::string, int> rightInDegree;
    for (const auto& [id, _] : graph.nodes) rightInDegree[id] = 0;

    bool hasAnyLeftOrRight = false;
    for (const auto& e : visibleEdges) {
        if (isLeftLabel(e.label)) {
            hasAnyLeftOrRight = true;
            if (e.from == e.to) return false;
            if (leftTarget.contains(e.from)) return false;
            leftTarget[e.from] = e.to;
        } else if (isRightLabel(e.label)) {
            hasAnyLeftOrRight = true;
            if (e.from == e.to) return false;
            if (rightTarget.contains(e.from)) return false;
            rightTarget[e.from] = e.to;
            rightInDegree[e.to]++;
        } else {
            if (!isBackLabel(e.label)) return false;
        }
    }

    if (!hasAnyLeftOrRight || rightTarget.empty()) return false;
    if (leftTarget.size() != rightTarget.size()) return false;

    for (const auto& [u, v] : rightTarget) {
        if (rightInDegree[v] > 1) return false;
        auto it = leftTarget.find(v);
        if (it == leftTarget.end() || it->second != u) return false;
    }
    return true;
}

LayoutMode LayoutEngine::detectAutoMode(
    const GraphData& graph,
    const std::vector<GraphEdge>& visibleEdges,
    std::optional<LayoutMode> previousMode
) {
    if (graph.nodes.empty()) return LayoutMode::Binary;
    if (isLeftRightDllChain(graph, visibleEdges)) return LayoutMode::Graph;

    std::vector<GraphEdge> structuralEdges;
    for (const auto& e : visibleEdges) {
        if (!isBackLabel(e.label) && e.from != e.to) structuralEdges.push_back(e);
    }

    int binaryLikeCount = 0;
    int nextLikeCount = 0;
    int indexedChildCount = 0;
    std::unordered_map<std::string, int> outDeg;
    std::unordered_map<std::string, std::vector<std::string>> adj;
    for (const auto& [id, _] : graph.nodes) {
        outDeg[id] = 0;
        adj[id] = {};
    }

    for (const auto& e : structuralEdges) {
        if (isLeftLabel(e.label) || isRightLabel(e.label)) binaryLikeCount++;
        if (isNextLabel(e.label)) nextLikeCount++;
        if (isIndexedChildLabel(e.label)) indexedChildCount++;
        outDeg[e.from]++;
        adj[e.from].push_back(e.to);
    }

    if (structuralEdges.empty()) {
        for (const auto& [_, node] : graph.nodes) {
            for (const auto& n : node.nullEdges) {
                if (isLeftLabel(n) || isRightLabel(n)) return LayoutMode::Binary;
                if (isNextLabel(n)) return LayoutMode::Graph;
            }
        }
        return LayoutMode::Binary;
    }

    if (indexedChildCount > 0 && indexedChildCount >= binaryLikeCount) return LayoutMode::Nary;
    if (previousMode == LayoutMode::Binary && binaryLikeCount > 0) return LayoutMode::Binary;
    if (binaryLikeCount >= structuralEdges.size() * 0.5) return LayoutMode::Binary;
    if (nextLikeCount >= structuralEdges.size() * 0.5) return LayoutMode::Graph;

    std::unordered_set<std::string> visited;
    std::unordered_set<std::string> inStack;
    bool hasCycle = false;
    std::unordered_map<std::string, int> inDeg;
    for (const auto& e : structuralEdges) inDeg[e.to]++;
    bool hasSharedChild = false;
    for (const auto& [_, d] : inDeg) {
        if (d > 1) {
            hasSharedChild = true;
            break;
        }
    }

    auto dfs = [&](auto& self, const std::string& u) -> void {
        visited.insert(u);
        inStack.insert(u);
        for (const auto& v : adj[u]) {
            if (inStack.contains(v)) hasCycle = true;
            else if (!visited.contains(v)) self(self, v);
        }
        inStack.erase(u);
    };

    for (const auto& id : getOrderedRoots(graph)) {
        if (!visited.contains(id)) dfs(dfs, id);
    }

    if (hasCycle || hasSharedChild) return LayoutMode::Graph;
    int maxOut = 0;
    for (const auto& [_, d] : outDeg) maxOut = std::max(maxOut, d);
    if (maxOut <= 1) return LayoutMode::Graph;
    return LayoutMode::Nary;
}

LayoutResult LayoutEngine::compute(
    const GraphData& graph,
    const AppSettings& settings,
    const std::map<std::string, NodeSize>& nodeSizes,
    std::optional<LayoutMode> previousMode
) {
    std::unordered_set<std::string> hiddenSet;
    for (const auto& h : settings.hiddenEdges) {
        if (!h.empty()) hiddenSet.insert(h);
    }

    std::vector<GraphEdge> visibleEdges;
    for (const auto& e : graph.edges) {
        if (!hiddenSet.contains(e.label) &&
            graph.nodes.contains(e.from) &&
            graph.nodes.contains(e.to)) {
            visibleEdges.push_back(e);
        }
    }

    LayoutMode mode = settings.layoutMode;
    bool isDllChain = false;
    if (mode == LayoutMode::Auto) {
        isDllChain = isLeftRightDllChain(graph, visibleEdges);
        mode = detectAutoMode(graph, visibleEdges, previousMode);
    }

    switch (mode) {
        case LayoutMode::Binary:
        case LayoutMode::Heap:
            return layoutBinary(graph, visibleEdges, nodeSizes);
        case LayoutMode::Nary:
            return layoutNary(graph, visibleEdges, nodeSizes);
        case LayoutMode::Graph:
            return layoutGraph(graph, visibleEdges, nodeSizes, isDllChain);
        default:
            return layoutBinary(graph, visibleEdges, nodeSizes);
    }
}

} // namespace cviz
