#pragma once

#include "backend/ThemeManager.hpp"

#include <QFrame>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <Qsci/qsciscintilla.h>
#include <vector>

namespace cviz {

/**
 * Compact collapsible inline Find & Replace bar attached to a QsciScintilla editor.
 * Supports live match counts, case sensitivity, QScintilla indicator highlights, and atomic Replace All.
 */
class FindReplaceBar final : public QFrame {
    Q_OBJECT
public:
    explicit FindReplaceBar(QsciScintilla* editor, QWidget* parent = nullptr);

    void applyTheme(const Theme& theme);
    void open(bool withReplace);
    void closeBar();
    void refreshIfVisible();

private:
    struct FindMatch {
        int line = 0;
        int col = 0;
        int len = 0;
    };

    void clearHighlights();
    void updateHighlights(bool selectNearest);
    void updateIcons();
    void findStep(int delta);
    void replaceCurrentMatch();
    void replaceAllMatches();

    Theme theme_;
    QsciScintilla* editor_ = nullptr;
    int findIndicator_ = -1;

    QPushButton* toggleReplaceBtn_ = nullptr;
    QLineEdit* findEdit_ = nullptr;
    QLabel* countLbl_ = nullptr;
    QPushButton* btnCase_ = nullptr;
    QPushButton* btnPrev_ = nullptr;
    QPushButton* btnNext_ = nullptr;
    QPushButton* btnClose_ = nullptr;
    QWidget* replaceRow_ = nullptr;
    QLineEdit* replaceEdit_ = nullptr;

    std::vector<FindMatch> matches_;
    int currentIdx_ = -1;
};

} // namespace cviz
