#pragma once

#include "profile_container_presentation.h"
#include "ui_item_context_presentation.h"
#include "weapon_component_domain.h"

// Rows identify actual asset instances. The UI maps a selected mounted instance
// to the existing remove command only when building an explicit action.
struct UiWeaponComponentRow {
    AssetInstanceId id{};
    ItemDefinitionId definitionId;
    std::string name;
    std::string source;
};
inline constexpr std::size_t kUiComponentSlotCount =
    static_cast<std::size_t>(WeaponComponentSlot::Count);
struct UiWeaponComponentsProjection {
    std::vector<UiWeaponComponentRow> weapons, choices;
    std::array<AssetInstanceId, kUiComponentSlotCount> installed{};
    std::array<bool,kUiComponentSlotCount> supported{};
    std::array<std::optional<SDL_FPoint>, kUiComponentSlotCount> mounts{};
    std::array<SDL_FRect, kUiComponentSlotCount> slotBoxes{};
    std::optional<WeaponUseDefinition> current;
};
[[nodiscard]] UiWeaponComponentsProjection projectUiWeaponComponents(
    const ProfileState &, const ContentRegistry &, AssetInstanceId,
    WeaponComponentSlot, UiLanguage);
[[nodiscard]] std::string uiComponentStashDestination(
    const ProfileState &, const ContentRegistry &, GridPosition);
inline constexpr std::size_t kUiComponentPageSize = 6;
[[nodiscard]] std::size_t uiComponentPageCount(std::size_t) noexcept;

enum class UiComponentControl {
    Weapon, Choice, Slot, WeaponPrevious, WeaponNext,
    ChoicePrevious, ChoiceNext, Confirm, Back, WeaponSelector
};
struct UiComponentHit {
    UiComponentControl control{};
    std::size_t index{};
    AssetInstanceId id{};
    std::optional<WeaponComponentCommand> command;
    bool operator==(const UiComponentHit &) const = default;
};
enum class UiComponentEventKind { Down, Up, Move, Wheel };
inline constexpr SDL_FRect kUiComponentDiagram{92, 118, 814, 241};
inline constexpr SDL_FRect kUiComponentPicture{247, 178, 504, 119};
inline constexpr SDL_FRect kUiComponentChoices{92, 365, 814, 100};
inline constexpr SDL_FRect kUiComponentWeaponList{92, 118, 238, 351};
void layoutUiComponentSlots(UiWeaponComponentsProjection &);
[[nodiscard]] std::string_view uiComponentActionLabel(AssetInstanceId installed, AssetInstanceId choice) noexcept;
[[nodiscard]] SDL_FRect uiComponentWeaponRow(std::size_t) noexcept;
[[nodiscard]] SDL_FRect uiComponentChoiceRow(std::size_t) noexcept;
[[nodiscard]] SDL_FRect uiComponentSlot(std::size_t, const UiWeaponComponentsProjection&) noexcept;
[[nodiscard]] SDL_FRect uiComponentControl(UiComponentControl) noexcept;
[[nodiscard]] SDL_FRect uiComponentDetails() noexcept;
[[nodiscard]] std::optional<UiComponentHit> hitUiWeaponComponents(
    Vec2, const UiWeaponComponentsProjection &, std::size_t weaponPage,
    std::size_t choicePage, std::optional<WeaponComponentCommand>, bool pickerOpen,
    bool canSelectWeapon = false, bool weaponSelectorOpen = false);

[[nodiscard]] std::string_view uiWeaponSlotLabel(WeaponComponentSlot, UiLanguage);
