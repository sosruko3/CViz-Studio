#include "core/TraceHistoryAnalyzer.hpp"
#include "core/AsmParser.hpp"
#include "core/VirtualSceneBuilder.hpp"

#include <algorithm>
#include <map>
#include <queue>
#include <unordered_map>
#include <unordered_set>

namespace cviz {

namespace {

bool isMemoryAddress(const std::string& addr) {
    return addr.size() > 2 && addr[0] == '0' && (addr[1] == 'x' || addr[1] == 'X');
}

std::optional<HeapAlloc> findHeapAlloc(const TraceStep& step, const std::string& normAddr) {
    if (normAddr.empty()) return std::nullopt;
    for (const auto& ha : step.memory.activeLeaks) {
        if (AsmParser::normalizeAddrHex(ha.addr) == normAddr) {
            return ha;
        }
    }
    return std::nullopt;
}

std::string summarizeNodeFields(const GraphNode& n) {
    if (n.fields.empty()) return n.type;
    std::string out;
    const size_t limit = std::min<size_t>(2, n.fields.size());
    for (size_t i = 0; i < limit; ++i) {
        if (!out.empty()) out += ", ";
        out += n.fields[i].first + "=" + n.fields[i].second;
    }
    return out;
}

std::map<std::string, std::string> collectOutgoingEdgeTargets(const GraphData& graph, const std::string& from) {
    std::map<std::string, std::string> out;
    for (const auto& e : graph.edges) {
        if (e.from == from) {
            out[e.label] = e.to;
        }
    }
    return out;
}

std::string findEdgeTarget(const GraphData& graph, const std::string& from, const std::string& label) {
    for (const auto& e : graph.edges) {
        if (e.from == from && e.label == label) {
            return e.to;
        }
    }
    return {};
}

std::vector<std::string> buildChangeSummary(
    const GraphNode& prevNode,
    const GraphNode& curNode,
    const std::map<std::string, std::string>& prevOut,
    const std::map<std::string, std::string>& curOut
) {
    std::vector<std::string> parts;
    for (const auto& [fk, fv] : curNode.fields) {
        auto pf = prevNode.findField(fk);
        if (!pf.has_value()) {
            parts.push_back(fk + "=" + fv);
        } else if (*pf != fv) {
            parts.push_back(fk + ": " + *pf + " -> " + fv);
        }
    }
    for (const auto& [lbl, target] : curOut) {
        auto pit = prevOut.find(lbl);
        if (pit == prevOut.end() || pit->second != target) {
            parts.push_back(lbl + " -> " + target);
        }
    }
    for (const auto& [lbl, _] : prevOut) {
        if (!curOut.contains(lbl)) {
            parts.push_back(lbl + " -> NULL");
        }
    }
    return parts;
}

std::string joinParts(const std::vector<std::string>& parts) {
    std::string out;
    const size_t limit = std::min<size_t>(2, parts.size());
    for (size_t i = 0; i < limit; ++i) {
        if (!out.empty()) out += "; ";
        out += parts[i];
    }
    if (parts.size() > 2) out += " (+more)";
    return out;
}

} // namespace

std::string TraceHistoryAnalyzer::edgeKeyString(
    const std::string& from,
    const std::string& label,
    const std::string& to
) {
    return from + "|" + label + "|" + to;
}

GraphData TraceHistoryAnalyzer::resolveStepGraph(const TraceStep& step, const AppSettings& settings) {
    if (auto vs = buildVirtualScene(step, settings)) {
        return std::move(vs->graph);
    }
    return step.graph;
}

std::optional<NodeHistory> TraceHistoryAnalyzer::analyzeNodeHistory(
    const TraceResult& trace,
    const AppSettings& settings,
    const std::string& addr,
    int anchorStep
) {
    if (trace.steps.empty() || addr.empty()) return std::nullopt;

    const int n = static_cast<int>(trace.steps.size());
    std::vector<GraphData> graphs(static_cast<size_t>(n));
    std::vector<bool> present(static_cast<size_t>(n), false);
    for (int i = 0; i < n; ++i) {
        graphs[static_cast<size_t>(i)] = resolveStepGraph(trace.steps[static_cast<size_t>(i)], settings);
        present[static_cast<size_t>(i)] = graphs[static_cast<size_t>(i)].nodes.contains(addr);
    }

    int effectiveAnchor = std::clamp(anchorStep, 0, n - 1);
    if (!present[static_cast<size_t>(effectiveAnchor)]) {
        // Fallback: closest step where addr exists
        int found = -1;
        for (int i = 0; i < n; ++i) {
            if (present[static_cast<size_t>(i)]) {
                found = i;
                break;
            }
        }
        if (found < 0) return std::nullopt;
        effectiveAnchor = found;
    }

    const bool memAddr = isMemoryAddress(addr);
    const std::string normAddr = memAddr ? AsmParser::normalizeAddrHex(addr) : std::string{};
    const auto anchorAlloc = memAddr
        ? findHeapAlloc(trace.steps[static_cast<size_t>(effectiveAnchor)], normAddr)
        : std::nullopt;

    auto sameAllocInstance = [&](int stepIdx) -> bool {
        if (!present[static_cast<size_t>(stepIdx)]) return false;
        if (!anchorAlloc.has_value()) return true;
        auto curAlloc = findHeapAlloc(trace.steps[static_cast<size_t>(stepIdx)], normAddr);
        if (!curAlloc.has_value()) return true;
        return curAlloc->allocStep == anchorAlloc->allocStep;
    };

    int winStart = 0;
    int winEnd = n - 1;
    if (memAddr) {
        winStart = effectiveAnchor;
        while (winStart > 0 && sameAllocInstance(winStart - 1)) {
            --winStart;
        }
        winEnd = effectiveAnchor;
        while (winEnd + 1 < n && sameAllocInstance(winEnd + 1)) {
            ++winEnd;
        }
    }

    NodeHistory hist;
    hist.addr = addr;

    bool hasPrevPresent = false;
    GraphNode prevNode;
    std::map<std::string, std::string> prevOut;
    bool firstAllocRecorded = false;

    for (int i = winStart; i <= winEnd; ++i) {
        const size_t ui = static_cast<size_t>(i);
        const auto& step = trace.steps[ui];
        const auto& graph = graphs[ui];
        const auto nit = graph.nodes.find(addr);
        if (nit == graph.nodes.end()) {
            if (hasPrevPresent) {
                if (!memAddr) {
                    hist.markers.push_back({i, TimelineMarkerKind::Free, "Removed from active view"});
                    hist.freeStep = i;
                }
                hasPrevPresent = false;
            }
            continue;
        }

        const GraphNode& curNode = nit->second;
        if (hist.typeName.empty()) hist.typeName = curNode.type;
        const auto curOut = collectOutgoingEdgeTargets(graph, addr);

        if (!firstAllocRecorded) {
            firstAllocRecorded = true;
            hist.allocStep = i;
            if (auto ha = findHeapAlloc(step, normAddr)) {
                hist.allocFile = ha->file;
                hist.allocLine = ha->line;
            } else {
                hist.allocFile = step.file;
                hist.allocLine = step.line;
            }
            hist.markers.push_back({i, TimelineMarkerKind::Alloc, "Created (" + summarizeNodeFields(curNode) + ")"});
            hist.changeSteps.push_back(i);
        } else if (!hasPrevPresent) {
            // Re-entered active window for a synthetic bucket (e.g. stack/queue slot pushed again)
            hist.freeStep = -1;
            hist.markers.push_back({i, TimelineMarkerKind::Mutation, "Re-added (" + summarizeNodeFields(curNode) + ")"});
            hist.changeSteps.push_back(i);
        } else {
            const auto diffs = buildChangeSummary(prevNode, curNode, prevOut, curOut);
            if (!diffs.empty()) {
                hist.markers.push_back({i, TimelineMarkerKind::Mutation, joinParts(diffs)});
                hist.changeSteps.push_back(i);
            }
        }

        prevNode = curNode;
        prevOut = curOut;
        hasPrevPresent = true;
    }

    // For heap addresses, check the exact step after winEnd if still within trace
    if (memAddr && winEnd + 1 < n && hist.allocStep >= 0) {
        hist.freeStep = winEnd + 1;
        hist.markers.push_back({hist.freeStep, TimelineMarkerKind::Free, "Freed / unreachable"});
        hist.changeSteps.push_back(hist.freeStep);
    }

    return hist;
}

EdgeHistory TraceHistoryAnalyzer::analyzeEdgeHistory(
    const TraceResult& trace,
    const AppSettings& settings,
    const std::string& from,
    const std::string& label,
    const std::string& currentTo,
    int anchorStep
) {
    EdgeHistory hist;
    hist.key = {from, label, currentTo};
    if (trace.steps.empty()) return hist;

    const int n = static_cast<int>(trace.steps.size());
    const int clampedAnchor = std::clamp(anchorStep, 0, n - 1);

    std::string prevTarget;
    bool initialized = false;

    for (int i = 0; i < n; ++i) {
        const size_t ui = static_cast<size_t>(i);
        const auto& step = trace.steps[ui];
        const GraphData graph = resolveStepGraph(step, settings);
        const std::string target = findEdgeTarget(graph, from, label);

        if (!initialized) {
            initialized = true;
            prevTarget = target;
            if (!target.empty()) {
                hist.markers.push_back({i, TimelineMarkerKind::Alloc, label + " -> " + target});
                hist.rewireSteps.push_back(i);
                if (i <= clampedAnchor && target == currentTo) {
                    hist.lastWiredStep = i;
                    hist.lastWiredFile = step.file;
                    hist.lastWiredLine = step.line;
                }
            }
            continue;
        }

        if (target != prevTarget) {
            if (target.empty()) {
                hist.markers.push_back({i, TimelineMarkerKind::Free, label + " -> NULL"});
            } else {
                hist.markers.push_back({i, TimelineMarkerKind::Mutation, label + " -> " + target});
                if (i <= clampedAnchor && target == currentTo) {
                    hist.lastWiredStep = i;
                    hist.lastWiredFile = step.file;
                    hist.lastWiredLine = step.line;
                }
            }
            hist.rewireSteps.push_back(i);
            prevTarget = target;
        }
    }

    if (hist.lastWiredStep < 0 && !hist.rewireSteps.empty()) {
        for (int s : hist.rewireSteps) {
            if (s <= clampedAnchor) hist.lastWiredStep = s;
        }
        if (hist.lastWiredStep < 0) hist.lastWiredStep = hist.rewireSteps.front();
        const auto& st = trace.steps[static_cast<size_t>(hist.lastWiredStep)];
        hist.lastWiredFile = st.file;
        hist.lastWiredLine = st.line;
    }

    return hist;
}

SelectionHighlight TraceHistoryAnalyzer::computeNodeHighlight(
    const GraphData& graph,
    const LayoutResult& layout,
    const std::string& selectedAddr
) {
    SelectionHighlight hl;
    hl.primaryNode = selectedAddr;
    if (!graph.nodes.contains(selectedAddr)) {
        hl.presentInCurrentStep = false;
        return hl;
    }
    hl.presentInCurrentStep = true;
    hl.brightNodes.insert(selectedAddr);

    // Build outgoing adjacency & collect direct incoming/outgoing edges
    std::unordered_map<std::string, std::vector<const LayoutEdge*>> outAdj;
    for (const auto& e : layout.edges) {
        outAdj[e.from].push_back(&e);
        if (e.from == selectedAddr || e.to == selectedAddr) {
            hl.directEdgeKeys.insert(edgeKeyString(e.from, e.label, e.to));
            hl.brightNodes.insert(e.from);
            hl.brightNodes.insert(e.to);
            if (e.to == selectedAddr && e.from != selectedAddr) {
                std::string srcTag = e.from;
                if (srcTag.size() > 8 && isMemoryAddress(srcTag)) {
                    srcTag = ".." + srcTag.substr(srcTag.size() - 4);
                }
                hl.incomingLabels.push_back(srcTag + "->" + e.label);
            }
        }
    }

    // BFS from graph.roots (fallback to nodes with in-degree 0) to find shortest root -> selectedAddr path
    std::vector<std::string> startRoots;
    for (const auto& r : graph.roots) {
        if (graph.nodes.contains(r)) startRoots.push_back(r);
    }
    if (startRoots.empty()) {
        std::unordered_set<std::string> hasIncoming;
        for (const auto& e : layout.edges) {
            if (e.from != e.to) hasIncoming.insert(e.to);
        }
        for (const auto& [addr, _] : graph.nodes) {
            if (!hasIncoming.contains(addr)) startRoots.push_back(addr);
        }
    }

    if (!startRoots.empty()) {
        std::unordered_set<std::string> visited;
        struct ParentLink {
            std::string parent;
            std::string label;
        };
        std::unordered_map<std::string, ParentLink> parentOf;
        std::queue<std::string> q;

        for (const auto& r : startRoots) {
            if (visited.insert(r).second) {
                q.push(r);
            }
        }

        bool found = visited.contains(selectedAddr);
        while (!q.empty() && !found) {
            const std::string u = q.front();
            q.pop();
            auto it = outAdj.find(u);
            if (it == outAdj.end()) continue;
            for (const LayoutEdge* e : it->second) {
                if (visited.insert(e->to).second) {
                    parentOf[e->to] = {u, e->label};
                    if (e->to == selectedAddr) {
                        found = true;
                        break;
                    }
                    q.push(e->to);
                }
            }
        }

        if (found) {
            std::string cur = selectedAddr;
            while (true) {
                hl.brightNodes.insert(cur);
                auto pit = parentOf.find(cur);
                if (pit == parentOf.end()) break;
                hl.pathEdgeKeys.insert(edgeKeyString(pit->second.parent, pit->second.label, cur));
                cur = pit->second.parent;
            }
        }
    }

    return hl;
}

SelectionHighlight TraceHistoryAnalyzer::computeEdgeHighlight(
    const GraphData& graph,
    const LayoutResult& layout,
    const EdgeKey& edgeKey
) {
    SelectionHighlight hl;
    hl.primaryEdge = edgeKey;
    for (const auto& e : layout.edges) {
        if (e.from == edgeKey.from && e.label == edgeKey.label && e.to == edgeKey.to) {
            hl.presentInCurrentStep = true;
            break;
        }
    }
    if (!hl.presentInCurrentStep) return hl;

    if (graph.nodes.contains(edgeKey.from)) hl.brightNodes.insert(edgeKey.from);
    if (graph.nodes.contains(edgeKey.to)) hl.brightNodes.insert(edgeKey.to);
    hl.directEdgeKeys.insert(edgeKeyString(edgeKey.from, edgeKey.label, edgeKey.to));
    return hl;
}

} // namespace cviz
