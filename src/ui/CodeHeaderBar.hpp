#pragma once

#include "backend/ThemeManager.hpp"
#include "ui/InlineNameEditor.hpp"

#include <QComboBox>
#include <QLabel>
#include <QList>
#include <QPair>
#include <QPushButton>
#include <QString>
#include <QTimer>
#include <QWidget>

namespace cviz {

/**
 * Compact header embedded directly into the Right (C / C++ Source) wing bar:
 *   [fileCombo ▾] [●] [▶/■]  [status chip]
 * File combo uses AdjustToMinimumContentsLengthWithIcon so long names never push
 * [▶/■] or wing [✕] off the narrow 14" header.
 */
class CodeHeaderBar final : public QWidget {
    Q_OBJECT
public:
    explicit CodeHeaderBar(QWidget* parent = nullptr);

    void setTargets(const QList<QPair<QString, QString>>& displayAndPath, const QString& activePath);
    QString currentTargetPath() const;
    void setActiveTargetIsProject(bool isProject);

    void beginInlineRename(
        const QString& initialName,
        bool selectBasenameOnly,
        InlineNameEditor::Validator validator
    );
    bool cancelInlineRename();
    InlineNameEditor* inlineNameEditor() const { return renameEdit_; }

    void setDirty(bool dirty);
    void setRunning(bool running);
    void setStatusMessage(const QString& text, bool persistent = false, bool isError = false);
    void applyTheme(const Theme& theme);

signals:
    void targetSelected(const QString& targetPath);
    void runOrCancelRequested();
    void renameTargetRequested();
    void renameTargetCommitted(const QString& newRawName);
    void addProjectFileRequested();
    void deleteTargetRequested();

private:
    void onComboContextMenu(const QPoint& pos);
    void updateIcons();
    void updateStatusStyle();

    Theme theme_;
    bool dirty_ = false;
    bool running_ = false;
    bool statusError_ = false;
    bool activeIsProject_ = false;

    QComboBox* fileCombo_ = nullptr;
    InlineNameEditor* renameEdit_ = nullptr;
    QLabel* dirtyDot_ = nullptr;
    QPushButton* btnRunCancel_ = nullptr;
    QLabel* statusChip_ = nullptr;
    QTimer toastTimer_;
};

} // namespace cviz
