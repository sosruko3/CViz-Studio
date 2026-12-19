#include "ui/SettingsDialog.hpp"
#include "ui/IconFactory.hpp"
#include "ui/ShortcutManager.hpp"
#include "ui/ThemeColor.hpp"

#include <QAbstractItemView>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeySequence>
#include <QLabel>
#include <QPushButton>
#include <QTabWidget>
#include <QVBoxLayout>
#include <algorithm>

namespace cviz {

SettingsDialog::SettingsDialog(
    const AppSettings& current,
    LangStandard currentLangStd,
    int currentIslandOpacityPercent,
    const QVector<Theme>& themes,
    const QStringList& discoveredEdges,
    const QStringList& discoveredFields,
    const QStringList& discoveredArrays,
    QWidget* parent
)
    : QDialog(parent), settings_(current), langStd_(currentLangStd) {
    setWindowTitle("Visualization & Island Settings");
    resize(740, 640);

    auto* root = new QVBoxLayout(this);
    auto* tabs = new QTabWidget(this);
    root->addWidget(tabs, 1);

    // Tab 1: Island Structural & Global Visuals
    auto* tabGeneral = new QWidget(tabs);
    auto* genLay = new QVBoxLayout(tabGeneral);

    auto* grpIsland = new QGroupBox("Active Island Settings", tabGeneral);
    auto* form = new QFormLayout(grpIsland);

    langStdCombo_ = new QComboBox(grpIsland);
    langStdCombo_->addItem("Auto (by extension)", static_cast<int>(LangStandard::Auto));
    langStdCombo_->addItem("C11", static_cast<int>(LangStandard::C11));
    langStdCombo_->addItem("C17", static_cast<int>(LangStandard::C17));
    langStdCombo_->addItem("C++17", static_cast<int>(LangStandard::Cpp17));
    langStdCombo_->addItem("C++20", static_cast<int>(LangStandard::Cpp20));
    const int stdIdx = langStdCombo_->findData(static_cast<int>(langStd_));
    if (stdIdx >= 0) langStdCombo_->setCurrentIndex(stdIdx);

    layoutCombo_ = new QComboBox(grpIsland);
    layoutCombo_->addItem("Auto (Smart)", static_cast<int>(LayoutMode::Auto));
    layoutCombo_->addItem("Binary Tree", static_cast<int>(LayoutMode::Binary));
    layoutCombo_->addItem("N-ary Tree", static_cast<int>(LayoutMode::Nary));
    layoutCombo_->addItem("Heap Tree", static_cast<int>(LayoutMode::Heap));
    layoutCombo_->addItem("Graph / List", static_cast<int>(LayoutMode::Graph));
    layoutCombo_->addItem("Array (1D)", static_cast<int>(LayoutMode::Array));
    layoutCombo_->addItem("Stack", static_cast<int>(LayoutMode::Stack));
    layoutCombo_->addItem("Queue / Circular", static_cast<int>(LayoutMode::Queue));
    layoutCombo_->addItem("Hash Table", static_cast<int>(LayoutMode::HashTable));
    layoutCombo_->addItem("Grid 2D / Matrix", static_cast<int>(LayoutMode::Grid2D));
    layoutCombo_->addItem("Multi-Array (Index Links)", static_cast<int>(LayoutMode::MultiArray));
    const int lIdx = layoutCombo_->findData(static_cast<int>(settings_.layoutMode));
    if (lIdx >= 0) layoutCombo_->setCurrentIndex(lIdx);

    primaryFieldCombo_ = new QComboBox(grpIsland);
    primaryFieldCombo_->setEditable(true);
    primaryFieldCombo_->addItem("auto");
    for (const QString& f : discoveredFields) {
        if (f != "auto") primaryFieldCombo_->addItem(f);
    }
    primaryFieldCombo_->setCurrentText(QString::fromStdString(settings_.primaryField));

    hiddenEdgesEdit_ = new QLineEdit(grpIsland);
    hiddenEdgesEdit_->setPlaceholderText("Comma-separated edge names (e.g. parent, prev)");
    QStringList hList;
    for (const auto& h : settings_.hiddenEdges) hList.push_back(QString::fromStdString(h));
    hiddenEdgesEdit_->setText(hList.join(", "));

    form->addRow("Language Standard:", langStdCombo_);
    form->addRow("Layout Mode:", layoutCombo_);
    form->addRow("Primary Field:", primaryFieldCombo_);
    form->addRow("Hidden Edges:", hiddenEdgesEdit_);
    if (!discoveredEdges.isEmpty()) {
        auto* discLbl = new QLabel("Discovered edges: " + discoveredEdges.join(", "), grpIsland);
        discLbl->setObjectName("MutedLabel");
        discLbl->setWordWrap(true);
        form->addRow(discLbl);
    }
    genLay->addWidget(grpIsland);

    auto* grpGlobal = new QGroupBox("Global Visuals & Tracer Limits", tabGeneral);
    auto* gForm = new QFormLayout(grpGlobal);

    themeCombo_ = new QComboBox(grpGlobal);
    for (const auto& t : themes) {
        themeCombo_->addItem(t.name, t.id);
        if (t.id.toStdString() == settings_.themeId) {
            themeCombo_->setCurrentIndex(themeCombo_->count() - 1);
        }
    }
    gForm->addRow("Theme:", themeCombo_);

    auto* opRow = new QHBoxLayout();
    opacitySlider_ = new QSlider(Qt::Horizontal, grpGlobal);
    opacitySlider_->setRange(0, 100);
    opacitySlider_->setSingleStep(5);
    opacitySlider_->setPageStep(10);
    opacitySlider_->setValue(std::clamp(currentIslandOpacityPercent, 0, 100));
    opacityValueLbl_ = new QLabel(QString("%1%").arg(opacitySlider_->value()), grpGlobal);
    opacityValueLbl_->setObjectName("AccentLabel");
    opacityValueLbl_->setMinimumWidth(38);
    opRow->addWidget(opacitySlider_, 1);
    opRow->addWidget(opacityValueLbl_);
    gForm->addRow("Island Opacity:", opRow);
    connect(opacitySlider_, &QSlider::valueChanged, this, [this](int val) {
        opacityValueLbl_->setText(QString("%1%").arg(val));
        emit islandOpacityPreview(val);
    });

    scrollModeCombo_ = new QComboBox(grpGlobal);
    scrollModeCombo_->addItem("Auto (Mouse = Zoom, Trackpad = Pan)", static_cast<int>(CanvasScrollMode::Auto));
    scrollModeCombo_->addItem("Mouse (Scroll = Zoom, Drag = Pan)", static_cast<int>(CanvasScrollMode::MouseZoom));
    scrollModeCombo_->addItem("Trackpad (Scroll = Pan, Pinch / Ctrl+Scroll = Zoom)", static_cast<int>(CanvasScrollMode::TrackpadPan));
    if (const int smIdx = scrollModeCombo_->findData(static_cast<int>(settings_.scrollMode)); smIdx >= 0) {
        scrollModeCombo_->setCurrentIndex(smIdx);
    }
    gForm->addRow("Canvas Scroll Mode:", scrollModeCombo_);

    auto* sensRow = new QHBoxLayout();
    sensitivitySlider_ = new QSlider(Qt::Horizontal, grpGlobal);
    sensitivitySlider_->setRange(50, 200);
    sensitivitySlider_->setSingleStep(10);
    sensitivitySlider_->setPageStep(25);
    sensitivitySlider_->setValue(std::clamp(qRound(settings_.inputSensitivity * 100.0), 50, 200));
    sensitivityValueLbl_ = new QLabel(QString("%1%").arg(sensitivitySlider_->value()), grpGlobal);
    sensitivityValueLbl_->setObjectName("AccentLabel");
    sensitivityValueLbl_->setMinimumWidth(38);
    sensRow->addWidget(sensitivitySlider_, 1);
    sensRow->addWidget(sensitivityValueLbl_);
    gForm->addRow("Touchpad / Zoom Sensitivity:", sensRow);
    connect(sensitivitySlider_, &QSlider::valueChanged, this, [this](int val) {
        sensitivityValueLbl_->setText(QString("%1%").arg(val));
    });

    chkNulls_ = new QCheckBox("Show NULL pointer stubs", grpGlobal);
    chkNulls_->setChecked(settings_.showNulls);
    chkLevels_ = new QCheckBox("Show tree level guides", grpGlobal);
    chkLevels_->setChecked(settings_.showLevels);
    chkAddrs_ = new QCheckBox("Show memory addresses (0x...)", grpGlobal);
    chkAddrs_->setChecked(settings_.showAddresses);
    chkTags_ = new QCheckBox("Show floating pointer / index badges", grpGlobal);
    chkTags_->setChecked(settings_.showPointerTags);
    chkAllFields_ = new QCheckBox("Show all struct fields (card mode)", grpGlobal);
    chkAllFields_->setChecked(settings_.showAllFields);
    chkCostPills_ = new QCheckBox("Show Cost & Leaks pill on World Map islands", grpGlobal);
    chkCostPills_->setChecked(settings_.showCostPills);

    gForm->addRow(chkNulls_);
    gForm->addRow(chkLevels_);
    gForm->addRow(chkAddrs_);
    gForm->addRow(chkTags_);
    gForm->addRow(chkAllFields_);
    gForm->addRow(chkCostPills_);

    auto* limRow = new QHBoxLayout();
    maxStepsSpin_ = new QSpinBox(grpGlobal);
    maxStepsSpin_->setRange(10, 2000);
    maxStepsSpin_->setValue(settings_.maxSteps);
    maxNodesSpin_ = new QSpinBox(grpGlobal);
    maxNodesSpin_->setRange(5, 300);
    maxNodesSpin_->setValue(settings_.maxNodes);
    limRow->addWidget(new QLabel("Max Steps:", grpGlobal));
    limRow->addWidget(maxStepsSpin_);
    limRow->addSpacing(10);
    limRow->addWidget(new QLabel("Max Nodes:", grpGlobal));
    limRow->addWidget(maxNodesSpin_);
    limRow->addStretch(1);
    gForm->addRow(limRow);

    genLay->addWidget(grpGlobal);
    genLay->addStretch(1);
    tabs->addTab(tabGeneral, "General");

    // Tab 2: Node Color Rules
    auto* tabRules = new QWidget(tabs);
    auto* rLay = new QVBoxLayout(tabRules);
    rulesTable_ = new QTableWidget(0, 4, tabRules);
    rulesTable_->setHorizontalHeaderLabels({"Field", "Op", "Value", "Hex Color"});
    rulesTable_->verticalHeader()->setVisible(false);
    rulesTable_->horizontalHeader()->setStretchLastSection(true);
    for (const auto& r : settings_.colorRules) addRuleRow(r);

    QColor btnInk = palette().color(QPalette::ButtonText);
    for (const auto& t : themes) {
        if (t.id == QString::fromStdString(settings_.themeId)) {
            btnInk = themeColor(t, "text1", btnInk);
            break;
        }
    }

    auto* ruleBtns = new QHBoxLayout();
    auto* btnAddRule = new QPushButton("Add Rule", tabRules);
    btnAddRule->setIcon(makeUiIcon(UiIcon::Plus, btnInk, 13));
    btnAddRule->setIconSize(QSize(13, 13));
    auto* btnDelRule = new QPushButton("Remove Selected", tabRules);
    btnDelRule->setIcon(makeUiIcon(UiIcon::Trash, btnInk, 13));
    btnDelRule->setIconSize(QSize(13, 13));
    ruleBtns->addWidget(btnAddRule);
    ruleBtns->addWidget(btnDelRule);
    ruleBtns->addStretch(1);
    rLay->addWidget(rulesTable_, 1);
    rLay->addLayout(ruleBtns);
    tabs->addTab(tabRules, "Color Rules");

    connect(btnAddRule, &QPushButton::clicked, this, [this]() {
        addRuleRow({"", "==", "", "#ef4444"});
    });
    connect(btnDelRule, &QPushButton::clicked, this, [this]() {
        const int row = rulesTable_->currentRow();
        if (row >= 0) rulesTable_->removeRow(row);
    });

    // Tab 3: Index Links (Slot Map, Sparse Set, Union-Find)
    auto* tabLinks = new QWidget(tabs);
    auto* lLay = new QVBoxLayout(tabLinks);
    auto* lInfo = new QLabel(
        "Connect arrays by index (or add `// @cviz link src.field -> dst #color` directly in code).",
        tabLinks
    );
    lInfo->setObjectName("MutedLabel");
    lInfo->setWordWrap(true);
    lLay->addWidget(lInfo);

    if (!discoveredArrays.isEmpty()) {
        auto* arrLbl = new QLabel("Discovered arrays: " + discoveredArrays.join(", "), tabLinks);
        arrLbl->setObjectName("AccentLabel");
        arrLbl->setWordWrap(true);
        lLay->addWidget(arrLbl);
    }

    auto* presetRow = new QHBoxLayout();
    auto* btnPresetSlotMap = new QPushButton("Preset: Slot Map", tabLinks);
    auto* btnPresetSparse = new QPushButton("Preset: Sparse Set", tabLinks);
    auto* btnPresetUF = new QPushButton("Preset: Union-Find", tabLinks);
    presetRow->addWidget(btnPresetSlotMap);
    presetRow->addWidget(btnPresetSparse);
    presetRow->addWidget(btnPresetUF);
    presetRow->addStretch(1);
    lLay->addLayout(presetRow);

    linksTable_ = new QTableWidget(0, 4, tabLinks);
    linksTable_->setHorizontalHeaderLabels({"Source Array", "Field (optional)", "Target Array", "Color"});
    linksTable_->verticalHeader()->setVisible(false);
    linksTable_->horizontalHeader()->setStretchLastSection(true);
    for (const auto& lr : settings_.indexLinkRules) addIndexLinkRow(lr);
    lLay->addWidget(linksTable_, 1);

    auto* linkBtns = new QHBoxLayout();
    auto* btnAddLink = new QPushButton("Add Index Link", tabLinks);
    btnAddLink->setIcon(makeUiIcon(UiIcon::Plus, btnInk, 13));
    btnAddLink->setIconSize(QSize(13, 13));
    auto* btnDelLink = new QPushButton("Remove Selected", tabLinks);
    btnDelLink->setIcon(makeUiIcon(UiIcon::Trash, btnInk, 13));
    btnDelLink->setIconSize(QSize(13, 13));
    linkBtns->addWidget(btnAddLink);
    linkBtns->addWidget(btnDelLink);
    linkBtns->addStretch(1);
    lLay->addLayout(linkBtns);
    tabs->addTab(tabLinks, "Index Links");

    // Tab 4: Shortcuts Reference (read-only from ShortcutManager::allShortcuts)
    auto* tabShortcuts = new QWidget(tabs);
    auto* scLay = new QVBoxLayout(tabShortcuts);
    auto* scFilter = new QLineEdit(tabShortcuts);
    scFilter->setPlaceholderText("Filter shortcuts by action, key, or scope…");
    scFilter->setClearButtonEnabled(true);
    scLay->addWidget(scFilter);

    auto* scTable = new QTableWidget(0, 4, tabShortcuts);
    scTable->setHorizontalHeaderLabels({"Category", "Action", "Shortcut", "Scope"});
    scTable->verticalHeader()->setVisible(false);
    scTable->verticalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    scTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    scTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    scTable->setAlternatingRowColors(true);
    scTable->setWordWrap(true);
    scTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    scTable->horizontalHeader()->setStretchLastSection(false);

    const auto& specs = ShortcutManager::allShortcuts();
    scTable->setRowCount(specs.size());

    QFont kf("JetBrains Mono", 10, QFont::Bold);
    kf.setStyleHint(QFont::Monospace);
    const QFontMetrics baseFm(scTable->font());
    const QFontMetrics keyFm(kf);
    int maxColW[4] = {
        baseFm.horizontalAdvance("Category") + 22,
        baseFm.horizontalAdvance("Action") + 22,
        keyFm.horizontalAdvance("Shortcut") + 22,
        baseFm.horizontalAdvance("Scope") + 22,
    };

    for (int i = 0; i < specs.size(); ++i) {
        const auto& sp = specs[i];
        const QString dispKey = sp.isKeySequence
            ? QKeySequence(sp.keys).toString(QKeySequence::NativeText)
            : sp.keys;
        const QString tip = QString("%1\nShortcut: %2 (%3 • %4)")
                                .arg(sp.description, dispKey, sp.category, sp.scope);

        maxColW[0] = std::max(maxColW[0], baseFm.horizontalAdvance(sp.category) + 22);
        maxColW[1] = std::max(maxColW[1], baseFm.horizontalAdvance(sp.description) + 22);
        maxColW[2] = std::max(maxColW[2], keyFm.horizontalAdvance(dispKey) + 22);
        maxColW[3] = std::max(maxColW[3], baseFm.horizontalAdvance(sp.scope) + 22);

        auto* cItem = new QTableWidgetItem(sp.category);
        auto* aItem = new QTableWidgetItem(sp.description);
        auto* kItem = new QTableWidgetItem(dispKey);
        kItem->setFont(kf);
        auto* sItem = new QTableWidgetItem(sp.scope);

        for (auto* it : {cItem, aItem, kItem, sItem}) {
            it->setToolTip(tip);
        }

        scTable->setItem(i, 0, cItem);
        scTable->setItem(i, 1, aItem);
        scTable->setItem(i, 2, kItem);
        scTable->setItem(i, 3, sItem);
    }
    const int availW = 680;
    const int fixedColsW = maxColW[0] + maxColW[2] + maxColW[3];
    scTable->setColumnWidth(0, maxColW[0]);
    scTable->setColumnWidth(1, std::clamp(maxColW[1], 240, std::max(240, availW - fixedColsW)));
    scTable->setColumnWidth(2, maxColW[2]);
    scTable->setColumnWidth(3, maxColW[3]);
    scTable->resizeRowsToContents();
    scLay->addWidget(scTable, 1);
    tabs->addTab(tabShortcuts, "Shortcuts");

    connect(scFilter, &QLineEdit::textChanged, this, [scTable](const QString& q) {
        const QString needle = q.trimmed().toLower();
        for (int r = 0; r < scTable->rowCount(); ++r) {
            bool match = needle.isEmpty();
            if (!match) {
                for (int c = 0; c < 4; ++c) {
                    if (auto* it = scTable->item(r, c); it && it->text().toLower().contains(needle)) {
                        match = true;
                        break;
                    }
                }
            }
            scTable->setRowHidden(r, !match);
        }
    });

    connect(btnAddLink, &QPushButton::clicked, this, [this]() {
        addIndexLinkRow({"", "", "", "#38bdf8"});
    });
    connect(btnDelLink, &QPushButton::clicked, this, [this]() {
        const int row = linksTable_->currentRow();
        if (row >= 0) linksTable_->removeRow(row);
    });
    connect(btnPresetSlotMap, &QPushButton::clicked, this, [this]() {
        linksTable_->setRowCount(0);
        addIndexLinkRow({"slots", "index", "dense", "#38bdf8"});
        addIndexLinkRow({"erase", "", "slots", "#fbbf24"});
        const int idx = layoutCombo_->findData(static_cast<int>(LayoutMode::MultiArray));
        if (idx >= 0) layoutCombo_->setCurrentIndex(idx);
    });
    connect(btnPresetSparse, &QPushButton::clicked, this, [this]() {
        linksTable_->setRowCount(0);
        addIndexLinkRow({"sparse", "", "dense", "#38bdf8"});
        addIndexLinkRow({"dense", "", "sparse", "#34d399"});
        const int idx = layoutCombo_->findData(static_cast<int>(LayoutMode::MultiArray));
        if (idx >= 0) layoutCombo_->setCurrentIndex(idx);
    });
    connect(btnPresetUF, &QPushButton::clicked, this, [this]() {
        linksTable_->setRowCount(0);
        addIndexLinkRow({"parent", "", "parent", "#c084fc"});
        const int idx = layoutCombo_->findData(static_cast<int>(LayoutMode::MultiArray));
        if (idx >= 0) layoutCombo_->setCurrentIndex(idx);
    });

    auto* buttons = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel | QDialogButtonBox::RestoreDefaults,
        this
    );
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(buttons->button(QDialogButtonBox::RestoreDefaults), &QPushButton::clicked, this, [this]() {
        AppSettings def;
        langStdCombo_->setCurrentIndex(0);
        chkNulls_->setChecked(def.showNulls);
        chkLevels_->setChecked(def.showLevels);
        chkAddrs_->setChecked(def.showAddresses);
        chkTags_->setChecked(def.showPointerTags);
        chkAllFields_->setChecked(def.showAllFields);
        chkCostPills_->setChecked(def.showCostPills);
        hiddenEdgesEdit_->clear();
        primaryFieldCombo_->setCurrentText("auto");
        maxStepsSpin_->setValue(def.maxSteps);
        maxNodesSpin_->setValue(def.maxNodes);
        opacitySlider_->setValue(30);
        sensitivitySlider_->setValue(100);
        rulesTable_->setRowCount(0);
        for (const auto& r : def.colorRules) addRuleRow(r);
        linksTable_->setRowCount(0);
    });
    root->addWidget(buttons);
}

void SettingsDialog::addRuleRow(const ColorRule& rule) {
    const int row = rulesTable_->rowCount();
    rulesTable_->insertRow(row);
    rulesTable_->setItem(row, 0, new QTableWidgetItem(QString::fromStdString(rule.field)));

    auto* opCombo = new QComboBox(rulesTable_);
    opCombo->addItems({"==", "!=", ">", "<", ">=", "<=", "contains"});
    opCombo->setCurrentText(QString::fromStdString(rule.op));
    rulesTable_->setCellWidget(row, 1, opCombo);

    rulesTable_->setItem(row, 2, new QTableWidgetItem(QString::fromStdString(rule.value)));
    rulesTable_->setItem(row, 3, new QTableWidgetItem(QString::fromStdString(rule.colorHex)));
}

void SettingsDialog::addIndexLinkRow(const IndexLinkRule& rule) {
    const int row = linksTable_->rowCount();
    linksTable_->insertRow(row);
    linksTable_->setItem(row, 0, new QTableWidgetItem(QString::fromStdString(rule.sourceArray)));
    linksTable_->setItem(row, 1, new QTableWidgetItem(QString::fromStdString(rule.sourceField)));
    linksTable_->setItem(row, 2, new QTableWidgetItem(QString::fromStdString(rule.targetArray)));
    linksTable_->setItem(row, 3, new QTableWidgetItem(QString::fromStdString(rule.colorHex)));
}

AppSettings SettingsDialog::resultSettings() const {
    AppSettings out = settings_;
    out.themeId = themeCombo_->currentData().toString().toStdString();
    out.layoutMode = static_cast<LayoutMode>(layoutCombo_->currentData().toInt());
    out.primaryField = primaryFieldCombo_->currentText().trimmed().toStdString();
    if (out.primaryField.empty()) out.primaryField = "auto";
    out.showNulls = chkNulls_->isChecked();
    out.showLevels = chkLevels_->isChecked();
    out.showAddresses = chkAddrs_->isChecked();
    out.showPointerTags = chkTags_->isChecked();
    out.showAllFields = chkAllFields_->isChecked();
    out.showCostPills = chkCostPills_->isChecked();
    out.scrollMode = static_cast<CanvasScrollMode>(scrollModeCombo_->currentData().toInt());
    out.inputSensitivity = std::clamp(sensitivitySlider_->value() / 100.0, 0.5, 2.0);

    out.hiddenEdges.clear();
    for (const QString& p : hiddenEdgesEdit_->text().split(',', Qt::SkipEmptyParts)) {
        const QString trimmed = p.trimmed();
        if (!trimmed.isEmpty()) out.hiddenEdges.push_back(trimmed.toStdString());
    }

    out.colorRules.clear();
    for (int r = 0; r < rulesTable_->rowCount(); ++r) {
        const QString field = rulesTable_->item(r, 0) ? rulesTable_->item(r, 0)->text().trimmed() : "";
        auto* opCombo = qobject_cast<QComboBox*>(rulesTable_->cellWidget(r, 1));
        const QString op = opCombo ? opCombo->currentText() : "==";
        const QString val = rulesTable_->item(r, 2) ? rulesTable_->item(r, 2)->text().trimmed() : "";
        const QString col = rulesTable_->item(r, 3) ? rulesTable_->item(r, 3)->text().trimmed() : "";
        if (!field.isEmpty() && !col.isEmpty()) {
            out.colorRules.push_back({field.toStdString(), op.toStdString(), val.toStdString(), col.toStdString()});
        }
    }

    out.indexLinkRules.clear();
    for (int r = 0; r < linksTable_->rowCount(); ++r) {
        const QString src = linksTable_->item(r, 0) ? linksTable_->item(r, 0)->text().trimmed() : "";
        const QString fld = linksTable_->item(r, 1) ? linksTable_->item(r, 1)->text().trimmed() : "";
        const QString dst = linksTable_->item(r, 2) ? linksTable_->item(r, 2)->text().trimmed() : "";
        const QString col = linksTable_->item(r, 3) ? linksTable_->item(r, 3)->text().trimmed() : "#38bdf8";
        if (!src.isEmpty() && !dst.isEmpty()) {
            out.indexLinkRules.push_back({
                src.toStdString(),
                fld.toStdString(),
                dst.toStdString(),
                col.isEmpty() ? "#38bdf8" : col.toStdString(),
            });
        }
    }

    out.maxSteps = maxStepsSpin_->value();
    out.maxNodes = maxNodesSpin_->value();
    return out;
}

LangStandard SettingsDialog::resultLangStandard() const {
    return static_cast<LangStandard>(langStdCombo_->currentData().toInt());
}

int SettingsDialog::resultIslandOpacityPercent() const {
    return opacitySlider_ ? opacitySlider_->value() : 30;
}

} // namespace cviz
