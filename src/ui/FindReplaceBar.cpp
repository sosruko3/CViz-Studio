#include "ui/FindReplaceBar.hpp"
#include "ui/IconFactory.hpp"
#include "ui/ThemeColor.hpp"

#include <QHBoxLayout>
#include <QKeySequence>
#include <QShortcut>
#include <QVBoxLayout>
#include <algorithm>

namespace cviz {

FindReplaceBar::FindReplaceBar(QsciScintilla* editor, QWidget* parent)
    : QFrame(parent), editor_(editor) {
    setObjectName("PanelHeaderBar");
    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(6, 4, 6, 4);
    lay->setSpacing(4);

    // Row 1: Find
    auto* row1 = new QHBoxLayout();
    row1->setContentsMargins(0, 0, 0, 0);
    row1->setSpacing(4);

    toggleReplaceBtn_ = new QPushButton(this);
    toggleReplaceBtn_->setObjectName("IconToolButton");
    toggleReplaceBtn_->setCheckable(true);
    toggleReplaceBtn_->setFixedSize(22, 24);
    toggleReplaceBtn_->setIconSize(QSize(12, 12));
    toggleReplaceBtn_->setToolTip("Toggle Replace (Ctrl+Shift+H)");

    findEdit_ = new QLineEdit(this);
    findEdit_->setPlaceholderText("Find…");
    findEdit_->setClearButtonEnabled(true);

    countLbl_ = new QLabel("0/0", this);
    countLbl_->setObjectName("MutedLabel");
    countLbl_->setMinimumWidth(36);
    countLbl_->setAlignment(Qt::AlignCenter);

    btnCase_ = new QPushButton("Aa", this);
    btnCase_->setObjectName("IconToolButton");
    btnCase_->setCheckable(true);
    btnCase_->setFixedSize(26, 24);
    btnCase_->setToolTip("Match Case");

    btnPrev_ = new QPushButton(this);
    btnPrev_->setObjectName("IconToolButton");
    btnPrev_->setFixedSize(24, 24);
    btnPrev_->setIconSize(QSize(13, 13));
    btnPrev_->setToolTip("Previous match (Shift+Enter)");

    btnNext_ = new QPushButton(this);
    btnNext_->setObjectName("IconToolButton");
    btnNext_->setFixedSize(24, 24);
    btnNext_->setIconSize(QSize(13, 13));
    btnNext_->setToolTip("Next match (Enter)");

    btnClose_ = new QPushButton(this);
    btnClose_->setObjectName("IconToolButton");
    btnClose_->setFixedSize(24, 24);
    btnClose_->setIconSize(QSize(13, 13));
    btnClose_->setToolTip("Close (Esc)");

    row1->addWidget(toggleReplaceBtn_);
    row1->addWidget(findEdit_, 1);
    row1->addWidget(countLbl_);
    row1->addWidget(btnCase_);
    row1->addWidget(btnPrev_);
    row1->addWidget(btnNext_);
    row1->addWidget(btnClose_);
    lay->addLayout(row1);

    // Row 2: Replace
    replaceRow_ = new QWidget(this);
    auto* row2 = new QHBoxLayout(replaceRow_);
    row2->setContentsMargins(26, 0, 0, 0);
    row2->setSpacing(4);

    replaceEdit_ = new QLineEdit(replaceRow_);
    replaceEdit_->setPlaceholderText("Replace with…");

    auto* btnRepOne = new QPushButton("Replace", replaceRow_);
    btnRepOne->setFixedHeight(24);
    auto* btnRepAll = new QPushButton("All", replaceRow_);
    btnRepAll->setFixedHeight(24);

    row2->addWidget(replaceEdit_, 1);
    row2->addWidget(btnRepOne);
    row2->addWidget(btnRepAll);
    replaceRow_->hide();
    lay->addWidget(replaceRow_);

    hide();

    if (editor_) {
        findIndicator_ = editor_->indicatorDefine(QsciScintilla::RoundBoxIndicator);
        editor_->setIndicatorDrawUnder(true, findIndicator_);
    }

    connect(toggleReplaceBtn_, &QPushButton::toggled, this, [this](bool show) {
        replaceRow_->setVisible(show);
        updateIcons();
    });
    connect(findEdit_, &QLineEdit::textChanged, this, [this](const QString&) {
        updateHighlights(true);
    });
    connect(findEdit_, &QLineEdit::returnPressed, this, [this]() { findStep(+1); });
    auto* scPrev = new QShortcut(QKeySequence("Shift+Return"), findEdit_, nullptr, nullptr, Qt::WidgetShortcut);
    connect(scPrev, &QShortcut::activated, this, [this]() { findStep(-1); });
    auto* scEsc = new QShortcut(QKeySequence(Qt::Key_Escape), this, nullptr, nullptr, Qt::WidgetWithChildrenShortcut);
    connect(scEsc, &QShortcut::activated, this, &FindReplaceBar::closeBar);

    connect(btnCase_, &QPushButton::toggled, this, [this](bool) { updateHighlights(true); });
    connect(btnPrev_, &QPushButton::clicked, this, [this]() { findStep(-1); });
    connect(btnNext_, &QPushButton::clicked, this, [this]() { findStep(+1); });
    connect(btnClose_, &QPushButton::clicked, this, &FindReplaceBar::closeBar);
    connect(btnRepOne, &QPushButton::clicked, this, &FindReplaceBar::replaceCurrentMatch);
    connect(btnRepAll, &QPushButton::clicked, this, &FindReplaceBar::replaceAllMatches);
    connect(replaceEdit_, &QLineEdit::returnPressed, this, &FindReplaceBar::replaceCurrentMatch);

    updateIcons();
}

void FindReplaceBar::updateIcons() {
    const QColor fg = themeColor(theme_, "text1", QColor("#cbd5e1"));
    toggleReplaceBtn_->setIcon(makeUiIcon(
        toggleReplaceBtn_->isChecked() ? UiIcon::ChevronDown : UiIcon::ChevronRight, fg, 12));
    btnPrev_->setIcon(makeUiIcon(UiIcon::ArrowUp, fg, 13));
    btnNext_->setIcon(makeUiIcon(UiIcon::ArrowDown, fg, 13));
    btnClose_->setIcon(makeUiIcon(UiIcon::Close, fg, 13));
}

void FindReplaceBar::applyTheme(const Theme& theme) {
    theme_ = theme;
    updateIcons();
    if (!editor_ || findIndicator_ < 0) return;
    QColor hi = themeColor(theme, "amber", QColor("#fbbf24"));
    QColor fill = hi;
    fill.setAlpha(68);
    editor_->setIndicatorForegroundColor(fill, findIndicator_);
    editor_->setIndicatorOutlineColor(hi, findIndicator_);
}

void FindReplaceBar::open(bool withReplace) {
    if (editor_ && editor_->hasSelectedText()) {
        const QString sel = editor_->selectedText();
        if (!sel.isEmpty() && !sel.contains('\n') && !sel.contains('\r')) {
            findEdit_->blockSignals(true);
            findEdit_->setText(sel);
            findEdit_->blockSignals(false);
        }
    }
    show();
    toggleReplaceBtn_->setChecked(withReplace);
    findEdit_->setFocus();
    findEdit_->selectAll();
    updateHighlights(true);
}

void FindReplaceBar::closeBar() {
    hide();
    clearHighlights();
    matches_.clear();
    currentIdx_ = -1;
    countLbl_->setText("0/0");
    if (editor_) editor_->setFocus();
}

void FindReplaceBar::refreshIfVisible() {
    if (isVisible()) {
        updateHighlights(false);
    }
}

void FindReplaceBar::clearHighlights() {
    if (!editor_ || findIndicator_ < 0 || editor_->lines() <= 0) return;
    const int lastLine = editor_->lines() - 1;
    const int lastCol = editor_->text(lastLine).size();
    editor_->clearIndicatorRange(0, 0, lastLine, lastCol, findIndicator_);
}

void FindReplaceBar::updateHighlights(bool selectNearest) {
    clearHighlights();
    matches_.clear();
    currentIdx_ = -1;

    if (!editor_) return;
    const QString needle = findEdit_->text();
    if (needle.isEmpty()) {
        countLbl_->setText("0/0");
        return;
    }

    const Qt::CaseSensitivity cs = btnCase_->isChecked() ? Qt::CaseSensitive : Qt::CaseInsensitive;
    const int lineCount = editor_->lines();
    for (int l = 0; l < lineCount; ++l) {
        QString txt = editor_->text(l);
        while (txt.endsWith('\n') || txt.endsWith('\r')) txt.chop(1);
        int from = 0;
        while (from <= txt.size() - needle.size()) {
            const int pos = static_cast<int>(txt.indexOf(needle, from, cs));
            if (pos < 0) break;
            matches_.push_back({l, pos, static_cast<int>(needle.size())});
            if (findIndicator_ >= 0) {
                editor_->fillIndicatorRange(l, pos, l, pos + static_cast<int>(needle.size()), findIndicator_);
            }
            from = pos + std::max(1, static_cast<int>(needle.size()));
        }
    }

    if (matches_.empty()) {
        countLbl_->setText("0/0");
        return;
    }

    int curLine = 0, curCol = 0;
    if (editor_->hasSelectedText()) {
        int l2 = 0, i2 = 0;
        editor_->getSelection(&curLine, &curCol, &l2, &i2);
    } else {
        editor_->getCursorPosition(&curLine, &curCol);
    }

    int chosen = 0;
    for (int i = 0; i < static_cast<int>(matches_.size()); ++i) {
        const auto& m = matches_[static_cast<size_t>(i)];
        if (m.line > curLine || (m.line == curLine && m.col >= curCol)) {
            chosen = i;
            break;
        }
    }
    currentIdx_ = chosen;
    countLbl_->setText(QString("%1/%2").arg(currentIdx_ + 1).arg(matches_.size()));

    if (selectNearest) {
        const auto& m = matches_[static_cast<size_t>(currentIdx_)];
        editor_->setSelection(m.line, m.col, m.line, m.col + m.len);
        editor_->ensureLineVisible(m.line);
    }
}

void FindReplaceBar::findStep(int delta) {
    if (!editor_) return;
    if (matches_.empty()) {
        updateHighlights(true);
        return;
    }
    const int n = static_cast<int>(matches_.size());
    if (currentIdx_ < 0) {
        currentIdx_ = (delta >= 0) ? 0 : (n - 1);
    } else {
        currentIdx_ = (currentIdx_ + delta + n) % n;
    }
    const auto& m = matches_[static_cast<size_t>(currentIdx_)];
    editor_->setSelection(m.line, m.col, m.line, m.col + m.len);
    editor_->ensureLineVisible(m.line);
    countLbl_->setText(QString("%1/%2").arg(currentIdx_ + 1).arg(n));
}

void FindReplaceBar::replaceCurrentMatch() {
    if (!editor_) return;
    const QString needle = findEdit_->text();
    if (needle.isEmpty()) return;
    if (matches_.empty()) {
        updateHighlights(true);
        return;
    }

    const Qt::CaseSensitivity cs = btnCase_->isChecked() ? Qt::CaseSensitive : Qt::CaseInsensitive;
    if (!editor_->hasSelectedText() || editor_->selectedText().compare(needle, cs) != 0) {
        findStep(0);
        return;
    }

    editor_->beginUndoAction();
    editor_->replaceSelectedText(replaceEdit_->text());
    editor_->endUndoAction();
    updateHighlights(true);
}

void FindReplaceBar::replaceAllMatches() {
    if (!editor_) return;
    const QString needle = findEdit_->text();
    if (needle.isEmpty() || matches_.empty()) return;

    const QString rep = replaceEdit_->text();
    editor_->beginUndoAction();
    for (int i = static_cast<int>(matches_.size()) - 1; i >= 0; --i) {
        const auto& m = matches_[static_cast<size_t>(i)];
        editor_->setSelection(m.line, m.col, m.line, m.col + m.len);
        editor_->replaceSelectedText(rep);
    }
    editor_->endUndoAction();
    updateHighlights(false);
}

} // namespace cviz
