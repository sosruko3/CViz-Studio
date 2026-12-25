#include "ui/CodeHeaderBar.hpp"
#include "ui/IconFactory.hpp"
#include "ui/ThemeColor.hpp"

#include <QHBoxLayout>
#include <QMenu>
#include <QStyle>

namespace cviz {

CodeHeaderBar::CodeHeaderBar(QWidget* parent)
    : QWidget(parent) {
    auto* lay = new QHBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(4);

    // Safeguard #4: compact minimum contents length so long names never push buttons out
    fileCombo_ = new QComboBox(this);
    fileCombo_->setObjectName("CodeFileCombo");
    fileCombo_->setMinimumWidth(86);
    fileCombo_->setMinimumContentsLength(8);
    fileCombo_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    fileCombo_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    fileCombo_->setFixedHeight(28);
    fileCombo_->setToolTip("Active C / C++ file or multi-file project (right-click to rename or delete)");
    fileCombo_->setContextMenuPolicy(Qt::CustomContextMenu);
    lay->addWidget(fileCombo_, 1, Qt::AlignVCenter);

    renameEdit_ = new InlineNameEditor(this);
    renameEdit_->setMinimumWidth(86);
    renameEdit_->setFixedHeight(26);
    renameEdit_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    lay->addWidget(renameEdit_, 1, Qt::AlignVCenter);

    dirtyDot_ = new QLabel("●", this);
    dirtyDot_->setObjectName("DirtyDot");
    dirtyDot_->setToolTip("Unsaved changes (Ctrl+S to Save & Run)");
    dirtyDot_->hide();
    lay->addWidget(dirtyDot_, 0, Qt::AlignVCenter);

    btnRunCancel_ = new QPushButton(this);
    btnRunCancel_->setObjectName("RunIconButton");
    btnRunCancel_->setFixedSize(28, 26);
    btnRunCancel_->setIconSize(QSize(13, 13));
    btnRunCancel_->setCursor(Qt::PointingHandCursor);
    btnRunCancel_->setToolTip("Save & Run (Ctrl+S or R)");
    lay->addWidget(btnRunCancel_, 0, Qt::AlignVCenter);

    statusChip_ = new QLabel(this);
    statusChip_->setObjectName("CodeHeaderStatusChip");
    statusChip_->hide();
    lay->addWidget(statusChip_, 0, Qt::AlignVCenter);

    toastTimer_.setSingleShot(true);
    toastTimer_.setInterval(3500);
    connect(&toastTimer_, &QTimer::timeout, this, [this]() {
        statusChip_->hide();
    });

    connect(fileCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
        if (idx >= 0) emit targetSelected(fileCombo_->itemData(idx).toString());
    });
    connect(fileCombo_, &QWidget::customContextMenuRequested, this, &CodeHeaderBar::onComboContextMenu);
    connect(renameEdit_, &InlineNameEditor::committed, this, [this](const QString& newText) {
        fileCombo_->show();
        emit renameTargetCommitted(newText);
    });
    connect(renameEdit_, &InlineNameEditor::cancelled, this, [this]() {
        fileCombo_->show();
    });
    connect(btnRunCancel_, &QPushButton::clicked, this, &CodeHeaderBar::runOrCancelRequested);
}

void CodeHeaderBar::setActiveTargetIsProject(bool isProject) {
    activeIsProject_ = isProject;
}

void CodeHeaderBar::beginInlineRename(
    const QString& initialName,
    bool selectBasenameOnly,
    InlineNameEditor::Validator validator
) {
    fileCombo_->hide();
    renameEdit_->beginEdit(initialName, selectBasenameOnly, std::move(validator), {}, true);
}

bool CodeHeaderBar::cancelInlineRename() {
    if (renameEdit_ && renameEdit_->isEditing()) {
        renameEdit_->cancelEdit();
        fileCombo_->show();
        return true;
    }
    return false;
}

void CodeHeaderBar::onComboContextMenu(const QPoint& pos) {
    if (fileCombo_->count() <= 0 || currentTargetPath().isEmpty()) return;
    const QString label = fileCombo_->currentText();

    QMenu menu(this);
    auto* actRename = menu.addAction(QStringLiteral("Rename %1").arg(label));
    connect(actRename, &QAction::triggered, this, &CodeHeaderBar::renameTargetRequested);

    if (activeIsProject_) {
        auto* actAdd = menu.addAction(QStringLiteral("New File in Project"));
        connect(actAdd, &QAction::triggered, this, &CodeHeaderBar::addProjectFileRequested);
    }

    menu.addSeparator();
    auto* actDelete = menu.addAction(QStringLiteral("Delete %1 from Workspace").arg(label));
    connect(actDelete, &QAction::triggered, this, &CodeHeaderBar::deleteTargetRequested);
    menu.exec(fileCombo_->mapToGlobal(pos));
}

void CodeHeaderBar::setTargets(const QList<QPair<QString, QString>>& displayAndPath, const QString& activePath) {
    fileCombo_->blockSignals(true);
    fileCombo_->clear();
    for (const auto& [disp, path] : displayAndPath) {
        fileCombo_->addItem(disp, path);
    }
    const int idx = fileCombo_->findData(activePath);
    if (idx >= 0) fileCombo_->setCurrentIndex(idx);
    fileCombo_->blockSignals(false);
}

QString CodeHeaderBar::currentTargetPath() const {
    return fileCombo_->currentData().toString();
}

void CodeHeaderBar::setDirty(bool dirty) {
    dirty_ = dirty;
    dirtyDot_->setVisible(dirty);
    if (!running_) {
        btnRunCancel_->setToolTip(dirty ? "Save & Run (Ctrl+S or R)" : "Run trace (Ctrl+S or R)");
    }
}

void CodeHeaderBar::setRunning(bool running) {
    running_ = running;
    btnRunCancel_->setObjectName(running ? "CancelIconButton" : "RunIconButton");
    btnRunCancel_->setToolTip(
        running ? "Cancel active trace"
                : (dirty_ ? "Save & Run (Ctrl+S or R)" : "Run trace (Ctrl+S or R)")
    );
    btnRunCancel_->style()->unpolish(btnRunCancel_);
    btnRunCancel_->style()->polish(btnRunCancel_);
    updateIcons();
}

void CodeHeaderBar::setStatusMessage(const QString& text, bool persistent, bool isError) {
    toastTimer_.stop();
    statusError_ = isError;
    if (text.isEmpty()) {
        statusChip_->hide();
        return;
    }
    statusChip_->setText(text);
    updateStatusStyle();
    statusChip_->show();
    if (!persistent) {
        toastTimer_.start();
    }
}

void CodeHeaderBar::applyTheme(const Theme& theme) {
    theme_ = theme;
    if (renameEdit_) renameEdit_->applyTheme(theme);
    updateIcons();
    updateStatusStyle();
}

void CodeHeaderBar::updateStatusStyle() {
    const QColor bg = themeColor(theme_, "bg1", QColor("#111827"));
    const QColor border = statusError_ ? themeColor(theme_, "red", QColor("#ef4444"))
                                       : themeColor(theme_, "border", QColor("#334155"));
    const QColor fg = statusError_ ? themeColor(theme_, "red", QColor("#ef4444"))
                                   : themeColor(theme_, "text2", QColor("#94a3b8"));
    statusChip_->setStyleSheet(QString(
        "QLabel#CodeHeaderStatusChip { background-color: %1; border: 1px solid %2; border-radius: 4px; "
        "color: %3; padding: 1px 6px; font-family: 'JetBrains Mono', monospace; font-size: 10px; }"
    ).arg(bg.name(), border.name(), fg.name()));
}

void CodeHeaderBar::updateIcons() {
    const QColor fgRun = themeOnColor(theme_, "onAccentStrong", themeColor(theme_, "accentStrong", QColor("#0284c7")));

    btnRunCancel_->setIcon(
        running_ ? makeUiIcon(UiIcon::Stop, themeColor(theme_, "text0", fgRun), 13)
                 : makeUiIcon(UiIcon::Play, fgRun, 13)
    );
}

} // namespace cviz
