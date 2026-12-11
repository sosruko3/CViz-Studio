#pragma once

#include "core/TraceModel.hpp"

#include <optional>
#include <string>
#include <vector>

namespace cviz {

/**
 * Pure C++20 parser for llvm-objdump / GNU objdump Intel-syntax output with -d -l.
 * Filters disassembly strictly to functions belonging to user source files.
 */
class AsmParser {
public:
    static std::string normalizeAddrHex(const std::string& addr);

    static AsmUnit parseObjdump(
        const std::string& rawOutput,
        const std::vector<std::string>& userFiles,
        const std::string& optLevel = "-O0"
    );

    struct MatchLocation {
        int funcIdx = -1;
        int insnIdx = -1;
    };

    static std::optional<MatchLocation> findByAddress(
        const AsmUnit& unit,
        const std::string& ripHex
    );

    static std::vector<MatchLocation> findByLine(
        const AsmUnit& unit,
        const std::string& filePath,
        int line
    );
};

} // namespace cviz
