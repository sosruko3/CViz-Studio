#include "core/DirectivesParser.hpp"

#include <algorithm>
#include <cctype>
#include <sstream>

namespace cviz {

namespace {

std::string trim(std::string_view sv) {
    size_t b = 0;
    while (b < sv.size() && std::isspace(static_cast<unsigned char>(sv[b]))) ++b;
    size_t e = sv.size();
    while (e > b && std::isspace(static_cast<unsigned char>(sv[e - 1]))) --e;
    return std::string(sv.substr(b, e - b));
}

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::optional<LayoutMode> parseLayoutName(const std::string& raw) {
    const std::string l = lower(trim(raw));
    if (l == "auto") return LayoutMode::Auto;
    if (l == "binary" || l == "bst" || l == "tree") return LayoutMode::Binary;
    if (l == "nary" || l == "n-ary" || l == "trie" || l == "btree") return LayoutMode::Nary;
    if (l == "heap") return LayoutMode::Heap;
    if (l == "graph" || l == "list") return LayoutMode::Graph;
    if (l == "array" || l == "arr") return LayoutMode::Array;
    if (l == "stack") return LayoutMode::Stack;
    if (l == "queue" || l == "circularqueue") return LayoutMode::Queue;
    if (l == "hashtable" || l == "hash") return LayoutMode::HashTable;
    if (l == "grid" || l == "grid2d" || l == "matrix") return LayoutMode::Grid2D;
    if (l == "multiarray" || l == "multi" || l == "slotmap") return LayoutMode::MultiArray;
    return std::nullopt;
}

std::vector<std::string> splitWs(const std::string& s) {
    std::istringstream iss(s);
    std::vector<std::string> out;
    std::string tok;
    while (iss >> tok) out.push_back(tok);
    return out;
}

} // namespace

ParsedDirectives DirectivesParser::parse(const std::vector<std::string>& lines) {
    ParsedDirectives res;
    for (const auto& line : lines) {
        auto pos = line.find("@cviz");
        if (pos == std::string::npos) continue;
        // Must sit inside a comment
        auto slash = line.find("//");
        auto block = line.find("/*");
        if ((slash == std::string::npos || slash > pos) && (block == std::string::npos || block > pos)) {
            continue;
        }

        std::string rest = trim(std::string_view(line).substr(pos + 5));
        if (auto endBlk = rest.find("*/"); endBlk != std::string::npos) {
            rest = trim(std::string_view(rest).substr(0, endBlk));
        }

        const auto toks = splitWs(rest);
        if (toks.empty()) continue;

        const std::string cmd = lower(toks[0]);
        if (cmd == "layout" && toks.size() >= 3) {
            if (auto m = parseLayoutName(toks[2])) {
                res.varLayoutOverrides[toks[1]] = *m;
            }
        } else if (cmd == "layout" && toks.size() >= 2) {
            if (auto m = parseLayoutName(toks[1])) {
                res.layoutMode = m;
            }
        } else if (cmd == "primary" && toks.size() >= 2) {
            res.primaryField = toks[1];
        } else if (cmd == "show" && toks.size() >= 2) {
            std::string joined = rest.substr(toks[0].size());
            std::stringstream ss(joined);
            std::string item;
            while (std::getline(ss, item, ',')) {
                std::string t = trim(item);
                if (!t.empty()) res.shownVars.push_back(t);
            }
        } else if (cmd == "hide" && toks.size() >= 2) {
            std::string joined = rest.substr(toks[0].size());
            std::stringstream ss(joined);
            std::string item;
            while (std::getline(ss, item, ',')) {
                std::string t = trim(item);
                if (!t.empty()) res.hiddenEdges.push_back(t);
            }
        } else if (cmd == "color" && toks.size() >= 5) {
            ColorRule cr;
            cr.field = toks[1];
            cr.op = toks[2];
            cr.value = toks[3];
            cr.colorHex = toks[4];
            res.colorRules.push_back(std::move(cr));
        } else if (cmd == "link") {
            // Formats:
            //   link slots.index -> dense [#color]
            //   link slots.index dense [#color]
            auto arrowPos = rest.find("->");
            if (arrowPos != std::string::npos) {
                std::string lhs = trim(std::string_view(rest).substr(toks[0].size(), arrowPos - toks[0].size()));
                std::string rhs = trim(std::string_view(rest).substr(arrowPos + 2));
                const auto rhsToks = splitWs(rhs);
                if (!lhs.empty() && !rhsToks.empty()) {
                    IndexLinkRule rule;
                    auto dotPos = lhs.find('.');
                    if (dotPos != std::string::npos) {
                        rule.sourceArray = lhs.substr(0, dotPos);
                        rule.sourceField = lhs.substr(dotPos + 1);
                    } else {
                        rule.sourceArray = lhs;
                    }
                    rule.targetArray = rhsToks[0];
                    if (rhsToks.size() >= 2 && rhsToks[1].starts_with('#')) {
                        rule.colorHex = rhsToks[1];
                    }
                    res.indexLinkRules.push_back(std::move(rule));
                }
            } else if (toks.size() >= 3) {
                IndexLinkRule rule;
                auto dotPos = toks[1].find('.');
                if (dotPos != std::string::npos) {
                    rule.sourceArray = toks[1].substr(0, dotPos);
                    rule.sourceField = toks[1].substr(dotPos + 1);
                } else {
                    rule.sourceArray = toks[1];
                }
                rule.targetArray = toks[2];
                if (toks.size() >= 4 && toks[3].starts_with('#')) {
                    rule.colorHex = toks[3];
                }
                res.indexLinkRules.push_back(std::move(rule));
            }
        }
    }
    return res;
}

ParsedDirectives DirectivesParser::parseText(const std::string& text) {
    std::vector<std::string> lines;
    std::istringstream iss(text);
    std::string line;
    while (std::getline(iss, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        lines.push_back(std::move(line));
    }
    return parse(lines);
}

IslandSettings DirectivesParser::applyTo(const IslandSettings& base, const ParsedDirectives& directives) {
    IslandSettings out = base;
    if (directives.layoutMode.has_value()) {
        out.layoutMode = *directives.layoutMode;
    }
    if (directives.primaryField.has_value()) {
        out.primaryField = *directives.primaryField;
    }
    for (const auto& h : directives.hiddenEdges) {
        if (std::find(out.hiddenEdges.begin(), out.hiddenEdges.end(), h) == out.hiddenEdges.end()) {
            out.hiddenEdges.push_back(h);
        }
    }
    for (const auto& sv : directives.shownVars) {
        if (std::find(out.shownVars.begin(), out.shownVars.end(), sv) == out.shownVars.end()) {
            out.shownVars.push_back(sv);
        }
    }
    for (const auto& [var, mode] : directives.varLayoutOverrides) {
        out.varLayoutOverrides[var] = mode;
    }
    if (!directives.colorRules.empty()) {
        // Prepend directive color rules so they take precedence over defaults
        std::vector<ColorRule> merged = directives.colorRules;
        merged.insert(merged.end(), out.colorRules.begin(), out.colorRules.end());
        out.colorRules = std::move(merged);
    }
    if (!directives.indexLinkRules.empty()) {
        for (const auto& r : directives.indexLinkRules) {
            bool exists = false;
            for (const auto& cur : out.indexLinkRules) {
                if (cur.sourceArray == r.sourceArray &&
                    cur.sourceField == r.sourceField &&
                    cur.targetArray == r.targetArray) {
                    exists = true;
                    break;
                }
            }
            if (!exists) out.indexLinkRules.push_back(r);
        }
    }
    return out;
}

} // namespace cviz
