#include "ui/MainWindow.hpp"

#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QMenu>
#include <QMessageBox>
#include <algorithm>

namespace cviz {

QString MainWindow::defaultWorldPath() const {
    return QDir(workspaceMgr_->workspaceDir()).filePath("world.json");
}

WorldDocument MainWindow::buildWorldDocument() const {
    WorldDocument doc;
    doc.activeIslandId = activeIslandId_.isEmpty() ? lastActiveIslandId_ : activeIslandId_;
    doc.hasCamera = true;
    doc.cameraRect = canvas_->currentCameraRect();
    for (const auto& ses : islands_) {
        IslandRecord rec;
        rec.id = ses.id;
        rec.title = ses.title;
        rec.targetPath = ses.targetPath;
        rec.stepIndex = ses.stepIndex;
        rec.settings = ses.settings;
        if (auto* item = canvas_->island(ses.id)) {
            rec.x = item->pos().x();
            rec.y = item->pos().y();
            rec.frameWidth = item->restingFrameSize().width();
            rec.frameHeight = item->restingFrameSize().height();
            rec.contentZoom = item->contentZoom();
            rec.autoFitContent = item->isAutoFitContent();
        }
        doc.islands.push_back(std::move(rec));
    }
    return doc;
}

void MainWindow::unfocusActiveIsland() {
    if (activeIslandId_.isEmpty()) return;
    autoSaveCurrentIfDirty();
    pausePlayback();
    lastActiveIslandId_ = activeIslandId_;
    activeIslandId_.clear();
    canvas_->setLastFocusedIslandId(lastActiveIslandId_);
    canvas_->setActiveIsland(QString());
}

MainWindow::IslandSession* MainWindow::ensureActiveIslandForAction() {
    if (auto* isl = activeIsland()) return isl;
    if (islands_.isEmpty()) return nullptr;
    const QString targetId = (!lastActiveIslandId_.isEmpty() && islands_.contains(lastActiveIslandId_))
                                 ? lastActiveIslandId_
                                 : islands_.keys().first();
    onIslandSelected(targetId);
    return activeIsland();
}

void MainWindow::enterCreationMode() {
    auto* strip = canvas_->actionStrip();
    if (!strip) return;
    if (strip->isCreationMode()) {
        if (auto* ne = strip->creationNameEdit()) {
            ne->setFocus(Qt::ShortcutFocusReason);
            ne->selectAll();
        }
        return;
    }

    autoSaveCurrentIfDirty();
    pausePlayback();

    const QStringList allTargets = workspaceMgr_->listTargets();
    QList<QPair<QString, QString>> unpinned;
    for (const QString& t : allTargets) {
        bool already = false;
        for (const auto& s : islands_) {
            if (s.targetPath == t) {
                already = true;
                break;
            }
        }
        if (!already) {
            unpinned.append({workspaceMgr_->displayName(t), t});
        }
    }

    QString defaultName = QStringLiteral("sketch");
    for (int n = 1; n <= 99; ++n) {
        const QString cand = (n == 1) ? QStringLiteral("sketch") : QString("sketch_%1").arg(n);
        bool exists = false;
        for (const QString& t : allTargets) {
            const QString base = QFileInfo(t).completeBaseName();
            const QString dirName = QFileInfo(t).fileName();
            if (base == cand || dirName == cand) {
                exists = true;
                break;
            }
        }
        if (!exists) {
            defaultName = cand;
            break;
        }
    }

    canvas_->wings()->setCreationPreviewMuted(true);
    strip->enterCreationMode(workspaceMgr_->starterTemplates(), unpinned, defaultName);
    const CreationDraft draft = strip->currentCreationDraft();
    canvas_->beginIslandCreationPreview(draft.displayTitle, draft.badgeSubtitle, true);
}

void MainWindow::cancelCreationMode() {
    auto* strip = canvas_->actionStrip();
    if (!strip || !strip->isCreationMode()) return;

    strip->exitCreationMode();
    canvas_->endIslandCreationPreview(true, true);
    canvas_->wings()->setCreationPreviewMuted(false);
    canvas_->setFocus(Qt::OtherFocusReason);
}

void MainWindow::confirmCreationMode(const CreationDraft& draft) {
    auto* strip = canvas_->actionStrip();
    QString targetToOpen;

    if (draft.isExistingFile) {
        targetToOpen = draft.existingTargetPath;
        if (targetToOpen.isEmpty()) return;
    } else {
        QString rawName = draft.fileName.trimmed();
        if (rawName.isEmpty()) {
            QMessageBox::warning(this, "Invalid Name", "Please enter a file or project name.");
            if (strip && strip->creationNameEdit()) strip->creationNameEdit()->setFocus();
            return;
        }
        if (draft.extension != "proj" &&
            !rawName.endsWith(".c") && !rawName.endsWith(".cpp") &&
            !rawName.endsWith(".cc") && !rawName.endsWith(".cxx")) {
            rawName += draft.extension;
        }
        QString err;
        if (!workspaceMgr_->createTargetFromTemplate(rawName, draft.templateId, &targetToOpen, &err)) {
            QMessageBox::warning(this, "Could Not Create", err);
            if (strip && strip->creationNameEdit()) {
                strip->creationNameEdit()->setFocus();
                strip->creationNameEdit()->selectAll();
            }
            return;
        }
    }

    const QPointF dropPos = canvas_->creationGhostPos();
    if (strip && strip->isCreationMode()) {
        strip->exitCreationMode();
    }
    canvas_->endIslandCreationPreview(false, false);
    canvas_->wings()->setCreationPreviewMuted(false);

    worldModeActive_ = !islands_.isEmpty();
    const QString newId = QString("island-%1").arg(nextIslandSeq_++);

    IslandSession ses;
    ses.id = newId;
    ses.title = workspaceMgr_->displayName(targetToOpen);
    ses.targetPath = targetToOpen;
    ses.pendingAutoSelect = true;
    islands_.insert(newId, ses);

    auto* item = canvas_->addOrGetIsland(newId, ses.title, targetToOpen);
    item->setPos(dropPos);
    item->setFrameSize(QSizeF(580.0, 400.0));
    item->setContentZoom(1.0, true);

    if (!draft.isExistingFile &&
        (draft.templateId == "blank_c" || draft.templateId == "blank_cpp")) {
        canvas_->wings()->setWingOpen(1, true, false);
    }

    onIslandSelected(newId);
    canvas_->fitActiveIsland(true);
    saveDefaultWorld();
}

void MainWindow::onIslandSelected(const QString& islandId) {
    if (!islands_.contains(islandId)) return;
    if (auto* strip = canvas_->actionStrip(); strip && strip->isCreationMode()) {
        strip->exitCreationMode();
        canvas_->endIslandCreationPreview(false, false);
        canvas_->wings()->setCreationPreviewMuted(false);
    }
    if (islandId == activeIslandId_) return;

    const bool sameAsLastFocused = activeIslandId_.isEmpty() && (islandId == lastActiveIslandId_);
    if (!activeIslandId_.isEmpty()) {
        autoSaveCurrentIfDirty();
    }

    pausePlayback();
    activeIslandId_ = islandId;
    lastActiveIslandId_ = islandId;
    canvas_->setActiveIsland(islandId);

    auto* isl = activeIsland();
    if (!sameAsLastFocused) {
        loadTargetIntoEditorAndApplyDirectives(*isl);
        onTargetsListChanged(workspaceMgr_->listTargets());
    }

    if (isl->trace.has_value()) {
        extractDiscoveredSchema(*isl->trace);
        syncTraceXRayDocks(*isl);
        renderActiveIsland(false);
    } else {
        syncTraceXRayDocks(*isl);
        refreshActiveSelection();
        triggerForegroundTrace(*isl);
    }
    if (canvas_->transform().m11() < 0.68) {
        canvas_->fitActiveIsland(true);
    }
    if (worldModeActive_) saveDefaultWorld();
}

void MainWindow::onIslandUnpinRequested(const QString& islandId) {
    if (islandId == activeIslandId_) {
        autoSaveCurrentIfDirty();
    }
    if (islands_.size() <= 1) {
        worldModeActive_ = false;
        saveDefaultWorld();
        return;
    }

    if (tracingIslandId_ == islandId) {
        tracingIslandId_.clear();
        if (traceCtrl_->isRunning()) {
            traceCtrl_->cancel();
        }
    }

    islands_.remove(islandId);
    canvas_->removeIsland(islandId);

    if (lastActiveIslandId_ == islandId) {
        lastActiveIslandId_ = islands_.keys().first();
    }

    if (activeIslandId_ == islandId) {
        activeIslandId_ = islands_.keys().first();
        lastActiveIslandId_ = activeIslandId_;
        canvas_->setActiveIsland(activeIslandId_);
        if (auto* isl = activeIsland()) {
            loadTargetIntoEditorAndApplyDirectives(*isl);
            onTargetsListChanged(workspaceMgr_->listTargets());
            if (isl->trace.has_value()) {
                extractDiscoveredSchema(*isl->trace);
                syncTraceXRayDocks(*isl);
                renderActiveIsland(false);
            } else {
                syncTraceXRayDocks(*isl);
                refreshActiveSelection();
                triggerForegroundTrace(*isl);
            }
        } else {
            refreshActiveSelection();
        }
    }

    if (islands_.size() == 1) {
        worldModeActive_ = false;
        if (auto* onlyItem = canvas_->island(activeIslandId_)) {
            onlyItem->setPos(0, 0);
        }
        canvas_->fitActiveIsland(true);
    }
    saveDefaultWorld();
}

void MainWindow::saveDefaultWorld() {
    if (!worldModeActive_ && islands_.size() <= 1) {
        QFile::remove(defaultWorldPath());
        return;
    }
    WorldManager::saveWorld(defaultWorldPath(), buildWorldDocument(), workspaceMgr_->workspaceDir());
}

bool MainWindow::loadWorldFromFile(const QString& jsonPath) {
    WorldDocument doc;
    if (!WorldManager::loadWorld(jsonPath, doc, workspaceMgr_->workspaceDir()) || doc.islands.isEmpty()) {
        return false;
    }

    traceCtrl_->clearBackgroundQueue();
    traceCtrl_->cancel();
    islands_.clear();
    canvas_->clearIslands();

    worldModeActive_ = doc.islands.size() > 1;
    int maxSeq = 1;
    for (const auto& rec : doc.islands) {
        IslandSession ses;
        ses.id = rec.id;
        ses.title = rec.title.isEmpty() ? workspaceMgr_->displayName(rec.targetPath) : rec.title;
        ses.targetPath = rec.targetPath;
        ses.stepIndex = rec.stepIndex;
        ses.pendingAutoSelect = false;
        ses.settings = rec.settings;
        islands_.insert(ses.id, ses);

        auto* item = canvas_->addOrGetIsland(ses.id, ses.title, ses.targetPath);
        item->setPos(rec.x, rec.y);
        item->setFrameSize(QSizeF(rec.frameWidth, rec.frameHeight));
        item->setContentZoom(rec.contentZoom, rec.autoFitContent);
        item->setStepBadge(ses.stepIndex, 0, true, false);

        if (ses.id.startsWith("island-")) {
            bool ok = false;
            int n = ses.id.mid(7).toInt(&ok);
            if (ok) maxSeq = std::max(maxSeq, n + 1);
        }
    }
    nextIslandSeq_ = maxSeq;

    activeIslandId_ = islands_.contains(doc.activeIslandId) ? doc.activeIslandId : islands_.keys().first();
    lastActiveIslandId_ = activeIslandId_;
    canvas_->setActiveIsland(activeIslandId_);

    if (auto* act = activeIsland()) {
        loadTargetIntoEditorAndApplyDirectives(*act);
        onTargetsListChanged(workspaceMgr_->listTargets());
        triggerForegroundTrace(*act);
    }

    for (auto& ses : islands_) {
        if (ses.id != activeIslandId_) {
            enqueueIslandBackgroundTrace(ses);
        }
    }

    canvas_->repositionOverlays();
    if (doc.hasCamera && !doc.cameraRect.isEmpty() && islands_.size() > 1) {
        canvas_->setCameraRect(doc.cameraRect);
    } else {
        canvas_->fitActiveIsland(false);
    }
    return true;
}

void MainWindow::onSaveWorldAs() {
    const QString path = QFileDialog::getSaveFileName(
        this,
        "Save World Layout As",
        QDir(workspaceMgr_->workspaceDir()).filePath("my_world.cviz.json"),
        "C-Viz World (*.cviz.json *.json)"
    );
    if (path.isEmpty()) return;

    worldModeActive_ = true;
    QString err;
    if (!WorldManager::saveWorld(path, buildWorldDocument(), workspaceMgr_->workspaceDir(), &err)) {
        QMessageBox::critical(this, "Save World Failed", err);
    }
}

void MainWindow::onOpenWorld() {
    autoSaveCurrentIfDirty();
    const QString path = QFileDialog::getOpenFileName(
        this,
        "Open World Layout",
        workspaceMgr_->workspaceDir(),
        "C-Viz World (*.cviz.json *.json)"
    );
    if (path.isEmpty()) return;
    if (!loadWorldFromFile(path)) {
        QMessageBox::warning(this, "Open World Failed", "Could not load islands from that file.");
    } else {
        saveDefaultWorld();
    }
}

void MainWindow::onClearWorld() {
    if (islands_.size() <= 1 && !worldModeActive_) return;
    autoSaveCurrentIfDirty();
    traceCtrl_->clearBackgroundQueue();
    worldModeActive_ = false;

    const QString fallbackId = activeIslandId_.isEmpty() ? lastActiveIslandId_ : activeIslandId_;
    const QString keepTarget = islands_.contains(fallbackId) ? islands_[fallbackId].targetPath : QString();
    islands_.clear();
    canvas_->clearIslands();

    if (!keepTarget.isEmpty()) {
        const QString id = "island-1";
        nextIslandSeq_ = 2;
        IslandSession ses;
        ses.id = id;
        ses.title = workspaceMgr_->displayName(keepTarget);
        ses.targetPath = keepTarget;
        ses.settings = settings_.toIslandSettings(LangStandard::Auto);
        islands_.insert(id, ses);
        activeIslandId_ = id;
        lastActiveIslandId_ = id;
        canvas_->addOrGetIsland(id, ses.title, keepTarget);
        canvas_->setActiveIsland(id);
        switchActiveIslandTarget(keepTarget);
    }
    saveDefaultWorld();
}

void MainWindow::onIslandContextMenuRequested(const QString& islandId, const QPoint& globalPos) {
    if (!islands_.contains(islandId)) return;
    const IslandSession& ses = islands_[islandId];
    const QString targetPath = ses.targetPath;
    const bool isProj = workspaceMgr_->isProjectFolder(targetPath);
    const QString display = workspaceMgr_->displayName(targetPath);

    QMenu menu(this);
    auto* actRename = menu.addAction(QStringLiteral("Rename %1").arg(display));
    connect(actRename, &QAction::triggered, this, [this, islandId, targetPath, isProj]() {
        const QString initial = QFileInfo(targetPath).fileName();
        auto validator = [this, targetPath](const QString& candidate) -> QString {
            QString err;
            return workspaceMgr_->validateTargetRename(targetPath, candidate, nullptr, &err) ? QString() : err;
        };
        canvas_->beginInlineIslandRename(islandId, initial, !isProj, std::move(validator));
    });

    if (isProj) {
        auto* actAdd = menu.addAction(QStringLiteral("New File in Project"));
        connect(actAdd, &QAction::triggered, this, [this, islandId]() {
            onIslandSelected(islandId);
            canvas_->wings()->setWingOpen(1, true, true);
            codeDock_->beginInlineAddProjectFile();
        });
    }

    menu.addSeparator();
    if (islands_.size() > 1) {
        auto* actUnpin = menu.addAction(QStringLiteral("Unpin from World Map"));
        connect(actUnpin, &QAction::triggered, this, [this, islandId]() {
            onIslandUnpinRequested(islandId);
        });
    }
    auto* actDelete = menu.addAction(QStringLiteral("Delete %1 from Workspace").arg(display));
    connect(actDelete, &QAction::triggered, this, [this, islandId, display]() {
        canvas_->showInlineIslandDeleteConfirm(islandId, display);
    });

    menu.exec(globalPos);
}

void MainWindow::onHeaderRenameTargetRequested() {
    const auto* isl = activeIsland();
    if (!isl || !codeHeader_) return;
    const QString targetPath = isl->targetPath;
    const bool isProj = workspaceMgr_->isProjectFolder(targetPath);
    const QString initial = QFileInfo(targetPath).fileName();
    auto validator = [this, targetPath](const QString& candidate) -> QString {
        QString err;
        return workspaceMgr_->validateTargetRename(targetPath, candidate, nullptr, &err) ? QString() : err;
    };
    codeHeader_->beginInlineRename(initial, !isProj, std::move(validator));
}

void MainWindow::onHeaderDeleteTargetRequested() {
    const auto* isl = activeIsland();
    if (!isl || !codeDock_) return;
    const QString targetPath = isl->targetPath;
    const QString display = workspaceMgr_->displayName(targetPath);
    codeDock_->showInlineDeleteConfirm(
        QStringLiteral("Delete %1 permanently from workspace?").arg(display),
        [this, targetPath]() { performTargetDelete(targetPath); }
    );
}

void MainWindow::performTargetRename(const QString& oldTargetPath, const QString& newRawName) {
    const QString cleanOld = QDir::cleanPath(QFileInfo(oldTargetPath).absoluteFilePath());
    const auto* act = activeIsland();
    const bool wasActiveTarget = act && QDir::cleanPath(QFileInfo(act->targetPath).absoluteFilePath()) == cleanOld;
    if (wasActiveTarget) {
        autoSaveCurrentIfDirty();
    }
    if (traceCtrl_->isRunning()) {
        traceCtrl_->cancel();
    }

    const bool wasFolder = workspaceMgr_->isProjectFolder(cleanOld);
    const QString oldExt = wasFolder ? QString() : QFileInfo(cleanOld).suffix().toLower();

    QString newTargetPath;
    QString err;
    if (!workspaceMgr_->renameTarget(cleanOld, newRawName, &newTargetPath, &err)) {
        if (codeHeader_) codeHeader_->setStatusMessage(err.isEmpty() ? QStringLiteral("Rename failed") : err, false, true);
        return;
    }

    const QString newTitle = workspaceMgr_->displayName(newTargetPath);
    for (auto it = islands_.begin(); it != islands_.end(); ++it) {
        if (QDir::cleanPath(QFileInfo(it.value().targetPath).absoluteFilePath()) == cleanOld) {
            it.value().targetPath = newTargetPath;
            it.value().title = newTitle;
            if (auto* item = canvas_->island(it.key())) {
                item->setTitle(newTitle);
                item->setTargetPath(newTargetPath);
            }
        }
    }
    if (wasFolder) {
        AppSettingsStore::renameProjectTabOrder(QFileInfo(cleanOld).fileName(), QFileInfo(newTargetPath).fileName());
    }
    o2AsmCache_.clear();

    if (wasActiveTarget) {
        codeDock_->applyTargetRenamed(cleanOld, newTargetPath, newTitle);
        if (codeHeader_) codeHeader_->setActiveTargetIsProject(workspaceMgr_->isProjectFolder(newTargetPath));
    }

    onTargetsListChanged(workspaceMgr_->listTargets());
    saveDefaultWorld();

    if (codeHeader_) {
        codeHeader_->setStatusMessage(
            QStringLiteral("Renamed to %1").arg(QFileInfo(newTargetPath).fileName()),
            false,
            false
        );
    }

    // Re-trace if a standalone file switched language extension (.c <-> .cpp)
    if (!wasFolder && wasActiveTarget && QFileInfo(newTargetPath).suffix().toLower() != oldExt) {
        if (auto* isl = activeIsland()) {
            triggerForegroundTrace(*isl);
        }
    }
}

void MainWindow::performTargetDelete(const QString& targetPath) {
    const QString cleanTarget = QDir::cleanPath(QFileInfo(targetPath).absoluteFilePath());
    const QString deletedName = QFileInfo(cleanTarget).fileName();

    if (traceCtrl_->isRunning()) {
        traceCtrl_->cancel();
    }
    pausePlayback();

    QString err;
    if (!workspaceMgr_->deleteTarget(cleanTarget, &err)) {
        if (codeHeader_) codeHeader_->setStatusMessage(err.isEmpty() ? QStringLiteral("Delete failed") : err, false, true);
        return;
    }

    AppSettingsStore::removeProjectTabOrder(deletedName);
    o2AsmCache_.clear();

    QStringList doomedIslands;
    for (auto it = islands_.cbegin(); it != islands_.cend(); ++it) {
        if (QDir::cleanPath(QFileInfo(it.value().targetPath).absoluteFilePath()) == cleanTarget) {
            doomedIslands.push_back(it.key());
        }
    }

    const bool activeRemoved = doomedIslands.contains(activeIslandId_);
    for (const QString& id : doomedIslands) {
        islands_.remove(id);
        canvas_->removeIsland(id);
        if (lastActiveIslandId_ == id) lastActiveIslandId_.clear();
        if (activeIslandId_ == id) activeIslandId_.clear();
    }

    const QStringList remainingTargets = workspaceMgr_->listTargets();
    if (!islands_.isEmpty()) {
        if (lastActiveIslandId_.isEmpty()) {
            lastActiveIslandId_ = islands_.keys().first();
        }
        if (activeRemoved) {
            activeIslandId_ = islands_.keys().first();
            lastActiveIslandId_ = activeIslandId_;
            canvas_->setActiveIsland(activeIslandId_);
            if (auto* isl = activeIsland()) {
                loadTargetIntoEditorAndApplyDirectives(*isl);
                if (isl->trace.has_value()) {
                    extractDiscoveredSchema(*isl->trace);
                    syncTraceXRayDocks(*isl);
                    renderActiveIsland(false);
                } else {
                    syncTraceXRayDocks(*isl);
                    refreshActiveSelection();
                    triggerForegroundTrace(*isl);
                }
            }
        }
        if (islands_.size() == 1) {
            worldModeActive_ = false;
            if (auto* onlyItem = canvas_->island(activeIslandId_)) {
                onlyItem->setPos(0, 0);
            }
            canvas_->fitActiveIsland(true);
        }
    } else if (!remainingTargets.isEmpty()) {
        worldModeActive_ = false;
        const QString nextTarget = remainingTargets.first();
        const QString id = QStringLiteral("island-1");
        nextIslandSeq_ = 2;
        IslandSession ses;
        ses.id = id;
        ses.title = workspaceMgr_->displayName(nextTarget);
        ses.targetPath = nextTarget;
        ses.settings = settings_.toIslandSettings(LangStandard::Auto);
        islands_.insert(id, ses);
        activeIslandId_ = id;
        lastActiveIslandId_ = id;
        canvas_->addOrGetIsland(id, ses.title, nextTarget);
        canvas_->setActiveIsland(id);
        switchActiveIslandTarget(nextTarget);
    } else {
        worldModeActive_ = false;
        activeIslandId_.clear();
        lastActiveIslandId_.clear();
        codeDock_->loadTargetFiles({}, {}, false);
        if (codeHeader_) {
            codeHeader_->setActiveTargetIsProject(false);
            codeHeader_->setDirty(false);
        }
        refreshActiveSelection();
    }

    onTargetsListChanged(remainingTargets);
    saveDefaultWorld();
    if (codeHeader_) {
        codeHeader_->setStatusMessage(QStringLiteral("Deleted %1").arg(deletedName), false, false);
    }
}

void MainWindow::onProjectFileRenameCommitted(const QString& oldPath, const QString& newRawName) {
    auto* isl = activeIsland();
    if (!isl || !workspaceMgr_->isProjectFolder(isl->targetPath)) return;

    autoSaveCurrentIfDirty();
    if (traceCtrl_->isRunning()) {
        traceCtrl_->cancel();
    }

    QString newPath;
    QStringList updatedSiblings;
    QString err;
    if (!workspaceMgr_->renameProjectFile(isl->targetPath, oldPath, newRawName, true, &newPath, &updatedSiblings, &err)) {
        if (codeHeader_) codeHeader_->setStatusMessage(err.isEmpty() ? QStringLiteral("Rename failed") : err, false, true);
        return;
    }

    QList<QPair<QString, QString>> siblingContents;
    siblingContents.reserve(updatedSiblings.size());
    for (const QString& sib : updatedSiblings) {
        siblingContents.push_back({sib, workspaceMgr_->readFileContent(sib)});
    }
    codeDock_->applyProjectFileRenamed(oldPath, newPath, siblingContents);
    o2AsmCache_.clear();

    if (codeHeader_) {
        const QString newName = QFileInfo(newPath).fileName();
        const QString msg = updatedSiblings.isEmpty()
            ? QStringLiteral("Renamed to %1").arg(newName)
            : QStringLiteral("Renamed to %1 (%2 #include%3 updated)")
                  .arg(newName)
                  .arg(updatedSiblings.size())
                  .arg(updatedSiblings.size() == 1 ? "" : "s");
        codeHeader_->setStatusMessage(msg, false, false);
    }
}

void MainWindow::onProjectFileAddCommitted(const QString& newRawName) {
    auto* isl = activeIsland();
    if (!isl || !workspaceMgr_->isProjectFolder(isl->targetPath)) return;

    autoSaveCurrentIfDirty();
    QString createdPath;
    QString err;
    if (!workspaceMgr_->createProjectFile(isl->targetPath, newRawName, &createdPath, &err)) {
        if (codeHeader_) codeHeader_->setStatusMessage(err.isEmpty() ? QStringLiteral("Create failed") : err, false, true);
        return;
    }

    codeDock_->applyProjectFileAdded(createdPath, workspaceMgr_->readFileContent(createdPath));
    o2AsmCache_.clear();
    if (codeHeader_) {
        codeHeader_->setStatusMessage(QStringLiteral("Added %1").arg(QFileInfo(createdPath).fileName()), false, false);
    }
}

void MainWindow::onProjectFileDeleteConfirmed(const QString& filePath) {
    auto* isl = activeIsland();
    if (!isl || !workspaceMgr_->isProjectFolder(isl->targetPath)) return;

    autoSaveCurrentIfDirty();
    if (traceCtrl_->isRunning()) {
        traceCtrl_->cancel();
    }

    const QString deletedName = QFileInfo(filePath).fileName();
    QString err;
    if (!workspaceMgr_->deleteProjectFile(isl->targetPath, filePath, &err)) {
        if (codeHeader_) codeHeader_->setStatusMessage(err.isEmpty() ? QStringLiteral("Delete failed") : err, false, true);
        return;
    }

    codeDock_->applyProjectFileRemoved(filePath);
    o2AsmCache_.clear();
    if (codeHeader_) {
        codeHeader_->setStatusMessage(QStringLiteral("Deleted %1").arg(deletedName), false, false);
    }
}

} // namespace cviz
