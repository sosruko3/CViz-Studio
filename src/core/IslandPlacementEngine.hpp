#pragma once

#include <vector>

namespace cviz {

struct WorldRect {
    double x = 0.0;
    double y = 0.0;
    double w = 0.0;
    double h = 0.0;

    double left() const { return x; }
    double top() const { return y; }
    double right() const { return x + w; }
    double bottom() const { return y + h; }
    double centerX() const { return x + w * 0.5; }
    double centerY() const { return y + h * 0.5; }
};

struct WorldPoint {
    double x = 0.0;
    double y = 0.0;
};

struct PlacementRequest {
    std::vector<WorldRect> existingRects;
    WorldRect anchorRect{0.0, 0.0, 0.0, 0.0};
    bool hasAnchor = false;
    WorldRect viewportRect{0.0, 0.0, 0.0, 0.0};
    bool hasViewport = false;
    double candidateWidth = 580.0;
    double candidateHeight = 400.0;
    double gapX = 90.0;
    double gapY = 115.0;
};

class IslandPlacementEngine {
public:
    static WorldPoint suggestPosition(const PlacementRequest& req);
};

} // namespace cviz
