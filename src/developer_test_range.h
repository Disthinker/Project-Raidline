#pragma once
#include "content_registry.h"
#include "rect.h"
#include <array>
#include <optional>

enum class DeveloperLightingPreset {
    Day, Night, DarkRoom, Impact, ImpactLarge, SmokeRoom, FourEffects, HybridFireMelee,
    IgnitionGrenade, IgnitionBarrel, BottleOpen, BottleCorner, BottleDoor, BottleOverlap,
    LightGrenade, LightBarrel, LightBottle, LightFlare
};
[[nodiscard]] constexpr bool isDeveloperIgnitionPreset(std::optional<DeveloperLightingPreset> preset)
{
    return preset == DeveloperLightingPreset::IgnitionGrenade || preset == DeveloperLightingPreset::IgnitionBarrel ||
           preset == DeveloperLightingPreset::BottleOpen || preset == DeveloperLightingPreset::BottleCorner ||
           preset == DeveloperLightingPreset::BottleDoor || preset == DeveloperLightingPreset::BottleOverlap;
}
[[nodiscard]] constexpr bool isDeveloperLightEffectPreset(std::optional<DeveloperLightingPreset> preset)
{
    return preset == DeveloperLightingPreset::LightGrenade || preset == DeveloperLightingPreset::LightBarrel ||
           preset == DeveloperLightingPreset::LightBottle || preset == DeveloperLightingPreset::LightFlare;
}
[[nodiscard]] constexpr bool isDeveloperImpactPreset(std::optional<DeveloperLightingPreset> preset)
{
    return preset == DeveloperLightingPreset::Impact || preset == DeveloperLightingPreset::ImpactLarge;
}
inline constexpr Rect kDeveloperWaterLane{{375,390},{440,150}};
inline constexpr Rect kDeveloperMudLane{{375,700},{440,150}};
inline constexpr Vec2 kDeveloperImpactSpawn{1270,624};
inline constexpr Vec2 kDeveloperImpactTargetCenter{1480,642};
inline constexpr Vec2 kDeveloperImpactSmallSize{46,54};
inline constexpr Vec2 kDeveloperImpactLargeSize{80,84};
inline constexpr char kDeveloperLightEffectRoomId[] = "space.debug.light_effect_room";
inline constexpr Vec2 kDeveloperLightingSpawn{549, 624};
inline constexpr Vec2 kDeveloperIgnitionTarget{820, 640};
inline constexpr Vec2 kDeveloperIgnitionOverlapTarget{895, 660};
inline constexpr Vec2 kDeveloperVisibilityProbe{1222, 640};
inline constexpr Rect kDeveloperLightingDoor{{865, 580}, {24, 120}};
inline constexpr std::uint64_t kDeveloperLightingDoorId{103};
inline constexpr Rect kDeveloperSmokeDoor{{865, 621}, {10, 40}};
inline constexpr Vec2 kDeveloperSmokeSpawn{721, 624};
inline constexpr std::array<Vec2, 3> kDeveloperSmokeSources{{{776, 613}, {784, 669}, {833, 640}}};
inline constexpr std::array<double, 3> kDeveloperSmokeStartSeconds{.45, .82, 1.15};
inline constexpr double kDeveloperSmokeStopSeconds = 11.;

inline constexpr std::array<Vec2,8> kDeveloperFireCenters{{
    {850,455},{990,455},{1130,455},{1270,455},
    {850,735},{990,735},{1130,735},{1270,735}
}};

inline constexpr Vec2 kDeveloperRangeSize{2048, 1280};
inline constexpr Vec2 kDeveloperRangeConsole{220, 980};
inline constexpr std::array<Vec2, 3> kDeveloperRangePads{{{700, 420}, {1150, 420}, {1650, 420}}};

// Panel choices come from published capabilities, never UI names.
[[nodiscard]] std::vector<ItemDefinitionId> developerRangeWeapons();
[[nodiscard]] const std::vector<ItemDefinitionId>& muzzleCalibrationWeapons();
[[nodiscard]] std::vector<ItemDefinitionId> developerRangeAmmunition(const ItemDefinitionId &weapon);
[[nodiscard]] std::vector<ItemDefinitionId> developerRangeArmor();
[[nodiscard]] std::vector<ItemDefinitionId> developerRangeSupplies();
