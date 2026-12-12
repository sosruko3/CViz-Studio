#pragma once

#include "backend/ThemeManager.hpp"
#include "ui/AppSettingsStore.hpp"
#include "ui/DsIslandItem.hpp"
#include "ui/IslandActionStrip.hpp"
#include "ui/IslandMiniPlayer.hpp"
#include "ui/WingShellWidget.hpp"

#include <QGraphicsView>
#include <QMargins>
#include <QObject>
#include <QPushButton>
#include <QTimer>
#include <array>

namespace cviz {

class AsmDock;
class CodeEditorDock;
class InspectorDock;
class RegistersDock;
class StructXRayDock;

/**
 * Coordinates the 3 viewport-anchored satellite wings across 2 flanks:
 *   0 = Upper-Left (Inspector / Registers)
 *   1 = Right      (C / C++ Source)
 *   2 = Lower-Left (x86-64 ASM / Struct X-Ray) — stacks beneath 0 or slides up when 0 is closed
 * along with clickable vertical edge notch pills (‹ 1, 2 ›, ‹ 3) and fused IslandMiniPlayer.
 */
class WingOverlayManager final : public QObject {
    Q_OBJECT
public:
    explicit WingOverlayManager(QGraphicsView* view, QObject* parent = nullptr);

    void setupPanels(
        InspectorDock* inspector,
        RegistersDock* registers,
        CodeEditorDock* codeEditor,
        AsmDock* asmPanel,
        StructXRayDock* structXRay,
        QWidget* codeHeaderWidget = nullptr
    );

    void setWingState(const WingLayoutState& state);
    const WingLayoutState& wingState() const { return state_; }

    bool isWingOpen(int index) const;
    bool isAnyWingOpen() const;
    void setWingOpen(int index, bool open, bool requestAutoPan = true);
    void toggleWing(int index);
    void collapseAllWings();
    void openSubTab(int wingIndex, int tabIndex);

    void applyTheme(const Theme& theme);
    void reposition(DsIslandItem* activeIsland);
    void flushPendingSave();

    QMargins computeWingsMarginsPx() const;
    QRect computeOpenUnionRect(const QRect& cardRect) const;
    bool openFootprintFitsViewport(const DsIslandItem* activeIsland) const;

    IslandMiniPlayer* miniPlayer() const { return miniPlayer_; }
    IslandActionStrip* actionStrip() const { return actionStrip_; }
    WingShellWidget* wing(int index) const;

signals:
    void wingStateChanged(const cviz::WingLayoutState& state);
    void wingVisibilityAutoPanRequested(int wingIndex, bool opened);

private:
    QRect computeWingRect(int index, const QRect& cardRect, int vpH) const;
    void syncNotchStates();
    void releaseFocusIfOwned(QWidget* w);
    void scheduleSaveState();

    QGraphicsView* view_ = nullptr;
    WingLayoutState state_;
    QTimer saveDebounceTimer_;

    std::array<WingShellWidget*, 3> wings_{};
    std::array<QPushButton*, 3> notches_{};
    IslandMiniPlayer* miniPlayer_ = nullptr;
    IslandActionStrip* actionStrip_ = nullptr;
    bool stripFallbackActive_ = false;
};

} // namespace cviz
