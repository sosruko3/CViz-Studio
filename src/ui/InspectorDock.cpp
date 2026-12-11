#include "ui/InspectorDock.hpp"
#include "ui/ThemeColor.hpp"

#include <QFont>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QScrollBar>
#include <QSplitter>
#include <QStyle>
#include <QVBoxLayout>
#include <algorithm>

namespace cviz {

namespace {

QString compactAddrTag(const std::string& addr) {
    if (addr.empty()) return {};
    const QString s = QString::fromStdString(addr);
    if (s.startsWith("0x", Qt::CaseInsensitive) && s.size() > 8) {
        return "0x.." + s.right(4);
    }
    return s;
}

} // namespace

InspectorDock::InspectorDock(QWidget* parent)
    : QWidget(parent) {
    setObjectName("InspectorDock");
    setupUi();
}

void InspectorDock::setupUi() {
    auto* outerLay = new QVBoxLayout(this);
    outerLay->setContentsMargins(0, 0, 0, 0);
    outerLay->setSpacing(0);

    auto* container = new QFrame(this);
    container->setObjectName("DockContainer");
    outerLay->addWidget(container);
    auto* rootLay = new QVBoxLayout(container);
    rootLay->setContentsMargins(0, 0, 0, 0);
    rootLay->setSpacing(0);

    // Compact step metadata bar (no duplicate panel title)
    auto* hdr = new QFrame(container);
    hdr->setObjectName("PanelHeaderBar");
    auto* hdrLay = new QHBoxLayout(hdr);
    hdrLay->setContentsMargins(8, 3, 8, 3);
    auto* stackMeta = new QLabel("Frame", hdr);
    stackMeta->setObjectName("MutedLabel");
    metaLbl_ = new QLabel("", hdr);
    metaLbl_->setObjectName("AccentLabel");
    hdrLay->addWidget(stackMeta);
    hdrLay->addStretch(1);
    hdrLay->addWidget(metaLbl_);
    rootLay->addWidget(hdr);

    // Alert banner
    alertBanner_ = new QFrame(container);
    alertBanner_->setObjectName("BannerAlertDanger");
    auto* alLay = new QVBoxLayout(alertBanner_);
    alLay->setContentsMargins(8, 5, 8, 5);
    alertTitle_ = new QLabel(alertBanner_);
    alertTitle_->setStyleSheet("font-weight: 700;");
    alertBody_ = new QLabel(alertBanner_);
    alertBody_->setWordWrap(true);
    alLay->addWidget(alertTitle_);
    alLay->addWidget(alertBody_);
    alertBanner_->hide();
    rootLay->addWidget(alertBanner_);

    QFont mono("JetBrains Mono", 9);
    mono.setStyleHint(QFont::Monospace);

    // Single non-nested vertical QSplitter: Call Stack + Variables + Collapsible Console
    split_ = new QSplitter(Qt::Vertical, container);
    split_->setChildrenCollapsible(false);

    // 1. Call Stack pane (stackTitle locked fixed height; stackList_ expands on splitter drag)
    auto* stackPane = new QWidget(split_);
    stackPane->setObjectName("DockBody");
    auto* stackLay = new QVBoxLayout(stackPane);
    stackLay->setContentsMargins(8, 6, 8, 4);
    stackLay->setSpacing(3);
    auto* stackTitle = new QLabel("CALL STACK", stackPane);
    stackTitle->setObjectName("MutedLabel");
    stackTitle->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    stackList_ = new QListWidget(stackPane);
    stackList_->setFont(mono);
    stackList_->setMinimumHeight(28);
    stackList_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    stackLay->addWidget(stackTitle);
    stackLay->addWidget(stackList_, 1);

    // 2. Variables pane (2 clean columns: Name | Value, primary vertical stretch)
    auto* varsPane = new QWidget(split_);
    varsPane->setObjectName("DockBody");
    auto* varsLay = new QVBoxLayout(varsPane);
    varsLay->setContentsMargins(8, 4, 8, 4);
    varsLay->setSpacing(4);

    auto* varsHdrLay = new QHBoxLayout();
    varsHdrLay->setContentsMargins(0, 0, 0, 0);
    varsTitle_ = new QLabel("VARIABLES", varsPane);
    varsTitle_->setObjectName("MutedLabel");
    btnVarAddrs_ = new QPushButton("&Addr", varsPane);
    btnVarAddrs_->setCheckable(true);
    btnVarAddrs_->setChecked(showVarAddresses_);
    btnVarAddrs_->setToolTip("Show compact variable stack addresses (&var) inside Name column");
    btnVarAddrs_->setFixedHeight(20);
    varsHdrLay->addWidget(varsTitle_, 1);
    varsHdrLay->addWidget(btnVarAddrs_);

    varsTable_ = new QTableWidget(0, 2, varsPane);
    varsTable_->setHorizontalHeaderLabels({"Name", "Value"});
    varsTable_->verticalHeader()->setVisible(false);
    varsTable_->verticalHeader()->setDefaultSectionSize(22);
    varsTable_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Interactive);
    varsTable_->horizontalHeader()->resizeSection(0, 125);
    varsTable_->horizontalHeader()->setStretchLastSection(true);
    varsTable_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    varsTable_->setSelectionMode(QAbstractItemView::SingleSelection);
    varsTable_->setFont(mono);
    varsLay->addLayout(varsHdrLay);
    varsLay->addWidget(varsTable_, 1);

    // 3. Auto-collapsible Console pane
    auto* consolePane = new QWidget(split_);
    consolePane->setObjectName("DockBody");
    auto* conLay = new QVBoxLayout(consolePane);
    conLay->setContentsMargins(8, 2, 8, 6);
    conLay->setSpacing(4);

    btnConsoleToggle_ = new QPushButton("▸ Console (0)", consolePane);
    btnConsoleToggle_->setObjectName("ConsoleToggleBar");
    btnConsoleToggle_->setCheckable(true);
    btnConsoleToggle_->setChecked(false);
    btnConsoleToggle_->setCursor(Qt::PointingHandCursor);
    btnConsoleToggle_->setFixedHeight(22);

    consoleBox_ = new QPlainTextEdit(consolePane);
    consoleBox_->setReadOnly(true);
    consoleBox_->setFont(mono);
    consoleBox_->setMinimumHeight(48);
    consoleBox_->hide();

    conLay->addWidget(btnConsoleToggle_);
    conLay->addWidget(consoleBox_, 1);

    split_->addWidget(stackPane);
    split_->addWidget(varsPane);
    split_->addWidget(consolePane);
    split_->setStretchFactor(0, 0);
    split_->setStretchFactor(1, 1);
    split_->setStretchFactor(2, 0);
    split_->setSizes({76, 260, 28});
    rootLay->addWidget(split_, 1);

    connect(split_, &QSplitter::splitterMoved, this, [this](int, int) {
        userDraggedSplitter_ = true;
    });

    connect(stackList_, &QListWidget::currentRowChanged, this, [this](int row) {
        if (row >= 0) emit frameSelected(row);
    });
    connect(btnVarAddrs_, &QPushButton::toggled, this, [this](bool v) {
        showVarAddresses_ = v;
        emit showVarAddressesChanged(v);
        if (lastStep_) {
            renderStep(lastStep_, lastPrevStep_, lastSelectedFrameIdx_, lastTraceTruncated_);
        }
    });
    connect(btnConsoleToggle_, &QPushButton::clicked, this, [this](bool checked) {
        consoleUserPinned_ = true;
        consoleExpanded_ = checked;
        consoleBox_->setVisible(consoleExpanded_);
        if (lastStep_) {
            const int nLines = lastStep_->stdoutText.empty()
                ? 0
                : QString::fromStdString(lastStep_->stdoutText).count('\n') + 1;
            btnConsoleToggle_->setText(QString("%1 Console (%2)").arg(consoleExpanded_ ? "▾" : "▸").arg(nLines));
        }
    });
}

void InspectorDock::applyTheme(const Theme& theme) {
    theme_ = theme;
}

void InspectorDock::setShowVarAddresses(bool show) {
    if (showVarAddresses_ == show) return;
    showVarAddresses_ = show;
    btnVarAddrs_->blockSignals(true);
    btnVarAddrs_->setChecked(show);
    btnVarAddrs_->blockSignals(false);
}

void InspectorDock::renderStep(
    const TraceStep* step,
    const TraceStep* prevStep,
    int selectedFrameIdx,
    bool traceTruncated
) {
    lastStep_ = step;
    lastPrevStep_ = prevStep;
    lastSelectedFrameIdx_ = selectedFrameIdx;
    lastTraceTruncated_ = traceTruncated;
    if (!step) {
        metaLbl_->clear();
        alertBanner_->hide();
        stackList_->clear();
        varsTable_->setRowCount(0);
        consoleBox_->setPlainText("");
        if (!consoleUserPinned_) {
            consoleExpanded_ = false;
            consoleBox_->hide();
            btnConsoleToggle_->setChecked(false);
        }
        btnConsoleToggle_->setText(QString("%1 Console (0)").arg(consoleExpanded_ ? "▾" : "▸"));
        return;
    }

    if (step->event == "exit") {
        metaLbl_->setText("Exited");
    } else if (step->event == "sigsegv") {
        metaLbl_->setText("CRASH");
    } else {
        metaLbl_->setText(QString("%1() : L%2").arg(QString::fromStdString(step->func)).arg(step->line));
    }

    if (step->event == "sigsegv") {
        alertBanner_->setObjectName("BannerAlertDanger");
        alertTitle_->setText("Runtime Crash Detected");
        alertBody_->setText(QString("%1\nLocation: %2() at line %3")
                                .arg(QString::fromStdString(step->errorMsg.empty() ? "Program terminated." : step->errorMsg))
                                .arg(QString::fromStdString(step->func))
                                .arg(step->line));
        alertBanner_->style()->unpolish(alertBanner_);
        alertBanner_->style()->polish(alertBanner_);
        alertBanner_->show();
    } else if (step->event == "max_steps" || traceTruncated) {
        alertBanner_->setObjectName("BannerAlertWarn");
        alertTitle_->setText("Trace Limit Reached");
        alertBody_->setText(QString::fromStdString(
            step->errorMsg.empty() ? "Trace was truncated at maxSteps. Raise Max Steps in Settings." : step->errorMsg
        ));
        alertBanner_->style()->unpolish(alertBanner_);
        alertBanner_->style()->polish(alertBanner_);
        alertBanner_->show();
    } else {
        alertBanner_->hide();
    }

    // Call stack (auto-sized tightly to actual stack depth)
    stackList_->blockSignals(true);
    stackList_->clear();
    const int nFrames = static_cast<int>(step->stack.size());
    const int selIdx = (nFrames > 0) ? std::clamp(selectedFrameIdx, 0, nFrames - 1) : -1;
    for (int i = 0; i < nFrames; ++i) {
        const auto& fr = step->stack[static_cast<size_t>(i)];
        QString spInfo;
        if (!fr.rsp.empty()) {
            spInfo = "  rsp=" + compactAddrTag(fr.rsp);
        }
        const QString label = QString("%1()%2 L%3%4")
                                  .arg(QString::fromStdString(fr.func))
                                  .arg(i == 0 ? " •" : "")
                                  .arg(fr.line)
                                  .arg(spInfo);
        auto* item = new QListWidgetItem(label, stackList_);
        if (!fr.rsp.empty() || !fr.rbp.empty()) {
            item->setToolTip(QString("RSP=%1  RBP=%2")
                                 .arg(QString::fromStdString(fr.rsp), QString::fromStdString(fr.rbp)));
        }
    }
    if (selIdx >= 0) stackList_->setCurrentRow(selIdx);
    stackList_->blockSignals(false);

    if (!userDraggedSplitter_ && split_) {
        const auto curSizes = split_->sizes();
        if (curSizes.size() == 3) {
            const int desiredStackH = std::clamp(nFrames, 1, 4) * 22 + 34;
            const int totalTop = curSizes[0] + curSizes[1];
            const int nextVarsH = std::max(80, totalTop - desiredStackH);
            if (curSizes[0] != desiredStackH && totalTop >= desiredStackH + 80) {
                split_->setSizes({desiredStackH, nextVarsH, curSizes[2]});
            }
        }
    }

    // Variables (2 columns: Name | Value, compact &Arg badge & optional inline &Addr)
    varsTable_->setRowCount(0);
    if (selIdx >= 0) {
        const auto& fr = step->stack[static_cast<size_t>(selIdx)];
        varsTitle_->setText(QString("VARIABLES — %1()").arg(QString::fromStdString(fr.func)));

        const StackFrame* prevFrame = nullptr;
        if (prevStep) {
            for (const auto& pf : prevStep->stack) {
                if (pf.func == fr.func) {
                    prevFrame = &pf;
                    break;
                }
            }
        }

        const QColor accentCol = themeColor(theme_, "accent", QColor("#38bdf8"));
        auto appendRow = [&](bool isArg, const std::string& k, const std::string& v, const std::string& addr, bool changed) {
            const int row = varsTable_->rowCount();
            varsTable_->insertRow(row);

            QString nameText = QString::fromStdString(k);
            if (isArg) nameText = "[arg] " + nameText;
            if (showVarAddresses_ && !addr.empty()) {
                nameText += " @" + compactAddrTag(addr);
            }

            auto* nItem = new QTableWidgetItem(nameText);
            auto* vItem = new QTableWidgetItem(QString::fromStdString(v));
            if (!addr.empty()) {
                nItem->setToolTip(QString("%1  (&%2 = %3)").arg(isArg ? "arg" : "local", QString::fromStdString(k), QString::fromStdString(addr)));
            }
            vItem->setToolTip(QString::fromStdString(v));

            if (isArg) {
                nItem->setForeground(accentCol);
            }
            if (changed) {
                QColor hi = themeColor(theme_, "amber", QColor("#fbbf24"));
                hi.setAlpha(45);
                nItem->setBackground(hi);
                vItem->setBackground(hi);
            }
            if (v == "NULL") {
                vItem->setForeground(themeColor(theme_, "red", QColor("#ef4444")));
            } else if (v.rfind("0x", 0) == 0) {
                vItem->setForeground(accentCol);
            }
            varsTable_->setItem(row, 0, nItem);
            varsTable_->setItem(row, 1, vItem);
        };

        for (const auto& [k, v] : fr.args) {
            bool ch = false;
            if (prevFrame) {
                auto it = prevFrame->args.find(k);
                ch = (it != prevFrame->args.end() && it->second != v);
            }
            auto ait = fr.argAddrs.find(k);
            appendRow(true, k, v, ait != fr.argAddrs.end() ? ait->second : "", ch);
        }
        for (const auto& [k, v] : fr.locals) {
            bool ch = false;
            if (prevFrame) {
                auto it = prevFrame->locals.find(k);
                ch = (it != prevFrame->locals.end() && it->second != v);
            }
            auto lit = fr.localAddrs.find(k);
            appendRow(false, k, v, lit != fr.localAddrs.end() ? lit->second : "", ch);
        }
    } else {
        varsTitle_->setText("VARIABLES");
    }

    // Console (auto-collapses cleanly when empty unless user pinned)
    const QString out = QString::fromStdString(step->stdoutText);
    const int outLines = out.trimmed().isEmpty() ? 0 : (out.trimmed().count('\n') + 1);
    consoleBox_->setPlainText(out.isEmpty() ? "(no stdout yet)" : out);
    consoleBox_->verticalScrollBar()->setValue(consoleBox_->verticalScrollBar()->maximum());
    if (!consoleUserPinned_) {
        consoleExpanded_ = (outLines > 0);
        consoleBox_->setVisible(consoleExpanded_);
        btnConsoleToggle_->setChecked(consoleExpanded_);
    }
    btnConsoleToggle_->setText(QString("%1 Console (%2)").arg(consoleExpanded_ ? "▾" : "▸").arg(outLines));
}

} // namespace cviz
