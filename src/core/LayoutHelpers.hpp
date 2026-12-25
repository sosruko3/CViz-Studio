#pragma once

#include "core/LayoutEngine.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <initializer_list>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace cviz::detail {

inline std::string toLowerAscii(std::string_view sv) {
    std::string out(sv);
    for (char& c : out) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return out;
}

inline std::string stripVarPrefix(const std::string& name) {
    auto dot = name.rfind('.');
    auto arrow = name.rfind("->");
    size_t pos = std::string::npos;
    if (dot != std::string::npos) pos = dot + 1;
    if (arrow != std::string::npos) pos = std::max(pos == std::string::npos ? 0 : pos, arrow + 2);
    return pos == std::string::npos ? name : name.substr(pos);
}

inline bool isBackLabel(std::string_view label) {
    const std::string l = toLowerAscii(label);
    return l == "parent" || l == "prev" || l == "previous" || l == "up" || l == "back" || l == "p";
}

inline bool isLeftLabel(std::string_view label) {
    const std::string l = toLowerAscii(label);
    return l == "left" || l == "l" || l == "lchild" || l == "left_child" || l == "leftchild";
}

inline bool isRightLabel(std::string_view label) {
    const std::string l = toLowerAscii(label);
    return l == "right" || l == "r" || l == "rchild" || l == "right_child" || l == "rightchild";
}

inline bool isNextLabel(std::string_view label) {
    const std::string l = toLowerAscii(label);
    return l == "next" || l == "nxt" || l == "link";
}

inline bool isIndexedChildLabel(std::string_view label) {
    if (label.size() < 3 || label.back() != ']') return false;
    auto open = label.rfind('[');
    if (open == std::string_view::npos || open + 1 >= label.size() - 1) return false;
    for (size_t i = open + 1; i + 1 < label.size(); ++i) {
        if (!std::isdigit(static_cast<unsigned char>(label[i]))) return false;
    }
    return true;
}

inline std::string edgeKey(const GraphEdge& e) {
    return e.from + "|" + e.to + "|" + e.label;
}

inline std::optional<int> parseStrictInt(const std::string& raw) {
    if (raw.empty()) return std::nullopt;
    try {
        size_t pos = 0;
        int val = std::stoi(raw, &pos);
        if (pos == raw.size()) return val;
    } catch (...) {
    }
    return std::nullopt;
}

inline std::map<std::string, int> collectOwnerInts(
    const TraceStep& step,
    const std::string& scopeHint,
    const std::string& ownerAddr
) {
    std::map<std::string, int> ints;
    if (!ownerAddr.empty()) {
        if (auto nit = step.graph.nodes.find(ownerAddr); nit != step.graph.nodes.end()) {
            for (const auto& [fk, fv] : nit->second.fields) {
                if (auto iv = parseStrictInt(fv)) ints[fk] = *iv;
            }
            return ints;
        }
    }

    const StackFrame* frame = nullptr;
    for (const auto& f : step.stack) {
        if (f.func == scopeHint) {
            frame = &f;
            break;
        }
    }
    if (!frame && !step.stack.empty()) frame = &step.stack.front();

    if (frame) {
        for (const auto& [k, v] : frame->args) {
            if (auto iv = parseStrictInt(v)) ints[k] = *iv;
        }
        for (const auto& [k, v] : frame->locals) {
            if (auto iv = parseStrictInt(v)) ints[k] = *iv;
        }
    }
    return ints;
}

inline std::map<std::string, int> collectScopeInts(const TraceStep& step, const std::string& scopeHint) {
    std::map<std::string, int> ints;
    const StackFrame* frame = nullptr;
    for (const auto& f : step.stack) {
        if (f.func == scopeHint) {
            frame = &f;
            break;
        }
    }
    if (!frame && !step.stack.empty()) frame = &step.stack.front();

    if (frame) {
        for (const auto& [k, v] : frame->args) {
            if (auto iv = parseStrictInt(v)) ints[k] = *iv;
        }
        for (const auto& [k, v] : frame->locals) {
            if (auto iv = parseStrictInt(v)) ints[k] = *iv;
        }
    }
    for (const auto& [_, node] : step.graph.nodes) {
        for (const auto& [fk, fv] : node.fields) {
            if (!ints.contains(fk)) {
                if (auto iv = parseStrictInt(fv)) ints[fk] = *iv;
            }
        }
    }
    return ints;
}

inline std::optional<int> findIntByKeys(
    const std::map<std::string, int>& ints,
    std::initializer_list<const char*> keys
) {
    for (const char* k : keys) {
        if (auto it = ints.find(k); it != ints.end()) return it->second;
    }
    for (const char* k : keys) {
        const std::string kl = toLowerAscii(k);
        for (const auto& [ik, iv] : ints) {
            if (toLowerAscii(ik) == kl) return iv;
        }
    }
    return std::nullopt;
}

inline void recomputeBoundsAndLevels(LayoutResult& res) {
    std::map<int, double> levelsMap;
    double minX = std::numeric_limits<double>::infinity();
    double minY = std::numeric_limits<double>::infinity();
    double maxX = -std::numeric_limits<double>::infinity();
    double maxY = -std::numeric_limits<double>::infinity();

    for (const auto& [_, pos] : res.positions) {
        if (!levelsMap.contains(pos.level)) {
            levelsMap[pos.level] = pos.y + pos.height / 2.0;
        }
        minX = std::min(minX, pos.x);
        minY = std::min(minY, pos.y);
        maxX = std::max(maxX, pos.x + pos.width);
        maxY = std::max(maxY, pos.y + pos.height);
    }
    for (const auto& lbl : res.sectionLabels) {
        minX = std::min(minX, lbl.x);
        minY = std::min(minY, lbl.y);
    }

    if (!std::isfinite(minX)) {
        minX = minY = maxX = maxY = 0.0;
    }

    res.levels.clear();
    for (const auto& [lvl, y] : levelsMap) {
        res.levels.push_back({lvl, y});
    }

    res.bounds = {
        minX,
        minY,
        maxX,
        maxY,
        std::max(1.0, maxX - minX),
        std::max(1.0, maxY - minY),
    };
}

inline NodeSize sizeOrDefault(const std::map<std::string, NodeSize>& nodeSizes, const std::string& id) {
    if (auto it = nodeSizes.find(id); it != nodeSizes.end()) {
        return it->second;
    }
    return {};
}

inline double maxNodeHeight(const std::map<std::string, NodeSize>& nodeSizes) {
    double mh = 64.0;
    for (const auto& [_, s] : nodeSizes) {
        mh = std::max(mh, s.height);
    }
    return mh;
}

} // namespace cviz::detail
