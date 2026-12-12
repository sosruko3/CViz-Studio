#pragma once

#include "backend/ThemeManager.hpp"
#include "core/TraceModel.hpp"

#include <QLabel>
#include <QListWidget>
#include <QWidget>

namespace cviz {

class CallStackDock final : public QWidget {
    Q_OBJECT
public:
    explicit CallStackDock(QWidget* parent = nullptr);

    void applyTheme(const Theme& theme);
    void renderStep(const TraceStep* step, int selectedFrameIdx);

signals:
    void frameSelected(int index);

private:
    void setupUi();

    Theme theme_;
    QLabel* depthLbl_ = nullptr;
    QLabel* metaLbl_ = nullptr;
    QListWidget* stackList_ = nullptr;
};

} // namespace cviz
