#include "ui/MainWindow.hpp"
#include "core/DirectivesParser.hpp"
#include "ui/AppSettingsStore.hpp"
#include "ui/SettingsDialog.hpp"

#include <QApplication>
#include <QCloseEvent>
#include <QFileInfo>
#include <QMessageBox>
#include <algorithm>
#include <set>

namespace cviz {

MainWindow::MainWindow(
    ThemeManager* themeMgr,
    WorkspaceManager* workspaceMgr,
    TraceController* traceCtrl,
    QWidget* parent
)
    : QMainWindow(parent),
      themeMgr_(themeMgr),
      workspaceMgr_(workspaceMgr),
      traceCtrl_(traceCtrl) {
    setWindowTitle("C/C++20 Data Structures World");
    resize(1400, 860);

    settings_ = AppSettingsStore::load();
    lensSettings_ = AppSettingsStore::loadLensSettings();
    worldVisualSettings_ = AppSettingsStore::loadWorldVisualSettings();
    setupUi();
    setupShortcuts();

    themeMgr_->setTheme(QString::fromStdString(settings_.themeId));
    applyTheme(themeMgr_->currentTheme(), themeMgr_->renderedQss());
    connect(themeMgr_, &ThemeManager::themeChanged, this, &MainWindow::applyTheme);

    connect(workspaceMgr_, &WorkspaceManager::targetsListChanged, this, &MainWindow::onTargetsListChanged);
    connect(workspaceMgr_, &WorkspaceManager::fileModifiedExternally, this, &MainWindow::onExternalFileModified);

    connect(traceCtrl_, &TraceController::traceStarted, this, &MainWindow::onTraceStarted);
    connect(traceCtrl_, &TraceController::traceFinished, this, &MainWindow::onTraceFinished);
    connect(traceCtrl_, &TraceController::traceCancelled, this, &MainWindow::onTraceCancelled);
    connect(traceCtrl_, &TraceController::backgroundTraceFinished, this, &MainWindow::onBackgroundTraceFinished);
    connect(traceCtrl_, &TraceController::o2AsmReady, this, [this](const QString& sourceHash, const cviz::AsmUnit& unit) {
        if (unit.available) {
            o2AsmCache_.insert(sourceHash, unit);
        }
        asmDock_->setO2Asm(sourceHash, unit);
    });

    connect(&playTimer_, &QTimer::timeout, this, &MainWindow::onPlayTimerTick);

    QSettings qs = AppSettingsStore::createSettings();
    if (qs.contains("window/geometry")) restoreGeometry(qs.value("window/geometry").toByteArray());
    if (auto* strip = canvas_->actionStrip()) {
        strip->syncSettings(settings_);
        strip->syncLensSettings(lensSettings_);
        strip->setFullscreenChecked(isFullScreen());
        strip->setMinimapChecked(worldVisualSettings_.showMinimap);
    }

    const QStringList targets = workspaceMgr_->listTargets();
    onTargetsListChanged(targets);

    const QString defWorld = defaultWorldPath();
    if (QFileInfo::exists(defWorld) && loadWorldFromFile(defWorld)) {
        return;
    }

    if (!targets.isEmpty()) {
        QString initial = targets.first();
        for (const QString& t : targets) {
            if (QFileInfo(t).fileName() == "bst_demo.c") {
                initial = t;
                break;
            }
        }
        const QString id = "island-1";
        nextIslandSeq_ = 2;
        IslandSession ses;
        ses.id = id;
        ses.title = workspaceMgr_->displayName(initial);
        ses.targetPath = initial;
        ses.settings = settings_.toIslandSettings(LangStandard::Auto);
        islands_.insert(id, ses);
        activeIslandId_ = id;
        lastActiveIslandId_ = id;

        canvas_->addOrGetIsland(id, ses.title, initial);
        canvas_->setActiveIsland(id);
        switchActiveIslandTarget(initial);
    }
}

MainWindow::~MainWindow() = default;

MainWindow::IslandSession* MainWindow::activeIsland() {
    auto it = islands_.find(activeIslandId_);
    return it != islands_.end() ? &it.value() : nullptr;
}

const MainWindow::IslandSession* MainWindow::activeIsland() const {
    auto it = islands_.find(activeIslandId_);
    return it != islands_.end() ? &it.value() : nullptr;
}

void MainWindow::setupUi() {
    canvas_ = new WorldCanvasView(this);
    canvas_->setIslandOpacityPercent(worldVisualSettings_.islandOpacityPercent);
    canvas_->setInputSensitivity(settings_.inputSensitivity);
    canvas_->setScrollMode(settings_.scrollMode);
    canvas_->setMinimapEnabled(worldVisualSettings_.showMinimap);
    setCentralWidget(canvas_);

    codeHeader_ = new CodeHeaderBar(this);
    codeDock_ = new CodeEditorDock(this);
    callStackDock_ = new CallStackDock(this);
    consoleVarsDock_ = new ConsoleVarsDock(this);
    consoleVarsDock_->setShowVarAddresses(settings_.showVarAddresses);
    asmDock_ = new AsmDock(this);
    registersDock_ = new RegistersDock(this);
    structXRayDock_ = new StructXRayDock(this);

    canvas_->wings()->setupPanels(
        callStackDock_,
        registersDock_,
        codeDock_,
        consoleVarsDock_,
        asmDock_,
        structXRayDock_,
        codeHeader_
    );
    canvas_->wings()->setWingState(AppSettingsStore::loadWingState());

    setupHeaderConnections();
    setupSelectionConnections();

    connect(canvas_, &WorldCanvasView::islandSelected, this, &MainWindow::onIslandSelected);
    connect(canvas_, &WorldCanvasView::islandUnpinRequested, this, &MainWindow::onIslandUnpinRequested);
    connect(canvas_, &WorldCanvasView::emptyCanvasClicked, this, [this]() {
        if (auto* isl = activeIsland(); isl && isl->selection.has_value()) {
            onSelectionCleared(isl->id);
            return;
        }
        if (!activeIslandId_.isEmpty()) {
            unfocusActiveIsland();
        }
    });
    connect(canvas_, &WorldCanvasView::zoomedOutUnfocusRequested, this, &MainWindow::unfocusActiveIsland);
    connect(canvas_, &WorldCanvasView::zoomedInFocusRequested, this, [this](const QString& iid) {
        onIslandSelected(iid);
        canvas_->fitActiveIsland(true);
    });
    connect(canvas_, &WorldCanvasView::minimapIslandActivated, this, [this](const QString& iid) {
        onIslandSelected(iid);
        canvas_->fitActiveIsland(true);
    });
    connect(canvas_, &WorldCanvasView::backToContentRequested, this, [this](const QString& iid) {
        onIslandSelected(iid);
        canvas_->fitActiveIsland(true);
    });
    connect(canvas_, &WorldCanvasView::worldGeometryChanged, this, [this]() {
        if (worldModeActive_) saveDefaultWorld();
    });

    connect(codeDock_, &CodeEditorDock::saveAndRunRequested, this, &MainWindow::onSaveAndRun);
    connect(codeDock_, &CodeEditorDock::dirtyStateChanged, this, [this](bool dirty) {
        if (codeHeader_) codeHeader_->setDirty(dirty);
        if (auto* strip = canvas_->actionStrip()) strip->setDirty(dirty);
    });
    connect(codeDock_, &CodeEditorDock::cursorLineChanged, this, [this](const QString& absFile, int line) {
        asmDock_->highlightEditorLine(absFile, line);
    });
    codeDock_->setProjectFileValidators(
        [this](const QString& oldPath, const QString& newName) -> QString {
            const auto* isl = activeIsland();
            if (!isl) return QStringLiteral("No active project");
            QString err;
            return workspaceMgr_->validateProjectFileRename(isl->targetPath, oldPath, newName, nullptr, &err)
                       ? QString()
                       : err;
        },
        [this](const QString& newName) -> QString {
            const auto* isl = activeIsland();
            if (!isl) return QStringLiteral("No active project");
            QString err;
            return workspaceMgr_->validateNewProjectFile(isl->targetPath, newName, nullptr, &err)
                       ? QString()
                       : err;
        },
        [this](const QString& filePath) -> bool {
            const auto* isl = activeIsland();
            return isl && workspaceMgr_->canDeleteProjectFile(isl->targetPath, filePath);
        }
    );
    connect(codeDock_, &CodeEditorDock::projectFileRenameCommitted, this, &MainWindow::onProjectFileRenameCommitted);
    connect(codeDock_, &CodeEditorDock::projectFileAddCommitted, this, &MainWindow::onProjectFileAddCommitted);
    connect(codeDock_, &CodeEditorDock::projectFileDeleteConfirmed, this, &MainWindow::onProjectFileDeleteConfirmed);
    connect(codeDock_, &CodeEditorDock::projectTabOrderChanged, this, [this](const QStringList& slotKeys) {
        if (const auto* isl = activeIsland(); isl && workspaceMgr_->isProjectFolder(isl->targetPath)) {
            AppSettingsStore::saveProjectTabOrder(QFileInfo(isl->targetPath).fileName(), slotKeys);
        }
    });
    codeDock_->setInlineLensSettings(lensSettings_);
    connect(callStackDock_, &CallStackDock::frameSelected, this, [this](int idx) {
        if (auto* isl = activeIsland()) {
            isl->selectedFrameIndex = idx;
            renderActiveIsland(false);
        }
    });
    connect(consoleVarsDock_, &ConsoleVarsDock::showVarAddressesChanged, this, [this](bool show) {
        settings_.showVarAddresses = show;
        AppSettingsStore::save(settings_);
    });

    connect(asmDock_, &AsmDock::o2AsmRequested, this, [this](const QString& hash) {
        if (const auto* isl = activeIsland()) {
            if (isl->trace.has_value() && QString::fromStdString(isl->trace->sourceHash) == hash) {
                traceCtrl_->requestO2Asm(hash, isl->targetPath, isl->settings.langStd);
            }
        }
    });
    connect(asmDock_, &AsmDock::jumpToSourceRequested, this, [this](const QString& absFile, int line) {
        canvas_->wings()->setWingOpen(1, true, true);
        codeDock_->focusSourceLocation(absFile, line);
    });
    connect(registersDock_, &RegistersDock::ripActivated, this, [this](const QString& ripHex) {
        canvas_->wings()->openSubTab(3, 0);
        asmDock_->focusAddress(ripHex);
    });

    if (auto* mp = canvas_->miniPlayer()) {
        connect(mp, &IslandMiniPlayer::prevRequested, this, [this]() {
            if (auto* isl = activeIsland()) setStepIndex(isl->stepIndex - 1, true);
        });
        connect(mp, &IslandMiniPlayer::togglePlayRequested, this, &MainWindow::togglePlay);
        connect(mp, &IslandMiniPlayer::nextRequested, this, [this]() {
            if (auto* isl = activeIsland()) setStepIndex(isl->stepIndex + 1, true);
        });
        connect(mp, &IslandMiniPlayer::stepScrubbed, this, [this](int idx) { setStepIndex(idx, true); });
        connect(mp, &IslandMiniPlayer::speedChanged, this, [this, mp](double spd) {
            settings_.playbackSpeed = spd;
            if (playing_) {
                playTimer_.setInterval(std::max(60, static_cast<int>(550.0 / settings_.playbackSpeed)));
            }
            if (auto* isl = activeIsland()) {
                const int total = isl->trace.has_value() ? static_cast<int>(isl->trace->steps.size()) : 0;
                mp->updatePlayback(isl->stepIndex, total, playing_, settings_.playbackSpeed);
            }
            AppSettingsStore::save(settings_);
        });
    }
}

void MainWindow::setupHeaderConnections() {
    connect(codeHeader_, &CodeHeaderBar::targetSelected, this, &MainWindow::onTargetSelected);
    connect(codeHeader_, &CodeHeaderBar::runOrCancelRequested, this, &MainWindow::onRunOrCancelClicked);
    connect(codeHeader_, &CodeHeaderBar::renameTargetRequested, this, &MainWindow::onHeaderRenameTargetRequested);
    connect(codeHeader_, &CodeHeaderBar::renameTargetCommitted, this, [this](const QString& newRawName) {
        if (const auto* isl = activeIsland()) {
            performTargetRename(isl->targetPath, newRawName);
        }
    });
    connect(codeHeader_, &CodeHeaderBar::addProjectFileRequested, this, [this]() {
        canvas_->wings()->setWingOpen(1, true, true);
        codeDock_->beginInlineAddProjectFile();
    });
    connect(codeHeader_, &CodeHeaderBar::deleteTargetRequested, this, &MainWindow::onHeaderDeleteTargetRequested);

    connect(canvas_, &WorldCanvasView::islandContextMenuRequested, this, &MainWindow::onIslandContextMenuRequested);
    connect(canvas_, &WorldCanvasView::islandRenameCommitted, this, [this](const QString& islandId, const QString& newRawName) {
        if (islands_.contains(islandId)) {
            performTargetRename(islands_[islandId].targetPath, newRawName);
        }
    });
    connect(canvas_, &WorldCanvasView::islandDeleteConfirmed, this, [this](const QString& islandId) {
        if (islands_.contains(islandId)) {
            performTargetDelete(islands_[islandId].targetPath);
        }
    });

    auto* strip = canvas_->actionStrip();
    connect(strip, &IslandActionStrip::runOrCancelRequested, this, &MainWindow::onRunOrCancelClicked);
    connect(strip, &IslandActionStrip::pinIslandRequested, this, &MainWindow::enterCreationMode);
    connect(strip, &IslandActionStrip::creationDraftChanged, canvas_, &WorldCanvasView::updateIslandCreationPreview);
    connect(strip, &IslandActionStrip::creationConfirmed, this, &MainWindow::confirmCreationMode);
    connect(strip, &IslandActionStrip::creationCancelled, this, &MainWindow::cancelCreationMode);
    connect(canvas_, &WorldCanvasView::creationGhostDoubleClicked, this, [this]() {
        if (auto* st = canvas_->actionStrip(); st && st->isCreationMode()) {
            confirmCreationMode(st->currentCreationDraft());
        }
    });
    connect(strip, &IslandActionStrip::minimapToggled, this, [this](bool enabled) {
        worldVisualSettings_.showMinimap = enabled;
        AppSettingsStore::saveWorldVisualSettings(worldVisualSettings_);
        canvas_->setMinimapEnabled(enabled);
    });
    connect(strip, &IslandActionStrip::saveWorldAsRequested, this, &MainWindow::onSaveWorldAs);
    connect(strip, &IslandActionStrip::openWorldRequested, this, &MainWindow::onOpenWorld);
    connect(strip, &IslandActionStrip::clearWorldRequested, this, &MainWindow::onClearWorld);
    connect(strip, &IslandActionStrip::showLevelsToggled, this, [this](bool v) {
        settings_.showLevels = v;
        AppSettingsStore::save(settings_);
        renderActiveIsland(false);
    });
    connect(strip, &IslandActionStrip::showNullsToggled, this, [this](bool v) {
        settings_.showNulls = v;
        AppSettingsStore::save(settings_);
        renderActiveIsland(false);
    });
    connect(strip, &IslandActionStrip::showAddressesToggled, this, [this](bool v) {
        settings_.showAddresses = v;
        AppSettingsStore::save(settings_);
        renderActiveIsland(false);
    });
    connect(strip, &IslandActionStrip::showCostPillsToggled, this, [this](bool v) {
        settings_.showCostPills = v;
        AppSettingsStore::save(settings_);
        refreshAllCostPills();
    });
    connect(strip, &IslandActionStrip::inlineLeaksHeatToggled, this, [this](bool v) {
        lensSettings_.showInlineLeaksHeat = v;
        AppSettingsStore::saveLensSettings(lensSettings_);
        codeDock_->setInlineLensSettings(lensSettings_);
    });
    connect(strip, &IslandActionStrip::asmLineHoverToggled, this, [this](bool v) {
        lensSettings_.showAsmLineHover = v;
        AppSettingsStore::saveLensSettings(lensSettings_);
        codeDock_->setInlineLensSettings(lensSettings_);
    });
    connect(strip, &IslandActionStrip::perfHudToggled, this, [this](bool v) {
        canvas_->setPerfHudVisible(v);
    });
    connect(strip, &IslandActionStrip::resetWingLayoutRequested, this, [this]() {
        if (activeIslandId_.isEmpty()) ensureActiveIslandForAction();
        canvas_->wings()->resetLayout();
        canvas_->fitActiveIsland(true);
    });
    connect(strip, &IslandActionStrip::fullscreenToggled, this, &MainWindow::toggleFullscreen);
    connect(strip, &IslandActionStrip::settingsRequested, this, &MainWindow::onOpenSettings);
}

void MainWindow::setupShortcuts() {
    shortcutMgr_ = new ShortcutManager(this, this);
    shortcutMgr_->setCodeWidget(codeDock_);

    connect(shortcutMgr_, &ShortcutManager::toggleWingRequested, this, [this](int idx) {
        if (activeIslandId_.isEmpty()) ensureActiveIslandForAction();
        canvas_->wings()->toggleWing(idx);
    });
    connect(shortcutMgr_, &ShortcutManager::flipDualWingRequested, this, [this](int idx) {
        if (activeIslandId_.isEmpty()) ensureActiveIslandForAction();
        canvas_->wings()->toggleSubTab(idx);
    });
    connect(shortcutMgr_, &ShortcutManager::collapseAllWingsRequested, canvas_->wings(), &WingOverlayManager::collapseAllWings);
    connect(shortcutMgr_, &ShortcutManager::worldEscapeRequested, this, [this]() {
        if (canvas_->actionStrip() && canvas_->actionStrip()->isCreationMode()) {
            cancelCreationMode();
            return;
        }
        if (canvas_->cancelInlineActions() || (codeHeader_ && codeHeader_->cancelInlineRename())) {
            return;
        }
        if (canvas_->wings()->isDraggingWing()) {
            canvas_->wings()->cancelActiveDrag();
            return;
        }
        if (auto* isl = activeIsland(); isl && isl->selection.has_value()) {
            onSelectionCleared(isl->id);
            return;
        }
        if (canvas_->wings()->isAnyWingOpen()) {
            canvas_->wings()->collapseAllWings();
            return;
        }
        if (!activeIslandId_.isEmpty()) {
            unfocusActiveIsland();
        }
    });
    connect(shortcutMgr_, &ShortcutManager::editorEscapeRequested, this, [this]() {
        if (codeHeader_ && codeHeader_->cancelInlineRename()) {
            return;
        }
        if (codeDock_->cancelInlineActions()) {
            return;
        }
        if (codeDock_->isFindBarOpen()) {
            codeDock_->closeFindBar();
        } else {
            canvas_->setFocus(Qt::OtherFocusReason);
        }
    });
    connect(shortcutMgr_, &ShortcutManager::focusCodeEditorRequested, this, [this]() {
        ensureActiveIslandForAction();
        canvas_->wings()->setWingOpen(1, true, true);
        codeDock_->focusEditor();
    });
    connect(shortcutMgr_, &ShortcutManager::togglePlayRequested, this, [this]() {
        if (!activeIslandId_.isEmpty() || ensureActiveIslandForAction()) {
            togglePlay();
        }
    });
    connect(shortcutMgr_, &ShortcutManager::stepDeltaRequested, this, [this](int delta) {
        if (auto* isl = ensureActiveIslandForAction()) setStepIndex(isl->stepIndex + delta, true);
    });
    connect(shortcutMgr_, &ShortcutManager::stepEdgeRequested, this, [this](bool toEnd) {
        if (auto* isl = ensureActiveIslandForAction()) {
            const int total = isl->trace.has_value() ? static_cast<int>(isl->trace->steps.size()) : 0;
            setStepIndex(toEnd ? std::max(0, total - 1) : 0, true);
        }
    });
    connect(shortcutMgr_, &ShortcutManager::chapterJumpRequested, this, [this](int delta) {
        if (auto* isl = ensureActiveIslandForAction(); isl && isl->trace.has_value() && isl->timeline.has_value()) {
            const int target = delta < 0
                ? TimelineChapterAnalyzer::prevChapterStep(*isl->timeline, isl->stepIndex)
                : TimelineChapterAnalyzer::nextChapterStep(*isl->timeline, isl->stepIndex);
            setStepIndex(target, true);
        }
    });
    connect(shortcutMgr_, &ShortcutManager::stepOverRequested, this, [this]() {
        if (auto* isl = ensureActiveIslandForAction(); isl && isl->trace.has_value()) {
            setStepIndex(TimelineChapterAnalyzer::stepOverIndex(*isl->trace, isl->stepIndex), true);
        }
    });
    connect(shortcutMgr_, &ShortcutManager::stepOutRequested, this, [this]() {
        if (auto* isl = ensureActiveIslandForAction(); isl && isl->trace.has_value()) {
            setStepIndex(TimelineChapterAnalyzer::stepOutIndex(*isl->trace, isl->stepIndex), true);
        }
    });
    connect(shortcutMgr_, &ShortcutManager::cycleSpeedRequested, this, [this]() {
        if (auto* mp = canvas_->miniPlayer()) mp->cycleSpeed();
    });
    connect(shortcutMgr_, &ShortcutManager::zoomDeltaRequested, this, [this](int dir) {
        canvas_->zoomByStep(dir);
    });
    connect(shortcutMgr_, &ShortcutManager::fitActiveIslandRequested, this, [this]() {
        if (!activeIslandId_.isEmpty() || ensureActiveIslandForAction()) {
            canvas_->fitActiveIsland(true);
        }
    });
    connect(shortcutMgr_, &ShortcutManager::toggleMinimapRequested, this, [this]() {
        worldVisualSettings_.showMinimap = !worldVisualSettings_.showMinimap;
        AppSettingsStore::saveWorldVisualSettings(worldVisualSettings_);
        canvas_->setMinimapEnabled(worldVisualSettings_.showMinimap);
        if (auto* strip = canvas_->actionStrip()) {
            strip->setMinimapChecked(worldVisualSettings_.showMinimap);
        }
    });
    connect(shortcutMgr_, &ShortcutManager::expandIslandRequested, this, [this]() {
        if (!activeIslandId_.isEmpty() || ensureActiveIslandForAction()) {
            canvas_->toggleExpandActiveIsland();
        }
    });
    connect(shortcutMgr_, &ShortcutManager::runOrCancelRequested, this, [this]() {
        if (activeIslandId_.isEmpty()) ensureActiveIslandForAction();
        onRunOrCancelClicked();
    });
    connect(shortcutMgr_, &ShortcutManager::newFileRequested, this, &MainWindow::enterCreationMode);
    connect(shortcutMgr_, &ShortcutManager::openSettingsRequested, this, &MainWindow::onOpenSettings);
    connect(shortcutMgr_, &ShortcutManager::resetLayoutRequested, this, [this]() {
        if (activeIslandId_.isEmpty()) ensureActiveIslandForAction();
        canvas_->wings()->resetLayout();
        canvas_->fitActiveIsland(true);
    });
    connect(shortcutMgr_, &ShortcutManager::cycleIslandRequested, this, &MainWindow::cycleIsland);
    connect(shortcutMgr_, &ShortcutManager::toggleFullscreenRequested, this, &MainWindow::toggleFullscreen);
    connect(shortcutMgr_, &ShortcutManager::togglePerfHudRequested, this, [this]() {
        const bool next = !canvas_->isPerfHudVisible();
        canvas_->setPerfHudVisible(next);
        if (auto* strip = canvas_->actionStrip()) {
            strip->setPerfHudChecked(next);
        }
    });
}

void MainWindow::toggleFullscreen() {
    if (isFullScreen()) {
        showNormal();
    } else {
        showFullScreen();
    }
    if (auto* strip = canvas_->actionStrip()) {
        strip->setFullscreenChecked(isFullScreen());
    }
}

void MainWindow::changeEvent(QEvent* event) {
    QMainWindow::changeEvent(event);
    if (event->type() == QEvent::WindowStateChange && canvas_) {
        if (auto* strip = canvas_->actionStrip()) {
            strip->setFullscreenChecked(isFullScreen());
        }
    }
}

void MainWindow::cycleIsland(int delta) {
    if (islands_.isEmpty()) return;
    if (islands_.size() == 1) {
        if (activeIslandId_.isEmpty()) ensureActiveIslandForAction();
        return;
    }
    const QStringList ids = islands_.keys();
    const int n = ids.size();
    const int cur = ids.indexOf(activeIslandId_);
    const int base = (cur >= 0) ? cur : 0;
    const int nextIdx = (base + (delta % n) + n) % n;
    onIslandSelected(ids[nextIdx]);
}

void MainWindow::applyTheme(const Theme& theme, const QString& qss) {
    qApp->setStyleSheet(qss);
    canvas_->setTheme(theme);
    if (codeHeader_) codeHeader_->applyTheme(theme);
    codeDock_->applyTheme(theme);
    callStackDock_->applyTheme(theme);
    consoleVarsDock_->applyTheme(theme);
    asmDock_->applyTheme(theme);
    structXRayDock_->applyTheme(theme);
    registersDock_->applyTheme(theme);
    for (const auto& ses : islands_) {
        if (ses.id != activeIslandId_) {
            const int total = ses.trace.has_value() ? static_cast<int>(ses.trace->steps.size()) : 0;
            const TraceStep* stepPtr = (total > 0) ? &ses.trace->steps[static_cast<size_t>(std::clamp(ses.stepIndex, 0, total - 1))] : nullptr;
            AppSettings bgSettings = settings_;
            bgSettings.applyIslandSettings(ses.settings);
            canvas_->renderIslandSnapshot(ses.id, stepPtr, bgSettings, ses.trace.has_value() && ses.trace->compileError.has_value());
        }
    }
    renderActiveIsland(false);
}

void MainWindow::onTargetsListChanged(const QStringList& targets) {
    const QString cur = activeIsland() ? activeIsland()->targetPath : workspaceMgr_->activeTarget();
    QList<QPair<QString, QString>> items;
    items.reserve(targets.size());
    for (const QString& abs : targets) {
        items.push_back({workspaceMgr_->displayName(abs), abs});
    }
    codeHeader_->setTargets(items, cur);
}

void MainWindow::autoSaveCurrentIfDirty() {
    if (!codeDock_ || !codeDock_->isDirty()) return;
    const auto files = codeDock_->allFileContents();
    for (auto it = files.begin(); it != files.end(); ++it) {
        workspaceMgr_->saveFileAtomic(it.key(), it.value());
    }
    codeDock_->markAllSaved();
    codeDock_->hideExternalConflictBanner();
}

void MainWindow::onTargetSelected(const QString& targetPath) {
    auto* isl = activeIsland();
    if (!isl || targetPath.isEmpty() || targetPath == isl->targetPath) return;
    autoSaveCurrentIfDirty();
    switchActiveIslandTarget(targetPath);
}

void MainWindow::loadTargetIntoEditorAndApplyDirectives(IslandSession& isl) {
    workspaceMgr_->setActiveTarget(isl.targetPath);
    const QStringList files = workspaceMgr_->targetSourceFiles(isl.targetPath);
    QList<QPair<QString, QString>> loaded;
    ParsedDirectives mergedDirs;
    for (const QString& f : files) {
        const QString txt = workspaceMgr_->readFileContent(f);
        loaded.push_back({f, txt});
        auto d = DirectivesParser::parseText(txt.toStdString());
        if (d.layoutMode.has_value()) mergedDirs.layoutMode = d.layoutMode;
        for (const auto& [var, m] : d.varLayoutOverrides) mergedDirs.varLayoutOverrides[var] = m;
        if (d.primaryField.has_value()) mergedDirs.primaryField = d.primaryField;
        mergedDirs.hiddenEdges.insert(mergedDirs.hiddenEdges.end(), d.hiddenEdges.begin(), d.hiddenEdges.end());
        mergedDirs.shownVars.insert(mergedDirs.shownVars.end(), d.shownVars.begin(), d.shownVars.end());
        mergedDirs.colorRules.insert(mergedDirs.colorRules.end(), d.colorRules.begin(), d.colorRules.end());
        mergedDirs.indexLinkRules.insert(mergedDirs.indexLinkRules.end(), d.indexLinkRules.begin(), d.indexLinkRules.end());
    }

    isl.settings = DirectivesParser::applyTo(isl.settings, mergedDirs);
    settings_.applyIslandSettings(isl.settings);
    if (auto* strip = canvas_->actionStrip()) strip->syncSettings(settings_);

    const bool isProj = workspaceMgr_->isProjectFolder(isl.targetPath);
    if (codeHeader_) codeHeader_->setActiveTargetIsProject(isProj);
    const QStringList savedOrder = isProj
        ? AppSettingsStore::loadProjectTabOrder(QFileInfo(isl.targetPath).fileName())
        : QStringList{};
    codeDock_->loadTargetFiles(workspaceMgr_->displayName(isl.targetPath), loaded, isProj, savedOrder);
}

void MainWindow::switchActiveIslandTarget(const QString& targetPath) {
    auto* isl = activeIsland();
    if (!isl) return;

    isl->targetPath = targetPath;
    isl->title = workspaceMgr_->displayName(targetPath);
    isl->pendingAutoSelect = true;
    isl->settings = IslandSettings{};
    isl->selection.reset();
    isl->timeline.reset();
    if (auto* mp = canvas_->miniPlayer()) mp->setTimelineAnalysis(nullptr);
    if (auto* item = canvas_->island(isl->id)) {
        item->setTitle(isl->title);
        item->setTargetPath(targetPath);
    }

    loadTargetIntoEditorAndApplyDirectives(*isl);
    onTargetsListChanged(workspaceMgr_->listTargets());
    if (worldModeActive_) saveDefaultWorld();
    triggerForegroundTrace(*isl);
}

void MainWindow::triggerForegroundTrace(IslandSession& isl) {
    isl.loading = true;
    tracingIslandId_ = isl.id;
    if (auto* item = canvas_->island(isl.id)) {
        item->setStepBadge(isl.stepIndex, isl.trace ? static_cast<int>(isl.trace->steps.size()) : 0, true, false);
    }

    TraceRequest req;
    req.filePath = isl.targetPath.toStdString();
    req.standard = isl.settings.langStd;
    req.maxSteps = settings_.maxSteps;
    req.maxNodes = settings_.maxNodes;
    req.timeoutMs = 5000;
    traceCtrl_->startTrace(req);
}

void MainWindow::enqueueIslandBackgroundTrace(IslandSession& isl) {
    isl.loading = true;
    if (auto* item = canvas_->island(isl.id)) {
        item->setStepBadge(isl.stepIndex, 0, true, false);
    }

    TraceRequest req;
    req.filePath = isl.targetPath.toStdString();
    req.standard = isl.settings.langStd;
    req.maxSteps = settings_.maxSteps;
    req.maxNodes = settings_.maxNodes;
    req.timeoutMs = 5000;
    traceCtrl_->enqueueBackgroundTrace(isl.id, req);
}

void MainWindow::onRunOrCancelClicked() {
    if (traceCtrl_->isRunning()) {
        traceCtrl_->cancel();
        return;
    }
    auto* isl = ensureActiveIslandForAction();
    if (!isl) return;
    if (codeDock_->isDirty()) {
        onSaveAndRun(codeDock_->allFileContents());
    } else {
        triggerForegroundTrace(*isl);
    }
}

void MainWindow::onSaveAndRun(const QMap<QString, QString>& filesToSave) {
    auto* isl = activeIsland();
    if (!isl) return;

    ParsedDirectives mergedDirs;
    for (auto it = filesToSave.begin(); it != filesToSave.end(); ++it) {
        QString err;
        if (!workspaceMgr_->saveFileAtomic(it.key(), it.value(), &err)) {
            QMessageBox::critical(this, "Save Failed", "Could not save " + it.key() + ": " + err);
            return;
        }
        auto d = DirectivesParser::parseText(it.value().toStdString());
        if (d.layoutMode.has_value()) mergedDirs.layoutMode = d.layoutMode;
        for (const auto& [var, m] : d.varLayoutOverrides) mergedDirs.varLayoutOverrides[var] = m;
        if (d.primaryField.has_value()) mergedDirs.primaryField = d.primaryField;
        mergedDirs.hiddenEdges.insert(mergedDirs.hiddenEdges.end(), d.hiddenEdges.begin(), d.hiddenEdges.end());
        mergedDirs.shownVars.insert(mergedDirs.shownVars.end(), d.shownVars.begin(), d.shownVars.end());
        mergedDirs.colorRules.insert(mergedDirs.colorRules.end(), d.colorRules.begin(), d.colorRules.end());
        mergedDirs.indexLinkRules.insert(mergedDirs.indexLinkRules.end(), d.indexLinkRules.begin(), d.indexLinkRules.end());
    }

    isl->settings = DirectivesParser::applyTo(isl->settings, mergedDirs);
    settings_.applyIslandSettings(isl->settings);
    if (auto* strip = canvas_->actionStrip()) strip->syncSettings(settings_);

    codeDock_->markAllSaved();
    codeDock_->hideExternalConflictBanner();
    isl->pendingAutoSelect = false;
    triggerForegroundTrace(*isl);
}

void MainWindow::onExternalFileModified(const QString& absPath, const QString& newContent) {
    auto* isl = activeIsland();
    if (!isl) return;
    const QStringList activeFiles = workspaceMgr_->targetSourceFiles(isl->targetPath);
    if (!activeFiles.contains(QFileInfo(absPath).absoluteFilePath())) return;

    const bool wasDirty = codeDock_->isFileDirty(absPath);
    codeDock_->handleExternalFileChange(absPath, newContent);
    if (wasDirty) {
        codeHeader_->setStatusMessage("External edit conflict", true, true);
    } else {
        auto d = DirectivesParser::parseText(newContent.toStdString());
        isl->settings = DirectivesParser::applyTo(isl->settings, d);
        settings_.applyIslandSettings(isl->settings);
        if (auto* strip = canvas_->actionStrip()) strip->syncSettings(settings_);
        isl->pendingAutoSelect = false;
        triggerForegroundTrace(*isl);
    }
}

void MainWindow::onTraceStarted(const QString& filePath) {
    codeHeader_->setRunning(true);
    if (auto* strip = canvas_->actionStrip()) strip->setRunning(true);
    codeHeader_->setStatusMessage("Tracing " + QFileInfo(filePath).fileName() + "…", true, false);
}

void MainWindow::onTraceCancelled() {
    codeHeader_->setRunning(false);
    if (auto* strip = canvas_->actionStrip()) strip->setRunning(false);
    const QString tid = !tracingIslandId_.isEmpty() ? tracingIslandId_ : activeIslandId_;
    tracingIslandId_.clear();
    if (auto it = islands_.find(tid); it != islands_.end()) {
        IslandSession& isl = it.value();
        isl.loading = false;
        if (auto* item = canvas_->island(isl.id)) {
            item->setStepBadge(isl.stepIndex, isl.trace ? static_cast<int>(isl.trace->steps.size()) : 0, false, false);
        }
    }
    codeHeader_->setStatusMessage("Cancelled", false, false);
}

void MainWindow::onTraceFinished(const TraceResult& result) {
    pausePlayback();
    codeHeader_->setRunning(false);
    if (auto* strip = canvas_->actionStrip()) strip->setRunning(false);

    const QString tid = !tracingIslandId_.isEmpty() ? tracingIslandId_
                                                    : (!activeIslandId_.isEmpty() ? activeIslandId_ : lastActiveIslandId_);
    tracingIslandId_.clear();
    auto it = islands_.find(tid);
    if (it == islands_.end()) return;
    IslandSession* isl = &it.value();
    isl->loading = false;

    const bool sameTarget = isl->trace.has_value() && isl->trace->filePath == result.filePath;
    const int prevTotal = isl->trace.has_value() ? static_cast<int>(isl->trace->steps.size()) : 0;
    const bool wasAtEnd = !isl->trace.has_value() || isl->stepIndex >= std::max(0, prevTotal - 1);

    isl->trace = result;
    isl->costSummary = CostAnalyzer::analyze(*isl->trace);
    isl->timeline = TimelineChapterAnalyzer::analyze(*isl->trace);
    extractDiscoveredSchema(result);
    syncTraceXRayDocks(*isl);
    refreshIslandCostPill(*isl);

    const int newTotal = static_cast<int>(result.steps.size());
    int nextIdx = 0;
    if (newTotal > 0) {
        if (result.steps.back().event == "sigsegv") {
            nextIdx = newTotal - 1;
        } else if (!sameTarget || isl->pendingAutoSelect || wasAtEnd) {
            nextIdx = newTotal - 1;
        } else {
            nextIdx = std::clamp(isl->stepIndex, 0, newTotal - 1);
        }
    }
    isl->pendingAutoSelect = false;
    isl->stepIndex = nextIdx;
    isl->prevStepIndex = -1;
    isl->selectedFrameIndex = 0;
    reconcileSelectionAfterTrace(*isl);

    if (result.compileError.has_value()) {
        codeHeader_->setStatusMessage("Compile error", true, true);
        canvas_->wings()->setWingOpen(1, true, true);
    } else {
        codeHeader_->setStatusMessage(
            QString("%1 step%2").arg(newTotal).arg(newTotal == 1 ? "" : "s"),
            false,
            false
        );
    }

    if (isl->id == activeIslandId_) {
        renderActiveIsland(true);
    } else {
        const TraceStep* stepPtr = (newTotal > 0) ? &isl->trace->steps[static_cast<size_t>(isl->stepIndex)] : nullptr;
        AppSettings snapSettings = settings_;
        snapSettings.applyIslandSettings(isl->settings);
        if (auto* item = canvas_->island(isl->id)) {
            item->setStepBadge(isl->stepIndex, newTotal, false, result.compileError.has_value());
        }
        canvas_->renderIslandSnapshot(isl->id, stepPtr, snapSettings, result.compileError.has_value());
        canvas_->repositionOverlays();
    }
}

void MainWindow::onBackgroundTraceFinished(const QString& islandId, const TraceResult& result) {
    auto it = islands_.find(islandId);
    if (it == islands_.end()) return;

    IslandSession& isl = it.value();
    isl.loading = false;
    isl.trace = result;
    isl.costSummary = CostAnalyzer::analyze(*isl.trace);
    isl.timeline = TimelineChapterAnalyzer::analyze(*isl.trace);
    refreshIslandCostPill(isl);

    const QStringList files = workspaceMgr_->targetSourceFiles(isl.targetPath);
    ParsedDirectives dirs;
    for (const QString& f : files) {
        auto d = DirectivesParser::parseText(workspaceMgr_->readFileContent(f).toStdString());
        if (d.layoutMode.has_value()) dirs.layoutMode = d.layoutMode;
        for (const auto& [var, m] : d.varLayoutOverrides) dirs.varLayoutOverrides[var] = m;
        if (d.primaryField.has_value()) dirs.primaryField = d.primaryField;
        dirs.hiddenEdges.insert(dirs.hiddenEdges.end(), d.hiddenEdges.begin(), d.hiddenEdges.end());
        dirs.shownVars.insert(dirs.shownVars.end(), d.shownVars.begin(), d.shownVars.end());
        if (!d.indexLinkRules.empty()) dirs.indexLinkRules.insert(dirs.indexLinkRules.end(), d.indexLinkRules.begin(), d.indexLinkRules.end());
        if (!d.colorRules.empty()) dirs.colorRules.insert(dirs.colorRules.end(), d.colorRules.begin(), d.colorRules.end());
    }
    isl.settings = DirectivesParser::applyTo(isl.settings, dirs);

    const int total = static_cast<int>(result.steps.size());
    if (total > 0) {
        isl.stepIndex = isl.pendingAutoSelect ? (total - 1) : std::clamp(isl.stepIndex, 0, total - 1);
    } else {
        isl.stepIndex = 0;
    }
    isl.pendingAutoSelect = false;

    const TraceStep* stepPtr = (total > 0) ? &isl.trace->steps[static_cast<size_t>(isl.stepIndex)] : nullptr;
    AppSettings bgSettings = settings_;
    bgSettings.applyIslandSettings(isl.settings);

    if (auto* item = canvas_->island(isl.id)) {
        item->setStepBadge(isl.stepIndex, total, false, result.compileError.has_value());
    }
    canvas_->renderIslandSnapshot(isl.id, stepPtr, bgSettings, result.compileError.has_value());
}

void MainWindow::extractDiscoveredSchema(const TraceResult& trace) {
    std::set<std::string> edgeSet;
    std::set<std::string> fieldSet;
    std::set<std::string> arrSet;
    for (const auto& step : trace.steps) {
        for (const auto& e : step.graph.edges) {
            if (!e.label.empty()) edgeSet.insert(e.label);
        }
        for (const auto& [_, node] : step.graph.nodes) {
            for (const auto& ne : node.nullEdges) edgeSet.insert(ne);
            for (const auto& [fk, _v] : node.fields) fieldSet.insert(fk);
        }
        for (const auto& a : step.arrays) {
            if (!a.name.empty()) arrSet.insert(a.name);
        }
        for (const auto& sa : step.structArrays) {
            if (!sa.name.empty()) arrSet.insert(sa.name);
        }
    }
    discoveredEdges_.clear();
    discoveredFields_.clear();
    discoveredArrays_.clear();
    for (const auto& e : edgeSet) discoveredEdges_.push_back(QString::fromStdString(e));
    for (const auto& f : fieldSet) discoveredFields_.push_back(QString::fromStdString(f));
    for (const auto& a : arrSet) discoveredArrays_.push_back(QString::fromStdString(a));
}

void MainWindow::setStepIndex(int idx, bool pause) {
    if (pause) pausePlayback();
    auto* isl = activeIsland();
    if (!isl || !isl->trace.has_value() || isl->trace->steps.empty()) return;
    const int total = static_cast<int>(isl->trace->steps.size());
    const int clamped = std::clamp(idx, 0, total - 1);
    if (clamped == isl->stepIndex) return;
    isl->prevStepIndex = isl->stepIndex;
    isl->stepIndex = clamped;
    isl->selectedFrameIndex = 0;
    renderActiveIsland(false);
}

void MainWindow::togglePlay() {
    auto* isl = activeIsland();
    if (!isl || !isl->trace.has_value() || isl->trace->steps.empty()) return;
    if (playing_) {
        pausePlayback();
        return;
    }
    const int total = static_cast<int>(isl->trace->steps.size());
    if (isl->stepIndex >= total - 1) {
        isl->prevStepIndex = -1;
        isl->stepIndex = 0;
        renderActiveIsland(false);
    }
    playing_ = true;
    playTimer_.start(std::max(60, static_cast<int>(550.0 / settings_.playbackSpeed)));
    if (auto* mp = canvas_->miniPlayer()) {
        mp->updatePlayback(isl->stepIndex, total, playing_, settings_.playbackSpeed);
    }
}

void MainWindow::pausePlayback() {
    if (!playing_) return;
    playing_ = false;
    playTimer_.stop();
    auto* isl = activeIsland();
    const int total = (isl && isl->trace.has_value()) ? static_cast<int>(isl->trace->steps.size()) : 0;
    if (auto* mp = canvas_->miniPlayer()) {
        mp->updatePlayback(isl ? isl->stepIndex : 0, total, false, settings_.playbackSpeed);
    }
}

void MainWindow::onPlayTimerTick() {
    auto* isl = activeIsland();
    if (!isl || !isl->trace.has_value() || isl->trace->steps.empty()) {
        pausePlayback();
        return;
    }
    const int total = static_cast<int>(isl->trace->steps.size());
    if (isl->stepIndex + 1 >= total) {
        pausePlayback();
        return;
    }
    setStepIndex(isl->stepIndex + 1, false);
}

void MainWindow::renderActiveIsland(bool isNewTrace) {
    auto* isl = activeIsland();
    if (!isl) return;

    settings_.applyIslandSettings(isl->settings);

    const TraceStep* cur = nullptr;
    const TraceStep* prev = nullptr;
    const CompileError* compErr = nullptr;
    int total = 0;
    bool truncated = false;

    if (isl->trace.has_value()) {
        total = static_cast<int>(isl->trace->steps.size());
        truncated = isl->trace->truncated;
        if (isl->trace->compileError.has_value()) {
            compErr = &(*isl->trace->compileError);
        }
        if (total > 0) {
            const int idx = std::clamp(isl->stepIndex, 0, total - 1);
            cur = &isl->trace->steps[static_cast<size_t>(idx)];
            if (isl->prevStepIndex >= 0 && isl->prevStepIndex < total) {
                prev = &isl->trace->steps[static_cast<size_t>(isl->prevStepIndex)];
            }
        }
    }

    if (auto* item = canvas_->island(isl->id)) {
        item->setStepBadge(isl->stepIndex, total, isl->loading, compErr != nullptr);
    }

    canvas_->renderActiveState(isl->id, cur, prev, settings_, compErr, isNewTrace);
    codeDock_->setCompileError(compErr);
    if (cur) {
        codeDock_->setExecutionLocation(QString::fromStdString(cur->file), cur->line, cur->event == "sigsegv");
    } else {
        codeDock_->setExecutionLocation({}, -1, false);
    }
    callStackDock_->renderStep(cur, isl->selectedFrameIndex);
    consoleVarsDock_->renderStep(cur, prev, isl->selectedFrameIndex, truncated);
    asmDock_->renderStep(cur);
    registersDock_->setTargetAbi(isl->trace.has_value() ? isl->trace->abi : std::string{});
    registersDock_->renderStep(cur, prev);
    if (auto* mp = canvas_->miniPlayer()) {
        mp->updatePlayback(isl->stepIndex, total, playing_, settings_.playbackSpeed);
    }
    refreshActiveSelection();
}

void MainWindow::syncTraceXRayDocks(const IslandSession& isl) {
    if (!isl.trace.has_value()) {
        asmDock_->setTraceAsm({}, AsmUnit{}, nullptr);
        structXRayDock_->setStructLayouts({});
        codeDock_->setTraceAsm(AsmUnit{});
        codeDock_->setTraceCostSummary(nullptr);
        if (isl.id == activeIslandId_) {
            if (auto* mp = canvas_->miniPlayer()) mp->setTimelineAnalysis(nullptr);
        }
        return;
    }
    const QString hash = QString::fromStdString(isl.trace->sourceHash);
    const AsmUnit* cachedO2 = o2AsmCache_.contains(hash) ? &o2AsmCache_[hash] : nullptr;
    asmDock_->setTraceAsm(hash, isl.trace->asmO0, cachedO2);
    structXRayDock_->setStructLayouts(isl.trace->structLayouts);
    codeDock_->setTraceAsm(isl.trace->asmO0);
    const CostSummary sum = isl.costSummary.value_or(CostAnalyzer::analyze(*isl.trace));
    codeDock_->setTraceCostSummary(&sum);
    if (isl.id == activeIslandId_) {
        if (auto* mp = canvas_->miniPlayer()) {
            mp->setTimelineAnalysis(isl.timeline.has_value() ? &(*isl.timeline) : nullptr);
        }
    }
}

void MainWindow::refreshIslandCostPill(const IslandSession& isl) {
    auto* item = canvas_->island(isl.id);
    if (!item) return;
    if (!isl.trace.has_value() || isl.trace->compileError.has_value()) {
        item->setCostPill({}, settings_.showCostPills, false);
        return;
    }
    const CostSummary cs = isl.costSummary.value_or(CostAnalyzer::analyze(*isl.trace));
    const QString leakStr = cs.leakedCount == 0
                                ? QStringLiteral("0 leaks")
                                : QString("%1 leak%2 (%3B)").arg(cs.leakedCount).arg(cs.leakedCount == 1 ? "" : "s").arg(cs.leakedBytes);
    const QString text = QString("%1 steps • depth %2 • peak %3B • %4")
                             .arg(cs.totalSteps)
                             .arg(cs.maxStackDepth)
                             .arg(cs.peakHeapBytes)
                             .arg(leakStr);
    item->setCostPill(text, settings_.showCostPills, cs.leakedCount > 0);
}

void MainWindow::refreshAllCostPills() {
    for (const auto& ses : islands_) {
        refreshIslandCostPill(ses);
    }
}

void MainWindow::onOpenSettings() {
    const LangStandard curStd = activeIsland() ? activeIsland()->settings.langStd : LangStandard::Auto;
    const int prevOpacity = worldVisualSettings_.islandOpacityPercent;
    SettingsDialog dlg(
        settings_,
        curStd,
        prevOpacity,
        themeMgr_->availableThemes(),
        discoveredEdges_,
        discoveredFields_,
        discoveredArrays_,
        this
    );
    connect(&dlg, &SettingsDialog::islandOpacityPreview, canvas_, &WorldCanvasView::setIslandOpacityPercent);
    if (dlg.exec() != QDialog::Accepted) {
        canvas_->setIslandOpacityPercent(prevOpacity);
        return;
    }

    const AppSettings prev = settings_;
    const LangStandard nextStd = dlg.resultLangStandard();
    settings_ = dlg.resultSettings();
    worldVisualSettings_.islandOpacityPercent = dlg.resultIslandOpacityPercent();
    AppSettingsStore::saveWorldVisualSettings(worldVisualSettings_);
    canvas_->setIslandOpacityPercent(worldVisualSettings_.islandOpacityPercent);
    canvas_->setInputSensitivity(settings_.inputSensitivity);
    canvas_->setScrollMode(settings_.scrollMode);
    if (auto* isl = activeIsland()) {
        isl->settings = settings_.toIslandSettings(nextStd);
    }
    AppSettingsStore::save(settings_);
    if (worldModeActive_) saveDefaultWorld();
    if (auto* strip = canvas_->actionStrip()) strip->syncSettings(settings_);

    if (prev.themeId != settings_.themeId) {
        themeMgr_->setTheme(QString::fromStdString(settings_.themeId));
    }
    if (prev.maxSteps != settings_.maxSteps || prev.maxNodes != settings_.maxNodes || curStd != nextStd) {
        if (auto* isl = activeIsland()) {
            triggerForegroundTrace(*isl);
            return;
        }
    }
    if (prev.showCostPills != settings_.showCostPills) {
        refreshAllCostPills();
    }
    renderActiveIsland(false);
}

void MainWindow::closeEvent(QCloseEvent* event) {
    autoSaveCurrentIfDirty();
    if (canvas_ && canvas_->wings()) {
        canvas_->wings()->flushPendingSave();
    }
    QSettings qs = AppSettingsStore::createSettings();
    qs.setValue("window/geometry", saveGeometry());
    AppSettingsStore::save(settings_);
    if (worldModeActive_) saveDefaultWorld();
    traceCtrl_->clearBackgroundQueue();
    traceCtrl_->cancel();
    QMainWindow::closeEvent(event);
}

} // namespace cviz
