#include "core/TimelineChapterAnalyzer.hpp"

#include <algorithm>

namespace cviz {

namespace {

std::string resolveTopLevelKey(const TraceStep& step, const std::string& prevKey) {
    const auto& st = step.stack;
    if (st.empty()) {
        if (!prevKey.empty()) return prevKey;
        return step.func.empty() ? std::string("main") : step.func;
    }

    int mainIdx = -1;
    for (int i = static_cast<int>(st.size()) - 1; i >= 0; --i) {
        if (st[static_cast<size_t>(i)].func == "main") {
            mainIdx = i;
            break;
        }
    }

    if (mainIdx > 0) {
        const std::string& callee = st[static_cast<size_t>(mainIdx - 1)].func;
        if (!callee.empty()) return callee;
    }
    if (mainIdx == 0) {
        return "main";
    }
    if (!st.back().func.empty()) {
        return st.back().func;
    }
    return step.func.empty() ? std::string("main") : step.func;
}

} // namespace

TimelineAnalysis TimelineChapterAnalyzer::analyze(const TraceResult& trace) {
    TimelineAnalysis out;
    out.truncated = trace.truncated;

    const int n = static_cast<int>(trace.steps.size());
    if (n <= 0) return out;

    out.steps.resize(static_cast<size_t>(n));

    std::vector<TimelineChapter> rawRuns;
    std::string prevKey;

    for (int i = 0; i < n; ++i) {
        const auto& s = trace.steps[static_cast<size_t>(i)];
        TimelineStepSummary& sum = out.steps[static_cast<size_t>(i)];
        sum.func = s.func;
        sum.line = s.line;
        sum.event = s.event;
        sum.stackDepth = static_cast<int>(s.stack.size());

        if (s.event == "sigsegv" && out.crashStep < 0) {
            out.crashStep = i;
        }

        const std::string key = resolveTopLevelKey(s, prevKey);
        prevKey = key;

        if (!rawRuns.empty() && rawRuns.back().funcName == key) {
            rawRuns.back().endStep = i;
        } else {
            TimelineChapter run;
            run.startStep = i;
            run.endStep = i;
            run.funcName = key;
            run.callCount = 1;
            rawRuns.push_back(std::move(run));
        }
    }

    // Pass 1: Merge repeated same-callee loops separated by tiny main() dispatch bridges (<= 4 steps).
    std::vector<TimelineChapter> merged;
    merged.reserve(rawRuns.size());
    for (size_t i = 0; i < rawRuns.size(); ++i) {
        const auto& cur = rawRuns[i];
        const int curLen = cur.endStep - cur.startStep + 1;
        if (!merged.empty() &&
            merged.back().funcName != "main" &&
            cur.funcName == "main" &&
            curLen <= 4 &&
            i + 1 < rawRuns.size() &&
            rawRuns[i + 1].funcName == merged.back().funcName) {
            merged.back().endStep = rawRuns[i + 1].endStep;
            merged.back().callCount += rawRuns[i + 1].callCount;
            ++i; // consumed bridge + next matching run
            continue;
        }
        merged.push_back(cur);
    }

    // Pass 2: Fold tiny middle main() dispatch slivers (<= 2 steps) into the following callee chapter.
    for (size_t i = 0; i < merged.size(); ++i) {
        const auto& cur = merged[i];
        const int curLen = cur.endStep - cur.startStep + 1;
        const bool isMiddle = (i > 0 && i + 1 < merged.size());
        if (isMiddle && cur.funcName == "main" && curLen <= 2 && merged[i + 1].funcName != "main") {
            merged[i + 1].startStep = cur.startStep;
            continue;
        }
        out.chapters.push_back(cur);
    }

    // Assign step -> chapter indices and crash flags.
    for (int ci = 0; ci < static_cast<int>(out.chapters.size()); ++ci) {
        auto& ch = out.chapters[static_cast<size_t>(ci)];
        for (int s = ch.startStep; s <= ch.endStep && s < n; ++s) {
            out.steps[static_cast<size_t>(s)].chapterIndex = ci;
            if (trace.steps[static_cast<size_t>(s)].event == "sigsegv") {
                ch.hasCrash = true;
            }
        }
    }

    return out;
}

int TimelineChapterAnalyzer::chapterIndexForStep(const TimelineAnalysis& analysis, int stepIndex) {
    if (analysis.steps.empty() || analysis.chapters.empty()) return 0;
    const int clamped = std::clamp(stepIndex, 0, static_cast<int>(analysis.steps.size()) - 1);
    const int ci = analysis.steps[static_cast<size_t>(clamped)].chapterIndex;
    return std::clamp(ci, 0, static_cast<int>(analysis.chapters.size()) - 1);
}

int TimelineChapterAnalyzer::prevChapterStep(const TimelineAnalysis& analysis, int currentStep) {
    if (analysis.chapters.empty()) return 0;
    const int ci = chapterIndexForStep(analysis, currentStep);
    const auto& curCh = analysis.chapters[static_cast<size_t>(ci)];
    if (currentStep > curCh.startStep) {
        return curCh.startStep;
    }
    if (ci > 0) {
        return analysis.chapters[static_cast<size_t>(ci - 1)].startStep;
    }
    return analysis.chapters.front().startStep;
}

int TimelineChapterAnalyzer::nextChapterStep(const TimelineAnalysis& analysis, int currentStep) {
    if (analysis.chapters.empty() || analysis.steps.empty()) return 0;
    const int ci = chapterIndexForStep(analysis, currentStep);
    if (ci + 1 < static_cast<int>(analysis.chapters.size())) {
        return analysis.chapters[static_cast<size_t>(ci + 1)].startStep;
    }
    return static_cast<int>(analysis.steps.size()) - 1;
}

int TimelineChapterAnalyzer::stepOverIndex(const TraceResult& trace, int currentStep) {
    const int n = static_cast<int>(trace.steps.size());
    if (n <= 0) return 0;
    const int cur = std::clamp(currentStep, 0, n - 1);
    if (cur >= n - 1) return n - 1;

    const size_t curDepth = trace.steps[static_cast<size_t>(cur)].stack.size();
    for (int i = cur + 1; i < n; ++i) {
        const auto& st = trace.steps[static_cast<size_t>(i)];
        if (st.stack.size() <= curDepth || st.event != "step") {
            return i;
        }
    }
    return n - 1;
}

int TimelineChapterAnalyzer::stepOutIndex(const TraceResult& trace, int currentStep) {
    const int n = static_cast<int>(trace.steps.size());
    if (n <= 0) return 0;
    const int cur = std::clamp(currentStep, 0, n - 1);
    if (cur >= n - 1) return n - 1;

    const size_t curDepth = trace.steps[static_cast<size_t>(cur)].stack.size();
    if (curDepth <= 1) {
        return cur + 1;
    }
    for (int i = cur + 1; i < n; ++i) {
        const auto& st = trace.steps[static_cast<size_t>(i)];
        if (st.stack.size() < curDepth || st.event != "step") {
            return i;
        }
    }
    return n - 1;
}

} // namespace cviz
