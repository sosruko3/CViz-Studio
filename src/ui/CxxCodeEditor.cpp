#include "ui/CxxCodeEditor.hpp"

#include <QEvent>
#include <QMouseEvent>
#include <QWheelEvent>
#include <Qsci/qscilexercpp.h>
#include <algorithm>
#include <climits>

namespace cviz {

namespace {

bool isCommentOrStringStyle(int style) {
    const int base = style & 0x3F; // strip QsciLexerCPP +64 inactive-code bit
    switch (base) {
        case QsciLexerCPP::Comment:
        case QsciLexerCPP::CommentLine:
        case QsciLexerCPP::CommentDoc:
        case QsciLexerCPP::CommentLineDoc:
        case QsciLexerCPP::PreProcessorComment:
        case QsciLexerCPP::PreProcessorCommentLineDoc:
        case QsciLexerCPP::DoubleQuotedString:
        case QsciLexerCPP::SingleQuotedString:
        case QsciLexerCPP::RawString:
        case QsciLexerCPP::UnclosedString:
            return true;
        default:
            return false;
    }
}

bool isLineCommentOrUnclosedStyle(int style) {
    const int base = style & 0x3F;
    return base == QsciLexerCPP::CommentLine ||
           base == QsciLexerCPP::CommentLineDoc ||
           base == QsciLexerCPP::PreProcessorCommentLineDoc ||
           base == QsciLexerCPP::UnclosedString;
}

bool isWordChar(QChar c) {
    return c.isLetterOrNumber() || c == '_';
}

QString leadingWhitespace(const QString& s) {
    int i = 0;
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) ++i;
    return s.left(i);
}

QChar matchingClose(QChar openCh) {
    switch (openCh.unicode()) {
        case '{': return '}';
        case '(': return ')';
        case '[': return ']';
        case '"': return '"';
        case '\'': return '\'';
        default: return QChar();
    }
}

} // namespace

CxxCodeEditor::CxxCodeEditor(QWidget* parent)
    : QsciScintilla(parent) {
    setMouseTracking(true);
    if (viewport()) {
        viewport()->setMouseTracking(true);
        viewport()->installEventFilter(this);
    }
    gutterDwellTimer_.setSingleShot(true);
    gutterDwellTimer_.setInterval(240);
    connect(&gutterDwellTimer_, &QTimer::timeout, this, [this]() {
        if (hoveredGutterLine_ < 0 || hoveredGutterLine_ >= lines()) return;
        const unsigned long uLine = static_cast<unsigned long>(hoveredGutterLine_);
        const long linePos = SendScintilla(QsciScintillaBase::SCI_POSITIONFROMLINE, uLine);
        const int yTop = static_cast<int>(SendScintilla(QsciScintillaBase::SCI_POINTYFROMPOSITION, 0UL, linePos));
        const int lineH = static_cast<int>(SendScintilla(QsciScintillaBase::SCI_TEXTHEIGHT, uLine));
        const int annLines = static_cast<int>(SendScintilla(QsciScintillaBase::SCI_ANNOTATIONGETLINES, uLine));
        const int totalH = std::max(14, lineH * (1 + std::max(0, annLines)));
        const int vpW = viewport() ? viewport()->width() : width();
        emit gutterLineDwelled(hoveredGutterLine_, QRect(0, yTop, vpW, totalH));
    });
}

int CxxCodeEditor::clickableGutterWidth() const {
    return marginWidth(0) + marginWidth(1);
}

int CxxCodeEditor::totalLeftGutterWidth() const {
    return marginWidth(0) + marginWidth(1) + marginWidth(2);
}

int CxxCodeEditor::docLineAtPoint(const QPoint& vpPos) const {
    if (lines() <= 0) return -1;
    // Fix #1: query SCI_POSITIONFROMPOINT past totalLeftGutterWidth() (x inside margins returns -1 on Close)
    const long docPos = SendScintilla(
        SCI_POSITIONFROMPOINT,
        static_cast<unsigned long>(totalLeftGutterWidth() + 2),
        static_cast<long>(vpPos.y())
    );
    return static_cast<int>(
        SendScintilla(SCI_LINEFROMPOSITION, static_cast<unsigned long>(std::max(0L, docPos)))
    );
}

bool CxxCodeEditor::eventFilter(QObject* watched, QEvent* event) {
    if (watched == viewport()) {
        if (event->type() == QEvent::MouseButtonPress) {
            const auto* me = static_cast<QMouseEvent*>(event);
            const QPoint pos = me->pos();
            if (me->button() == Qt::LeftButton && pos.x() >= 0 && pos.x() < clickableGutterWidth()) {
                const int docLine = docLineAtPoint(pos);
                hoveredGutterLine_ = -1;
                gutterDwellTimer_.stop();
                if (docLine >= 0) {
                    emit gutterLineClicked(docLine);
                }
                return true; // Consume so Scintilla never highlights whole line or steals canvas focus
            }
        } else if (event->type() == QEvent::MouseButtonDblClick) {
            const auto* me = static_cast<QMouseEvent*>(event);
            const QPoint pos = me->pos();
            if (me->button() == Qt::LeftButton && pos.x() >= 0 && pos.x() < clickableGutterWidth()) {
                const int docLine = docLineAtPoint(pos);
                hoveredGutterLine_ = -1;
                gutterDwellTimer_.stop();
                if (docLine >= 0) {
                    emit gutterLineClicked(docLine);
                }
                return true; // Rapid toggle only: never trigger wing jump on double-click
            }
        } else if (event->type() == QEvent::MouseMove) {
            const auto* me = static_cast<QMouseEvent*>(event);
            const QPoint pos = me->pos();
            const int gutterW = totalLeftGutterWidth();
            if (pos.x() >= 0 && pos.x() < gutterW && lines() > 0) {
                const int docLine = docLineAtPoint(pos);
                if (docLine >= 0 && docLine != hoveredGutterLine_) {
                    hoveredGutterLine_ = docLine;
                    gutterDwellTimer_.start();
                }
            } else if (hoveredGutterLine_ >= 0) {
                hoveredGutterLine_ = -1;
                gutterDwellTimer_.stop();
                emit gutterHoverLeft();
            }
        } else if (event->type() == QEvent::Leave) {
            if (hoveredGutterLine_ >= 0) {
                hoveredGutterLine_ = -1;
                gutterDwellTimer_.stop();
                emit gutterHoverLeft();
            }
        }
    }
    return QsciScintilla::eventFilter(watched, event);
}

void CxxCodeEditor::wheelEvent(QWheelEvent* event) {
    hoveredGutterLine_ = -1;
    gutterDwellTimer_.stop();
    emit gutterDismissImmediate();
    QsciScintilla::wheelEvent(event);
}

QString CxxCodeEditor::lineContent(int line) const {
    if (line < 0 || line >= lines()) return {};
    QString s = text(line);
    while (s.endsWith('\n') || s.endsWith('\r')) s.chop(1);
    return s;
}

bool CxxCodeEditor::isInStringOrComment(int line, int col) const {
    const long pos = positionFromLineIndex(line, col);
    if (pos < 0) return false;
    const int styleHere = static_cast<int>(SendScintilla(SCI_GETSTYLEAT, static_cast<unsigned long>(pos)));
    if (isCommentOrStringStyle(styleHere)) return true;
    if (pos > 0) {
        const int stylePrev = static_cast<int>(SendScintilla(SCI_GETSTYLEAT, static_cast<unsigned long>(pos - 1)));
        if (isLineCommentOrUnclosedStyle(stylePrev)) return true;
    }
    return false;
}

bool CxxCodeEditor::isEscapedAt(const QString& content, int col) const {
    int backslashes = 0;
    int i = col - 1;
    while (i >= 0 && i < content.size() && content[i] == '\\') {
        ++backslashes;
        --i;
    }
    return (backslashes % 2) == 1;
}

void CxxCodeEditor::selectedLineRange(int& outStart, int& outEnd) const {
    if (hasSelectedText()) {
        int l1 = 0, i1 = 0, l2 = 0, i2 = 0;
        getSelection(&l1, &i1, &l2, &i2);
        if (l2 > l1 && i2 == 0) --l2;
        outStart = std::max(0, l1);
        outEnd = std::min(lines() - 1, l2);
    } else {
        int l = 0, i = 0;
        getCursorPosition(&l, &i);
        outStart = l;
        outEnd = l;
    }
}

bool CxxCodeEditor::handleAutoPairOrWrap(QChar openCh, QChar closeCh) {
    if (hasSelectedText()) {
        int l1 = 0, i1 = 0, l2 = 0, i2 = 0;
        getSelection(&l1, &i1, &l2, &i2);
        const QString sel = selectedText();
        beginUndoAction();
        replaceSelectedText(QString(openCh) + sel + QString(closeCh));
        // Re-select the wrapped inner text
        if (l1 == l2) {
            setSelection(l1, i1 + 1, l2, i2 + 1);
        } else {
            setSelection(l1, i1 + 1, l2, i2);
        }
        endUndoAction();
        return true;
    }

    int line = 0, col = 0;
    getCursorPosition(&line, &col);
    const QString content = lineContent(line);
    const QChar nextCh = (col < content.size()) ? content[col] : QChar();
    const QChar prevCh = (col > 0 && col <= content.size()) ? content[col - 1] : QChar();

    // Quotes: skip-over if next char matches an unescaped closing quote
    if (openCh == closeCh) {
        if (nextCh == closeCh && !isEscapedAt(content, col)) {
            setCursorPosition(line, col + 1);
            return true;
        }
        // Don't auto-close quotes inside comments/strings or right after word/escape chars (e.g. don't, C++ digit sep 1'000)
        if (isInStringOrComment(line, col) || isEscapedAt(content, col) ||
            (openCh == '\'' && isWordChar(prevCh)) || isWordChar(nextCh)) {
            return false;
        }
    } else {
        // Brackets: skip auto-close inside strings/comments or directly before identifier/digit
        if (isInStringOrComment(line, col) || isWordChar(nextCh)) {
            return false;
        }
    }

    beginUndoAction();
    insertAt(QString(openCh) + QString(closeCh), line, col);
    setCursorPosition(line, col + 1);
    endUndoAction();
    return true;
}

bool CxxCodeEditor::handleClosingChar(QChar closeCh) {
    if (hasSelectedText()) return false;

    int line = 0, col = 0;
    getCursorPosition(&line, &col);
    const QString content = lineContent(line);
    const QChar nextCh = (col < content.size()) ? content[col] : QChar();

    // Skip-over existing matching closing bracket
    if (nextCh == closeCh) {
        setCursorPosition(line, col + 1);
        return true;
    }

    // Auto-outdent '}' when typed on a whitespace-only line with >= 2 spaces
    if (closeCh == '}' && !isInStringOrComment(line, col)) {
        const QString prefix = content.left(col);
        const bool onlySpaces = !prefix.isEmpty() && std::all_of(prefix.begin(), prefix.end(), [](QChar c) {
            return c == ' ' || c == '\t';
        });
        if (onlySpaces && prefix.endsWith("  ")) {
            beginUndoAction();
            setSelection(line, col - 2, line, col);
            replaceSelectedText("}");
            setCursorPosition(line, col - 1);
            endUndoAction();
            return true;
        }
    }

    return false;
}

bool CxxCodeEditor::handleSmartEnter() {
    if (hasSelectedText()) return false;

    int line = 0, col = 0;
    getCursorPosition(&line, &col);
    const QString content = lineContent(line);
    const QString baseIndent = leadingWhitespace(content);
    const QChar prevCh = (col > 0 && col <= content.size()) ? content[col - 1] : QChar();
    const QChar nextCh = (col < content.size()) ? content[col] : QChar();

    // Case 1: Cursor between '{' and '}' -> expand 3-line indented block
    if (prevCh == '{' && nextCh == '}') {
        const QString middleIndent = baseIndent + "  ";
        beginUndoAction();
        insertAt("\n" + middleIndent + "\n" + baseIndent, line, col);
        setCursorPosition(line + 1, middleIndent.size());
        endUndoAction();
        return true;
    }

    // Case 2: Trailing '{' before cursor (outside string/comment) -> indent +2
    if (content.left(col).trimmed().endsWith('{') && !isInStringOrComment(line, col)) {
        const QString nextIndent = baseIndent + "  ";
        beginUndoAction();
        insertAt("\n" + nextIndent, line, col);
        setCursorPosition(line + 1, nextIndent.size());
        endUndoAction();
        return true;
    }

    return false;
}

bool CxxCodeEditor::handlePairBackspace() {
    if (hasSelectedText()) return false;

    int line = 0, col = 0;
    getCursorPosition(&line, &col);
    if (col <= 0) return false;

    const QString content = lineContent(line);
    if (col >= content.size()) return false;

    const QChar prevCh = content[col - 1];
    const QChar nextCh = content[col];
    const QChar expected = matchingClose(prevCh);
    if (!expected.isNull() && expected == nextCh) {
        beginUndoAction();
        setSelection(line, col - 1, line, col + 1);
        removeSelectedText();
        setCursorPosition(line, col - 1);
        endUndoAction();
        return true;
    }
    return false;
}

void CxxCodeEditor::toggleLineComment() {
    if (lines() <= 0) return;

    int startLine = 0, endLine = 0;
    selectedLineRange(startLine, endLine);

    bool allCommented = true;
    bool hasAnyNonEmpty = false;
    int minIndent = INT_MAX;

    for (int l = startLine; l <= endLine; ++l) {
        const QString c = lineContent(l);
        if (c.trimmed().isEmpty()) continue;
        hasAnyNonEmpty = true;
        const int indent = leadingWhitespace(c).size();
        minIndent = std::min(minIndent, indent);
        if (!c.mid(indent).startsWith("//")) {
            allCommented = false;
        }
    }

    if (!hasAnyNonEmpty) {
        // Comment empty current line directly
        const QString ind = leadingWhitespace(lineContent(startLine));
        beginUndoAction();
        insertAt("// ", startLine, ind.size());
        setCursorPosition(startLine, ind.size() + 3);
        endUndoAction();
        return;
    }

    int curLine = 0, curCol = 0;
    getCursorPosition(&curLine, &curCol);
    const bool hadSel = hasSelectedText();

    beginUndoAction();
    if (allCommented) {
        for (int l = startLine; l <= endLine; ++l) {
            const QString c = lineContent(l);
            if (c.trimmed().isEmpty()) continue;
            const int indent = leadingWhitespace(c).size();
            const int removeLen = c.mid(indent).startsWith("// ") ? 3 : 2;
            setSelection(l, indent, l, indent + removeLen);
            removeSelectedText();
            if (l == curLine && curCol > indent) {
                curCol = std::max(indent, curCol - removeLen);
            }
        }
    } else {
        const int insCol = (minIndent == INT_MAX) ? 0 : minIndent;
        for (int l = startLine; l <= endLine; ++l) {
            const QString c = lineContent(l);
            if (c.trimmed().isEmpty()) continue;
            insertAt("// ", l, insCol);
            if (l == curLine && curCol >= insCol) {
                curCol += 3;
            }
        }
    }
    if (hadSel) {
        setSelection(startLine, 0, endLine, lineContent(endLine).size());
    } else {
        setCursorPosition(curLine, curCol);
    }
    endUndoAction();
}

void CxxCodeEditor::moveSelectedLines(int direction) {
    if (lines() <= 1 || (direction != -1 && direction != 1)) return;

    int startLine = 0, endLine = 0;
    selectedLineRange(startLine, endLine);

    if (direction == -1 && startLine == 0) return;
    if (direction == 1 && endLine >= lines() - 1) return;

    const bool hadSel = hasSelectedText();
    int curLine = 0, curCol = 0;
    getCursorPosition(&curLine, &curCol);

    const int rangeStart = (direction == -1) ? (startLine - 1) : startLine;
    const int rangeEnd = (direction == -1) ? endLine : (endLine + 1);

    QStringList slice;
    slice.reserve(rangeEnd - rangeStart + 1);
    for (int l = rangeStart; l <= rangeEnd; ++l) {
        slice.push_back(lineContent(l));
    }

    if (direction == -1) {
        // Move first element (startLine - 1) to end
        const QString moved = slice.takeFirst();
        slice.push_back(moved);
    } else {
        // Move last element (endLine + 1) to front
        const QString moved = slice.takeLast();
        slice.push_front(moved);
    }

    beginUndoAction();
    setSelection(rangeStart, 0, rangeEnd, lineContent(rangeEnd).size());
    replaceSelectedText(slice.join('\n'));
    if (hadSel) {
        const int ns = startLine + direction;
        const int ne = endLine + direction;
        setSelection(ns, 0, ne, lineContent(ne).size());
    } else {
        setCursorPosition(curLine + direction, curCol);
    }
    endUndoAction();
}

void CxxCodeEditor::duplicateLineOrSelection() {
    if (hasSelectedText()) {
        int l1 = 0, i1 = 0, l2 = 0, i2 = 0;
        getSelection(&l1, &i1, &l2, &i2);
        const QString sel = selectedText();
        beginUndoAction();
        insertAt(sel, l2, i2);
        // Select the newly inserted duplicate
        const QStringList parts = sel.split('\n');
        if (parts.size() == 1) {
            setSelection(l2, i2, l2, i2 + sel.size());
        } else {
            setSelection(l2, i2, l2 + static_cast<int>(parts.size()) - 1, parts.last().size());
        }
        endUndoAction();
        return;
    }

    int line = 0, col = 0;
    getCursorPosition(&line, &col);
    const QString content = lineContent(line);
    beginUndoAction();
    insertAt("\n" + content, line, content.size());
    setCursorPosition(line + 1, col);
    endUndoAction();
}

void CxxCodeEditor::keyPressEvent(QKeyEvent* event) {
    hoveredGutterLine_ = -1;
    gutterDwellTimer_.stop();
    emit gutterDismissImmediate();

    const Qt::KeyboardModifiers mods = event->modifiers();
    const int key = event->key();

    // Yield navigation/confirm keys when autocomplete popup is open
    if (isListActive()) {
        if (key == Qt::Key_Return || key == Qt::Key_Enter ||
            key == Qt::Key_Tab || key == Qt::Key_Up ||
            key == Qt::Key_Down || key == Qt::Key_Escape) {
            QsciScintilla::keyPressEvent(event);
            return;
        }
    }

    // Manual autocomplete trigger: Ctrl+Shift+Space
    if ((mods & Qt::ControlModifier) && (mods & Qt::ShiftModifier) &&
        !(mods & Qt::AltModifier) && key == Qt::Key_Space) {
        autoCompleteFromAll();
        event->accept();
        return;
    }

    // Toggle line comment: Ctrl+/ OR Turkish-keyboard-friendly Ctrl+.
    if ((mods & Qt::ControlModifier) && !(mods & Qt::AltModifier) &&
        (key == Qt::Key_Slash || key == Qt::Key_Period)) {
        toggleLineComment();
        event->accept();
        return;
    }

    // Duplicate line/selection: Ctrl+Shift+D
    if ((mods & Qt::ControlModifier) && (mods & Qt::ShiftModifier) &&
        !(mods & Qt::AltModifier) && key == Qt::Key_D) {
        duplicateLineOrSelection();
        event->accept();
        return;
    }

    // Move line(s) up / down: Alt+Up / Alt+Down
    if (mods == Qt::AltModifier && (key == Qt::Key_Up || key == Qt::Key_Down)) {
        moveSelectedLines(key == Qt::Key_Up ? -1 : 1);
        event->accept();
        return;
    }

    // Smart Enter (no Ctrl/Alt/Shift modifiers)
    if ((key == Qt::Key_Return || key == Qt::Key_Enter) &&
        (mods == Qt::NoModifier || mods == Qt::KeypadModifier)) {
        if (handleSmartEnter()) {
            event->accept();
            return;
        }
    }

    // Pair Backspace
    if (key == Qt::Key_Backspace && mods == Qt::NoModifier) {
        if (handlePairBackspace()) {
            event->accept();
            return;
        }
    }

    // Delimiter auto-close, wrap, skip-over, and auto-outdent
    // Inspect event->text() directly so Turkish AltGr ({, }, [, ]) works identically to US keyboards
    const QString txt = event->text();
    if (txt.size() == 1 && !(mods & Qt::MetaModifier)) {
        const QChar ch = txt[0];
        const QChar closeForOpen = matchingClose(ch);
        if (!closeForOpen.isNull()) {
            if (handleAutoPairOrWrap(ch, closeForOpen)) {
                event->accept();
                return;
            }
        } else if (ch == '}' || ch == ')' || ch == ']') {
            if (handleClosingChar(ch)) {
                event->accept();
                return;
            }
        }
    }

    QsciScintilla::keyPressEvent(event);
}

} // namespace cviz
