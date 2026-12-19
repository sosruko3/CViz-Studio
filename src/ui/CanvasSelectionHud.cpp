#include "ui/CanvasSelectionHud.hpp"
#include "ui/IconFactory.hpp"
#include "ui/ThemeColor.hpp"

#include <QFileInfo>
#include <QHBoxLayout>

namespace cviz {

namespace {

QString shortId(const std::string& addr) {
    const QString s = QString::fromStdString(addr);
    if (s.startsWith("0x", Qt::CaseInsensitive) && s.size() > 10) {
        return "0x.." + s.right(4);
    }
    return s;
}

} // namespace

CanvasSelectionHud::CanvasSelectionHud(QWidget* parent)
    : QFrame(parent) {
    setObjectName("CanvasSelectionHud");
    setFrameShape(QFrame::NoFrame);

    auto* lay = new QHBoxLayout(this);
    lay->setContentsMargins(10, 5, 8, 5);
    lay->setSpacing(6);

    badgeDot_ = new QLabel("●", this);
    titleLbl_ = new QLabel(this);
    metaLbl_ = new QLabel(this);
    statusPill_ = new QLabel(this);

    btnPrimary_ = new QPushButton("Alloc", this);
    btnPrev_ = new QPushButton("Δ", this);
    btnNext_ = new QPushButton("Δ", this);
    btnNext_->setLayoutDirection(Qt::RightToLeft);
    btnClear_ = new QPushButton(this);

    btnPrimary_->setCursor(Qt::PointingHandCursor);
    btnPrev_->setCursor(Qt::PointingHandCursor);
    btnNext_->setCursor(Qt::PointingHandCursor);
    btnClear_->setCursor(Qt::PointingHandCursor);

    btnPrev_->setIconSize(QSize(12, 12));
    btnNext_->setIconSize(QSize(12, 12));
    btnClear_->setIconSize(QSize(12, 12));

    btnPrev_->setToolTip("Jump to previous change (Δ)");
    btnNext_->setToolTip("Jump to next change (Δ)");
    btnClear_->setToolTip("Clear selection (Esc)");
    btnClear_->setFixedWidth(26);

    setTheme(Theme{});

    lay->addWidget(badgeDot_);
    lay->addWidget(titleLbl_);
    lay->addWidget(metaLbl_, 1);
    lay->addWidget(statusPill_);
    lay->addSpacing(4);
    lay->addWidget(btnPrimary_);
    lay->addWidget(btnPrev_);
    lay->addWidget(btnNext_);
    lay->addWidget(btnClear_);

    connect(btnPrimary_, &QPushButton::clicked, this, &CanvasSelectionHud::jumpPrimaryRequested);
    connect(btnPrev_, &QPushButton::clicked, this, &CanvasSelectionHud::prevChangeRequested);
    connect(btnNext_, &QPushButton::clicked, this, &CanvasSelectionHud::nextChangeRequested);
    connect(btnClear_, &QPushButton::clicked, this, &CanvasSelectionHud::clearRequested);

    hide();
}

void CanvasSelectionHud::setTheme(const Theme& theme) {
    theme_ = theme;
    const QColor bg1 = themeColor(theme, "bg1", QColor("#111827"));
    const QColor bg2 = themeColor(theme, "bg2", QColor("#1e293b"));
    const QColor border = themeColor(theme, "accent", QColor("#38bdf8"));
    const QColor text0 = themeColor(theme, "text0", QColor("#f8fafc"));
    const QColor text2 = themeColor(theme, "text2", QColor("#94a3b8"));
    const QColor amber = themeColor(theme, "amber", QColor("#fbbf24"));

    setStyleSheet(QString(
        "#CanvasSelectionHud { background-color: %1; border: 1px solid %2; border-radius: 8px; }"
        "#CanvasSelectionHud QPushButton { background-color: %3; color: %4; border: 1px solid %5; "
        "border-radius: 5px; padding: 2px 7px; font-family: 'JetBrains Mono', monospace; font-size: 11px; }"
        "#CanvasSelectionHud QPushButton:hover { border-color: %2; }"
        "#CanvasSelectionHud QPushButton:disabled { color: %6; opacity: 0.45; }"
    ).arg(bg1.name(), border.name(), bg2.name(), text0.name(), themeColor(theme, "border").name(), text2.name()));

    badgeDot_->setStyleSheet(QString("color: %1; font-size: 11px; font-weight: bold;").arg(amber.name()));
    titleLbl_->setStyleSheet(
        QString("color: %1; font-family: 'JetBrains Mono', monospace; font-size: 11px; font-weight: 700;").arg(text0.name())
    );
    metaLbl_->setStyleSheet(
        QString("color: %1; font-family: 'JetBrains Mono', monospace; font-size: 11px;").arg(text2.name())
    );
    statusPill_->setStyleSheet(
        QString("color: %1; background-color: %2; border-radius: 4px; padding: 1px 6px; "
                "font-family: 'JetBrains Mono', monospace; font-size: 10px;")
            .arg(amber.name(), bg2.name())
    );

    btnPrev_->setIcon(makeUiIcon(UiIcon::ChevronLeft, text0, 12));
    btnNext_->setIcon(makeUiIcon(UiIcon::ChevronRight, text0, 12));
    btnClear_->setIcon(makeUiIcon(UiIcon::Close, text0, 12));
}

void CanvasSelectionHud::updateButtonStates(
    const std::vector<int>& steps,
    int currentStep,
    int primaryStep,
    const QString& primaryLabel,
    const QString& primaryTip
) {
    btnPrimary_->setText(primaryLabel);
    btnPrimary_->setToolTip(primaryTip);
    btnPrimary_->setEnabled(primaryStep >= 0);

    bool hasPrev = false;
    bool hasNext = false;
    for (int s : steps) {
        if (s < currentStep) hasPrev = true;
        if (s > currentStep) {
            hasNext = true;
            break;
        }
    }
    btnPrev_->setEnabled(hasPrev);
    btnNext_->setEnabled(hasNext);
}

void CanvasSelectionHud::setNodeSelection(
    const NodeHistory& history,
    int currentStep,
    bool presentInStep,
    const QString& valuePreview,
    const QStringList& incomingRefs
) {
    active_ = true;
    badgeDot_->setText("●");

    QString title = shortId(history.addr);
    if (!valuePreview.isEmpty()) {
        title += " | " + valuePreview;
    } else if (!history.typeName.empty()) {
        title += " (" + QString::fromStdString(history.typeName) + ")";
    }
    titleLbl_->setText(title);

    QStringList meta;
    if (history.allocStep >= 0) {
        meta << QString("Alloc #%1").arg(history.allocStep + 1);
    }
    meta << QString("%1Δ").arg(history.changeSteps.size());
    if (!incomingRefs.isEmpty()) {
        const QStringList sub = incomingRefs.mid(0, 2);
        QString inText = "In: " + sub.join(", ");
        if (incomingRefs.size() > 2) inText += "…";
        meta << inText;
    }
    metaLbl_->setText(meta.join(" • "));

    if (presentInStep) {
        statusPill_->hide();
    } else if (history.allocStep >= 0 && currentStep < history.allocStep) {
        statusPill_->setText("not yet created");
        statusPill_->show();
    } else if (history.freeStep >= 0 && currentStep >= history.freeStep) {
        statusPill_->setText(QString("freed #%1").arg(history.freeStep + 1));
        statusPill_->show();
    } else {
        statusPill_->setText("absent here");
        statusPill_->show();
    }

    QString allocTip = "Jump to allocation step";
    if (history.allocStep >= 0) {
        const QString base = history.allocFile.empty() ? QString() : QFileInfo(QString::fromStdString(history.allocFile)).fileName();
        allocTip = QString("Jump to creation Step #%1%2")
                       .arg(history.allocStep + 1)
                       .arg(base.isEmpty() ? QString() : QString(" (%1:%2)").arg(base).arg(history.allocLine));
    }
    updateButtonStates(history.changeSteps, currentStep, history.allocStep, "Alloc", allocTip);

    adjustSize();
    show();
    raise();
}

void CanvasSelectionHud::setEdgeSelection(
    const EdgeHistory& history,
    int currentStep,
    bool presentInStep
) {
    active_ = true;
    badgeDot_->setText("↗");

    const QString lbl = history.key.label.empty() ? QStringLiteral("ptr") : QString::fromStdString(history.key.label);
    titleLbl_->setText(QString("%1: %2 → %3")
                           .arg(lbl, shortId(history.key.from), shortId(history.key.to)));

    QStringList meta;
    if (history.lastWiredStep >= 0) {
        const QString base = history.lastWiredFile.empty() ? QString() : QFileInfo(QString::fromStdString(history.lastWiredFile)).fileName();
        meta << QString("Wired #%1%2")
                    .arg(history.lastWiredStep + 1)
                    .arg(base.isEmpty() ? QString() : QString(" (%1:%2)").arg(base).arg(history.lastWiredLine));
    }
    meta << QString("%1 rewire%2").arg(history.rewireSteps.size()).arg(history.rewireSteps.size() == 1 ? "" : "s");
    metaLbl_->setText(meta.join(" • "));

    if (presentInStep) {
        statusPill_->hide();
    } else {
        statusPill_->setText("not active here");
        statusPill_->show();
    }

    const QString wiredTip = history.lastWiredStep >= 0
                                 ? QString("Jump to wired Step #%1").arg(history.lastWiredStep + 1)
                                 : QStringLiteral("Jump to wired step");
    updateButtonStates(history.rewireSteps, currentStep, history.lastWiredStep, "Wired", wiredTip);

    adjustSize();
    show();
    raise();
}

void CanvasSelectionHud::clear() {
    active_ = false;
    hide();
}

} // namespace cviz
