#include "ui/ConsoleVarsDock.hpp"
#include "ui/IconFactory.hpp"
#include "ui/ThemeColor.hpp"

#include <QApplication>
#include <QClipboard>
#include <QFont>
#include <QHBoxLayout>
#include <QResizeEvent>
#include <QScrollBar>
#include <QStyle>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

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

ConsoleVarsDock::ConsoleVarsDock(QWidget* parent)
    : QWidget(parent) {
    setObjectName("ConsoleVarsDock");
    setupUi();
}

void ConsoleVarsDock::setupUi() {
    auto* outerLay = new QVBoxLayout(this);
    outerLay->setContentsMargins(0, 0, 0, 0);
    outerLay->setSpacing(0);

    auto* container = new QFrame(this);
    container->setObjectName("DockContainer");
    outerLay->addWidget(container);
    auto* rootLay = new QVBoxLayout(container);
    rootLay->setContentsMargins(0, 0, 0, 0);
    rootLay->setSpacing(0);

    // Crash / trace limit banner
    alertBanner_ = new QFrame(container);
    alertBanner_->setObjectName("BannerAlertDanger");
    auto* alLay = new QVBoxLayout(alertBanner_);
    alLay->setContentsMargins(8, 4, 8, 4);
    alLay->setSpacing(2);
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

    // Top: Console (stdout) | Bottom: Variables (single-line key = value rows)
    split_ = new QSplitter(Qt::Vertical, container);
    split_->setChildrenCollapsible(false);

    auto* consolePane = new QWidget(split_);
    consolePane->setObjectName("DockBody");
    auto* conLay = new QVBoxLayout(consolePane);
    conLay->setContentsMargins(6, 4, 6, 3);
    conLay->setSpacing(3);

    auto* conHdrLay = new QHBoxLayout();
    conHdrLay->setContentsMargins(0, 0, 0, 0);
    conHdrLay->setSpacing(4);

    btnConsoleToggle_ = new QPushButton("Console (0)", consolePane);
    btnConsoleToggle_->setObjectName("ConsoleToggleBar");
    btnConsoleToggle_->setCheckable(true);
    btnConsoleToggle_->setChecked(false);
    btnConsoleToggle_->setIconSize(QSize(12, 12));
    btnConsoleToggle_->setCursor(Qt::PointingHandCursor);
    btnConsoleToggle_->setFixedHeight(21);

    btnCopyConsole_ = new QPushButton("Copy", consolePane);
    btnCopyConsole_->setObjectName("CompactModeBtn");
    btnCopyConsole_->setIconSize(QSize(12, 12));
    btnCopyConsole_->setFixedHeight(21);
    btnCopyConsole_->setCursor(Qt::PointingHandCursor);
    btnCopyConsole_->setToolTip("Copy stdout output to clipboard");
    btnCopyConsole_->hide();

    updateIcons();

    conHdrLay->addWidget(btnConsoleToggle_, 1);
    conHdrLay->addWidget(btnCopyConsole_);

    consoleBox_ = new QPlainTextEdit(consolePane);
    consoleBox_->setReadOnly(true);
    consoleBox_->setFont(mono);
    consoleBox_->setMinimumHeight(48);
    consoleBox_->setPlaceholderText("(no stdout yet)");
    consoleBox_->hide();

    conLay->addLayout(conHdrLay);
    conLay->addWidget(consoleBox_, 1);

    auto* varsPane = new QWidget(split_);
    varsPane->setObjectName("DockBody");
    auto* varsLay = new QVBoxLayout(varsPane);
    varsLay->setContentsMargins(6, 3, 6, 6);
    varsLay->setSpacing(3);

    auto* varsHdrLay = new QHBoxLayout();
    varsHdrLay->setContentsMargins(0, 0, 0, 0);
    varsHdrLay->setSpacing(4);
    varsTitle_ = new QLabel("Locals", varsPane);
    varsTitle_->setObjectName("MutedLabel");
    btnVarAddrs_ = new QPushButton("&Addr", varsPane);
    btnVarAddrs_->setObjectName("CompactModeBtn");
    btnVarAddrs_->setCheckable(true);
    btnVarAddrs_->setChecked(showVarAddresses_);
    btnVarAddrs_->setToolTip("Show compact variable stack addresses (@0x..addr)");
    btnVarAddrs_->setFixedHeight(20);
    btnVarAddrs_->setCursor(Qt::PointingHandCursor);
    varsHdrLay->addWidget(varsTitle_, 1);
    varsHdrLay->addWidget(btnVarAddrs_);

    varsList_ = new QListWidget(varsPane);
    varsList_->setFont(mono);
    varsList_->setMinimumHeight(32);
    varsList_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Ignored);
    varsList_->setUniformItemSizes(true);
    varsList_->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    varsList_->setSelectionMode(QAbstractItemView::SingleSelection);

    varsLay->addLayout(varsHdrLay);
    varsLay->addWidget(varsList_, 1);

    split_->addWidget(consolePane);
    split_->addWidget(varsPane);
    split_->setStretchFactor(0, 0);
    split_->setStretchFactor(1, 1);
    split_->setSizes({28, 220});
    rootLay->addWidget(split_, 1);

    connect(split_, &QSplitter::splitterMoved, this, [this](int, int) {
        if (consoleExpanded_) userDraggedSplitter_ = true;
    });

    connect(btnConsoleToggle_, &QPushButton::clicked, this, [this](bool checked) {
        consoleUserPinned_ = true;
        consoleExpanded_ = checked;
        consoleBox_->setVisible(consoleExpanded_);
        btnCopyConsole_->setVisible(consoleExpanded_ && !lastOutput_.isEmpty());
        syncConsoleSplitHeight(consoleExpanded_);
        const int nLines = lastOutput_.trimmed().isEmpty() ? 0 : (lastOutput_.trimmed().count('\n') + 1);
        updateConsoleToggleLabel(nLines);
    });

    connect(btnCopyConsole_, &QPushButton::clicked, this, [this]() {
        if (auto* cb = QApplication::clipboard()) {
            cb->setText(lastOutput_);
        }
    });

    connect(btnVarAddrs_, &QPushButton::toggled, this, [this](bool v) {
        showVarAddresses_ = v;
        emit showVarAddressesChanged(v);
        if (lastStep_) {
            renderStep(lastStep_, lastPrevStep_, lastSelectedFrameIdx_, lastTraceTruncated_);
        }
    });
}

void ConsoleVarsDock::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    if (!userDraggedSplitter_) {
        syncConsoleSplitHeight(consoleExpanded_);
    }
}

void ConsoleVarsDock::updateConsoleToggleLabel(int outLines) {
    btnConsoleToggle_->setText(QString("Console (%1)").arg(outLines));
    updateIcons();
}

void ConsoleVarsDock::updateIcons() {
    const QColor fg = themeColor(theme_, "text1", QColor("#cbd5e1"));
    btnConsoleToggle_->setIcon(makeUiIcon(
        consoleExpanded_ ? UiIcon::ChevronDown : UiIcon::ChevronRight, fg, 12));
    btnCopyConsole_->setIcon(makeUiIcon(UiIcon::Copy, fg, 12));
}

void ConsoleVarsDock::syncConsoleSplitHeight(bool expanded) {
    if (!split_) return;
    const int total = std::max(140, split_->height());
    if (!expanded) {
        split_->setSizes({28, std::max(90, total - 28)});
        return;
    }
    if (userDraggedSplitter_) return;
    const int lineH = std::max(13, consoleBox_->fontMetrics().lineSpacing());
    const int docLines = static_cast<int>(std::ceil(consoleBox_->document()->size().height()));
    const int visualLines = std::max({2, lastOutLines_, docLines});
    const int desiredPane = visualLines * lineH + 40;
    const bool varsEmpty = (varsList_->count() == 0);
    const int minConsole = std::min(82, std::max(48, total / 2));
    const int maxConsole = varsEmpty
        ? std::max(minConsole, (total * 75) / 100)
        : std::max(minConsole, (total * 45) / 100);
    const int desiredConsole = std::clamp(desiredPane, minConsole, maxConsole);
    split_->setSizes({desiredConsole, std::max(44, total - desiredConsole)});
}

void ConsoleVarsDock::applyTheme(const Theme& theme) {
    theme_ = theme;
    updateIcons();
    if (lastStep_) {
        renderStep(lastStep_, lastPrevStep_, lastSelectedFrameIdx_, lastTraceTruncated_);
    }
}

void ConsoleVarsDock::setShowVarAddresses(bool show) {
    if (showVarAddresses_ == show) return;
    showVarAddresses_ = show;
    btnVarAddrs_->blockSignals(true);
    btnVarAddrs_->setChecked(show);
    btnVarAddrs_->blockSignals(false);
}

void ConsoleVarsDock::renderStep(
    const TraceStep* step,
    const TraceStep* prevStep,
    int selectedFrameIdx,
    bool traceTruncated
) {
    lastStep_ = step;
    lastPrevStep_ = prevStep;
    lastSelectedFrameIdx_ = selectedFrameIdx;
    lastTraceTruncated_ = traceTruncated;

    varsList_->clear();
    if (!step) {
        alertBanner_->hide();
        varsTitle_->setText("Locals");
        lastOutput_.clear();
        lastOutLines_ = 0;
        lastVarsEmpty_ = true;
        consoleBox_->clear();
        if (!consoleUserPinned_) {
            consoleExpanded_ = false;
            consoleBox_->hide();
            btnConsoleToggle_->setChecked(false);
            syncConsoleSplitHeight(false);
        }
        btnCopyConsole_->hide();
        updateConsoleToggleLabel(0);
        return;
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

    // Console text (top) — populate variables first so splitter sizing knows if Locals is empty
    const QString out = QString::fromStdString(step->stdoutText);
    const int outLines = out.trimmed().isEmpty() ? 0 : (out.trimmed().count('\n') + 1);
    if (out != lastOutput_) {
        lastOutput_ = out;
        consoleBox_->setPlainText(out);
        consoleBox_->verticalScrollBar()->setValue(consoleBox_->verticalScrollBar()->maximum());
    }

    // Variables (bottom): compact single-line key = value rows
    const int nFrames = static_cast<int>(step->stack.size());
    const int selIdx = (nFrames > 0) ? std::clamp(selectedFrameIdx, 0, nFrames - 1) : -1;
    if (selIdx < 0) {
        varsTitle_->setText("Locals");
    } else {
        const auto& fr = step->stack[static_cast<size_t>(selIdx)];
        varsTitle_->setText(QString("Locals — %1()").arg(QString::fromStdString(fr.func)));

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
        const QColor redCol = themeColor(theme_, "red", QColor("#ef4444"));
        const QColor amberHi = [&]() {
            QColor c = themeColor(theme_, "amber", QColor("#fbbf24"));
            c.setAlpha(45);
            return c;
        }();

        auto appendRow = [&](bool isArg, const std::string& k, const std::string& v, const std::string& addr, bool changed) {
            QString keyPart = QString::fromStdString(k);
            if (isArg) keyPart = "[arg] " + keyPart;
            if (showVarAddresses_ && !addr.empty()) {
                keyPart += " @" + compactAddrTag(addr);
            }
            const QString valPart = QString::fromStdString(v);
            auto* item = new QListWidgetItem(QString("%1 = %2").arg(keyPart, valPart), varsList_);

            QString tip = QString("%1 %2 = %3").arg(isArg ? "arg" : "local", QString::fromStdString(k), valPart);
            if (!addr.empty()) {
                tip += QString("\n&%1 = %2").arg(QString::fromStdString(k), QString::fromStdString(addr));
            }
            item->setToolTip(tip);

            if (changed) {
                item->setBackground(amberHi);
            }
            if (v == "NULL") {
                item->setForeground(redCol);
            } else if (isArg || v.rfind("0x", 0) == 0) {
                item->setForeground(accentCol);
            }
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
    }

    const bool varsEmpty = (varsList_->count() == 0);
    bool toggledExpand = false;
    if (!consoleUserPinned_) {
        const bool nextExp = (outLines > 0);
        if (consoleExpanded_ != nextExp) {
            consoleExpanded_ = nextExp;
            consoleBox_->setVisible(nextExp);
            btnConsoleToggle_->setChecked(nextExp);
            toggledExpand = true;
        }
    }
    const bool needsResync = toggledExpand ||
        (consoleExpanded_ && !userDraggedSplitter_ &&
         (outLines != lastOutLines_ || varsEmpty != lastVarsEmpty_));
    lastOutLines_ = outLines;
    lastVarsEmpty_ = varsEmpty;
    if (needsResync) {
        syncConsoleSplitHeight(consoleExpanded_);
    }
    btnCopyConsole_->setVisible(consoleExpanded_ && !out.isEmpty());
    updateConsoleToggleLabel(outLines);
}

} // namespace cviz
