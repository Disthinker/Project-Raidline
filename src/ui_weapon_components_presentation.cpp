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
    AssetInstanceId weaponId, WeaponComponentSlot slot, UiLanguage language) {
    UiWeaponComponentsProjection result;
    const auto *weapon = p.assets.find(weaponId);
    if (weapon && (!weaponComponentAccessible(p, weaponId) || !c.item(weapon->definitionId).weaponUse)) weapon = nullptr;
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
        if (!weaponComponentAccessible(p, id)) continue;
        if (d.weaponUse)
            result.weapons.push_back({id, a.definitionId, compactUiItemName(d, language), source(p, c, a)});
        if (weapon && d.weaponComponent && weaponComponentSlotFor(d, weapon->definitionId) == slot && std::holds_alternative<StoredAssetLocation>(a.location))
            result.choices.push_back({id, a.definitionId, compactUiItemName(d, language), source(p, c, a)});
    }
    if (mountedChoice) result.choices.insert(result.choices.begin(), std::move(*mountedChoice));
    return result;
}
namespace {
enum class MountEdge { Top, Bottom, Left, Right, Count };

MountEdge preferredEdge(WeaponComponentSlot slot, const std::optional<SDL_FPoint> &anchor)
{
    const float centerX = kUiComponentPicture.x + kUiComponentPicture.w / 2;
    switch (slot) {
    case WeaponComponentSlot::Barrel:
    case WeaponComponentSlot::Muzzle:
    case WeaponComponentSlot::Stock:
        if (anchor) return anchor->x < centerX ? MountEdge::Left : MountEdge::Right;
        return slot == WeaponComponentSlot::Stock ? MountEdge::Left : MountEdge::Right;
    case WeaponComponentSlot::Grip:
    case WeaponComponentSlot::Magazine:
    case WeaponComponentSlot::RearGrip:
        return MountEdge::Bottom;
    case WeaponComponentSlot::Optic:
    case WeaponComponentSlot::Tactical:
        return MountEdge::Top;
    default:
        if (!anchor) return MountEdge::Top;
        const float dx = (anchor->x - centerX) / (kUiComponentPicture.w / 2);
        const float dy = (anchor->y - kUiComponentPicture.y) / (kUiComponentPicture.h / 2) - 1;
        if (std::abs(dx) > std::abs(dy)) return dx < 0 ? MountEdge::Left : MountEdge::Right;
        return dy < 0 ? MountEdge::Top : MountEdge::Bottom;
    }
}
}

void layoutUiComponentSlots(UiWeaponComponentsProjection &rows)
{
    rows.slotBoxes = {};
    std::array<std::vector<std::size_t>, static_cast<std::size_t>(MountEdge::Count)> bands;
    for (std::size_t i = 0; i < rows.supported.size(); ++i) {
        if (rows.supported[i]) {
            const auto edge = preferredEdge(static_cast<WeaponComponentSlot>(i), rows.mounts[i]);
            bands[static_cast<std::size_t>(edge)].push_back(i);
        }
    }
    constexpr float width = 108, height = 50, gap = 8;
    constexpr float left = kUiComponentDiagram.x + 12;
    constexpr float right = kUiComponentDiagram.x + kUiComponentDiagram.w - 12;
    for (std::size_t band = 0; band < bands.size(); ++band) {
        auto &slots = bands[band];
        if (slots.empty()) continue;
        const bool horizontal = band < static_cast<std::size_t>(MountEdge::Left);
        const auto position = [&](std::size_t i) {
            if (rows.mounts[i]) return horizontal ? rows.mounts[i]->x : rows.mounts[i]->y;
            // Uncalibrated mounts still get a reachable card, without an invented anchor.
            return horizontal ? (left + right) / 2 : 238.0F;
        };
        std::stable_sort(slots.begin(), slots.end(),
            [&](std::size_t a, std::size_t b) { return position(a) < position(b); });
        const float start = horizontal ? left : 175;
        const float end = horizontal ? right : 299;
        const float extent = std::min(horizontal ? width : height,
            (end - start - gap * static_cast<float>(slots.size() - 1)) / static_cast<float>(slots.size()));
        float next = start;
        for (std::size_t n = 0; n < slots.size(); ++n) {
            const float available = end - extent - (extent + gap) * static_cast<float>(slots.size() - n - 1);
            const auto i = slots[n];
            const float along = std::clamp(position(i) - extent / 2, next, std::max(next, available));
            if (horizontal) rows.slotBoxes[i] = {along, band == 0 ? 122.0F : 303.0F, extent, height};
            else rows.slotBoxes[i] = {band == 2 ? left : right - width, along, width, extent};
            next = along + extent + gap;
        }
    }
}

std::string_view uiComponentActionLabel(AssetInstanceId installed, AssetInstanceId choice) noexcept
{
    if (choice && choice == installed) return "Remove part";
    return installed && choice ? "Replace part" : "Confirm installation";
}

SDL_FRect uiComponentWeaponRow(std::size_t i) noexcept { return {102, 126 + 51.0F * i, 218, 46}; }
SDL_FRect uiComponentChoiceRow(std::size_t i) noexcept { return {102 + 133.0F * i, 371, 125, 61}; }
SDL_FRect uiComponentSlot(std::size_t i, const UiWeaponComponentsProjection &rows) noexcept
{
    return i < rows.slotBoxes.size() ? rows.slotBoxes[i] : SDL_FRect{};
}
SDL_FRect uiComponentDetails() noexcept { return {928, 118, 252, 347}; }
SDL_FRect uiComponentControl(UiComponentControl c) noexcept
{
    switch (c) {
    case UiComponentControl::WeaponPrevious: return {102, 435, 54, 28};
    case UiComponentControl::WeaponNext: return {266, 435, 54, 28};
    case UiComponentControl::ChoicePrevious: return {102, 438, 68, 27};
    case UiComponentControl::ChoiceNext: return {819, 438, 68, 27};
    case UiComponentControl::Confirm: return {932, 606, 244, 37};
    case UiComponentControl::Back: return {1014, 71, 166, 32};
    case UiComponentControl::WeaponSelector: return {326, 71, 220, 32};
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
