#include "ui/StructXRayDock.hpp"
#include "ui/IconFactory.hpp"
#include "ui/ThemeColor.hpp"

#include <QBrush>
#include <QFont>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollArea>
#include <QStyle>
#include <QToolTip>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace cviz {

StructByteGridWidget::StructByteGridWidget(QWidget* parent)
    : QWidget(parent) {
    setMouseTracking(true);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

void StructByteGridWidget::setAnalysis(const StructXRayAnalysis& analysis) {
    analysis_ = analysis;
    updateGeometry();
    update();
}

void StructByteGridWidget::setTheme(const Theme& theme) {
    theme_ = theme;
    update();
}

QSize StructByteGridWidget::sizeHint() const {
    const int rows = std::max(1, (analysis_.totalSize + 7) / 8);
    return QSize(220, 22 + rows * 28 + 8);
}

QSize StructByteGridWidget::minimumSizeHint() const {
    const int rows = std::max(1, (analysis_.totalSize + 7) / 8);
    return QSize(180, 22 + rows * 28 + 8);
}

void StructByteGridWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    hitBoxes_.clear();

    const QColor bg = themeColor(theme_, "bg0", QColor("#0b0f17"));
    const QColor border = themeColor(theme_, "border", QColor("#27354d"));
    const QColor text0 = themeColor(theme_, "text0", QColor("#f1f5f9"));
    const QColor text2 = themeColor(theme_, "text2", QColor("#94a3b8"));
    const QColor red = themeColor(theme_, "red", QColor("#ef4444"));

    const QList<QColor> palette = {
        themeColor(theme_, "accent", QColor("#38bdf8")),
        themeColor(theme_, "green", QColor("#34d399")),
        themeColor(theme_, "purple", QColor("#c084fc")),
        themeColor(theme_, "amber", QColor("#fbbf24")),
        themeColor(theme_, "edgeForward", QColor("#60a5fa")),
        themeColor(theme_, "syntaxPreproc", QColor("#f472b6")),
    };

    p.fillRect(rect(), bg);
    p.setPen(QPen(border, 1.0));
    p.drawRoundedRect(rect().adjusted(0, 0, -1, -1), 6.0, 6.0);

    if (analysis_.totalSize <= 0 || analysis_.segments.empty()) {
        p.setPen(text2);
        p.drawText(rect(), Qt::AlignCenter, "No struct layout captured yet.\nTrace code or click a node on the canvas.");
        return;
    }

    const qreal leftGutter = 38.0;
    const qreal rightPad = 8.0;
    const qreal topHdr = 19.0;
    const qreal rowH = 28.0;
    const qreal gridW = std::max<qreal>(120.0, width() - leftGutter - rightPad);
    const qreal byteW = gridW / 8.0;

    QFont mono("JetBrains Mono", 8);
    mono.setStyleHint(QFont::Monospace);
    QFont labelFont("Inter", 8, QFont::Bold);

    // Byte column headers (+0 .. +7)
    p.setFont(mono);
    p.setPen(text2);
    for (int col = 0; col < 8; ++col) {
        const QRectF hdrCell(leftGutter + col * byteW, 4.0, byteW, 18.0);
        p.drawText(hdrCell, Qt::AlignCenter, QString("+%1").arg(col));
    }

    const int rows = std::max(1, (analysis_.totalSize + 7) / 8);
    for (int r = 0; r < rows; ++r) {
        const qreal y = topHdr + r * rowH;
        const QRectF gutterRect(6.0, y + 3.0, leftGutter - 10.0, rowH - 6.0);
        p.setFont(mono);
        p.setPen(text2);
        p.drawText(gutterRect, Qt::AlignRight | Qt::AlignVCenter, QString("+%1").arg(r * 8));

        // 8 byte background grid slots
        for (int c = 0; c < 8; ++c) {
            const int byteIdx = r * 8 + c;
            const QRectF cell(leftGutter + c * byteW, y + 3.0, byteW, rowH - 6.0);
            if (byteIdx < analysis_.totalSize) {
                p.setPen(QPen(border, 0.7));
                p.setBrush(Qt::NoBrush);
                p.drawRect(cell);
            }
        }
    }

    // Paint each segment across row slices
    int colorIdx = 0;
    for (const auto& seg : analysis_.segments) {
        QColor baseCol = seg.isPadding ? red : palette[colorIdx % palette.size()];
        if (!seg.isPadding) ++colorIdx;

        int rem = seg.byteSize;
        int curByte = seg.startByte;
        while (rem > 0) {
            const int row = curByte / 8;
            const int col = curByte % 8;
            const int take = std::min(rem, 8 - col);

            const qreal x = leftGutter + col * byteW + 1.5;
            const qreal y = topHdr + row * rowH + 4.5;
            const qreal w = take * byteW - 3.0;
            const qreal h = rowH - 9.0;
            const QRectF r(x, y, std::max<qreal>(4.0, w), h);

            if (seg.isPadding) {
                QColor fill = baseCol;
                fill.setAlpha(45);
                p.setBrush(QBrush(fill, Qt::BDiagPattern));
                QColor penCol = baseCol;
                penCol.setAlpha(150);
                p.setPen(QPen(penCol, 1.0, Qt::DashLine));
                p.drawRoundedRect(r, 4.0, 4.0);
            } else {
                QColor fill = baseCol;
                fill.setAlpha(72);
                p.setBrush(fill);
                p.setPen(QPen(baseCol, 1.4));
                p.drawRoundedRect(r, 4.0, 4.0);
            }

            const QString rawLabel = seg.isPadding
                ? QString("PAD (%1B)").arg(seg.byteSize)
                : QString("%1 (%2B)").arg(QString::fromStdString(seg.label)).arg(seg.byteSize);
            p.setFont(labelFont);
            p.setPen(seg.isPadding ? baseCol : text0);
            const QFontMetrics fm(labelFont);
            p.drawText(r.adjusted(3, 0, -3, 0), Qt::AlignCenter,
                       fm.elidedText(rawLabel, Qt::ElideRight, std::max(8, static_cast<int>(w - 6))));

            const QString tip = seg.isPadding
                ? QString("Padding bytes: +%1 .. +%2 (%3 bytes wasted)")
                      .arg(seg.startByte)
                      .arg(seg.startByte + seg.byteSize - 1)
                      .arg(seg.byteSize)
                : QString("%1 : %2\nOffset: +%3 .. +%4 (%5 bytes, align %6)")
                      .arg(QString::fromStdString(seg.label))
                      .arg(QString::fromStdString(seg.typeName))
                      .arg(seg.startByte)
                      .arg(seg.startByte + seg.byteSize - 1)
                      .arg(seg.byteSize)
                      .arg(seg.alignment);
            hitBoxes_.push_back({r, tip});

            curByte += take;
            rem -= take;
        }
    }
}

void StructByteGridWidget::mouseMoveEvent(QMouseEvent* event) {
    const QPointF p = event->position();
    for (const auto& hb : hitBoxes_) {
        if (hb.rect.contains(p)) {
            QToolTip::showText(event->globalPosition().toPoint(), hb.tooltip, this);
            return;
        }
    }
    QToolTip::hideText();
}

StructXRayDock::StructXRayDock(QWidget* parent)
    : QWidget(parent) {
    setObjectName("StructXRayDock");
    setupUi();
}

void StructXRayDock::setupUi() {
    auto* outerLay = new QVBoxLayout(this);
    outerLay->setContentsMargins(0, 0, 0, 0);
    outerLay->setSpacing(0);

    auto* container = new QFrame(this);
    container->setObjectName("DockContainer");
    outerLay->addWidget(container);
    auto* rootLay = new QVBoxLayout(container);
    rootLay->setContentsMargins(0, 0, 0, 0);
    rootLay->setSpacing(0);

    // Compact inline header: Struct [combo] | 24B · A8 · P4B | ✓ Optimal / ⚡ Save NB | [Table ▾]
    auto* hdr = new QFrame(container);
    hdr->setObjectName("PanelHeaderBar");
    auto* hdrLay = new QHBoxLayout(hdr);
    hdrLay->setContentsMargins(6, 3, 6, 3);
    hdrLay->setSpacing(4);

    auto* lbl = new QLabel("Struct:", hdr);
    structCombo_ = new QComboBox(hdr);
    structCombo_->setMinimumWidth(68);
    structCombo_->setMinimumContentsLength(6);
    structCombo_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    structCombo_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    structCombo_->setFixedHeight(22);
    summaryLbl_ = new QLabel("", hdr);
    summaryLbl_->setObjectName("AccentLabel");
    optIconLbl_ = new QLabel(hdr);
    optIconLbl_->setFixedSize(14, 14);
    optIconLbl_->setAlignment(Qt::AlignCenter);
    optIconLbl_->hide();
    optStatusLbl_ = new QLabel("", hdr);
    btnTable_ = new QPushButton("Table", hdr);
    btnTable_->setObjectName("CompactModeBtn");
    btnTable_->setCheckable(true);
    btnTable_->setChecked(false);
    btnTable_->setIconSize(QSize(12, 12));
    btnTable_->setLayoutDirection(Qt::RightToLeft);
    btnTable_->setFixedHeight(22);
    btnTable_->setCursor(Qt::PointingHandCursor);
    btnTable_->setToolTip("Show/hide full-width field offsets table");

    hdrLay->addWidget(lbl);
    hdrLay->addWidget(structCombo_, 1);
    hdrLay->addWidget(summaryLbl_);
    hdrLay->addSpacing(2);
    hdrLay->addWidget(optIconLbl_);
    hdrLay->addWidget(optStatusLbl_);
    hdrLay->addWidget(btnTable_);
    rootLay->addWidget(hdr);

    auto* scroll = new QScrollArea(container);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    auto* body = new QWidget(scroll);
    body->setObjectName("DockBody");
    auto* lay = new QVBoxLayout(body);
    lay->setContentsMargins(8, 6, 8, 8);
    lay->setSpacing(6);

    gridWidget_ = new StructByteGridWidget(body);
    lay->addWidget(gridWidget_);

    fieldsTable_ = new QTableWidget(0, 4, body);
    fieldsTable_->setHorizontalHeaderLabels({"Offset", "Size", "Align", "Field"});
    fieldsTable_->verticalHeader()->setVisible(false);
    fieldsTable_->verticalHeader()->setDefaultSectionSize(22);
    fieldsTable_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    fieldsTable_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    fieldsTable_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    fieldsTable_->horizontalHeader()->setStretchLastSection(true);
    fieldsTable_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    fieldsTable_->setSelectionMode(QAbstractItemView::SingleSelection);
    QFont mono("JetBrains Mono", 9);
    mono.setStyleHint(QFont::Monospace);
    fieldsTable_->setFont(mono);
    fieldsTable_->setMinimumHeight(110);
    fieldsTable_->hide();
    lay->addWidget(fieldsTable_, 1);
    lay->addStretch(1);

    scroll->setWidget(body);
    rootLay->addWidget(scroll, 1);

    connect(btnTable_, &QPushButton::toggled, this, [this](bool show) {
        fieldsTable_->setVisible(show);
        updateTableIcon();
    });
    connect(structCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
        renderSelected();
    });
    updateTableIcon();
}

void StructXRayDock::updateTableIcon() {
    const QColor fg = themeColor(theme_, "text1", QColor("#cbd5e1"));
    btnTable_->setIcon(makeUiIcon(
        btnTable_->isChecked() ? UiIcon::ChevronUp : UiIcon::ChevronDown, fg, 12));
}

void StructXRayDock::applyTheme(const Theme& theme) {
    theme_ = theme;
    gridWidget_->setTheme(theme);
    updateTableIcon();
    renderSelected();
}

void StructXRayDock::setStructLayouts(const std::map<std::string, StructLayoutInfo>& layouts) {
    layouts_ = layouts;

    const QString prev = structCombo_->currentData().toString();
    structCombo_->blockSignals(true);
    structCombo_->clear();
    for (const auto& [name, info] : layouts_) {
        structCombo_->addItem(
            QString("%1 (%2B)").arg(QString::fromStdString(name)).arg(info.totalSize),
            QString::fromStdString(name)
        );
    }
    const int idx = structCombo_->findData(prev);
    if (idx >= 0) {
        structCombo_->setCurrentIndex(idx);
    } else if (structCombo_->count() > 0) {
        structCombo_->setCurrentIndex(0);
    }
    structCombo_->blockSignals(false);
    renderSelected();
}

void StructXRayDock::selectStruct(const QString& structName) {
    if (structName.isEmpty()) return;
    const int idx = structCombo_->findData(structName);
    if (idx >= 0 && idx != structCombo_->currentIndex()) {
        structCombo_->setCurrentIndex(idx);
    }
}

void StructXRayDock::renderSelected() {
    const QString name = structCombo_->currentData().toString();
    auto it = layouts_.find(name.toStdString());
    if (it == layouts_.end()) {
        summaryLbl_->clear();
        optIconLbl_->hide();
        optStatusLbl_->clear();
        optStatusLbl_->setToolTip(QString());
        gridWidget_->setAnalysis(StructXRayAnalysis{});
        fieldsTable_->setRowCount(0);
        return;
    }

    const StructXRayAnalysis analysis = StructXRay::analyze(it->second);
    summaryLbl_->setText(
        QString("%1B · A%2 · P%3B")
            .arg(analysis.totalSize)
            .arg(analysis.alignment)
            .arg(analysis.paddingBytes)
    );
    summaryLbl_->setToolTip(
        QString("%1 bytes • %2-byte aligned • %3B padding (%4%)")
            .arg(analysis.totalSize)
            .arg(analysis.alignment)
            .arg(analysis.paddingBytes)
            .arg(QString::number(analysis.wastedPercent, 'f', 1))
    );
    if (analysis.bytesSaved > 0) {
        const QColor amber = themeColor(theme_, "amber", QColor("#fbbf24"));
        optIconLbl_->setPixmap(makeUiIconPixmap(UiIcon::Zap, amber, 12));
        optIconLbl_->show();
        optStatusLbl_->setText(QString("Save %1B").arg(analysis.bytesSaved));
        optStatusLbl_->setStyleSheet(QString("color: %1; font-weight: 700; font-size: 11px;").arg(amber.name()));
    } else {
        const QColor green = themeColor(theme_, "green", QColor("#34d399"));
        optIconLbl_->setPixmap(makeUiIconPixmap(UiIcon::Check, green, 12));
        optIconLbl_->show();
        optStatusLbl_->setText("Optimal");
        optStatusLbl_->setStyleSheet(QString("color: %1; font-weight: 600; font-size: 11px;").arg(green.name()));
    }
    optStatusLbl_->setToolTip(QString::fromStdString(analysis.suggestionText));
    gridWidget_->setAnalysis(analysis);

    fieldsTable_->setRowCount(0);
    for (const auto& seg : analysis.segments) {
        const int r = fieldsTable_->rowCount();
        fieldsTable_->insertRow(r);
        auto* cOff = new QTableWidgetItem(QString("+%1").arg(seg.startByte));
        auto* cSz = new QTableWidgetItem(QString("%1B").arg(seg.byteSize));
        auto* cAl = new QTableWidgetItem(seg.isPadding ? QStringLiteral("—") : QString("%1B").arg(seg.alignment));
        auto* cName = new QTableWidgetItem(
            seg.isPadding
                ? QString::fromStdString(seg.label)
                : QString("%1 (%2)").arg(QString::fromStdString(seg.label), QString::fromStdString(seg.typeName))
        );
        if (seg.isPadding) {
            const QColor red = themeColor(theme_, "red", QColor("#ef4444"));
            QColor bg = red;
            bg.setAlpha(28);
            for (auto* cell : {cOff, cSz, cAl, cName}) {
                cell->setBackground(bg);
                cell->setForeground(red);
            }
        }
        fieldsTable_->setItem(r, 0, cOff);
        fieldsTable_->setItem(r, 1, cSz);
        fieldsTable_->setItem(r, 2, cAl);
        fieldsTable_->setItem(r, 3, cName);
    }
}

} // namespace cviz
