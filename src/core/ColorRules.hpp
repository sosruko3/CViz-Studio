#pragma once

#include "core/TraceModel.hpp"

#include <optional>
#include <string>

namespace cviz {

std::optional<std::string> resolvePrimaryField(const GraphNode& node, const std::string& preference);

std::optional<std::string> evaluateColorRules(const GraphNode& node, const std::vector<ColorRule>& rules);

} // namespace cviz
