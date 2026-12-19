#include "core/IslandPlacementEngine.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace cviz {

namespace {

bool overlapsWithGap(const WorldRect& a, const WorldRect& b, double gapX, double gapY) {
    constexpr double kEps = 0.5;
    return a.left() < b.right() + gapX - kEps &&
           a.right() + gapX - kEps > b.left() &&
           a.top() < b.bottom() + gapY - kEps &&
           a.bottom() + gapY - kEps > b.top();
}

double intersectionArea(const WorldRect& a, const WorldRect& b) {
    const double ix0 = std::max(a.left(), b.left());
    const double iy0 = std::max(a.top(), b.top());
    const double ix1 = std::min(a.right(), b.right());
    const double iy1 = std::min(a.bottom(), b.bottom());
    if (ix1 <= ix0 || iy1 <= iy0) return 0.0;
    return (ix1 - ix0) * (iy1 - iy0);
}

double rectGapDistance(const WorldRect& a, const WorldRect& b) {
    const double dx = std::max({0.0, a.left() - b.right(), b.left() - a.right()});
    const double dy = std::max({0.0, a.top() - b.bottom(), b.top() - a.bottom()});
    return std::hypot(dx, dy);
}

} // namespace

WorldPoint IslandPlacementEngine::suggestPosition(const PlacementRequest& req) {
    if (req.existingRects.empty()) {
        if (req.hasViewport && req.viewportRect.w > 0.0 && req.viewportRect.h > 0.0) {
            return {
                req.viewportRect.centerX() - req.candidateWidth * 0.5,
                req.viewportRect.centerY() - req.candidateHeight * 0.5
            };
        }
        return {0.0, 0.0};
    }

    WorldRect anchor = req.existingRects.front();
    if (req.hasAnchor && req.anchorRect.w > 0.0 && req.anchorRect.h > 0.0) {
        anchor = req.anchorRect;
    } else if (req.hasViewport && req.viewportRect.w > 0.0 && req.viewportRect.h > 0.0) {
        double bestDist = std::numeric_limits<double>::max();
        for (const auto& r : req.existingRects) {
            const double d = std::hypot(r.centerX() - req.viewportRect.centerX(),
                                        r.centerY() - req.viewportRect.centerY());
            if (d < bestDist) {
                bestDist = d;
                anchor = r;
            }
        }
    }

    const double W = std::max(120.0, req.candidateWidth);
    const double H = std::max(100.0, req.candidateHeight);
    const double gx = std::max(20.0, req.gapX);
    const double gy = std::max(20.0, req.gapY);
    const bool wideScreen = !req.hasViewport || req.viewportRect.w >= req.viewportRect.h;

    auto fitsCleanly = [&](const WorldRect& cand) -> bool {
        for (const auto& r : req.existingRects) {
            if (overlapsWithGap(cand, r, gx, gy)) {
                return false;
            }
        }
        return true;
    };

    auto scoreCandidate = [&](const WorldRect& cand, int dirOrder, bool isPrimaryPivot) -> double {
        const double distAnchor = std::hypot(cand.centerX() - anchor.centerX(),
                                             cand.centerY() - anchor.centerY());
        double minNeighborDist = std::numeric_limits<double>::max();
        for (const auto& r : req.existingRects) {
            minNeighborDist = std::min(minNeighborDist, rectGapDistance(cand, r));
        }

        double visScore = 0.0;
        if (req.hasViewport && req.viewportRect.w > 0.0 && req.viewportRect.h > 0.0) {
            const double visFrac = intersectionArea(cand, req.viewportRect) / (W * H);
            visScore = -2500.0 * visFrac;
            if (visFrac >= 0.99) visScore -= 400.0;
        }

        double alignBonus = 0.0;
        if (std::abs(cand.top() - anchor.top()) < 2.0 ||
            std::abs(cand.left() - anchor.left()) < 2.0) {
            alignBonus = -120.0;
        }

        const double pivotBias = isPrimaryPivot ? 0.0 : 120.0;
        return distAnchor * 1.15 + minNeighborDist * 0.75 + visScore + alignBonus + pivotBias + dirOrder * 25.0;
    };

    bool found = false;
    double bestScore = std::numeric_limits<double>::max();
    WorldPoint bestPos{0.0, 0.0};

    std::vector<WorldRect> pivots;
    pivots.reserve(req.existingRects.size() + 1);
    pivots.push_back(anchor);
    for (const auto& r : req.existingRects) {
        pivots.push_back(r);
    }

    for (size_t pi = 0; pi < pivots.size(); ++pi) {
        const auto& p = pivots[pi];
        const bool isPrimary = (pi == 0);
        // Right, Below, Left, Above + diagonals (order swaps Right/Below on tall screens)
        const std::array<WorldPoint, 8> dirs = wideScreen
            ? std::array<WorldPoint, 8>{{
                  {p.right() + gx, p.top()},
                  {p.left(), p.bottom() + gy},
                  {p.left() - gx - W, p.top()},
                  {p.left(), p.top() - gy - H},
                  {p.right() + gx, p.bottom() + gy},
                  {p.left() - gx - W, p.bottom() + gy},
                  {p.right() + gx, p.top() - gy - H},
                  {p.left() - gx - W, p.top() - gy - H},
              }}
            : std::array<WorldPoint, 8>{{
                  {p.left(), p.bottom() + gy},
                  {p.right() + gx, p.top()},
                  {p.left(), p.top() - gy - H},
                  {p.left() - gx - W, p.top()},
                  {p.right() + gx, p.bottom() + gy},
                  {p.left() - gx - W, p.bottom() + gy},
                  {p.right() + gx, p.top() - gy - H},
                  {p.left() - gx - W, p.top() - gy - H},
              }};

        for (int di = 0; di < static_cast<int>(dirs.size()); ++di) {
            const WorldRect cand{dirs[static_cast<size_t>(di)].x, dirs[static_cast<size_t>(di)].y, W, H};
            if (!fitsCleanly(cand)) continue;
            const double sc = scoreCandidate(cand, di, isPrimary);
            if (!found || sc < bestScore) {
                found = true;
                bestScore = sc;
                bestPos = {cand.x, cand.y};
            }
        }
    }

    if (found) {
        return bestPos;
    }

    double maxRight = anchor.right();
    for (const auto& r : req.existingRects) {
        maxRight = std::max(maxRight, r.right());
    }
    return {maxRight + gx, anchor.top()};
}

} // namespace cviz
