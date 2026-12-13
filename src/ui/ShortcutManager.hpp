#pragma once

#include <QObject>
#include <QString>
#include <QVector>
#include <QWidget>

namespace cviz {

struct ShortcutSpec {
    QString category;
    QString keys;
    QString scope;
    QString description;
    bool isKeySequence = true;
};

/**
 * Centralized focus-aware KeyMap event filter installed on qApp and single source of truth
 * for SettingsDialog's Shortcuts reference tab.
 */
class ShortcutManager final : public QObject {
    Q_OBJECT
public:
    explicit ShortcutManager(QWidget* mainWindow, QObject* parent = nullptr);
    ~ShortcutManager() override;

    void setCodeWidget(QWidget* codeWidget) { codeWidget_ = codeWidget; }

    static const QVector<ShortcutSpec>& allShortcuts();

signals:
    void toggleWingRequested(int wingIndex); // Internal wing index: 0=Inspector, 1=Code, 2=Console, 3=ASM/XRay
    void flipDualWingRequested(int wingIndex);
    void collapseAllWingsRequested();
    void worldEscapeRequested();
    void editorEscapeRequested();
    void focusCodeEditorRequested();
    void togglePlayRequested();
    void stepDeltaRequested(int delta);
    void stepEdgeRequested(bool toEnd);
    void chapterJumpRequested(int delta); // -1 prev chapter, +1 next chapter
    void stepOverRequested();
    void stepOutRequested();
    void cycleSpeedRequested();
    void zoomDeltaRequested(int direction); // +1 zoom in, -1 zoom out
    void fitActiveIslandRequested();
    void toggleMinimapRequested();
    void expandIslandRequested();
    void runOrCancelRequested();
    void newFileRequested();
    void openSettingsRequested();
    void resetLayoutRequested();
    void cycleIslandRequested(int delta); // +1 next, -1 previous
    void toggleFullscreenRequested();
    void togglePerfHudRequested();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    bool isEditorFocus(QWidget* w) const;
    bool isTextInputFocus(QWidget* w) const;

    QWidget* mainWindow_ = nullptr;
    QWidget* codeWidget_ = nullptr;
};

} // namespace cviz
