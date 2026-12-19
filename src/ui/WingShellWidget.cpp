#include "ui/WingShellWidget.hpp"
#include "ui/IconFactory.hpp"
#include "ui/ThemeColor.hpp"

#include <QEvent>
#include <QHoverEvent>
#include <QMouseEvent>
#include <QStyle>
#include <QWheelEvent>
#include <algorithm>

namespace cviz {

WingShellWidget::WingShellWidget(WingSide side, const QString& shortcutHint, int minWidthPx, QWidget* parent)
    : QFrame(parent), side_(side), shortcutHint_(shortcutHint), minWidthPx_(minWidthPx) {
    setObjectName("WingShell");
    setProperty("dragging", false);
    setAttribute(Qt::WA_Hover, true);
    setMouseTracking(true);
    installEventFilter(this);

    rootLay_ = new QVBoxLayout(this);
    rootLay_->setSpacing(0);
    updateGrabMargins();

    headerBar_ = new QFrame(this);
    headerBar_->setObjectName("WingHeader");
    headerBar_->setFixedHeight(28);
    headerBar_->installEventFilter(this);

    headerLay_ = new QHBoxLayout(headerBar_);
    headerLay_->setContentsMargins(6, 3, 6, 3);
    headerLay_->setSpacing(4);

    dragGrip_ = new QLabel(headerBar_);
    dragGrip_->setObjectName("WingDragGrip");
    dragGrip_->setAlignment(Qt::AlignCenter);
    dragGrip_->setFixedSize(16, 20);
    dragGrip_->setCursor(Qt::OpenHandCursor);
    dragGrip_->setToolTip("Drag to dock around Island (Left / Right / Bottom / Top)");
    dragGrip_->installEventFilter(this);
    headerLay_->addWidget(dragGrip_, 0, Qt::AlignVCenter);

    tabLay_ = new QHBoxLayout();
    tabLay_->setContentsMargins(0, 0, 0, 0);
    tabLay_->setSpacing(4);
    tabSpacer_ = new QWidget(headerBar_);
    tabSpacer_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    tabSpacer_->setCursor(Qt::OpenHandCursor);
    tabSpacer_->installEventFilter(this);
    tabLay_->addWidget(tabSpacer_);
    headerLay_->addLayout(tabLay_, 1);

    hintLbl_ = new QLabel(shortcutHint_, headerBar_);
    hintLbl_->setObjectName("MutedLabel");
    QFont hf("JetBrains Mono", 8);
    hintLbl_->setFont(hf);
    hintLbl_->installEventFilter(this);
    hintLbl_->setVisible(!shortcutHint_.isEmpty());
    headerLay_->addWidget(hintLbl_, 0, Qt::AlignVCenter);

    btnClose_ = new QPushButton(headerBar_);
    btnClose_->setObjectName("WingCloseBtn");
    btnClose_->setFixedSize(20, 20);
    btnClose_->setIconSize(QSize(12, 12));
    btnClose_->setToolTip(QString("Collapse wing (%1 or Esc)").arg(shortcutHint_));
    btnClose_->setCursor(Qt::PointingHandCursor);
    headerLay_->addWidget(btnClose_, 0, Qt::AlignVCenter);

    applyTheme(Theme{});

    rootLay_->addWidget(headerBar_);

    stack_ = new QStackedWidget(this);
    rootLay_->addWidget(stack_, 1);

    connect(btnClose_, &QPushButton::clicked, this, &WingShellWidget::collapseRequested);
}

void WingShellWidget::updateGrabMargins() {
    if (!rootLay_) return;
    switch (side_) {
        case WingSide::Left:
            rootLay_->setContentsMargins(6, 2, 2, 6);
            break;
        case WingSide::Right:
            rootLay_->setContentsMargins(2, 2, 6, 6);
            break;
        case WingSide::Bottom:
            rootLay_->setContentsMargins(2, 2, 6, 6);
            break;
        case WingSide::Top:
            rootLay_->setContentsMargins(2, 6, 6, 2);
            break;
    }
}

void WingShellWidget::setSide(WingSide side) {
    if (side_ == side) return;
    side_ = side;
    updateGrabMargins();
}

void WingShellWidget::setCompactHint(const QString& hint) {
    shortcutHint_ = hint;
    if (hintLbl_) {
        hintLbl_->setText(hint);
        hintLbl_->setVisible(!hint.isEmpty());
    }
    if (btnClose_) {
        btnClose_->setToolTip(QString("Collapse wing (%1 or Esc)").arg(shortcutHint_));
    }
}

void WingShellWidget::applyTheme(const Theme& theme) {
    if (dragGrip_) {
        dragGrip_->setPixmap(makeUiIconPixmap(UiIcon::GripVertical, themeColor(theme, "text2", QColor("#94a3b8")), 13));
    }
    if (btnClose_) {
        btnClose_->setIcon(makeUiIcon(UiIcon::Close, themeColor(theme, "text1", QColor("#cbd5e1")), 12));
    }
}

void WingShellWidget::setDraggingVisual(bool dragging) {
    if (property("dragging").toBool() == dragging) return;
    setProperty("dragging", dragging);
    style()->unpolish(this);
    style()->polish(this);
    update();
}

void WingShellWidget::cancelHeaderDrag() {
    if (!headerPressArmed_ && !draggingHeader_) return;
    const bool wasDragging = draggingHeader_;
    headerPressArmed_ = false;
    draggingHeader_ = false;
    setDraggingVisual(false);
    if (dragGrip_) dragGrip_->setCursor(Qt::OpenHandCursor);
    unsetCursor();
    if (wasDragging) {
        emit headerDragCancelled();
    }
}

void WingShellWidget::addTab(const QString& title, QWidget* page) {
    if (!page) return;
    const int idx = stack_->addWidget(page);
    auto* btn = new QPushButton(title, headerBar_);
    btn->setObjectName("WingTabBtn");
    btn->setCheckable(true);
    btn->setFixedHeight(20);
    btn->setCursor(Qt::PointingHandCursor);
    const int insertPos = std::max(0, tabLay_->indexOf(tabSpacer_));
    tabLay_->insertWidget(insertPos, btn);
    tabButtons_.push_back(btn);

    if (customHeader_) {
        btn->hide();
    }

    connect(btn, &QPushButton::clicked, this, [this, idx]() {
        setCurrentTabIndex(idx);
    });
    syncTabButtons();
}

void WingShellWidget::setCustomHeaderWidget(QWidget* widget) {
    if (customHeader_) {
        tabLay_->removeWidget(customHeader_);
        customHeader_->deleteLater();
        customHeader_ = nullptr;
    }
    for (QPushButton* b : tabButtons_) {
        b->setVisible(widget == nullptr);
    }
    if (tabSpacer_) tabSpacer_->setVisible(widget == nullptr);
    if (widget) {
        customHeader_ = widget;
        widget->setParent(headerBar_);
        tabLay_->insertWidget(0, widget, 1, Qt::AlignVCenter);
        headerBar_->setFixedHeight(38);
        headerLay_->setContentsMargins(6, 4, 6, 4);
        btnClose_->setFixedSize(24, 24);
    } else {
        headerBar_->setFixedHeight(28);
        headerLay_->setContentsMargins(6, 3, 6, 3);
        btnClose_->setFixedSize(20, 20);
    }
}

int WingShellWidget::currentTabIndex() const {
    return stack_->currentIndex();
}

void WingShellWidget::setCurrentTabIndex(int idx) {
    if (idx < 0 || idx >= stack_->count()) return;
    const bool changed = (stack_->currentIndex() != idx);
    stack_->setCurrentIndex(idx);
    syncTabButtons();
    if (changed) emit tabChanged(idx);
}

void WingShellWidget::syncTabButtons() {
    const int cur = stack_->currentIndex();
    const bool multi = tabButtons_.size() > 1;
    for (int i = 0; i < static_cast<int>(tabButtons_.size()); ++i) {
        QPushButton* b = tabButtons_[static_cast<size_t>(i)];
        b->setCheckable(multi);
        b->setChecked(multi && i == cur);
        b->setFlat(!multi);
    }
}

int WingShellWidget::hitResizeMask(const QPoint& p) const {
    constexpr int kEdgeBand = 7;
    constexpr int kCornerBand = 13;
    const bool nearLeft = (p.x() <= kEdgeBand);
    const bool nearRight = (p.x() >= width() - kEdgeBand);
    const bool nearTop = (p.y() <= kEdgeBand);
    const bool nearBottom = (p.y() >= height() - kEdgeBand);
    const bool cornerLeft = (p.x() <= kCornerBand);
    const bool cornerRight = (p.x() >= width() - kCornerBand);
    const bool cornerTop = (p.y() <= kCornerBand);
    const bool cornerBottom = (p.y() >= height() - kCornerBand);

    int mask = None;
    switch (side_) {
        case WingSide::Left:
            if (cornerLeft && cornerBottom) mask = EdgeLeft | EdgeBottom;
            else if (nearLeft) mask |= EdgeLeft;
            else if (nearBottom) mask |= EdgeBottom;
            break;
        case WingSide::Right:
        case WingSide::Bottom:
            if (cornerRight && cornerBottom) mask = EdgeRight | EdgeBottom;
            else if (nearRight) mask |= EdgeRight;
            else if (nearBottom) mask |= EdgeBottom;
            break;
        case WingSide::Top:
            if (cornerRight && cornerTop) mask = EdgeRight | EdgeTop;
            else if (nearRight) mask |= EdgeRight;
            else if (nearTop) mask |= EdgeTop;
            break;
    }
    if (rightResizeLocked_) {
        mask &= ~EdgeRight;
    }
    return mask;
}

Qt::CursorShape WingShellWidget::cursorForMask(int mask) const {
    if ((mask & EdgeLeft) && (mask & EdgeBottom)) return Qt::SizeBDiagCursor;
    if ((mask & EdgeRight) && (mask & EdgeTop)) return Qt::SizeBDiagCursor;
    if ((mask & EdgeRight) && (mask & EdgeBottom)) return Qt::SizeFDiagCursor;
    if (mask & (EdgeLeft | EdgeRight)) return Qt::SizeHorCursor;
    if (mask & (EdgeTop | EdgeBottom)) return Qt::SizeVerCursor;
    return Qt::ArrowCursor;
}

bool WingShellWidget::isDragHandleWidget(QObject* watched) const {
    return watched == dragGrip_ || watched == headerBar_ || watched == tabSpacer_ || watched == hintLbl_;
}

bool WingShellWidget::eventFilter(QObject* watched, QEvent* event) {
    if (watched == this && event->type() == QEvent::HoverMove) {
        const auto* he = static_cast<QHoverEvent*>(event);
        if (activeResizeMask_ == None && !draggingHeader_) {
            const int mask = hitResizeMask(he->position().toPoint());
            if (mask != None) {
                setCursor(cursorForMask(mask));
            } else {
                unsetCursor();
            }
        }
        return QFrame::eventFilter(watched, event);
    }

    if (isDragHandleWidget(watched)) {
        if (event->type() == QEvent::MouseButtonPress) {
            const auto* me = static_cast<QMouseEvent*>(event);
            if (me->button() == Qt::LeftButton) {
                // Defer to resize handle if user grabbed top border edge directly
                if (watched == headerBar_ && hitResizeMask(headerBar_->mapTo(this, me->pos())) != None) {
                    return QFrame::eventFilter(watched, event);
                }
                raise();
                headerPressArmed_ = true;
                draggingHeader_ = false;
                headerDragStartGlobal_ = me->globalPosition().toPoint();
                headerDragStartTopLeft_ = pos();
                return true;
            }
            if (me->button() == Qt::RightButton && draggingHeader_) {
                cancelHeaderDrag();
                return true;
            }
        } else if (event->type() == QEvent::MouseMove) {
            if (headerPressArmed_) {
                const auto* me = static_cast<QMouseEvent*>(event);
                const QPoint gpos = me->globalPosition().toPoint();
                const QPoint delta = gpos - headerDragStartGlobal_;
                if (!draggingHeader_ && delta.manhattanLength() >= 5) {
                    draggingHeader_ = true;
                    setDraggingVisual(true);
                    if (dragGrip_) dragGrip_->setCursor(Qt::ClosedHandCursor);
                    setCursor(Qt::ClosedHandCursor);
                    emit headerDragStarted();
                }
                if (draggingHeader_) {
                    move(headerDragStartTopLeft_ + delta);
                    emit headerDragMoved(gpos);
                }
                return true;
            }
        } else if (event->type() == QEvent::MouseButtonRelease) {
            const auto* me = static_cast<QMouseEvent*>(event);
            if (me->button() == Qt::LeftButton && headerPressArmed_) {
                const bool wasDragging = draggingHeader_;
                headerPressArmed_ = false;
                draggingHeader_ = false;
                setDraggingVisual(false);
                if (dragGrip_) dragGrip_->setCursor(Qt::OpenHandCursor);
                unsetCursor();
                if (wasDragging) {
                    emit headerDragFinished(me->globalPosition().toPoint());
                }
                return true;
            }
        }
    }
    return QFrame::eventFilter(watched, event);
}

void WingShellWidget::mousePressEvent(QMouseEvent* event) {
    raise();
    const int mask = hitResizeMask(event->pos());
    if (event->button() == Qt::LeftButton && mask != None) {
        activeResizeMask_ = mask;
        dragStartGlobal_ = event->globalPosition().toPoint();
        dragStartSize_ = size();
        emit resizeStarted();
        event->accept();
        return;
    }
    event->accept();
}

void WingShellWidget::mouseMoveEvent(QMouseEvent* event) {
    if (activeResizeMask_ != None) {
        const QPoint d = event->globalPosition().toPoint() - dragStartGlobal_;
        int nextW = dragStartSize_.width();
        int nextH = dragStartSize_.height();

        if (activeResizeMask_ & EdgeLeft) nextW = dragStartSize_.width() - d.x();
        else if (activeResizeMask_ & EdgeRight) nextW = dragStartSize_.width() + d.x();

        if (activeResizeMask_ & EdgeTop) nextH = dragStartSize_.height() - d.y();
        else if (activeResizeMask_ & EdgeBottom) nextH = dragStartSize_.height() + d.y();

        const int maxH = std::max(300, (parentWidget() ? parentWidget()->height() : 900) - 24);
        nextW = std::clamp(nextW, minWidthPx_, 1200);
        nextH = std::clamp(nextH, 150, maxH);

        const bool widthEdited = (activeResizeMask_ & (EdgeLeft | EdgeRight)) != 0;
        const bool heightEdited = (activeResizeMask_ & (EdgeTop | EdgeBottom)) != 0;
        emit outerResized(QSize(nextW, nextH), widthEdited, heightEdited);
        event->accept();
        return;
    }

    const int mask = hitResizeMask(event->pos());
    if (mask != None) {
        setCursor(cursorForMask(mask));
    } else {
        unsetCursor();
    }
    event->accept();
}

void WingShellWidget::mouseReleaseEvent(QMouseEvent* event) {
    if (activeResizeMask_ != None && event->button() == Qt::LeftButton) {
        activeResizeMask_ = None;
        unsetCursor();
        emit resizeFinished();
        event->accept();
        return;
    }
    event->accept();
}

void WingShellWidget::mouseDoubleClickEvent(QMouseEvent* event) {
    event->accept();
}

bool WingShellWidget::event(QEvent* ev) {
    if (ev->type() == QEvent::NativeGesture) {
        ev->accept();
        return true;
    }
    return QFrame::event(ev);
}

void WingShellWidget::wheelEvent(QWheelEvent* event) {
    event->accept();
}

} // namespace cviz
