#include "ui/CodeEditorDock.hpp"
#include "core/AsmParser.hpp"
#include "ui/AsmFormatHelper.hpp"
#include "ui/ThemeColor.hpp"

#include <QFileInfo>
#include <QFont>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QShortcut>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <map>

namespace cviz {

namespace {

long toScintillaBgr(const QColor& c) {
    return (static_cast<long>(c.blue()) << 16) |
           (static_cast<long>(c.green()) << 8) |
           static_cast<long>(c.red());
}

QColor blendColor(const QColor& a, const QColor& b, qreal t) {
    const qreal u = std::clamp<qreal>(t, 0.0, 1.0);
    return QColor(
        static_cast<int>(std::lround(a.red() + (b.red() - a.red()) * u)),
        static_cast<int>(std::lround(a.green() + (b.green() - a.green()) * u)),
        static_cast<int>(std::lround(a.blue() + (b.blue() - a.blue()) * u))
    );
}

QByteArray pickEditorMonoFontFamily() {
    // Scintilla's SCI_STYLESETFONT bypasses QFont::StyleHint fallback, so pick an installed
    // monospace family explicitly for stock Windows systems without JetBrains Mono.
    const QStringList installed = QFontDatabase::families();
    for (const char* candidate : {"JetBrains Mono", "SF Mono", "Menlo", "Cascadia Mono", "Consolas"}) {
        const QString name = QString::fromLatin1(candidate);
        if (installed.contains(name, Qt::CaseInsensitive)) {
            return name.toUtf8();
        }
    }
    return QFontDatabase::systemFont(QFontDatabase::FixedFont).family().toUtf8();
}

bool sameCodeFile(const std::string& a, const QString& b) {
    if (a.empty() || b.isEmpty()) return false;
    const QString qa = QString::fromStdString(a);
    if (qa == b) return true;
    return QFileInfo(qa).fileName() == QFileInfo(b).fileName();
}

} // namespace

CodeEditorDock::CodeEditorDock(QWidget* parent)
    : QWidget(parent) {
    setObjectName("CodeEditorDock");
    setupUi();
    setupMarkers();
}

void CodeEditorDock::triggerSaveAndRun() {
    flushCurrentTabState();
    if (!buffers_.isEmpty()) {
        emit saveAndRunRequested(allFileContents());
    }
}

void CodeEditorDock::setupUi() {
    auto* outerLay = new QVBoxLayout(this);
    outerLay->setContentsMargins(0, 0, 0, 0);
    outerLay->setSpacing(0);

    auto* container = new QFrame(this);
    container->setObjectName("DockContainer");
    outerLay->addWidget(container);
    rootLay_ = new QVBoxLayout(container);
    rootLay_->setContentsMargins(0, 0, 0, 0);
    rootLay_->setSpacing(0);

    // Multi-file project tab bar (shown only when >1 files)
    fileTabBar_ = new QTabBar(container);
    fileTabBar_->setExpanding(false);
    fileTabBar_->setDrawBase(false);
    fileTabBar_->hide();
    rootLay_->addWidget(fileTabBar_);

    // External conflict banner
    conflictBanner_ = new QFrame(container);
    conflictBanner_->setObjectName("BannerConflict");
    auto* confLay = new QHBoxLayout(conflictBanner_);
    confLay->setContentsMargins(10, 6, 10, 6);
    conflictLbl_ = new QLabel("File changed externally on disk while you have unsaved edits.", conflictBanner_);
    auto* btnReload = new QPushButton("Reload from Disk", conflictBanner_);
    auto* btnKeep = new QPushButton("Keep My Edits", conflictBanner_);
    confLay->addWidget(conflictLbl_, 1);
    confLay->addWidget(btnReload);
    confLay->addWidget(btnKeep);
    conflictBanner_->hide();
    rootLay_->addWidget(conflictBanner_);

    // Compile error banner
    errorBanner_ = new QFrame(container);
    errorBanner_->setObjectName("BannerError");
    auto* errLay = new QVBoxLayout(errorBanner_);
    errLay->setContentsMargins(10, 6, 10, 6);
    errLay->setSpacing(4);
    auto* errTop = new QHBoxLayout();
    errorSummaryLbl_ = new QLabel(errorBanner_);
    errorSummaryLbl_->setWordWrap(true);
    toggleRawBtn_ = new QPushButton("Raw", errorBanner_);
    toggleRawBtn_->setCheckable(true);
    toggleRawBtn_->setFixedWidth(48);
    errTop->addWidget(errorSummaryLbl_, 1);
    errTop->addWidget(toggleRawBtn_, 0, Qt::AlignTop);
    errLay->addLayout(errTop);

    errorRawView_ = new QPlainTextEdit(errorBanner_);
    errorRawView_->setReadOnly(true);
    errorRawView_->setMaximumHeight(105);
    errorRawView_->hide();
    errLay->addWidget(errorRawView_);
    errorBanner_->hide();
    rootLay_->addWidget(errorBanner_);

    // QScintilla Editor with C/C++ smart typing helpers
    editor_ = new CxxCodeEditor(container);
    editor_->setUtf8(true);
    editor_->setTabWidth(2);
    editor_->setIndentationsUseTabs(false);
    editor_->setAutoIndent(true);
    editor_->setIndentationGuides(true);
    editor_->setTabIndents(true);
    editor_->setBackspaceUnindents(true);
    editor_->setBraceMatching(QsciScintilla::SloppyBraceMatch);
    editor_->setCaretLineVisible(true);
    editor_->setCaretWidth(2);
    editor_->setMarginType(0, QsciScintilla::NumberMargin);
    editor_->setMarginLineNumbers(0, true);
    editor_->setMarginWidth(0, "0000");
    editor_->setMarginType(1, QsciScintilla::TextMarginRightJustified);
    editor_->setMarginWidth(1, 0);
    editor_->setFolding(QsciScintilla::PlainFoldStyle, 2);
    editor_->setMarginWidth(2, 12);
    editor_->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);

    lexer_ = new QsciLexerCPP(editor_);
    editor_->setLexer(lexer_);
    // Fix #3: dedicated style offsets outside QsciLexerCPP's 0..127 range, configured after setLexer()
    editor_->SendScintilla(QsciScintillaBase::SCI_MARGINSETSTYLEOFFSET, 140UL);
    editor_->SendScintilla(QsciScintillaBase::SCI_ANNOTATIONSETSTYLEOFFSET, 160UL);
    editor_->setAnnotationDisplay(QsciScintilla::AnnotationStandard);
    setupAutocomplete();

    // Inline Find / Replace bar (Ctrl+F / Ctrl+Shift+H)
    findBar_ = new FindReplaceBar(editor_, container);
    rootLay_->addWidget(findBar_);

    rootLay_->addWidget(editor_, 1);

    connect(fileTabBar_, &QTabBar::currentChanged, this, [this](int idx) {
        if (idx < 0 || idx >= tabOrder_.size()) return;
        switchToFileTab(tabOrder_[idx], false);
    });

    connect(editor_, &QsciScintilla::modificationChanged, this, [this](bool m) {
        if (buffers_.contains(activeFilePath_)) {
            buffers_[activeFilePath_].dirty = m;
            refreshTabTitles();
        }
        emit dirtyStateChanged(isDirty());
    });

    connect(editor_, &QsciScintilla::linesChanged, this, &CodeEditorDock::updateMarginWidth);
    connect(editor_, &QsciScintilla::textChanged, this, [this]() {
        if (findBar_) findBar_->refreshIfVisible();
        if (!lensesStale_) {
            lensesStale_ = true;
            clearInlineLenses();
        }
    });
    connect(editor_, &CxxCodeEditor::gutterLineClicked, this, &CodeEditorDock::onGutterLineClicked);
    connect(editor_, &CxxCodeEditor::gutterLineDwelled, this, [this](int lineZero, const QRect&) {
        if (!lensSettings_.showAsmLineHover || lensesStale_ || activeFilePath_.isEmpty()) {
            setHoveredDrawerLine(-1);
            return;
        }
        const bool hasLeak = lensSettings_.showInlineLeaksHeat && leaksByLine_.contains(lineZero);
        const bool hasAsm = asmO0_.available && !asmForLine(lineZero + 1).empty();
        setHoveredDrawerLine((hasLeak || hasAsm) ? lineZero : -1);
    });
    connect(editor_, &CxxCodeEditor::gutterHoverLeft, this, [this]() {
        setHoveredDrawerLine(-1);
    });
    connect(editor_, &CxxCodeEditor::gutterDismissImmediate, this, [this]() {
        setHoveredDrawerLine(-1);
    });
    connect(editor_, &QsciScintilla::cursorPositionChanged, this, [this](int line, int) {
        if (!activeFilePath_.isEmpty() && line >= 0) {
            emit cursorLineChanged(activeFilePath_, line + 1);
        }
    });
    connect(toggleRawBtn_, &QPushButton::toggled, errorRawView_, &QPlainTextEdit::setVisible);

    connect(btnReload, &QPushButton::clicked, this, [this]() {
        if (pendingConflictFile_.isEmpty()) return;
        if (buffers_.contains(pendingConflictFile_)) {
            buffers_[pendingConflictFile_].content = pendingDiskContent_;
            buffers_[pendingConflictFile_].dirty = false;
            if (pendingConflictFile_ == activeFilePath_) {
                editor_->blockSignals(true);
                editor_->setText(pendingDiskContent_);
                editor_->setModified(false);
                editor_->blockSignals(false);
            }
            refreshTabTitles();
            emit dirtyStateChanged(isDirty());
        }
        hideExternalConflictBanner();
        emit saveAndRunRequested(allFileContents());
    });
    connect(btnKeep, &QPushButton::clicked, this, &CodeEditorDock::hideExternalConflictBanner);

    auto* scSave = new QShortcut(QKeySequence("Ctrl+S"), editor_, nullptr, nullptr, Qt::WidgetWithChildrenShortcut);
    connect(scSave, &QShortcut::activated, this, &CodeEditorDock::triggerSaveAndRun);
    auto* scRun = new QShortcut(QKeySequence("Ctrl+Return"), editor_, nullptr, nullptr, Qt::WidgetWithChildrenShortcut);
    connect(scRun, &QShortcut::activated, this, &CodeEditorDock::triggerSaveAndRun);
    auto* scFind = new QShortcut(QKeySequence::Find, container, nullptr, nullptr, Qt::WidgetWithChildrenShortcut);
    connect(scFind, &QShortcut::activated, this, [this]() { openFindBar(false); });
    auto* scReplace = new QShortcut(QKeySequence("Ctrl+Shift+H"), container, nullptr, nullptr, Qt::WidgetWithChildrenShortcut);
    connect(scReplace, &QShortcut::activated, this, [this]() { openFindBar(true); });
}

void CodeEditorDock::setupAutocomplete() {
    apis_ = new QsciAPIs(lexer_);
    const QStringList words = {
        // C17 / C++20 keywords & types
        "auto", "bool", "break", "case", "char", "class", "const", "constexpr",
        "continue", "default", "delete", "do", "double", "else", "enum", "explicit",
        "extern", "false", "float", "for", "if", "inline", "int", "int32_t",
        "int64_t", "long", "namespace", "new", "noexcept", "NULL", "nullptr",
        "override", "private", "protected", "public", "return", "short", "signed",
        "size_t", "sizeof", "static", "struct", "switch", "template", "this",
        "true", "typedef", "typename", "uint32_t", "uint64_t", "unsigned",
        "using", "virtual", "void", "while",
        // C standard library & DSA staples
        "assert", "calloc", "exit", "fprintf", "free", "malloc", "memcpy",
        "memmove", "memset", "printf", "puts", "realloc", "scanf", "snprintf",
        "strcmp", "strcpy", "strlen", "strncmp",
        // C++ STL & smart pointers
        "std::array", "std::cin", "std::cout", "std::deque", "std::endl",
        "std::ios::sync_with_stdio", "std::list", "std::make_shared",
        "std::make_unique", "std::map", "std::max", "std::min", "std::move",
        "std::pair", "std::queue", "std::set", "std::shared_ptr", "std::sort",
        "std::stack", "std::string", "std::swap", "std::unique_ptr",
        "std::unordered_map", "std::unordered_set", "std::vector",
        // Preprocessor & cviz directives
        "include", "define", "ifdef", "ifndef", "endif", "pragma",
        "@cviz", "layout=", "primary=", "hide=", "color=", "link=",
    };
    for (const QString& w : words) {
        apis_->add(w);
    }
    apis_->prepare();

    editor_->setAutoCompletionSource(QsciScintilla::AcsAll);
    editor_->setAutoCompletionThreshold(3);
    editor_->setAutoCompletionCaseSensitivity(false);
    editor_->setAutoCompletionReplaceWord(true);
    editor_->setAutoCompletionUseSingle(QsciScintilla::AcusNever);
}

void CodeEditorDock::setupMarkers() {
    markerActive_ = editor_->markerDefine(QsciScintilla::Background);
    markerCrash_ = editor_->markerDefine(QsciScintilla::Background);
    markerError_ = editor_->markerDefine(QsciScintilla::Background);
}

void CodeEditorDock::updateMarginWidth() {
    const int digits = static_cast<int>(std::max<qsizetype>(3, QString::number(editor_->lines()).length() + 1));
    editor_->setMarginWidth(0, QString(digits, '0'));
}

void CodeEditorDock::applyTheme(const Theme& theme) {
    theme_ = theme;

    QFont codeFont("JetBrains Mono", 10);
    codeFont.setStyleHint(QFont::Monospace);

    const QColor edBg = themeColor(theme, "editorBg", themeColor(theme, "bg0"));
    const QColor text0 = themeColor(theme, "text0");
    const QColor mBg = themeColor(theme, "editorMarginBg", themeColor(theme, "bg1"));
    const QColor mFg = themeColor(theme, "editorMarginFg", themeColor(theme, "text2"));

    lexer_->setDefaultFont(codeFont);
    lexer_->setDefaultPaper(edBg);
    lexer_->setDefaultColor(text0);
    for (int i = 0; i <= 127; ++i) {
        lexer_->setFont(codeFont, i);
        lexer_->setPaper(edBg, i);
        lexer_->setColor(text0, i);
    }

    auto setBoth = [&](int style, const QColor& col) {
        lexer_->setColor(col, style);
        if (style + 64 <= 127) lexer_->setColor(col, style + 64);
    };

    setBoth(QsciLexerCPP::Default, text0);
    setBoth(QsciLexerCPP::Identifier, text0);
    setBoth(QsciLexerCPP::Keyword, themeColor(theme, "syntaxKeyword"));
    setBoth(QsciLexerCPP::KeywordSet2, themeColor(theme, "syntaxType"));
    setBoth(QsciLexerCPP::GlobalClass, themeColor(theme, "syntaxType"));
    setBoth(QsciLexerCPP::Comment, themeColor(theme, "syntaxComment"));
    setBoth(QsciLexerCPP::CommentLine, themeColor(theme, "syntaxComment"));
    setBoth(QsciLexerCPP::CommentDoc, themeColor(theme, "syntaxComment"));
    setBoth(QsciLexerCPP::CommentLineDoc, themeColor(theme, "syntaxComment"));
    setBoth(QsciLexerCPP::Number, themeColor(theme, "syntaxNumber"));
    setBoth(QsciLexerCPP::DoubleQuotedString, themeColor(theme, "syntaxString"));
    setBoth(QsciLexerCPP::SingleQuotedString, themeColor(theme, "syntaxString"));
    setBoth(QsciLexerCPP::RawString, themeColor(theme, "syntaxString"));
    setBoth(QsciLexerCPP::PreProcessor, themeColor(theme, "syntaxPreproc"));
    setBoth(QsciLexerCPP::PreProcessorComment, themeColor(theme, "syntaxComment"));
    setBoth(QsciLexerCPP::PreProcessorCommentLineDoc, themeColor(theme, "syntaxComment"));
    setBoth(QsciLexerCPP::Operator, themeColor(theme, "syntaxOperator"));
    setBoth(QsciLexerCPP::UnclosedString, themeColor(theme, "red"));

    editor_->setPaper(edBg);
    editor_->setColor(text0);
    editor_->setMarginsFont(codeFont);
    editor_->setMarginsBackgroundColor(mBg);
    editor_->setMarginsForegroundColor(mFg);
    editor_->setFoldMarginColors(mBg, mBg);
    editor_->setCaretForegroundColor(themeColor(theme, "editorCaret", text0));
    editor_->setCaretLineBackgroundColor(themeColor(theme, "editorCaretLine", themeColor(theme, "bg2")));
    editor_->setSelectionBackgroundColor(themeColor(theme, "editorSelection"));
    editor_->setSelectionForegroundColor(text0);
    editor_->setMatchedBraceBackgroundColor(themeColor(theme, "bg3"));
    editor_->setMatchedBraceForegroundColor(themeColor(theme, "accent"));
    editor_->setUnmatchedBraceBackgroundColor(themeColor(theme, "editorErrorLine"));
    editor_->setUnmatchedBraceForegroundColor(themeColor(theme, "red"));

    editor_->setMarkerBackgroundColor(themeColor(theme, "editorActiveLine"), markerActive_);
    editor_->setMarkerBackgroundColor(themeColor(theme, "editorCrashLine"), markerCrash_);
    editor_->setMarkerBackgroundColor(themeColor(theme, "editorErrorLine"), markerError_);
    editor_->setIndentationGuidesBackgroundColor(edBg);
    editor_->setIndentationGuidesForegroundColor(themeColor(theme, "border"));
    if (findBar_) findBar_->applyTheme(theme);
    applyLensStyles();
}

void CodeEditorDock::applyLensStyles() {
    if (!editor_) return;
    editor_->SendScintilla(QsciScintillaBase::SCI_MARGINSETSTYLEOFFSET, 140UL);
    editor_->SendScintilla(QsciScintillaBase::SCI_ANNOTATIONSETSTYLEOFFSET, 160UL);

    const QColor edBg = themeColor(theme_, "editorBg", themeColor(theme_, "bg0"));
    const QColor bg1 = themeColor(theme_, "bg1", QColor("#111827"));
    const QColor mBg = themeColor(theme_, "editorMarginBg", bg1);
    const QColor text0 = themeColor(theme_, "text0", QColor("#f1f5f9"));
    const QColor text1 = themeColor(theme_, "text1", QColor("#cbd5e1"));
    const QColor coolFg = themeColor(theme_, "text2", QColor("#94a3b8"));
    const QColor warmFg = themeColor(theme_, "amber", QColor("#fbbf24"));
    const QColor hotFg = themeColor(theme_, "red", QColor("#ef4444"));
    const QColor accentCol = themeColor(theme_, "accent", QColor("#38bdf8"));

    // Seamless native editor backgrounds: pure editorBg for leaks, 1-step tint for inline ASM
    const QColor leakBg = edBg;
    const QColor asmBg = blendColor(edBg, bg1, 0.30);
    const QColor mutedRed = blendColor(hotFg, text1, 0.14);
    const QColor mutedWarm = blendColor(warmFg, coolFg, 0.35);
    const QColor asmTextFg = blendColor(text0, coolFg, 0.25);

    const QByteArray monoFamily = pickEditorMonoFontFamily();
    auto setSciStyle = [&](unsigned long styleId, const QColor& fg, const QColor& bg, bool bold, bool italic, int ptSize) {
        editor_->SendScintilla(QsciScintillaBase::SCI_STYLESETFORE, styleId, toScintillaBgr(fg));
        editor_->SendScintilla(QsciScintillaBase::SCI_STYLESETBACK, styleId, toScintillaBgr(bg));
        editor_->SendScintilla(QsciScintillaBase::SCI_STYLESETBOLD, styleId, bold ? 1L : 0L);
        editor_->SendScintilla(QsciScintillaBase::SCI_STYLESETITALIC, styleId, italic ? 1L : 0L);
        editor_->SendScintilla(QsciScintillaBase::SCI_STYLESETSIZE, styleId, static_cast<long>(ptSize));
        // Win64 LLP64 makes unsigned long (32-bit) distinct from uintptr_t (64-bit), causing ambiguity with QColor overload.
        editor_->SendScintilla(QsciScintillaBase::SCI_STYLESETFONT, static_cast<uintptr_t>(styleId), monoFamily.constData());
    };

    // Margin 1 heat tiers (offset 140 => relative 0, 1, 2)
    setSciStyle(140UL, coolFg, mBg, false, false, 8);
    setSciStyle(141UL, warmFg, mBg, true, false, 8);
    setSciStyle(142UL, hotFg, mBg, true, false, 8);

    // Below-line AnnotationStandard styles (offset 160 => relative 0..5), exact 10pt editor mono
    setSciStyle(160UL, mutedRed, leakBg, false, false, 10);  // 0: leak header (plain muted red, no box)
    setSciStyle(161UL, mutedWarm, leakBg, false, false, 10); // 1: leak detail bullet
    setSciStyle(162UL, accentCol, asmBg, false, false, 10);  // 2: ASM sub-line tag (e.g. 68.1)
    setSciStyle(163UL, coolFg, asmBg, false, false, 10);     // 3: ASM address (e.g. 0x401388)
    setSciStyle(164UL, asmTextFg, asmBg, false, false, 10);  // 4: ASM instruction text
    setSciStyle(165UL, coolFg, asmBg, false, true, 10);      // 5: "+N more instructions" footer
}

void CodeEditorDock::clearInlineLenses() {
    if (!editor_) return;
    editor_->clearMarginText(-1);
    editor_->clearAnnotations(-1);
    editor_->setMarginWidth(1, 0);
    leaksByLine_.clear();
    pinnedDrawerLine_ = -1;
    hoveredDrawerLine_ = -1;
}

std::vector<const AsmInstruction*> CodeEditorDock::asmForLine(int lineOneBased) const {
    std::vector<const AsmInstruction*> out;
    if (!asmO0_.available || activeFilePath_.isEmpty() || lineOneBased <= 0) return out;
    const auto matches = AsmParser::findByLine(asmO0_, activeFilePath_.toStdString(), lineOneBased);
    out.reserve(matches.size());
    for (const auto& loc : matches) {
        if (loc.funcIdx >= 0 && loc.funcIdx < static_cast<int>(asmO0_.functions.size())) {
            const auto& fn = asmO0_.functions[static_cast<size_t>(loc.funcIdx)];
            if (loc.insnIdx >= 0 && loc.insnIdx < static_cast<int>(fn.instructions.size())) {
                out.push_back(&fn.instructions[static_cast<size_t>(loc.insnIdx)]);
            }
        }
    }
    return out;
}

void CodeEditorDock::applyStyledAnnotation(int lineIdx, const QList<StyledAnnotationLine>& styledLines) {
    if (!editor_ || lineIdx < 0 || lineIdx >= editor_->lines()) return;
    if (styledLines.isEmpty()) {
        editor_->clearAnnotations(lineIdx);
        return;
    }

    // Construct SCI_ANNOTATIONSETSTYLES strictly against UTF-8 byte lengths
    QByteArray utf8Text;
    QByteArray styleBytes;
    for (int i = 0; i < styledLines.size(); ++i) {
        if (i > 0) {
            const int prevStyle = styledLines[i - 1].isEmpty() ? 0 : styledLines[i - 1].last().relStyle;
            utf8Text.append('\n');
            styleBytes.append(static_cast<char>(prevStyle));
        }
        for (const auto& seg : styledLines[i]) {
            const QByteArray segUtf8 = seg.text.toUtf8();
            utf8Text.append(segUtf8);
            styleBytes.append(segUtf8.size(), static_cast<char>(seg.relStyle));
        }
    }

    const uintptr_t uLine = static_cast<uintptr_t>(lineIdx);
    editor_->SendScintilla(QsciScintillaBase::SCI_ANNOTATIONSETTEXT, uLine, utf8Text.constData());
    editor_->SendScintilla(QsciScintillaBase::SCI_ANNOTATIONSETSTYLES, uLine, styleBytes.constData());
}

void CodeEditorDock::refreshLineAnnotation(int lineIdx) {
    if (!editor_ || lineIdx < 0 || lineIdx >= editor_->lines()) return;

    QList<StyledAnnotationLine> styledLines;
    const bool hasLeak = lensSettings_.showInlineLeaksHeat && leaksByLine_.contains(lineIdx);
    const bool isExpanded = (lineIdx == pinnedDrawerLine_ || lineIdx == hoveredDrawerLine_);

    if (hasLeak) {
        const auto& grp = leaksByLine_[lineIdx];
        const QString leakHdr = isExpanded
            ? QString("⚠ LEAK: %1 unfreed alloc%2 (%3B)").arg(grp.count).arg(grp.count == 1 ? "" : "s").arg(grp.bytes)
            : QString("⚠ LEAK: %1 unfreed alloc%2 (%3B) · click gutter")
                  .arg(grp.count)
                  .arg(grp.count == 1 ? "" : "s")
                  .arg(grp.bytes);
        styledLines.push_back({StyledSegment{leakHdr, 0}});
        if (isExpanded) {
            for (const QString& d : grp.details) {
                styledLines.push_back({StyledSegment{"  " + d, 1}});
            }
        }
    }

    if (isExpanded && !lensesStale_ && asmO0_.available) {
        const auto insns = asmForLine(lineIdx + 1);
        constexpr int kMaxInlineInsns = 12;
        const int total = static_cast<int>(insns.size());
        const int showCount = std::min(total, kMaxInlineInsns);
        for (int k = 0; k < showCount; ++k) {
            const AsmInstruction* insn = insns[static_cast<size_t>(k)];
            const QString tag = QString("%1.%2").arg(lineIdx + 1).arg(k + 1);
            const QString compact = compactIntelAsm(QString::fromStdString(insn->text));
            styledLines.push_back({
                StyledSegment{QString("%1  ").arg(tag, -5), 2},
                StyledSegment{compact, 4},
            });
        }
        if (total > kMaxInlineInsns) {
            styledLines.push_back({
                StyledSegment{
                    QString("… +%1 more in ASM [3]").arg(total - kMaxInlineInsns),
                    5,
                },
            });
        }
    }

    if (styledLines.isEmpty()) {
        editor_->clearAnnotations(lineIdx);
    } else {
        applyStyledAnnotation(lineIdx, styledLines);
    }
}

void CodeEditorDock::setHoveredDrawerLine(int lineZero) {
    if (hoveredDrawerLine_ == lineZero) return;
    const int prev = hoveredDrawerLine_;
    hoveredDrawerLine_ = lineZero;
    if (prev >= 0 && prev != pinnedDrawerLine_) {
        refreshLineAnnotation(prev);
    }
    if (hoveredDrawerLine_ >= 0 && hoveredDrawerLine_ != pinnedDrawerLine_) {
        refreshLineAnnotation(hoveredDrawerLine_);
    }
}

void CodeEditorDock::onGutterLineClicked(int lineZero) {
    if (!editor_ || lineZero < 0 || lineZero >= editor_->lines()) return;
    const bool hasLeak = lensSettings_.showInlineLeaksHeat && leaksByLine_.contains(lineZero);
    const bool hasAsm = !lensesStale_ && asmO0_.available && !asmForLine(lineZero + 1).empty();
    if (!hasLeak && !hasAsm) return;

    const int prevPinned = pinnedDrawerLine_;
    if (pinnedDrawerLine_ == lineZero) {
        pinnedDrawerLine_ = -1;
        if (hoveredDrawerLine_ == lineZero) {
            hoveredDrawerLine_ = -1;
        }
    } else {
        pinnedDrawerLine_ = lineZero;
        if (hoveredDrawerLine_ == lineZero) {
            hoveredDrawerLine_ = -1;
        }
    }

    if (prevPinned >= 0 && prevPinned != pinnedDrawerLine_) {
        refreshLineAnnotation(prevPinned);
    }
    if (pinnedDrawerLine_ >= 0) {
        refreshLineAnnotation(pinnedDrawerLine_);
    } else if (prevPinned >= 0) {
        refreshLineAnnotation(prevPinned);
    }
}

void CodeEditorDock::refreshInlineLenses() {
    clearInlineLenses();
    if (!editor_ || lensesStale_ || activeFilePath_.isEmpty()) {
        return;
    }

    const int nLines = editor_->lines();
    if (lensSettings_.showInlineLeaksHeat && hasCostSummary_) {
        int maxChars = 0;
        for (const auto& entry : costSummary_.hotLines) {
            if (!sameCodeFile(entry.file, activeFilePath_)) continue;
            const int lineIdx = entry.line - 1;
            if (lineIdx < 0 || lineIdx >= nLines || entry.executions <= 0) continue;

            const QString lbl = QString("%1× ").arg(entry.executions);
            maxChars = std::max<int>(maxChars, lbl.size());
            const int relStyle = (entry.executions >= 20) ? 2 : ((entry.executions >= 5) ? 1 : 0);
            editor_->setMarginText(lineIdx, lbl, relStyle);
        }

        if (maxChars > 0) {
            editor_->setMarginWidth(1, QString(maxChars + 1, '0'));
        }

        for (const auto& ha : costSummary_.activeLeaks) {
            if (!sameCodeFile(ha.file, activeFilePath_)) continue;
            const int lineIdx = ha.line - 1;
            if (lineIdx < 0 || lineIdx >= nLines) continue;
            auto& g = leaksByLine_[lineIdx];
            g.count += 1;
            g.bytes += ha.size;
            QString shortA = QString::fromStdString(ha.addr);
            if (shortA.size() > 10) shortA = "0x.." + shortA.right(6);
            g.details.push_back(QString("• %1 (%2B) alloc step #%3").arg(shortA).arg(ha.size).arg(ha.allocStep + 1));
        }

        for (auto it = leaksByLine_.cbegin(); it != leaksByLine_.cend(); ++it) {
            refreshLineAnnotation(it.key());
        }
    }
}

void CodeEditorDock::setTraceCostSummary(const CostSummary* summary) {
    if (summary) {
        costSummary_ = *summary;
        hasCostSummary_ = true;
    } else {
        costSummary_ = {};
        hasCostSummary_ = false;
    }
    lensesStale_ = false;
    refreshInlineLenses();
}

void CodeEditorDock::setTraceAsm(const AsmUnit& asmO0) {
    asmO0_ = asmO0;
    setHoveredDrawerLine(-1);
    if (pinnedDrawerLine_ >= 0) {
        refreshLineAnnotation(pinnedDrawerLine_);
    }
}

void CodeEditorDock::setInlineLensSettings(const InlineLensSettings& settings) {
    lensSettings_ = settings;
    if (!lensSettings_.showAsmLineHover) {
        setHoveredDrawerLine(-1);
    }
    refreshInlineLenses();
}

void CodeEditorDock::loadTargetFiles(
    const QString& targetName,
    const QList<QPair<QString, QString>>& filesAndContents
) {
    targetName_ = targetName;
    buffers_.clear();
    tabOrder_.clear();
    lastCompileError_ = nullptr;
    activeFilePath_.clear();
    pinnedDrawerLine_ = -1;
    hoveredDrawerLine_ = -1;

    fileTabBar_->blockSignals(true);
    while (fileTabBar_->count() > 0) fileTabBar_->removeTab(0);

    for (const auto& [absPath, content] : filesAndContents) {
        const QString clean = QFileInfo(absPath).absoluteFilePath();
        buffers_[clean] = TabBuffer{clean, content, false, 0, 0, 0};
        tabOrder_.push_back(clean);
        fileTabBar_->addTab(QFileInfo(clean).fileName());
    }
    fileTabBar_->setVisible(tabOrder_.size() > 1);
    fileTabBar_->blockSignals(false);

    if (!tabOrder_.isEmpty()) {
        switchToFileTab(tabOrder_.first(), true);
    } else {
        editor_->blockSignals(true);
        editor_->clear();
        editor_->setModified(false);
        editor_->blockSignals(false);
    }

    emit dirtyStateChanged(false);
    hideExternalConflictBanner();
}

void CodeEditorDock::flushCurrentTabState() {
    if (activeFilePath_.isEmpty() || !buffers_.contains(activeFilePath_)) return;
    auto& buf = buffers_[activeFilePath_];
    buf.content = editor_->text();
    buf.dirty = editor_->isModified();
    editor_->getCursorPosition(&buf.cursorLine, &buf.cursorIndex);
    buf.firstVisibleLine = editor_->firstVisibleLine();
}

void CodeEditorDock::switchToFileTab(const QString& absPath, bool updateTabBar) {
    const QString clean = QFileInfo(absPath).absoluteFilePath();
    if (!buffers_.contains(clean)) return;
    if (clean == activeFilePath_) return;

    flushCurrentTabState();
    activeFilePath_ = clean;

    const auto& buf = buffers_[clean];
    editor_->blockSignals(true);
    editor_->setText(buf.content);
    editor_->setModified(buf.dirty);
    editor_->setCursorPosition(buf.cursorLine, buf.cursorIndex);
    editor_->setFirstVisibleLine(buf.firstVisibleLine);
    editor_->blockSignals(false);
    updateMarginWidth();

    if (updateTabBar) {
        const int idx = tabOrder_.indexOf(clean);
        if (idx >= 0) {
            fileTabBar_->blockSignals(true);
            fileTabBar_->setCurrentIndex(idx);
            fileTabBar_->blockSignals(false);
        }
    }

    // Reapply error markers for the newly shown file
    editor_->markerDeleteAll(markerError_);
    if (lastCompileError_) {
        for (const auto& d : lastCompileError_->errors) {
            const QString dClean = QFileInfo(QString::fromStdString(d.file)).absoluteFilePath();
            if ((dClean == clean || d.file.empty()) && d.line > 0 && d.line <= editor_->lines()) {
                editor_->markerAdd(d.line - 1, markerError_);
            }
        }
    }

    if (findBar_) findBar_->refreshIfVisible();
    refreshInlineLenses();
}

void CodeEditorDock::refreshTabTitles() {
    for (int i = 0; i < tabOrder_.size(); ++i) {
        const QString& p = tabOrder_[i];
        QString name = QFileInfo(p).fileName();
        if (buffers_.value(p).dirty) name = "● " + name;
        fileTabBar_->setTabText(i, name);
    }
}

QMap<QString, QString> CodeEditorDock::allFileContents() const {
    QMap<QString, QString> out;
    for (auto it = buffers_.begin(); it != buffers_.end(); ++it) {
        out.insert(it.key(), it.key() == activeFilePath_ ? editor_->text() : it.value().content);
    }
    return out;
}

QString CodeEditorDock::currentText() const {
    return editor_->text();
}

bool CodeEditorDock::isDirty() const {
    for (auto it = buffers_.begin(); it != buffers_.end(); ++it) {
        if (it.key() == activeFilePath_) {
            if (editor_->isModified()) return true;
        } else if (it.value().dirty) {
            return true;
        }
    }
    return false;
}

bool CodeEditorDock::isFileDirty(const QString& absPath) const {
    const QString clean = QFileInfo(absPath).absoluteFilePath();
    if (clean == activeFilePath_) return editor_->isModified();
    return buffers_.value(clean).dirty;
}

void CodeEditorDock::markAllSaved() {
    flushCurrentTabState();
    for (auto& buf : buffers_) {
        buf.dirty = false;
    }
    editor_->blockSignals(true);
    editor_->setModified(false);
    editor_->blockSignals(false);
    refreshTabTitles();
    emit dirtyStateChanged(false);
}

void CodeEditorDock::handleExternalFileChange(const QString& absPath, const QString& diskContent) {
    const QString clean = QFileInfo(absPath).absoluteFilePath();
    if (!buffers_.contains(clean)) return;

    if (isFileDirty(clean)) {
        pendingConflictFile_ = clean;
        pendingDiskContent_ = diskContent;
        conflictLbl_->setText(
            QString("%1 changed on disk while you have unsaved edits.").arg(QFileInfo(clean).fileName())
        );
        conflictBanner_->show();
        return;
    }

    buffers_[clean].content = diskContent;
    buffers_[clean].dirty = false;
    if (clean == activeFilePath_) {
        editor_->blockSignals(true);
        editor_->setText(diskContent);
        editor_->setModified(false);
        editor_->blockSignals(false);
    }
    refreshTabTitles();
}

void CodeEditorDock::hideExternalConflictBanner() {
    pendingConflictFile_.clear();
    pendingDiskContent_.clear();
    conflictBanner_->hide();
}

void CodeEditorDock::setCompileError(const CompileError* err) {
    lastCompileError_ = err;
    editor_->markerDeleteAll(markerError_);
    if (!err) {
        errorBanner_->hide();
        return;
    }

    QStringList lines;
    QString firstErrFile;
    int firstErrLine = -1;
    for (const auto& d : err->errors) {
        const QString dFile = QString::fromStdString(d.file);
        const QString shortF = dFile.isEmpty() ? QString() : QFileInfo(dFile).fileName() + ":";
        lines.push_back(QString("%1Line %2:%3 — %4")
                            .arg(shortF)
                            .arg(d.line)
                            .arg(d.col)
                            .arg(QString::fromStdString(d.message)));
        if (firstErrFile.isEmpty() && !dFile.isEmpty()) {
            firstErrFile = QFileInfo(dFile).absoluteFilePath();
            firstErrLine = d.line;
        }
    }

    if (!firstErrFile.isEmpty() && buffers_.contains(firstErrFile)) {
        switchToFileTab(firstErrFile, true);
    }

    editor_->markerDeleteAll(markerError_);
    for (const auto& d : err->errors) {
        const QString dClean = QFileInfo(QString::fromStdString(d.file)).absoluteFilePath();
        if ((dClean == activeFilePath_ || d.file.empty()) && d.line > 0 && d.line <= editor_->lines()) {
            editor_->markerAdd(d.line - 1, markerError_);
        }
    }
    if (firstErrLine > 0 && firstErrLine <= editor_->lines()) {
        editor_->ensureLineVisible(firstErrLine - 1);
    }

    errorSummaryLbl_->setText(lines.join("\n"));
    errorRawView_->setPlainText(QString::fromStdString(err->raw));
    errorBanner_->show();
}

void CodeEditorDock::setExecutionLocation(const QString& absFile, int lineNumber, bool isCrash) {
    if (!absFile.isEmpty()) {
        const QString clean = QFileInfo(absFile).absoluteFilePath();
        if (buffers_.contains(clean) && clean != activeFilePath_) {
            switchToFileTab(clean, true);
        }
    }

    editor_->markerDeleteAll(markerActive_);
    editor_->markerDeleteAll(markerCrash_);
    if (lineNumber <= 0 || lineNumber > editor_->lines()) return;

    const int lineIdx = lineNumber - 1;
    editor_->markerAdd(lineIdx, isCrash ? markerCrash_ : markerActive_);
    editor_->ensureLineVisible(lineIdx);
}

void CodeEditorDock::focusSourceLocation(const QString& absFile, int lineNumber) {
    if (!absFile.isEmpty()) {
        const QString clean = QFileInfo(absFile).absoluteFilePath();
        if (buffers_.contains(clean) && clean != activeFilePath_) {
            switchToFileTab(clean, true);
        }
    }
    if (lineNumber > 0 && lineNumber <= editor_->lines()) {
        const int lineIdx = lineNumber - 1;
        editor_->setCursorPosition(lineIdx, 0);
        editor_->ensureLineVisible(lineIdx);
        editor_->setFocus();
    }
}

void CodeEditorDock::openFindBar(bool withReplace) {
    if (findBar_) findBar_->open(withReplace);
}

void CodeEditorDock::closeFindBar() {
    if (findBar_) findBar_->closeBar();
}

bool CodeEditorDock::isFindBarOpen() const {
    return findBar_ && findBar_->isVisible();
}

void CodeEditorDock::focusEditor() {
    if (editor_) editor_->setFocus(Qt::OtherFocusReason);
}

} // namespace cviz
