#include "ui/RegistersDock.hpp"
#include "ui/ThemeColor.hpp"

#include <QFont>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QVBoxLayout>
#include <cstdint>
#include <vector>

namespace cviz {

namespace {

const std::vector<std::string>& x86RegisterOrder() {
    static const std::vector<std::string> kOrder = {
        "rip", "rsp", "rbp",
        "rax", "rbx", "rcx", "rdx",
        "rsi", "rdi",
        "r8", "r9", "r10", "r11", "r12", "r13", "r14", "r15",
        "eflags",
    };
    return kOrder;
}

const std::vector<std::string>& arm64RegisterOrder() {
    static const std::vector<std::string> kOrder = {
        "pc", "sp", "x29", "x30",
        "x0", "x1", "x2", "x3", "x4", "x5", "x6", "x7",
        "x8", "x9", "x10", "x11", "x12", "x13", "x14", "x15",
        "cpsr",
    };
    return kOrder;
}

bool isArm64Regs(const RegisterMap& regs) {
    return regs.find("pc") != regs.end() || regs.find("x29") != regs.end();
}

bool parseHex64(const std::string& hexStr, uint64_t& out) {
    if (hexStr.empty()) return false;
    try {
        size_t pos = 0;
        out = std::stoull(hexStr, &pos, 16);
        return pos > 0;
    } catch (...) {
        return false;
    }
}

QString decodeEflags(uint64_t f) {
    QStringList bits;
    if (f & (1ULL << 0)) bits << "CF";
    if (f & (1ULL << 2)) bits << "PF";
    if (f & (1ULL << 4)) bits << "AF";
    if (f & (1ULL << 6)) bits << "ZF";
    if (f & (1ULL << 7)) bits << "SF";
    if (f & (1ULL << 10)) bits << "DF";
    if (f & (1ULL << 11)) bits << "OF";
    return bits.isEmpty() ? QStringLiteral("flags: none") : bits.join(" ");
}

QString decodeCpsr(uint64_t f) {
    QStringList bits;
    if (f & (1ULL << 31)) bits << "N";
    if (f & (1ULL << 30)) bits << "Z";
    if (f & (1ULL << 29)) bits << "C";
    if (f & (1ULL << 28)) bits << "V";
    return bits.isEmpty() ? QStringLiteral("flags: none") : bits.join(" ");
}

QString noteForReg(const std::string& reg, uint64_t val, bool parsed, const std::string& abi) {
    if (reg == "rip" || reg == "pc") return QStringLiteral("Instruction Pointer (click → ASM)");
    if (reg == "rsp" || reg == "sp") return QStringLiteral("Stack Top");
    if (reg == "rbp" || reg == "x29") return QStringLiteral("Frame Base");
    if (reg == "x30") return QStringLiteral("Link Register (Return Addr)");
    if (abi == "win64") {
        // Win64 x64 passes integer/pointer args in RCX, RDX, R8, R9; RDI/RSI are callee-saved.
        if (reg == "rcx") return QStringLiteral("Arg 1 (Win64 ABI)");
        if (reg == "rdx") return QStringLiteral("Arg 2 (Win64 ABI)");
        if (reg == "r8") return QStringLiteral("Arg 3 (Win64 ABI)");
        if (reg == "r9") return QStringLiteral("Arg 4 (Win64 ABI)");
    } else {
        if (reg == "rdi") return QStringLiteral("Arg 1 (SysV ABI)");
        if (reg == "rsi") return QStringLiteral("Arg 2 (SysV ABI)");
        if (reg == "rdx") return QStringLiteral("Arg 3 (SysV ABI)");
        if (reg == "rcx") return QStringLiteral("Arg 4 (SysV ABI)");
    }
    if (reg == "rax") return QStringLiteral("Return / Accumulator");
    if (reg == "x0") return QStringLiteral("Arg 1 / Return (AAPCS64)");
    if (reg == "x1") return QStringLiteral("Arg 2 (AAPCS64)");
    if (reg == "x2") return QStringLiteral("Arg 3 (AAPCS64)");
    if (reg == "x3") return QStringLiteral("Arg 4 (AAPCS64)");
    if (reg == "x4") return QStringLiteral("Arg 5 (AAPCS64)");
    if (reg == "x5") return QStringLiteral("Arg 6 (AAPCS64)");
    if (reg == "x6") return QStringLiteral("Arg 7 (AAPCS64)");
    if (reg == "x7") return QStringLiteral("Arg 8 (AAPCS64)");
    if (reg == "eflags" && parsed) return decodeEflags(val);
    if (reg == "cpsr" && parsed) return decodeCpsr(val);
    return QString();
}

} // namespace

RegistersDock::RegistersDock(QWidget* parent)
    : QWidget(parent) {
    setObjectName("RegistersDock");
    setupUi();
}

void RegistersDock::setupUi() {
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

    btnHex_ = new QPushButton("Hex", hdr);
    btnSigned_ = new QPushButton("Signed", hdr);
    btnUnsigned_ = new QPushButton("Unsign", hdr);
    for (auto* b : {btnHex_, btnSigned_, btnUnsigned_}) {
        b->setObjectName("CompactModeBtn");
        b->setCheckable(true);
        b->setFixedHeight(22);
        b->setCursor(Qt::PointingHandCursor);
    }
    btnHex_->setChecked(true);
    btnUnsigned_->setToolTip("Display registers as unsigned decimal");

    metaLbl_ = new QLabel("", hdr);
    metaLbl_->setObjectName("AccentLabel");

    hdrLay->addWidget(btnHex_);
    hdrLay->addWidget(btnSigned_);
    hdrLay->addWidget(btnUnsigned_);
    hdrLay->addStretch(1);
    hdrLay->addWidget(metaLbl_);
    rootLay->addWidget(hdr);

    table_ = new QTableWidget(0, 3, container);
    table_->setHorizontalHeaderLabels({"Reg", "Value", "Role / Flags"});
    table_->verticalHeader()->setVisible(false);
    table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setStretchLastSection(true);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::SingleSelection);
    QFont mono("JetBrains Mono", 9);
    mono.setStyleHint(QFont::Monospace);
    table_->setFont(mono);
    rootLay->addWidget(table_, 1);

    connect(btnHex_, &QPushButton::clicked, this, [this]() { setFormat(DisplayFormat::Hex); });
    connect(btnSigned_, &QPushButton::clicked, this, [this]() { setFormat(DisplayFormat::Signed); });
    connect(btnUnsigned_, &QPushButton::clicked, this, [this]() { setFormat(DisplayFormat::Unsigned); });

    connect(table_, &QTableWidget::cellClicked, this, [this](int row, int) {
        if (row < 0) return;
        auto* nameItem = table_->item(row, 0);
        if (!nameItem) return;
        const QString rName = nameItem->text();
        if (rName != QStringLiteral("rip") && rName != QStringLiteral("pc")) return;
        const QString rawHex = nameItem->data(Qt::UserRole).toString();
        if (!rawHex.isEmpty()) emit ripActivated(rawHex);
    });
}

void RegistersDock::applyTheme(const Theme& theme) {
    theme_ = theme;
    refreshTable();
}

void RegistersDock::setTargetAbi(const std::string& abi) {
    if (targetAbi_ == abi) return;
    targetAbi_ = abi;
    if (!curRegs_.empty()) {
        refreshTable();
    }
}

void RegistersDock::setFormat(DisplayFormat fmt) {
    format_ = fmt;
    btnHex_->setChecked(fmt == DisplayFormat::Hex);
    btnSigned_->setChecked(fmt == DisplayFormat::Signed);
    btnUnsigned_->setChecked(fmt == DisplayFormat::Unsigned);
    refreshTable();
}

void RegistersDock::renderStep(const TraceStep* step, const TraceStep* prevStep) {
    if (!step) {
        curRegs_.clear();
        prevRegs_.clear();
        stepStatus_.clear();
    } else {
        curRegs_ = step->registers;
        prevRegs_ = prevStep ? prevStep->registers : RegisterMap{};
        if (step->event == "exit") {
            stepStatus_ = QStringLiteral("Program Exited");
        } else {
            stepStatus_ = QString("Step %1").arg(step->step);
        }
    }
    refreshTable();
}

void RegistersDock::refreshTable() {
    metaLbl_->setText(stepStatus_);
    table_->setRowCount(0);
    if (curRegs_.empty()) return;

    const QColor text0 = themeColor(theme_, "text0", QColor("#f1f5f9"));
    const QColor text2 = themeColor(theme_, "text2", QColor("#94a3b8"));
    const QColor accent = themeColor(theme_, "accent", QColor("#38bdf8"));
    QColor changedBg = themeColor(theme_, "amber", QColor("#fbbf24"));
    changedBg.setAlpha(45);

    std::string effectiveAbi = targetAbi_;
#ifdef _WIN32
    // Fallback to Win64 register roles when native Windows traces omit abi metadata.
    if (effectiveAbi.empty()) {
        effectiveAbi = "win64";
    }
#endif

    auto appendReg = [&](const std::string& rName, const std::string& rawHex) {
        uint64_t val = 0;
        const bool ok = parseHex64(rawHex, val);

        QString valText = QString::fromStdString(rawHex);
        if (ok) {
            if (format_ == DisplayFormat::Hex) {
                valText = QString("0x%1").arg(QString::number(val, 16));
            } else if (format_ == DisplayFormat::Signed) {
                valText = QString::number(static_cast<int64_t>(val));
            } else {
                valText = QString::number(val);
            }
        }

        const auto prevIt = prevRegs_.find(rName);
        const bool changed = (prevIt != prevRegs_.end() && prevIt->second != rawHex);

        const int row = table_->rowCount();
        table_->insertRow(row);
        auto* cReg = new QTableWidgetItem(QString::fromStdString(rName));
        cReg->setData(Qt::UserRole, QString::fromStdString(rawHex));
        auto* cVal = new QTableWidgetItem(valText);
        auto* cNote = new QTableWidgetItem(noteForReg(rName, val, ok, effectiveAbi));

        const bool isKeyReg = (rName == "rip" || rName == "rsp" || rName == "rbp" ||
                               rName == "pc" || rName == "sp" || rName == "x29" || rName == "x30");
        cReg->setForeground(isKeyReg ? accent : text0);
        cVal->setForeground(text0);
        cNote->setForeground(text2);

        if (changed) {
            for (auto* cell : {cReg, cVal, cNote}) {
                cell->setBackground(changedBg);
            }
        }

        table_->setItem(row, 0, cReg);
        table_->setItem(row, 1, cVal);
        table_->setItem(row, 2, cNote);
    };

    const auto& order = isArm64Regs(curRegs_) ? arm64RegisterOrder() : x86RegisterOrder();
    for (const auto& rName : order) {
        auto it = curRegs_.find(rName);
        if (it != curRegs_.end()) {
            appendReg(it->first, it->second);
        }
    }
}

} // namespace cviz
