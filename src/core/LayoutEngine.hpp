#pragma once

#include "core/TraceModel.hpp"

#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace cviz {

struct NodeSize {
    double width = 96.0;
    double height = 64.0;
    bool compact = false;
};

struct NodePosition {
    double x = 0.0;
    double y = 0.0;
    double width = 96.0;
    double height = 64.0;
    int level = 0;
};

struct LevelGuide {
    int level = 0;
    double y = 0.0;
};

struct SectionLabel {
    double x = 0.0;
    double y = 0.0;
    std::string text;
};

struct LayoutEdge {
    std::string from;
    std::string to;
    std::string label;
    bool isSelfLoop = false;
    bool isTreeEdge = false;
    bool isBackEdge = false;
    bool isIndexLink = false;
    std::string customColorHex;
};

struct LayoutBounds {
    double minX = 0.0;
    double minY = 0.0;
    double maxX = 0.0;
    double maxY = 0.0;
    double width = 1.0;
    double height = 1.0;
};

struct LayoutResult {
    LayoutMode effectiveMode = LayoutMode::Binary;
    bool isComposite = false;
    std::map<std::string, NodePosition> positions;
    std::vector<LevelGuide> levels;
    std::vector<SectionLabel> sectionLabels;
    std::vector<LayoutEdge> edges;
    std::set<std::string> dimmedNodes;
    std::map<std::string, std::string> nodeAccentColors;
    LayoutBounds bounds;
};

NodeSize estimateNodeSize(const GraphNode& node, const AppSettings& settings);

class LayoutEngine {
public:
    static bool isLeftRightDllChain(const GraphData& graph, const std::vector<GraphEdge>& visibleEdges);

    static LayoutMode detectAutoMode(
        const GraphData& graph,
        const std::vector<GraphEdge>& visibleEdges,
        std::optional<LayoutMode> previousMode = std::nullopt
    );

    static LayoutResult compute(
        const GraphData& graph,
        const AppSettings& settings,
        const std::map<std::string, NodeSize>& nodeSizes,
        std::optional<LayoutMode> previousMode = std::nullopt
    );
};

} // namespace cviz
