#pragma once

#include "core/TraceModel.hpp"

namespace cviz {

struct WingLayoutState {
    bool openLeft = false;
    bool openRight = true; // Fresh launch default: Code wing open
    bool openLowerLeft = false;
    int leftTab = 0;      // 0 = Inspector, 1 = Registers
    int lowerLeftTab = 0; // 0 = x86-64 ASM, 1 = Struct X-Ray
    int widthLeft = 320;
    int heightLeft = 380;
    int heightLowerLeft = 300;
    int widthRight = 435;
    int heightRight = 640;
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
    static AppSettings load();
    static void save(const AppSettings& settings);
    static WingLayoutState loadWingState();
    static void saveWingState(const WingLayoutState& state);
    static InlineLensSettings loadLensSettings();
    static void saveLensSettings(const InlineLensSettings& settings);
    static WorldVisualSettings loadWorldVisualSettings();
    static void saveWorldVisualSettings(const WorldVisualSettings& settings);
};

} // namespace cviz
