#pragma once

#include "backend/ThemeManager.hpp"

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
 *   [fileCombo ▾] [●] [+] [▶/■]  [status chip]
 * File combo uses AdjustToMinimumContentsLengthWithIcon so long names never push
 * [+], [▶/■], or wing [✕] off the narrow 14" header.
 */
class CodeHeaderBar final : public QWidget {
    Q_OBJECT
public:
    explicit CodeHeaderBar(QWidget* parent = nullptr);

    void setTargets(const QList<QPair<QString, QString>>& displayAndPath, const QString& activePath);
    QString currentTargetPath() const;

    void setDirty(bool dirty);
    void setRunning(bool running);
    void setStatusMessage(const QString& text, bool persistent = false, bool isError = false);
    void applyTheme(const Theme& theme);

signals:
    void targetSelected(const QString& targetPath);
    void newFileRequested();
    void runOrCancelRequested();

private:
    void updateIcons();
    void updateStatusStyle();

    Theme theme_;
    bool dirty_ = false;
    bool running_ = false;
    bool statusError_ = false;

    QComboBox* fileCombo_ = nullptr;
    QLabel* dirtyDot_ = nullptr;
    QPushButton* btnNew_ = nullptr;
    QPushButton* btnRunCancel_ = nullptr;
    QLabel* statusChip_ = nullptr;
    QTimer toastTimer_;
};

} // namespace cviz
