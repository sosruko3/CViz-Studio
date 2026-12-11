#pragma once

#include "core/TraceModel.hpp"

#include <string>
#include <vector>

namespace cviz {

struct LayoutSegment {
    int startByte = 0;
    int byteSize = 0;
    bool isPadding = false;
    std::string label;
    std::string typeName;
    int alignment = 1;
};

struct StructXRayAnalysis {
    std::string name;
    int totalSize = 0;
    int alignment = 1;
    int fieldBytes = 0;
    int paddingBytes = 0;
    double wastedPercent = 0.0;
    std::vector<LayoutSegment> segments;

    int optimalTotalSize = 0;
    int optimalPaddingBytes = 0;
    int bytesSaved = 0;
    std::vector<StructFieldLayout> optimalOrder;
    std::string suggestionText;
};

/**
 * Pure C++20 struct memory layout analyzer.
 * Computes padding byte spans, waste %, and greedy descending-alignment packing suggestions.
 */
class StructXRay {
public:
    static StructXRayAnalysis analyze(const StructLayoutInfo& info);
};

} // namespace cviz
