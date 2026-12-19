#pragma once

#include <QColor>
#include <QIcon>
#include <QPainter>
#include <QPixmap>
#include <QRectF>
#include <QString>

namespace cviz {

enum class UiIcon {
    Plus,
    Play,
    Stop,
    Pause,
    Minimap,
    World,
    ViewEye,
    Fullscreen,
    FullscreenExit,
    Settings,
    ChevronLeft,
    ChevronRight,
    ChevronUp,
    ChevronDown,
    ArrowUp,
    ArrowDown,
    Close,
    GripVertical,
    Zap,
    Check,
    CornerUpLeft,
    Copy,
    Trash,
    Scan,
};

void setUiIconsDir(const QString& dir);
QString uiIconsDir();
void clearUiIconCache();

QString uiIconName(UiIcon kind);

QPixmap makeUiIconPixmapByName(const QString& svgName, const QColor& color, int size = 16, qreal strokeWidth = 2.0);
QIcon makeUiIconByName(const QString& svgName, const QColor& color, int size = 16, qreal strokeWidth = 2.0);

QPixmap makeUiIconPixmap(UiIcon kind, const QColor& color, int size = 16, qreal strokeWidth = 2.0);
QIcon makeUiIcon(UiIcon kind, const QColor& color, int size = 16, qreal strokeWidth = 2.0);

bool paintUiIcon(QPainter* painter, UiIcon kind, const QRectF& targetRect, const QColor& color, qreal strokeWidth = 2.0);

} // namespace cviz
