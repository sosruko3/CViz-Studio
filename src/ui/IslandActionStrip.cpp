#include "ui/IslandActionStrip.hpp"
#include "ui/IconFactory.hpp"
#include "ui/ThemeColor.hpp"

#include <QActionGroup>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QStyle>
#include <QVariantMap>
#include <QWheelEvent>

namespace cviz {

namespace {

bool hasCppSuffix(const QString& name) {
    return name.endsWith(".cpp", Qt::CaseInsensitive) ||
           name.endsWith(".cc", Qt::CaseInsensitive) ||
           name.endsWith(".cxx", Qt::CaseInsensitive);
}

bool hasCSuffix(const QString& name) {
    return name.endsWith(".c", Qt::CaseInsensitive);
}

QString stripSourceExt(const QString& name) {
    for (const char* raw : {".cpp", ".cxx", ".cc", ".c"}) {
        const QLatin1StringView ext(raw);
        if (name.endsWith(ext, Qt::CaseInsensitive)) {
            return name.left(name.size() - ext.size());
        }
    }
    return name;
}

} // namespace

IslandActionStrip::IslandActionStrip(QWidget* parent)
    : QFrame(parent) {
    setObjectName("IslandActionStrip");
    setProperty("embedded", false);
    lay_ = new QHBoxLayout(this);
    lay_->setContentsMargins(6, 3, 6, 3);
    lay_->setSpacing(3);
    auto* lay = lay_;

    // Leftmost action: [+] Create / Pin new island on World Map
    btnPin_ = new QPushButton(this);
    btnPin_->setObjectName("IconToolButton");
    btnPin_->setFixedSize(28, 26);
    btnPin_->setIconSize(QSize(15, 15));
    btnPin_->setCursor(Qt::PointingHandCursor);
    btnPin_->setToolTip("New or Pin Data Structure Island onto World Map (N / Ctrl+N)");
    lay->addWidget(btnPin_, 0, Qt::AlignVCenter);

    btnRunCancel_ = new QPushButton(this);
    btnRunCancel_->setObjectName("RunIconButton");
    btnRunCancel_->setFixedSize(28, 26);
    btnRunCancel_->setIconSize(QSize(15, 15));
    btnRunCancel_->setCursor(Qt::PointingHandCursor);
    btnRunCancel_->setToolTip("Run / Save & Run trace (R)");
    btnRunCancel_->hide();
    lay->addWidget(btnRunCancel_, 0, Qt::AlignVCenter);

    runSep_ = new QFrame(this);
    runSep_->setObjectName("HeaderSeparator");
    runSep_->setFrameShape(QFrame::VLine);
    runSep_->hide();
    lay->addWidget(runSep_);

    btnMinimap_ = new QPushButton(this);
    btnMinimap_->setObjectName("IconToolButton");
    btnMinimap_->setCheckable(true);
    btnMinimap_->setChecked(true);
    btnMinimap_->setFixedSize(28, 26);
    btnMinimap_->setIconSize(QSize(15, 15));
    btnMinimap_->setCursor(Qt::PointingHandCursor);
    btnMinimap_->setToolTip("Toggle World Minimap (M) — visible when no island is active");
    lay->addWidget(btnMinimap_, 0, Qt::AlignVCenter);

    btnWorldMenu_ = new QToolButton(this);
    btnWorldMenu_->setObjectName("IconMenuButton");
    btnWorldMenu_->setFixedSize(36, 26);
    btnWorldMenu_->setIconSize(QSize(15, 15));
    btnWorldMenu_->setCursor(Qt::PointingHandCursor);
    btnWorldMenu_->setToolTip("World Map: Save As, Open, Clear");
    btnWorldMenu_->setPopupMode(QToolButton::InstantPopup);
    auto* worldMenu = new QMenu(btnWorldMenu_);
    auto* actSaveAs = worldMenu->addAction("Save World As…");
    auto* actOpen = worldMenu->addAction("Open World…");
    worldMenu->addSeparator();
    auto* actClear = worldMenu->addAction("Clear World (Single Mode)");
    btnWorldMenu_->setMenu(worldMenu);
    lay->addWidget(btnWorldMenu_, 0, Qt::AlignVCenter);

    btnViewMenu_ = new QToolButton(this);
    btnViewMenu_->setObjectName("IconMenuButton");
    btnViewMenu_->setFixedSize(36, 26);
    btnViewMenu_->setIconSize(QSize(15, 15));
    btnViewMenu_->setCursor(Qt::PointingHandCursor);
    btnViewMenu_->setToolTip("View, Inline Lenses & Layout toggles");
    btnViewMenu_->setPopupMode(QToolButton::InstantPopup);
    auto* viewMenu = new QMenu(btnViewMenu_);

    actLevels_ = viewMenu->addAction("Show Tree Levels");
    actLevels_->setCheckable(true);
    actNulls_ = viewMenu->addAction("Show NULL Pointers");
    actNulls_->setCheckable(true);
    actAddrs_ = viewMenu->addAction("Show Node Addresses");
    actAddrs_->setCheckable(true);
    actCostPills_ = viewMenu->addAction("Show Island Cost Pills");
    actCostPills_->setCheckable(true);

    viewMenu->addSeparator();
    actInlineLeaksHeat_ = viewMenu->addAction("Inline Leaks & Heat");
    actInlineLeaksHeat_->setCheckable(true);
    actAsmLineHover_ = viewMenu->addAction("ASM Gutter Hover");
    actAsmLineHover_->setCheckable(true);

    viewMenu->addSeparator();
    actPerfHud_ = viewMenu->addAction("Performance HUD (F3)");
    actPerfHud_->setCheckable(true);
    actPerfHud_->setChecked(false);
    auto* actResetWings = viewMenu->addAction("Reset Wing Layout");

    viewMenu->addSeparator();
    auto* layoutSub = viewMenu->addMenu("Layout Mode");
    auto* layoutGrp = new QActionGroup(layoutSub);
    layoutGrp->setExclusive(true);
    const QList<QPair<QString, LayoutMode>> layouts = {
        {"Auto (Smart)", LayoutMode::Auto},
        {"Binary Tree", LayoutMode::Binary},
        {"N-ary Tree", LayoutMode::Nary},
        {"Heap Tree", LayoutMode::Heap},
        {"Graph / List", LayoutMode::Graph},
        {"Array (1D)", LayoutMode::Array},
        {"Stack", LayoutMode::Stack},
        {"Queue", LayoutMode::Queue},
        {"Hash Table", LayoutMode::HashTable},
        {"Grid 2D", LayoutMode::Grid2D},
        {"Multi-Array", LayoutMode::MultiArray},
    };
    for (const auto& [label, mode] : layouts) {
        QAction* act = layoutSub->addAction(label);
        act->setCheckable(true);
        layoutGrp->addAction(act);
        layoutActions_.insert(mode, act);
        connect(act, &QAction::triggered, this, [this, mode]() {
            emit layoutModeSelected(mode);
        });
    }
    btnViewMenu_->setMenu(viewMenu);
    lay->addWidget(btnViewMenu_, 0, Qt::AlignVCenter);

    btnFullscreen_ = new QPushButton(this);
    btnFullscreen_->setObjectName("IconToolButton");
    btnFullscreen_->setCheckable(true);
    btnFullscreen_->setFixedSize(28, 26);
    btnFullscreen_->setIconSize(QSize(15, 15));
    btnFullscreen_->setCursor(Qt::PointingHandCursor);
    btnFullscreen_->setToolTip("Toggle Fullscreen (F11)");
    lay->addWidget(btnFullscreen_, 0, Qt::AlignVCenter);

    btnSettings_ = new QPushButton(this);
    btnSettings_->setObjectName("IconToolButton");
    btnSettings_->setFixedSize(28, 26);
    btnSettings_->setIconSize(QSize(15, 15));
    btnSettings_->setCursor(Qt::PointingHandCursor);
    btnSettings_->setToolTip("Settings, Language Standard & Themes");
    lay->addWidget(btnSettings_, 0, Qt::AlignVCenter);

    connect(btnRunCancel_, &QPushButton::clicked, this, &IslandActionStrip::runOrCancelRequested);
    connect(btnPin_, &QPushButton::clicked, this, &IslandActionStrip::pinIslandRequested);
    connect(btnMinimap_, &QPushButton::toggled, this, [this](bool enabled) {
        updateIcons();
        emit minimapToggled(enabled);
    });
    connect(actSaveAs, &QAction::triggered, this, &IslandActionStrip::saveWorldAsRequested);
    connect(actOpen, &QAction::triggered, this, &IslandActionStrip::openWorldRequested);
    connect(actClear, &QAction::triggered, this, &IslandActionStrip::clearWorldRequested);

    connect(actLevels_, &QAction::toggled, this, &IslandActionStrip::showLevelsToggled);
    connect(actNulls_, &QAction::toggled, this, &IslandActionStrip::showNullsToggled);
    connect(actAddrs_, &QAction::toggled, this, &IslandActionStrip::showAddressesToggled);
    connect(actCostPills_, &QAction::toggled, this, &IslandActionStrip::showCostPillsToggled);
    connect(actInlineLeaksHeat_, &QAction::toggled, this, &IslandActionStrip::inlineLeaksHeatToggled);
    connect(actAsmLineHover_, &QAction::toggled, this, &IslandActionStrip::asmLineHoverToggled);
    connect(actPerfHud_, &QAction::toggled, this, &IslandActionStrip::perfHudToggled);
    connect(actResetWings, &QAction::triggered, this, &IslandActionStrip::resetWingLayoutRequested);

    connect(btnFullscreen_, &QPushButton::toggled, this, [this](bool) { updateIcons(); });
    connect(btnFullscreen_, &QPushButton::clicked, this, &IslandActionStrip::fullscreenToggled);
    connect(btnSettings_, &QPushButton::clicked, this, &IslandActionStrip::settingsRequested);

    // Inline Spatial Creation Bar (replaces normal buttons in-place while open)
    creationContainer_ = new QWidget(this);
    auto* cLay = new QHBoxLayout(creationContainer_);
    cLay->setContentsMargins(0, 0, 0, 0);
    cLay->setSpacing(4);

    nameEdit_ = new QLineEdit(creationContainer_);
    nameEdit_->setPlaceholderText("filename.c or .cpp");
    nameEdit_->setFixedWidth(150);
    nameEdit_->setFixedHeight(26);
    nameEdit_->setToolTip("File or project name (.c → C, .cpp → C++ • Enter to create • Esc to cancel)");

    sourceCombo_ = new QComboBox(creationContainer_);
    sourceCombo_->setMinimumContentsLength(18);
    sourceCombo_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    sourceCombo_->setFixedWidth(220);
    sourceCombo_->setFixedHeight(26);
    sourceCombo_->setToolTip("Template or unpinned existing file");

    btnCreateConfirm_ = new QPushButton("Create", creationContainer_);
    btnCreateConfirm_->setObjectName("PrimaryButton");
    btnCreateConfirm_->setFixedHeight(26);
    btnCreateConfirm_->setCursor(Qt::PointingHandCursor);
    btnCreateConfirm_->setToolTip("Create & place island at preview location (Enter)");

    btnCreateCancel_ = new QPushButton(creationContainer_);
    btnCreateCancel_->setObjectName("IconToolButton");
    btnCreateCancel_->setFixedSize(26, 26);
    btnCreateCancel_->setIconSize(QSize(14, 14));
    btnCreateCancel_->setCursor(Qt::PointingHandCursor);
    btnCreateCancel_->setToolTip("Cancel creation (Esc)");

    cLay->addWidget(nameEdit_);
    cLay->addWidget(sourceCombo_);
    cLay->addWidget(btnCreateConfirm_);
    cLay->addWidget(btnCreateCancel_);
    creationContainer_->hide();
    lay->addWidget(creationContainer_);

    for (QWidget* w : std::initializer_list<QWidget*>{nameEdit_, sourceCombo_}) {
        w->installEventFilter(this);
    }

    connect(nameEdit_, &QLineEdit::textChanged, this, [this](const QString& txt) {
        if (!sourceCombo_->currentData().toMap().value("isExisting").toBool()) {
            typedNameCache_ = txt;
        }
        emitCurrentDraft();
    });
    connect(nameEdit_, &QLineEdit::returnPressed, this, &IslandActionStrip::triggerConfirm);
    connect(sourceCombo_, &QComboBox::currentIndexChanged, this, [this](int) {
        syncCreationInputState();
        emitCurrentDraft();
    });
    connect(btnCreateConfirm_, &QPushButton::clicked, this, &IslandActionStrip::triggerConfirm);
    connect(btnCreateCancel_, &QPushButton::clicked, this, &IslandActionStrip::creationCancelled);

    adjustSize();
}

void IslandActionStrip::setShowRunButton(bool show) {
    if (showRun_ == show) return;
    showRun_ = show;
    if (!creationMode_) {
        btnRunCancel_->setVisible(show);
        runSep_->setVisible(show);
        adjustSize();
        emit stripSizeChanged();
    }
}

void IslandActionStrip::setEmbeddedMode(bool embedded) {
    if (embedded_ == embedded) return;
    embedded_ = embedded;
    setProperty("embedded", embedded);

    if (embedded) {
        lay_->setContentsMargins(2, 0, 2, 0);
        lay_->setSpacing(3);
        btnRunCancel_->setFixedSize(28, 26);
        btnPin_->setFixedSize(28, 26);
        btnMinimap_->setFixedSize(28, 26);
        btnWorldMenu_->setFixedSize(36, 26);
        btnViewMenu_->setFixedSize(36, 26);
        btnFullscreen_->setFixedSize(28, 26);
        btnSettings_->setFixedSize(28, 26);
    } else {
        lay_->setContentsMargins(6, 3, 6, 3);
        lay_->setSpacing(4);
        btnRunCancel_->setFixedSize(30, 26);
        btnPin_->setFixedSize(28, 26);
        btnMinimap_->setFixedSize(28, 26);
        btnWorldMenu_->setFixedSize(38, 26);
        btnViewMenu_->setFixedSize(38, 26);
        btnFullscreen_->setFixedSize(28, 26);
        btnSettings_->setFixedSize(28, 26);
    }

    auto repolish = [](QWidget* w) {
        if (!w) return;
        w->style()->unpolish(w);
        w->style()->polish(w);
        w->update();
    };
    repolish(this);
    for (QWidget* w : std::initializer_list<QWidget*>{
             btnRunCancel_, btnPin_, btnMinimap_, btnWorldMenu_, btnViewMenu_, btnFullscreen_, btnSettings_}) {
        repolish(w);
    }
    adjustSize();
}

void IslandActionStrip::setDirty(bool dirty) {
    dirty_ = dirty;
    if (!running_) {
        btnRunCancel_->setToolTip(dirty ? "Save & Run (R)" : "Run trace (R)");
    }
}

void IslandActionStrip::setRunning(bool running) {
    running_ = running;
    btnRunCancel_->setObjectName(running ? "CancelIconButton" : "RunIconButton");
    btnRunCancel_->setToolTip(
        running ? "Cancel active trace"
                : (dirty_ ? "Save & Run (R)" : "Run trace (R)")
    );
    btnRunCancel_->style()->unpolish(btnRunCancel_);
    btnRunCancel_->style()->polish(btnRunCancel_);
    updateIcons();
}

void IslandActionStrip::setFullscreenChecked(bool fullscreen) {
    btnFullscreen_->blockSignals(true);
    btnFullscreen_->setChecked(fullscreen);
    btnFullscreen_->blockSignals(false);
    updateIcons();
}

void IslandActionStrip::setMinimapChecked(bool enabled) {
    btnMinimap_->blockSignals(true);
    btnMinimap_->setChecked(enabled);
    btnMinimap_->blockSignals(false);
    updateIcons();
}

void IslandActionStrip::setPerfHudChecked(bool enabled) {
    if (!actPerfHud_) return;
    actPerfHud_->blockSignals(true);
    actPerfHud_->setChecked(enabled);
    actPerfHud_->blockSignals(false);
}

void IslandActionStrip::syncSettings(const AppSettings& s) {
    actLevels_->blockSignals(true);
    actLevels_->setChecked(s.showLevels);
    actLevels_->blockSignals(false);

    actNulls_->blockSignals(true);
    actNulls_->setChecked(s.showNulls);
    actNulls_->blockSignals(false);

    actAddrs_->blockSignals(true);
    actAddrs_->setChecked(s.showAddresses);
    actAddrs_->blockSignals(false);

    actCostPills_->blockSignals(true);
    actCostPills_->setChecked(s.showCostPills);
    actCostPills_->blockSignals(false);

    if (auto* act = layoutActions_.value(s.layoutMode, nullptr)) {
        act->blockSignals(true);
        act->setChecked(true);
        act->blockSignals(false);
    }
}

void IslandActionStrip::syncLensSettings(const InlineLensSettings& l) {
    actInlineLeaksHeat_->blockSignals(true);
    actInlineLeaksHeat_->setChecked(l.showInlineLeaksHeat);
    actInlineLeaksHeat_->blockSignals(false);

    actAsmLineHover_->blockSignals(true);
    actAsmLineHover_->setChecked(l.showAsmLineHover);
    actAsmLineHover_->blockSignals(false);
}

void IslandActionStrip::applyTheme(const Theme& theme) {
    theme_ = theme;
    updateIcons();
}

void IslandActionStrip::updateIcons() {
    const QColor fg = themeColor(theme_, "text1", QColor("#cbd5e1"));
    const QColor fgActive = themeOnColor(theme_, "onAccentStrong", themeColor(theme_, "accentStrong", QColor("#0284c7")));

    btnRunCancel_->setIcon(
        running_ ? makeUiIcon(UiIcon::Stop, themeColor(theme_, "text0", fgActive), 15)
                 : makeUiIcon(UiIcon::Play, fgActive, 15)
    );
    btnPin_->setIcon(makeUiIcon(UiIcon::Plus, btnPin_->isChecked() ? fgActive : fg, 15));
    btnMinimap_->setIcon(makeUiIcon(UiIcon::Minimap, btnMinimap_->isChecked() ? fgActive : fg, 15));
    btnWorldMenu_->setIcon(makeUiIcon(UiIcon::World, fg, 15));
    btnViewMenu_->setIcon(makeUiIcon(UiIcon::ViewEye, fg, 15));
    btnFullscreen_->setIcon(makeUiIcon(
        btnFullscreen_->isChecked() ? UiIcon::FullscreenExit : UiIcon::Fullscreen,
        btnFullscreen_->isChecked() ? fgActive : fg,
        15
    ));
    btnSettings_->setIcon(makeUiIcon(UiIcon::Settings, fg, 15));
    if (btnCreateCancel_) {
        btnCreateCancel_->setIcon(makeUiIcon(UiIcon::Close, fg, 14));
    }
}

void IslandActionStrip::enterCreationMode(
    const QVector<StarterTemplate>& templates,
    const QList<QPair<QString, QString>>& unpinnedDisplayAndPath,
    const QString& defaultName
) {
    creationMode_ = true;
    const QString baseDefault = defaultName.trimmed().isEmpty() ? QStringLiteral("sketch") : defaultName.trimmed();
    typedNameCache_ = hasCSuffix(baseDefault) || hasCppSuffix(baseDefault)
        ? baseDefault
        : (baseDefault + QStringLiteral(".c"));

    sourceCombo_->blockSignals(true);
    sourceCombo_->clear();

    bool hasBlank = false;
    bool hasMulti = false;
    for (const auto& t : templates) {
        if (t.id == "blank_c" || t.id == "blank_cpp") hasBlank = true;
        if (t.id == "multi_proj" || t.id == "multi_proj_cpp") hasMulti = true;
    }

    if (hasBlank) {
        QVariantMap meta;
        meta.insert("kind", "blank_auto");
        meta.insert("isExisting", false);
        sourceCombo_->addItem("Blank C / C++ File (.c / .cpp)", meta);
    }

    for (const auto& t : templates) {
        if (t.id == "blank_c" || t.id == "blank_cpp" ||
            t.id == "multi_proj" || t.id == "multi_proj_cpp") {
            continue;
        }
        QVariantMap meta;
        meta.insert("kind", "fixed");
        meta.insert("isExisting", false);
        meta.insert("id", t.id);
        meta.insert("label", t.label);
        meta.insert("defaultExt", t.defaultExt);
        sourceCombo_->addItem(t.label, meta);
    }

    if (hasMulti) {
        QVariantMap meta;
        meta.insert("kind", "multi_auto");
        meta.insert("isExisting", false);
        sourceCombo_->addItem("Multi-File Project (C / C++)", meta);
    }

    if (!unpinnedDisplayAndPath.isEmpty()) {
        sourceCombo_->insertSeparator(sourceCombo_->count());
        for (const auto& [disp, path] : unpinnedDisplayAndPath) {
            QVariantMap meta;
            meta.insert("kind", "existing");
            meta.insert("isExisting", true);
            meta.insert("path", path);
            meta.insert("label", disp);
            sourceCombo_->addItem(QString("Open: %1").arg(disp), meta);
        }
    }
    sourceCombo_->setCurrentIndex(0);
    sourceCombo_->blockSignals(false);

    nameEdit_->blockSignals(true);
    nameEdit_->setText(typedNameCache_);
    nameEdit_->blockSignals(false);

    syncCreationInputState();

    for (QWidget* w : std::initializer_list<QWidget*>{
             btnPin_, btnRunCancel_, runSep_, btnMinimap_, btnWorldMenu_, btnViewMenu_, btnFullscreen_, btnSettings_}) {
        w->hide();
    }
    creationContainer_->show();
    adjustSize();
    emit stripSizeChanged();

    nameEdit_->setFocus(Qt::ShortcutFocusReason);
    const int baseLen = stripSourceExt(nameEdit_->text()).size();
    if (baseLen > 0) {
        nameEdit_->setSelection(0, baseLen);
    } else {
        nameEdit_->selectAll();
    }
    emitCurrentDraft();
}

void IslandActionStrip::exitCreationMode() {
    if (!creationMode_) return;
    creationMode_ = false;
    creationContainer_->hide();

    btnPin_->show();
    btnRunCancel_->setVisible(showRun_);
    runSep_->setVisible(showRun_);
    btnMinimap_->show();
    btnWorldMenu_->show();
    btnViewMenu_->show();
    btnFullscreen_->show();
    btnSettings_->show();

    adjustSize();
    emit stripSizeChanged();
}

void IslandActionStrip::syncCreationInputState() {
    const QVariantMap meta = sourceCombo_->currentData().toMap();
    const bool isExisting = meta.value("isExisting").toBool();
    if (isExisting) {
        nameEdit_->blockSignals(true);
        nameEdit_->setText(meta.value("label").toString());
        nameEdit_->blockSignals(false);
        nameEdit_->setEnabled(false);
        btnCreateConfirm_->setText("Add");
        return;
    }

    nameEdit_->setEnabled(true);
    QString restored = typedNameCache_;
    const QString kind = meta.value("kind").toString();
    if (kind == "fixed") {
        const QString defExt = meta.value("defaultExt").toString();
        if ((defExt == ".c" && hasCppSuffix(restored)) ||
            (defExt == ".cpp" && hasCSuffix(restored))) {
            restored = stripSourceExt(restored) + defExt;
            typedNameCache_ = restored;
        }
    }
    nameEdit_->blockSignals(true);
    nameEdit_->setText(restored);
    nameEdit_->blockSignals(false);
    btnCreateConfirm_->setText("Create");
}

CreationDraft IslandActionStrip::currentCreationDraft() const {
    CreationDraft d;
    const QVariantMap meta = sourceCombo_->currentData().toMap();
    d.isExistingFile = meta.value("isExisting").toBool();
    if (d.isExistingFile) {
        d.existingTargetPath = meta.value("path").toString();
        d.displayTitle = meta.value("label").toString();
        d.badgeSubtitle = QStringLiteral("Existing workspace file • Pin onto World");
        return d;
    }

    const QString raw = nameEdit_->text().trimmed();
    const QString kind = meta.value("kind").toString();
    const bool cpp = hasCppSuffix(raw);

    if (kind == "blank_auto") {
        d.templateId = cpp ? QStringLiteral("blank_cpp") : QStringLiteral("blank_c");
        d.extension = cpp ? QStringLiteral(".cpp") : QStringLiteral(".c");
        d.fileName = raw;
        const QString base = raw.isEmpty() ? QStringLiteral("untitled") : raw;
        d.displayTitle = (hasCSuffix(base) || cpp) ? base : (base + d.extension);
        d.badgeSubtitle = cpp ? QStringLiteral("Blank C++20 File (.cpp)") : QStringLiteral("Blank C17 File (.c)");
    } else if (kind == "multi_auto") {
        d.templateId = cpp ? QStringLiteral("multi_proj_cpp") : QStringLiteral("multi_proj");
        d.extension = QStringLiteral("proj");
        d.fileName = stripSourceExt(raw);
        const QString base = d.fileName.isEmpty() ? QStringLiteral("untitled") : d.fileName;
        d.displayTitle = base + (cpp ? QStringLiteral("/ (C++)") : QStringLiteral("/"));
        d.badgeSubtitle = cpp
            ? QStringLiteral("Multi-File C++ Project (main.cpp + helper.hpp/cpp)")
            : QStringLiteral("Multi-File C Project (main.c + helper.h/c)");
    } else {
        d.templateId = meta.value("id").toString();
        d.extension = meta.value("defaultExt").toString();
        d.fileName = raw;
        const QString base = raw.isEmpty() ? QStringLiteral("untitled") : raw;
        d.displayTitle = (hasCSuffix(base) || cpp) ? base : (base + d.extension);
        d.badgeSubtitle = meta.value("label").toString();
    }
    return d;
}

void IslandActionStrip::emitCurrentDraft() {
    if (!creationMode_) return;
    const CreationDraft d = currentCreationDraft();
    emit creationDraftChanged(d.displayTitle, d.badgeSubtitle);
}

void IslandActionStrip::triggerConfirm() {
    if (!creationMode_) return;
    emit creationConfirmed(currentCreationDraft());
}

bool IslandActionStrip::eventFilter(QObject* watched, QEvent* event) {
    if (creationMode_ && event->type() == QEvent::KeyPress) {
        auto* ke = static_cast<QKeyEvent*>(event);
        if (ke->key() == Qt::Key_Escape) {
            emit creationCancelled();
            return true;
        }
    }
    return QFrame::eventFilter(watched, event);
}

void IslandActionStrip::mousePressEvent(QMouseEvent* event) { event->accept(); }
void IslandActionStrip::mouseReleaseEvent(QMouseEvent* event) { event->accept(); }
void IslandActionStrip::mouseDoubleClickEvent(QMouseEvent* event) { event->accept(); }
bool IslandActionStrip::event(QEvent* ev) {
    if (ev->type() == QEvent::NativeGesture) {
        ev->accept();
        return true;
    }
    return QFrame::event(ev);
}

void IslandActionStrip::wheelEvent(QWheelEvent* event) { event->accept(); }

} // namespace cviz
