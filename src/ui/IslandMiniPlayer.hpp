#pragma once

#include "backend/ThemeManager.hpp"
#include "core/TimelineChapterAnalyzer.hpp"
#include "core/TraceHistoryAnalyzer.hpp"

#include <QFrame>
#include <QLabel>
#include <QPointer>
#include <QPushButton>
#include <QSlider>
#include <vector>

namespace cviz {

class MiniTimelineSlider;

/**
 * Compact 32px playback strip fused directly below the active DsIslandItem:
 *   [◀] [▶/⏸] [▶]  [====Chaptered TimelineSlider w/ Hover Pill====]  [12/45]  [1×]
 */
class IslandMiniPlayer final : public QFrame {
    Q_OBJECT
public:
    explicit IslandMiniPlayer(QWidget* parent = nullptr);
    ~IslandMiniPlayer() override;

    void updatePlayback(int currentStep, int totalSteps, bool playing, double speed);
    void setStepMarkers(const std::vector<TimelineMarker>& markers);
    void setTimelineAnalysis(const TimelineAnalysis* analysis);
    void applyTheme(const Theme& theme);
    void cycleSpeed();

    // Test & inspection helpers
    void previewStepForTest(int stepIndex, int sliderLocalX = -1);
    bool isHoverPreviewVisible() const;
    QString hoverPreviewText() const;

signals:
    void prevRequested();
    void togglePlayRequested();
    void nextRequested();
    void stepScrubbed(int stepIndex);
    void speedChanged(double speed);

protected:
    bool event(QEvent* ev) override;
    void hideEvent(QHideEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;

private:
    static QString formatSpeedText(double spd);
    void updateIcons();
    void updateHoverPill(int stepIndex, int sliderLocalX);
    void hideHoverPill();

    QPushButton* btnPrev_ = nullptr;
    QPushButton* btnPlay_ = nullptr;
    QPushButton* btnNext_ = nullptr;
    MiniTimelineSlider* stepSlider_ = nullptr;
    QLabel* counterLbl_ = nullptr;
    QPushButton* btnSpeed_ = nullptr;
    QPointer<QLabel> hoverPill_;
    TimelineAnalysis timeline_;
    Theme theme_;
    bool playing_ = false;
    double speed_ = 1.0;
};

} // namespace cviz
