#pragma once

#include "backend/ThemeManager.hpp"

#include <QColor>
#include <QFont>
#include <QString>
#include <QStringList>
#include <Qsci/qscilexercustom.h>

#include <array>
#include <cstdint>
#include <string>
#include <vector>

struct TSNode;
struct TSParser;
struct TSTree;

namespace cviz {

// Tree-sitter powered C17 / C++20 custom QScintilla lexer with AST-based code folding.
// Keeps style IDs strictly within 0..17, well below CodeEditorDock's margin-heat (140)
// and inline-annotation (160) style offsets.
class TreeSitterCppLexer final : public QsciLexerCustom {
    Q_OBJECT
public:
    enum Style : int {
        Default = 0,
        Keyword = 1,
        Type = 2,
        Namespace = 3,
        Function = 4,
        Field = 5,
        Macro = 6,
        Number = 7,
        String = 8,
        EscapeSequence = 9,
        FormatSpecifier = 10,
        UnclosedString = 11,
        LineComment = 12,
        BlockComment = 13,
        DirectiveComment = 14,
        PreProcessor = 15,
        Operator = 16,
        Error = 17,
        StyleCount = 18
    };

    enum class LanguageMode {
        C,
        Cpp
    };

    explicit TreeSitterCppLexer(QObject* parent = nullptr);
    ~TreeSitterCppLexer() override;

    // QsciLexer / QsciLexerCustom overrides
    const char* language() const override;
    QString description(int style) const override;
    void styleText(int start, int end) override;

    const char* wordCharacters() const override;
    QStringList autoCompletionWordSeparators() const override;
    int braceStyle() const override;
    const char* blockStart(int* style = nullptr) const override;
    const char* blockEnd(int* style = nullptr) const override;
    const char* blockStartKeyword(int* style = nullptr) const override;

    QColor defaultColor(int style) const override;
    QColor defaultPaper(int style) const override;
    QFont defaultFont(int style) const override;

    // Theme & language configuration
    void applyTheme(const Theme& theme, const QFont& baseFont);
    void setLanguageMode(LanguageMode mode);
    LanguageMode languageMode() const { return mode_; }

    // Context-aware C vs C++ selection (.c -> C, .cpp/.hpp -> C++, .h -> project/content heuristic)
    static LanguageMode detectLanguageForFile(
        const QString& absPath,
        const QStringList& projectFiles,
        const QString& content
    );
    void setLanguageForFile(
        const QString& absPath,
        const QStringList& projectFiles,
        const QString& content
    );

    // Style classification helpers used by CxxCodeEditor smart-typing guards
    static bool isCommentOrStringStyle(int style);
    static bool isLineCommentOrUnclosedStyle(int style);

    static constexpr size_t kMaxParseBytes = 512 * 1024;

private:
    bool ensureParsed();
    void updateFoldLevels();
    void collectFoldSpans(TSNode node, std::vector<int>& openCount, std::vector<int>& closeCount) const;

    void paintNode(TSNode node, uint32_t rangeStart, uint32_t rangeEnd, std::vector<uint8_t>& styles) const;
    void paintCallee(TSNode node, uint32_t rangeStart, uint32_t rangeEnd, std::vector<uint8_t>& styles) const;
    void paintDeclaratorName(TSNode node, uint32_t rangeStart, uint32_t rangeEnd, std::vector<uint8_t>& styles) const;
    void paintComment(uint32_t ns, uint32_t ne, uint32_t rangeStart, uint32_t rangeEnd, std::vector<uint8_t>& styles) const;
    void paintStringLiteral(TSNode node, bool scanFormats, uint32_t rangeStart, uint32_t rangeEnd, std::vector<uint8_t>& styles) const;
    void paintPreprocArg(uint32_t ns, uint32_t ne, uint32_t rangeStart, uint32_t rangeEnd, std::vector<uint8_t>& styles) const;

    TSParser* parser_ = nullptr;
    TSTree* cachedTree_ = nullptr;
    std::string cachedUtf8_;
    LanguageMode mode_ = LanguageMode::Cpp;

    std::array<QColor, StyleCount> styleColors_{};
    QColor paperColor_{"#1e1e2e"};
    QFont baseFont_{"JetBrains Mono", 10};
    QFont commentFont_{"JetBrains Mono", 10};
    QFont directiveFont_{"JetBrains Mono", 10};
};

} // namespace cviz
