#include "ui/IslandMiniPlayer.hpp"
#include "ui/ThemeColor.hpp"

#include <QHBoxLayout>
#include <QMouseEvent>
#include <QPainter>
#include <QStyle>
#include <QStyleOptionSlider>
#include <QWheelEvent>
#include <algorithm>
#include <array>

namespace cviz {

class MiniTimelineSlider final : public QSlider {
public:
    explicit MiniTimelineSlider(QWidget* parent = nullptr)
        : QSlider(Qt::Horizontal, parent) {}

    void setMarkers(const std::vector<TimelineMarker>& markers) {
        markers_ = markers;
        update();
    }

    void setTheme(const Theme& theme) {
        theme_ = theme;
        update();
    }

protected:
    void paintEvent(QPaintEvent* event) override {
        QSlider::paintEvent(event);
        if (markers_.empty() || maximum() <= minimum()) return;

        QStyleOptionSlider opt;
        initStyleOption(&opt);
        const QRect groove = style()->subControlRect(QStyle::CC_Slider, &opt, QStyle::SC_SliderGroove, this);
        const QRect handle = style()->subControlRect(QStyle::CC_Slider, &opt, QStyle::SC_SliderHandle, this);
        const int sliderMin = groove.left() + handle.width() / 2;
        const int sliderMax = groove.right() - handle.width() / 2;
        const int span = sliderMax - sliderMin;
        if (span <= 0) return;

        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);

        const QColor allocCol = themeColor(theme_, "green", QColor("#34d399"));
        const QColor mutCol = themeColor(theme_, "amber", QColor("#fbbf24"));
        const QColor freeCol = themeColor(theme_, "red", QColor("#ef4444"));

        const int tickTop = std::max(1, groove.top() - 4);
        const int tickH = std::min(height() - 2, groove.height() + 8);

        for (const auto& m : markers_) {
            const int val = std::clamp(m.stepIndex, minimum(), maximum());
            const int x = QStyle::sliderPositionFromValue(minimum(), maximum(), val, span) + sliderMin;
            QColor col = mutCol;
            if (m.kind == TimelineMarkerKind::Alloc) col = allocCol;
            else if (m.kind == TimelineMarkerKind::Free) col = freeCol;

            p.setPen(Qt::NoPen);
            p.setBrush(col);
            p.drawRoundedRect(QRectF(x - 1.5, tickTop, 3.0, tickH), 1.0, 1.0);
        }
    }

private:
    std::vector<TimelineMarker> markers_;
    Theme theme_;
};

IslandMiniPlayer::IslandMiniPlayer(QWidget* parent)
    : QFrame(parent) {
    setObjectName("IslandMiniPlayer");
    setFixedHeight(32);

    auto* lay = new QHBoxLayout(this);
    lay->setContentsMargins(6, 3, 6, 3);
    lay->setSpacing(4);

    btnPrev_ = new QPushButton("◀", this);
    btnPlay_ = new QPushButton("▶", this);
    btnPlay_->setObjectName("PrimaryButton");
    btnNext_ = new QPushButton("▶", this);

    btnPrev_->setToolTip("Previous step (Left)");
    btnPlay_->setToolTip("Play / Pause (Space)");
    btnNext_->setToolTip("Next step (Right)");

    for (auto* b : {btnPrev_, btnPlay_, btnNext_}) {
        b->setFixedSize(26, 24);
        b->setCursor(Qt::PointingHandCursor);
    }

    stepSlider_ = new MiniTimelineSlider(this);
    stepSlider_->setMinimum(0);
    stepSlider_->setMaximum(0);
    stepSlider_->setToolTip("Scrub simulation steps (Home / End for First / Last)");

    counterLbl_ = new QLabel("0/0", this);
    counterLbl_->setObjectName("AccentLabel");
    counterLbl_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    counterLbl_->setMinimumWidth(46);

    btnSpeed_ = new QPushButton("1×", this);
    btnSpeed_->setToolTip("Cycle playback speed (0.5× → 1× → 2× → 4×)");
    btnSpeed_->setFixedSize(36, 24);
    btnSpeed_->setCursor(Qt::PointingHandCursor);

    lay->addWidget(btnPrev_);
    lay->addWidget(btnPlay_);
    lay->addWidget(btnNext_);
    lay->addWidget(stepSlider_, 1);
    lay->addWidget(counterLbl_);
    lay->addWidget(btnSpeed_);

    connect(btnPrev_, &QPushButton::clicked, this, &IslandMiniPlayer::prevRequested);
    connect(btnPlay_, &QPushButton::clicked, this, &IslandMiniPlayer::togglePlayRequested);
    connect(btnNext_, &QPushButton::clicked, this, &IslandMiniPlayer::nextRequested);
    connect(stepSlider_, &QSlider::valueChanged, this, &IslandMiniPlayer::stepScrubbed);

    connect(btnSpeed_, &QPushButton::clicked, this, [this]() {
        static constexpr std::array<double, 4> kSpeeds{0.5, 1.0, 2.0, 4.0};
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
    });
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
    btnPlay_->setText(playing ? QStringLiteral("⏸") : QStringLiteral("▶"));
    btnSpeed_->setText(formatSpeedText(speed));
}

void IslandMiniPlayer::setStepMarkers(const std::vector<TimelineMarker>& markers) {
    stepSlider_->setMarkers(markers);
}

void IslandMiniPlayer::applyTheme(const Theme& theme) {
    stepSlider_->setTheme(theme);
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
