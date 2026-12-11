#pragma once

#include "backend/ThemeManager.hpp"
#include "core/LayoutEngine.hpp"
#include "core/TraceHistoryAnalyzer.hpp"
#include "core/TraceModel.hpp"

#include <QGraphicsItem>
#include <QPainterPath>
#include <QRectF>
#include <map>
#include <string>
#include <vector>

namespace cviz {

struct RenderedEdgeHit {
    std::string from;
    std::string to;
    std::string label;
    QPainterPath hitArea;
};

/**
 * Stateless QGraphicsItem builder for DsIslandItem decorations:
 * - Section labels and horizontal tree level guides
 * - Directed Bézier forward/back/self-loop/index-link edges with arrowheads and label pills
 * - NULL pointer stubs
 */
class IslandEdgeRenderer {
public:
    static void rebuildStaticDecorations(
        QGraphicsItem* parent,
        const LayoutResult& layout,
        const AppSettings& settings,
        const Theme& theme,
        std::vector<QGraphicsItem*>& levelItems
    );

    static void rebuildEdgesAndNulls(
        QGraphicsItem* parent,
        const LayoutResult& layout,
        const GraphData& graph,
        const std::map<std::string, QRectF>& nodeRects,
        const AppSettings& settings,
        const Theme& theme,
        std::vector<QGraphicsItem*>& edgeItems,
        std::vector<QGraphicsItem*>& nullItems,
        std::vector<RenderedEdgeHit>* edgeHitsOut = nullptr,
        const SelectionHighlight* highlight = nullptr,
        const EdgeKey* hoveredEdge = nullptr
    );
};

} // namespace cviz
