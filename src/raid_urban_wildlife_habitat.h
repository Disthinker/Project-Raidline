#pragma once

#include "raid_map_generation.h"

#include <cstdint>
#include <span>
#include <vector>

struct RaidUrbanWildlifeHabitat
{
    std::uint64_t instanceId{};
    Vec2 groundCenter{};
    bool initialFacingRight{true};
    std::uint8_t crowCount{1};
    std::uint8_t sparrowCount{};
};

// Ordinary walking routes selected from geometry alone, ordered from spawn to
// a landmark entrance or the normal extraction. Coordinates are cell centers.
struct RaidWildlifeApproachRoutes
{
    std::vector<Vec2> landmark;
    std::vector<Vec2> extraction;
};

[[nodiscard]] RaidWildlifeApproachRoutes raidWildlifeApproachRoutes(
    ContentRect walkableBounds, Vec2 playerSpawn, ContentRect extractionPoint,
    const RaidGeneratedMapLayout &layout, std::uint32_t columns, std::uint32_t rows);

[[nodiscard]] std::vector<RaidUrbanWildlifeHabitat> chooseRaidUrbanWildlifeHabitats(
    std::uint64_t raidSeed, ContentRect walkableBounds, Vec2 playerSpawn,
    ContentRect extractionPoint, const RaidGeneratedMapLayout &layout,
    std::uint32_t columns, std::uint32_t rows, std::span<const Vec2> initialThreats = {});
