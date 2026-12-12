#pragma once

#include <QEasingCurve>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QObject>
#include <QScreen>
#include <QTimer>
#include <QWidget>
#include <algorithm>
#include <cmath>
#include <functional>

namespace cviz {

/**
 * Screen-refresh-matched OutCubic animator replacing Qt's ~60Hz QVariantAnimation.
 * Queries QScreen::refreshRate() (e.g., 8ms tick on 120Hz displays, 6ms on 144Hz),
 * uses wall-clock QElapsedTimer + Qt::PreciseTimer, and consumes 0W when idle.
 */
class SmoothAnimator final : public QObject {
    Q_OBJECT
public:
    explicit SmoothAnimator(QObject* parent = nullptr)
        : QObject(parent) {
        timer_.setTimerType(Qt::PreciseTimer);
        connect(&timer_, &QTimer::timeout, this, &SmoothAnimator::onTick);
    }

    void setTargetWidget(QWidget* w) { targetWidget_ = w; }

    double refreshHz() const {
        QScreen* scr = targetWidget_ ? targetWidget_->screen() : nullptr;
        if (!scr) scr = QGuiApplication::primaryScreen();
        if (scr && scr->refreshRate() > 1.0) {
            return scr->refreshRate();
        }
        return 60.0;
    }

    bool isRunning() const { return timer_.isActive(); }

    void start(
        int durationMs,
        std::function<void(qreal easedProgress)> onStep,
        std::function<void()> onFinished = {}
    ) {
        stop();
        durationMs_ = std::max(16, durationMs);
        onStep_ = std::move(onStep);
        onFinished_ = std::move(onFinished);

        const int intervalMs = std::clamp(static_cast<int>(std::floor(1000.0 / refreshHz())), 4, 16);
        timer_.setInterval(intervalMs);
        clock_.start();
        timer_.start();
    }

    void stop() {
        if (timer_.isActive()) {
            timer_.stop();
        }
    }

private:
    void onTick() {
        const qreal raw = std::clamp(
            static_cast<qreal>(clock_.nsecsElapsed()) / (static_cast<qreal>(durationMs_) * 1000000.0),
            0.0,
            1.0
        );
        const qreal eased = easing_.valueForProgress(raw);
        if (raw >= 1.0) {
            timer_.stop();
            auto stepFn = onStep_;
            auto finFn = onFinished_;
            if (stepFn) stepFn(1.0);
            if (finFn) finFn();
            return;
        }
        if (onStep_) onStep_(eased);
    }

    QWidget* targetWidget_ = nullptr;
    QTimer timer_;
    QElapsedTimer clock_;
    QEasingCurve easing_{QEasingCurve::OutCubic};
    int durationMs_ = 240;
    std::function<void(qreal)> onStep_;
    std::function<void()> onFinished_;
};

} // namespace cviz
