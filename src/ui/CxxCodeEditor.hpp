#pragma once

#include <QKeyEvent>
#include <QRect>
#include <QTimer>
#include <Qsci/qsciscintilla.h>

namespace cviz {

/**
 * QsciScintilla subclass providing Turkish-keyboard-safe smart C/C++ typing helpers:
 * - Lexer-aware auto-close pairs: {}, (), [], "", ''
 * - Selection wrapping, skip-over closing chars, pair Backspace
 * - Smart 2-space Enter ({|} 3-line block expand, +2 after '{'), auto-outdent on '}'
 * - Toggle line comment (Ctrl+/ and Ctrl+.), Move lines (Alt+Up/Down), Duplicate (Ctrl+Shift+D)
 * - Manual autocomplete trigger (Ctrl+Space)
 */
class CxxCodeEditor final : public QsciScintilla {
    Q_OBJECT
public:
    explicit CxxCodeEditor(QWidget* parent = nullptr);

    void toggleLineComment();
    void moveSelectedLines(int direction); // -1 = up, +1 = down
    void duplicateLineOrSelection();

signals:
    void gutterLineClicked(int lineZeroBased);
    void gutterLineDwelled(int lineZeroBased, const QRect& lineViewportRect);
    void gutterHoverLeft();
    void gutterDismissImmediate();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;

private:
    QString lineContent(int line) const;
    bool isInStringOrComment(int line, int col) const;
    bool isEscapedAt(const QString& content, int col) const;
    bool handleAutoPairOrWrap(QChar openCh, QChar closeCh);
    bool handleClosingChar(QChar closeCh);
    bool handleSmartEnter();
    bool handlePairBackspace();
    void selectedLineRange(int& outStart, int& outEnd) const;
    int clickableGutterWidth() const;
    int totalLeftGutterWidth() const;
    int docLineAtPoint(const QPoint& vpPos) const;

    QTimer gutterDwellTimer_;
    int hoveredGutterLine_ = -1;
};

} // namespace cviz
