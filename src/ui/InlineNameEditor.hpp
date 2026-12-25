#pragma once

#include "backend/ThemeManager.hpp"

#include <QLineEdit>
#include <QString>
#include <functional>

namespace cviz {

/**
 * Lightweight inline QLineEdit shared across project tabs, CodeHeaderBar, and
 * WorldCanvasView island title bars. Uses visual-first validation (accent border
 * when valid, red border/text tint when invalid or duplicate) with zero popups.
 */
class InlineNameEditor final : public QLineEdit {
    Q_OBJECT
public:
    using Validator = std::function<QString(const QString& candidate)>;

    explicit InlineNameEditor(QWidget* parent = nullptr);

    void applyTheme(const Theme& theme);

    // Start an inline edit session. When allowUnchangedCancel is true (rename mode),
    // leaving text equal to initialText stays valid and Enter cleanly cancels as a no-op.
    void beginEdit(
        const QString& initialText,
        bool selectBasenameOnly,
        Validator validator,
        const QString& placeholder = {},
        bool allowUnchangedCancel = true
    );
    void cancelEdit();

    bool isEditing() const { return editing_; }
    bool isInvalid() const { return invalid_; }

signals:
    void committed(const QString& newText);
    void cancelled();

protected:
    void keyPressEvent(QKeyEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;

private:
    void revalidate();
    void updateVisualStyle();
    void finishCommit(const QString& value);
    void finishCancel();

    Theme theme_;
    Validator validator_;
    QString initialText_;
    bool allowUnchangedCancel_ = true;
    bool editing_ = false;
    bool invalid_ = false;
};

} // namespace cviz
