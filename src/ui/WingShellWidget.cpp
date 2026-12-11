#include "ui/WingShellWidget.hpp"

#include <QEvent>
#include <QHoverEvent>
#include <QMouseEvent>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <algorithm>

namespace cviz {

WingShellWidget::WingShellWidget(Side side, const QString& shortcutHint, QWidget* parent)
    : QFrame(parent), side_(side), shortcutHint_(shortcutHint) {
    setObjectName("WingShell");
    setAttribute(Qt::WA_Hover, true);
    setMouseTracking(true);
    installEventFilter(this);

    auto* rootLay = new QVBoxLayout(this);
    rootLay->setContentsMargins(
        (side_ == Side::Left) ? 6 : 2,
        2,
        (side_ == Side::Right) ? 6 : 2,
        6
    );
    rootLay->setSpacing(0);

    headerBar_ = new QFrame(this);
    headerBar_->setObjectName("WingHeader");
    headerBar_->setFixedHeight(28);
    headerLay_ = new QHBoxLayout(headerBar_);
    headerLay_->setContentsMargins(6, 3, 6, 3);
    headerLay_->setSpacing(4);

    tabLay_ = new QHBoxLayout();
    tabLay_->setContentsMargins(0, 0, 0, 0);
    tabLay_->setSpacing(4);
    tabSpacer_ = new QWidget(headerBar_);
    tabSpacer_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    tabLay_->addWidget(tabSpacer_);
    headerLay_->addLayout(tabLay_, 1);

    if (!shortcutHint_.isEmpty()) {
        auto* hint = new QLabel(shortcutHint_, headerBar_);
        hint->setObjectName("MutedLabel");
        QFont hf("JetBrains Mono", 8);
        hint->setFont(hf);
        headerLay_->addWidget(hint, 0, Qt::AlignVCenter);
    }

    btnClose_ = new QPushButton("✕", headerBar_);
    btnClose_->setObjectName("WingCloseBtn");
    btnClose_->setFixedSize(20, 20);
    btnClose_->setToolTip(QString("Collapse wing (%1 or Esc)").arg(shortcutHint_));
    btnClose_->setCursor(Qt::PointingHandCursor);
    headerLay_->addWidget(btnClose_, 0, Qt::AlignVCenter);

    rootLay->addWidget(headerBar_);

    stack_ = new QStackedWidget(this);
    rootLay->addWidget(stack_, 1);

    connect(btnClose_, &QPushButton::clicked, this, &WingShellWidget::collapseRequested);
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
    const bool nearBottom = (p.y() >= height() - kEdgeBand);
    const bool cornerLeft = (p.x() <= kCornerBand);
    const bool cornerRight = (p.x() >= width() - kCornerBand);
    const bool cornerBottom = (p.y() >= height() - kCornerBand);

    int mask = None;
    switch (side_) {
        case Side::Left:
            if (cornerLeft && cornerBottom) mask = EdgeLeft | EdgeBottom;
            else if (nearLeft) mask |= EdgeLeft;
            else if (nearBottom) mask |= EdgeBottom;
            break;
        case Side::Right:
            if (cornerRight && cornerBottom) mask = EdgeRight | EdgeBottom;
            else if (nearRight) mask |= EdgeRight;
            else if (nearBottom) mask |= EdgeBottom;
            break;
    }
    return mask;
}

Qt::CursorShape WingShellWidget::cursorForMask(int mask) const {
    if ((mask & EdgeLeft) && (mask & EdgeBottom)) return Qt::SizeBDiagCursor;
    if ((mask & EdgeRight) && (mask & EdgeBottom)) return Qt::SizeFDiagCursor;
    if (mask & (EdgeLeft | EdgeRight)) return Qt::SizeHorCursor;
    if (mask & EdgeBottom) return Qt::SizeVerCursor;
    return Qt::ArrowCursor;
}

bool WingShellWidget::eventFilter(QObject* watched, QEvent* event) {
    if (watched == this && event->type() == QEvent::HoverMove) {
        const auto* he = static_cast<QHoverEvent*>(event);
        if (activeResizeMask_ == None) {
            const int mask = hitResizeMask(he->position().toPoint());
            if (mask != None) {
                setCursor(cursorForMask(mask));
            } else {
                unsetCursor();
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
        if (activeResizeMask_ & EdgeBottom) nextH = dragStartSize_.height() + d.y();
        const int minW = (side_ == Side::Right) ? 320 : 240;
        const int minH = (side_ == Side::Left) ? 160 : 220;
        const int maxH = std::max(300, (parentWidget() ? parentWidget()->height() : 900) - 24);
        nextW = std::clamp(nextW, minW, 960);
        nextH = std::clamp(nextH, minH, maxH);

        emit outerResized(QSize(nextW, nextH));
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

void WingShellWidget::wheelEvent(QWheelEvent* event) {
    event->accept();
}

} // namespace cviz
