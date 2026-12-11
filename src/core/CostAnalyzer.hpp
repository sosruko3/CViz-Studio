#pragma once

#include "core/TraceModel.hpp"

#include <map>
#include <string>
#include <vector>

namespace cviz {

struct LineHeatEntry {
    std::string file;
    int line = 0;
    int executions = 0;
    int derefsPerExec = 0;
    std::string codePreview;
};

struct CostSummary {
    int totalSteps = 0;
    int maxStackDepth = 0;
    int peakHeapBytes = 0;
    int finalLiveBytes = 0;
    int totalAllocs = 0;
    int totalFrees = 0;
    int leakedCount = 0;
    int leakedBytes = 0;
    int estPointerDerefs = 0;
    std::vector<HeapAlloc> activeLeaks;
    std::vector<LineHeatEntry> hotLines;
};

/**
 * Pure C++20 analyzer computing execution metrics, line heat, peak heap,
 * active leaks, and estimated pointer dereferences across a trace.
 */
class CostAnalyzer {
public:
    static int countPointerDerefsInLine(const std::string& codeLine);

    static CostSummary analyze(
        const TraceResult& trace,
        const std::map<std::string, std::vector<std::string>>& fileLinesOverride = {}
    );
};

} // namespace cviz
