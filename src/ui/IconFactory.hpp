#pragma once

#include <QColor>
#include <QIcon>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QtMath>

namespace cviz {

enum class UiIcon {
    Plus,
    Play,
    Stop,
    Pin,
    Minimap,
    World,
    ViewEye,
    XRayDrawer,
    Fullscreen,
    Settings,
};

inline QIcon makeUiIcon(UiIcon kind, const QColor& color, int size = 16) {
    // Render at 2x for crisp HiDPI scaling
    const int px = size * 2;
    QPixmap pm(px, px);
    pm.setDevicePixelRatio(2.0);
    pm.fill(Qt::transparent);

    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    QPen pen(color, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);

    switch (kind) {
        case UiIcon::Plus: {
            p.drawLine(QPointF(8.0, 3.0), QPointF(8.0, 13.0));
            p.drawLine(QPointF(3.0, 8.0), QPointF(13.0, 8.0));
            break;
        }
        case UiIcon::Play: {
            QPainterPath tri;
            tri.moveTo(5.0, 3.2);
            tri.lineTo(13.0, 8.0);
            tri.lineTo(5.0, 12.8);
            tri.closeSubpath();
            p.setPen(Qt::NoPen);
            p.setBrush(color);
            p.drawPath(tri);
            break;
        }
        case UiIcon::Stop: {
            p.setPen(Qt::NoPen);
            p.setBrush(color);
            p.drawRoundedRect(QRectF(4.0, 4.0, 8.0, 8.0), 1.5, 1.5);
            break;
        }
        case UiIcon::Pin: {
            // Angled pushpin
            p.drawLine(QPointF(9.5, 2.5), QPointF(13.5, 6.5));
            p.drawLine(QPointF(10.2, 3.8), QPointF(7.0, 7.0));
            p.drawLine(QPointF(12.2, 5.8), QPointF(9.0, 9.0));
            p.drawLine(QPointF(5.5, 6.2), QPointF(9.8, 10.5));
            p.drawLine(QPointF(7.0, 9.0), QPointF(3.0, 13.0));
            break;
        }
        case UiIcon::Minimap: {
            // Rounded map frame with 3 small island rectangles
            p.drawRoundedRect(QRectF(2.2, 3.0, 11.6, 10.0), 2.0, 2.0);
            QColor fill = color;
            fill.setAlpha(170);
            p.setPen(Qt::NoPen);
            p.setBrush(fill);
            p.drawRoundedRect(QRectF(3.8, 4.6, 4.0, 3.0), 0.7, 0.7);
            p.drawRoundedRect(QRectF(8.8, 5.2, 3.4, 2.6), 0.7, 0.7);
            p.drawRoundedRect(QRectF(5.2, 8.6, 4.6, 2.8), 0.7, 0.7);
            break;
        }
        case UiIcon::World: {
            p.drawEllipse(QRectF(2.5, 2.5, 11.0, 11.0));
            p.drawEllipse(QRectF(5.5, 2.5, 5.0, 11.0));
            p.drawLine(QPointF(2.8, 8.0), QPointF(13.2, 8.0));
            break;
        }
        case UiIcon::ViewEye: {
            QPainterPath eye;
            eye.moveTo(2.0, 8.0);
            eye.quadTo(8.0, 2.5, 14.0, 8.0);
            eye.quadTo(8.0, 13.5, 2.0, 8.0);
            p.drawPath(eye);
            p.setBrush(color);
            p.drawEllipse(QPointF(8.0, 8.0), 2.1, 2.1);
            break;
        }
        case UiIcon::XRayDrawer: {
            // Window with highlighted bottom drawer strip
            p.drawRoundedRect(QRectF(2.2, 2.5, 11.6, 11.0), 2.0, 2.0);
            p.drawLine(QPointF(2.2, 9.5), QPointF(13.8, 9.5));
            QColor fill = color;
            fill.setAlpha(150);
            p.setPen(Qt::NoPen);
            p.setBrush(fill);
            p.drawRect(QRectF(3.0, 10.0, 10.0, 2.8));
            break;
        }
        case UiIcon::Fullscreen: {
            // Outward 4-corner fullscreen brackets
            p.drawLine(QPointF(2.5, 6.0), QPointF(2.5, 2.5));
            p.drawLine(QPointF(2.5, 2.5), QPointF(6.0, 2.5));
            p.drawLine(QPointF(10.0, 2.5), QPointF(13.5, 2.5));
            p.drawLine(QPointF(13.5, 2.5), QPointF(13.5, 6.0));
            p.drawLine(QPointF(2.5, 10.0), QPointF(2.5, 13.5));
            p.drawLine(QPointF(2.5, 13.5), QPointF(6.0, 13.5));
            p.drawLine(QPointF(10.0, 13.5), QPointF(13.5, 13.5));
            p.drawLine(QPointF(13.5, 13.5), QPointF(13.5, 10.0));
            break;
        }
        case UiIcon::Settings: {
            p.drawEllipse(QPointF(8.0, 8.0), 2.5, 2.5);
            for (int i = 0; i < 8; ++i) {
                const qreal ang = qDegreesToRadians(i * 45.0);
                const QPointF p1(8.0 + std::cos(ang) * 4.3, 8.0 + std::sin(ang) * 4.3);
                const QPointF p2(8.0 + std::cos(ang) * 6.0, 8.0 + std::sin(ang) * 6.0);
                p.drawLine(p1, p2);
            }
            break;
        }
    }

    return QIcon(pm);
}

} // namespace cviz
