#pragma once

#include "core/TraceModel.hpp"

#include <QSettings>
#include <QString>
#include <QStringList>
#include <array>

namespace cviz {

constexpr int kNumWings = 4;

enum class WingSide : int {
    Left = 0,
    Right = 1,
    Bottom = 2,
    Top = 3,
};

struct WingSlotState {
    bool open = false;
    WingSide side = WingSide::Bottom;
    int order = 0;
    int width = 320;
    int height = 250;
    bool autoExtendHeight = false;
};

struct WingLayoutState {
    std::array<WingSlotState, kNumWings> wings;
    int callStackTab = 0; // Wing 0 (1): 0 = Call Stack, 1 = Registers
    int asmTab = 0;       // Wing 3 (4): 0 = x86-64 ASM, 1 = Struct X-Ray

    static WingLayoutState defaults() {
        WingLayoutState s;
        s.wings[0] = WingSlotState{false, WingSide::Bottom, 0, 240, 250, false}; // 1: Call Stack / Registers
        s.wings[1] = WingSlotState{true, WingSide::Right, 0, 435, 640, true};    // 2: Code (auto-extends to bottom)
        s.wings[2] = WingSlotState{false, WingSide::Bottom, 1, 340, 250, false}; // 3: Console & Variables
        s.wings[3] = WingSlotState{false, WingSide::Bottom, 2, 350, 250, false}; // 4: x86-64 ASM / Struct X-Ray
        return s;
    }
};

struct InlineLensSettings {
    bool showInlineLeaksHeat = true;
    bool showAsmLineHover = false;
};

struct WorldVisualSettings {
    int islandOpacityPercent = 30;
    bool showMinimap = true;
};

class AppSettingsStore {
public:
    static QSettings createSettings();
    static AppSettings load();
    static void save(const AppSettings& settings);
    static WingLayoutState loadWingState();
    static void saveWingState(const WingLayoutState& state);
    static InlineLensSettings loadLensSettings();
    static void saveLensSettings(const InlineLensSettings& settings);
    static WorldVisualSettings loadWorldVisualSettings();
    static void saveWorldVisualSettings(const WorldVisualSettings& settings);
    static QStringList loadProjectTabOrder(const QString& projectName);
    static void saveProjectTabOrder(const QString& projectName, const QStringList& slotKeys);
    static void renameProjectTabOrder(const QString& oldProjectName, const QString& newProjectName);
    static void removeProjectTabOrder(const QString& projectName);
};

} // namespace cviz
