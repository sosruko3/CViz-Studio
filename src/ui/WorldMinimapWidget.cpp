#include "ui/WorldMinimapWidget.hpp"
#include "ui/ThemeColor.hpp"

#include <QFileInfo>
#include <QFont>
#include <QFontMetricsF>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QWheelEvent>
#include <algorithm>
#include <array>

namespace cviz {

WorldMinimapWidget::WorldMinimapWidget(QWidget* parent)
    : QWidget(parent) {
    setObjectName("WorldMinimapWidget");
    setFixedSize(218, 148);
    setMouseTracking(true);
}

void WorldMinimapWidget::setTheme(const Theme& theme) {
    theme_ = theme;
    update();
}

void WorldMinimapWidget::updateSnapshot(
    const QVector<MinimapIslandEntry>& islands,
    const QRectF& cameraSceneRect
) {
    islands_ = islands;
    cameraSceneRect_ = cameraSceneRect;
    update();
}

QColor WorldMinimapWidget::slotColor(int colorSlot) const {
    const std::array<QColor, 6> palette{
        themeColor(theme_, "accent", QColor("#38bdf8")),
        themeColor(theme_, "green", QColor("#34d399")),
        themeColor(theme_, "amber", QColor("#fbbf24")),
        themeColor(theme_, "purple", QColor("#c084fc")),
        themeColor(theme_, "red", QColor("#f87171")),
        themeColor(theme_, "accentStrong", QColor("#0284c7")),
    };
    const int idx = ((colorSlot % 6) + 6) % 6;
    return palette[static_cast<size_t>(idx)];
}

WorldMinimapWidget::LayoutTransform WorldMinimapWidget::computeTransform() const {
    LayoutTransform tf;
    tf.mapRect = QRectF(8.0, 8.0, width() - 16.0, height() - 36.0);
    if (tf.mapRect.width() <= 4.0 || tf.mapRect.height() <= 4.0 || islands_.isEmpty()) {
        return tf;
    }

    QRectF bounds;
    for (const auto& entry : islands_) {
        bounds = bounds.isNull() ? entry.sceneRect : bounds.united(entry.sceneRect);
    }
    if (!cameraSceneRect_.isEmpty()) {
        bounds = bounds.united(cameraSceneRect_);
    }

    const qreal padX = std::max<qreal>(120.0, bounds.width() * 0.12);
    const qreal padY = std::max<qreal>(100.0, bounds.height() * 0.12);
    bounds.adjust(-padX, -padY, padX, padY);
    tf.worldBounds = bounds;

    const qreal sx = tf.mapRect.width() / std::max<qreal>(1.0, bounds.width());
    const qreal sy = tf.mapRect.height() / std::max<qreal>(1.0, bounds.height());
    tf.scale = std::min(sx, sy);

    const qreal drawnW = bounds.width() * tf.scale;
    const qreal drawnH = bounds.height() * tf.scale;
    tf.offset = QPointF(
        tf.mapRect.left() + (tf.mapRect.width() - drawnW) * 0.5 - bounds.left() * tf.scale,
        tf.mapRect.top() + (tf.mapRect.height() - drawnH) * 0.5 - bounds.top() * tf.scale
    );
    tf.valid = true;
    return tf;
}

QRectF WorldMinimapWidget::projectToMinimap(const LayoutTransform& tf, const QRectF& sceneRect) const {
    return QRectF(
        sceneRect.left() * tf.scale + tf.offset.x(),
        sceneRect.top() * tf.scale + tf.offset.y(),
        sceneRect.width() * tf.scale,
        sceneRect.height() * tf.scale
    );
}

QPointF WorldMinimapWidget::unprojectToScene(const LayoutTransform& tf, const QPointF& widgetPos) const {
    const qreal s = std::max<qreal>(1e-6, tf.scale);
    return QPointF(
        (widgetPos.x() - tf.offset.x()) / s,
        (widgetPos.y() - tf.offset.y()) / s
    );
}

QString WorldMinimapWidget::hitTestIsland(const LayoutTransform& tf, const QPointF& widgetPos) const {
    if (!tf.valid || !tf.mapRect.contains(widgetPos)) return {};
    for (int i = islands_.size() - 1; i >= 0; --i) {
        const QRectF r = projectToMinimap(tf, islands_[i].sceneRect).adjusted(-2.0, -2.0, 2.0, 2.0);
        if (r.contains(widgetPos)) {
            return islands_[i].id;
        }
    }
    return {};
}

void WorldMinimapWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const QRectF frameR = QRectF(rect()).adjusted(0.75, 0.75, -0.75, -0.75);
    QColor cardBg = themeColor(theme_, "bg1", QColor("#111827"));
    cardBg.setAlpha(212);
    const QColor borderCol = themeColor(theme_, "borderStrong", QColor("#334155"));

    p.setPen(QPen(borderCol, 1.2));
    p.setBrush(cardBg);
    p.drawRoundedRect(frameR, 10.0, 10.0);

    const LayoutTransform tf = computeTransform();
    if (tf.valid) {
        p.save();
        QPainterPath mapClip;
        mapClip.addRoundedRect(tf.mapRect, 6.0, 6.0);
        p.setClipPath(mapClip);

        QColor mapWell = themeColor(theme_, "canvasBg", QColor("#090d16"));
        mapWell.setAlpha(155);
        p.fillRect(tf.mapRect, mapWell);

        QFont stemFont("JetBrains Mono", 7, QFont::DemiBold);
        p.setFont(stemFont);
        const QFontMetricsF sfm(stemFont);
        const QColor text0 = themeColor(theme_, "text0", QColor("#f8fafc"));

        for (const auto& entry : islands_) {
            QRectF mr = projectToMinimap(tf, entry.sceneRect);
            mr.setWidth(std::max<qreal>(8.0, mr.width()));
            mr.setHeight(std::max<qreal>(6.0, mr.height()));

            const bool isHovered = (entry.id == hoveredIslandId_);
            const QColor base = slotColor(entry.colorSlot);
            QColor fill = base;
            fill.setAlpha(isHovered ? 135 : 85);
            QColor stroke = (isHovered || entry.isLastFocused) ? base.lighter(120) : base;

            p.setPen(QPen(stroke, (isHovered || entry.isLastFocused) ? 1.6 : 1.0));
            p.setBrush(fill);
            p.drawRoundedRect(mr, 3.0, 3.0);

            if (mr.width() >= 26.0 && mr.height() >= 13.0) {
                QString stem = QFileInfo(entry.title).completeBaseName();
                if (stem.isEmpty()) stem = entry.title;
                p.setPen(text0);
                p.drawText(
                    mr.adjusted(2.0, 0.0, -2.0, 0.0),
                    Qt::AlignCenter,
                    sfm.elidedText(stem, Qt::ElideRight, std::max<qreal>(8.0, mr.width() - 4.0))
                );
            }
        }

        // Current viewport rectangle overlay
        if (!cameraSceneRect_.isEmpty()) {
            const QRectF vr = projectToMinimap(tf, cameraSceneRect_);
            QColor accent = themeColor(theme_, "accent", QColor("#38bdf8"));
            QColor vFill = accent;
            vFill.setAlpha(24);
            QPen vPen(accent, 1.3, Qt::DashLine);
            p.setPen(vPen);
            p.setBrush(vFill);
            p.drawRect(vr);
        }
        p.restore();
    }

    // Bottom 22px footer (hover filename + step count or world summary)
    const QRectF footerR(10.0, height() - 24.0, width() - 20.0, 20.0);
    p.setPen(QPen(themeColor(theme_, "border", QColor("#27354d")), 1.0));
    p.drawLine(QPointF(10.0, footerR.top() - 2.0), QPointF(width() - 10.0, footerR.top() - 2.0));

    QString footerText = QString("World · %1 island%2 — click to jump")
                             .arg(islands_.size())
                             .arg(islands_.size() == 1 ? "" : "s");
    QColor footerCol = themeColor(theme_, "text2", QColor("#94a3b8"));
    if (!hoveredIslandId_.isEmpty()) {
        for (const auto& entry : islands_) {
            if (entry.id == hoveredIslandId_) {
                footerText = (entry.stepCount > 0)
                    ? QString("%1 · %2 steps").arg(entry.title).arg(entry.stepCount)
                    : entry.title;
                footerCol = slotColor(entry.colorSlot);
                break;
            }
        }
    }

    QFont fFont("JetBrains Mono", 8);
    p.setFont(fFont);
    p.setPen(footerCol);
    const QFontMetricsF ffm(fFont);
    p.drawText(footerR, Qt::AlignVCenter | Qt::AlignLeft,
               ffm.elidedText(footerText, Qt::ElideMiddle, footerR.width()));
}

void WorldMinimapWidget::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) {
        event->accept();
        return;
    }
    const LayoutTransform tf = computeTransform();
    const QPointF p = event->position();
    pressPos_ = event->pos();
    pressedIslandId_ = hitTestIsland(tf, p);
    draggingPan_ = pressedIslandId_.isEmpty() && tf.valid && tf.mapRect.contains(p);
    if (draggingPan_) {
        setCursor(Qt::ClosedHandCursor);
        emit cameraPanRequested(unprojectToScene(tf, p));
    }
    event->accept();
}

void WorldMinimapWidget::mouseMoveEvent(QMouseEvent* event) {
    const LayoutTransform tf = computeTransform();
    const QPointF p = event->position();

    if (draggingPan_ && tf.valid) {
        emit cameraPanRequested(unprojectToScene(tf, p));
        event->accept();
        return;
    }

    if (!pressedIslandId_.isEmpty() && (event->pos() - pressPos_).manhattanLength() > 4 && tf.valid) {
        draggingPan_ = true;
        pressedIslandId_.clear();
        setCursor(Qt::ClosedHandCursor);
        emit cameraPanRequested(unprojectToScene(tf, p));
        event->accept();
        return;
    }

    const QString hit = hitTestIsland(tf, p);
    if (hit != hoveredIslandId_) {
        hoveredIslandId_ = hit;
        update();
    }
    if (!hit.isEmpty()) {
        setCursor(Qt::PointingHandCursor);
    } else if (tf.valid && tf.mapRect.contains(p)) {
        setCursor(Qt::OpenHandCursor);
    } else {
        setCursor(Qt::ArrowCursor);
    }
    event->accept();
}

void WorldMinimapWidget::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        const LayoutTransform tf = computeTransform();
        if (!draggingPan_ && !pressedIslandId_.isEmpty()) {
            const QString target = pressedIslandId_;
            pressedIslandId_.clear();
            emit islandActivated(target);
        } else {
            draggingPan_ = false;
            pressedIslandId_.clear();
            const QString hit = hitTestIsland(tf, event->position());
            setCursor(!hit.isEmpty() ? Qt::PointingHandCursor : Qt::OpenHandCursor);
        }
    }
    event->accept();
}

void WorldMinimapWidget::leaveEvent(QEvent*) {
    if (!hoveredIslandId_.isEmpty()) {
        hoveredIslandId_.clear();
        update();
    }
    if (!draggingPan_) {
        setCursor(Qt::ArrowCursor);
    }
}

bool WorldMinimapWidget::event(QEvent* ev) {
    if (ev->type() == QEvent::NativeGesture) {
        ev->accept();
        return true;
    }
    return QWidget::event(ev);
}

void WorldMinimapWidget::wheelEvent(QWheelEvent* event) {
    event->accept();
}

} // namespace cviz
