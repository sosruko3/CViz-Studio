#include "ui/ShortcutManager.hpp"

#include <QAbstractButton>
#include <QApplication>
#include <QComboBox>
#include <QKeyEvent>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QSpinBox>
#include <Qsci/qsciscintilla.h>

namespace cviz {

namespace {

// Maps shortcut number 1..4 to internal WingOverlayManager index:
// 1 -> 0 (Inspector: Call Stack / Registers)
// 2 -> 2 (Console & Variables)
// 3 -> 3 (x86-64 ASM / Struct X-Ray)
// 4 -> 1 (C / C++ Source)
int wingIndexForKey(int key) {
    switch (key) {
        case Qt::Key_1: return 0;
        case Qt::Key_2: return 2;
        case Qt::Key_3: return 3;
        case Qt::Key_4: return 1;
        default: return -1;
    }
}

} // namespace

const QVector<ShortcutSpec>& ShortcutManager::allShortcuts() {
    static const QVector<ShortcutSpec> kSpecs = {
        // Wings & Panels
        {"Wings & Panels", "1", "World", "Toggle Call Stack / Registers wing", true},
        {"Wings & Panels", "2", "World", "Toggle Console & Variables wing", true},
        {"Wings & Panels", "3", "World", "Toggle ASM / Struct X-Ray wing", true},
        {"Wings & Panels", "4", "World", "Toggle C / C++ Code Editor wing", true},
        {"Wings & Panels", "Ctrl+1", "Global", "Toggle Call Stack / Registers wing", true},
        {"Wings & Panels", "Ctrl+2", "Global", "Toggle Console & Variables wing", true},
        {"Wings & Panels", "Ctrl+3", "Global", "Toggle ASM / Struct X-Ray wing", true},
        {"Wings & Panels", "Ctrl+4", "Global", "Toggle C / C++ Code Editor wing", true},
        {"Wings & Panels", "G", "World", "Open & flip Call Stack ↔ Registers", true},
        {"Wings & Panels", "X", "World", "Open & flip ASM ↔ Struct X-Ray", true},
        {"Wings & Panels", "0", "World", "Collapse all open wings", true},
        {"Wings & Panels", "Ctrl+Shift+0", "Global", "Collapse all open wings", true},
        {"Wings & Panels", "Ctrl+Shift+L", "Global", "Reset wing layout to defaults", true},

        // Playback & Stepping
        {"Playback", "Space", "World", "Play / Pause trace replay", true},
        {"Playback", "Left", "World", "Step backward (-1 step)", true},
        {"Playback", "Right", "World", "Step forward (+1 step)", true},
        {"Playback", "Shift+Left", "World", "Fast-step backward (-10 steps)", true},
        {"Playback", "Shift+Right", "World", "Fast-step forward (+10 steps)", true},
        {"Playback", "F7", "Global", "Step backward (-1 step, works in Editor)", true},
        {"Playback", "F8", "Global", "Step forward (+1 step, works in Editor)", true},
        {"Playback", "Shift+F7", "Global", "Fast-step backward (-10 steps)", true},
        {"Playback", "Shift+F8", "Global", "Fast-step forward (+10 steps)", true},
        {"Playback", "[", "World", "Jump to previous timeline chapter", true},
        {"Playback", "]", "World", "Jump to next timeline chapter", true},
        {"Playback", "F10", "Global", "Step over current function call", true},
        {"Playback", "Shift+F10", "Global", "Step out of current function call", true},
        {"Playback", "Home", "World", "Jump to first step", true},
        {"Playback", "End", "World", "Jump to last step", true},
        {"Playback", "S", "World", "Cycle playback speed (1x → 2x → 4x)", true},

        // Canvas & Navigation
        {"Canvas & Navigation", "F", "World", "Fit active island to viewport", true},
        {"Canvas & Navigation", "Ctrl+0", "Global", "Fit active island to viewport", true},
        {"Canvas & Navigation", "Ctrl+=", "Global", "Zoom in (active graph or World Map)", true},
        {"Canvas & Navigation", "Ctrl+-", "Global", "Zoom out (active graph or World Map)", true},
        {"Canvas & Navigation", "E", "World", "Toggle expanded / compact island frame", true},
        {"Canvas & Navigation", "M", "World", "Toggle World Minimap", true},
        {"Canvas & Navigation", "Tab", "World", "Cycle to next island", true},
        {"Canvas & Navigation", "Shift+Tab", "World", "Cycle to previous island", true},
        {"Canvas & Navigation", "Enter", "World", "Open Code wing & focus editor (also C)", true},
        {"Canvas & Navigation", "Esc", "World", "Unwind drag → selection → wings → unfocus island", true},

        // Run & App
        {"Run & App", "R", "World", "Compile & Run (or Cancel active run)", true},
        {"Run & App", "Ctrl+R", "Editor", "Save & Run trace", true},
        {"Run & App", "Ctrl+S", "Editor", "Save & Run trace (also Ctrl+Return)", true},
        {"Run & App", "N", "World", "Open Spatial Island Creation bar", true},
        {"Run & App", "Ctrl+N", "Global", "Open Spatial Island Creation bar", true},
        {"Run & App", "Ctrl+,", "Global", "Open Visualization & App Settings", true},
        {"Run & App", "F3", "Global", "Toggle Performance HUD overlay", true},
        {"Run & App", "F11", "Global", "Toggle Fullscreen", true},

        // Code Editor
        {"Code Editor", "Esc", "Editor", "Close Find bar, or return focus to canvas", true},
        {"Code Editor", "Ctrl+F", "Editor", "Open Find bar", true},
        {"Code Editor", "Ctrl+Shift+H", "Editor", "Open Find & Replace bar", true},
        {"Code Editor", "Shift+Return", "Find Bar", "Find previous match", true},
        {"Code Editor", "Ctrl+Shift+Space", "Editor", "Trigger C/C++ autocomplete", true},
        {"Code Editor", "Ctrl+/", "Editor", "Toggle line comment (also Ctrl+.)", true},
        {"Code Editor", "Ctrl+Shift+D", "Editor", "Duplicate line or selection", true},
        {"Code Editor", "Alt+Up", "Editor", "Move selected line(s) up", true},
        {"Code Editor", "Alt+Down", "Editor", "Move selected line(s) down", true},
        {"Code Editor", "Alt+O", "Editor", "Switch between paired source and header", true},

        // Mouse & Touchpad
        {"Mouse & Touchpad", "2-Finger Swipe", "Canvas", "Pan inner graph (inside island) or World Map", false},
        {"Mouse & Touchpad", "Pinch / Mouse Wheel", "Canvas", "Zoom inner graph (inside island) or World Map", false},
        {"Mouse & Touchpad", "Titlebar Drag", "World", "Move island across World Map without activating", false},
        {"Mouse & Touchpad", "Click Empty World", "World", "Clear selection or enter World Explore mode", false},
    };
    return kSpecs;
}

ShortcutManager::ShortcutManager(QWidget* mainWindow, QObject* parent)
    : QObject(parent), mainWindow_(mainWindow) {
    if (qApp) {
        qApp->installEventFilter(this);
    }
}

ShortcutManager::~ShortcutManager() {
    if (qApp) {
        qApp->removeEventFilter(this);
    }
}

bool ShortcutManager::isEditorFocus(QWidget* w) const {
    if (!w) return false;
    if (qobject_cast<QLineEdit*>(w) != nullptr) return false;
    if (qobject_cast<QsciScintilla*>(w) != nullptr) return true;
    return codeWidget_ && (w == codeWidget_ || codeWidget_->isAncestorOf(w));
}

bool ShortcutManager::isTextInputFocus(QWidget* w) const {
    if (!w) return false;
    return isEditorFocus(w) ||
           qobject_cast<QLineEdit*>(w) != nullptr ||
           qobject_cast<QPlainTextEdit*>(w) != nullptr ||
           qobject_cast<QComboBox*>(w) != nullptr ||
           qobject_cast<QSpinBox*>(w) != nullptr;
}

bool ShortcutManager::eventFilter(QObject* watched, QEvent* event) {
    if (event->type() != QEvent::KeyPress) {
        return QObject::eventFilter(watched, event);
    }
    if (!mainWindow_ || !mainWindow_->isActiveWindow()) {
        return QObject::eventFilter(watched, event);
    }
    if (QApplication::activeModalWidget() != nullptr ||
        QApplication::activePopupWidget() != nullptr) {
        return QObject::eventFilter(watched, event);
    }

    auto* ke = static_cast<QKeyEvent*>(event);
    const Qt::KeyboardModifiers mods = ke->modifiers() & ~Qt::KeypadModifier;
    const int key = ke->key();

    // Global function-key & modifier shortcuts (always active)
    if (mods == Qt::NoModifier) {
        switch (key) {
            case Qt::Key_F11: emit toggleFullscreenRequested(); return true;
            case Qt::Key_F3: emit togglePerfHudRequested(); return true;
            case Qt::Key_F7: emit stepDeltaRequested(-1); return true;
            case Qt::Key_F8: emit stepDeltaRequested(1); return true;
            case Qt::Key_F10: emit stepOverRequested(); return true;
            default: break;
        }
    } else if (mods == Qt::ShiftModifier) {
        if (key == Qt::Key_F7) { emit stepDeltaRequested(-10); return true; }
        if (key == Qt::Key_F8) { emit stepDeltaRequested(10); return true; }
        if (key == Qt::Key_F10) { emit stepOutRequested(); return true; }
    } else if (mods == Qt::ControlModifier) {
        if (const int wi = wingIndexForKey(key); wi >= 0) {
            emit toggleWingRequested(wi);
            return true;
        }
        switch (key) {
            case Qt::Key_Comma: emit openSettingsRequested(); return true;
            case Qt::Key_N: emit newFileRequested(); return true;
            case Qt::Key_Equal:
            case Qt::Key_Plus: emit zoomDeltaRequested(1); return true;
            case Qt::Key_Minus: emit zoomDeltaRequested(-1); return true;
            case Qt::Key_0: emit fitActiveIslandRequested(); return true;
            default: break;
        }
    } else if (mods == (Qt::ControlModifier | Qt::ShiftModifier)) {
        switch (key) {
            case Qt::Key_0:
            case Qt::Key_ParenRight: emit collapseAllWingsRequested(); return true;
            case Qt::Key_L: emit resetLayoutRequested(); return true;
            case Qt::Key_Plus: emit zoomDeltaRequested(1); return true;
            default: break;
        }
    }

    QWidget* fw = QApplication::focusWidget();

    // Code editor scope
    if (isEditorFocus(fw)) {
        if (key == Qt::Key_Escape && mods == Qt::NoModifier) {
            emit editorEscapeRequested();
            return true;
        }
        if (key == Qt::Key_R && mods == Qt::ControlModifier) {
            emit runOrCancelRequested();
            return true;
        }
        return QObject::eventFilter(watched, event);
    }

    if (isTextInputFocus(fw)) {
        return QObject::eventFilter(watched, event);
    }

    if (qobject_cast<QAbstractButton*>(fw) != nullptr && key == Qt::Key_Space && mods == Qt::NoModifier) {
        return QObject::eventFilter(watched, event);
    }

    // World / Inspect mode shortcuts
    if (mods == Qt::NoModifier) {
        if (const int wi = wingIndexForKey(key); wi >= 0) {
            emit toggleWingRequested(wi);
            return true;
        }
        switch (key) {
            case Qt::Key_0: emit collapseAllWingsRequested(); return true;
            case Qt::Key_Escape: emit worldEscapeRequested(); return true;
            case Qt::Key_Return:
            case Qt::Key_Enter:
            case Qt::Key_C: emit focusCodeEditorRequested(); return true;
            case Qt::Key_Space: emit togglePlayRequested(); return true;
            case Qt::Key_Left: emit stepDeltaRequested(-1); return true;
            case Qt::Key_Right: emit stepDeltaRequested(1); return true;
            case Qt::Key_BracketLeft: emit chapterJumpRequested(-1); return true;
            case Qt::Key_BracketRight: emit chapterJumpRequested(1); return true;
            case Qt::Key_Home: emit stepEdgeRequested(false); return true;
            case Qt::Key_End: emit stepEdgeRequested(true); return true;
            case Qt::Key_F: emit fitActiveIslandRequested(); return true;
            case Qt::Key_M: emit toggleMinimapRequested(); return true;
            case Qt::Key_E: emit expandIslandRequested(); return true;
            case Qt::Key_R: emit runOrCancelRequested(); return true;
            case Qt::Key_N: emit newFileRequested(); return true;
            case Qt::Key_S: emit cycleSpeedRequested(); return true;
            case Qt::Key_G: emit flipDualWingRequested(0); return true;
            case Qt::Key_X: emit flipDualWingRequested(3); return true;
            case Qt::Key_Tab: emit cycleIslandRequested(1); return true;
            default: break;
        }
    } else if (mods == Qt::ShiftModifier) {
        switch (key) {
            case Qt::Key_Left: emit stepDeltaRequested(-10); return true;
            case Qt::Key_Right: emit stepDeltaRequested(10); return true;
            case Qt::Key_Backtab:
            case Qt::Key_Tab: emit cycleIslandRequested(-1); return true;
            default: break;
        }
    }

    return QObject::eventFilter(watched, event);
}

} // namespace cviz
