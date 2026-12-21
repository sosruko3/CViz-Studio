#include "ui/CallStackDock.hpp"

#include <QFont>
#include <QFrame>
#include <QHBoxLayout>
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

CallStackDock::CallStackDock(QWidget* parent)
    : QWidget(parent) {
    setObjectName("CallStackDock");
    setupUi();
}

void CallStackDock::setupUi() {
    auto* outerLay = new QVBoxLayout(this);
    outerLay->setContentsMargins(0, 0, 0, 0);
    outerLay->setSpacing(0);

    auto* container = new QFrame(this);
    container->setObjectName("DockContainer");
    outerLay->addWidget(container);
    auto* rootLay = new QVBoxLayout(container);
    rootLay->setContentsMargins(0, 0, 0, 0);
    rootLay->setSpacing(0);

    auto* hdr = new QFrame(container);
    hdr->setObjectName("PanelHeaderBar");
    auto* hdrLay = new QHBoxLayout(hdr);
    hdrLay->setContentsMargins(8, 3, 8, 3);
    hdrLay->setSpacing(6);

    depthLbl_ = new QLabel("0 frames", hdr);
    depthLbl_->setObjectName("MutedLabel");
    metaLbl_ = new QLabel("", hdr);
    metaLbl_->setObjectName("AccentLabel");
    hdrLay->addWidget(depthLbl_);
    hdrLay->addStretch(1);
    hdrLay->addWidget(metaLbl_);
    rootLay->addWidget(hdr);

    QFont mono("JetBrains Mono", 9);
    mono.setStyleHint(QFont::Monospace);

    auto* body = new QWidget(container);
    body->setObjectName("DockBody");
    auto* bodyLay = new QVBoxLayout(body);
    bodyLay->setContentsMargins(6, 4, 6, 6);
    bodyLay->setSpacing(0);

    stackList_ = new QListWidget(body);
    stackList_->setFont(mono);
    stackList_->setUniformItemSizes(true);
    bodyLay->addWidget(stackList_, 1);
    rootLay->addWidget(body, 1);

    connect(stackList_, &QListWidget::currentRowChanged, this, [this](int row) {
        if (row >= 0) emit frameSelected(row);
    });
}

void CallStackDock::applyTheme(const Theme& theme) {
    theme_ = theme;
}

void CallStackDock::renderStep(const TraceStep* step, int selectedFrameIdx) {
    stackList_->blockSignals(true);
    stackList_->clear();
    if (!step) {
        depthLbl_->setText("0 frames");
        metaLbl_->clear();
        stackList_->blockSignals(false);
        return;
    }

    if (step->event == "exit") {
        metaLbl_->setText("Exited");
    } else if (step->event == "sigsegv") {
        metaLbl_->setText("CRASH");
    } else {
        metaLbl_->setText(QString("%1() : L%2").arg(QString::fromStdString(step->func)).arg(step->line));
    }

    const int nFrames = static_cast<int>(step->stack.size());
    depthLbl_->setText(QString("%1 frame%2").arg(nFrames).arg(nFrames == 1 ? "" : "s"));
    const int selIdx = (nFrames > 0) ? std::clamp(selectedFrameIdx, 0, nFrames - 1) : -1;

    const bool isArm64 = step->registers.find("pc") != step->registers.end() ||
                         step->registers.find("x29") != step->registers.end();
    const QString spPrefix = isArm64 ? QStringLiteral("  sp=") : QStringLiteral("  rsp=");
    const QString spTipLabel = isArm64 ? QStringLiteral("SP=%1  FP=%2") : QStringLiteral("RSP=%1  RBP=%2");

    for (int i = 0; i < nFrames; ++i) {
        const auto& fr = step->stack[static_cast<size_t>(i)];
        QString spInfo;
        if (!fr.rsp.empty()) {
            spInfo = spPrefix + compactAddrTag(fr.rsp);
        }
        const QString label = QString("%1()%2 L%3%4")
                                  .arg(QString::fromStdString(fr.func))
                                  .arg(i == 0 ? " •" : "")
                                  .arg(fr.line)
                                  .arg(spInfo);
        auto* item = new QListWidgetItem(label, stackList_);
        if (!fr.rsp.empty() || !fr.rbp.empty()) {
            item->setToolTip(spTipLabel
                                 .arg(QString::fromStdString(fr.rsp), QString::fromStdString(fr.rbp)));
        }
    }
    if (selIdx >= 0) stackList_->setCurrentRow(selIdx);
    stackList_->blockSignals(false);
}

} // namespace cviz
