#pragma once

#include "backend/ThemeManager.hpp"

#include <QPointF>
#include <QRectF>
#include <QString>
#include <QVector>
#include <QWidget>

namespace cviz {

struct MinimapIslandEntry {
    QString id;
    QString title;
    QRectF sceneRect;
    int stepCount = 0;
    int colorSlot = 0;
    bool isLastFocused = false;
};

/**
 * Translucent World Map overview shown in the bottom-right corner strictly when
 * no island is active (World Explore mode). Uses deterministic theme-harmonized
 * colors per island slot, shows abbreviated stems, hover filename/steps footer,
 * live viewport box, click-to-activate, and drag-to-pan camera navigation.
 */
class WorldMinimapWidget final : public QWidget {
    Q_OBJECT
public:
    explicit WorldMinimapWidget(QWidget* parent = nullptr);

    void setTheme(const Theme& theme);
    void updateSnapshot(const QVector<MinimapIslandEntry>& islands, const QRectF& cameraSceneRect);

signals:
    void islandActivated(const QString& islandId);
    void cameraPanRequested(const QPointF& sceneCenter);

protected:
    bool event(QEvent* ev) override;
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;

private:
    struct LayoutTransform {
        QRectF mapRect;
        QRectF worldBounds;
        qreal scale = 1.0;
        QPointF offset;
        bool valid = false;
    };

    LayoutTransform computeTransform() const;
    QRectF projectToMinimap(const LayoutTransform& tf, const QRectF& sceneRect) const;
    QPointF unprojectToScene(const LayoutTransform& tf, const QPointF& widgetPos) const;
    QString hitTestIsland(const LayoutTransform& tf, const QPointF& widgetPos) const;
    QColor slotColor(int colorSlot) const;

    Theme theme_;
    QVector<MinimapIslandEntry> islands_;
    QRectF cameraSceneRect_;
    QString hoveredIslandId_;
    bool draggingPan_ = false;
    QString pressedIslandId_;
    QPoint pressPos_;
};

} // namespace cviz
