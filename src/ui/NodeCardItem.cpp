#include "ui/NodeCardItem.hpp"
#include "core/ColorRules.hpp"
#include "ui/ThemeColor.hpp"

#include <QFont>
#include <QFontMetricsF>
#include <QLinearGradient>

namespace cviz {

NodeCardItem::NodeCardItem(const QString& addr, QGraphicsItem* parent)
    : QGraphicsItem(parent), addr_(addr) {
    setZValue(10.0);
    setCacheMode(QGraphicsItem::DeviceCoordinateCache);
}

QRectF NodeCardItem::boundingRect() const {
    // Extra top/around margin for pointer badges & focus rings
    return QRectF(-18.0, -30.0, size_.width() + 36.0, size_.height() + 40.0);
}

void NodeCardItem::updateData(
    const GraphNode& node,
    const NodeSize& size,
    const AppSettings& settings,
    const Theme& theme,
    const QStringList& ptrTags,
    const std::optional<QColor>& customColor,
    bool isNew,
    bool isChanged,
    bool isDimmed,
    const std::set<std::string>& changedFields,
    bool isLeaked
) {
    prepareGeometryChange();
    node_ = node;
    size_ = QSizeF(size.width, size.height);
    compact_ = size.compact;
    showAddresses_ = settings.showAddresses;
    showPointerTags_ = settings.showPointerTags;
    theme_ = theme;
    ptrTags_ = ptrTags;
    customColor_ = customColor;
    isNew_ = isNew;
    isChanged_ = isChanged;
    isDimmed_ = isDimmed;
    isLeaked_ = isLeaked;
    changedFields_ = changedFields;
    setOpacity((isDimmed_ || isSelectionDimmed_) ? 0.28 : 1.0);
    if (auto pk = resolvePrimaryField(node, settings.primaryField)) {
        primaryKey_ = QString::fromStdString(*pk);
    } else {
        primaryKey_.clear();
    }
    update();
}

void NodeCardItem::setSelectionState(bool isSelected, bool isSelectionDimmed) {
    if (isSelected_ == isSelected && isSelectionDimmed_ == isSelectionDimmed) return;
    isSelected_ = isSelected;
    isSelectionDimmed_ = isSelectionDimmed;
    setOpacity((isDimmed_ || isSelectionDimmed_) ? 0.28 : 1.0);
    setZValue(isSelected_ ? 14.0 : 10.0);
    update();
}

void NodeCardItem::paint(QPainter* painter, const QStyleOptionGraphicsItem*, QWidget*) {
    painter->setRenderHint(QPainter::Antialiasing, true);

    const QRectF cardRect(0.0, 0.0, size_.width(), size_.height());
    const qreal radius = compact_ ? (showAddresses_ ? 16.0 : size_.height() / 2.0) : 11.0;

    // Glow halo for newly created or modified nodes
    if (isNew_ || isChanged_) {
        QColor halo = isNew_ ? themeColor(theme_, "green", QColor("#34d399"))
                             : themeColor(theme_, "accent", QColor("#38bdf8"));
        halo.setAlpha(95);
        painter->setPen(QPen(halo, 5.0));
        painter->setBrush(Qt::NoBrush);
        painter->drawRoundedRect(cardRect.adjusted(-2.5, -2.5, 2.5, 2.5), radius + 2.0, radius + 2.0);
    }

    // Bright interactive selection ring
    if (isSelected_) {
        QColor selCol = themeColor(theme_, "amber", QColor("#fbbf24"));
        QColor selGlow = selCol;
        selGlow.setAlpha(85);
        painter->setPen(QPen(selGlow, 6.5));
        painter->setBrush(Qt::NoBrush);
        painter->drawRoundedRect(cardRect.adjusted(-3.0, -3.0, 3.0, 3.0), radius + 3.0, radius + 3.0);

        painter->setPen(QPen(selCol, 2.2));
        painter->drawRoundedRect(cardRect.adjusted(-2.0, -2.0, 2.0, 2.0), radius + 2.0, radius + 2.0);
    }

    // Background & border
    QColor borderColor = customColor_.value_or(themeColor(theme_, "nodeBorder", QColor("#38bdf8")));
    QColor topBg = themeColor(theme_, "nodeHeaderBg", QColor("#1d293f"));
    QColor botBg = themeColor(theme_, "nodeBg", QColor("#162032"));
    if (customColor_.has_value()) {
        const QColor c = *customColor_;
        auto blend = [](const QColor& a, const QColor& b, qreal t) {
            return QColor::fromRgbF(
                a.redF() * (1.0 - t) + b.redF() * t,
                a.greenF() * (1.0 - t) + b.greenF() * t,
                a.blueF() * (1.0 - t) + b.blueF() * t
            );
        };
        topBg = blend(botBg, c, 0.42);
        botBg = blend(botBg, c, 0.22);
    }

    QLinearGradient grad(cardRect.topLeft(), cardRect.bottomLeft());
    grad.setColorAt(0.0, topBg);
    grad.setColorAt(1.0, botBg);

    painter->setPen(QPen(borderColor, 1.6));
    painter->setBrush(grad);
    painter->drawRoundedRect(cardRect, radius, radius);

    if (isLeaked_) {
        const QColor leakCol = themeColor(theme_, "red", QColor("#ef4444"));
        painter->setPen(QPen(leakCol, 2.0, Qt::DashLine));
        painter->setBrush(Qt::NoBrush);
        painter->drawRoundedRect(cardRect.adjusted(-3.5, -3.5, 3.5, 3.5), radius + 3.0, radius + 3.0);

        const QRectF badgeR(size_.width() - 36.0, size_.height() - 10.0, 34.0, 13.0);
        painter->setPen(Qt::NoPen);
        painter->setBrush(leakCol);
        painter->drawRoundedRect(badgeR, 4.0, 4.0);
        QFont lf("Inter", 6, QFont::Bold);
        painter->setFont(lf);
        painter->setPen(themeOnColor(theme_, "onRed", leakCol));
        painter->drawText(badgeR, Qt::AlignCenter, "LEAK");
    }

    const QColor text0 = themeColor(theme_, "text0", QColor("#f1f5f9"));
    const QColor text2 = themeColor(theme_, "text2", QColor("#94a3b8"));
    const QColor accent = themeColor(theme_, "accent", QColor("#38bdf8"));
    const QColor amber = themeColor(theme_, "amber", QColor("#fbbf24"));

    QFont monoFont("JetBrains Mono", 10);
    monoFont.setStyleHint(QFont::Monospace);

    if (compact_) {
        QString valStr = QString::fromStdString(node_.type.empty() ? "?" : node_.type);
        if (!primaryKey_.isEmpty()) {
            if (auto v = node_.findField(primaryKey_.toStdString())) {
                valStr = QString::fromStdString(*v);
            }
        }
        QFont valFont = monoFont;
        valFont.setPointSize(13);
        valFont.setBold(true);
        painter->setFont(valFont);
        painter->setPen(text0);
        const QRectF valRect = showAddresses_
            ? QRectF(6.0, 4.0, size_.width() - 12.0, size_.height() - 22.0)
            : cardRect.adjusted(6.0, 0.0, -6.0, 0.0);
        painter->drawText(valRect, Qt::AlignCenter, valStr);

        if (showAddresses_) {
            QFont addrFont = monoFont;
            addrFont.setPointSize(8);
            painter->setFont(addrFont);
            painter->setPen(text2);
            const QFontMetricsF afm(addrFont);
            const QString elided = afm.elidedText(addr_, Qt::ElideMiddle, size_.width() - 16.0);
            painter->drawText(QRectF(8.0, size_.height() - 22.0, size_.width() - 16.0, 16.0),
                              Qt::AlignCenter, elided);
        }
    } else {
        // Multi-field structured card header
        const qreal headerH = 26.0;
        painter->save();
        painter->setClipRect(QRectF(0.0, 0.0, size_.width(), headerH));
        painter->setPen(Qt::NoPen);
        painter->setBrush(topBg);
        painter->drawRoundedRect(QRectF(0.0, 0.0, size_.width(), headerH + radius), radius, radius);
        painter->restore();

        QColor sep = themeColor(theme_, "border", QColor("#27354d"));
        painter->setPen(QPen(sep, 1.0));
        painter->drawLine(QPointF(1.0, headerH), QPointF(size_.width() - 1.0, headerH));

        QFont hdrFont("Inter", 8, QFont::Bold);
        painter->setFont(hdrFont);
        painter->setPen(text2);
        painter->drawText(QRectF(8.0, 0.0, size_.width() * 0.55, headerH),
                          Qt::AlignVCenter | Qt::AlignLeft,
                          QString::fromStdString(node_.type).toUpper());

        if (!primaryKey_.isEmpty()) {
            if (auto pv = node_.findField(primaryKey_.toStdString())) {
                QFont pFont = monoFont;
                pFont.setPointSize(10);
                pFont.setBold(true);
                painter->setFont(pFont);
                painter->setPen(text0);
                painter->drawText(QRectF(8.0, 0.0, size_.width() - 16.0, headerH),
                                  Qt::AlignVCenter | Qt::AlignRight,
                                  QString::fromStdString(*pv));
            }
        }

        qreal y = headerH + 4.0;
        if (showAddresses_) {
            QFont addrFont = monoFont;
            addrFont.setPointSize(8);
            painter->setFont(addrFont);
            painter->setPen(text2);
            const QFontMetricsF afm(addrFont);
            const QString elided = afm.elidedText(addr_, Qt::ElideMiddle, size_.width() - 16.0);
            painter->drawText(QRectF(8.0, y, size_.width() - 16.0, 15.0), Qt::AlignCenter, elided);
            y += 16.0;
        }

        QFont rowFont = monoFont;
        rowFont.setPointSize(9);
        for (const auto& [fk, fv] : node_.fields) {
            const QRectF rowRect(7.0, y, size_.width() - 14.0, 19.0);
            const bool isFieldChanged = changedFields_.contains(fk);
            const bool isPrimary = (!primaryKey_.isEmpty() && fk == primaryKey_.toStdString());
            if (isFieldChanged) {
                QColor fc = amber;
                fc.setAlpha(55);
                painter->setPen(Qt::NoPen);
                painter->setBrush(fc);
                painter->drawRoundedRect(rowRect, 4.0, 4.0);
            } else if (isPrimary) {
                QColor pc = accent;
                pc.setAlpha(35);
                painter->setPen(Qt::NoPen);
                painter->setBrush(pc);
                painter->drawRoundedRect(rowRect, 4.0, 4.0);
            }

            rowFont.setBold(false);
            painter->setFont(rowFont);
            painter->setPen(text2);
            painter->drawText(rowRect.adjusted(4.0, 0.0, -4.0, 0.0),
                              Qt::AlignVCenter | Qt::AlignLeft,
                              QString::fromStdString(fk));

            rowFont.setBold(true);
            painter->setFont(rowFont);
            painter->setPen(text0);
            painter->drawText(rowRect.adjusted(4.0, 0.0, -4.0, 0.0),
                              Qt::AlignVCenter | Qt::AlignRight,
                              QString::fromStdString(fv));
            y += 21.0;
        }
    }

    // Floating pointer variable badges above card
    if (showPointerTags_ && !ptrTags_.isEmpty()) {
        QFont tagFont = monoFont;
        tagFont.setPointSize(8);
        tagFont.setBold(true);
        painter->setFont(tagFont);
        const QFontMetricsF fm(tagFont);

        const QString joined = ptrTags_.join(" • ");
        const qreal tw = fm.horizontalAdvance(joined) + 14.0;
        const qreal th = 18.0;
        const QRectF tagRect((size_.width() - tw) / 2.0, -th - 6.0, tw, th);

        const QColor greenCol = themeColor(theme_, "green", QColor("#34d399"));
        QLinearGradient pillGrad(tagRect.topLeft(), tagRect.bottomRight());
        pillGrad.setColorAt(0.0, greenCol);
        pillGrad.setColorAt(1.0, accent);

        painter->setPen(Qt::NoPen);
        painter->setBrush(pillGrad);
        painter->drawRoundedRect(tagRect, 9.0, 9.0);

        const QColor pillDarkInk = theme_.isDark
            ? themeColor(theme_, "bg0", QColor("#0b1120"))
            : QColor("#0b1120");
        const QColor pillFg = theme_.colors.contains("onPill")
            ? themeColor(theme_, "onPill")
            : contrastForegroundForPair(greenCol, accent, QColor("#ffffff"), pillDarkInk);
        painter->setPen(pillFg);
        painter->drawText(tagRect, Qt::AlignCenter, joined);
    }
}

} // namespace cviz
