#include "ui/CodeEditorDock.hpp"
#include "core/AsmParser.hpp"
#include "ui/AsmFormatHelper.hpp"
#include "ui/IconFactory.hpp"
#include "ui/ThemeColor.hpp"

#include <QDir>
#include <QFileInfo>
#include <QFont>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QMenu>
#include <QShortcut>
#include <QStyle>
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

bool isSourceExtLower(const QString& ext) {
    return ext == QLatin1String("c") || ext == QLatin1String("cpp") ||
           ext == QLatin1String("cc") || ext == QLatin1String("cxx");
}

bool isHeaderExtLower(const QString& ext) {
    return ext == QLatin1String("h") || ext == QLatin1String("hpp");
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

    // Multi-file project tab bar + compact '+' button + inline rename/add editor
    tabBarRow_ = new QWidget(container);
    tabBarRow_->setObjectName("ProjectTabBarRow");
    auto* tabRowLay = new QHBoxLayout(tabBarRow_);
    tabRowLay->setContentsMargins(0, 0, 4, 0);
    tabRowLay->setSpacing(2);

    fileTabBar_ = new QTabBar(tabBarRow_);
    fileTabBar_->setObjectName("ProjectFileTabBar");
    fileTabBar_->setExpanding(false);
    fileTabBar_->setDrawBase(false);
    fileTabBar_->setMovable(true);
    fileTabBar_->setUsesScrollButtons(true);
    fileTabBar_->setElideMode(Qt::ElideNone);
    fileTabBar_->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    fileTabBar_->setContextMenuPolicy(Qt::CustomContextMenu);
    tabRowLay->addWidget(fileTabBar_, 0);

    btnAddProjectFile_ = new QPushButton(tabBarRow_);
    btnAddProjectFile_->setObjectName("ProjectAddFileBtn");
    btnAddProjectFile_->setFixedSize(22, 22);
    btnAddProjectFile_->setIconSize(QSize(13, 13));
    btnAddProjectFile_->setCursor(Qt::PointingHandCursor);
    btnAddProjectFile_->setToolTip("New file in project");
    btnAddProjectFile_->setFlat(true);
    tabRowLay->addWidget(btnAddProjectFile_, 0, Qt::AlignVCenter);
    tabRowLay->addStretch(1);

    tabInlineEdit_ = new InlineNameEditor(tabBarRow_);
    tabBarRow_->hide();
    rootLay_->addWidget(tabBarRow_);

    // Inline delete confirmation banner (replaces modal QMessageBox popups)
    deleteBanner_ = new QFrame(container);
    deleteBanner_->setObjectName("BannerDeleteConfirm");
    auto* delLay = new QHBoxLayout(deleteBanner_);
    delLay->setContentsMargins(10, 6, 10, 6);
    delLay->setSpacing(8);
    deleteBannerLbl_ = new QLabel(deleteBanner_);
    btnConfirmDelete_ = new QPushButton("Delete", deleteBanner_);
    btnConfirmDelete_->setObjectName("DangerInlineButton");
    btnConfirmDelete_->setCursor(Qt::PointingHandCursor);
    btnCancelDelete_ = new QPushButton("Cancel", deleteBanner_);
    btnCancelDelete_->setCursor(Qt::PointingHandCursor);
    delLay->addWidget(deleteBannerLbl_, 1);
    delLay->addWidget(btnConfirmDelete_);
    delLay->addWidget(btnCancelDelete_);
    deleteBanner_->hide();
    rootLay_->addWidget(deleteBanner_);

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

    lexer_ = new TreeSitterCppLexer(editor_);
    editor_->setLexer(lexer_);
    // Dedicated style offsets outside lexer's 0..17 range, configured after setLexer()
    editor_->SendScintilla(QsciScintillaBase::SCI_MARGINSETSTYLEOFFSET, 140UL);
    editor_->SendScintilla(QsciScintillaBase::SCI_ANNOTATIONSETSTYLEOFFSET, 160UL);
    editor_->setAnnotationDisplay(QsciScintilla::AnnotationStandard);
    setupAutocomplete();

    // Inline Find / Replace bar (Ctrl+F / Ctrl+Shift+H)
    findBar_ = new FindReplaceBar(editor_, container);
    rootLay_->addWidget(findBar_);

    rootLay_->addWidget(editor_, 1);

    connect(fileTabBar_, &QTabBar::currentChanged, this, [this](int idx) {
        if (rebuildingTabs_ || idx < 0 || idx >= tabSlots_.size()) return;
        switchToFileTab(tabSlots_[idx].activePath(), false);
    });
    connect(fileTabBar_, &QTabBar::tabMoved, this, &CodeEditorDock::onTabMoved);
    connect(fileTabBar_, &QTabBar::tabBarDoubleClicked, this, [this](int idx) {
        if (!isProjectFolder_ || idx < 0 || idx >= tabSlots_.size()) return;
        beginInlineRenameProjectFile(tabSlots_[idx].activePath());
    });
    connect(fileTabBar_, &QWidget::customContextMenuRequested, this, &CodeEditorDock::onTabContextMenu);
    connect(btnAddProjectFile_, &QPushButton::clicked, this, &CodeEditorDock::beginInlineAddProjectFile);

    connect(tabInlineEdit_, &InlineNameEditor::committed, this, [this](const QString& newText) {
        const TabInlineMode mode = tabInlineMode_;
        const QString oldPath = tabInlineOldPath_;
        tabInlineMode_ = TabInlineMode::None;
        tabInlineOldPath_.clear();
        if (mode == TabInlineMode::RenameTab && !oldPath.isEmpty()) {
            emit projectFileRenameCommitted(oldPath, newText);
        } else if (mode == TabInlineMode::AddFile) {
            emit projectFileAddCommitted(newText);
        }
    });
    connect(tabInlineEdit_, &InlineNameEditor::cancelled, this, [this]() {
        tabInlineMode_ = TabInlineMode::None;
        tabInlineOldPath_.clear();
    });

    connect(btnConfirmDelete_, &QPushButton::clicked, this, [this]() {
        auto fn = std::move(pendingDeleteAction_);
        hideInlineDeleteConfirm();
        if (fn) fn();
    });
    connect(btnCancelDelete_, &QPushButton::clicked, this, &CodeEditorDock::hideInlineDeleteConfirm);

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
                if (lexer_) {
                    lexer_->setLanguageForFile(pendingConflictFile_, allFiles_, pendingDiskContent_);
                }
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
    auto* scSwapHdr = new QShortcut(QKeySequence("Alt+O"), container, nullptr, nullptr, Qt::WidgetWithChildrenShortcut);
    connect(scSwapHdr, &QShortcut::activated, this, &CodeEditorDock::toggleHeaderSource);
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

    lexer_->applyTheme(theme, codeFont);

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
    if (tabInlineEdit_) tabInlineEdit_->applyTheme(theme);
    if (btnAddProjectFile_) {
        btnAddProjectFile_->setIcon(makeUiIcon(UiIcon::Plus, themeColor(theme, "text1"), 13));
    }
    styleDeleteBanner();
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
    const QList<QPair<QString, QString>>& filesAndContents,
    bool isProjectFolder,
    const QStringList& preferredSlotOrder
) {
    cancelInlineActions();
    targetName_ = targetName;
    isProjectFolder_ = isProjectFolder;
    buffers_.clear();
    allFiles_.clear();
    tabSlots_.clear();
    preferredSlotOrder_ = preferredSlotOrder;
    lastCompileError_ = nullptr;
    activeFilePath_.clear();
    pinnedDrawerLine_ = -1;
    hoveredDrawerLine_ = -1;

    for (const auto& [absPath, content] : filesAndContents) {
        const QString clean = QFileInfo(absPath).absoluteFilePath();
        buffers_[clean] = TabBuffer{clean, content, false, 0, 0, 0};
        allFiles_.push_back(clean);
    }

    rebuildTabSlots();
    updateTabBarVisibility();

    if (!tabSlots_.isEmpty()) {
        switchToFileTab(tabSlots_.first().activePath(), true);
    } else {
        editor_->blockSignals(true);
        editor_->clear();
        editor_->setModified(false);
        editor_->blockSignals(false);
    }

    emit dirtyStateChanged(false);
    hideExternalConflictBanner();
}

void CodeEditorDock::updateTabBarVisibility() {
    const bool showRow = isProjectFolder_ || tabSlots_.size() > 1;
    tabBarRow_->setVisible(showRow);
    btnAddProjectFile_->setVisible(isProjectFolder_);
}

QStringList CodeEditorDock::slotOrderKeys() const {
    QStringList keys;
    keys.reserve(tabSlots_.size());
    for (const auto& s : tabSlots_) {
        keys.push_back(s.key);
    }
    return keys;
}

int CodeEditorDock::slotIndexForFile(const QString& absPath) const {
    const QString clean = QFileInfo(absPath).absoluteFilePath();
    for (int i = 0; i < tabSlots_.size(); ++i) {
        if (tabSlots_[i].sourcePath == clean || tabSlots_[i].headerPath == clean) {
            return i;
        }
    }
    return -1;
}

bool CodeEditorDock::toggleHeaderSource() {
    const int idx = slotIndexForFile(activeFilePath_);
    if (idx < 0 || !tabSlots_[idx].isPaired()) return false;
    const QString partner = tabSlots_[idx].partnerPath();
    if (partner.isEmpty()) return false;
    switchToFileTab(partner, true);
    return true;
}

void CodeEditorDock::rebuildTabSlots() {
    // Remember each slot's currently viewed half across rebuilds
    QMap<QString, bool> prevShowingHeader;
    for (const auto& s : tabSlots_) {
        prevShowingHeader.insert(s.key, s.showingHeader);
    }

    QVector<TabSlot> built;
    for (const QString& absPath : allFiles_) {
        const QFileInfo fi(absPath);
        const QString ext = fi.suffix().toLower();
        const QString stemKey = fi.completeBaseName().toLower();
        const QString fileKey = fi.fileName().toLower();

        if (isSourceExtLower(ext)) {
            int pairIdx = -1;
            for (int i = 0; i < built.size(); ++i) {
                if (built[i].key == stemKey && built[i].sourcePath.isEmpty()) {
                    pairIdx = i;
                    break;
                }
            }
            if (pairIdx >= 0) {
                built[pairIdx].sourcePath = absPath;
                if (!prevShowingHeader.contains(stemKey)) {
                    built[pairIdx].showingHeader = false;
                }
            } else {
                const bool stemTaken = std::any_of(built.begin(), built.end(), [&](const TabSlot& s) {
                    return s.key == stemKey;
                });
                TabSlot slot;
                slot.key = stemTaken ? fileKey : stemKey;
                slot.sourcePath = absPath;
                slot.showingHeader = false;
                built.push_back(std::move(slot));
            }
        } else if (isHeaderExtLower(ext)) {
            int pairIdx = -1;
            for (int i = 0; i < built.size(); ++i) {
                if (built[i].key == stemKey && built[i].headerPath.isEmpty()) {
                    pairIdx = i;
                    break;
                }
            }
            if (pairIdx >= 0) {
                built[pairIdx].headerPath = absPath;
            } else {
                const bool stemTaken = std::any_of(built.begin(), built.end(), [&](const TabSlot& s) {
                    return s.key == stemKey;
                });
                TabSlot slot;
                slot.key = stemTaken ? fileKey : stemKey;
                slot.headerPath = absPath;
                slot.showingHeader = true;
                built.push_back(std::move(slot));
            }
        } else {
            TabSlot slot;
            slot.key = fileKey;
            slot.sourcePath = absPath;
            built.push_back(std::move(slot));
        }
    }

    // Apply preferred/saved slot ordering (keep unknown new slots after saved ones; default main first)
    QVector<TabSlot> ordered;
    ordered.reserve(built.size());
    if (!preferredSlotOrder_.isEmpty()) {
        for (const QString& prefKey : preferredSlotOrder_) {
            for (int i = 0; i < built.size(); ++i) {
                if (built[i].key == prefKey) {
                    ordered.push_back(built.takeAt(i));
                    break;
                }
            }
        }
    } else {
        for (int i = 0; i < built.size(); ++i) {
            if (built[i].key == QLatin1String("main")) {
                ordered.push_back(built.takeAt(i));
                break;
            }
        }
    }
    for (auto& rem : built) {
        ordered.push_back(std::move(rem));
    }

    // Restore showingHeader state and ensure activeFilePath_'s half is visible
    for (auto& slot : ordered) {
        if (slot.isPaired()) {
            if (prevShowingHeader.contains(slot.key)) {
                slot.showingHeader = prevShowingHeader.value(slot.key);
            }
        } else {
            slot.showingHeader = !slot.headerPath.isEmpty() && slot.sourcePath.isEmpty();
        }
        if (!activeFilePath_.isEmpty()) {
            if (slot.headerPath == activeFilePath_) slot.showingHeader = true;
            else if (slot.sourcePath == activeFilePath_) slot.showingHeader = false;
        }
    }

    tabSlots_ = std::move(ordered);
    rebuildTabBarFromSlots();
}

void CodeEditorDock::rebuildTabBarFromSlots() {
    rebuildingTabs_ = true;
    fileTabBar_->blockSignals(true);
    while (fileTabBar_->count() > 0) {
        fileTabBar_->removeTab(0);
    }

    for (int i = 0; i < tabSlots_.size(); ++i) {
        fileTabBar_->addTab(QString());
        if (tabSlots_[i].isPaired()) {
            auto* pill = new QPushButton(fileTabBar_);
            pill->setObjectName(QStringLiteral("TabPairPill"));
            pill->setCursor(Qt::PointingHandCursor);
            pill->setFocusPolicy(Qt::NoFocus);
            pill->setFixedHeight(17);
            // Resolve slot dynamically by widget identity so drag-reordering never stales captured indices.
            connect(pill, &QPushButton::clicked, this, [this, pill]() {
                for (int k = 0; k < fileTabBar_->count() && k < tabSlots_.size(); ++k) {
                    if (fileTabBar_->tabButton(k, QTabBar::RightSide) == pill) {
                        const QString partner = tabSlots_[k].partnerPath();
                        if (!partner.isEmpty()) {
                            switchToFileTab(partner, true);
                        }
                        break;
                    }
                }
            });
            fileTabBar_->setTabButton(i, QTabBar::RightSide, pill);
        }
    }

    refreshTabTitles();

    const int activeIdx = slotIndexForFile(activeFilePath_);
    if (activeIdx >= 0) {
        fileTabBar_->setCurrentIndex(activeIdx);
    }
    fileTabBar_->blockSignals(false);
    rebuildingTabs_ = false;
}

void CodeEditorDock::onTabMoved(int from, int to) {
    if (rebuildingTabs_) return;
    if (from < 0 || to < 0 || from >= tabSlots_.size() || to >= tabSlots_.size() || from == to) return;
    tabSlots_.move(from, to);
    preferredSlotOrder_ = slotOrderKeys();
    emit projectTabOrderChanged(preferredSlotOrder_);
}

void CodeEditorDock::styleDeleteBanner() {
    if (!deleteBanner_) return;
    const QColor red = themeColor(theme_, "red", QColor("#ef4444"));
    const QColor bg = blendColor(themeColor(theme_, "bg1", QColor("#111827")), red, 0.14);
    const QColor text0 = themeColor(theme_, "text0", QColor("#f1f5f9"));
    const QColor dangerFg = contrastForeground(red);
    deleteBanner_->setStyleSheet(QStringLiteral(
        "QFrame#BannerDeleteConfirm { background-color: %1; border-bottom: 1px solid %2; }"
        "QFrame#BannerDeleteConfirm QLabel { color: %3; font-size: 12px; }"
        "QPushButton#DangerInlineButton { background-color: %2; color: %4; border: none; "
        "border-radius: 4px; padding: 3px 10px; font-weight: 600; }"
        "QPushButton#DangerInlineButton:hover { background-color: %5; }"
    ).arg(bg.name(), red.name(), text0.name(), dangerFg.name(), red.lighter(112).name()));
}

void CodeEditorDock::setProjectFileValidators(
    std::function<QString(const QString& oldPath, const QString& newName)> renameValidator,
    std::function<QString(const QString& newName)> addValidator,
    std::function<bool(const QString& filePath)> canDeleteFile
) {
    renameValidator_ = std::move(renameValidator);
    addValidator_ = std::move(addValidator);
    canDeleteFile_ = std::move(canDeleteFile);
}

void CodeEditorDock::beginInlineRenameProjectFile(const QString& absPath) {
    if (!isProjectFolder_ || !tabInlineEdit_) return;
    const QString clean = QFileInfo(absPath).absoluteFilePath();
    const int idx = slotIndexForFile(clean);
    if (idx < 0) return;

    hideInlineDeleteConfirm();
    tabInlineMode_ = TabInlineMode::RenameTab;
    tabInlineOldPath_ = clean;

    const QRect tabR = fileTabBar_->tabRect(idx);
    const QPoint topLeft = fileTabBar_->mapTo(tabBarRow_, tabR.topLeft());
    const int availW = std::max(80, tabBarRow_->width() - 4);
    const int w = std::min(availW, std::max(tabR.width() + 28, 136));
    const int h = std::max(22, std::min(tabR.height() - 2, tabBarRow_->height() - 2));
    const int x = std::clamp(topLeft.x(), 2, std::max(2, tabBarRow_->width() - w - 2));
    const int y = std::max(1, (tabBarRow_->height() - h) / 2);
    tabInlineEdit_->setGeometry(x, y, w, h);

    auto validator = [this, clean](const QString& candidate) -> QString {
        if (renameValidator_) return renameValidator_(clean, candidate);
        return candidate.isEmpty() ? QStringLiteral("Name cannot be empty") : QString();
    };
    tabInlineEdit_->beginEdit(QFileInfo(clean).fileName(), true, validator, {}, true);
}

void CodeEditorDock::beginInlineAddProjectFile() {
    if (!isProjectFolder_ || !tabInlineEdit_) return;
    hideInlineDeleteConfirm();
    tabInlineMode_ = TabInlineMode::AddFile;
    tabInlineOldPath_.clear();

    int x = 4;
    if (fileTabBar_->count() > 0) {
        const QRect lastR = fileTabBar_->tabRect(fileTabBar_->count() - 1);
        x = fileTabBar_->mapTo(tabBarRow_, lastR.topRight()).x() + 4;
    }
    const int availW = std::max(90, tabBarRow_->width() - 4);
    const int w = std::min(availW, 152);
    const int h = std::max(22, tabBarRow_->height() - 4);
    x = std::clamp(x, 2, std::max(2, tabBarRow_->width() - w - 2));
    const int y = std::max(1, (tabBarRow_->height() - h) / 2);
    tabInlineEdit_->setGeometry(x, y, w, h);

    auto validator = [this](const QString& candidate) -> QString {
        if (addValidator_) return addValidator_(candidate);
        return candidate.isEmpty() ? QStringLiteral("Include extension (.c, .cpp, .h, .hpp)") : QString();
    };
    tabInlineEdit_->beginEdit(QString(), false, validator, QStringLiteral("new_file.h"), false);
}

void CodeEditorDock::showInlineDeleteConfirm(const QString& promptText, std::function<void()> onConfirm) {
    if (tabInlineEdit_ && tabInlineEdit_->isEditing()) {
        tabInlineEdit_->cancelEdit();
    }
    pendingDeleteAction_ = std::move(onConfirm);
    deleteBannerLbl_->setText(promptText);
    styleDeleteBanner();
    deleteBanner_->show();
}

void CodeEditorDock::hideInlineDeleteConfirm() {
    pendingDeleteAction_ = nullptr;
    if (deleteBanner_) deleteBanner_->hide();
}

bool CodeEditorDock::cancelInlineActions() {
    bool did = false;
    if (tabInlineEdit_ && tabInlineEdit_->isEditing()) {
        tabInlineEdit_->cancelEdit();
        did = true;
    }
    if (deleteBanner_ && deleteBanner_->isVisible()) {
        hideInlineDeleteConfirm();
        did = true;
    }
    return did;
}

void CodeEditorDock::onTabContextMenu(const QPoint& pos) {
    if (!isProjectFolder_) return;
    const int idx = fileTabBar_->tabAt(pos);
    QMenu menu(this);
    if (idx >= 0 && idx < tabSlots_.size()) {
        const TabSlot& slot = tabSlots_[idx];
        const QString activePath = slot.activePath();
        const QString activeName = QFileInfo(activePath).fileName();

        if (slot.isPaired()) {
            const QString partnerPath = slot.partnerPath();
            const QString partnerName = QFileInfo(partnerPath).fileName();
            auto* actSwitch = menu.addAction(QStringLiteral("Switch to %1  (Alt+O)").arg(partnerName));
            connect(actSwitch, &QAction::triggered, this, [this, partnerPath]() {
                switchToFileTab(partnerPath, true);
            });
            menu.addSeparator();

            auto* actRenameCur = menu.addAction(QStringLiteral("Rename %1").arg(activeName));
            connect(actRenameCur, &QAction::triggered, this, [this, activePath]() {
                beginInlineRenameProjectFile(activePath);
            });
            auto* actRenamePartner = menu.addAction(QStringLiteral("Rename %1").arg(partnerName));
            connect(actRenamePartner, &QAction::triggered, this, [this, partnerPath]() {
                beginInlineRenameProjectFile(partnerPath);
            });

            const bool canDelActive = !canDeleteFile_ || canDeleteFile_(activePath);
            auto* actDelCur = menu.addAction(QStringLiteral("Delete %1").arg(activeName));
            actDelCur->setEnabled(canDelActive);
            connect(actDelCur, &QAction::triggered, this, [this, activePath, activeName]() {
                showInlineDeleteConfirm(
                    QStringLiteral("Delete %1 permanently?").arg(activeName),
                    [this, activePath]() { emit projectFileDeleteConfirmed(activePath); }
                );
            });

            const bool canDelPartner = !canDeleteFile_ || canDeleteFile_(partnerPath);
            auto* actDelPartner = menu.addAction(QStringLiteral("Delete %1").arg(partnerName));
            actDelPartner->setEnabled(canDelPartner);
            connect(actDelPartner, &QAction::triggered, this, [this, partnerPath, partnerName]() {
                showInlineDeleteConfirm(
                    QStringLiteral("Delete %1 permanently?").arg(partnerName),
                    [this, partnerPath]() { emit projectFileDeleteConfirmed(partnerPath); }
                );
            });
        } else {
            auto* actRename = menu.addAction(QStringLiteral("Rename %1").arg(activeName));
            connect(actRename, &QAction::triggered, this, [this, activePath]() {
                beginInlineRenameProjectFile(activePath);
            });

            const bool deletable = !canDeleteFile_ || canDeleteFile_(activePath);
            auto* actDelete = menu.addAction(QStringLiteral("Delete %1").arg(activeName));
            actDelete->setEnabled(deletable);
            if (!deletable) {
                actDelete->setToolTip(QStringLiteral("Project needs at least one .c/.cpp file"));
            }
            connect(actDelete, &QAction::triggered, this, [this, activePath, activeName]() {
                showInlineDeleteConfirm(
                    QStringLiteral("Delete %1 permanently?").arg(activeName),
                    [this, activePath]() { emit projectFileDeleteConfirmed(activePath); }
                );
            });
        }
        menu.addSeparator();
    }

    auto* actAdd = menu.addAction(QStringLiteral("New File in Project"));
    connect(actAdd, &QAction::triggered, this, &CodeEditorDock::beginInlineAddProjectFile);
    menu.exec(fileTabBar_->mapToGlobal(pos));
}

void CodeEditorDock::applyTargetRenamed(
    const QString& oldTargetPath,
    const QString& newTargetPath,
    const QString& newDisplayTitle
) {
    targetName_ = newDisplayTitle;
    const QString cleanOld = QDir::cleanPath(QFileInfo(oldTargetPath).absoluteFilePath());
    const QString cleanNew = QDir::cleanPath(QFileInfo(newTargetPath).absoluteFilePath());
    if (cleanOld == cleanNew) return;

    auto remapPath = [&](const QString& p) -> QString {
        const QString cp = QDir::cleanPath(QFileInfo(p).absoluteFilePath());
        if (!isProjectFolder_) {
            return (cp == cleanOld) ? cleanNew : cp;
        }
        const QString prefix = cleanOld + QLatin1Char('/');
        if (cp.startsWith(prefix)) {
            return QDir::cleanPath(cleanNew + QLatin1Char('/') + cp.mid(prefix.size()));
        }
        return cp;
    };

    QMap<QString, TabBuffer> nextBuffers;
    for (auto it = buffers_.begin(); it != buffers_.end(); ++it) {
        TabBuffer buf = it.value();
        const QString mapped = remapPath(it.key());
        buf.filePath = mapped;
        nextBuffers.insert(mapped, std::move(buf));
    }
    buffers_ = std::move(nextBuffers);

    for (QString& p : allFiles_) {
        p = remapPath(p);
    }
    for (auto& slot : tabSlots_) {
        if (!slot.sourcePath.isEmpty()) slot.sourcePath = remapPath(slot.sourcePath);
        if (!slot.headerPath.isEmpty()) slot.headerPath = remapPath(slot.headerPath);
    }
    if (!activeFilePath_.isEmpty()) {
        activeFilePath_ = remapPath(activeFilePath_);
    }
    if (!pendingConflictFile_.isEmpty()) {
        pendingConflictFile_ = remapPath(pendingConflictFile_);
    }

    refreshTabTitles();
    if (lexer_ && !activeFilePath_.isEmpty()) {
        lexer_->setLanguageForFile(activeFilePath_, allFiles_, editor_->text());
    }
}

void CodeEditorDock::applyProjectFileRenamed(
    const QString& oldPath,
    const QString& newPath,
    const QList<QPair<QString, QString>>& updatedSiblingsContent
) {
    const QString cleanOld = QFileInfo(oldPath).absoluteFilePath();
    const QString cleanNew = QFileInfo(newPath).absoluteFilePath();
    const int fileIdx = allFiles_.indexOf(cleanOld);
    if (fileIdx < 0 || !buffers_.contains(cleanOld)) return;

    const int oldSlotIdx = slotIndexForFile(cleanOld);
    const QString oldSlotKey = (oldSlotIdx >= 0) ? tabSlots_[oldSlotIdx].key : QString();
    const QString newStemKey = QFileInfo(cleanNew).completeBaseName().toLower();
    preferredSlotOrder_ = slotOrderKeys();
    if (!oldSlotKey.isEmpty() && newStemKey != oldSlotKey && !preferredSlotOrder_.contains(newStemKey)) {
        const int pos = preferredSlotOrder_.indexOf(oldSlotKey);
        if (pos >= 0) {
            preferredSlotOrder_.insert(pos + 1, newStemKey);
        }
    }

    TabBuffer moved = buffers_.take(cleanOld);
    moved.filePath = cleanNew;
    buffers_.insert(cleanNew, std::move(moved));
    allFiles_[fileIdx] = cleanNew;
    if (activeFilePath_ == cleanOld) {
        activeFilePath_ = cleanNew;
    }

    for (const auto& [sibRaw, sibContent] : updatedSiblingsContent) {
        const QString cleanSib = QFileInfo(sibRaw).absoluteFilePath();
        if (!buffers_.contains(cleanSib)) continue;
        buffers_[cleanSib].content = sibContent;
        buffers_[cleanSib].dirty = false;
        if (cleanSib == activeFilePath_) {
            int line = 0, col = 0;
            editor_->getCursorPosition(&line, &col);
            const int firstVis = editor_->firstVisibleLine();
            editor_->blockSignals(true);
            editor_->setText(sibContent);
            editor_->setModified(false);
            editor_->setCursorPosition(std::min(line, std::max(0, editor_->lines() - 1)), col);
            editor_->setFirstVisibleLine(firstVis);
            editor_->blockSignals(false);
        }
    }

    rebuildTabSlots();
    updateTabBarVisibility();
    preferredSlotOrder_ = slotOrderKeys();
    if (lexer_ && !activeFilePath_.isEmpty()) {
        lexer_->setLanguageForFile(activeFilePath_, allFiles_, editor_->text());
    }
    emit projectTabOrderChanged(preferredSlotOrder_);
    emit dirtyStateChanged(isDirty());
}

void CodeEditorDock::applyProjectFileAdded(const QString& newPath, const QString& content) {
    const QString clean = QFileInfo(newPath).absoluteFilePath();
    if (buffers_.contains(clean)) {
        switchToFileTab(clean, true);
        return;
    }
    flushCurrentTabState();
    preferredSlotOrder_ = slotOrderKeys();
    buffers_[clean] = TabBuffer{clean, content, false, 0, 0, 0};
    allFiles_.push_back(clean);
    rebuildTabSlots();
    updateTabBarVisibility();
    switchToFileTab(clean, true);

    // Place cursor at end of initial starter snippet (e.g. after `#pragma once\n\n`)
    const int lastLine = std::max(0, editor_->lines() - 1);
    editor_->setCursorPosition(lastLine, editor_->lineLength(lastLine));
    editor_->setFocus(Qt::OtherFocusReason);
}

void CodeEditorDock::applyProjectFileRemoved(const QString& oldPath) {
    const QString clean = QFileInfo(oldPath).absoluteFilePath();
    const int fileIdx = allFiles_.indexOf(clean);
    if (fileIdx < 0) return;

    const int oldSlotIdx = slotIndexForFile(clean);
    QString fallbackPath;
    if (oldSlotIdx >= 0) {
        const TabSlot& s = tabSlots_[oldSlotIdx];
        if (s.sourcePath == clean && !s.headerPath.isEmpty()) fallbackPath = s.headerPath;
        else if (s.headerPath == clean && !s.sourcePath.isEmpty()) fallbackPath = s.sourcePath;
    }

    const bool wasActive = (clean == activeFilePath_);
    preferredSlotOrder_ = slotOrderKeys();
    buffers_.remove(clean);
    allFiles_.removeAt(fileIdx);

    if (wasActive) {
        activeFilePath_.clear();
    }
    rebuildTabSlots();
    updateTabBarVisibility();

    if (wasActive) {
        if (!fallbackPath.isEmpty() && buffers_.contains(fallbackPath)) {
            switchToFileTab(fallbackPath, true);
        } else if (!tabSlots_.isEmpty()) {
            const int nextIdx = std::clamp(oldSlotIdx, 0, static_cast<int>(tabSlots_.size()) - 1);
            switchToFileTab(tabSlots_[nextIdx].activePath(), true);
        } else {
            editor_->blockSignals(true);
            editor_->clear();
            editor_->setModified(false);
            editor_->blockSignals(false);
        }
    }
    preferredSlotOrder_ = slotOrderKeys();
    emit projectTabOrderChanged(preferredSlotOrder_);
    emit dirtyStateChanged(isDirty());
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
    if (lexer_) {
        lexer_->setLanguageForFile(clean, allFiles_, buf.content);
    }
    updateMarginWidth();

    const int slotIdx = slotIndexForFile(clean);
    if (slotIdx >= 0) {
        tabSlots_[slotIdx].showingHeader = (tabSlots_[slotIdx].headerPath == clean);
        if (updateTabBar) {
            fileTabBar_->blockSignals(true);
            fileTabBar_->setCurrentIndex(slotIdx);
            fileTabBar_->blockSignals(false);
        }
        refreshTabTitles();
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
    for (int i = 0; i < tabSlots_.size() && i < fileTabBar_->count(); ++i) {
        const TabSlot& slot = tabSlots_[i];
        const QString curPath = slot.activePath();
        QString name = QFileInfo(curPath).fileName();
        if (buffers_.value(curPath).dirty) name = QStringLiteral("● ") + name;
        fileTabBar_->setTabText(i, name);

        if (auto* pill = qobject_cast<QPushButton*>(fileTabBar_->tabButton(i, QTabBar::RightSide))) {
            const QString partner = slot.partnerPath();
            if (!partner.isEmpty()) {
                const QString ext = QStringLiteral(".") + QFileInfo(partner).suffix();
                const bool pDirty = buffers_.value(partner).dirty;
                pill->setText(pDirty ? (QStringLiteral("●") + ext) : ext);
                pill->setToolTip(QStringLiteral("Switch to %1 (Alt+O)").arg(QFileInfo(partner).fileName()));
                if (pill->property("partnerDirty").toBool() != pDirty) {
                    pill->setProperty("partnerDirty", pDirty);
                    pill->style()->unpolish(pill);
                    pill->style()->polish(pill);
                }
            }
        }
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
        if (lexer_) {
            lexer_->setLanguageForFile(clean, allFiles_, diskContent);
        }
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
