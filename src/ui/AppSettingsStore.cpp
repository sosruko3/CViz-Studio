#include "ui/AppSettingsStore.hpp"

#include <QSettings>

namespace cviz {

AppSettings AppSettingsStore::load() {
    AppSettings s;
    QSettings qs("cviz-studio", "cviz-studio");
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
    s.playbackSpeed = qs.value("app/playbackSpeed", 1.0).toDouble();
    s.showCostPills = qs.value("app/showCostPills", true).toBool();
    s.showVarAddresses = qs.value("app/showVarAddresses", false).toBool();
    return s;
}

void AppSettingsStore::save(const AppSettings& s) {
    QSettings qs("cviz-studio", "cviz-studio");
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
    qs.setValue("app/showCostPills", s.showCostPills);
    qs.setValue("app/showVarAddresses", s.showVarAddresses);
}

WingLayoutState AppSettingsStore::loadWingState() {
    WingLayoutState w;
    QSettings qs("cviz-studio", "cviz-studio");
    w.openLeft = qs.value("wings4/openLeft", false).toBool();
    w.openRight = qs.value("wings4/openRight", true).toBool();
    w.openLowerLeft = qs.value("wings4/openLowerLeft", false).toBool();
    w.leftTab = qBound(0, qs.value("wings4/leftTab", 0).toInt(), 1);
    w.lowerLeftTab = qBound(0, qs.value("wings4/lowerLeftTab", 0).toInt(), 1);
    w.widthLeft = qBound(240, qs.value("wings4/widthLeft", 320).toInt(), 960);
    w.heightLeft = qBound(160, qs.value("wings4/heightLeft", 380).toInt(), 2400);
    w.heightLowerLeft = qBound(160, qs.value("wings4/heightLowerLeft", 300).toInt(), 2400);
    w.widthRight = qBound(320, qs.value("wings4/widthRight", 435).toInt(), 960);
    w.heightRight = qBound(220, qs.value("wings4/heightRight", 640).toInt(), 2400);
    return w;
}

void AppSettingsStore::saveWingState(const WingLayoutState& w) {
    QSettings qs("cviz-studio", "cviz-studio");
    qs.setValue("wings4/openLeft", w.openLeft);
    qs.setValue("wings4/openRight", w.openRight);
    qs.setValue("wings4/openLowerLeft", w.openLowerLeft);
    qs.setValue("wings4/leftTab", w.leftTab);
    qs.setValue("wings4/lowerLeftTab", w.lowerLeftTab);
    qs.setValue("wings4/widthLeft", w.widthLeft);
    qs.setValue("wings4/heightLeft", w.heightLeft);
    qs.setValue("wings4/heightLowerLeft", w.heightLowerLeft);
    qs.setValue("wings4/widthRight", w.widthRight);
    qs.setValue("wings4/heightRight", w.heightRight);
}

InlineLensSettings AppSettingsStore::loadLensSettings() {
    InlineLensSettings l;
    QSettings qs("cviz-studio", "cviz-studio");
    l.showInlineLeaksHeat = qs.value("ui/showInlineLeaksHeat", true).toBool();
    l.showAsmLineHover = qs.value("ui/showAsmLineHover", false).toBool();
    return l;
}

void AppSettingsStore::saveLensSettings(const InlineLensSettings& l) {
    QSettings qs("cviz-studio", "cviz-studio");
    qs.setValue("ui/showInlineLeaksHeat", l.showInlineLeaksHeat);
    qs.setValue("ui/showAsmLineHover", l.showAsmLineHover);
}

WorldVisualSettings AppSettingsStore::loadWorldVisualSettings() {
    WorldVisualSettings v;
    QSettings qs("cviz-studio", "cviz-studio");
    v.islandOpacityPercent = qBound(0, qs.value("ui/islandOpacityPercent", 30).toInt(), 100);
    v.showMinimap = qs.value("ui/showMinimap", true).toBool();
    return v;
}

void AppSettingsStore::saveWorldVisualSettings(const WorldVisualSettings& v) {
    QSettings qs("cviz-studio", "cviz-studio");
    qs.setValue("ui/islandOpacityPercent", qBound(0, v.islandOpacityPercent, 100));
    qs.setValue("ui/showMinimap", v.showMinimap);
}

} // namespace cviz
