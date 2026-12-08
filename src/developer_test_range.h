#pragma once
#include "content_registry.h"
#include "rect.h"
#include <array>

enum class DeveloperLightingPreset { Day, Night, DarkRoom, Impact, ImpactLarge };
[[nodiscard]] constexpr bool isDeveloperImpactPreset(std::optional<DeveloperLightingPreset> preset)
{
    return preset == DeveloperLightingPreset::Impact || preset == DeveloperLightingPreset::ImpactLarge;
}
inline constexpr Vec2 kDeveloperImpactSpawn{1270,624};
inline constexpr Vec2 kDeveloperImpactTargetCenter{1480,642};
inline constexpr Vec2 kDeveloperImpactSmallSize{46,54};
inline constexpr Vec2 kDeveloperImpactLargeSize{80,84};
inline constexpr Vec2 kDeveloperLightingSpawn{549, 624};
inline constexpr Vec2 kDeveloperVisibilityProbe{1222, 640};
inline constexpr Rect kDeveloperLightingDoor{{865, 580}, {24, 120}};
inline constexpr std::uint64_t kDeveloperLightingDoorId{103};

inline constexpr Vec2 kDeveloperRangeSize{2048, 1280};
inline constexpr Vec2 kDeveloperRangeConsole{220, 980};
inline constexpr std::array<Vec2, 3> kDeveloperRangePads{{{700, 420}, {1150, 420}, {1650, 420}}};

// Panel choices come from published capabilities, never UI names.
[[nodiscard]] std::vector<ItemDefinitionId> developerRangeWeapons();
[[nodiscard]] const std::vector<ItemDefinitionId>& muzzleCalibrationWeapons();
[[nodiscard]] std::vector<ItemDefinitionId> developerRangeAmmunition(const ItemDefinitionId &weapon);
[[nodiscard]] std::vector<ItemDefinitionId> developerRangeArmor();
[[nodiscard]] std::vector<ItemDefinitionId> developerRangeSupplies();
