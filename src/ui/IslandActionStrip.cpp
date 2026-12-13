#include "ui/IslandActionStrip.hpp"
#include "ui/IconFactory.hpp"
#include "ui/ThemeColor.hpp"

#include <QActionGroup>
#include <QHBoxLayout>
#include <QMenu>
#include <QMouseEvent>
#include <QStyle>
#include <QWheelEvent>

namespace cviz {

IslandActionStrip::IslandActionStrip(QWidget* parent)
    : QFrame(parent) {
    setObjectName("IslandActionStrip");
    setProperty("embedded", false);
    lay_ = new QHBoxLayout(this);
    lay_->setContentsMargins(6, 3, 6, 3);
    lay_->setSpacing(3);
    auto* lay = lay_;

    btnRunCancel_ = new QPushButton(this);
    btnRunCancel_->setObjectName("RunIconButton");
    btnRunCancel_->setFixedSize(28, 26);
    btnRunCancel_->setIconSize(QSize(15, 15));
    btnRunCancel_->setCursor(Qt::PointingHandCursor);
    btnRunCancel_->setToolTip("Run / Save & Run trace (R)");
    btnRunCancel_->hide();
    lay->addWidget(btnRunCancel_);

    runSep_ = new QFrame(this);
    runSep_->setObjectName("HeaderSeparator");
    runSep_->setFrameShape(QFrame::VLine);
    runSep_->hide();
    lay->addWidget(runSep_);

    btnPin_ = new QPushButton(this);
    btnPin_->setObjectName("IconToolButton");
    btnPin_->setFixedSize(28, 26);
    btnPin_->setIconSize(QSize(15, 15));
    btnPin_->setCursor(Qt::PointingHandCursor);
    btnPin_->setToolTip("Pin a new Data Structure Island onto World Map");
    lay->addWidget(btnPin_);

    btnMinimap_ = new QPushButton(this);
    btnMinimap_->setObjectName("IconToolButton");
    btnMinimap_->setCheckable(true);
    btnMinimap_->setChecked(true);
    btnMinimap_->setFixedSize(28, 26);
    btnMinimap_->setIconSize(QSize(15, 15));
    btnMinimap_->setCursor(Qt::PointingHandCursor);
    btnMinimap_->setToolTip("Toggle World Minimap (M) — visible when no island is active");
    lay->addWidget(btnMinimap_);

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
    lay->addWidget(btnWorldMenu_);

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
    lay->addWidget(btnViewMenu_);

    btnFullscreen_ = new QPushButton(this);
    btnFullscreen_->setObjectName("IconToolButton");
    btnFullscreen_->setCheckable(true);
    btnFullscreen_->setFixedSize(28, 26);
    btnFullscreen_->setIconSize(QSize(15, 15));
    btnFullscreen_->setCursor(Qt::PointingHandCursor);
    btnFullscreen_->setToolTip("Toggle Fullscreen (F11)");
    lay->addWidget(btnFullscreen_);

    btnSettings_ = new QPushButton(this);
    btnSettings_->setObjectName("IconToolButton");
    btnSettings_->setFixedSize(28, 26);
    btnSettings_->setIconSize(QSize(15, 15));
    btnSettings_->setCursor(Qt::PointingHandCursor);
    btnSettings_->setToolTip("Settings, Language Standard & Themes");
    lay->addWidget(btnSettings_);

    connect(btnRunCancel_, &QPushButton::clicked, this, &IslandActionStrip::runOrCancelRequested);
    connect(btnPin_, &QPushButton::clicked, this, &IslandActionStrip::pinIslandRequested);
    connect(btnMinimap_, &QPushButton::toggled, this, &IslandActionStrip::minimapToggled);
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

    connect(btnFullscreen_, &QPushButton::clicked, this, &IslandActionStrip::fullscreenToggled);
    connect(btnSettings_, &QPushButton::clicked, this, &IslandActionStrip::settingsRequested);

    adjustSize();
}

void IslandActionStrip::setShowRunButton(bool show) {
    if (showRun_ == show) return;
    showRun_ = show;
    btnRunCancel_->setVisible(show);
    runSep_->setVisible(show);
    adjustSize();
    emit stripSizeChanged();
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
    btnPin_->setIcon(makeUiIcon(UiIcon::Pin, btnPin_->isChecked() ? fgActive : fg, 15));
    btnMinimap_->setIcon(makeUiIcon(UiIcon::Minimap, btnMinimap_->isChecked() ? fgActive : fg, 15));
    btnWorldMenu_->setIcon(makeUiIcon(UiIcon::World, fg, 15));
    btnViewMenu_->setIcon(makeUiIcon(UiIcon::ViewEye, fg, 15));
    btnFullscreen_->setIcon(makeUiIcon(UiIcon::Fullscreen, btnFullscreen_->isChecked() ? fgActive : fg, 15));
    btnSettings_->setIcon(makeUiIcon(UiIcon::Settings, fg, 15));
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
