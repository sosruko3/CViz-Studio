#include "ui/PerfOverlayWidget.hpp"
#include "ui/ThemeColor.hpp"

#include <QFont>
#include <QHideEvent>
#include <QPainter>
#include <algorithm>
#include <vector>

namespace cviz {

PerfOverlayWidget::PerfOverlayWidget(QWidget* parent)
    : QWidget(parent) {
    setObjectName("PerfOverlayWidget");
    setAttribute(Qt::WA_TransparentForMouseEvents, true);
    setFixedSize(238, 106);

    repaintThrottle_.setSingleShot(true);
    repaintThrottle_.setInterval(50); // 20Hz HUD text/sparkline update during continuous motion
    connect(&repaintThrottle_, &QTimer::timeout, this, [this]() {
        update();
    });

    idleDecayTimer_.setSingleShot(true);
    idleDecayTimer_.setInterval(360);
    connect(&idleDecayTimer_, &QTimer::timeout, this, [this]() {
        isIdle_ = true;
        fpsFrames_ = 0;
        measuredFps_ = 0.0;
        fpsWindow_.invalidate();
        update();
    });
}

void PerfOverlayWidget::setTheme(const Theme& theme) {
    theme_ = theme;
    if (isVisible()) update();
}

void PerfOverlayWidget::setTargetRefreshHz(double hz) {
    if (hz > 1.0) {
        targetHz_ = hz;
        if (isVisible()) update();
    }
}

void PerfOverlayWidget::recordFrame(double paintMs, double overlayMs, double frameDtMs) {
    if (!isVisible()) return;

    ring_[static_cast<size_t>(writeIdx_)] = FrameSample{paintMs, overlayMs, frameDtMs};
    writeIdx_ = (writeIdx_ + 1) % kCapacity;
    if (count_ < kCapacity) ++count_;
    lastOverlayMs_ = overlayMs;
    isIdle_ = false;

    if (!fpsWindow_.isValid()) {
        fpsWindow_.start();
        fpsFrames_ = 1;
    } else {
        ++fpsFrames_;
        const double elapsedSec = fpsWindow_.nsecsElapsed() / 1e9;
        if (elapsedSec >= 0.25) {
            measuredFps_ = static_cast<double>(fpsFrames_) / elapsedSec;
            fpsFrames_ = 0;
            fpsWindow_.restart();
        } else if (measuredFps_ <= 0.1 && frameDtMs > 0.5 && frameDtMs < 250.0) {
            measuredFps_ = 1000.0 / frameDtMs;
        }
    }

    idleDecayTimer_.start();
    if (!repaintThrottle_.isActive()) {
        repaintThrottle_.start();
    }
}

void PerfOverlayWidget::hideEvent(QHideEvent* event) {
    repaintThrottle_.stop();
    idleDecayTimer_.stop();
    fpsWindow_.invalidate();
    fpsFrames_ = 0;
    measuredFps_ = 0.0;
    isIdle_ = true;
    QWidget::hideEvent(event);
}

void PerfOverlayWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const QRectF r = QRectF(rect()).adjusted(0.75, 0.75, -0.75, -0.75);
    QColor bg = themeColor(theme_, "bg1", QColor("#111827"));
    bg.setAlpha(224);
    const QColor border = themeColor(theme_, "borderStrong", QColor("#334155"));
    p.setPen(QPen(border, 1.1));
    p.setBrush(bg);
    p.drawRoundedRect(r, 8.0, 8.0);

    const QColor text0 = themeColor(theme_, "text0", QColor("#f1f5f9"));
    const QColor text2 = themeColor(theme_, "text2", QColor("#94a3b8"));
    const QColor green = themeColor(theme_, "green", QColor("#34d399"));
    const QColor amber = themeColor(theme_, "amber", QColor("#fbbf24"));
    const QColor red = themeColor(theme_, "red", QColor("#ef4444"));

    // Compute latest & p95 paint timings
    double lastPaintMs = 0.0;
    double p95PaintMs = 0.0;
    if (count_ > 0) {
        const int lastIdx = (writeIdx_ - 1 + kCapacity) % kCapacity;
        lastPaintMs = ring_[static_cast<size_t>(lastIdx)].paintMs;
        std::vector<double> vals;
        vals.reserve(static_cast<size_t>(count_));
        for (int i = 0; i < count_; ++i) {
            vals.push_back(ring_[static_cast<size_t>(i)].paintMs);
        }
        const size_t p95Idx = std::min(vals.size() - 1, static_cast<size_t>(vals.size() * 0.95));
        std::nth_element(vals.begin(), vals.begin() + static_cast<std::ptrdiff_t>(p95Idx), vals.end());
        p95PaintMs = vals[p95Idx];
    }

    QFont fBold("JetBrains Mono", 8, QFont::Bold);
    QFont fNorm("JetBrains Mono", 7);

    // Line 1: FPS | Monitor Hz | Backend
    const double budgetMs = 1000.0 / std::max(30.0, targetHz_);
    QString fpsStr = isIdle_ ? QStringLiteral("IDLE")
                             : QString("%1 FPS").arg(qRound(measuredFps_));
    QColor fpsCol = isIdle_ ? text2
                            : ((measuredFps_ >= targetHz_ * 0.88) ? green
                               : ((measuredFps_ >= 55.0) ? amber : red));

    p.setFont(fBold);
    p.setPen(fpsCol);
    p.drawText(QRectF(10.0, 6.0, 74.0, 16.0), Qt::AlignVCenter | Qt::AlignLeft, fpsStr);

    p.setFont(fNorm);
    p.setPen(text2);
    p.drawText(
        QRectF(84.0, 6.0, width() - 94.0, 16.0),
        Qt::AlignVCenter | Qt::AlignRight,
        QString("%1Hz · CPU Raster").arg(qRound(targetHz_))
    );

    // Line 2: Paint / p95 / Overlay
    p.setPen(text0);
    p.drawText(
        QRectF(10.0, 22.0, width() - 20.0, 15.0),
        Qt::AlignVCenter | Qt::AlignLeft,
        QString("Paint %1ms (p95 %2)  Ovly %3ms")
            .arg(lastPaintMs, 0, 'f', 1)
            .arg(p95PaintMs, 0, 'f', 1)
            .arg(lastOverlayMs_, 0, 'f', 1)
    );

    // Graph well (bottom 56px, scale 0..20ms)
    const QRectF graph(10.0, 41.0, width() - 20.0, 56.0);
    QColor wellBg = themeColor(theme_, "canvasBg", QColor("#090d16"));
    wellBg.setAlpha(185);
    p.setPen(QPen(themeColor(theme_, "border", QColor("#27354d")), 1.0));
    p.setBrush(wellBg);
    p.drawRoundedRect(graph, 4.0, 4.0);

    constexpr double kMaxMs = 20.0;
    auto yForMs = [&](double ms) {
        const double frac = std::clamp(ms / kMaxMs, 0.0, 1.0);
        return graph.bottom() - 2.0 - frac * (graph.height() - 4.0);
    };

    // Budget lines: 8.33ms (120Hz) & 16.67ms (60Hz)
    p.save();
    p.setClipRect(graph.adjusted(1.0, 1.0, -1.0, -1.0));

    const double y120 = yForMs(budgetMs);
    QColor c120 = green;
    c120.setAlpha(110);
    p.setPen(QPen(c120, 1.0, Qt::DashLine));
    p.drawLine(QPointF(graph.left() + 1.0, y120), QPointF(graph.right() - 1.0, y120));

    const double y60 = yForMs(16.67);
    QColor c60 = red;
    c60.setAlpha(95);
    p.setPen(QPen(c60, 1.0, Qt::DotLine));
    p.drawLine(QPointF(graph.left() + 1.0, y60), QPointF(graph.right() - 1.0, y60));

    if (count_ > 0) {
        const double innerW = graph.width() - 4.0;
        const double barW = innerW / static_cast<double>(kCapacity);
        const int startIdx = (count_ < kCapacity) ? 0 : writeIdx_;
        for (int i = 0; i < count_; ++i) {
            const int idx = (startIdx + i) % kCapacity;
            const double totalMs = ring_[static_cast<size_t>(idx)].paintMs + ring_[static_cast<size_t>(idx)].overlayMs;
            const double clamped = std::clamp(totalMs, 0.3, kMaxMs);
            const double topY = yForMs(clamped);
            const double bx = graph.left() + 2.0 + (kCapacity - count_ + i) * barW;
            QColor col = (totalMs <= budgetMs * 0.78) ? green : ((totalMs <= budgetMs) ? amber : red);
            p.fillRect(QRectF(bx, topY, std::max(1.0, barW - 0.3), graph.bottom() - 2.0 - topY), col);
        }
    }

    p.setFont(QFont("JetBrains Mono", 6));
    p.setPen(c120.lighter(120));
    p.drawText(QRectF(graph.left() + 4.0, y120 - 10.0, 60.0, 10.0),
               Qt::AlignLeft | Qt::AlignBottom,
               QString("%1ms").arg(budgetMs, 0, 'f', 1));
    p.restore();
}

} // namespace cviz
