#pragma once

#include "backend/ThemeManager.hpp"
#include "ui/ThemeColor.hpp"

#include <QFont>
#include <QGraphicsObject>
#include <QGraphicsSceneMouseEvent>
#include <QPainter>
#include <QPen>

namespace cviz {

/**
 * Lightweight dashed preview card shown on WorldCanvasView during Spatial Island Creation.
 * Placed automatically by IslandPlacementEngine; supports optional manual drag-nudge and
 * double-click to confirm without mouse-tracking behavior.
 */
class GhostIslandItem final : public QGraphicsObject {
    Q_OBJECT
public:
    static constexpr qreal kWidth = 580.0;
    static constexpr qreal kHeight = 400.0;

    explicit GhostIslandItem(QGraphicsItem* parent = nullptr)
        : QGraphicsObject(parent) {
        setCursor(Qt::OpenHandCursor);
        setAcceptedMouseButtons(Qt::LeftButton);
    }

    QRectF boundingRect() const override {
        return QRectF(-4.0, -4.0, kWidth + 8.0, kHeight + 8.0);
    }

    void setTheme(const Theme& theme) {
        theme_ = theme;
        update();
    }

    void setPreviewInfo(const QString& title, const QString& subtitle) {
        title_ = title;
        subtitle_ = subtitle;
        update();
    }

    void paint(QPainter* painter, const QStyleOptionGraphicsItem*, QWidget*) override {
        painter->setRenderHint(QPainter::Antialiasing, true);

        const QColor bg1 = themeColor(theme_, "bg1", QColor("#111827"));
        const QColor bg2 = themeColor(theme_, "bg2", QColor("#1e293b"));
        const QColor accent = themeColor(theme_, "accent", QColor("#38bdf8"));
        const QColor text0 = themeColor(theme_, "text0", QColor("#f8fafc"));
        const QColor text2 = themeColor(theme_, "text2", QColor("#94a3b8"));
        const QColor onAccent = themeOnColor(theme_, "onAccentStrong", accent);

        QColor fill = bg1;
        fill.setAlpha(175);
        QColor tint = accent;
        tint.setAlpha(20);

        const QRectF card(0.0, 0.0, kWidth, kHeight);
        painter->setBrush(fill);
        painter->setPen(Qt::NoPen);
        painter->drawRoundedRect(card, 10.0, 10.0);

        painter->setBrush(tint);
        painter->drawRoundedRect(card, 10.0, 10.0);

        // Header bar inside ghost card
        const QRectF hdr(1.0, 1.0, kWidth - 2.0, 34.0);
        QColor hdrCol = bg2;
        hdrCol.setAlpha(205);
        painter->setBrush(hdrCol);
        painter->drawRoundedRect(hdr, 9.0, 9.0);

        QPen dashPen(accent, 2.0, Qt::DashLine, Qt::RoundCap, Qt::RoundJoin);
        painter->setPen(dashPen);
        painter->setBrush(Qt::NoBrush);
        painter->drawRoundedRect(card, 10.0, 10.0);

        QFont titleFont("JetBrains Mono", 11, QFont::DemiBold);
        titleFont.setStyleHint(QFont::Monospace);
        painter->setFont(titleFont);
        painter->setPen(text0);
        painter->drawText(QRectF(14.0, 2.0, kWidth - 120.0, 32.0), Qt::AlignLeft | Qt::AlignVCenter,
                          title_.isEmpty() ? QStringLiteral("new_island.c") : title_);

        // PREVIEW pill
        const QRectF pill(kWidth - 88.0, 7.0, 74.0, 20.0);
        QColor pillCol = accent;
        pillCol.setAlpha(220);
        painter->setPen(Qt::NoPen);
        painter->setBrush(pillCol);
        painter->drawRoundedRect(pill, 5.0, 5.0);
        QFont pillFont("JetBrains Mono", 8, QFont::Bold);
        pillFont.setStyleHint(QFont::Monospace);
        painter->setFont(pillFont);
        painter->setPen(onAccent);
        painter->drawText(pill, Qt::AlignCenter, QStringLiteral("PREVIEW"));

        // Center body info
        QFont subFont("JetBrains Mono", 12, QFont::Medium);
        subFont.setStyleHint(QFont::Monospace);
        painter->setFont(subFont);
        painter->setPen(text0);
        painter->drawText(QRectF(24.0, kHeight * 0.5 - 32.0, kWidth - 48.0, 28.0), Qt::AlignCenter,
                          subtitle_.isEmpty() ? QStringLiteral("Starter Template") : subtitle_);

        QFont hintFont("JetBrains Mono", 9);
        hintFont.setStyleHint(QFont::Monospace);
        painter->setFont(hintFont);
        painter->setPen(text2);
        painter->drawText(QRectF(24.0, kHeight * 0.5 + 2.0, kWidth - 48.0, 24.0), Qt::AlignCenter,
                          QStringLiteral("Auto-placed • Drag to adjust • Enter to create • Esc to cancel"));
    }

signals:
    void doubleClicked();

protected:
    void mousePressEvent(QGraphicsSceneMouseEvent* event) override {
        if (event->button() == Qt::LeftButton) {
            dragging_ = true;
            dragStartScene_ = event->scenePos();
            itemStartPos_ = pos();
            setCursor(Qt::ClosedHandCursor);
            event->accept();
            return;
        }
        QGraphicsObject::mousePressEvent(event);
    }

    void mouseMoveEvent(QGraphicsSceneMouseEvent* event) override {
        if (dragging_) {
            setPos(itemStartPos_ + (event->scenePos() - dragStartScene_));
            event->accept();
            return;
        }
        QGraphicsObject::mouseMoveEvent(event);
    }

    void mouseReleaseEvent(QGraphicsSceneMouseEvent* event) override {
        if (dragging_ && event->button() == Qt::LeftButton) {
            dragging_ = false;
            setCursor(Qt::OpenHandCursor);
            event->accept();
            return;
        }
        QGraphicsObject::mouseReleaseEvent(event);
    }

    void mouseDoubleClickEvent(QGraphicsSceneMouseEvent* event) override {
        if (event->button() == Qt::LeftButton) {
            emit doubleClicked();
            event->accept();
            return;
        }
        QGraphicsObject::mouseDoubleClickEvent(event);
    }

private:
    Theme theme_;
    QString title_;
    QString subtitle_;
    bool dragging_ = false;
    QPointF dragStartScene_;
    QPointF itemStartPos_;
};

} // namespace cviz
