#include "ui/MainWindow.hpp"
#include "core/ColorRules.hpp"
#include "core/VirtualSceneBuilder.hpp"

#include <QSet>
#include <algorithm>

namespace cviz {

namespace {

AppSettings effectiveIslandSettings(const AppSettings& globalSettings, const IslandSettings& islSettings) {
    AppSettings eff = globalSettings;
    eff.applyIslandSettings(islSettings);
    return eff;
}

QString buildNodeValuePreview(const GraphData& graph, const std::string& addr, const std::string& primaryPref) {
    const auto nit = graph.nodes.find(addr);
    if (nit == graph.nodes.end() || nit->second.fields.empty()) return {};

    if (auto pk = resolvePrimaryField(nit->second, primaryPref)) {
        if (auto pv = nit->second.findField(*pk)) {
            return QString::fromStdString(*pk + "=" + *pv);
        }
    }
    const auto& [fk, fv] = nit->second.fields.front();
    return QString::fromStdString(fk + "=" + fv);
}

QStringList buildIncomingRefs(
    const TraceStep* curStep,
    const AppSettings& settings,
    const std::string& addr,
    const SelectionHighlight& hl
) {
    QStringList refs;
    QSet<QString> seen;

    if (curStep) {
        if (auto vs = buildVirtualScene(*curStep, settings)) {
            if (auto pit = vs->pointers.find(addr); pit != vs->pointers.end()) {
                for (const auto& tag : pit->second) {
                    const QString qtag = QString::fromStdString(tag);
                    if (!seen.contains(qtag)) {
                        seen.insert(qtag);
                        refs << qtag;
                    }
                }
            }
        } else if (auto pit = curStep->pointers.find(addr); pit != curStep->pointers.end()) {
            for (const auto& tag : pit->second) {
                const QString qtag = QString::fromStdString(tag);
                if (!seen.contains(qtag)) {
                    seen.insert(qtag);
                    refs << qtag;
                }
            }
        }
    }

    for (const auto& inc : hl.incomingLabels) {
        const QString qinc = QString::fromStdString(inc);
        if (!seen.contains(qinc)) {
            seen.insert(qinc);
            refs << qinc;
        }
    }
    return refs;
}

} // namespace

void MainWindow::setupSelectionConnections() {
    connect(canvas_, &WorldCanvasView::nodeClicked, this, &MainWindow::onNodeClicked);
    connect(canvas_, &WorldCanvasView::nodeDoubleClicked, this, &MainWindow::onNodeDoubleClicked);
    connect(canvas_, &WorldCanvasView::edgeClicked, this, &MainWindow::onEdgeClicked);
    connect(canvas_, &WorldCanvasView::edgeDoubleClicked, this, &MainWindow::onEdgeDoubleClicked);
    connect(canvas_, &WorldCanvasView::selectionCleared, this, &MainWindow::onSelectionCleared);

    if (auto* hud = canvas_->selectionHud()) {
        connect(hud, &CanvasSelectionHud::jumpPrimaryRequested, this, &MainWindow::jumpSelectionPrimary);
        connect(hud, &CanvasSelectionHud::prevChangeRequested, this, [this]() { jumpSelectionChange(-1); });
        connect(hud, &CanvasSelectionHud::nextChangeRequested, this, [this]() { jumpSelectionChange(1); });
        connect(hud, &CanvasSelectionHud::clearRequested, this, [this]() { onSelectionCleared(activeIslandId_); });
    }
}

void MainWindow::onNodeClicked(const QString& islandId, const QString& nodeAddr, const QString& structName) {
    if (!structName.isEmpty()) {
        structXRayDock_->selectStruct(structName);
    }

    auto it = islands_.find(islandId);
    if (it == islands_.end() || !it->trace.has_value()) return;
    IslandSession& isl = it.value();

    const std::string addrStd = nodeAddr.toStdString();
    if (isl.selection.has_value() && !isl.selection->isEdge && isl.selection->nodeAddr == addrStd) {
        isl.selection.reset();
        refreshActiveSelection();
        return;
    }

    const AppSettings eff = effectiveIslandSettings(settings_, isl.settings);
    auto hist = TraceHistoryAnalyzer::analyzeNodeHistory(*isl.trace, eff, addrStd, isl.stepIndex);
    if (!hist.has_value()) {
        isl.selection.reset();
        refreshActiveSelection();
        return;
    }

    IslandSession::IslandSelection sel;
    sel.isEdge = false;
    sel.nodeAddr = addrStd;
    sel.nodeHistory = std::move(hist);
    isl.selection = std::move(sel);
    refreshActiveSelection();
}

void MainWindow::onNodeDoubleClicked(const QString& islandId, const QString& nodeAddr) {
    auto it = islands_.find(islandId);
    if (it == islands_.end() || !it->trace.has_value()) return;
    IslandSession& isl = it.value();

    const std::string addrStd = nodeAddr.toStdString();
    const AppSettings eff = effectiveIslandSettings(settings_, isl.settings);
    auto hist = TraceHistoryAnalyzer::analyzeNodeHistory(*isl.trace, eff, addrStd, isl.stepIndex);
    if (!hist.has_value()) return;

    IslandSession::IslandSelection sel;
    sel.isEdge = false;
    sel.nodeAddr = addrStd;
    sel.nodeHistory = hist;
    isl.selection = std::move(sel);

    int targetStep = hist->allocStep;
    if (targetStep >= 0 && isl.stepIndex == targetStep && hist->changeSteps.size() > 1) {
        targetStep = hist->changeSteps.back();
    }
    if (targetStep >= 0 && targetStep != isl.stepIndex) {
        setStepIndex(targetStep, true);
    } else {
        refreshActiveSelection();
    }
}

void MainWindow::onEdgeClicked(const QString& islandId, const QString& from, const QString& label, const QString& to) {
    auto it = islands_.find(islandId);
    if (it == islands_.end() || !it->trace.has_value()) return;
    IslandSession& isl = it.value();

    const EdgeKey key{from.toStdString(), label.toStdString(), to.toStdString()};
    if (isl.selection.has_value() && isl.selection->isEdge && isl.selection->edge == key) {
        isl.selection.reset();
        refreshActiveSelection();
        return;
    }

    const AppSettings eff = effectiveIslandSettings(settings_, isl.settings);
    EdgeHistory eh = TraceHistoryAnalyzer::analyzeEdgeHistory(
        *isl.trace, eff, key.from, key.label, key.to, isl.stepIndex
    );

    IslandSession::IslandSelection sel;
    sel.isEdge = true;
    sel.edge = key;
    sel.edgeHistory = std::move(eh);
    isl.selection = std::move(sel);
    refreshActiveSelection();
}

void MainWindow::onEdgeDoubleClicked(const QString& islandId, const QString& from, const QString& label, const QString& to) {
    auto it = islands_.find(islandId);
    if (it == islands_.end() || !it->trace.has_value()) return;
    IslandSession& isl = it.value();

    const EdgeKey key{from.toStdString(), label.toStdString(), to.toStdString()};
    const AppSettings eff = effectiveIslandSettings(settings_, isl.settings);
    EdgeHistory eh = TraceHistoryAnalyzer::analyzeEdgeHistory(
        *isl.trace, eff, key.from, key.label, key.to, isl.stepIndex
    );

    IslandSession::IslandSelection sel;
    sel.isEdge = true;
    sel.edge = key;
    sel.edgeHistory = eh;
    isl.selection = std::move(sel);

    const int targetStep = eh.lastWiredStep;
    if (targetStep >= 0 && targetStep != isl.stepIndex) {
        setStepIndex(targetStep, true);
    } else {
        refreshActiveSelection();
    }
}

void MainWindow::onSelectionCleared(const QString& islandId) {
    const QString targetId = islandId.isEmpty() ? activeIslandId_ : islandId;
    auto it = islands_.find(targetId);
    if (it == islands_.end() || !it->selection.has_value()) return;
    it->selection.reset();
    refreshActiveSelection();
}

void MainWindow::refreshActiveSelection() {
    auto* isl = activeIsland();
    auto* hud = canvas_->selectionHud();
    auto* mp = canvas_->miniPlayer();
    if (!isl || !isl->selection.has_value() || !isl->trace.has_value() || isl->trace->steps.empty()) {
        if (isl) {
            if (auto* item = canvas_->island(isl->id)) {
                item->setSelectionHighlight(std::nullopt);
            }
        }
        if (hud) hud->clear();
        if (mp) mp->setStepMarkers({});
        return;
    }

    auto* item = canvas_->island(isl->id);
    if (!item) {
        if (hud) hud->clear();
        if (mp) mp->setStepMarkers({});
        return;
    }

    const auto& sel = *isl->selection;
    const AppSettings eff = effectiveIslandSettings(settings_, isl->settings);
    const int idx = std::clamp(isl->stepIndex, 0, static_cast<int>(isl->trace->steps.size()) - 1);
    const TraceStep* curStep = &isl->trace->steps[static_cast<size_t>(idx)];

    if (!sel.isEdge && sel.nodeHistory.has_value()) {
        const SelectionHighlight hl = TraceHistoryAnalyzer::computeNodeHighlight(
            item->currentGraph(), item->currentLayout(), sel.nodeAddr
        );
        item->setSelectionHighlight(hl);
        if (hud) {
            const QString preview = buildNodeValuePreview(item->currentGraph(), sel.nodeAddr, eff.primaryField);
            const QStringList incoming = buildIncomingRefs(curStep, eff, sel.nodeAddr, hl);
            hud->setNodeSelection(*sel.nodeHistory, isl->stepIndex, hl.presentInCurrentStep, preview, incoming);
        }
        if (mp) mp->setStepMarkers(sel.nodeHistory->markers);
        return;
    }

    if (sel.isEdge && sel.edgeHistory.has_value()) {
        const SelectionHighlight hl = TraceHistoryAnalyzer::computeEdgeHighlight(
            item->currentGraph(), item->currentLayout(), sel.edge
        );
        item->setSelectionHighlight(hl);
        if (hud) {
            hud->setEdgeSelection(*sel.edgeHistory, isl->stepIndex, hl.presentInCurrentStep);
        }
        if (mp) mp->setStepMarkers(sel.edgeHistory->markers);
        return;
    }

    item->setSelectionHighlight(std::nullopt);
    if (hud) hud->clear();
    if (mp) mp->setStepMarkers({});
}

void MainWindow::reconcileSelectionAfterTrace(IslandSession& isl) {
    if (!isl.selection.has_value() || !isl.trace.has_value()) {
        isl.selection.reset();
        return;
    }
    const AppSettings eff = effectiveIslandSettings(settings_, isl.settings);
    auto& sel = *isl.selection;
    if (!sel.isEdge) {
        auto hist = TraceHistoryAnalyzer::analyzeNodeHistory(*isl.trace, eff, sel.nodeAddr, isl.stepIndex);
        if (hist.has_value()) {
            sel.nodeHistory = std::move(hist);
        } else {
            isl.selection.reset();
        }
    } else {
        EdgeHistory eh = TraceHistoryAnalyzer::analyzeEdgeHistory(
            *isl.trace, eff, sel.edge.from, sel.edge.label, sel.edge.to, isl.stepIndex
        );
        if (!eh.rewireSteps.empty()) {
            sel.edgeHistory = std::move(eh);
        } else {
            isl.selection.reset();
        }
    }
}

void MainWindow::jumpSelectionPrimary() {
    auto* isl = activeIsland();
    if (!isl || !isl->selection.has_value()) return;
    int target = -1;
    if (!isl->selection->isEdge && isl->selection->nodeHistory.has_value()) {
        target = isl->selection->nodeHistory->allocStep;
    } else if (isl->selection->isEdge && isl->selection->edgeHistory.has_value()) {
        target = isl->selection->edgeHistory->lastWiredStep;
    }
    if (target >= 0) setStepIndex(target, true);
}

void MainWindow::jumpSelectionChange(int direction) {
    auto* isl = activeIsland();
    if (!isl || !isl->selection.has_value()) return;
    const std::vector<int>* steps = nullptr;
    if (!isl->selection->isEdge && isl->selection->nodeHistory.has_value()) {
        steps = &isl->selection->nodeHistory->changeSteps;
    } else if (isl->selection->isEdge && isl->selection->edgeHistory.has_value()) {
        steps = &isl->selection->edgeHistory->rewireSteps;
    }
    if (!steps || steps->empty()) return;

    int target = -1;
    if (direction < 0) {
        for (auto it = steps->rbegin(); it != steps->rend(); ++it) {
            if (*it < isl->stepIndex) {
                target = *it;
                break;
            }
        }
    } else {
        for (int s : *steps) {
            if (s > isl->stepIndex) {
                target = s;
                break;
            }
        }
    }
    if (target >= 0) setStepIndex(target, true);
}

} // namespace cviz
