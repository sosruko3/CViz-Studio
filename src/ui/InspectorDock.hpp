#pragma once

#include "backend/ThemeManager.hpp"
#include "core/TraceModel.hpp"

#include <QFrame>
#include <QLabel>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSplitter>
#include <QTableWidget>
#include <QWidget>

namespace cviz {

class InspectorDock final : public QWidget {
    Q_OBJECT
public:
    explicit InspectorDock(QWidget* parent = nullptr);

    void applyTheme(const Theme& theme);
    void setShowVarAddresses(bool show);
    void renderStep(
        const TraceStep* step,
        const TraceStep* prevStep,
        int selectedFrameIdx,
        bool traceTruncated
    );

signals:
    void frameSelected(int index);
    void showVarAddressesChanged(bool show);

private:
    void setupUi();

    Theme theme_;
    QLabel* metaLbl_ = nullptr;
    QFrame* alertBanner_ = nullptr;
    QLabel* alertTitle_ = nullptr;
    QLabel* alertBody_ = nullptr;

    QSplitter* split_ = nullptr;
    QListWidget* stackList_ = nullptr;
    bool userDraggedSplitter_ = false;
    QLabel* varsTitle_ = nullptr;
    QPushButton* btnVarAddrs_ = nullptr;
    QTableWidget* varsTable_ = nullptr;
    bool showVarAddresses_ = false;
    const TraceStep* lastStep_ = nullptr;
    const TraceStep* lastPrevStep_ = nullptr;
    int lastSelectedFrameIdx_ = 0;
    bool lastTraceTruncated_ = false;

    QPushButton* btnConsoleToggle_ = nullptr;
    QPlainTextEdit* consoleBox_ = nullptr;
    bool consoleExpanded_ = false;
    bool consoleUserPinned_ = false;
};

} // namespace cviz
