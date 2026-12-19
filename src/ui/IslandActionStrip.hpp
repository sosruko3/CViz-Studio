#pragma once

#include "backend/StarterTemplates.hpp"
#include "backend/ThemeManager.hpp"
#include "core/TraceModel.hpp"
#include "ui/AppSettingsStore.hpp"

#include <QAction>
#include <QComboBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QList>
#include <QMap>
#include <QPair>
#include <QPushButton>
#include <QToolButton>
#include <QVector>

namespace cviz {

struct CreationDraft {
    bool isExistingFile = false;
    QString fileName;
    QString extension; // ".c", ".cpp", or "proj"
    QString templateId;
    QString existingTargetPath;
    QString displayTitle;
    QString badgeSubtitle;
};

/**
 * Viewport-anchored action strip sitting flush above the top-right edge of the active island
 * (moving to top-right of the viewport as a fallback when no island is visible, canvas zoom < 0.35x,
 * or while expanded in inline Spatial Island Creation mode):
 *   [+] [▶/■ (cond)] [🗺] [🌐 ▾] [👁 ▾] [⛶] [⚙]
 * Morphing inline controls:
 *   [filename] [Blank C / C++ File ▾] [Create] [✕]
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

    void enterCreationMode(
        const QVector<StarterTemplate>& templates,
        const QList<QPair<QString, QString>>& unpinnedDisplayAndPath,
        const QString& defaultName
    );
    void exitCreationMode();
    bool isCreationMode() const { return creationMode_; }
    CreationDraft currentCreationDraft() const;

    // Inspection / test helpers
    QPushButton* addButton() const { return btnPin_; }
    QPushButton* minimapButton() const { return btnMinimap_; }
    QLineEdit* creationNameEdit() const { return nameEdit_; }
    QComboBox* creationSourceCombo() const { return sourceCombo_; }

signals:
    void runOrCancelRequested();
    void pinIslandRequested();
    void creationDraftChanged(const QString& title, const QString& subtitle);
    void creationConfirmed(const cviz::CreationDraft& draft);
    void creationCancelled();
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
    bool eventFilter(QObject* watched, QEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;

private:
    void updateIcons();
    void syncCreationInputState();
    void emitCurrentDraft();
    void triggerConfirm();

    Theme theme_;
    bool showRun_ = false;
    bool embedded_ = false;
    bool dirty_ = false;
    bool running_ = false;
    bool creationMode_ = false;
    QString typedNameCache_ = QStringLiteral("sketch");

    QHBoxLayout* lay_ = nullptr;

    QPushButton* btnPin_ = nullptr;
    QPushButton* btnRunCancel_ = nullptr;
    QFrame* runSep_ = nullptr;
    QPushButton* btnMinimap_ = nullptr;
    QToolButton* btnWorldMenu_ = nullptr;
    QToolButton* btnViewMenu_ = nullptr;
    QPushButton* btnFullscreen_ = nullptr;
    QPushButton* btnSettings_ = nullptr;

    QWidget* creationContainer_ = nullptr;
    QLineEdit* nameEdit_ = nullptr;
    QComboBox* sourceCombo_ = nullptr;
    QPushButton* btnCreateConfirm_ = nullptr;
    QPushButton* btnCreateCancel_ = nullptr;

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
