#include "ui/IconFactory.hpp"

#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QHash>
#include <QPainterPath>
#include <QSvgRenderer>
#include <QtMath>
#include <algorithm>
#include <cmath>

namespace cviz {

namespace {

struct IconCacheState {
    QString iconsDir;
    QHash<QString, QByteArray> rawSvgCache; // empty value caches "missing" to avoid repeated stat/open
    QHash<QString, QPixmap> pixmapCache;
};

IconCacheState& state() {
    static IconCacheState s;
    return s;
}

qreal effectiveDpr() {
    const qreal appDpr = qApp ? qApp->devicePixelRatio() : 2.0;
    return std::max<qreal>(2.0, appDpr);
}

QByteArray loadRawSvg(const QString& svgName) {
    if (svgName.isEmpty()) return {};
    auto& st = state();
    auto it = st.rawSvgCache.constFind(svgName);
    if (it != st.rawSvgCache.constEnd()) {
        return it.value();
    }

    QByteArray raw;
    if (!st.iconsDir.isEmpty()) {
        const QString fileName = svgName.endsWith(".svg", Qt::CaseInsensitive) ? svgName : (svgName + ".svg");
        QFile f(QDir(st.iconsDir).filePath(fileName));
        if (f.open(QIODevice::ReadOnly)) {
            raw = f.readAll();
        }
    }
    st.rawSvgCache.insert(svgName, raw);
    return raw;
}

QByteArray prepareSvgBytes(const QByteArray& raw, const QColor& color, qreal strokeWidth) {
    QByteArray out = raw;
    // Qt6::Svg (SVG 1.2 Tiny) requires #rrggbb; alpha is applied via QPainter::setOpacity()
    out.replace("currentColor", color.name(QColor::HexRgb).toUtf8());
    if (std::abs(strokeWidth - 2.0) > 0.01) {
        const QByteArray wStr = QByteArray::number(strokeWidth, 'f', 2);
        out.replace("stroke-width=\"2\"", "stroke-width=\"" + wStr + "\"");
        out.replace("stroke-width='2'", "stroke-width='" + wStr + "'");
    }
    return out;
}

void paintFallbackGlyph(QPainter* p, UiIcon kind, const QRectF& targetRect, const QColor& color) {
    if (!p || targetRect.isEmpty()) return;
    p->save();
    p->setRenderHint(QPainter::Antialiasing, true);
    p->translate(targetRect.topLeft());
    p->scale(targetRect.width() / 16.0, targetRect.height() / 16.0);

    QPen pen(color, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p->setPen(pen);
    p->setBrush(Qt::NoBrush);

    switch (kind) {
        case UiIcon::Plus: {
            p->drawLine(QPointF(8.0, 3.0), QPointF(8.0, 13.0));
            p->drawLine(QPointF(3.0, 8.0), QPointF(13.0, 8.0));
            break;
        }
        case UiIcon::Play: {
            QPainterPath tri;
            tri.moveTo(5.0, 3.2);
            tri.lineTo(13.0, 8.0);
            tri.lineTo(5.0, 12.8);
            tri.closeSubpath();
            p->setPen(Qt::NoPen);
            p->setBrush(color);
            p->drawPath(tri);
            break;
        }
        case UiIcon::Stop: {
            p->setPen(Qt::NoPen);
            p->setBrush(color);
            p->drawRoundedRect(QRectF(4.0, 4.0, 8.0, 8.0), 1.5, 1.5);
            break;
        }
        case UiIcon::Minimap: {
            p->drawRoundedRect(QRectF(2.2, 3.0, 11.6, 10.0), 2.0, 2.0);
            QColor fill = color;
            fill.setAlpha(170);
            p->setPen(Qt::NoPen);
            p->setBrush(fill);
            p->drawRoundedRect(QRectF(3.8, 4.6, 4.0, 3.0), 0.7, 0.7);
            p->drawRoundedRect(QRectF(8.8, 5.2, 3.4, 2.6), 0.7, 0.7);
            p->drawRoundedRect(QRectF(5.2, 8.6, 4.6, 2.8), 0.7, 0.7);
            break;
        }
        case UiIcon::World: {
            p->drawEllipse(QRectF(2.5, 2.5, 11.0, 11.0));
            p->drawEllipse(QRectF(5.5, 2.5, 5.0, 11.0));
            p->drawLine(QPointF(2.8, 8.0), QPointF(13.2, 8.0));
            break;
        }
        case UiIcon::ViewEye: {
            QPainterPath eye;
            eye.moveTo(2.0, 8.0);
            eye.quadTo(8.0, 2.5, 14.0, 8.0);
            eye.quadTo(8.0, 13.5, 2.0, 8.0);
            p->drawPath(eye);
            p->setBrush(color);
            p->drawEllipse(QPointF(8.0, 8.0), 2.1, 2.1);
            break;
        }
        case UiIcon::Fullscreen: {
            p->drawLine(QPointF(2.5, 6.0), QPointF(2.5, 2.5));
            p->drawLine(QPointF(2.5, 2.5), QPointF(6.0, 2.5));
            p->drawLine(QPointF(10.0, 2.5), QPointF(13.5, 2.5));
            p->drawLine(QPointF(13.5, 2.5), QPointF(13.5, 6.0));
            p->drawLine(QPointF(2.5, 10.0), QPointF(2.5, 13.5));
            p->drawLine(QPointF(2.5, 13.5), QPointF(6.0, 13.5));
            p->drawLine(QPointF(10.0, 13.5), QPointF(13.5, 13.5));
            p->drawLine(QPointF(13.5, 13.5), QPointF(13.5, 10.0));
            break;
        }
        case UiIcon::Settings: {
            p->drawEllipse(QPointF(8.0, 8.0), 2.5, 2.5);
            for (int i = 0; i < 8; ++i) {
                const qreal ang = qDegreesToRadians(i * 45.0);
                const QPointF p1(8.0 + std::cos(ang) * 4.3, 8.0 + std::sin(ang) * 4.3);
                const QPointF p2(8.0 + std::cos(ang) * 6.0, 8.0 + std::sin(ang) * 6.0);
                p->drawLine(p1, p2);
            }
            break;
        }
        default: {
            p->drawLine(QPointF(4.0, 4.0), QPointF(12.0, 12.0));
            p->drawLine(QPointF(12.0, 4.0), QPointF(4.0, 12.0));
            break;
        }
    }
    p->restore();
}

QPixmap renderFallbackPixmap(UiIcon kind, const QColor& color, int size) {
    const qreal dpr = effectiveDpr();
    const int px = std::max(1, qRound(size * dpr));
    QPixmap pm(px, px);
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);

    QPainter p(&pm);
    paintFallbackGlyph(&p, kind, QRectF(0.0, 0.0, size, size), color);
    return pm;
}

} // namespace

void setUiIconsDir(const QString& dir) {
    auto& st = state();
    st.iconsDir = dir.isEmpty() ? QString{} : QDir(dir).absolutePath();
    st.rawSvgCache.clear();
    st.pixmapCache.clear();
}

QString uiIconsDir() {
    return state().iconsDir;
}

void clearUiIconCache() {
    auto& st = state();
    st.rawSvgCache.clear();
    st.pixmapCache.clear();
}

QString uiIconName(UiIcon kind) {
    switch (kind) {
        case UiIcon::Plus: return QStringLiteral("plus");
        case UiIcon::Play: return QStringLiteral("play");
        case UiIcon::Stop: return QStringLiteral("square");
        case UiIcon::Pause: return QStringLiteral("pause");
        case UiIcon::Minimap: return QStringLiteral("map");
        case UiIcon::World: return QStringLiteral("globe");
        case UiIcon::ViewEye: return QStringLiteral("eye");
        case UiIcon::Fullscreen: return QStringLiteral("maximize-2");
        case UiIcon::FullscreenExit: return QStringLiteral("minimize-2");
        case UiIcon::Settings: return QStringLiteral("settings");
        case UiIcon::ChevronLeft: return QStringLiteral("chevron-left");
        case UiIcon::ChevronRight: return QStringLiteral("chevron-right");
        case UiIcon::ChevronUp: return QStringLiteral("chevron-up");
        case UiIcon::ChevronDown: return QStringLiteral("chevron-down");
        case UiIcon::ArrowUp: return QStringLiteral("arrow-up");
        case UiIcon::ArrowDown: return QStringLiteral("arrow-down");
        case UiIcon::Close: return QStringLiteral("x");
        case UiIcon::GripVertical: return QStringLiteral("grip-vertical");
        case UiIcon::Zap: return QStringLiteral("zap");
        case UiIcon::Check: return QStringLiteral("check");
        case UiIcon::CornerUpLeft: return QStringLiteral("corner-up-left");
        case UiIcon::Copy: return QStringLiteral("copy");
        case UiIcon::Trash: return QStringLiteral("trash");
        case UiIcon::Scan: return QStringLiteral("scan");
    }
    return {};
}

QPixmap makeUiIconPixmapByName(const QString& svgName, const QColor& color, int size, qreal strokeWidth) {
    if (svgName.isEmpty() || size <= 0) return {};

    const qreal dpr = effectiveDpr();
    const QString key = QString("%1|%2|%3|%4|%5")
                            .arg(svgName)
                            .arg(color.rgba(), 0, 16)
                            .arg(size)
                            .arg(qRound(dpr * 100.0))
                            .arg(qRound(strokeWidth * 100.0));

    auto& st = state();
    if (auto it = st.pixmapCache.constFind(key); it != st.pixmapCache.constEnd()) {
        return it.value();
    }

    const QByteArray raw = loadRawSvg(svgName);
    if (raw.isEmpty()) return {};

    QSvgRenderer renderer(prepareSvgBytes(raw, color, strokeWidth));
    if (!renderer.isValid()) return {};

    const int px = std::max(1, qRound(size * dpr));
    QPixmap rendered(px, px);
    rendered.setDevicePixelRatio(dpr);
    rendered.fill(Qt::transparent);

    {
        QPainter p(&rendered);
        p.setRenderHint(QPainter::Antialiasing, true);
        renderer.render(&p, QRectF(0.0, 0.0, size, size));
    }

    QPixmap pm = rendered;
    if (color.alpha() < 255) {
        pm = QPixmap(px, px);
        pm.setDevicePixelRatio(dpr);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setOpacity(color.alphaF());
        p.drawPixmap(0, 0, rendered);
    }

    if (st.pixmapCache.size() >= 256) {
        st.pixmapCache.clear();
    }
    st.pixmapCache.insert(key, pm);
    return pm;
}

QIcon makeUiIconByName(const QString& svgName, const QColor& color, int size, qreal strokeWidth) {
    const QPixmap pm = makeUiIconPixmapByName(svgName, color, size, strokeWidth);
    return pm.isNull() ? QIcon{} : QIcon(pm);
}

QPixmap makeUiIconPixmap(UiIcon kind, const QColor& color, int size, qreal strokeWidth) {
    const QPixmap svgPm = makeUiIconPixmapByName(uiIconName(kind), color, size, strokeWidth);
    if (!svgPm.isNull()) return svgPm;
    return renderFallbackPixmap(kind, color, size);
}

QIcon makeUiIcon(UiIcon kind, const QColor& color, int size, qreal strokeWidth) {
    return QIcon(makeUiIconPixmap(kind, color, size, strokeWidth));
}

bool paintUiIcon(QPainter* painter, UiIcon kind, const QRectF& targetRect, const QColor& color, qreal strokeWidth) {
    if (!painter || targetRect.isEmpty()) return false;

    const QByteArray raw = loadRawSvg(uiIconName(kind));
    if (!raw.isEmpty()) {
        if (color.alpha() < 255) {
            const int sz = std::max(1, qRound(std::max(targetRect.width(), targetRect.height())));
            const QPixmap pm = makeUiIconPixmapByName(uiIconName(kind), color, sz, strokeWidth);
            if (!pm.isNull()) {
                painter->save();
                painter->setRenderHint(QPainter::SmoothPixmapTransform, true);
                painter->drawPixmap(targetRect, pm, QRectF(0.0, 0.0, pm.width(), pm.height()));
                painter->restore();
                return true;
            }
        }
        QSvgRenderer renderer(prepareSvgBytes(raw, color, strokeWidth));
        if (renderer.isValid()) {
            painter->save();
            painter->setRenderHint(QPainter::Antialiasing, true);
            renderer.render(painter, targetRect);
            painter->restore();
            return true;
        }
    }

    paintFallbackGlyph(painter, kind, targetRect, color);
    return true;
}

} // namespace cviz
