#pragma once

#include <QObject>
#include <QWidget>

namespace cviz {

/**
 * Centralized focus-aware KeyMap event filter installed on qApp.
 * Strictly guards against firing while modal dialogs or popups are open.
 * - World mode (focus outside text/editor inputs): single keys 1..4 (wings),
 *   0/Esc (unwind/collapse/unfocus), Enter/C (focus editor), Space/Left/Right/Home/End,
 *   F (fit island), M (minimap), E (expand card), R (run), Tab (next island).
 * - Editor mode (inside QScintilla / FindReplaceBar): Esc closes Find bar or
 *   returns focus to canvas; Ctrl+1..4 and Alt+Left/Right act as fallbacks.
 */
class ShortcutManager final : public QObject {
    Q_OBJECT
public:
    explicit ShortcutManager(QWidget* mainWindow, QObject* parent = nullptr);
    ~ShortcutManager() override;

    void setCodeWidget(QWidget* codeWidget) { codeWidget_ = codeWidget; }

signals:
    void toggleWingRequested(int wingIndex); // 0..3 (CallStack/Regs, Code, Console&Vars, ASM/XRay)
    void collapseAllWingsRequested();
    void worldEscapeRequested();
    void editorEscapeRequested();
    void focusCodeEditorRequested();
    void togglePlayRequested();
    void stepDeltaRequested(int delta);
    void stepEdgeRequested(bool toEnd);
    void fitActiveIslandRequested();
    void toggleMinimapRequested();
    void expandIslandRequested();
    void runOrCancelRequested();
    void cycleNextIslandRequested();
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
