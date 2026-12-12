#include "ui/ShortcutManager.hpp"

#include <QApplication>
#include <QComboBox>
#include <QKeyEvent>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QSpinBox>
#include <Qsci/qsciscintilla.h>

namespace cviz {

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
    if (qobject_cast<QsciScintilla*>(w)) return true;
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
    if (ke->key() == Qt::Key_F11 && (ke->modifiers() & ~Qt::KeypadModifier) == Qt::NoModifier) {
        emit toggleFullscreenRequested();
        return true;
    }
    if (ke->key() == Qt::Key_F3 && (ke->modifiers() & ~Qt::KeypadModifier) == Qt::NoModifier) {
        emit togglePerfHudRequested();
        return true;
    }

    QWidget* fw = QApplication::focusWidget();

    // Editor-side ergonomics & non-intrusive fallbacks
    if (isEditorFocus(fw)) {
        if (ke->key() == Qt::Key_Escape && ke->modifiers() == Qt::NoModifier) {
            emit editorEscapeRequested();
            return true;
        }
        if (ke->modifiers() == Qt::ControlModifier) {
            switch (ke->key()) {
                case Qt::Key_1: emit toggleWingRequested(0); return true;
                case Qt::Key_2: emit toggleWingRequested(1); return true;
                case Qt::Key_3: emit toggleWingRequested(2); return true;
                case Qt::Key_4: emit toggleWingRequested(3); return true;
                case Qt::Key_0: emit collapseAllWingsRequested(); return true;
                default: break;
            }
        }
        if (ke->modifiers() == Qt::AltModifier) {
            if (ke->key() == Qt::Key_Left) { emit stepDeltaRequested(-1); return true; }
            if (ke->key() == Qt::Key_Right) { emit stepDeltaRequested(1); return true; }
        }
        return QObject::eventFilter(watched, event);
    }

    if (isTextInputFocus(fw)) {
        return QObject::eventFilter(watched, event);
    }

    // World / Inspect mode single-key shortcuts
    const Qt::KeyboardModifiers mods = ke->modifiers() & ~Qt::KeypadModifier;
    if (mods == Qt::NoModifier) {
        switch (ke->key()) {
            case Qt::Key_1: emit toggleWingRequested(0); return true; // Call Stack / Registers
            case Qt::Key_2: emit toggleWingRequested(1); return true; // Code
            case Qt::Key_3: emit toggleWingRequested(2); return true; // Console & Variables
            case Qt::Key_4: emit toggleWingRequested(3); return true; // x86-64 ASM / Struct X-Ray
            case Qt::Key_0: emit collapseAllWingsRequested(); return true;
            case Qt::Key_Escape: emit worldEscapeRequested(); return true;
            case Qt::Key_Return:
            case Qt::Key_Enter:
            case Qt::Key_C: emit focusCodeEditorRequested(); return true;
            case Qt::Key_Space: emit togglePlayRequested(); return true;
            case Qt::Key_Left: emit stepDeltaRequested(-1); return true;
            case Qt::Key_Right: emit stepDeltaRequested(1); return true;
            case Qt::Key_Home: emit stepEdgeRequested(false); return true;
            case Qt::Key_End: emit stepEdgeRequested(true); return true;
            case Qt::Key_F: emit fitActiveIslandRequested(); return true;
            case Qt::Key_M: emit toggleMinimapRequested(); return true;
            case Qt::Key_E: emit expandIslandRequested(); return true;
            case Qt::Key_R: emit runOrCancelRequested(); return true;
            case Qt::Key_Tab: emit cycleNextIslandRequested(); return true;
            default: break;
        }
    }

    return QObject::eventFilter(watched, event);
}

} // namespace cviz
