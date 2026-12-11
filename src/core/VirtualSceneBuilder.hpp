#pragma once

#include "core/LayoutEngine.hpp"

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace cviz {

struct VirtualSceneResult {
    std::string statusBanner;
    GraphData graph;
    std::map<std::string, std::vector<std::string>> pointers;
    std::optional<LayoutResult> precomputedLayout;
    bool useBinaryLayout = false;
};

struct VirtualHeapResult {
    std::string arrayName;
    int activeLen = 0;
    int totalLen = 0;
    GraphData graph;
    std::map<std::string, std::vector<std::string>> pointers;
};

std::optional<VirtualHeapResult> buildVirtualHeapGraph(const TraceStep& step);

std::optional<VirtualSceneResult> buildVirtualScene(
    const TraceStep& step,
    const AppSettings& settings,
    std::optional<LayoutMode> previousMode = std::nullopt
);

} // namespace cviz
