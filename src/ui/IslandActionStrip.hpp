#pragma once

#include "backend/ThemeManager.hpp"
#include "core/TraceModel.hpp"
#include "ui/AppSettingsStore.hpp"

#include <QAction>
#include <QFrame>
#include <QHBoxLayout>
#include <QMap>
#include <QPushButton>
#include <QToolButton>

namespace cviz {

/**
 * Viewport-anchored action strip sitting flush above the top-right edge of the active island
 * (and automatically moving to top-right of the viewport as a fallback when no island is visible
 * or canvas zoom < 0.35x):
 *   [▶/■ (cond)] [📌] [🗺] [🌐 ▾] [👁 ▾] [⛶] [⚙]
 */
class IslandActionStrip final : public QFrame {
    Q_OBJECT
public:
    explicit IslandActionStrip(QWidget* parent = nullptr);

    void setShowRunButton(bool show);
    void setEmbeddedMode(bool embedded);
    bool isEmbeddedMode() const { return embedded_; }
    void setDirty(bool dirty);
    void setRunning(bool running);
    void setFullscreenChecked(bool fullscreen);
    void setMinimapChecked(bool enabled);
    void setPerfHudChecked(bool enabled);
    void syncSettings(const AppSettings& settings);
    void syncLensSettings(const InlineLensSettings& lensSettings);
    void applyTheme(const Theme& theme);

signals:
    void runOrCancelRequested();
    void pinIslandRequested();
    void minimapToggled(bool enabled);
    void saveWorldAsRequested();
    void openWorldRequested();
    void clearWorldRequested();
    void showLevelsToggled(bool show);
    void showNullsToggled(bool show);
    void showAddressesToggled(bool show);
    void showCostPillsToggled(bool show);
    void inlineLeaksHeatToggled(bool show);
    void asmLineHoverToggled(bool show);
    void perfHudToggled(bool show);
    void resetWingLayoutRequested();
    void layoutModeSelected(cviz::LayoutMode mode);
    void fullscreenToggled();
    void settingsRequested();
    void stripSizeChanged();

protected:
    bool event(QEvent* ev) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;

private:
    void updateIcons();

    Theme theme_;
    bool showRun_ = false;
    bool embedded_ = false;
    bool dirty_ = false;
    bool running_ = false;

    QHBoxLayout* lay_ = nullptr;

    QPushButton* btnRunCancel_ = nullptr;
    QFrame* runSep_ = nullptr;
    QPushButton* btnPin_ = nullptr;
    QPushButton* btnMinimap_ = nullptr;
    QToolButton* btnWorldMenu_ = nullptr;
    QToolButton* btnViewMenu_ = nullptr;
    QPushButton* btnFullscreen_ = nullptr;
    QPushButton* btnSettings_ = nullptr;

    QAction* actLevels_ = nullptr;
    QAction* actNulls_ = nullptr;
    QAction* actAddrs_ = nullptr;
    QAction* actCostPills_ = nullptr;
    QAction* actInlineLeaksHeat_ = nullptr;
    QAction* actAsmLineHover_ = nullptr;
    QAction* actPerfHud_ = nullptr;
    QMap<LayoutMode, QAction*> layoutActions_;
};

} // namespace cviz
