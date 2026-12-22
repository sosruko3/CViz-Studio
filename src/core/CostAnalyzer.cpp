#include "core/CostAnalyzer.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <string_view>

namespace cviz {

namespace {

std::string stripStringsAndComments(const std::string& line) {
    std::string out;
    out.reserve(line.size());
    bool inSingle = false;
    bool inDouble = false;
    bool inBlock = false;
    for (size_t i = 0; i < line.size(); ++i) {
        char c = line[i];
        char next = (i + 1 < line.size()) ? line[i + 1] : '\0';
        if (inBlock) {
            if (c == '*' && next == '/') {
                inBlock = false;
                ++i;
            }
            continue;
        }
        if (inSingle) {
            if (c == '\\' && i + 1 < line.size()) {
                ++i;
            } else if (c == '\'') {
                inSingle = false;
            }
            continue;
        }
        if (inDouble) {
            if (c == '\\' && i + 1 < line.size()) {
                ++i;
            } else if (c == '"') {
                inDouble = false;
            }
            continue;
        }
        if (c == '/' && next == '/') {
            break;
        }
        if (c == '/' && next == '*') {
            inBlock = true;
            ++i;
            continue;
        }
        if (c == '\'') {
            inSingle = true;
            out.push_back(' ');
            continue;
        }
        if (c == '"') {
            inDouble = true;
            out.push_back(' ');
            continue;
        }
        out.push_back(c);
    }
    return out;
}

std::string trimCopy(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

bool isIdentChar(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
}

bool isLikelyPtrDeclPrefix(const std::string& s, size_t starIdx) {
    // e.g. "struct Node* p", "int *p", "const char* s"
    // Look backward before whitespace from starIdx: if preceded immediately by an identifier
    // that is NOT "return" / "case" / "sizeof" / "else" / "new" / "delete", it's almost always "Type *var".
    size_t j = starIdx;
    while (j > 0 && std::isspace(static_cast<unsigned char>(s[j - 1]))) --j;
    if (j == 0) return false;
    if (!isIdentChar(s[j - 1])) return false;
    size_t end = j;
    while (j > 0 && isIdentChar(s[j - 1])) --j;
    const std::string tok = s.substr(j, end - j);
    if (tok == "return" || tok == "sizeof" || tok == "case" || tok == "else" ||
        tok == "new" || tok == "delete" || tok == "throw") {
        return false;
    }
    // Check next non-space after '*' -> identifier or '*' -> likely type *var
    size_t k = starIdx + 1;
    while (k < s.size() && std::isspace(static_cast<unsigned char>(s[k]))) ++k;
    if (k < s.size() && (isIdentChar(s[k]) || s[k] == '*')) {
        // Also ensure line is not an arithmetic expression like "a * b" if there's '=' or ';' or '(' after?
        // Actually `a * b` has spaces and could match `Type * var`! Only treat as decl if RHS doesn't look like a statement?
        // Wait: `a * b` has identifier before AND after `*`! Both multiplication AND pointer declaration have ident before and after!
        // Difference: in C, type declarations occur at start of line or inside `(...)` param list or after `return`/`sizeof`?
        // Distinguish "int *x" vs "a * b": in "a * b", there is usually an operator before `a` (`x = a * b`, `return a * b`).
        // If nothing or `(`, `,` or `struct`/`const`/`static` precedes `tok`, it's a declaration!
        size_t pre = j;
        while (pre > 0 && std::isspace(static_cast<unsigned char>(s[pre - 1]))) --pre;
        if (pre == 0 || s[pre - 1] == '(' || s[pre - 1] == ',' || s[pre - 1] == ';') {
            return true;
        }
        // Check for "struct Node *x"
        if (pre > 0 && isIdentChar(s[pre - 1])) {
            return true;
        }
    }
    return false;
}

std::vector<std::string> loadFileLinesFromDisk(const std::string& path) {
    std::vector<std::string> out;
    if (path.empty()) return out;
    // Construct via u8string_view so non-ASCII UTF-8 paths don't hit the Windows ANSI code page.
    const std::filesystem::path fsPath(
        std::u8string_view(reinterpret_cast<const char8_t*>(path.data()), path.size())
    );
    std::ifstream ifs(fsPath);
    if (!ifs.is_open()) return out;
    std::string ln;
    while (std::getline(ifs, ln)) {
        if (!ln.empty() && ln.back() == '\r') ln.pop_back();
        out.push_back(std::move(ln));
    }
    return out;
}

} // namespace

int CostAnalyzer::countPointerDerefsInLine(const std::string& codeLine) {
    const std::string clean = stripStringsAndComments(codeLine);
    int count = 0;
    for (size_t i = 0; i < clean.size(); ++i) {
        if (clean[i] == '-' && i + 1 < clean.size() && clean[i + 1] == '>') {
            ++count;
            ++i;
            continue;
        }
        if (clean[i] == '*') {
            // Skip pointer decl "Node* p" or "int *p"
            if (isLikelyPtrDeclPrefix(clean, i)) {
                continue;
            }
            // Look backward skipping whitespace: if preceded by an operator/delimiter, keyword (return/case/etc.), or start of string, it's unary dereference
            size_t j = i;
            while (j > 0 && std::isspace(static_cast<unsigned char>(clean[j - 1]))) --j;
            bool prevIsExprEnd = false;
            if (j > 0) {
                if (clean[j - 1] == ')' || clean[j - 1] == ']') {
                    prevIsExprEnd = true;
                } else if (isIdentChar(clean[j - 1])) {
                    size_t tokStart = j;
                    while (tokStart > 0 && isIdentChar(clean[tokStart - 1])) --tokStart;
                    const std::string prevTok = clean.substr(tokStart, j - tokStart);
                    const bool isKeywordOp =
                        (prevTok == "return" || prevTok == "case" || prevTok == "else" ||
                         prevTok == "sizeof" || prevTok == "alignof" || prevTok == "new" ||
                         prevTok == "delete" || prevTok == "throw" || prevTok == "co_return");
                    prevIsExprEnd = !isKeywordOp;
                }
            }
            if (!prevIsExprEnd) {
                // Confirm next char is identifier, '(', or '*' (e.g. *p, *(p+1), **pp)
                size_t k = i + 1;
                while (k < clean.size() && std::isspace(static_cast<unsigned char>(clean[k]))) ++k;
                if (k < clean.size() && (isIdentChar(clean[k]) || clean[k] == '(' || clean[k] == '*')) {
                    ++count;
                }
            }
        }
    }
    return count;
}

CostSummary CostAnalyzer::analyze(
    const TraceResult& trace,
    const std::map<std::string, std::vector<std::string>>& fileLinesOverride
) {
    CostSummary sum;
    if (trace.steps.empty()) return sum;

    std::map<std::string, std::vector<std::string>> linesCache = fileLinesOverride;
    if (!trace.filePath.empty() && linesCache.find(trace.filePath) == linesCache.end() && !trace.sourceLines.empty()) {
        linesCache[trace.filePath] = trace.sourceLines;
    }

    auto getLineText = [&](const std::string& file, int line) -> std::string {
        if (line <= 0) return "";
        if (!file.empty() && linesCache.find(file) == linesCache.end()) {
            auto loaded = loadFileLinesFromDisk(file);
            if (!loaded.empty()) {
                linesCache[file] = std::move(loaded);
            }
        }
        auto it = linesCache.find(file);
        if (it == linesCache.end() && !trace.sourceLines.empty()) {
            const size_t idx = static_cast<size_t>(line - 1);
            return idx < trace.sourceLines.size() ? trimCopy(trace.sourceLines[idx]) : "";
        }
        if (it != linesCache.end()) {
            const size_t idx = static_cast<size_t>(line - 1);
            if (idx < it->second.size()) return trimCopy(it->second[idx]);
        }
        return "";
    };

    struct HeatKey {
        std::string file;
        int line = 0;
        bool operator<(const HeatKey& o) const {
            if (file != o.file) return file < o.file;
            return line < o.line;
        }
    };
    std::map<HeatKey, LineHeatEntry> heatMap;

    for (const auto& step : trace.steps) {
        if (step.event == "step") {
            ++sum.totalSteps;
        }
        sum.maxStackDepth = std::max(sum.maxStackDepth, static_cast<int>(step.stack.size()));
        sum.peakHeapBytes = std::max(sum.peakHeapBytes, step.memory.peakBytes);
        sum.peakHeapBytes = std::max(sum.peakHeapBytes, step.memory.liveBytes);
        sum.totalAllocs = std::max(sum.totalAllocs, step.memory.totalAllocs);
        sum.totalFrees = std::max(sum.totalFrees, step.memory.totalFrees);

        if (step.event == "step" && step.line > 0) {
            HeatKey hk{step.file, step.line};
            auto& entry = heatMap[hk];
            if (entry.line == 0) {
                entry.file = step.file;
                entry.line = step.line;
                entry.codePreview = getLineText(step.file, step.line);
                entry.derefsPerExec = countPointerDerefsInLine(entry.codePreview);
            }
            ++entry.executions;
            sum.estPointerDerefs += entry.derefsPerExec;
        }
    }

    const auto& lastStep = trace.steps.back();
    sum.finalLiveBytes = lastStep.memory.liveBytes;
    sum.activeLeaks = lastStep.memory.activeLeaks;
    sum.leakedCount = static_cast<int>(sum.activeLeaks.size());
    int leakBytes = 0;
    for (const auto& lk : sum.activeLeaks) {
        leakBytes += lk.size;
    }
    sum.leakedBytes = leakBytes > 0 ? leakBytes : sum.finalLiveBytes;

    sum.hotLines.reserve(heatMap.size());
    for (auto& [k, v] : heatMap) {
        sum.hotLines.push_back(std::move(v));
    }
    std::sort(sum.hotLines.begin(), sum.hotLines.end(), [](const LineHeatEntry& a, const LineHeatEntry& b) {
        if (a.executions != b.executions) return a.executions > b.executions;
        if (a.file != b.file) return a.file < b.file;
        return a.line < b.line;
    });

    return sum;
}

} // namespace cviz
