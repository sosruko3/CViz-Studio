#include "core/AsmParser.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <sstream>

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

std::string normalizePath(const std::string& p) {
    if (p.empty()) return "";
    std::error_code ec;
    fs::path canonical = fs::weakly_canonical(fs::path(p), ec);
    if (!ec) return canonical.string();
    return fs::path(p).lexically_normal().string();
}

bool matchesUserFile(const std::string& file, const std::vector<std::string>& normUserFiles) {
    if (file.empty()) return false;
    if (file.find("unbuf.h") != std::string::npos ||
        file.find("cviz_cpp_memhook") != std::string::npos ||
        file.rfind("/usr/", 0) == 0 ||
        file.rfind("/lib", 0) == 0) {
        return false;
    }
    const std::string nf = normalizePath(file);
    const std::string base = fs::path(nf).filename().string();
    for (const auto& uf : normUserFiles) {
        if (nf == uf) return true;
        if (!base.empty() && base == fs::path(uf).filename().string()) {
            // Confirm same parent if relative matched
            if (nf.size() <= uf.size() && uf.ends_with(base)) return true;
            if (uf.ends_with(nf)) return true;
        }
    }
    return false;
}

bool sameFilePath(const std::string& a, const std::string& b) {
    if (a == b) return true;
    if (a.empty() || b.empty()) return false;
    const std::string na = normalizePath(a);
    const std::string nb = normalizePath(b);
    if (na == nb) return true;
    return fs::path(na).filename() == fs::path(nb).filename();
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

    // Strip optional trailing " (discriminator N)" or " (inlined by ...)"
    const auto disc = t.find(" (");
    if (disc != std::string::npos) {
        t = trimCopy(t.substr(0, disc));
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

    std::vector<std::string> normUsers;
    normUsers.reserve(userFiles.size());
    for (const auto& uf : userFiles) {
        normUsers.push_back(normalizePath(uf));
    }

    std::istringstream iss(rawOutput);
    std::string line;

    AsmFunction curFunc;
    bool inFunc = false;
    bool funcHasUserCode = false;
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

        if (line.rfind("Disassembly of section ", 0) == 0) {
            flushFunc();
            continue;
        }

        std::string funcName;
        if (tryParseFuncHeader(line, funcName)) {
            flushFunc();
            inFunc = true;
            curFunc.name = funcName;
            // Filter obvious CRT / PLT wrappers early
            if (funcName.find("@plt") != std::string::npos ||
                funcName == "_init" || funcName == "_fini" || funcName == "_start" ||
                funcName.rfind("__libc", 0) == 0 || funcName.rfind("__do_global", 0) == 0 ||
                funcName.rfind("_dl_", 0) == 0 || funcName.rfind("frame_dummy", 0) == 0 ||
                funcName.rfind("register_tm", 0) == 0 || funcName.rfind("deregister_tm", 0) == 0) {
                inFunc = false;
            }
            continue;
        }

        if (!inFunc) continue;

        std::string annFile;
        int annLine = 0;
        if (tryParseFileLineComment(line, annFile, annLine)) {
            if (matchesUserFile(annFile, normUsers)) {
                curFile = normalizePath(annFile);
                curLine = annLine;
                curIsSystem = false;
                funcHasUserCode = true;
            } else {
                curIsSystem = (annFile.rfind("/usr/", 0) == 0 ||
                               annFile.find("unbuf.h") != std::string::npos ||
                               annFile.find("cviz_cpp_memhook") != std::string::npos);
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
