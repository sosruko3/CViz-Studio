#include "ui/MainWindow.hpp"

#include <QDir>
#include <QFile>
#include <QFileDialog>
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

void MainWindow::onPinToWorldClicked() {
    const QString curTarget = codeHeader_->currentTargetPath();
    if (curTarget.isEmpty()) return;

    worldModeActive_ = true;

    QString targetToPin = curTarget;
    const QStringList allTargets = workspaceMgr_->listTargets();
    for (const QString& t : allTargets) {
        bool already = false;
        for (const auto& s : islands_) {
            if (s.targetPath == t) {
                already = true;
                break;
            }
        }
        if (!already) {
            targetToPin = t;
            break;
        }
    }

    const QString newId = QString("island-%1").arg(nextIslandSeq_++);
    const QPointF pos = canvas_->suggestNextIslandPos();

    IslandSession ses;
    ses.id = newId;
    ses.title = workspaceMgr_->displayName(targetToPin);
    ses.targetPath = targetToPin;
    ses.pendingAutoSelect = true;
    islands_.insert(newId, ses);

    auto* item = canvas_->addOrGetIsland(newId, ses.title, targetToPin);
    item->setPos(pos);
    item->setFrameSize(QSizeF(580.0, 400.0));
    item->setContentZoom(1.0, true);

    onIslandSelected(newId);
    canvas_->fitActiveIsland(true);
    saveDefaultWorld();
}

void MainWindow::onIslandSelected(const QString& islandId) {
    if (!islands_.contains(islandId)) return;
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

} // namespace cviz
