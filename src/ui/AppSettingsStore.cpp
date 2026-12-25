#include "ui/AppSettingsStore.hpp"

#include <algorithm>

namespace cviz {

QSettings AppSettingsStore::createSettings() {
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
    // Use human-editable INI format on Windows (avoids Registry) and macOS (avoids binary .plist).
    return QSettings(QSettings::IniFormat, QSettings::UserScope, "cviz-studio", "cviz-studio");
#else
    // Preserve native Linux QSettings path (~/.config/cviz-studio/cviz-studio.conf).
    return QSettings("cviz-studio", "cviz-studio");
#endif
}

AppSettings AppSettingsStore::load() {
    AppSettings s;
    QSettings qs = createSettings();
    s.themeId = qs.value("app/themeId", "studio_dark").toString().toStdString();
    s.layoutMode = static_cast<LayoutMode>(
        qs.value("app/layoutMode", static_cast<int>(LayoutMode::Auto)).toInt()
    );
    s.primaryField = qs.value("app/primaryField", "auto").toString().toStdString();
    s.showNulls = qs.value("app/showNulls", true).toBool();
    s.showLevels = qs.value("app/showLevels", true).toBool();
    s.showAddresses = qs.value("app/showAddresses", false).toBool();
    s.showPointerTags = qs.value("app/showPointerTags", true).toBool();
    s.showAllFields = qs.value("app/showAllFields", true).toBool();
    s.maxSteps = qs.value("app/maxSteps", 400).toInt();
    s.maxNodes = qs.value("app/maxNodes", 80).toInt();
    s.playbackSpeed = std::clamp(qs.value("app/playbackSpeed", 1.0).toDouble(), 1.0, 4.0);
    s.inputSensitivity = std::clamp(qs.value("app/inputSensitivity", 1.0).toDouble(), 0.5, 2.0);
    const int rawScrollMode = qs.value("app/scrollMode", 0).toInt();
    s.scrollMode = static_cast<CanvasScrollMode>(std::clamp(rawScrollMode, 0, 2));
    s.showCostPills = qs.value("app/showCostPills", true).toBool();
    s.showVarAddresses = qs.value("app/showVarAddresses", false).toBool();
    return s;
}

void AppSettingsStore::save(const AppSettings& s) {
    QSettings qs = createSettings();
    qs.setValue("app/themeId", QString::fromStdString(s.themeId));
    qs.setValue("app/layoutMode", static_cast<int>(s.layoutMode));
    qs.setValue("app/primaryField", QString::fromStdString(s.primaryField));
    qs.setValue("app/showNulls", s.showNulls);
    qs.setValue("app/showLevels", s.showLevels);
    qs.setValue("app/showAddresses", s.showAddresses);
    qs.setValue("app/showPointerTags", s.showPointerTags);
    qs.setValue("app/showAllFields", s.showAllFields);
    qs.setValue("app/maxSteps", s.maxSteps);
    qs.setValue("app/maxNodes", s.maxNodes);
    qs.setValue("app/playbackSpeed", s.playbackSpeed);
    qs.setValue("app/inputSensitivity", s.inputSensitivity);
    qs.setValue("app/scrollMode", static_cast<int>(s.scrollMode));
    qs.setValue("app/showCostPills", s.showCostPills);
    qs.setValue("app/showVarAddresses", s.showVarAddresses);
}

WingLayoutState AppSettingsStore::loadWingState() {
    WingLayoutState w = WingLayoutState::defaults();
    QSettings qs = createSettings();
    w.callStackTab = qBound(0, qs.value("wings6/callStackTab", w.callStackTab).toInt(), 1);
    w.asmTab = qBound(0, qs.value("wings6/asmTab", w.asmTab).toInt(), 1);

    for (int i = 0; i < kNumWings; ++i) {
        const QString prefix = QString("wings6/w%1/").arg(i);
        WingSlotState& slot = w.wings[static_cast<size_t>(i)];
        slot.open = qs.value(prefix + "open", slot.open).toBool();
        const int rawSide = qBound(0, qs.value(prefix + "side", static_cast<int>(slot.side)).toInt(), 3);
        slot.side = static_cast<WingSide>(rawSide);
        slot.order = qBound(0, qs.value(prefix + "order", slot.order).toInt(), kNumWings - 1);
        slot.width = qBound(200, qs.value(prefix + "width", slot.width).toInt(), 1200);
        slot.height = qBound(150, qs.value(prefix + "height", slot.height).toInt(), 2400);
        slot.autoExtendHeight = qs.value(prefix + "autoHeight", slot.autoExtendHeight).toBool();
    }
    return w;
}

void AppSettingsStore::saveWingState(const WingLayoutState& w) {
    QSettings qs = createSettings();
    qs.setValue("wings6/callStackTab", w.callStackTab);
    qs.setValue("wings6/asmTab", w.asmTab);
    for (int i = 0; i < kNumWings; ++i) {
        const QString prefix = QString("wings6/w%1/").arg(i);
        const WingSlotState& slot = w.wings[static_cast<size_t>(i)];
        qs.setValue(prefix + "open", slot.open);
        qs.setValue(prefix + "side", static_cast<int>(slot.side));
        qs.setValue(prefix + "order", slot.order);
        qs.setValue(prefix + "width", slot.width);
        qs.setValue(prefix + "height", slot.height);
        qs.setValue(prefix + "autoHeight", slot.autoExtendHeight);
    }
}

InlineLensSettings AppSettingsStore::loadLensSettings() {
    InlineLensSettings l;
    QSettings qs = createSettings();
    l.showInlineLeaksHeat = qs.value("ui/showInlineLeaksHeat", true).toBool();
    l.showAsmLineHover = qs.value("ui/showAsmLineHover", false).toBool();
    return l;
}

void AppSettingsStore::saveLensSettings(const InlineLensSettings& l) {
    QSettings qs = createSettings();
    qs.setValue("ui/showInlineLeaksHeat", l.showInlineLeaksHeat);
    qs.setValue("ui/showAsmLineHover", l.showAsmLineHover);
}

WorldVisualSettings AppSettingsStore::loadWorldVisualSettings() {
    WorldVisualSettings v;
    QSettings qs = createSettings();
    v.islandOpacityPercent = qBound(0, qs.value("ui/islandOpacityPercent", 30).toInt(), 100);
    v.showMinimap = qs.value("ui/showMinimap", true).toBool();
    return v;
}

void AppSettingsStore::saveWorldVisualSettings(const WorldVisualSettings& v) {
    QSettings qs = createSettings();
    qs.setValue("ui/islandOpacityPercent", qBound(0, v.islandOpacityPercent, 100));
    qs.setValue("ui/showMinimap", v.showMinimap);
}

QStringList AppSettingsStore::loadProjectTabOrder(const QString& projectName) {
    if (projectName.isEmpty()) return {};
    QSettings qs = createSettings();
    return qs.value(QStringLiteral("projectTabOrder/%1").arg(projectName)).toStringList();
}

void AppSettingsStore::saveProjectTabOrder(const QString& projectName, const QStringList& slotKeys) {
    if (projectName.isEmpty()) return;
    QSettings qs = createSettings();
    qs.setValue(QStringLiteral("projectTabOrder/%1").arg(projectName), slotKeys);
}

void AppSettingsStore::renameProjectTabOrder(const QString& oldProjectName, const QString& newProjectName) {
    if (oldProjectName.isEmpty() || newProjectName.isEmpty() || oldProjectName == newProjectName) return;
    QSettings qs = createSettings();
    const QString oldKey = QStringLiteral("projectTabOrder/%1").arg(oldProjectName);
    if (!qs.contains(oldKey)) return;
    const QStringList order = qs.value(oldKey).toStringList();
    qs.remove(oldKey);
    qs.setValue(QStringLiteral("projectTabOrder/%1").arg(newProjectName), order);
}

void AppSettingsStore::removeProjectTabOrder(const QString& projectName) {
    if (projectName.isEmpty()) return;
    QSettings qs = createSettings();
    qs.remove(QStringLiteral("projectTabOrder/%1").arg(projectName));
}

} // namespace cviz
