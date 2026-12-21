#include "ui/AsmDock.hpp"
#include "core/AsmParser.hpp"
#include "ui/AsmFormatHelper.hpp"
#include "ui/ThemeColor.hpp"

#include <QFileInfo>
#include <QFont>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QResizeEvent>
#include <QVBoxLayout>
#include <set>

namespace cviz {

namespace {

constexpr int kNarrowAsmWidthPx = 440;
constexpr int kDualAsmMinWidthPx = 860;

QTableWidget* makeAsmTable(QWidget* parent) {
    auto* t = new QTableWidget(0, 3, parent);
    t->setHorizontalHeaderLabels({"Line", "Addr", "x86-64 Instruction (Intel)"});
    t->verticalHeader()->setVisible(false);
    t->verticalHeader()->setDefaultSectionSize(22);
    t->horizontalHeader()->setMinimumSectionSize(32);
    t->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    t->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    t->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    t->setTextElideMode(Qt::ElideRight);
    t->setEditTriggers(QAbstractItemView::NoEditTriggers);
    t->setSelectionBehavior(QAbstractItemView::SelectRows);
    t->setSelectionMode(QAbstractItemView::SingleSelection);
    QFont mono("JetBrains Mono", 9);
    mono.setStyleHint(QFont::Monospace);
    t->setFont(mono);
    return t;
}

QTableWidget* makeDualAsmTable(QWidget* parent) {
    auto* t = new QTableWidget(0, 7, parent);
    t->setHorizontalHeaderLabels({
        "Line", "Addr", "x86-64 Instruction (1–6)",
        "",
        "Line", "Addr", "x86-64 Instruction (7–12)",
    });
    t->verticalHeader()->setVisible(false);
    t->verticalHeader()->setDefaultSectionSize(22);
    t->horizontalHeader()->setMinimumSectionSize(32);
    t->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    t->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    t->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    t->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Fixed);
    t->setColumnWidth(3, 6);
    t->horizontalHeader()->setSectionResizeMode(4, QHeaderView::ResizeToContents);
    t->horizontalHeader()->setSectionResizeMode(5, QHeaderView::ResizeToContents);
    t->horizontalHeader()->setSectionResizeMode(6, QHeaderView::Stretch);
    t->setTextElideMode(Qt::ElideRight);
    t->setEditTriggers(QAbstractItemView::NoEditTriggers);
    t->setSelectionBehavior(QAbstractItemView::SelectItems);
    t->setSelectionMode(QAbstractItemView::SingleSelection);
    QFont mono("JetBrains Mono", 9);
    mono.setStyleHint(QFont::Monospace);
    t->setFont(mono);
    return t;
}

bool sameFile(const std::string& a, const QString& b) {
    if (a.empty() || b.isEmpty()) return false;
    const QString qa = QString::fromStdString(a);
    if (qa == b) return true;
    return QFileInfo(qa).fileName() == QFileInfo(b).fileName();
}

} // namespace

AsmDock::AsmDock(QWidget* parent)
    : QWidget(parent) {
    setObjectName("AsmDock");
    setupUi();
}

void AsmDock::setupUi() {
    auto* outerLay = new QVBoxLayout(this);
    outerLay->setContentsMargins(0, 0, 0, 0);
    outerLay->setSpacing(0);

    auto* container = new QFrame(this);
    container->setObjectName("DockContainer");
    outerLay->addWidget(container);
    auto* rootLay = new QVBoxLayout(container);
    rootLay->setContentsMargins(0, 0, 0, 0);
    rootLay->setSpacing(0);

    // Header
    auto* hdr = new QFrame(container);
    hdr->setObjectName("PanelHeaderBar");
    auto* hdrLay = new QHBoxLayout(hdr);
    hdrLay->setContentsMargins(6, 3, 6, 3);
    hdrLay->setSpacing(4);

    btnO0_ = new QPushButton("-O0", hdr);
    btnO2_ = new QPushButton("-O2", hdr);
    btnDiff_ = new QPushButton("Diff", hdr);
    for (auto* b : {btnO0_, btnO2_, btnDiff_}) {
        b->setObjectName("CompactModeBtn");
        b->setCheckable(true);
        b->setFixedHeight(22);
        b->setCursor(Qt::PointingHandCursor);
    }
    btnO0_->setChecked(true);
    btnO0_->setToolTip("Show unoptimized (-O0) binary disassembly synced with steps & RIP");
    btnO2_->setToolTip("Compile and inspect -O2 optimized assembly (cached by source hash)");
    btnDiff_->setToolTip("Compare -O0 vs -O2 assembly side by side");

    funcCombo_ = new QComboBox(hdr);
    funcCombo_->setMinimumWidth(68);
    funcCombo_->setMinimumContentsLength(6);
    funcCombo_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    funcCombo_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    funcCombo_->setFixedHeight(22);
    funcCombo_->addItem("All Functions", "");

    metaLbl_ = new QLabel("", hdr);
    metaLbl_->setObjectName("AccentLabel");
    metaLbl_->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred);

    hdrLay->addWidget(btnO0_);
    hdrLay->addWidget(btnO2_);
    hdrLay->addWidget(btnDiff_);
    hdrLay->addWidget(funcCombo_, 1);
    hdrLay->addWidget(metaLbl_, 0);
    rootLay->addWidget(hdr);

    // Body stack: 0=empty message, 1=single 3-col table, 2=single 7-col dual table, 3=side-by-side diff
    stack_ = new QStackedWidget(container);

    emptyLbl_ = new QLabel("Run a trace to inspect disassembly.", stack_);
    emptyLbl_->setObjectName("MutedLabel");
    emptyLbl_->setAlignment(Qt::AlignCenter);
    emptyLbl_->setWordWrap(true);
    stack_->addWidget(emptyLbl_);

    singleFlatTable_ = makeAsmTable(stack_);
    singleFlatTable_->setColumnHidden(1, narrowFlat_);
    stack_->addWidget(singleFlatTable_);

    singleDualTable_ = makeDualAsmTable(stack_);
    stack_->addWidget(singleDualTable_);

    diffSplit_ = new QSplitter(Qt::Horizontal, stack_);
    auto* leftPane = new QWidget(diffSplit_);
    auto* leftLay = new QVBoxLayout(leftPane);
    leftLay->setContentsMargins(0, 0, 0, 0);
    leftLay->setSpacing(0);
    diffLeftHdr_ = new QLabel("-O0", leftPane);
    diffLeftHdr_->setObjectName("PanelHeaderBar");
    diffLeftHdr_->setContentsMargins(8, 4, 8, 4);
    diffLeftTable_ = makeAsmTable(leftPane);
    leftLay->addWidget(diffLeftHdr_);
    leftLay->addWidget(diffLeftTable_, 1);

    auto* rightPane = new QWidget(diffSplit_);
    auto* rightLay = new QVBoxLayout(rightPane);
    rightLay->setContentsMargins(0, 0, 0, 0);
    rightLay->setSpacing(0);
    diffRightHdr_ = new QLabel("-O2", rightPane);
    diffRightHdr_->setObjectName("PanelHeaderBar");
    diffRightHdr_->setContentsMargins(8, 4, 8, 4);
    diffRightTable_ = makeAsmTable(rightPane);
    rightLay->addWidget(diffRightHdr_);
    rightLay->addWidget(diffRightTable_, 1);

    stack_->addWidget(diffSplit_);
    rootLay->addWidget(stack_, 1);

    connect(btnO0_, &QPushButton::clicked, this, [this]() { setViewMode(ViewMode::Opt0); });
    connect(btnO2_, &QPushButton::clicked, this, [this]() { setViewMode(ViewMode::Opt2); });
    connect(btnDiff_, &QPushButton::clicked, this, [this]() { setViewMode(ViewMode::Diff); });

    connect(funcCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
        refreshTables();
    });

    connect(singleDualTable_, &QTableWidget::cellClicked, this, [this](int row, int col) {
        if (row < 0 || col == 3) return;
        const int baseCol = (col >= 4) ? 4 : 0;
        auto* lineItem = singleDualTable_->item(row, baseCol);
        if (!lineItem) return;
        const QString file = lineItem->data(Qt::UserRole).toString();
        const int ln = lineItem->data(Qt::UserRole + 1).toInt();
        if (!file.isEmpty() && ln > 0) {
            emit jumpToSourceRequested(file, ln);
        }
    });

    auto hookRowClick = [this](QTableWidget* tbl) {
        connect(tbl, &QTableWidget::cellClicked, this, [this, tbl](int row, int) {
            if (row < 0) return;
            auto* lineItem = tbl->item(row, 0);
            if (!lineItem) return;
            const QString file = lineItem->data(Qt::UserRole).toString();
            const int ln = lineItem->data(Qt::UserRole + 1).toInt();
            if (!file.isEmpty() && ln > 0) {
                emit jumpToSourceRequested(file, ln);
            }
        });
    };
    hookRowClick(singleFlatTable_);
    hookRowClick(diffLeftTable_);
    hookRowClick(diffRightTable_);
}

QTableWidget* AsmDock::activeSingleTable() const {
    return useDualColumns_ ? singleDualTable_ : singleFlatTable_;
}

void AsmDock::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    const int w = width();
    const bool wantNarrow = (w < kNarrowAsmWidthPx);
    const bool wantDual = (w >= kDualAsmMinWidthPx);

    if (wantDual != useDualColumns_) {
        useDualColumns_ = wantDual;
        narrowFlat_ = wantNarrow;
        singleFlatTable_->setColumnHidden(1, narrowFlat_);
        if (mode_ != ViewMode::Diff) {
            refreshTables();
        }
        return;
    }

    if (wantNarrow != narrowFlat_) {
        narrowFlat_ = wantNarrow;
        singleFlatTable_->setColumnHidden(1, narrowFlat_);
        if (mode_ != ViewMode::Diff && !useDualColumns_) {
            updateHighlights();
        }
    }
}

void AsmDock::applyTheme(const Theme& theme) {
    theme_ = theme;
    updateHighlights();
}

void AsmDock::setViewMode(ViewMode mode) {
    mode_ = mode;
    btnO0_->setChecked(mode == ViewMode::Opt0);
    btnO2_->setChecked(mode == ViewMode::Opt2);
    btnDiff_->setChecked(mode == ViewMode::Diff);

    if ((mode == ViewMode::Opt2 || mode == ViewMode::Diff) &&
        !asmO2_.available && !sourceHash_.isEmpty() && !waitingO2_) {
        waitingO2_ = true;
        emit o2AsmRequested(sourceHash_);
    }
    refreshTables();
}

void AsmDock::setTraceAsm(const QString& sourceHash, const AsmUnit& asmO0, const AsmUnit* cachedO2) {
    sourceHash_ = sourceHash;
    asmO0_ = asmO0;
    asmO2_ = cachedO2 ? *cachedO2 : AsmUnit{};
    waitingO2_ = false;

    funcCombo_->blockSignals(true);
    const QString prevFunc = funcCombo_->currentData().toString();
    funcCombo_->clear();
    funcCombo_->addItem("All Functions", "");
    for (const auto& fn : asmO0_.functions) {
        funcCombo_->addItem(QString::fromStdString(fn.name), QString::fromStdString(fn.name));
    }
    const int idx = funcCombo_->findData(prevFunc);
    funcCombo_->setCurrentIndex(idx >= 0 ? idx : 0);
    funcCombo_->blockSignals(false);

    if ((mode_ == ViewMode::Opt2 || mode_ == ViewMode::Diff) && !asmO2_.available && !sourceHash_.isEmpty()) {
        waitingO2_ = true;
        emit o2AsmRequested(sourceHash_);
    }
    updateArchHeaders(asmO0_.arch);
    refreshTables();
}

void AsmDock::updateArchHeaders(const std::string& arch) {
    const bool isArm64 = (arch == "arm64");
    const QString singleTitle = isArm64
        ? QStringLiteral("ARM64 Instruction")
        : QStringLiteral("x86-64 Instruction (Intel)");
    const QString dualLeftTitle = isArm64
        ? QStringLiteral("ARM64 Instruction (1–6)")
        : QStringLiteral("x86-64 Instruction (1–6)");
    const QString dualRightTitle = isArm64
        ? QStringLiteral("ARM64 Instruction (7–12)")
        : QStringLiteral("x86-64 Instruction (7–12)");

    for (auto* tbl : {singleFlatTable_, diffLeftTable_, diffRightTable_}) {
        if (tbl) tbl->setHorizontalHeaderLabels({"Line", "Addr", singleTitle});
    }
    if (singleDualTable_) {
        singleDualTable_->setHorizontalHeaderLabels({
            "Line", "Addr", dualLeftTitle,
            "",
            "Line", "Addr", dualRightTitle,
        });
    }
}

void AsmDock::setO2Asm(const QString& sourceHash, const AsmUnit& asmO2) {
    if (sourceHash != sourceHash_) return;
    waitingO2_ = false;
    asmO2_ = asmO2;
    refreshTables();
}

void AsmDock::renderStep(const TraceStep* step) {
    if (!step) {
        activeFile_.clear();
        activeLine_ = 0;
        activeRip_.clear();
    } else {
        activeFile_ = QString::fromStdString(step->file);
        activeLine_ = step->line;
        auto it = step->registers.find("rip");
        if (it == step->registers.end()) {
            it = step->registers.find("pc");
        }
        activeRip_ = (it != step->registers.end())
                         ? QString::fromStdString(AsmParser::normalizeAddrHex(it->second))
                         : QString();
    }
    updateHighlights();
}

void AsmDock::highlightEditorLine(const QString& absFile, int line) {
    editorFile_ = absFile;
    editorLine_ = line;
    updateHighlights();
}

void AsmDock::focusAddress(const QString& ripHex) {
    const QString norm = QString::fromStdString(AsmParser::normalizeAddrHex(ripHex.toStdString()));
    if (norm.isEmpty()) return;
    if (mode_ == ViewMode::Opt2) {
        setViewMode(ViewMode::Opt0);
    }
    if (mode_ == ViewMode::Diff) {
        for (int r = 0; r < diffLeftTable_->rowCount(); ++r) {
            auto* addrItem = diffLeftTable_->item(r, 1);
            if (addrItem && addrItem->data(Qt::UserRole).toString() == norm) {
                diffLeftTable_->selectRow(r);
                diffLeftTable_->scrollToItem(addrItem, QAbstractItemView::PositionAtCenter);
                return;
            }
        }
    } else if (useDualColumns_) {
        for (int r = 0; r < singleDualTable_->rowCount(); ++r) {
            for (int addrCol : {1, 5}) {
                auto* addrItem = singleDualTable_->item(r, addrCol);
                if (addrItem && addrItem->data(Qt::UserRole).toString() == norm) {
                    singleDualTable_->setCurrentCell(r, addrCol + 1);
                    singleDualTable_->scrollToItem(addrItem, QAbstractItemView::PositionAtCenter);
                    return;
                }
            }
        }
    } else {
        for (int r = 0; r < singleFlatTable_->rowCount(); ++r) {
            auto* addrItem = singleFlatTable_->item(r, 1);
            if (addrItem && addrItem->data(Qt::UserRole).toString() == norm) {
                singleFlatTable_->selectRow(r);
                singleFlatTable_->scrollToItem(addrItem, QAbstractItemView::PositionAtCenter);
                return;
            }
        }
    }
}

void AsmDock::populateDualColumnTable(
    QTableWidget* table,
    const AsmUnit& unit,
    const QString& funcFilter,
    bool isO0
) {
    table->setRowCount(0);
    if (!unit.available) return;

    struct FlatRow {
        bool isHeader = false;
        QString col0;
        QString col1;
        QString col2;
        QString file;
        int line = 0;
        QString addrNorm;
    };

    std::vector<FlatRow> flat;
    for (const auto& fn : unit.functions) {
        const QString qFn = QString::fromStdString(fn.name);
        if (!funcFilter.isEmpty() && qFn != funcFilter) continue;

        FlatRow hr;
        hr.isHeader = true;
        hr.col0 = QString("%1 insns").arg(fn.instructions.size());
        hr.col2 = QString("<%1>").arg(qFn);
        flat.push_back(std::move(hr));

        for (const auto& insn : fn.instructions) {
            FlatRow ir;
            ir.col0 = insn.line > 0 ? QString::number(insn.line) : QStringLiteral("·");
            ir.addrNorm = QString::fromStdString(insn.addrHex);
            ir.col1 = ir.addrNorm;
            ir.col2 = QString::fromStdString(insn.text);
            ir.file = QString::fromStdString(insn.file);
            ir.line = insn.line;
            flat.push_back(std::move(ir));
        }
    }

    QFont hdrFont = table->font();
    hdrFont.setBold(true);

    auto writeHalf = [&](int row, int colOffset, const FlatRow* entry) {
        if (!entry) {
            for (int c = 0; c < 3; ++c) {
                auto* empty = new QTableWidgetItem("");
                empty->setFlags(Qt::NoItemFlags);
                table->setItem(row, colOffset + c, empty);
            }
            return;
        }
        auto* c0 = new QTableWidgetItem(entry->col0);
        auto* c1 = new QTableWidgetItem(entry->col1);
        auto* c2 = new QTableWidgetItem(entry->col2);
        if (entry->isHeader) {
            c0->setFont(hdrFont);
            c2->setFont(hdrFont);
            c0->setData(Qt::UserRole + 2, true);
        } else {
            c0->setData(Qt::UserRole, entry->file);
            c0->setData(Qt::UserRole + 1, entry->line);
            c1->setData(Qt::UserRole, entry->addrNorm);
            c1->setData(Qt::UserRole + 3, isO0);
        }
        table->setItem(row, colOffset + 0, c0);
        table->setItem(row, colOffset + 1, c1);
        table->setItem(row, colOffset + 2, c2);
    };

    constexpr int kPerSide = 6;
    constexpr int kBlockSize = kPerSide * 2;
    const int total = static_cast<int>(flat.size());
    for (int base = 0; base < total; base += kBlockSize) {
        const int rowsInBlock = std::min(kPerSide, total - base);
        for (int i = 0; i < rowsInBlock; ++i) {
            const int r = table->rowCount();
            table->insertRow(r);
            writeHalf(r, 0, &flat[static_cast<size_t>(base + i)]);

            auto* div = new QTableWidgetItem("");
            div->setFlags(Qt::NoItemFlags);
            table->setItem(r, 3, div);

            const int rightIdx = base + kPerSide + i;
            writeHalf(r, 4, (rightIdx < total) ? &flat[static_cast<size_t>(rightIdx)] : nullptr);
        }
    }
}

void AsmDock::populateSingleTable(
    QTableWidget* table,
    const AsmUnit& unit,
    const QString& funcFilter,
    bool isO0
) {
    table->setRowCount(0);
    if (!unit.available) return;

    QFont hdrFont = table->font();
    hdrFont.setBold(true);

    for (const auto& fn : unit.functions) {
        const QString qFn = QString::fromStdString(fn.name);
        if (!funcFilter.isEmpty() && qFn != funcFilter) continue;

        // Function separator header row
        const int hRow = table->rowCount();
        table->insertRow(hRow);
        auto* h0 = new QTableWidgetItem(QString("%1 insns").arg(fn.instructions.size()));
        auto* h1 = new QTableWidgetItem("");
        auto* h2 = new QTableWidgetItem(QString("<%1>").arg(qFn));
        h0->setFont(hdrFont);
        h2->setFont(hdrFont);
        h0->setData(Qt::UserRole + 2, true); // isFuncHeader
        table->setItem(hRow, 0, h0);
        table->setItem(hRow, 1, h1);
        table->setItem(hRow, 2, h2);

        for (const auto& insn : fn.instructions) {
            const int r = table->rowCount();
            table->insertRow(r);
            const QString lineStr = insn.line > 0 ? QString::number(insn.line) : QStringLiteral("·");
            const QString addrNorm = QString::fromStdString(insn.addrHex);
            const QString verbatim = QString::fromStdString(insn.text);
            const bool useCompact = (table == singleFlatTable_ && narrowFlat_);
            const QString rowTip = QString("%1   %2   %3").arg(lineStr, addrNorm, verbatim);

            auto* cLine = new QTableWidgetItem(lineStr);
            cLine->setData(Qt::UserRole, QString::fromStdString(insn.file));
            cLine->setData(Qt::UserRole + 1, insn.line);
            cLine->setData(Qt::UserRole + 4, lineStr);
            cLine->setToolTip(rowTip);

            auto* cAddr = new QTableWidgetItem(addrNorm);
            cAddr->setData(Qt::UserRole, addrNorm);
            cAddr->setData(Qt::UserRole + 3, isO0);
            cAddr->setToolTip(rowTip);

            auto* cText = new QTableWidgetItem(useCompact ? compactIntelAsm(verbatim) : verbatim);
            cText->setData(Qt::UserRole, verbatim);
            cText->setToolTip(rowTip);

            table->setItem(r, 0, cLine);
            table->setItem(r, 1, cAddr);
            table->setItem(r, 2, cText);
        }
    }
}

void AsmDock::refreshTables() {
    const QString fnFilter = funcCombo_->currentData().toString();

    if (mode_ == ViewMode::Opt0) {
        if (!asmO0_.available) {
            emptyLbl_->setText(asmO0_.error.empty()
                                   ? QStringLiteral("No -O0 user disassembly available.")
                                   : QString::fromStdString(asmO0_.error));
            stack_->setCurrentIndex(0);
            metaLbl_->clear();
            return;
        }
        if (useDualColumns_) {
            populateDualColumnTable(singleDualTable_, asmO0_, fnFilter, true);
            stack_->setCurrentIndex(2);
        } else {
            populateSingleTable(singleFlatTable_, asmO0_, fnFilter, true);
            stack_->setCurrentIndex(1);
        }
        metaLbl_->setText(QString("%1 fn").arg(asmO0_.functions.size()));
    } else if (mode_ == ViewMode::Opt2) {
        if (waitingO2_) {
            emptyLbl_->setText("Compiling with -O2 -g and disassembling…");
            stack_->setCurrentIndex(0);
            metaLbl_->setText("compiling…");
            return;
        }
        if (!asmO2_.available) {
            emptyLbl_->setText(asmO2_.error.empty()
                                   ? QStringLiteral("No -O2 disassembly available.")
                                   : QString::fromStdString(asmO2_.error));
            stack_->setCurrentIndex(0);
            metaLbl_->setText("N/A");
            return;
        }
        if (useDualColumns_) {
            populateDualColumnTable(singleDualTable_, asmO2_, fnFilter, false);
            stack_->setCurrentIndex(2);
        } else {
            populateSingleTable(singleFlatTable_, asmO2_, fnFilter, false);
            stack_->setCurrentIndex(1);
        }
        metaLbl_->setText(QString("%1 fn").arg(asmO2_.functions.size()));
    } else {
        populateSingleTable(diffLeftTable_, asmO0_, fnFilter, true);
        if (asmO2_.available) {
            populateSingleTable(diffRightTable_, asmO2_, fnFilter, false);
        } else {
            diffRightTable_->setRowCount(0);
        }
        int o0Count = 0;
        int o2Count = 0;
        for (const auto& f : asmO0_.functions) {
            if (fnFilter.isEmpty() || QString::fromStdString(f.name) == fnFilter) {
                o0Count += static_cast<int>(f.instructions.size());
            }
        }
        for (const auto& f : asmO2_.functions) {
            if (fnFilter.isEmpty() || QString::fromStdString(f.name) == fnFilter) {
                o2Count += static_cast<int>(f.instructions.size());
            }
        }
        diffLeftHdr_->setText(QString("-O0 (%1 insns)").arg(o0Count));
        if (waitingO2_) {
            diffRightHdr_->setText("-O2 (compiling…)");
        } else if (!asmO2_.available) {
            diffRightHdr_->setText("-O2 (unavailable)");
        } else {
            diffRightHdr_->setText(QString("-O2 (%1 insns)").arg(o2Count));
        }
        stack_->setCurrentIndex(3);
        metaLbl_->setText(QString("%1 vs %2").arg(o0Count).arg(asmO2_.available ? QString::number(o2Count) : QString("…")));
    }

    updateHighlights();
}

void AsmDock::updateHighlights() {
    const QColor fnBg = themeColor(theme_, "bg2", QColor("#182235"));
    const QColor fnFg = themeColor(theme_, "accent", QColor("#38bdf8"));
    const QColor text0 = themeColor(theme_, "text0", QColor("#f1f5f9"));
    const QColor text2 = themeColor(theme_, "text2", QColor("#94a3b8"));
    const QColor ripBg = [&]() {
        QColor c = themeColor(theme_, "amber", QColor("#fbbf24"));
        c.setAlpha(65);
        return c;
    }();
    const QColor stepLineBg = [&]() {
        QColor c = themeColor(theme_, "accent", QColor("#38bdf8"));
        c.setAlpha(38);
        return c;
    }();
    const QColor edLineBg = [&]() {
        QColor c = themeColor(theme_, "purple", QColor("#c084fc"));
        c.setAlpha(28);
        return c;
    }();

    const QColor divBg = themeColor(theme_, "border", QColor("#27354d"));

    auto paintSlice = [&](QTableWidget* tbl, int r, int colOffset, int& ripRow, int& lineRow) {
        auto* c0 = tbl->item(r, colOffset + 0);
        auto* c1 = tbl->item(r, colOffset + 1);
        auto* c2 = tbl->item(r, colOffset + 2);
        if (!c0 || !c1 || !c2) return;
        if (c0->text().isEmpty() && c1->text().isEmpty() && c2->text().isEmpty()) return;

        if (c0->data(Qt::UserRole + 2).toBool()) {
            for (auto* item : {c0, c1, c2}) {
                item->setBackground(fnBg);
                item->setForeground(fnFg);
            }
            return;
        }

        const QString file = c0->data(Qt::UserRole).toString();
        const int ln = c0->data(Qt::UserRole + 1).toInt();
        const QString baseLineStr = c0->data(Qt::UserRole + 4).toString();
        const QString addr = c1->data(Qt::UserRole).toString();
        const bool isO0Row = c1->data(Qt::UserRole + 3).toBool();

        const bool hideAddrCol = (tbl == singleFlatTable_ && narrowFlat_);
        const QString verbatim = c2->data(Qt::UserRole).toString();
        if (!verbatim.isEmpty()) {
            c2->setText(hideAddrCol ? compactIntelAsm(verbatim) : verbatim);
        }

        const bool isRip = isO0Row && !activeRip_.isEmpty() && addr == activeRip_;
        const bool isActiveLn = activeLine_ > 0 && ln == activeLine_ && sameFile(file.toStdString(), activeFile_);
        const bool isEdLn = editorLine_ > 0 && ln == editorLine_ && sameFile(file.toStdString(), editorFile_);

        QColor rowBg(Qt::transparent);
        const QString dispLine = baseLineStr.isEmpty() ? c0->text() : baseLineStr;
        if (isRip) {
            rowBg = ripBg;
            if (hideAddrCol) {
                c0->setText("▶ " + dispLine);
                c1->setText(addr);
            } else {
                c0->setText(dispLine);
                c1->setText("▶ " + addr);
            }
            if (ripRow < 0) ripRow = r;
        } else {
            c0->setText(dispLine);
            c1->setText(addr);
            if (isActiveLn) {
                rowBg = stepLineBg;
                if (lineRow < 0) lineRow = r;
            } else if (isEdLn) {
                rowBg = edLineBg;
                if (lineRow < 0) lineRow = r;
            }
        }

        const QColor ripFg = themeColor(theme_, "amber", QColor("#fbbf24"));
        c0->setForeground((isRip && hideAddrCol) ? ripFg : text2);
        c1->setForeground(isRip ? ripFg : text2);
        c2->setForeground(text0);
        for (auto* item : {c0, c1, c2}) {
            item->setBackground(rowBg);
        }
    };

    auto paintTable = [&](QTableWidget* tbl, bool scrollToRip, bool dualCol) {
        int ripRow = -1;
        int lineRow = -1;
        for (int r = 0; r < tbl->rowCount(); ++r) {
            paintSlice(tbl, r, 0, ripRow, lineRow);
            if (dualCol) {
                if (auto* div = tbl->item(r, 3)) {
                    div->setBackground(divBg);
                }
                paintSlice(tbl, r, 4, ripRow, lineRow);
            }
        }

        const int target = (scrollToRip && ripRow >= 0) ? ripRow : lineRow;
        if (target >= 0) {
            tbl->scrollToItem(tbl->item(target, 0), QAbstractItemView::PositionAtCenter);
        }
    };

    if (mode_ == ViewMode::Diff) {
        paintTable(diffLeftTable_, true, false);
        paintTable(diffRightTable_, false, false);
    } else if (mode_ == ViewMode::Opt0 || mode_ == ViewMode::Opt2) {
        paintTable(activeSingleTable(), mode_ == ViewMode::Opt0, useDualColumns_);
    }
}

} // namespace cviz
