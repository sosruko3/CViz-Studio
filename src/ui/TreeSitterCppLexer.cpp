#include "ui/TreeSitterCppLexer.hpp"
#include "ui/ThemeColor.hpp"

#include <QFileInfo>
#include <Qsci/qsciscintilla.h>
#include <tree_sitter/api.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <string_view>

extern "C" {
const TSLanguage* tree_sitter_c(void);
const TSLanguage* tree_sitter_cpp(void);
}

namespace cviz {

namespace {

QColor blendRgb(const QColor& a, const QColor& b, qreal t) {
    const qreal u = std::clamp<qreal>(t, 0.0, 1.0);
    return QColor(
        static_cast<int>(std::lround(a.red() + (b.red() - a.red()) * u)),
        static_cast<int>(std::lround(a.green() + (b.green() - a.green()) * u)),
        static_cast<int>(std::lround(a.blue() + (b.blue() - a.blue()) * u))
    );
}

void fillSpan(
    uint32_t s,
    uint32_t e,
    uint32_t rangeStart,
    uint32_t rangeEnd,
    TreeSitterCppLexer::Style st,
    std::vector<uint8_t>& styles
) {
    if (e <= rangeStart || s >= rangeEnd || s >= e) return;
    const uint32_t lo = std::max(s, rangeStart);
    const uint32_t hi = std::min(e, rangeEnd);
    std::fill(
        styles.begin() + static_cast<ptrdiff_t>(lo - rangeStart),
        styles.begin() + static_cast<ptrdiff_t>(hi - rangeStart),
        static_cast<uint8_t>(st)
    );
}

bool isIdentStart(unsigned char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

bool isIdentChar(unsigned char c) {
    return isIdentStart(c) || (c >= '0' && c <= '9');
}

bool isUpperCaseMacro(std::string_view sv) {
    // Require len >= 2 and at least two uppercase letters (or uppercase + underscore/digit)
    // so single-letter template parameters like T, K, V stay Default/Type.
    if (sv.size() < 2) return false;
    int upperCount = 0;
    for (char ch : sv) {
        const unsigned char c = static_cast<unsigned char>(ch);
        if (c >= 'A' && c <= 'Z') {
            ++upperCount;
        } else if ((c >= '0' && c <= '9') || c == '_') {
            continue;
        } else {
            return false;
        }
    }
    return upperCount >= 2 || (upperCount == 1 && sv.find('_') != std::string_view::npos);
}

bool isStandardTypedef(std::string_view sv) {
    static constexpr std::string_view kTypes[] = {
        "size_t", "ssize_t", "ptrdiff_t", "intptr_t", "uintptr_t",
        "int8_t", "int16_t", "int32_t", "int64_t",
        "uint8_t", "uint16_t", "uint32_t", "uint64_t",
        "intmax_t", "uintmax_t", "wchar_t", "char8_t", "char16_t", "char32_t",
        "FILE", "va_list", "time_t", "clock_t", "off_t", "pid_t",
    };
    for (std::string_view t : kTypes) {
        if (sv == t) return true;
    }
    return false;
}

bool isCppCastKeyword(std::string_view sv) {
    return sv == "static_cast" || sv == "dynamic_cast" ||
           sv == "const_cast" || sv == "reinterpret_cast";
}

bool isPunctuationDelimiter(std::string_view sv) {
    return sv.size() == 1 &&
           (sv[0] == '(' || sv[0] == ')' || sv[0] == '[' || sv[0] == ']' ||
            sv[0] == '{' || sv[0] == '}' || sv[0] == ';' || sv[0] == ',' || sv[0] == '.');
}

bool isCppExtension(const QString& extLower) {
    return extLower == "cpp" || extLower == "cc" || extLower == "cxx" || extLower == "c++" ||
           extLower == "hpp" || extLower == "hh" || extLower == "hxx" || extLower == "h++" ||
           extLower == "ipp" || extLower == "tpp";
}

// Match printf-style format specifier starting at text[pos] == '%' inside [pos, limit).
// Returns length of specifier (0 if not a valid format specifier, e.g. "100% done").
size_t matchFormatSpecifier(std::string_view text, size_t pos) {
    const size_t n = text.size();
    if (pos >= n || text[pos] != '%') return 0;
    size_t i = pos + 1;
    if (i >= n) return 0;
    if (text[i] == '%') return 2; // literal %%

    // Optional flags: -, +, space, #, 0
    while (i < n && (text[i] == '-' || text[i] == '+' || text[i] == ' ' || text[i] == '#' || text[i] == '0')) {
        ++i;
    }
    // Optional width: * or digits
    if (i < n && text[i] == '*') {
        ++i;
    } else {
        while (i < n && std::isdigit(static_cast<unsigned char>(text[i]))) ++i;
    }
    // Optional precision: .(* | digits)
    if (i < n && text[i] == '.') {
        ++i;
        if (i < n && text[i] == '*') {
            ++i;
        } else {
            while (i < n && std::isdigit(static_cast<unsigned char>(text[i]))) ++i;
        }
    }
    // Optional length modifier: hh, h, ll, l, j, z, t, L
    if (i < n) {
        if (text[i] == 'h' || text[i] == 'l') {
            const char c = text[i];
            ++i;
            if (i < n && text[i] == c) ++i;
        } else if (text[i] == 'j' || text[i] == 'z' || text[i] == 't' || text[i] == 'L') {
            ++i;
        }
    }
    if (i >= n) return 0;
    const char conv = text[i];
    switch (conv) {
        case 'd': case 'i': case 'u': case 'o': case 'x': case 'X':
        case 'f': case 'F': case 'e': case 'E': case 'g': case 'G':
        case 'a': case 'A': case 'c': case 's': case 'p': case 'n':
            return (i - pos) + 1;
        default:
            return 0;
    }
}

bool isFoldableNodeType(std::string_view type) {
    return type == "compound_statement" ||
           type == "field_declaration_list" ||
           type == "enumerator_list" ||
           type == "initializer_list" ||
           type == "namespace_definition" ||
           type == "preproc_if" ||
           type == "preproc_ifdef" ||
           type == "comment";
}

} // namespace

TreeSitterCppLexer::TreeSitterCppLexer(QObject* parent)
    : QsciLexerCustom(parent) {
    parser_ = ts_parser_new();
    ts_parser_set_language(parser_, tree_sitter_cpp());

    baseFont_.setStyleHint(QFont::Monospace);
    commentFont_ = baseFont_;
    commentFont_.setItalic(true);
    directiveFont_ = baseFont_;
    directiveFont_.setBold(true);

    // Sensible dark defaults before applyTheme() runs
    styleColors_.fill(QColor("#cdd6f4"));
    styleColors_[Keyword] = QColor("#cba6f7");
    styleColors_[Type] = QColor("#f9e2af");
    styleColors_[Namespace] = QColor("#c1cbcd");
    styleColors_[Function] = QColor("#89b4fa");
    styleColors_[Field] = QColor("#b4d8ea");
    styleColors_[Macro] = QColor("#f7bdcf");
    styleColors_[Number] = QColor("#fab387");
    styleColors_[String] = QColor("#a6e3a1");
    styleColors_[EscapeSequence] = QColor("#b1d0c9");
    styleColors_[FormatSpecifier] = QColor("#cba6f7");
    styleColors_[UnclosedString] = QColor("#f38ba8");
    styleColors_[LineComment] = QColor("#6c7086");
    styleColors_[BlockComment] = QColor("#6c7086");
    styleColors_[DirectiveComment] = QColor("#cba6f7");
    styleColors_[PreProcessor] = QColor("#f5c2e7");
    styleColors_[Operator] = QColor("#89dceb");
    styleColors_[Error] = QColor("#f38ba8");
}

TreeSitterCppLexer::~TreeSitterCppLexer() {
    if (cachedTree_) {
        ts_tree_delete(cachedTree_);
        cachedTree_ = nullptr;
    }
    if (parser_) {
        ts_parser_delete(parser_);
        parser_ = nullptr;
    }
}

const char* TreeSitterCppLexer::language() const {
    return (mode_ == LanguageMode::C) ? "C" : "C++";
}

QString TreeSitterCppLexer::description(int style) const {
    // QScintilla skips propagating colors/fonts for any style with an empty description.
    switch (style) {
        case Default:          return QStringLiteral("Default");
        case Keyword:          return QStringLiteral("Keyword");
        case Type:             return QStringLiteral("Type");
        case Namespace:        return QStringLiteral("Namespace");
        case Function:         return QStringLiteral("Function");
        case Field:            return QStringLiteral("Field");
        case Macro:            return QStringLiteral("Macro");
        case Number:           return QStringLiteral("Number");
        case String:           return QStringLiteral("String");
        case EscapeSequence:   return QStringLiteral("Escape Sequence");
        case FormatSpecifier:  return QStringLiteral("Format Specifier");
        case UnclosedString:   return QStringLiteral("Unclosed String");
        case LineComment:      return QStringLiteral("Line Comment");
        case BlockComment:     return QStringLiteral("Block Comment");
        case DirectiveComment: return QStringLiteral("CViz Directive");
        case PreProcessor:     return QStringLiteral("Preprocessor");
        case Operator:         return QStringLiteral("Operator");
        case Error:            return QStringLiteral("Syntax Error");
        default:               return {};
    }
}

const char* TreeSitterCppLexer::wordCharacters() const {
    return "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_";
}

QStringList TreeSitterCppLexer::autoCompletionWordSeparators() const {
    return {QStringLiteral("::"), QStringLiteral("->"), QStringLiteral(".")};
}

int TreeSitterCppLexer::braceStyle() const {
    return Default;
}

const char* TreeSitterCppLexer::blockStart(int* style) const {
    if (style) *style = Default;
    return "{";
}

const char* TreeSitterCppLexer::blockEnd(int* style) const {
    if (style) *style = Default;
    return "}";
}

const char* TreeSitterCppLexer::blockStartKeyword(int* style) const {
    if (style) *style = Keyword;
    return "case catch class default do else for if private protected public struct try union while";
}

QColor TreeSitterCppLexer::defaultColor(int style) const {
    if (style >= 0 && style < StyleCount) {
        return styleColors_[static_cast<size_t>(style)];
    }
    return styleColors_[Default];
}

QColor TreeSitterCppLexer::defaultPaper(int /*style*/) const {
    return paperColor_;
}

QFont TreeSitterCppLexer::defaultFont(int style) const {
    if (style == LineComment || style == BlockComment) return commentFont_;
    if (style == DirectiveComment) return directiveFont_;
    return baseFont_;
}

void TreeSitterCppLexer::applyTheme(const Theme& theme, const QFont& baseFont) {
    baseFont_ = baseFont;
    commentFont_ = baseFont;
    commentFont_.setItalic(true);
    directiveFont_ = baseFont;
    directiveFont_.setBold(true);

    const QColor edBg = themeColor(theme, "editorBg", themeColor(theme, "bg0"));
    const QColor text0 = themeColor(theme, "text0");
    const QColor kw = themeColor(theme, "syntaxKeyword");
    const QColor ty = themeColor(theme, "syntaxType");
    const QColor fn = themeColor(theme, "syntaxFunc");
    const QColor str = themeColor(theme, "syntaxString");
    const QColor num = themeColor(theme, "syntaxNumber");
    const QColor cmt = themeColor(theme, "syntaxComment");
    const QColor pre = themeColor(theme, "syntaxPreproc");
    const QColor op = themeColor(theme, "syntaxOperator");
    const QColor acc = themeColor(theme, "accent", fn);
    const QColor red = themeColor(theme, "red", QColor("#ef4444"));

    // Derive extended semantic roles from each theme's existing palette,
    // while allowing optional explicit overrides in themes/*.json.
    paperColor_ = edBg;
    styleColors_[Default] = text0;
    styleColors_[Keyword] = kw;
    styleColors_[Type] = ty;
    styleColors_[Namespace] = themeColor(theme, "syntaxNamespace", blendRgb(ty, fn, 0.45));
    styleColors_[Function] = fn;
    styleColors_[Field] = themeColor(theme, "syntaxField", blendRgb(text0, op, 0.42));
    styleColors_[Macro] = themeColor(theme, "syntaxMacro", blendRgb(pre, num, 0.35));
    styleColors_[Number] = num;
    styleColors_[String] = str;
    styleColors_[EscapeSequence] = themeColor(theme, "syntaxEscape", blendRgb(op, num, 0.35));
    styleColors_[FormatSpecifier] = themeColor(theme, "syntaxFormat", acc);
    styleColors_[UnclosedString] = red;
    styleColors_[LineComment] = cmt;
    styleColors_[BlockComment] = cmt;
    styleColors_[DirectiveComment] = themeColor(theme, "syntaxDirective", acc);
    styleColors_[PreProcessor] = pre;
    styleColors_[Operator] = op;
    styleColors_[Error] = red;

    setDefaultFont(baseFont_);
    setDefaultPaper(paperColor_);
    setDefaultColor(text0);

    for (int s = 0; s < StyleCount; ++s) {
        setColor(styleColors_[static_cast<size_t>(s)], s);
        setPaper(paperColor_, s);
        setFont(defaultFont(s), s);
    }
}

void TreeSitterCppLexer::setLanguageMode(LanguageMode mode) {
    if (mode_ == mode) return;
    mode_ = mode;
    if (parser_) {
        ts_parser_set_language(
            parser_,
            (mode_ == LanguageMode::C) ? tree_sitter_c() : tree_sitter_cpp()
        );
    }
    if (cachedTree_) {
        ts_tree_delete(cachedTree_);
        cachedTree_ = nullptr;
    }
    cachedUtf8_.clear();
    if (editor()) {
        editor()->recolor();
    }
}

TreeSitterCppLexer::LanguageMode TreeSitterCppLexer::detectLanguageForFile(
    const QString& absPath,
    const QStringList& projectFiles,
    const QString& content
) {
    const QString ext = QFileInfo(absPath).suffix().toLower();
    if (ext == "c") return LanguageMode::C;
    if (isCppExtension(ext)) return LanguageMode::Cpp;

    // Context-aware .h detection: prefer C++ if any sibling file in the project is C++
    for (const QString& p : projectFiles) {
        if (isCppExtension(QFileInfo(p).suffix().toLower())) {
            return LanguageMode::Cpp;
        }
    }

    // Fallback content heuristic for standalone .h headers
    static constexpr const char* kCppMarkers[] = {
        "class ", "namespace ", "template<", "template <",
        "std::", "nullptr", "typename ", "constexpr ",
        "public:", "private:", "protected:", "using namespace"
    };
    for (const char* marker : kCppMarkers) {
        if (content.contains(QLatin1String(marker))) {
            return LanguageMode::Cpp;
        }
    }
    return LanguageMode::C;
}

void TreeSitterCppLexer::setLanguageForFile(
    const QString& absPath,
    const QStringList& projectFiles,
    const QString& content
) {
    setLanguageMode(detectLanguageForFile(absPath, projectFiles, content));
}

bool TreeSitterCppLexer::isCommentOrStringStyle(int style) {
    switch (style) {
        case String:
        case EscapeSequence:
        case FormatSpecifier:
        case UnclosedString:
        case LineComment:
        case BlockComment:
        case DirectiveComment:
            return true;
        default:
            return false;
    }
}

bool TreeSitterCppLexer::isLineCommentOrUnclosedStyle(int style) {
    return style == LineComment ||
           style == DirectiveComment ||
           style == UnclosedString;
}

bool TreeSitterCppLexer::ensureParsed() {
    if (!editor() || !parser_) return false;

    // Read raw UTF-8 bytes directly from Scintilla so programmatic setText() calls
    // under blockSignals(true) are always seen with exact byte offsets.
    const long rawLen = editor()->SendScintilla(QsciScintillaBase::SCI_GETLENGTH);
    if (rawLen <= 0) {
        if (cachedTree_) {
            ts_tree_delete(cachedTree_);
            cachedTree_ = nullptr;
        }
        cachedUtf8_.clear();
        return false;
    }

    const size_t len = static_cast<size_t>(rawLen);
    if (len > kMaxParseBytes) {
        if (cachedTree_) {
            ts_tree_delete(cachedTree_);
            cachedTree_ = nullptr;
        }
        cachedUtf8_.clear();
        return false;
    }

    std::string buf(len + 1, '\0');
    editor()->SendScintilla(
        QsciScintillaBase::SCI_GETTEXT,
        static_cast<unsigned long>(len + 1),
        static_cast<void*>(buf.data())
    );
    buf.resize(len);

    if (cachedTree_ && buf == cachedUtf8_) {
        return true;
    }

    cachedUtf8_ = std::move(buf);
    TSTree* nextTree = ts_parser_parse_string(
        parser_,
        nullptr,
        cachedUtf8_.data(),
        static_cast<uint32_t>(cachedUtf8_.size())
    );
    if (cachedTree_) {
        ts_tree_delete(cachedTree_);
    }
    cachedTree_ = nextTree;

    updateFoldLevels();
    return cachedTree_ != nullptr;
}

void TreeSitterCppLexer::collectFoldSpans(
    TSNode node,
    std::vector<int>& openCount,
    std::vector<int>& closeCount
) const {
    const int lineCount = static_cast<int>(openCount.size());
    if (ts_node_is_named(node)) {
        const std::string_view type(ts_node_type(node));
        if (isFoldableNodeType(type)) {
            const uint32_t startRow = ts_node_start_point(node).row;
            const uint32_t endRow = ts_node_end_point(node).row;
            if (endRow > startRow && static_cast<int>(endRow) < lineCount) {
                ++openCount[startRow];
                ++closeCount[endRow];
            }
            if (type == "comment") {
                return;
            }
        }
    }

    const uint32_t count = ts_node_named_child_count(node);
    for (uint32_t i = 0; i < count; ++i) {
        collectFoldSpans(ts_node_named_child(node, i), openCount, closeCount);
    }
}

void TreeSitterCppLexer::updateFoldLevels() {
    if (!editor() || !cachedTree_) return;
    const int lineCount = editor()->lines();
    if (lineCount <= 0) return;

    std::vector<int> openCount(static_cast<size_t>(lineCount), 0);
    std::vector<int> closeCount(static_cast<size_t>(lineCount), 0);
    collectFoldSpans(ts_tree_root_node(cachedTree_), openCount, closeCount);

    constexpr int kBase = QsciScintillaBase::SC_FOLDLEVELBASE;
    constexpr int kHeader = QsciScintillaBase::SC_FOLDLEVELHEADERFLAG;

    int level = kBase;
    for (int line = 0; line < lineCount; ++line) {
        const int opens = openCount[static_cast<size_t>(line)];
        const int closes = closeCount[static_cast<size_t>(line)];

        // On lines that both close one block and open another (e.g. `} else {`),
        // step back before setting the header flag so folding the prior block stops here.
        int lineLevel = level;
        int nextLevel = level + opens - closes;
        if (opens > 0 && closes > 0) {
            lineLevel = std::max(kBase, level - closes);
            nextLevel = lineLevel + opens;
        }
        if (nextLevel < kBase) nextLevel = kBase;

        int flags = lineLevel;
        if (nextLevel > lineLevel) {
            flags |= kHeader;
        }
        editor()->SendScintilla(
            QsciScintillaBase::SCI_SETFOLDLEVEL,
            static_cast<unsigned long>(line),
            static_cast<long>(flags)
        );
        level = nextLevel;
    }
}

void TreeSitterCppLexer::styleText(int start, int end) {
    if (!editor() || end <= start) return;

    const bool parsed = ensureParsed();
    const size_t spanLen = static_cast<size_t>(end - start);
    std::vector<uint8_t> styles(spanLen, static_cast<uint8_t>(Default));

    if (parsed && cachedTree_) {
        const uint32_t docLen = static_cast<uint32_t>(cachedUtf8_.size());
        const uint32_t rStart = static_cast<uint32_t>(std::max(0, start));
        const uint32_t rEnd = std::min(static_cast<uint32_t>(end), docLen);
        if (rStart < rEnd) {
            paintNode(ts_tree_root_node(cachedTree_), rStart, rEnd, styles);
        }
    }

    // Emit exact `end - start` bytes via run-length encoding
    startStyling(start);
    size_t i = 0;
    while (i < spanLen) {
        const uint8_t st = styles[i];
        size_t j = i + 1;
        while (j < spanLen && styles[j] == st) ++j;
        setStyling(static_cast<int>(j - i), static_cast<int>(st));
        i = j;
    }
}

void TreeSitterCppLexer::paintComment(
    uint32_t ns,
    uint32_t ne,
    uint32_t rangeStart,
    uint32_t rangeEnd,
    std::vector<uint8_t>& styles
) const {
    const std::string_view sv(cachedUtf8_.data() + ns, ne - ns);
    const bool isBlock = sv.size() >= 2 && sv[0] == '/' && sv[1] == '*';
    fillSpan(ns, ne, rangeStart, rangeEnd, isBlock ? BlockComment : LineComment, styles);

    // Highlight @cviz / @viz directive tags and their payload on each comment line
    size_t pos = 0;
    while (pos < sv.size()) {
        const size_t pCviz = sv.find("@cviz", pos);
        const size_t pViz = sv.find("@viz", pos);
        const size_t hit = std::min(pCviz, pViz);
        if (hit == std::string_view::npos) break;

        const size_t tagLen = (hit == pCviz) ? 5 : 4;
        const bool boundaryBefore = (hit == 0 || !isIdentChar(static_cast<unsigned char>(sv[hit - 1])));
        const bool boundaryAfter = (hit + tagLen >= sv.size() || !isIdentChar(static_cast<unsigned char>(sv[hit + tagLen])));
        if (!boundaryBefore || !boundaryAfter) {
            pos = hit + 1;
            continue;
        }

        // Extend directive highlight to end of current line (stopping before "*/" in block comments)
        size_t lineEnd = sv.find('\n', hit + tagLen);
        if (lineEnd == std::string_view::npos) lineEnd = sv.size();
        if (isBlock) {
            const size_t blkEnd = sv.find("*/", hit + tagLen);
            if (blkEnd != std::string_view::npos && blkEnd < lineEnd) {
                lineEnd = blkEnd;
            }
        }
        while (lineEnd > hit + tagLen && std::isspace(static_cast<unsigned char>(sv[lineEnd - 1]))) {
            --lineEnd;
        }

        fillSpan(
            ns + static_cast<uint32_t>(hit),
            ns + static_cast<uint32_t>(lineEnd),
            rangeStart,
            rangeEnd,
            DirectiveComment,
            styles
        );
        pos = lineEnd;
    }
}

void TreeSitterCppLexer::paintStringLiteral(
    TSNode node,
    bool scanFormats,
    uint32_t rangeStart,
    uint32_t rangeEnd,
    std::vector<uint8_t>& styles
) const {
    const uint32_t ns = ts_node_start_byte(node);
    const uint32_t ne = ts_node_end_byte(node);
    const std::string_view sv(cachedUtf8_.data() + ns, ne - ns);
    const std::string_view type(ts_node_type(node));

    // Detect unclosed string/char literals
    const bool isString = (type == "string_literal");
    const bool isChar = (type == "char_literal");
    if ((isString && (sv.size() < 2 || sv.back() != '"')) ||
        (isChar && (sv.size() < 2 || sv.back() != '\''))) {
        fillSpan(ns, ne, rangeStart, rangeEnd, UnclosedString, styles);
        return;
    }

    fillSpan(ns, ne, rangeStart, rangeEnd, String, styles);

    if (scanFormats && isString && sv.size() >= 3) {
        // Scan string body for printf-style format specifiers (skipping escaped chars)
        const size_t quotePos = sv.find('"');
        if (quotePos != std::string_view::npos) {
            size_t i = quotePos + 1;
            const size_t limit = sv.size() - 1;
            while (i < limit) {
                if (sv[i] == '\\') {
                    i += 2;
                    continue;
                }
                if (sv[i] == '%') {
                    const size_t flen = matchFormatSpecifier(sv.substr(0, limit), i);
                    if (flen > 0) {
                        fillSpan(
                            ns + static_cast<uint32_t>(i),
                            ns + static_cast<uint32_t>(i + flen),
                            rangeStart,
                            rangeEnd,
                            FormatSpecifier,
                            styles
                        );
                        i += flen;
                        continue;
                    }
                }
                ++i;
            }
        }
    }

    // Paint escape_sequence children on top of String
    const uint32_t childCount = ts_node_child_count(node);
    for (uint32_t c = 0; c < childCount; ++c) {
        const TSNode ch = ts_node_child(node, c);
        if (ts_node_is_named(ch) && std::string_view(ts_node_type(ch)) == "escape_sequence") {
            fillSpan(ts_node_start_byte(ch), ts_node_end_byte(ch), rangeStart, rangeEnd, EscapeSequence, styles);
        }
    }
}

void TreeSitterCppLexer::paintPreprocArg(
    uint32_t ns,
    uint32_t ne,
    uint32_t rangeStart,
    uint32_t rangeEnd,
    std::vector<uint8_t>& styles
) const {
    // Tree-sitter treats macro replacement lists as a single raw `preproc_arg` leaf;
    // do a lightweight scan so numbers, strings, comments, and macro names inside `#define` get styled.
    const std::string_view sv(cachedUtf8_.data() + ns, ne - ns);
    size_t i = 0;
    const size_t n = sv.size();
    while (i < n) {
        const unsigned char c = static_cast<unsigned char>(sv[i]);
        if (c == '/' && i + 1 < n && sv[i + 1] == '/') {
            size_t endLine = sv.find('\n', i);
            if (endLine == std::string_view::npos) endLine = n;
            paintComment(ns + static_cast<uint32_t>(i), ns + static_cast<uint32_t>(endLine), rangeStart, rangeEnd, styles);
            i = endLine;
        } else if (c == '/' && i + 1 < n && sv[i + 1] == '*') {
            size_t endBlk = sv.find("*/", i + 2);
            endBlk = (endBlk == std::string_view::npos) ? n : (endBlk + 2);
            paintComment(ns + static_cast<uint32_t>(i), ns + static_cast<uint32_t>(endBlk), rangeStart, rangeEnd, styles);
            i = endBlk;
        } else if (c == '"' || c == '\'') {
            const char q = sv[i];
            size_t j = i + 1;
            while (j < n && sv[j] != q) {
                if (sv[j] == '\\' && j + 1 < n) {
                    j += 2;
                } else {
                    ++j;
                }
            }
            const bool closed = (j < n && sv[j] == q);
            const size_t endPos = closed ? (j + 1) : n;
            fillSpan(
                ns + static_cast<uint32_t>(i),
                ns + static_cast<uint32_t>(endPos),
                rangeStart,
                rangeEnd,
                closed ? String : UnclosedString,
                styles
            );
            i = endPos;
        } else if (std::isdigit(c)) {
            size_t j = i + 1;
            while (j < n && (isIdentChar(static_cast<unsigned char>(sv[j])) || sv[j] == '.' || sv[j] == '\'')) {
                ++j;
            }
            fillSpan(ns + static_cast<uint32_t>(i), ns + static_cast<uint32_t>(j), rangeStart, rangeEnd, Number, styles);
            i = j;
        } else if (isIdentStart(c)) {
            size_t j = i + 1;
            while (j < n && isIdentChar(static_cast<unsigned char>(sv[j]))) ++j;
            const std::string_view id = sv.substr(i, j - i);
            if (id == "NULL" || id == "nullptr" || id == "true" || id == "false") {
                fillSpan(ns + static_cast<uint32_t>(i), ns + static_cast<uint32_t>(j), rangeStart, rangeEnd, Number, styles);
            } else if (isStandardTypedef(id)) {
                fillSpan(ns + static_cast<uint32_t>(i), ns + static_cast<uint32_t>(j), rangeStart, rangeEnd, Type, styles);
            } else if (isUpperCaseMacro(id)) {
                fillSpan(ns + static_cast<uint32_t>(i), ns + static_cast<uint32_t>(j), rangeStart, rangeEnd, Macro, styles);
            }
            i = j;
        } else {
            ++i;
        }
    }
}

void TreeSitterCppLexer::paintCallee(
    TSNode node,
    uint32_t rangeStart,
    uint32_t rangeEnd,
    std::vector<uint8_t>& styles
) const {
    const uint32_t ns = ts_node_start_byte(node);
    const uint32_t ne = ts_node_end_byte(node);
    if (ne <= rangeStart || ns >= rangeEnd || ns >= ne) return;

    const std::string_view type(ts_node_type(node));
    if (type == "identifier" || type == "field_identifier") {
        const std::string_view sv(cachedUtf8_.data() + ns, ne - ns);
        if (isCppCastKeyword(sv)) {
            fillSpan(ns, ne, rangeStart, rangeEnd, Keyword, styles);
        } else if (isUpperCaseMacro(sv)) {
            fillSpan(ns, ne, rangeStart, rangeEnd, Macro, styles);
        } else {
            fillSpan(ns, ne, rangeStart, rangeEnd, Function, styles);
        }
        return;
    }

    if (type == "field_expression") {
        const uint32_t count = ts_node_child_count(node);
        for (uint32_t i = 0; i < count; ++i) {
            const TSNode ch = ts_node_child(node, i);
            const char* fieldName = ts_node_field_name_for_child(node, i);
            if (fieldName && std::strcmp(fieldName, "field") == 0) {
                paintCallee(ch, rangeStart, rangeEnd, styles);
            } else {
                paintNode(ch, rangeStart, rangeEnd, styles);
            }
        }
        return;
    }

    if (type == "qualified_identifier" || type == "template_function" || type == "template_method") {
        const uint32_t count = ts_node_child_count(node);
        for (uint32_t i = 0; i < count; ++i) {
            const TSNode ch = ts_node_child(node, i);
            const char* fieldName = ts_node_field_name_for_child(node, i);
            if (fieldName && std::strcmp(fieldName, "name") == 0) {
                paintCallee(ch, rangeStart, rangeEnd, styles);
            } else {
                paintNode(ch, rangeStart, rangeEnd, styles);
            }
        }
        return;
    }

    paintNode(node, rangeStart, rangeEnd, styles);
}

void TreeSitterCppLexer::paintDeclaratorName(
    TSNode node,
    uint32_t rangeStart,
    uint32_t rangeEnd,
    std::vector<uint8_t>& styles
) const {
    const uint32_t ns = ts_node_start_byte(node);
    const uint32_t ne = ts_node_end_byte(node);
    if (ne <= rangeStart || ns >= rangeEnd || ns >= ne) return;

    const std::string_view type(ts_node_type(node));
    if (type == "identifier" || type == "field_identifier" || type == "destructor_name") {
        fillSpan(ns, ne, rangeStart, rangeEnd, Function, styles);
        return;
    }
    if (type == "operator_name") {
        paintNode(node, rangeStart, rangeEnd, styles);
        return;
    }
    if (type == "qualified_identifier" || type == "template_function") {
        const uint32_t count = ts_node_child_count(node);
        for (uint32_t i = 0; i < count; ++i) {
            const TSNode ch = ts_node_child(node, i);
            const char* fieldName = ts_node_field_name_for_child(node, i);
            if (fieldName && std::strcmp(fieldName, "name") == 0) {
                paintDeclaratorName(ch, rangeStart, rangeEnd, styles);
            } else {
                paintNode(ch, rangeStart, rangeEnd, styles);
            }
        }
        return;
    }
    if (type == "parenthesized_declarator" || type == "pointer_declarator" ||
        type == "reference_declarator" || type == "attributed_declarator") {
        const uint32_t count = ts_node_child_count(node);
        for (uint32_t i = 0; i < count; ++i) {
            const TSNode ch = ts_node_child(node, i);
            if (ts_node_is_named(ch)) {
                paintDeclaratorName(ch, rangeStart, rangeEnd, styles);
            } else {
                paintNode(ch, rangeStart, rangeEnd, styles);
            }
        }
        return;
    }

    paintNode(node, rangeStart, rangeEnd, styles);
}

void TreeSitterCppLexer::paintNode(
    TSNode node,
    uint32_t rangeStart,
    uint32_t rangeEnd,
    std::vector<uint8_t>& styles
) const {
    const uint32_t ns = ts_node_start_byte(node);
    const uint32_t ne = ts_node_end_byte(node);
    if (ne <= rangeStart || ns >= rangeEnd || ns >= ne) return;

    // Unclosed quotes or stray tokens inside ERROR nodes
    if (ts_node_is_error(node)) {
        const std::string_view sv(cachedUtf8_.data() + ns, ne - ns);
        if (!sv.empty() && (sv[0] == '"' || sv[0] == '\'')) {
            fillSpan(ns, ne, rangeStart, rangeEnd, UnclosedString, styles);
            return;
        }
        // Otherwise recurse so valid siblings inside an incomplete statement still highlight cleanly
        const uint32_t count = ts_node_child_count(node);
        for (uint32_t i = 0; i < count; ++i) {
            paintNode(ts_node_child(node, i), rangeStart, rangeEnd, styles);
        }
        return;
    }

    // Anonymous tokens: keywords, preprocessor `#...`, operators, delimiters
    if (!ts_node_is_named(node)) {
        const std::string_view sv(cachedUtf8_.data() + ns, ne - ns);
        if (sv.empty()) return;
        if (sv[0] == '#') {
            fillSpan(ns, ne, rangeStart, rangeEnd, PreProcessor, styles);
        } else if (isIdentStart(static_cast<unsigned char>(sv[0]))) {
            if (sv == "NULL" || sv == "nullptr" || sv == "true" || sv == "false") {
                fillSpan(ns, ne, rangeStart, rangeEnd, Number, styles);
            } else {
                fillSpan(ns, ne, rangeStart, rangeEnd, Keyword, styles);
            }
        } else if (!isPunctuationDelimiter(sv)) {
            const unsigned char c0 = static_cast<unsigned char>(sv[0]);
            if (!std::isspace(c0)) {
                fillSpan(ns, ne, rangeStart, rangeEnd, Operator, styles);
            }
        }
        return;
    }

    const std::string_view type(ts_node_type(node));

    // 1) Comments (with @cviz / @viz directive highlight)
    if (type == "comment") {
        paintComment(ns, ne, rangeStart, rangeEnd, styles);
        return;
    }

    // 2) Strings, char literals, system headers (<vector>, <stdio.h>)
    if (type == "string_literal" || type == "raw_string_literal" ||
        type == "char_literal" || type == "system_lib_string") {
        paintStringLiteral(node, type == "string_literal", rangeStart, rangeEnd, styles);
        return;
    }

    // 3) Numeric, boolean, and null literals
    if (type == "number_literal" || type == "true" || type == "false" ||
        type == "null" || type == "literal_suffix") {
        fillSpan(ns, ne, rangeStart, rangeEnd, Number, styles);
        return;
    }

    // 4) Types & namespaces
    if (type == "primitive_type" || type == "type_identifier" ||
        type == "auto" || type == "placeholder_type_specifier") {
        fillSpan(ns, ne, rangeStart, rangeEnd, Type, styles);
        return;
    }
    if (type == "sized_type_specifier") {
        const uint32_t count = ts_node_child_count(node);
        for (uint32_t i = 0; i < count; ++i) {
            const TSNode ch = ts_node_child(node, i);
            if (!ts_node_is_named(ch)) {
                fillSpan(ts_node_start_byte(ch), ts_node_end_byte(ch), rangeStart, rangeEnd, Type, styles);
            } else {
                paintNode(ch, rangeStart, rangeEnd, styles);
            }
        }
        return;
    }
    if (type == "namespace_identifier") {
        fillSpan(ns, ne, rangeStart, rangeEnd, Namespace, styles);
        return;
    }

    // 5) Named keywords (`this`)
    if (type == "this") {
        fillSpan(ns, ne, rangeStart, rangeEnd, Keyword, styles);
        return;
    }

    // 6) Preprocessor nodes
    if (type == "preproc_directive") {
        fillSpan(ns, ne, rangeStart, rangeEnd, PreProcessor, styles);
        return;
    }
    if (type == "preproc_arg") {
        paintPreprocArg(ns, ne, rangeStart, rangeEnd, styles);
        return;
    }
    if (type == "preproc_def" || type == "preproc_function_def" || type == "preproc_ifdef") {
        const uint32_t count = ts_node_child_count(node);
        for (uint32_t i = 0; i < count; ++i) {
            const TSNode ch = ts_node_child(node, i);
            const char* fieldName = ts_node_field_name_for_child(node, i);
            if (fieldName && std::strcmp(fieldName, "name") == 0) {
                fillSpan(ts_node_start_byte(ch), ts_node_end_byte(ch), rangeStart, rangeEnd, Macro, styles);
            } else {
                paintNode(ch, rangeStart, rangeEnd, styles);
            }
        }
        return;
    }
    if (type == "preproc_defined") {
        const uint32_t count = ts_node_child_count(node);
        for (uint32_t i = 0; i < count; ++i) {
            const TSNode ch = ts_node_child(node, i);
            if (!ts_node_is_named(ch) && std::string_view(ts_node_type(ch)) == "defined") {
                fillSpan(ts_node_start_byte(ch), ts_node_end_byte(ch), rangeStart, rangeEnd, PreProcessor, styles);
            } else if (ts_node_is_named(ch) && std::string_view(ts_node_type(ch)) == "identifier") {
                fillSpan(ts_node_start_byte(ch), ts_node_end_byte(ch), rangeStart, rangeEnd, Macro, styles);
            } else {
                paintNode(ch, rangeStart, rangeEnd, styles);
            }
        }
        return;
    }

    // 7) Functions, methods, calls, destructors
    if (type == "function_declarator") {
        const uint32_t count = ts_node_child_count(node);
        for (uint32_t i = 0; i < count; ++i) {
            const TSNode ch = ts_node_child(node, i);
            const char* fieldName = ts_node_field_name_for_child(node, i);
            if (fieldName && std::strcmp(fieldName, "declarator") == 0) {
                paintDeclaratorName(ch, rangeStart, rangeEnd, styles);
            } else {
                paintNode(ch, rangeStart, rangeEnd, styles);
            }
        }
        return;
    }
    if (type == "call_expression") {
        const uint32_t count = ts_node_child_count(node);
        for (uint32_t i = 0; i < count; ++i) {
            const TSNode ch = ts_node_child(node, i);
            const char* fieldName = ts_node_field_name_for_child(node, i);
            if (fieldName && std::strcmp(fieldName, "function") == 0) {
                paintCallee(ch, rangeStart, rangeEnd, styles);
            } else {
                paintNode(ch, rangeStart, rangeEnd, styles);
            }
        }
        return;
    }
    if (type == "destructor_name") {
        fillSpan(ns, ne, rangeStart, rangeEnd, Function, styles);
        return;
    }

    // 8) Struct/class fields & general identifiers
    if (type == "field_identifier") {
        fillSpan(ns, ne, rangeStart, rangeEnd, Field, styles);
        return;
    }
    if (type == "identifier") {
        const std::string_view sv(cachedUtf8_.data() + ns, ne - ns);
        if (sv == "NULL" || sv == "nullptr") {
            fillSpan(ns, ne, rangeStart, rangeEnd, Number, styles);
        } else if (isCppCastKeyword(sv)) {
            fillSpan(ns, ne, rangeStart, rangeEnd, Keyword, styles);
        } else if (isStandardTypedef(sv)) {
            fillSpan(ns, ne, rangeStart, rangeEnd, Type, styles);
        } else if (isUpperCaseMacro(sv)) {
            fillSpan(ns, ne, rangeStart, rangeEnd, Macro, styles);
        }
        return;
    }

    // 9) Default container traversal
    const uint32_t count = ts_node_child_count(node);
    for (uint32_t i = 0; i < count; ++i) {
        paintNode(ts_node_child(node, i), rangeStart, rangeEnd, styles);
    }
}

} // namespace cviz
