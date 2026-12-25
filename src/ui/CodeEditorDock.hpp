#pragma once

#include "backend/ThemeManager.hpp"
#include "core/CostAnalyzer.hpp"
#include "core/TraceModel.hpp"
#include "ui/AppSettingsStore.hpp"
#include "ui/CxxCodeEditor.hpp"
#include "ui/FindReplaceBar.hpp"
#include "ui/InlineNameEditor.hpp"
#include "ui/TreeSitterCppLexer.hpp"

#include <QFrame>
#include <QLabel>
#include <QMap>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTabBar>
#include <QVBoxLayout>
#include <QWidget>
#include <Qsci/qsciapis.h>
#include <functional>

namespace cviz {

class CodeEditorDock final : public QWidget {
    Q_OBJECT
public:
    explicit CodeEditorDock(QWidget* parent = nullptr);

    void triggerSaveAndRun();
    void applyTheme(const Theme& theme);

    // Load either a single file or a multi-file project list (path -> content)
    void loadTargetFiles(
        const QString& targetName,
        const QList<QPair<QString, QString>>& filesAndContents,
        bool isProjectFolder = false,
        const QStringList& preferredSlotOrder = {}
    );

    // Incremental state-preserving updates for inline workspace/project file management
    void applyTargetRenamed(
        const QString& oldTargetPath,
        const QString& newTargetPath,
        const QString& newDisplayTitle
    );
    void applyProjectFileRenamed(
        const QString& oldPath,
        const QString& newPath,
        const QList<QPair<QString, QString>>& updatedSiblingsContent
    );
    void applyProjectFileAdded(const QString& newPath, const QString& content);
    void applyProjectFileRemoved(const QString& oldPath);

    bool toggleHeaderSource();
    int visualTabCount() const { return static_cast<int>(tabSlots_.size()); }
    QStringList slotOrderKeys() const;
    QTabBar* fileTabBar() const { return fileTabBar_; }

    void setProjectFileValidators(
        std::function<QString(const QString& oldPath, const QString& newName)> renameValidator,
        std::function<QString(const QString& newName)> addValidator,
        std::function<bool(const QString& filePath)> canDeleteFile
    );
    void beginInlineAddProjectFile();
    void beginInlineRenameProjectFile(const QString& absPath);
    void showInlineDeleteConfirm(const QString& promptText, std::function<void()> onConfirm);
    void hideInlineDeleteConfirm();
    bool cancelInlineActions();

    QMap<QString, QString> allFileContents() const;
    QString currentFilePath() const { return activeFilePath_; }
    QString currentText() const;
    bool isDirty() const;
    bool isFileDirty(const QString& absPath) const;
    void markAllSaved();

    void handleExternalFileChange(const QString& absPath, const QString& diskContent);
    void hideExternalConflictBanner();

    void setCompileError(const CompileError* err);
    void setExecutionLocation(const QString& absFile, int lineNumber, bool isCrash);
    void focusSourceLocation(const QString& absFile, int lineNumber);
    void setTraceCostSummary(const CostSummary* summary);
    void setTraceAsm(const AsmUnit& asmO0);
    void setInlineLensSettings(const InlineLensSettings& settings);
    void openFindBar(bool withReplace);
    void closeFindBar();
    bool isFindBarOpen() const;
    void focusEditor();
    CxxCodeEditor* editorWidget() const { return editor_; }
    TreeSitterCppLexer* lexer() const { return lexer_; }
    InlineNameEditor* inlineNameEditor() const { return tabInlineEdit_; }

signals:
    void saveAndRunRequested(const QMap<QString, QString>& allModifiedOrCurrent);
    void dirtyStateChanged(bool dirty);
    void cursorLineChanged(const QString& absFile, int lineNumber);
    void projectFileRenameCommitted(const QString& oldPath, const QString& newRawName);
    void projectFileAddCommitted(const QString& newRawName);
    void projectFileDeleteConfirmed(const QString& filePath);
    void projectTabOrderChanged(const QStringList& slotKeys);

protected:
private:
    struct TabBuffer {
        QString filePath;
        QString content;
        bool dirty = false;
        int cursorLine = 0;
        int cursorIndex = 0;
        int firstVisibleLine = 0;
    };

    struct StyledSegment {
        QString text;
        int relStyle = 0;
    };
    using StyledAnnotationLine = QList<StyledSegment>;

    void setupUi();
    void setupAutocomplete();
    void setupMarkers();
    void applyLensStyles();
    void refreshInlineLenses();
    void refreshLineAnnotation(int lineIdx);
    void applyStyledAnnotation(int lineIdx, const QList<StyledAnnotationLine>& styledLines);
    void clearInlineLenses();
    std::vector<const AsmInstruction*> asmForLine(int lineOneBased) const;
    void setHoveredDrawerLine(int lineZero);
    void onGutterLineClicked(int lineZero);
    void updateMarginWidth();
    struct TabSlot {
        QString key;          // lowercase stem for paired/source slots, or lowercase filename for extra unpaired files
        QString sourcePath;
        QString headerPath;
        bool showingHeader = false;

        bool isPaired() const { return !sourcePath.isEmpty() && !headerPath.isEmpty(); }
        QString activePath() const {
            if (showingHeader && !headerPath.isEmpty()) return headerPath;
            if (!sourcePath.isEmpty()) return sourcePath;
            return headerPath;
        }
        QString partnerPath() const {
            if (!isPaired()) return {};
            return showingHeader ? sourcePath : headerPath;
        }
    };

    void flushCurrentTabState();
    void switchToFileTab(const QString& absPath, bool updateTabBar = true);
    void rebuildTabSlots();
    void rebuildTabBarFromSlots();
    void refreshTabTitles();
    int slotIndexForFile(const QString& absPath) const;
    void onTabContextMenu(const QPoint& pos);
    void onTabMoved(int from, int to);
    void updateTabBarVisibility();
    void styleDeleteBanner();

    enum class TabInlineMode { None, RenameTab, AddFile };

    struct LineLeakGroup {
        int count = 0;
        int bytes = 0;
        QStringList details;
    };

    QString targetName_;
    QString activeFilePath_;
    QString pendingConflictFile_;
    QString pendingDiskContent_;
    bool isProjectFolder_ = false;
    Theme theme_;

    TabInlineMode tabInlineMode_ = TabInlineMode::None;
    QString tabInlineOldPath_;
    std::function<QString(const QString&, const QString&)> renameValidator_;
    std::function<QString(const QString&)> addValidator_;
    std::function<bool(const QString&)> canDeleteFile_;
    std::function<void()> pendingDeleteAction_;

    QMap<QString, TabBuffer> buffers_;
    QStringList allFiles_;
    QVector<TabSlot> tabSlots_;
    QStringList preferredSlotOrder_;
    bool rebuildingTabs_ = false;
    const CompileError* lastCompileError_ = nullptr;
    CostSummary costSummary_;
    bool hasCostSummary_ = false;
    AsmUnit asmO0_;
    InlineLensSettings lensSettings_;
    QMap<int, LineLeakGroup> leaksByLine_;
    int pinnedDrawerLine_ = -1;
    int hoveredDrawerLine_ = -1;
    bool lensesStale_ = false;

    QVBoxLayout* rootLay_ = nullptr;
    QWidget* tabBarRow_ = nullptr;
    QTabBar* fileTabBar_ = nullptr;
    QPushButton* btnAddProjectFile_ = nullptr;
    InlineNameEditor* tabInlineEdit_ = nullptr;

    QFrame* deleteBanner_ = nullptr;
    QLabel* deleteBannerLbl_ = nullptr;
    QPushButton* btnConfirmDelete_ = nullptr;
    QPushButton* btnCancelDelete_ = nullptr;

    QFrame* conflictBanner_ = nullptr;
    QLabel* conflictLbl_ = nullptr;
    QFrame* errorBanner_ = nullptr;
    QLabel* errorSummaryLbl_ = nullptr;
    QPlainTextEdit* errorRawView_ = nullptr;
    QPushButton* toggleRawBtn_ = nullptr;

    FindReplaceBar* findBar_ = nullptr;

    CxxCodeEditor* editor_ = nullptr;
    TreeSitterCppLexer* lexer_ = nullptr;
    QsciAPIs* apis_ = nullptr;

    int markerActive_ = -1;
    int markerCrash_ = -1;
    int markerError_ = -1;
};

} // namespace cviz
