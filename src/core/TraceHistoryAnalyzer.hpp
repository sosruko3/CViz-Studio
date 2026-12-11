#pragma once

#include "core/LayoutEngine.hpp"
#include "core/TraceModel.hpp"

#include <optional>
#include <set>
#include <string>
#include <vector>

namespace cviz {

enum class TimelineMarkerKind {
    Alloc,
    Mutation,
    Free,
};

struct TimelineMarker {
    int stepIndex = 0; // 0-based index into TraceResult::steps
    TimelineMarkerKind kind = TimelineMarkerKind::Mutation;
    std::string summary;
};

struct EdgeKey {
    std::string from;
    std::string label;
    std::string to;

    bool operator==(const EdgeKey& other) const = default;
};

struct NodeHistory {
    std::string addr;
    std::string typeName;
    int allocStep = -1; // 0-based step index where node/bucket appeared
    int allocLine = 0;
    std::string allocFile;
    int freeStep = -1; // 0-based step index where node disappeared (-1 if alive at end)
    std::vector<TimelineMarker> markers;
    std::vector<int> changeSteps; // sorted step indices for Prev/Next jump
};

struct EdgeHistory {
    EdgeKey key;
    int lastWiredStep = -1; // latest step <= anchorStep where (from, label) became key.to
    int lastWiredLine = 0;
    std::string lastWiredFile;
    std::vector<TimelineMarker> markers; // every step where (from, label) changed target
    std::vector<int> rewireSteps;        // sorted step indices for Prev/Next rewire jump
};

struct SelectionHighlight {
    std::string primaryNode;
    std::optional<EdgeKey> primaryEdge;
    std::set<std::string> brightNodes;    // selected + root-path + direct in/out neighbors
    std::set<std::string> pathEdgeKeys;   // edgeKeyString(from, label, to) on shortest root -> node path
    std::set<std::string> directEdgeKeys; // edgeKeyString(from, label, to) touching primary node/edge
    std::vector<std::string> incomingLabels;
    bool presentInCurrentStep = false;
};

class TraceHistoryAnalyzer {
public:
    static std::string edgeKeyString(const std::string& from, const std::string& label, const std::string& to);

    static GraphData resolveStepGraph(const TraceStep& step, const AppSettings& settings);

    static std::optional<NodeHistory> analyzeNodeHistory(
        const TraceResult& trace,
        const AppSettings& settings,
        const std::string& addr,
        int anchorStep
    );

    static EdgeHistory analyzeEdgeHistory(
        const TraceResult& trace,
        const AppSettings& settings,
        const std::string& from,
        const std::string& label,
        const std::string& currentTo,
        int anchorStep
    );

    static SelectionHighlight computeNodeHighlight(
        const GraphData& graph,
        const LayoutResult& layout,
        const std::string& selectedAddr
    );

    static SelectionHighlight computeEdgeHighlight(
        const GraphData& graph,
        const LayoutResult& layout,
        const EdgeKey& edgeKey
    );
};

} // namespace cviz
