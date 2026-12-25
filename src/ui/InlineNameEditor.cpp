#include "ui/InlineNameEditor.hpp"
#include "ui/ThemeColor.hpp"

#include <QKeyEvent>
#include <algorithm>
#include <cmath>

namespace cviz {

namespace {

QColor blendRgb(const QColor& a, const QColor& b, qreal t) {
    const qreal u = std::clamp<qreal>(t, 0.0, 1.0);
    return QColor(
        static_cast<int>(std::lround(a.red() + (b.red() - a.red()) * u)),
        static_cast<int>(std::lround(a.green() + (b.green() - a.green()) * u)),
        static_cast<int>(std::lround(a.blue() + (b.blue() - a.blue()) * u))
    );
}

} // namespace

InlineNameEditor::InlineNameEditor(QWidget* parent)
    : QLineEdit(parent) {
    setObjectName(QStringLiteral("InlineNameEditor"));
    setFrame(false);
    hide();
    connect(this, &QLineEdit::textChanged, this, [this]() {
        if (editing_) revalidate();
    });
}

void InlineNameEditor::applyTheme(const Theme& theme) {
    theme_ = theme;
    updateVisualStyle();
}

void InlineNameEditor::beginEdit(
    const QString& initialText,
    bool selectBasenameOnly,
    Validator validator,
    const QString& placeholder,
    bool allowUnchangedCancel
) {
    initialText_ = initialText;
    validator_ = std::move(validator);
    allowUnchangedCancel_ = allowUnchangedCancel;
    editing_ = true;
    invalid_ = false;

    setPlaceholderText(placeholder);
    blockSignals(true);
    setText(initialText);
    blockSignals(false);
    setToolTip(QString());
    updateVisualStyle();

    show();
    raise();
    setFocus(Qt::OtherFocusReason);

    if (selectBasenameOnly && !initialText.isEmpty()) {
        const qsizetype dot = initialText.lastIndexOf('.');
        if (dot > 0) {
            setSelection(0, static_cast<int>(dot));
        } else {
            selectAll();
        }
    } else {
        selectAll();
    }
}

void InlineNameEditor::cancelEdit() {
    if (editing_) {
        finishCancel();
    }
}

void InlineNameEditor::revalidate() {
    const QString cur = text().trimmed();
    if (allowUnchangedCancel_ && !initialText_.isEmpty() && cur == initialText_) {
        invalid_ = false;
        setToolTip(QString());
        updateVisualStyle();
        return;
    }

    QString err;
    if (validator_) {
        err = validator_(cur);
    } else if (cur.isEmpty()) {
        err = QStringLiteral("Name cannot be empty");
    }

    invalid_ = !err.isEmpty();
    setToolTip(err);
    updateVisualStyle();
}

void InlineNameEditor::updateVisualStyle() {
    const QColor bg = themeColor(theme_, "bg0", QColor("#111827"));
    const QColor text0 = themeColor(theme_, "text0", QColor("#f1f5f9"));
    const QColor accent = themeColor(theme_, "accent", QColor("#38bdf8"));
    const QColor red = themeColor(theme_, "red", QColor("#ef4444"));
    const QColor selBg = themeColor(theme_, "editorSelection", accent);

    const QColor activeBg = invalid_ ? blendRgb(bg, red, 0.16) : bg;
    const QColor activeBorder = invalid_ ? red : accent;
    const QColor activeFg = invalid_ ? red : text0;

    setStyleSheet(QStringLiteral(
        "QLineEdit#InlineNameEditor { "
        "background-color: %1; color: %2; border: 1.5px solid %3; border-radius: 4px; "
        "padding: 1px 6px; font-family: 'JetBrains Mono', monospace; font-size: 11px; "
        "selection-background-color: %4; selection-color: %5; }"
    ).arg(activeBg.name(), activeFg.name(), activeBorder.name(), selBg.name(), text0.name()));
}

void InlineNameEditor::finishCommit(const QString& value) {
    if (!editing_) return;
    editing_ = false;
    invalid_ = false;
    hide();
    emit committed(value);
}

void InlineNameEditor::finishCancel() {
    if (!editing_) return;
    editing_ = false;
    invalid_ = false;
    hide();
    emit cancelled();
}

void InlineNameEditor::keyPressEvent(QKeyEvent* event) {
    if (!editing_) {
        QLineEdit::keyPressEvent(event);
        return;
    }
    const int key = event->key();
    if (key == Qt::Key_Escape) {
        finishCancel();
        event->accept();
        return;
    }
    if (key == Qt::Key_Return || key == Qt::Key_Enter) {
        const QString cur = text().trimmed();
        if (allowUnchangedCancel_ && !initialText_.isEmpty() && cur == initialText_) {
            finishCancel();
            event->accept();
            return;
        }
        revalidate();
        if (!invalid_) {
            finishCommit(cur);
        }
        event->accept();
        return;
    }
    QLineEdit::keyPressEvent(event);
}

void InlineNameEditor::focusOutEvent(QFocusEvent* event) {
    QLineEdit::focusOutEvent(event);
    if (editing_) {
        finishCancel();
    }
}

} // namespace cviz
