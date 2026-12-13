#pragma once

#include "backend/ThemeManager.hpp"
#include "core/TraceHistoryAnalyzer.hpp"

#include <QFrame>
#include <QLabel>
#include <QPushButton>
#include <QSlider>
#include <vector>

namespace cviz {

class MiniTimelineSlider;

/**
 * Compact 32px playback strip fused directly below the active DsIslandItem:
 *   [◀] [▶/⏸] [▶]  [====TimelineSlider w/ Tier 1 ticks====]  [12/45]  [1×]
 */
class IslandMiniPlayer final : public QFrame {
    Q_OBJECT
public:
    explicit IslandMiniPlayer(QWidget* parent = nullptr);

    void updatePlayback(int currentStep, int totalSteps, bool playing, double speed);
    void setStepMarkers(const std::vector<TimelineMarker>& markers);
    void applyTheme(const Theme& theme);
    void cycleSpeed();

signals:
    void prevRequested();
    void togglePlayRequested();
    void nextRequested();
    void stepScrubbed(int stepIndex);
    void speedChanged(double speed);

protected:
    bool event(QEvent* ev) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;

private:
    static QString formatSpeedText(double spd);

    QPushButton* btnPrev_ = nullptr;
    QPushButton* btnPlay_ = nullptr;
    QPushButton* btnNext_ = nullptr;
    MiniTimelineSlider* stepSlider_ = nullptr;
    QLabel* counterLbl_ = nullptr;
    QPushButton* btnSpeed_ = nullptr;
    double speed_ = 1.0;
};

} // namespace cviz
