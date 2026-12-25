#pragma once

#include "backend/ThemeManager.hpp"
#include "backend/TraceController.hpp"
#include "backend/WorkspaceManager.hpp"
#include "backend/WorldManager.hpp"
#include "core/CostAnalyzer.hpp"
#include "core/TimelineChapterAnalyzer.hpp"
#include "core/TraceHistoryAnalyzer.hpp"
#include "core/TraceModel.hpp"
#include "ui/AsmDock.hpp"
#include "ui/CallStackDock.hpp"
#include "ui/CodeEditorDock.hpp"
#include "ui/CodeHeaderBar.hpp"
#include "ui/ConsoleVarsDock.hpp"
#include "ui/RegistersDock.hpp"
#include "ui/ShortcutManager.hpp"
#include "ui/StructXRayDock.hpp"
#include "ui/WorldCanvasView.hpp"

#include <QMainWindow>
#include <QMap>
#include <QStringList>
#include <QTimer>
#include <optional>

namespace cviz {

class MainWindow final : public QMainWindow {
    Q_OBJECT
public:
    MainWindow(
        ThemeManager* themeMgr,
        WorkspaceManager* workspaceMgr,
        TraceController* traceCtrl,
        QWidget* parent = nullptr
    );
    ~MainWindow() override;

protected:
    void closeEvent(QCloseEvent* event) override;
    void changeEvent(QEvent* event) override;

private slots:
    void onTargetsListChanged(const QStringList& targets);
    void onTargetSelected(const QString& targetPath);
    void enterCreationMode();
    void cancelCreationMode();
    void confirmCreationMode(const cviz::CreationDraft& draft);
    void onRunOrCancelClicked();
    void onSaveWorldAs();
    void onOpenWorld();
    void onClearWorld();
    void onSaveAndRun(const QMap<QString, QString>& filesToSave);
    void onExternalFileModified(const QString& absPath, const QString& newContent);
    void onTraceStarted(const QString& filePath);
    void onTraceFinished(const cviz::TraceResult& result);
    void onTraceCancelled();
    void onBackgroundTraceFinished(const QString& islandId, const cviz::TraceResult& result);
    void onIslandSelected(const QString& islandId);
    void onIslandUnpinRequested(const QString& islandId);
    void onIslandContextMenuRequested(const QString& islandId, const QPoint& globalPos);
    void onHeaderRenameTargetRequested();
    void onHeaderDeleteTargetRequested();
    void onProjectFileRenameCommitted(const QString& oldPath, const QString& newRawName);
    void onProjectFileAddCommitted(const QString& newRawName);
    void onProjectFileDeleteConfirmed(const QString& filePath);
    void onOpenSettings();
    void onPlayTimerTick();

private:
    struct IslandSession {
        QString id;
        QString title;
        QString targetPath;
        int stepIndex = 0;
        int prevStepIndex = -1;
        int selectedFrameIndex = 0;
        bool loading = false;
        bool pendingAutoSelect = true;
        IslandSettings settings;
        std::optional<TraceResult> trace;
        std::optional<CostSummary> costSummary;
        std::optional<TimelineAnalysis> timeline;

        struct IslandSelection {
            bool isEdge = false;
            std::string nodeAddr;
            EdgeKey edge;
            std::optional<NodeHistory> nodeHistory;
            std::optional<EdgeHistory> edgeHistory;
        };
        std::optional<IslandSelection> selection;
    };

    void setupUi();
    void setupHeaderConnections();
    void setupSelectionConnections();
    void setupShortcuts();
    void applyTheme(const Theme& theme, const QString& qss);
    void toggleFullscreen();
    void cycleIsland(int delta);

    // World Map session & persistence (implemented in MainWindowWorld.cpp)
    QString defaultWorldPath() const;
    WorldDocument buildWorldDocument() const;
    void saveDefaultWorld();
    bool loadWorldFromFile(const QString& jsonPath);
    void unfocusActiveIsland();
    IslandSession* ensureActiveIslandForAction();
    void performTargetRename(const QString& oldTargetPath, const QString& newRawName);
    void performTargetDelete(const QString& targetPath);

    // Canvas interactivity & lifecycle navigation (implemented in MainWindowSelection.cpp)
    void onNodeClicked(const QString& islandId, const QString& nodeAddr, const QString& structName);
    void onNodeDoubleClicked(const QString& islandId, const QString& nodeAddr);
    void onEdgeClicked(const QString& islandId, const QString& from, const QString& label, const QString& to);
    void onEdgeDoubleClicked(const QString& islandId, const QString& from, const QString& label, const QString& to);
    void onSelectionCleared(const QString& islandId);
    void refreshActiveSelection();
    void reconcileSelectionAfterTrace(IslandSession& isl);
    void jumpSelectionPrimary();
    void jumpSelectionChange(int direction);

    void autoSaveCurrentIfDirty();
    void switchActiveIslandTarget(const QString& targetPath);
    void loadTargetIntoEditorAndApplyDirectives(IslandSession& isl);
    void triggerForegroundTrace(IslandSession& isl);
    void enqueueIslandBackgroundTrace(IslandSession& isl);

    IslandSession* activeIsland();
    const IslandSession* activeIsland() const;

    void setStepIndex(int idx, bool pausePlayback = false);
    void togglePlay();
    void pausePlayback();
    void renderActiveIsland(bool isNewTrace = false);
    void syncTraceXRayDocks(const IslandSession& isl);
    void refreshIslandCostPill(const IslandSession& isl);
    void refreshAllCostPills();
    void extractDiscoveredSchema(const TraceResult& trace);

    ThemeManager* themeMgr_ = nullptr;
    WorkspaceManager* workspaceMgr_ = nullptr;
    TraceController* traceCtrl_ = nullptr;

    AppSettings settings_;
    InlineLensSettings lensSettings_;
    WorldVisualSettings worldVisualSettings_;
    QMap<QString, IslandSession> islands_;
    QString activeIslandId_;
    QString lastActiveIslandId_;
    QString tracingIslandId_;
    int nextIslandSeq_ = 1;
    bool worldModeActive_ = false;

    bool playing_ = false;
    QStringList discoveredEdges_;
    QStringList discoveredFields_;
    QStringList discoveredArrays_;

    QTimer playTimer_;

    WorldCanvasView* canvas_ = nullptr;
    ShortcutManager* shortcutMgr_ = nullptr;
    CodeHeaderBar* codeHeader_ = nullptr;
    CodeEditorDock* codeDock_ = nullptr;
    CallStackDock* callStackDock_ = nullptr;
    ConsoleVarsDock* consoleVarsDock_ = nullptr;
    AsmDock* asmDock_ = nullptr;
    StructXRayDock* structXRayDock_ = nullptr;
    RegistersDock* registersDock_ = nullptr;

    QMap<QString, AsmUnit> o2AsmCache_;
};

} // namespace cviz
