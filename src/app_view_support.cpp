#include "app_view_support.h"
#include "game_session.h"
#include "ui_base_management_presentation.h"
#include "ui_weapon_flashlight.h"
#include "content_registry.h"
#include <optional>

namespace raidline::view {
SoundEventId weaponShotSound(const std::optional<DeveloperWeaponTuningSnapshot> &tuning) {
    // Immutable original model timbre, independent of the instance selector.
    return tuning && tuning->weaponUse.automaticFire ? SoundEventId::WeaponRifleFire : SoundEventId::WeaponPistolFire;
}

SDL_FRect baseActionButton(std::size_t index) noexcept
{
    return SDL_FRect{
        570.0F + static_cast<float>(index) * 130.0F,
        548.0F,
        120.0F,
        42.0F};
}

SDL_FRect baseBuildBarBounds() noexcept
{
    return SDL_FRect{70.0F, 566.0F, 1140.0F, 134.0F};
}

SDL_FRect baseFacilityInspectorBounds() noexcept
{
    return uiBaseManagementInspectorRect();
}

SDL_FRect baseOperationsOverviewBounds() noexcept
{
    return SDL_FRect{812.0F, 64.0F, 398.0F, 244.0F};
}

const char *raidOutdoorPropLabel(RaidOutdoorPropKind kind) noexcept
{
    switch (kind)
    {
    case RaidOutdoorPropKind::Factory:
        return "PROP: FACTORY";
    case RaidOutdoorPropKind::Warehouse:
        return "PROP: WAREHOUSE";
    case RaidOutdoorPropKind::Container:
        return "PROP: CONTAINER";
    case RaidOutdoorPropKind::EngineeringEquipment:
        return "PROP: ENGINEERING EQUIPMENT";
    case RaidOutdoorPropKind::Car:
        return "PROP: CAR";
    case RaidOutdoorPropKind::Truck:
        return "PROP: TRUCK";
    case RaidOutdoorPropKind::RoadBarrier:
        return "PROP: ROAD BARRIER";
    case RaidOutdoorPropKind::Debris:
        return "PROP: DEBRIS";
    }
    return "PROP: UNKNOWN";
}

const RaidLostWeaponPursuitSnapshot *lostWeaponPursuit(const ProfileState &profile) noexcept
{
    if (!profile.pendingRaid || !profile.pendingRaid->selfRecovery)
        return nullptr;
    const auto &pursuit = profile.pendingRaid->selfRecovery->pursuit;
    return pursuit ? &*pursuit : nullptr;
}

UiVisibilityField playerVisibilityField(Vec2 center, Vec2 aim, Vec2 facing, float brightness,
                                        float reach, std::span<const Rect> walls)
{
    const auto emitter = uiFlashlightAim(center, aim, facing, reach, walls);
    static const float worldScale = publishedContentRegistry().item(
        ItemDefinitionId{"item.component.weapon_flashlight_basic"}).weaponLight->maximumDistance / 292.0F;
    return makeUiVisibilityField(center, emitter.direction, brightness, worldScale,
                                 emitter.origin, emitter.groundDistance, reach);
}

const char *lightStateLabel(const WeaponLightProjection &light)
{
    if (!light.binding.deviceAssetId) return "NO WEAPON LIGHT INSTALLED";
    if (!light.remainingMs) return "LIGHT EMPTY";
    if (!light.switchOn) return "WEAPON LIGHT OFF";
    if (light.interrupted || light.flickering) return "LIGHT INTERRUPTED | SHAKE TO RESTORE";
    return light.output ? "WEAPON LIGHT ON" : "LIGHT OUTPUT PAUSED";
}
} // namespace raidline::view
