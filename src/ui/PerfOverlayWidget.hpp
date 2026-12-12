#pragma once

#include "backend/ThemeManager.hpp"

#include <QElapsedTimer>
#include <QTimer>
#include <QWidget>
#include <array>

namespace cviz {

/**
 * Lightweight, opt-in micro frame profiler overlay for WorldCanvasView.
 * - Default hidden (zero measurement or paint overhead).
 * - Transparent to mouse events (never blocks canvas clicks or drags).
 * - Throttles its own repaint to 20Hz during motion and stops all timers
 *   after 350ms of inactivity (0W idle).
 */
class PerfOverlayWidget final : public QWidget {
    Q_OBJECT
public:
    explicit PerfOverlayWidget(QWidget* parent = nullptr);

    void setTheme(const Theme& theme);
    void setTargetRefreshHz(double hz);
    void recordFrame(double paintMs, double overlayMs, double frameDtMs);

protected:
    void paintEvent(QPaintEvent* event) override;
    void hideEvent(QHideEvent* event) override;

private:
    static constexpr int kCapacity = 120;

    struct FrameSample {
        double paintMs = 0.0;
        double overlayMs = 0.0;
        double frameDtMs = 0.0;
    };

    Theme theme_;
    double targetHz_ = 120.0;

    std::array<FrameSample, kCapacity> ring_{};
    int writeIdx_ = 0;
    int count_ = 0;

    double lastOverlayMs_ = 0.0;
    bool isIdle_ = true;

    QTimer repaintThrottle_;
    QTimer idleDecayTimer_;
    QElapsedTimer fpsWindow_;
    int fpsFrames_ = 0;
    double measuredFps_ = 0.0;
};

} // namespace cviz
