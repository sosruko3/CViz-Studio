#include "ui/IslandMiniPlayer.hpp"
#include "ui/IconFactory.hpp"
#include "ui/ThemeColor.hpp"

#include <QFont>
#include <QHBoxLayout>
#include <QHideEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QWheelEvent>
#include <algorithm>
#include <array>
#include <cmath>
#include <functional>

namespace cviz {

namespace {

QColor blendColors(const QColor& a, const QColor& b, qreal t) {
    const qreal u = std::clamp(t, 0.0, 1.0);
    return QColor::fromRgbF(
        a.redF() * (1.0 - u) + b.redF() * u,
        a.greenF() * (1.0 - u) + b.greenF() * u,
        a.blueF() * (1.0 - u) + b.blueF() * u,
        a.alphaF() * (1.0 - u) + b.alphaF() * u
    );
}

} // namespace

class MiniTimelineSlider final : public QSlider {
public:
    explicit MiniTimelineSlider(QWidget* parent = nullptr)
        : QSlider(Qt::Horizontal, parent) {
        setMouseTracking(true);
        setCursor(Qt::PointingHandCursor);
    }

    void setMarkers(const std::vector<TimelineMarker>& markers) {
        markers_ = markers;
        update();
    }

    void setTimelineAnalysis(const TimelineAnalysis* analysis) {
        if (analysis) {
            timeline_ = *analysis;
        } else {
            timeline_ = {};
        }
        hoveredChapter_ = -1;
        update();
    }

    void setTheme(const Theme& theme) {
        theme_ = theme;
        update();
    }

    std::function<void(int stepIndex, int localX)> onHoverChanged;

    int stepXForIndex(int stepIndex) const {
        return static_cast<int>(std::lround(stepToX(stepIndex)));
    }

protected:
    void paintEvent(QPaintEvent* /*event*/) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);

        const auto [trackLeft, trackRight] = trackBounds();
        const int span = trackRight - trackLeft;
        if (span <= 4) return;

        const QColor bg3 = themeColor(theme_, "bg3", QColor("#1f2937"));
        const QColor borderStrong = themeColor(theme_, "borderStrong", QColor("#475569"));
        const QColor accent = themeColor(theme_, "accent", QColor("#38bdf8"));
        const QColor handleFill = themeColor(theme_, "text0", QColor("#f8fafc"));
        const QColor allocCol = themeColor(theme_, "green", QColor("#34d399"));
        const QColor mutCol = themeColor(theme_, "amber", QColor("#fbbf24"));
        const QColor freeCol = themeColor(theme_, "red", QColor("#ef4444"));

        const int totalSteps = static_cast<int>(timeline_.steps.size());
        const int maxVal = maximum();
        const qreal cy = height() * 0.5;
        const qreal playheadX = (maxVal > minimum()) ? stepToX(value()) : trackLeft;
        const bool multiChapter = timeline_.chapters.size() >= 2 && totalSteps > 1;

        if (!multiChapter) {
            const qreal trackH = (hoveredStep_ >= 0 || dragging_) ? 7.0 : 6.0;
            const QRectF fullRect(trackLeft, cy - trackH * 0.5, span, trackH);
            p.setPen(Qt::NoPen);
            p.setBrush(bg3);
            p.drawRoundedRect(fullRect, trackH * 0.5, trackH * 0.5);

            const qreal filledW = std::clamp(playheadX - trackLeft, 0.0, static_cast<qreal>(span));
            if (filledW > 0.5) {
                p.setBrush(accent);
                p.drawRoundedRect(QRectF(trackLeft, cy - trackH * 0.5, filledW, trackH), trackH * 0.5, trackH * 0.5);
            }
        } else {
            const int numCh = static_cast<int>(timeline_.chapters.size());
            const int activeCh = TimelineChapterAnalyzer::chapterIndexForStep(timeline_, value());
            const QColor altShade = blendColors(bg3, borderStrong, 0.22);

            for (int ci = 0; ci < numCh; ++ci) {
                const auto& ch = timeline_.chapters[static_cast<size_t>(ci)];
                const qreal x0 = (ci == 0)
                    ? static_cast<qreal>(trackLeft)
                    : 0.5 * (stepToX(ch.startStep - 1) + stepToX(ch.startStep));
                const qreal x1 = (ci + 1 == numCh)
                    ? static_cast<qreal>(trackRight)
                    : 0.5 * (stepToX(ch.endStep) + stepToX(ch.endStep + 1));

                const qreal segLeft = x0 + (ci > 0 ? 1.0 : 0.0);
                const qreal segRight = x1 - (ci + 1 < numCh ? 1.0 : 0.0);
                const qreal segW = std::max(2.0, segRight - segLeft);

                const bool isHovered = (ci == hoveredChapter_);
                const bool isActive = (ci == activeCh);
                const qreal segH = isHovered ? 8.0 : (isActive ? 6.5 : 5.5);
                const QRectF segRect(segLeft, cy - segH * 0.5, segW, segH);

                QColor baseCol = (ci % 2 == 0) ? bg3 : altShade;
                if (isHovered) {
                    baseCol = blendColors(baseCol, accent, 0.28);
                } else if (isActive) {
                    baseCol = blendColors(baseCol, accent, 0.12);
                }

                p.setPen(Qt::NoPen);
                p.setBrush(baseCol);
                p.drawRoundedRect(segRect, 2.5, 2.5);

                // Played portion clipped per chapter segment so 2px gaps remain crisp
                if (playheadX > segLeft + 0.5) {
                    const qreal fillEnd = std::min(playheadX, segLeft + segW);
                    QColor fillCol = accent;
                    if (!isActive && !isHovered) {
                        fillCol.setAlphaF(0.74);
                    }
                    p.save();
                    QPainterPath clipPath;
                    clipPath.addRoundedRect(segRect, 2.5, 2.5);
                    p.setClipPath(clipPath);
                    p.setBrush(fillCol);
                    p.drawRect(QRectF(segLeft, segRect.top(), fillEnd - segLeft, segH));
                    p.restore();
                }
            }
        }

        // Global critical crash pip (always visible even with no node selected)
        if (timeline_.crashStep >= 0 && maxVal > minimum()) {
            const qreal cx = stepToX(timeline_.crashStep);
            const qreal pipTop = std::max(1.0, cy - 7.0);
            const qreal pipH = std::min(static_cast<qreal>(height() - 2), 14.0);
            p.setPen(Qt::NoPen);
            p.setBrush(freeCol);
            p.drawRoundedRect(QRectF(cx - 1.5, pipTop, 3.0, pipH), 1.0, 1.0);
        }

        // Selection-scoped lifecycle ticks (Alloc / Mutation / Free)
        if (!markers_.empty() && maxVal > minimum()) {
            const qreal tickTop = std::max(2.0, cy - 6.0);
            const qreal tickH = std::min(static_cast<qreal>(height() - 4), 12.0);
            for (const auto& m : markers_) {
                const qreal mx = stepToX(m.stepIndex);
                QColor col = mutCol;
                if (m.kind == TimelineMarkerKind::Alloc) col = allocCol;
                else if (m.kind == TimelineMarkerKind::Free) col = freeCol;

                p.setPen(Qt::NoPen);
                p.setBrush(col);
                p.drawRoundedRect(QRectF(mx - 1.5, tickTop, 3.0, tickH), 1.0, 1.0);
            }
        }

        // Playhead handle
        const qreal r = (hoveredStep_ >= 0 || dragging_) ? 6.5 : 5.5;
        p.setPen(QPen(accent, 2.0));
        p.setBrush(handleFill);
        p.drawEllipse(QPointF(playheadX, cy), r, r);
    }

    void mousePressEvent(QMouseEvent* event) override {
        if (event->button() == Qt::LeftButton && maximum() >= minimum()) {
            dragging_ = true;
            const int step = xToStep(event->position().x());
            setValue(step);
            notifyHover(step, static_cast<int>(std::lround(event->position().x())));
            update();
            event->accept();
            return;
        }
        QSlider::mousePressEvent(event);
    }

    void mouseMoveEvent(QMouseEvent* event) override {
        const int step = xToStep(event->position().x());
        if (dragging_ && (event->buttons() & Qt::LeftButton)) {
            setValue(step);
        }
        notifyHover(step, static_cast<int>(std::lround(event->position().x())));
        update();
        event->accept();
    }

    void mouseReleaseEvent(QMouseEvent* event) override {
        if (event->button() == Qt::LeftButton && dragging_) {
            dragging_ = false;
            update();
            event->accept();
            return;
        }
        QSlider::mouseReleaseEvent(event);
    }

    void leaveEvent(QEvent* event) override {
        hoveredStep_ = -1;
        hoveredChapter_ = -1;
        if (onHoverChanged) onHoverChanged(-1, 0);
        update();
        QSlider::leaveEvent(event);
    }

private:
    std::pair<int, int> trackBounds() const {
        constexpr int kPad = 8;
        const int left = kPad;
        const int right = std::max(left + 1, width() - kPad);
        return {left, right};
    }

    qreal stepToX(int stepIndex) const {
        const auto [left, right] = trackBounds();
        const int minV = minimum();
        const int maxV = maximum();
        if (maxV <= minV) return static_cast<qreal>(left);
        const int clamped = std::clamp(stepIndex, minV, maxV);
        const qreal ratio = static_cast<qreal>(clamped - minV) / static_cast<qreal>(maxV - minV);
        return left + ratio * static_cast<qreal>(right - left);
    }

    int xToStep(qreal px) const {
        const auto [left, right] = trackBounds();
        const int minV = minimum();
        const int maxV = maximum();
        if (maxV <= minV) return minV;
        const qreal ratio = std::clamp((px - left) / static_cast<qreal>(std::max(1, right - left)), 0.0, 1.0);
        return std::clamp(minV + static_cast<int>(std::lround(ratio * (maxV - minV))), minV, maxV);
    }

    void notifyHover(int stepIndex, int localX) {
        hoveredStep_ = (maximum() >= minimum()) ? stepIndex : -1;
        hoveredChapter_ = (!timeline_.chapters.empty() && hoveredStep_ >= 0)
            ? TimelineChapterAnalyzer::chapterIndexForStep(timeline_, hoveredStep_)
            : -1;
        if (onHoverChanged) {
            onHoverChanged(hoveredStep_, localX);
        }
    }

    std::vector<TimelineMarker> markers_;
    TimelineAnalysis timeline_;
    Theme theme_;
    int hoveredStep_ = -1;
    int hoveredChapter_ = -1;
    bool dragging_ = false;
};

IslandMiniPlayer::IslandMiniPlayer(QWidget* parent)
    : QFrame(parent) {
    setObjectName("IslandMiniPlayer");
    setFixedHeight(32);

    auto* lay = new QHBoxLayout(this);
    lay->setContentsMargins(6, 3, 6, 3);
    lay->setSpacing(4);

    btnPrev_ = new QPushButton(this);
    btnPlay_ = new QPushButton(this);
    btnPlay_->setObjectName("PrimaryButton");
    btnNext_ = new QPushButton(this);

    btnPrev_->setToolTip("Previous step (Left / F7)");
    btnPlay_->setToolTip("Play / Pause (Space)");
    btnNext_->setToolTip("Next step (Right / F8)");

    for (auto* b : {btnPrev_, btnPlay_, btnNext_}) {
        b->setFixedSize(26, 24);
        b->setIconSize(QSize(13, 13));
        b->setCursor(Qt::PointingHandCursor);
    }
    updateIcons();

    stepSlider_ = new MiniTimelineSlider(this);
    stepSlider_->setMinimum(0);
    stepSlider_->setMaximum(0);
    stepSlider_->setToolTip("Scrub simulation steps ([ / ] chapter jump • F10 step over)");
    stepSlider_->onHoverChanged = [this](int stepIdx, int localX) {
        updateHoverPill(stepIdx, localX);
    };

    counterLbl_ = new QLabel("0/0", this);
    counterLbl_->setObjectName("AccentLabel");
    counterLbl_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    counterLbl_->setMinimumWidth(46);

    btnSpeed_ = new QPushButton("1×", this);
    btnSpeed_->setToolTip("Cycle playback speed (1× → 2× → 4×, or press S)");
    btnSpeed_->setFixedSize(36, 24);
    btnSpeed_->setCursor(Qt::PointingHandCursor);

    lay->addWidget(btnPrev_);
    lay->addWidget(btnPlay_);
    lay->addWidget(btnNext_);
    lay->addWidget(stepSlider_, 1);
    lay->addWidget(counterLbl_);
    lay->addWidget(btnSpeed_);

    QWidget* overlayHost = parentWidget() ? parentWidget() : this;
    hoverPill_ = new QLabel(overlayHost);
    hoverPill_->setObjectName("TimelineHoverPill");
    hoverPill_->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    QFont pillFont("JetBrains Mono", 9);
    pillFont.setStyleHint(QFont::Monospace);
    hoverPill_->setFont(pillFont);
    hoverPill_->hide();

    connect(btnPrev_, &QPushButton::clicked, this, &IslandMiniPlayer::prevRequested);
    connect(btnPlay_, &QPushButton::clicked, this, &IslandMiniPlayer::togglePlayRequested);
    connect(btnNext_, &QPushButton::clicked, this, &IslandMiniPlayer::nextRequested);
    connect(stepSlider_, &QSlider::valueChanged, this, &IslandMiniPlayer::stepScrubbed);
    connect(btnSpeed_, &QPushButton::clicked, this, &IslandMiniPlayer::cycleSpeed);
}

IslandMiniPlayer::~IslandMiniPlayer() {
    if (hoverPill_ && hoverPill_->parentWidget() != this) {
        delete hoverPill_;
        hoverPill_ = nullptr;
    }
}

void IslandMiniPlayer::cycleSpeed() {
    static constexpr std::array<double, 3> kSpeeds{1.0, 2.0, 4.0};
    double next = kSpeeds[0];
    for (size_t i = 0; i < kSpeeds.size(); ++i) {
        if (speed_ < kSpeeds[i] - 0.05) {
            next = kSpeeds[i];
            break;
        }
        if (i + 1 == kSpeeds.size()) {
            next = kSpeeds[0];
        }
    }
    speed_ = next;
    btnSpeed_->setText(formatSpeedText(speed_));
    emit speedChanged(speed_);
}

QString IslandMiniPlayer::formatSpeedText(double spd) {
    QString num = QString::number(spd, 'f', 2);
    if (num.endsWith(".00")) num.chop(3);
    else if (num.endsWith('0')) num.chop(1);
    return num + "×";
}

void IslandMiniPlayer::updatePlayback(int currentStep, int totalSteps, bool playing, double speed) {
    speed_ = speed;
    stepSlider_->blockSignals(true);
    stepSlider_->setMaximum(std::max(0, totalSteps - 1));
    stepSlider_->setValue(totalSteps > 0 ? std::clamp(currentStep, 0, totalSteps - 1) : 0);
    stepSlider_->blockSignals(false);

    counterLbl_->setText(
        totalSteps > 0 ? QString("%1/%2").arg(currentStep + 1).arg(totalSteps) : QStringLiteral("0/0")
    );
    if (playing_ != playing) {
        playing_ = playing;
        updateIcons();
    }
    btnSpeed_->setText(formatSpeedText(speed));
    if (totalSteps <= 0) hideHoverPill();
}

void IslandMiniPlayer::setStepMarkers(const std::vector<TimelineMarker>& markers) {
    stepSlider_->setMarkers(markers);
}

void IslandMiniPlayer::setTimelineAnalysis(const TimelineAnalysis* analysis) {
    timeline_ = analysis ? *analysis : TimelineAnalysis{};
    stepSlider_->setTimelineAnalysis(analysis);
    if (!analysis || analysis->steps.empty()) {
        hideHoverPill();
    }
}

void IslandMiniPlayer::applyTheme(const Theme& theme) {
    theme_ = theme;
    stepSlider_->setTheme(theme);
    updateIcons();
    if (hoverPill_) {
        const QString bg = themeColor(theme, "bg2", QColor("#182132")).name();
        const QString border = themeColor(theme, "borderStrong", QColor("#475569")).name();
        const QString fg = themeColor(theme, "text0", QColor("#f8fafc")).name();
        hoverPill_->setStyleSheet(QString(
            "QLabel#TimelineHoverPill {"
            " background-color: %1;"
            " border: 1px solid %2;"
            " color: %3;"
            " border-radius: 6px;"
            " padding: 3px 8px;"
            " font-weight: 600;"
            "}"
        ).arg(bg, border, fg));
    }
}

void IslandMiniPlayer::updateIcons() {
    const QColor fg = themeColor(theme_, "text1", QColor("#cbd5e1"));
    const QColor fgPlay = themeOnColor(theme_, "onAccentStrong", themeColor(theme_, "accentStrong", QColor("#0284c7")));
    btnPrev_->setIcon(makeUiIcon(UiIcon::ChevronLeft, fg, 13));
    btnPlay_->setIcon(makeUiIcon(playing_ ? UiIcon::Pause : UiIcon::Play, fgPlay, 13));
    btnNext_->setIcon(makeUiIcon(UiIcon::ChevronRight, fg, 13));
}

void IslandMiniPlayer::previewStepForTest(int stepIndex, int sliderLocalX) {
    const int lx = (sliderLocalX >= 0) ? sliderLocalX : stepSlider_->stepXForIndex(stepIndex);
    updateHoverPill(stepIndex, lx);
}

bool IslandMiniPlayer::isHoverPreviewVisible() const {
    return hoverPill_ && hoverPill_->isVisible();
}

QString IslandMiniPlayer::hoverPreviewText() const {
    return hoverPill_ ? hoverPill_->text() : QString{};
}

void IslandMiniPlayer::updateHoverPill(int stepIndex, int sliderLocalX) {
    if (!hoverPill_) return;
    const int total = !timeline_.steps.empty()
        ? static_cast<int>(timeline_.steps.size())
        : (stepSlider_->maximum() >= stepSlider_->minimum() && isVisible() ? stepSlider_->maximum() + 1 : 0);
    if (stepIndex < 0 || total <= 0 || stepIndex >= total) {
        hideHoverPill();
        return;
    }

    QString text;
    if (!timeline_.steps.empty()) {
        const auto& sum = timeline_.steps[static_cast<size_t>(stepIndex)];
        const bool multiChapter = timeline_.chapters.size() >= 2;
        if (multiChapter) {
            const int ci = TimelineChapterAnalyzer::chapterIndexForStep(timeline_, stepIndex);
            const auto& ch = timeline_.chapters[static_cast<size_t>(ci)];
            QString chTitle = QString::fromStdString(ch.funcName);
            if (ch.callCount > 1) {
                chTitle += QString(" (×%1)").arg(ch.callCount);
            }
            text = QString("%1 • Step %2/%3").arg(chTitle).arg(stepIndex + 1).arg(total);
            if (!sum.func.empty() && sum.func != ch.funcName) {
                text += QString(" • %1() L%2").arg(QString::fromStdString(sum.func)).arg(sum.line);
            } else if (sum.line > 0) {
                text += QString(" • L%1").arg(sum.line);
            }
        } else {
            text = QString("Step %1/%2").arg(stepIndex + 1).arg(total);
            if (!sum.func.empty()) {
                text += QString(" • %1() L%2").arg(QString::fromStdString(sum.func)).arg(sum.line);
            } else if (sum.line > 0) {
                text += QString(" • L%1").arg(sum.line);
            }
        }
        if (sum.event == "sigsegv") {
            text += QStringLiteral(" • ⚠ SIGSEGV");
        }
    } else {
        text = QString("Step %1/%2").arg(stepIndex + 1).arg(total);
    }

    hoverPill_->setText(text);
    hoverPill_->adjustSize();

    QWidget* host = hoverPill_->parentWidget();
    if (host && host != this) {
        const QPoint ptInHost = stepSlider_->mapTo(host, QPoint(sliderLocalX, 0));
        const int pillW = hoverPill_->width();
        const int pillH = hoverPill_->height();
        const int x = std::clamp(ptInHost.x() - pillW / 2, 4, std::max(4, host->width() - pillW - 4));
        int y = this->y() - pillH - 6;
        if (y < 4) {
            y = this->y() + height() + 6;
        }
        hoverPill_->move(x, y);
        hoverPill_->show();
        hoverPill_->raise();
    } else {
        hoverPill_->move(4, 2);
        hoverPill_->show();
        hoverPill_->raise();
    }
}

void IslandMiniPlayer::hideHoverPill() {
    if (hoverPill_ && hoverPill_->isVisible()) {
        hoverPill_->hide();
    }
}

void IslandMiniPlayer::hideEvent(QHideEvent* event) {
    hideHoverPill();
    QFrame::hideEvent(event);
}

void IslandMiniPlayer::mousePressEvent(QMouseEvent* event) { event->accept(); }
void IslandMiniPlayer::mouseReleaseEvent(QMouseEvent* event) { event->accept(); }
void IslandMiniPlayer::mouseDoubleClickEvent(QMouseEvent* event) { event->accept(); }
bool IslandMiniPlayer::event(QEvent* ev) {
    if (ev->type() == QEvent::NativeGesture) {
        ev->accept();
        return true;
    }
    return QFrame::event(ev);
}

void IslandMiniPlayer::wheelEvent(QWheelEvent* event) { event->accept(); }

} // namespace cviz
