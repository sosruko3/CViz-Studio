#pragma once

#include "backend/ThemeManager.hpp"
#include "core/TraceModel.hpp"

#include <QFrame>
#include <QLabel>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSplitter>
#include <QWidget>

namespace cviz {

/**
 * Split bottom/side panel placing Console (stdout) on top and single-line key=value Variables below.
 * Console auto-compacts when stdout is empty unless pinned open, preserving maximum vertical rows
 * for locals and function arguments.
 */
class ConsoleVarsDock final : public QWidget {
    Q_OBJECT
public:
    explicit ConsoleVarsDock(QWidget* parent = nullptr);

    void applyTheme(const Theme& theme);
    void setShowVarAddresses(bool show);
    void renderStep(
        const TraceStep* step,
        const TraceStep* prevStep,
        int selectedFrameIdx,
        bool traceTruncated
    );

signals:
    void showVarAddressesChanged(bool show);

private:
    void setupUi();
    void resizeEvent(QResizeEvent* event) override;
    void updateConsoleToggleLabel(int outLines);
    void updateIcons();
    void syncConsoleSplitHeight(bool expanded);

    Theme theme_;
    QFrame* alertBanner_ = nullptr;
    QLabel* alertTitle_ = nullptr;
    QLabel* alertBody_ = nullptr;

    QSplitter* split_ = nullptr;
    QPushButton* btnConsoleToggle_ = nullptr;
    QPushButton* btnCopyConsole_ = nullptr;
    QPlainTextEdit* consoleBox_ = nullptr;
    bool consoleExpanded_ = false;
    bool consoleUserPinned_ = false;
    bool userDraggedSplitter_ = false;
    int lastOutLines_ = 0;
    bool lastVarsEmpty_ = true;
    QString lastOutput_;

    QLabel* varsTitle_ = nullptr;
    QPushButton* btnVarAddrs_ = nullptr;
    QListWidget* varsList_ = nullptr;
    bool showVarAddresses_ = false;

    const TraceStep* lastStep_ = nullptr;
    const TraceStep* lastPrevStep_ = nullptr;
    int lastSelectedFrameIdx_ = 0;
    bool lastTraceTruncated_ = false;
};

} // namespace cviz
