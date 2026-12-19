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
#include <vector>

namespace cviz {

class AsmDock;
class CallStackDock;
class CodeEditorDock;
class ConsoleVarsDock;
class RegistersDock;
class StructXRayDock;
class WingDropPreview;

/**
 * Coordinates the 4 runtime-movable, resizable floating satellite wings around the active island:
 *   0 (shortcut 1) = Call Stack / Registers   (default: Bottom[0])
 *   1 (shortcut 4) = C / C++ Source           (default: Right[0])
 *   2 (shortcut 2) = Console & Variables      (default: Bottom[1])
 *   3 (shortcut 3) = x86-64 ASM / Struct XRay (default: Bottom[2])
 * Any wing can be dragged by its header grip to Left, Right, Bottom, or Top of the Island,
 * with live drop-preview feedback, side-following collapsed notches, and 4-side Fit/Auto-Pan.
 */
class WingOverlayManager final : public QObject {
    Q_OBJECT
public:
    explicit WingOverlayManager(QGraphicsView* view, QObject* parent = nullptr);

    void setupPanels(
        CallStackDock* callStack,
        RegistersDock* registers,
        CodeEditorDock* codeEditor,
        ConsoleVarsDock* consoleVars,
        AsmDock* asmPanel,
        StructXRayDock* structXRay,
        QWidget* codeHeaderWidget = nullptr
    );

    void setWingState(const WingLayoutState& state);
    const WingLayoutState& wingState() const { return state_; }
    void resetLayout();

    bool isWingOpen(int index) const;
    bool isAnyWingOpen() const;
    bool isDraggingWing() const { return draggingWingIdx_ >= 0; }
    void setCreationPreviewMuted(bool muted);
    bool isCreationPreviewMuted() const { return creationPreviewMuted_; }
    void cancelActiveDrag();

    void setWingOpen(int index, bool open, bool requestAutoPan = true);
    void toggleWing(int index);
    void collapseAllWings();
    void openSubTab(int wingIndex, int tabIndex);
    void toggleSubTab(int wingIndex);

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
    struct DropTarget {
        WingSide side = WingSide::Bottom;
        int order = 0;
    };

    static std::array<QRect, kNumWings> computeAllWingRects(
        const WingLayoutState& st,
        const QRect& cardRect,
        int vpW,
        int vpH,
        bool clampToViewport,
        int ignoreIdx = -1
    );
    static WingSlotState adaptSlotForSide(WingSlotState slot, int wingIdx, WingSide newSide, int vpW, int vpH);
    static void normalizeSideOrders(WingLayoutState& st, int preferredIdx = -1);

    DropTarget computeDropTarget(int wingIdx, const QPoint& globalPos, const QRect& cardRect) const;
    WingLayoutState previewStateForDrop(int wingIdx, const DropTarget& target, int vpW, int vpH) const;

    void onHeaderDragStarted(int index);
    void onHeaderDragMoved(int index, const QPoint& globalPos);
    void onHeaderDragFinished(int index, const QPoint& globalPos);
    void onHeaderDragCancelled(int index);
    void onWingResizeStarted(int index);

    void syncNotchStates();
    void syncWingSides();
    void releaseFocusIfOwned(QWidget* w);
    void scheduleSaveState();

    QGraphicsView* view_ = nullptr;
    WingLayoutState state_;
    QTimer saveDebounceTimer_;

    std::array<WingShellWidget*, kNumWings> wings_{};
    std::array<QPushButton*, kNumWings> notches_{};
    WingDropPreview* dropPreview_ = nullptr;
    IslandMiniPlayer* miniPlayer_ = nullptr;
    IslandActionStrip* actionStrip_ = nullptr;
    DsIslandItem* lastActiveIsland_ = nullptr;

    std::vector<int> dragStartRowIndices_;
    std::vector<int> dragStartRowWidths_;
    int draggingWingIdx_ = -1;
    bool stripFallbackActive_ = false;
    bool creationPreviewMuted_ = false;
};

} // namespace cviz
