#pragma once

#include "backend/ThemeManager.hpp"
#include "ui/AppSettingsStore.hpp"

#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <QWidget>
#include <vector>

namespace cviz {

/**
 * Floating themed wing container dockable to Left, Right, Bottom, or Top of the active island.
 * - Supports free 2D resizing along all non-anchored outer edges & corners for its current WingSide.
 * - Supports header/grip drag-to-reposition around the Island with drop-preview feedback.
 * - Raises on click and absorbs mouse/wheel events cleanly.
 */
class WingShellWidget final : public QFrame {
    Q_OBJECT
public:
    WingShellWidget(WingSide side, const QString& shortcutHint, int minWidthPx, QWidget* parent = nullptr);

    void addTab(const QString& title, QWidget* page);
    void setCustomHeaderWidget(QWidget* widget);
    int currentTabIndex() const;
    void setCurrentTabIndex(int idx);

    WingSide side() const { return side_; }
    void setSide(WingSide side);
    void setRightResizeLocked(bool locked) { rightResizeLocked_ = locked; }
    void setCompactHint(const QString& hint);
    void applyTheme(const Theme& theme);
    void cancelHeaderDrag();
    bool isDraggingHeader() const { return draggingHeader_; }

signals:
    void tabChanged(int idx);
    void collapseRequested();
    void resizeStarted();
    void outerResized(const QSize& newSize, bool widthEdited, bool heightEdited);
    void resizeFinished();
    void headerDragStarted();
    void headerDragMoved(const QPoint& globalPos);
    void headerDragFinished(const QPoint& globalPos);
    void headerDragCancelled();

protected:
    bool event(QEvent* ev) override;
    bool eventFilter(QObject* watched, QEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;

private:
    enum ResizeMask {
        None = 0,
        EdgeLeft = 1 << 0,
        EdgeRight = 1 << 1,
        EdgeBottom = 1 << 2,
        EdgeTop = 1 << 3,
    };

    void updateGrabMargins();
    void setDraggingVisual(bool dragging);
    int hitResizeMask(const QPoint& localPos) const;
    Qt::CursorShape cursorForMask(int mask) const;
    void syncTabButtons();
    bool isDragHandleWidget(QObject* watched) const;

    WingSide side_;
    QString shortcutHint_;
    int minWidthPx_ = 240;

    QVBoxLayout* rootLay_ = nullptr;
    QFrame* headerBar_ = nullptr;
    QHBoxLayout* headerLay_ = nullptr;
    QLabel* dragGrip_ = nullptr;
    QHBoxLayout* tabLay_ = nullptr;
    QWidget* tabSpacer_ = nullptr;
    QWidget* customHeader_ = nullptr;
    QLabel* hintLbl_ = nullptr;
    QPushButton* btnClose_ = nullptr;
    QStackedWidget* stack_ = nullptr;
    std::vector<QPushButton*> tabButtons_;

    int activeResizeMask_ = None;
    bool rightResizeLocked_ = false;
    QPoint dragStartGlobal_;
    QSize dragStartSize_;

    bool headerPressArmed_ = false;
    bool draggingHeader_ = false;
    QPoint headerDragStartGlobal_;
    QPoint headerDragStartTopLeft_;
};

} // namespace cviz
