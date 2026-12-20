#pragma once

#include "profile_container_presentation.h"
#include "ui_item_context_presentation.h"
#include "weapon_component_domain.h"
#include "tactical_device_domain.h"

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
    std::vector<WeaponLightBinding> powerDevices;
    std::optional<WeaponUseDefinition> current;
    bool carriedOnly{};
};
[[nodiscard]] UiWeaponComponentsProjection projectUiWeaponComponents(
    const ProfileState &, const ContentRegistry &, AssetInstanceId,
    WeaponComponentSlot, UiLanguage, bool carriedOnly = false);
[[nodiscard]] std::string uiComponentStashDestination(
    const ProfileState &, const ContentRegistry &, GridPosition);
inline constexpr std::size_t kUiComponentPageSize = 6;
[[nodiscard]] std::size_t uiComponentPageCount(std::size_t) noexcept;

enum class UiComponentControl {
    Weapon, Choice, Slot, WeaponPrevious, WeaponNext,
    ChoicePrevious, ChoiceNext, Confirm, Back, WeaponSelector, MoreAttributes
};
struct UiComponentHit {
    UiComponentControl control{};
    std::size_t index{};
    AssetInstanceId id{};
    std::optional<WeaponComponentCommand> command;
    bool operator==(const UiComponentHit &) const = default;
};
enum class UiComponentEventKind { Down, Up, Move, Wheel };
inline constexpr SDL_FRect kUiComponentDiagram{34, 108, 850, 362};
inline constexpr SDL_FRect kUiComponentPicture{244, 204, 451, 181};
inline constexpr SDL_FRect kUiComponentChoices{34, 493, 850, 157};
inline constexpr SDL_FRect kUiComponentWeaponList{230, 75, 260, 352};
inline constexpr SDL_FRect kUiComponentAttributes{930, 174, 300, 194};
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
[[nodiscard]] std::string_view uiModificationSlotLabel(WeaponComponentSlot, UiLanguage);
