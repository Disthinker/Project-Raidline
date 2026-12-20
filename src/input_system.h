#pragma once

#include <SDL3/SDL.h>

#include <optional>
#include <cstdint>
#include <vector>
#include <unordered_set>

enum class GameAction
{
    // 游戏世界输入。
    MoveUp,
    MoveDown,
    MoveLeft,
    MoveRight,
    Fire,
    Reload,
    CycleFireMode,
    Heal,
    SelectWeapon1,
    SelectWeapon2,
    SelectWeapon3,
    Sprint,
    Interact,

    // 背包开关。
    ToggleInventory,
    ToggleTacticalMap,
    WeaponLight,
    QuickMelee,
    SelectThrowable,

    // 背包 UI 输入。
    InventoryCancel,

    // 主菜单、基地和 Raid 结果页的主操作确认。
    ScreenConfirm
};

enum class RaidReloadGestureKind { Automatic, OpenWheel, Selected, UpgradeEmergency };
struct RaidReloadGestureEvent {
    RaidReloadGestureKind kind{};
    double timeSeconds{};
    std::uint64_t gestureId{};
    double doubleTapSeconds{};
};
// Pure timing state. All time comes from the caller's monotonic input clock.
// No profile, inventory or simulation time is consulted here.
class RaidReloadGesture {
public:
    [[nodiscard]] std::vector<RaidReloadGestureEvent> press(double now, bool actionActive);
    [[nodiscard]] std::vector<RaidReloadGestureEvent> release(double now);
    [[nodiscard]] std::vector<RaidReloadGestureEvent> advance(double now);
    void cancel(bool physicallyHeld = false) noexcept;
private:
    bool held_{}, consumed_{}, wheel_{}, pending_{}, hasFirstRelease_{};
    double pressedAt_{}, firstReleaseAt_{}, lastEventTime_{};
    std::uint64_t sequence_{}, gestureId_{};
    double time(double now) noexcept;
};
struct ReloadKeyTransition {
    bool pressed{};
    double timeSeconds{};
};

class InputSystem
{
public:
    void handleEvent(
        const SDL_Event &event);

    // A modal owns the gesture, even if the original press preceded it.
    void releaseForUi(const SDL_Event &event);

    [[nodiscard]]
    bool isActionPressed(
        GameAction action) const;

    [[nodiscard]]
    bool wasActionJustPressed(
        GameAction action) const;

    [[nodiscard]] bool wasActionJustReleased(
        GameAction action) const;

    // 背包鼠标快捷操作需要在 SDL 事件到达时记录 Ctrl 快照。
    // 左右 Ctrl 任意一个仍按下时都返回 true。
    [[nodiscard]]
    bool isControlPressed() const noexcept;

    [[nodiscard]] bool supplyKeyHeld() const noexcept {
        return pressedScancodes_.contains(SDL_SCANCODE_F);
    }
    [[nodiscard]] bool supplyKeyEdge() const noexcept { return supplyKeyEdge_; }

    [[nodiscard]]
    bool isShiftPressed() const noexcept;

    [[nodiscard]] bool heavyMeleeJustPressed() const noexcept { return heavyMeleeJustPressed_; }
    [[nodiscard]] bool heavyMeleeHeld() const noexcept { return heavyMeleeHeld_; }

    [[nodiscard]]
    bool isPrimaryPointerPressed() const noexcept;
    [[nodiscard]] bool isPrimaryPointerPhysicallyPressed() const noexcept {
        return primaryPointerPhysicallyPressed_;
    }

    [[nodiscard]]
    bool wasPrimaryPointerJustPressed() const noexcept;

    [[nodiscard]]
    bool isSecondaryPointerPressed() const noexcept;
    [[nodiscard]] bool wasSecondaryPointerJustPressed() const noexcept { return secondaryPointerJustPressed_; }

    // A UI layer calls this after consuming a left click. If the physical
    // button is still held, gameplay remains suppressed until its matching up.
    void suppressPrimaryPointerUntilRelease() noexcept;

    void endFrame();

    [[nodiscard]] const std::vector<ReloadKeyTransition> &reloadTransitions() const noexcept {
        return reloadTransitions_;
    }

private:
    void applyEvent(const SDL_Event &event, bool uiRelease);

    std::unordered_set<GameAction>
        pressedActions_;

    std::unordered_set<GameAction>
        justPressedActions_;

    std::unordered_set<GameAction>
        justReleasedActions_;

    // 保留原始按键状态，使未映射为 GameAction 的修饰键仍可查询。
    std::unordered_set<SDL_Scancode>
        pressedScancodes_;

    bool primaryPointerPhysicallyPressed_{};
    bool primaryPointerPressed_{};
    bool primaryPointerJustPressed_{};
    bool primaryPointerSuppressedUntilRelease_{};
    bool secondaryPointerPressed_{};
    bool secondaryPointerJustPressed_{};
    bool supplyKeyEdge_{};
    bool heavyMeleeJustPressed_{};
    bool heavyMeleeHeld_{};
    std::vector<ReloadKeyTransition> reloadTransitions_;

    [[nodiscard]]
    std::optional<GameAction>
    mapScancodeToAction(
        SDL_Scancode scancode) const;
};
