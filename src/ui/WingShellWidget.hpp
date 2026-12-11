#pragma once

#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QStackedWidget>
#include <QWidget>
#include <vector>

namespace cviz {

/**
 * Floating themed wing container anchored to Left, Right, or Bottom of the active island.
 * - Supports free 2D resizing along all non-anchored outer edges & corners.
 * - Left/Right stay top-aligned to cardRect.top() (so Top-edge resize is intentionally omitted).
 * - Raises on click and absorbs mouse/wheel events cleanly.
 */
class WingShellWidget final : public QFrame {
    Q_OBJECT
public:
    enum class Side {
        Left = 0,
        Right = 1,
    };

    WingShellWidget(Side side, const QString& shortcutHint, QWidget* parent = nullptr);

    void addTab(const QString& title, QWidget* page);
    void setCustomHeaderWidget(QWidget* widget);
    int currentTabIndex() const;
    void setCurrentTabIndex(int idx);
    Side side() const { return side_; }

signals:
    void tabChanged(int idx);
    void collapseRequested();
    void outerResized(const QSize& newSize);
    void resizeFinished();

protected:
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
    };

    int hitResizeMask(const QPoint& localPos) const;
    Qt::CursorShape cursorForMask(int mask) const;
    void syncTabButtons();

    Side side_;
    QString shortcutHint_;
    QFrame* headerBar_ = nullptr;
    QHBoxLayout* headerLay_ = nullptr;
    QHBoxLayout* tabLay_ = nullptr;
    QWidget* tabSpacer_ = nullptr;
    QWidget* customHeader_ = nullptr;
    QPushButton* btnClose_ = nullptr;
    QStackedWidget* stack_ = nullptr;
    std::vector<QPushButton*> tabButtons_;

    int activeResizeMask_ = None;
    QPoint dragStartGlobal_;
    QSize dragStartSize_;
};

} // namespace cviz
