#pragma once

#include "core/TraceModel.hpp"

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace cviz {

struct ParsedDirectives {
    std::optional<LayoutMode> layoutMode;
    std::map<std::string, LayoutMode> varLayoutOverrides;
    std::optional<std::string> primaryField;
    std::vector<std::string> hiddenEdges;
    std::vector<std::string> shownVars;
    std::vector<ColorRule> colorRules;
    std::vector<IndexLinkRule> indexLinkRules;
};

/**
 * Pure C++20 parser for optional `// @cviz ...` comment directives in C/C++ source code.
 * Supported directives:
 *   // @cviz layout [<var>] <auto|binary|nary|heap|graph|array|stack|queue|hashtable|grid2d|multiarray>
 *   // @cviz link <srcArray>[.<field>] -> <dstArray> [#hexColor]
 *   // @cviz color <field> <op> <value> <#hexColor>
 *   // @cviz primary <field>
 *   // @cviz show <var1>, <var2>
 *   // @cviz hide <edgeOrVar1>, <edgeOrVar2>
 */
class DirectivesParser {
public:
    static ParsedDirectives parse(const std::vector<std::string>& lines);
    static ParsedDirectives parseText(const std::string& text);
    static IslandSettings applyTo(const IslandSettings& base, const ParsedDirectives& directives);
};

} // namespace cviz
