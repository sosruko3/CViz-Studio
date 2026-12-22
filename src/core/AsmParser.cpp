#include "core/AsmParser.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <filesystem>
#include <sstream>
#include <string_view>

namespace fs = std::filesystem;

namespace cviz {

namespace {

std::string trimCopy(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

bool isHexStr(const std::string& s) {
    if (s.empty()) return false;
    for (unsigned char c : s) {
        if (!std::isxdigit(c)) return false;
    }
    return true;
}

// Construct via u8string_view so UTF-8 paths aren't decoded via the Windows ANSI code page.
fs::path utf8Path(std::string_view p) {
    return fs::path(std::u8string_view(reinterpret_cast<const char8_t*>(p.data()), p.size()));
}

std::string pathToUtf8(const fs::path& p) {
    const std::u8string u8 = p.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

std::string replaceBackslashes(std::string_view s) {
    std::string out(s);
    std::replace(out.begin(), out.end(), '\\', '/');
    return out;
}

std::string asciiLower(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s) {
        out.push_back(static_cast<char>(std::tolower(c)));
    }
    return out;
}

std::string normalizeForCompare(std::string_view p) {
    return asciiLower(replaceBackslashes(p));
}

#ifndef _WIN32
bool isWindowsDrivePath(std::string_view p) {
    return p.size() >= 3 &&
           std::isalpha(static_cast<unsigned char>(p[0])) != 0 &&
           p[1] == ':' &&
           (p[2] == '/' || p[2] == '\\');
}
#endif

bool hasPathSuffixWithBoundary(std::string_view fullPath, std::string_view suffix) {
    if (suffix.empty() || fullPath.size() < suffix.size()) return false;
    if (!fullPath.ends_with(suffix)) return false;
    if (fullPath.size() == suffix.size()) return true;
    return fullPath[fullPath.size() - suffix.size() - 1] == '/';
}

bool isSystemHeaderPath(std::string_view file) {
    const std::string norm = normalizeForCompare(file);
    return norm.find("unbuf.h") != std::string::npos ||
           norm.find("cviz_cpp_memhook") != std::string::npos ||
           norm.rfind("/usr/", 0) == 0 ||
           norm.rfind("/lib", 0) == 0 ||
           norm.find("/ucrt64/") != std::string::npos ||
           norm.find("/mingw64/") != std::string::npos ||
           norm.find("/mingw32/") != std::string::npos ||
           norm.find("/clang64/") != std::string::npos ||
           norm.find("/clangarm64/") != std::string::npos ||
           norm.find("windows kits") != std::string::npos ||
           norm.find("microsoft visual studio") != std::string::npos ||
           norm.find("/applications/xcode") != std::string::npos ||
           norm.find("/library/developer/commandlinetools") != std::string::npos ||
           norm.find("/system/library/") != std::string::npos ||
           norm.find("/opt/homebrew/") != std::string::npos;
}

bool isRuntimeWrapperFunction(std::string_view funcName) {
    if (funcName.find("@plt") != std::string_view::npos) return true;
    static constexpr std::array<std::string_view, 25> kExact = {
        "_init",
        "_fini",
        "_start",
        "mainCRTStartup",
        "WinMainCRTStartup",
        "__tmainCRTStartup",
        "DllMainCRTStartup",
        "__main",
        "___chkstk_ms",
        "__chkstk_ms",
        "__pei386_runtime_relocator",
        "_gnu_exception_handler",
        "__report_error",
        "do_pseudo_reloc",
        "pre_c_init",
        "pre_cpp_init",
        "__gcc_register_frame",
        "__gcc_deregister_frame",
        "_CRT_INIT",
        "__security_init_cookie",
        "__C_specific_handler",
        "atexit",
        "dyld_stub_binder",
        "__mh_execute_header",
        "___clang_call_terminate",
    };
    for (const std::string_view name : kExact) {
        if (funcName == name) return true;
    }
    static constexpr std::array<std::string_view, 10> kPrefixes = {
        "__libc",
        "__do_global",
        "_dl_",
        "frame_dummy",
        "register_tm",
        "deregister_tm",
        "__mingw_",
        "_Unwind_",
        "__dyld_",
        "_cviz_",
    };
    for (const std::string_view prefix : kPrefixes) {
        if (funcName.starts_with(prefix)) return true;
    }
    return false;
}

std::string normalizePath(const std::string& p) {
    if (p.empty()) return "";
    const std::string fwd = replaceBackslashes(p);
#ifndef _WIN32
    // Avoid prepending POSIX cwd onto Windows drive paths during cross-OS parsing tests.
    if (isWindowsDrivePath(fwd)) {
        return replaceBackslashes(pathToUtf8(utf8Path(fwd).lexically_normal()));
    }
#endif
    std::error_code ec;
    const fs::path input = utf8Path(fwd);
    const fs::path canonical = fs::weakly_canonical(input, ec);
    if (!ec) return replaceBackslashes(pathToUtf8(canonical));
    return replaceBackslashes(pathToUtf8(input.lexically_normal()));
}

bool matchesUserFile(const std::string& file, const std::vector<std::string>& cmpUserFiles) {
    if (file.empty() || isSystemHeaderPath(file)) {
        return false;
    }
    const std::string nf = normalizeForCompare(normalizePath(file));
    for (const auto& uf : cmpUserFiles) {
        if (nf == uf) return true;
        // Require a '/' boundary so unrelated parent directories with the same filename don't collide.
        if (hasPathSuffixWithBoundary(uf, nf) || hasPathSuffixWithBoundary(nf, uf)) {
            return true;
        }
    }
    return false;
}

bool sameFilePath(const std::string& a, const std::string& b) {
    if (a == b) return true;
    if (a.empty() || b.empty()) return false;
    const std::string na = normalizeForCompare(normalizePath(a));
    const std::string nb = normalizeForCompare(normalizePath(b));
    if (na == nb) return true;
    return hasPathSuffixWithBoundary(na, nb) || hasPathSuffixWithBoundary(nb, na);
}

bool tryParseFuncHeader(const std::string& line, std::string& outFuncName) {
    // Pattern: "<hex> <name>:"
    const std::string t = trimCopy(line);
    const auto sp = t.find(' ');
    if (sp == std::string::npos) return false;
    const std::string addrPart = t.substr(0, sp);
    if (!isHexStr(addrPart)) return false;
    const auto lt = t.find('<', sp);
    const auto rcolon = t.rfind(">:");
    if (lt == std::string::npos || rcolon == std::string::npos || rcolon <= lt + 1) return false;
    outFuncName = t.substr(lt + 1, rcolon - lt - 1);
    return true;
}

bool tryParseFileLineComment(const std::string& rawLine, std::string& outFile, int& outLine) {
    std::string t = trimCopy(rawLine);
    if (!t.empty() && t.front() == ';') {
        t = trimCopy(t.substr(1));
    }
    if (t.empty()) return false;
    if (t.ends_with("():")) return false;

    // Strip only trailing objdump annotations so paths like "C:\Program Files (x86)\...\foo.c:12" survive.
    for (const std::string_view tag : {" (discriminator ", " (inlined by "}) {
        if (const auto pos = t.rfind(tag); pos != std::string::npos) {
            t = trimCopy(t.substr(0, pos));
        }
    }

    const auto colon = t.rfind(':');
    if (colon == std::string::npos || colon == 0 || colon + 1 >= t.size()) return false;
    const std::string lineStr = t.substr(colon + 1);
    for (unsigned char c : lineStr) {
        if (!std::isdigit(c)) return false;
    }
    try {
        outLine = std::stoi(lineStr);
    } catch (...) {
        return false;
    }
    outFile = trimCopy(t.substr(0, colon));
    return !outFile.empty() && outLine > 0;
}

bool tryParseInstruction(const std::string& rawLine, std::string& outAddrHex, std::string& outText) {
    const std::string t = trimCopy(rawLine);
    if (t.empty() || t.front() == ';') return false;
    const auto colon = t.find(':');
    if (colon == std::string::npos || colon == 0) return false;
    const std::string addrPart = t.substr(0, colon);
    if (!isHexStr(addrPart)) return false;
    // objdump always emits whitespace after "<addr>:", preventing drive letters like "C:\dir\file.c:12:5"
    // from being misparsed as a fake instruction at 0xc.
    if (colon + 1 >= t.size() || !std::isspace(static_cast<unsigned char>(t[colon + 1]))) return false;
    std::string rest = trimCopy(t.substr(colon + 1));
    if (rest.empty()) return false;
    // Normalize tabs/multiple spaces inside instruction text to single spaces cleanly while keeping mnemonic alignment
    std::string cleanText;
    cleanText.reserve(rest.size());
    bool firstTabHandled = false;
    for (size_t i = 0; i < rest.size(); ++i) {
        char c = rest[i];
        if (c == '\t') {
            if (!firstTabHandled) {
                cleanText.push_back(' ');
                firstTabHandled = true;
            } else {
                cleanText.push_back(' ');
            }
        } else {
            cleanText.push_back(c);
        }
    }
    outAddrHex = AsmParser::normalizeAddrHex(addrPart);
    outText = trimCopy(cleanText);
    return !outText.empty();
}

} // namespace

std::string AsmParser::normalizeAddrHex(const std::string& addr) {
    std::string s = trimCopy(addr);
    if (s.ends_with(':')) s.pop_back();
    if (s.rfind("0x", 0) == 0 || s.rfind("0X", 0) == 0) {
        s = s.substr(2);
    }
    std::string lower;
    lower.reserve(s.size());
    for (unsigned char c : s) {
        if (std::isxdigit(c)) {
            lower.push_back(static_cast<char>(std::tolower(c)));
        } else {
            break;
        }
    }
    if (lower.empty()) return "";
    size_t nz = 0;
    while (nz + 1 < lower.size() && lower[nz] == '0') ++nz;
    return "0x" + lower.substr(nz);
}

AsmUnit AsmParser::parseObjdump(
    const std::string& rawOutput,
    const std::vector<std::string>& userFiles,
    const std::string& optLevel
) {
    AsmUnit unit;
    unit.optLevel = optLevel;

    std::vector<std::string> cmpUsers;
    cmpUsers.reserve(userFiles.size());
    for (const auto& uf : userFiles) {
        cmpUsers.push_back(normalizeForCompare(normalizePath(uf)));
    }

    std::istringstream iss(rawOutput);
    std::string line;

    AsmFunction curFunc;
    bool inFunc = false;
    bool funcHasUserCode = false;
    bool isMachO = false;
    bool inStubSection = false;
    std::string curFile;
    int curLine = 0;
    bool curIsSystem = false;

    auto flushFunc = [&]() {
        if (inFunc && funcHasUserCode && !curFunc.instructions.empty()) {
            unit.functions.push_back(std::move(curFunc));
        }
        curFunc = AsmFunction{};
        inFunc = false;
        funcHasUserCode = false;
        curFile.clear();
        curLine = 0;
        curIsSystem = false;
    };

    while (std::getline(iss, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();

        if (!isMachO && asciiLower(line).find("file format mach-o") != std::string::npos) {
            isMachO = true;
            continue;
        }

        if (line.rfind("Disassembly of section ", 0) == 0) {
            flushFunc();
            if (line.find("__TEXT,") != std::string::npos) {
                isMachO = true;
            }
            inStubSection = line.find("__TEXT,__stubs") != std::string::npos ||
                            line.find("__TEXT,__stub_helper") != std::string::npos;
            continue;
        }

        if (inStubSection) continue;

        std::string funcName;
        if (tryParseFuncHeader(line, funcName)) {
            flushFunc();
            const std::string rawFuncName = funcName;
            // Mach-O prepends a single '_' to C symbols (leaving '__' runtime internals intact).
            if (isMachO && funcName.size() > 1 && funcName[0] == '_' && funcName[1] != '_') {
                funcName.erase(0, 1);
            }
            inFunc = true;
            curFunc.name = funcName;
            // Filter obvious ELF / PE-COFF MinGW / Mach-O CRT and stub wrappers early
            if (isRuntimeWrapperFunction(rawFuncName) || isRuntimeWrapperFunction(funcName)) {
                inFunc = false;
            }
            continue;
        }

        if (!inFunc) continue;

        std::string annFile;
        int annLine = 0;
        if (tryParseFileLineComment(line, annFile, annLine)) {
            if (matchesUserFile(annFile, cmpUsers)) {
                curFile = normalizePath(annFile);
                curLine = annLine;
                curIsSystem = false;
                funcHasUserCode = true;
            } else {
                curIsSystem = isSystemHeaderPath(annFile);
                if (curIsSystem) {
                    curFile.clear();
                    curLine = 0;
                } else {
                    curFile = normalizePath(annFile);
                    curLine = annLine;
                }
            }
            continue;
        }

        std::string addrHex;
        std::string insnText;
        if (tryParseInstruction(line, addrHex, insnText)) {
            AsmInstruction insn;
            insn.addrHex = std::move(addrHex);
            insn.text = std::move(insnText);
            if (!curIsSystem && !curFile.empty()) {
                insn.file = curFile;
                insn.line = curLine;
            }
            curFunc.instructions.push_back(std::move(insn));
        }
    }

    flushFunc();
    unit.available = !unit.functions.empty();
    return unit;
}

std::optional<AsmParser::MatchLocation> AsmParser::findByAddress(
    const AsmUnit& unit,
    const std::string& ripHex
) {
    const std::string target = normalizeAddrHex(ripHex);
    if (target.empty()) return std::nullopt;
    for (int fi = 0; fi < static_cast<int>(unit.functions.size()); ++fi) {
        const auto& fn = unit.functions[static_cast<size_t>(fi)];
        for (int ii = 0; ii < static_cast<int>(fn.instructions.size()); ++ii) {
            if (fn.instructions[static_cast<size_t>(ii)].addrHex == target) {
                return MatchLocation{fi, ii};
            }
        }
    }
    return std::nullopt;
}

std::vector<AsmParser::MatchLocation> AsmParser::findByLine(
    const AsmUnit& unit,
    const std::string& filePath,
    int line
) {
    std::vector<MatchLocation> out;
    if (line <= 0) return out;
    for (int fi = 0; fi < static_cast<int>(unit.functions.size()); ++fi) {
        const auto& fn = unit.functions[static_cast<size_t>(fi)];
        for (int ii = 0; ii < static_cast<int>(fn.instructions.size()); ++ii) {
            const auto& insn = fn.instructions[static_cast<size_t>(ii)];
            if (insn.line == line && (filePath.empty() || sameFilePath(insn.file, filePath))) {
                out.push_back({fi, ii});
            }
        }
    }
    return out;
}

} // namespace cviz
