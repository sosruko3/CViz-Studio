#include "core/ColorRules.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cstdlib>

namespace cviz {

namespace {

std::string trimCopy(std::string_view sv) {
    size_t b = 0;
    while (b < sv.size() && std::isspace(static_cast<unsigned char>(sv[b]))) ++b;
    size_t e = sv.size();
    while (e > b && std::isspace(static_cast<unsigned char>(sv[e - 1]))) --e;
    return std::string(sv.substr(b, e - b));
}

std::string stripQuotes(std::string_view sv) {
    std::string s = trimCopy(sv);
    if (s.size() >= 2 &&
        ((s.front() == '\'' && s.back() == '\'') || (s.front() == '"' && s.back() == '"'))) {
        return s.substr(1, s.size() - 2);
    }
    return s;
}

std::string toLowerCopy(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return s;
}

bool parseDoubleStrict(const std::string& s, double& out) {
    if (s.empty()) return false;
    char* end = nullptr;
    out = std::strtod(s.c_str(), &end);
    return end != s.c_str() && *end == '\0';
}

} // namespace

std::optional<std::string> resolvePrimaryField(const GraphNode& node, const std::string& preference) {
    if (node.fields.empty()) return std::nullopt;
    std::string pref = trimCopy(preference);
    if (!pref.empty() && pref != "auto") {
        if (auto found = node.findField(pref)) {
            return pref;
        }
    }
    static constexpr std::array<const char*, 9> kCommonNames = {
        "data", "key", "val", "value", "id", "name", "ch", "char", "weight"
    };
    for (const char* cand : kCommonNames) {
        if (node.findField(cand).has_value()) {
            return std::string(cand);
        }
    }
    return node.fields.front().first;
}

std::optional<std::string> evaluateColorRules(const GraphNode& node, const std::vector<ColorRule>& rules) {
    for (const auto& rule : rules) {
        if (rule.field.empty() || rule.colorHex.empty()) continue;
        auto actualOpt = node.findField(rule.field);
        if (!actualOpt.has_value()) continue;

        const std::string actualStr = stripQuotes(*actualOpt);
        const std::string targetStr = stripQuotes(rule.value);

        double actualNum = 0.0;
        double targetNum = 0.0;
        const bool bothNum = parseDoubleStrict(actualStr, actualNum) && parseDoubleStrict(targetStr, targetNum);

        bool match = false;
        if (rule.op == "==") {
            match = (actualStr == targetStr) || (bothNum && actualNum == targetNum);
        } else if (rule.op == "!=") {
            match = !((actualStr == targetStr) || (bothNum && actualNum == targetNum));
        } else if (rule.op == ">") {
            match = bothNum ? (actualNum > targetNum) : (actualStr > targetStr);
        } else if (rule.op == "<") {
            match = bothNum ? (actualNum < targetNum) : (actualStr < targetStr);
        } else if (rule.op == ">=") {
            match = bothNum ? (actualNum >= targetNum) : (actualStr >= targetStr);
        } else if (rule.op == "<=") {
            match = bothNum ? (actualNum <= targetNum) : (actualStr <= targetStr);
        } else if (rule.op == "contains") {
            match = toLowerCopy(actualStr).find(toLowerCopy(targetStr)) != std::string::npos;
        } else {
            match = (actualStr == targetStr);
        }

        if (match) return rule.colorHex;
    }
    return std::nullopt;
}

} // namespace cviz
