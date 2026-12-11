#pragma once

#include "backend/ThemeManager.hpp"
#include "core/TraceHistoryAnalyzer.hpp"

#include <QFrame>
#include <QLabel>
#include <QPushButton>
#include <QStringList>

namespace cviz {

class CanvasSelectionHud final : public QFrame {
    Q_OBJECT
public:
    explicit CanvasSelectionHud(QWidget* parent = nullptr);

    void setTheme(const Theme& theme);
    void setNodeSelection(
        const NodeHistory& history,
        int currentStep,
        bool presentInStep,
        const QString& valuePreview,
        const QStringList& incomingRefs
    );
    void setEdgeSelection(
        const EdgeHistory& history,
        int currentStep,
        bool presentInStep
    );
    void clear();

signals:
    void jumpPrimaryRequested();
    void prevChangeRequested();
    void nextChangeRequested();
    void clearRequested();

private:
    void updateButtonStates(const std::vector<int>& steps, int currentStep, int primaryStep, const QString& primaryLabel, const QString& primaryTip);

    QLabel* badgeDot_ = nullptr;
    QLabel* titleLbl_ = nullptr;
    QLabel* metaLbl_ = nullptr;
    QLabel* statusPill_ = nullptr;
    QPushButton* btnPrimary_ = nullptr;
    QPushButton* btnPrev_ = nullptr;
    QPushButton* btnNext_ = nullptr;
    QPushButton* btnClear_ = nullptr;

    Theme theme_;
    bool active_ = false;
};

} // namespace cviz
