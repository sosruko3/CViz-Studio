#pragma once

#include "core/TraceModel.hpp"

#include <string>
#include <vector>

namespace cviz {

struct TimelineChapter {
    int startStep = 0; // inclusive 0-based index
    int endStep = 0;   // inclusive 0-based index
    std::string funcName;
    int callCount = 1;
    bool hasCrash = false;
};

struct TimelineStepSummary {
    int chapterIndex = 0;
    std::string func;
    int line = 0;
    std::string event = "step";
    int stackDepth = 0;
};

struct TimelineAnalysis {
    std::vector<TimelineChapter> chapters;
    std::vector<TimelineStepSummary> steps;
    int crashStep = -1;
    bool truncated = false;
};

class TimelineChapterAnalyzer {
public:
    static TimelineAnalysis analyze(const TraceResult& trace);

    static int chapterIndexForStep(const TimelineAnalysis& analysis, int stepIndex);
    static int prevChapterStep(const TimelineAnalysis& analysis, int currentStep);
    static int nextChapterStep(const TimelineAnalysis& analysis, int currentStep);

    static int stepOverIndex(const TraceResult& trace, int currentStep);
    static int stepOutIndex(const TraceResult& trace, int currentStep);
};

} // namespace cviz
