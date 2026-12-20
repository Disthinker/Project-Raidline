#include "ui_weapon_components_presentation.h"

#include <algorithm>
#include <fmt/format.h>
#include <cmath>

std::size_t uiComponentPageCount(std::size_t count) noexcept {
    return std::max(std::size_t{1}, (count + kUiComponentPageSize - 1) / kUiComponentPageSize);
}
std::string uiComponentStashDestination(const ProfileState &p, const ContentRegistry &c, GridPosition cell) {
    ProfileInventoryViewport view;
    view.size = profileContainerSize(p, c, ProfileContainerId::stash());
    view.isolatedPages = true;
    view.reveal(cell, {1, 1});
    return fmt::format("STASH PAGE {} ({}, {})", view.page() + 1,
                       cell.x - view.origin.x + 1, cell.y - view.origin.y + 1);
}
namespace {
std::string source(const ProfileState &p, const ContentRegistry &c, const AssetRecord &a) {
    if (const auto *s = std::get_if<StoredAssetLocation>(&a.location)) {
        if (s->container.kind == ProfileContainerKind::Stash) return uiComponentStashDestination(p, c, s->origin);
        return fmt::format("{} ({}, {})", s->container.kind == ProfileContainerKind::BaseIntake ? "BASE INTAKE" : "CARRIED CONTAINER", s->origin.x + 1, s->origin.y + 1);
    }
    if (const auto *e = std::get_if<EquippedAssetLocation>(&a.location)) {
        switch (e->slot) {
        case EquipmentSlotKind::PrimaryWeapon: return "PRIMARY WEAPON";
        case EquipmentSlotKind::SecondaryWeapon: return "SECONDARY WEAPON";
        case EquipmentSlotKind::Sidearm: return "SIDEARM";
        default: return "EQUIPPED";
        }
    }
    return "";
}
}
UiWeaponComponentsProjection projectUiWeaponComponents(const ProfileState &p, const ContentRegistry &c,
    AssetInstanceId weaponId, WeaponComponentSlot slot, UiLanguage language, bool carriedOnly) {
    UiWeaponComponentsProjection result;
    result.carriedOnly = carriedOnly;
    const auto accessible = [&](AssetInstanceId id) {
        return weaponComponentAccessible(p,id) && (!carriedOnly || assetIsCarried(p,id));
    };
    const auto *weapon = p.assets.find(weaponId);
    if (weapon && (!accessible(weaponId) || !c.item(weapon->definitionId).weaponUse)) weapon = nullptr;
    std::optional<UiWeaponComponentRow> mountedChoice;
    if (weapon) {
        result.current = effectiveWeaponUse(p, c, weaponId);
        for (const auto &definition : c.items())
            if (const auto mount = weaponComponentSlotFor(definition, weapon->definitionId))
                result.supported[static_cast<std::size_t>(*mount)] = true;
    }
    for (const auto &[id, a] : p.assets.records()) {
        const auto &d = c.item(a.definitionId);
        if (weapon && d.weaponComponent) {
            if (const auto *installed = std::get_if<InstalledWeaponComponentLocation>(&a.location);
                installed && installed->weaponAssetId == weaponId)
                if (const auto mount = weaponComponentSlotFor(d, weapon->definitionId)) {
                    result.installed[static_cast<std::size_t>(*mount)] = id;
                    if (*mount == slot)
                        mountedChoice = UiWeaponComponentRow{id, a.definitionId, compactUiItemName(d, language), {}};
                }
        }
        if (!accessible(id)) continue;
        if (d.weaponUse)
            result.weapons.push_back({id, a.definitionId, compactUiItemName(d, language), source(p, c, a)});
        if (weapon && d.weaponComponent && weaponComponentSlotFor(d, weapon->definitionId) == slot && std::holds_alternative<StoredAssetLocation>(a.location))
            result.choices.push_back({id, a.definitionId, compactUiItemName(d, language), source(p, c, a)});
    }
    if (mountedChoice) result.choices.insert(result.choices.begin(), std::move(*mountedChoice));
    return result;
}
void layoutUiComponentSlots(UiWeaponComponentsProjection &rows)
{
    // Reserve positions by mount so compatible options can appear without shifting neighbouring cards.
    constexpr std::array<SDL_FRect,kUiComponentSlotCount> seats{{
        {710,204,174,60}, // barrel
        {238,122,205,60}, // handguard
        {448,401,177,60}, // front grip
        {38,204,190,60},  // light
        {710,342,174,58}, // muzzle
        {475,122,205,60}, // optic
        {38,342,190,58},  // stock
        {252,401,177,60}, // magazine
        {38,401,190,60},  // rear grip
        {38,273,190,60},  // special
        {710,273,174,60}, // tactical
        {644,401,177,60}, // auxiliary light
        {710,122,174,60}  // laser
    }};
    for (std::size_t i=0; i<seats.size(); ++i)
        rows.slotBoxes[i]=rows.supported[i] ? seats[i] : SDL_FRect{};
}

std::string_view uiComponentActionLabel(AssetInstanceId installed, AssetInstanceId choice) noexcept
{
    if (choice && choice == installed) return "Remove part";
    return installed && choice ? "Replace part" : "Confirm installation";
}

SDL_FRect uiComponentWeaponRow(std::size_t i) noexcept { return {242, 85 + 51.0F * i, 235, 46}; }
SDL_FRect uiComponentChoiceRow(std::size_t i) noexcept { return {48 + 138.0F * i, 535, 128, 63}; }
SDL_FRect uiComponentSlot(std::size_t i, const UiWeaponComponentsProjection &rows) noexcept
{
    return i < rows.slotBoxes.size() ? rows.slotBoxes[i] : SDL_FRect{};
}
SDL_FRect uiComponentDetails() noexcept { return {929, 421, 299, 134}; }
SDL_FRect uiComponentControl(UiComponentControl c) noexcept
{
    switch (c) {
    case UiComponentControl::WeaponPrevious: return {242, 395, 54, 27};
    case UiComponentControl::WeaponNext: return {423, 395, 54, 27};
    case UiComponentControl::ChoicePrevious: return {48, 611, 58, 27};
    case UiComponentControl::ChoiceNext: return {808, 611, 58, 27};
    case UiComponentControl::Confirm: return {931, 604, 297, 40};
    case UiComponentControl::Back: return {1041, 16, 205, 42};
    case UiComponentControl::WeaponSelector: return {230, 20, 248, 38};
    case UiComponentControl::MoreAttributes: return {930, 376, 298, 28};
    default: return {};
    }
}
std::optional<UiComponentHit> hitUiWeaponComponents(Vec2 p, const UiWeaponComponentsProjection &rows,
    std::size_t weaponPage, std::size_t choicePage, std::optional<WeaponComponentCommand> command,
    bool pickerOpen, bool canSelectWeapon, bool weaponSelectorOpen)
{
    using Control = UiComponentControl;
    if (uiContains(uiComponentControl(Control::Back), p)) return UiComponentHit{Control::Back};
    if (canSelectWeapon && uiContains(uiComponentControl(Control::WeaponSelector), p))
        return UiComponentHit{Control::WeaponSelector};
    if (canSelectWeapon && weaponSelectorOpen && uiContains(kUiComponentWeaponList, p)) {
        for (std::size_t i = 0; i < kUiComponentPageSize; ++i) {
            const auto n = weaponPage * kUiComponentPageSize + i;
            if (n < rows.weapons.size() && uiContains(uiComponentWeaponRow(i), p))
                return UiComponentHit{Control::Weapon, 0, rows.weapons[n].id};
        }
        if (uiComponentPageCount(rows.weapons.size()) > 1)
            for (auto control : {Control::WeaponPrevious, Control::WeaponNext})
                if (uiContains(uiComponentControl(control), p)) return UiComponentHit{control};
        return std::nullopt;
    }
    if (pickerOpen) {
        for (std::size_t i = 0; i < kUiComponentPageSize; ++i) {
            const auto n = choicePage * kUiComponentPageSize + i;
            if (n < rows.choices.size() && uiContains(uiComponentChoiceRow(i), p))
                return UiComponentHit{Control::Choice, 0, rows.choices[n].id};
        }
        if (uiComponentPageCount(rows.choices.size()) > 1)
            for (auto control : {Control::ChoicePrevious, Control::ChoiceNext})
                if (uiContains(uiComponentControl(control), p)) return UiComponentHit{control};
    }
    for (std::size_t i = 0; i < kUiComponentSlotCount; ++i)
        if (rows.supported[i] && uiContains(uiComponentSlot(i, rows), p)) return UiComponentHit{Control::Slot, i};
    if (rows.current && uiContains(uiComponentControl(Control::MoreAttributes), p))
        return UiComponentHit{Control::MoreAttributes};
    if (command && uiContains(uiComponentControl(Control::Confirm), p)) return UiComponentHit{Control::Confirm, 0, 0, command};
    return std::nullopt;
}

std::string_view uiWeaponSlotLabel(WeaponComponentSlot slot, UiLanguage language) {
    switch (slot) {
    case WeaponComponentSlot::AuxiliaryLight: return language == UiLanguage::English ? "AUX LIGHT" : "副灯位";
    case WeaponComponentSlot::Laser: return language == UiLanguage::English ? "LASER" : "激光位";
    case WeaponComponentSlot::Barrel: return "BARREL";
    case WeaponComponentSlot::Handguard: return language == UiLanguage::English ? "FOREND" : "HANDGUARD";
    case WeaponComponentSlot::Grip: return language == UiLanguage::English ? "FOREGRIP" : "前握把";
    case WeaponComponentSlot::Light: return language == UiLanguage::English ? "LIGHT" : "WEAPON LIGHT";
    case WeaponComponentSlot::Muzzle: return "MUZZLE";
    case WeaponComponentSlot::Optic: return "OPTIC";
    case WeaponComponentSlot::Stock: return language == UiLanguage::English ? "STOCK" : "枪托";
    default: {
        const auto key = weaponComponentSlotKey(slot);
        if (key == "magazine") return language == UiLanguage::English ? "MAGAZINE" : "弹匣";
        if (key == "rear_grip") return language == UiLanguage::English ? "REAR GRIP" : "后握把";
        if (key == "special") return language == UiLanguage::English ? "SPECIAL" : "特殊组件";
        if (key == "tactical") return language == UiLanguage::English ? "TACTICAL" : "战术配件";
        return key;
    }
    }
}


std::string_view uiModificationSlotLabel(WeaponComponentSlot slot, UiLanguage language)
{
    switch (slot) {
    case WeaponComponentSlot::Tactical:
    case WeaponComponentSlot::AuxiliaryLight:
    case WeaponComponentSlot::Laser:
        return language == UiLanguage::English ? "TACTICAL" : "战术";
    default:
        return uiWeaponSlotLabel(slot,language);
    }
}
