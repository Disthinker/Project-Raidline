#pragma once

#include "home_region_layout.h"
#include "rect.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

struct HomeTownDoor
{
    std::string_view id;
    std::string_view name;
    Vec2 outdoorPoint;
    Vec2 insidePoint;
};

struct HomeTownRoom
{
    std::string_view id;
    std::string_view name;
    HomeTownRisk risk;
    Vec2 size;
    Vec2 searchPoint;
    std::string_view searchName;
    std::vector<Rect> walls;
    std::vector<HomeTownDoor> doors;
};

[[nodiscard]] std::span<const HomeTownRoom> homeTownRooms();
[[nodiscard]] const HomeTownRoom *findHomeTownRoom(std::string_view id);

// The stockroom is a zone of "food", not a second HomeTownRoom. Points
// denote body centers in room coordinates (two world units per art pixel).
inline constexpr std::uint64_t kTownSupplyDoorBlockerId = 0x535550504C59ULL;
inline constexpr Rect kTownSupplyOpenLeaf{{320,182},{4,92}};
[[nodiscard]] Rect townSupplyDoorBounds();
[[nodiscard]] bool townSupplyInStock(Vec2 center);
[[nodiscard]] bool townSupplyPositionValid(Vec2 center, bool open);
[[nodiscard]] bool townSupplyLineOfSight(Vec2 center, Vec2 point, bool open);
// Legacy position repair only. New checkpoints must validate without snapping.
[[nodiscard]] Vec2 townSupplySafePosition(Vec2 center, bool open);
// 0/1 islands, 2 cooler, 3 till, 4 cartons, 5 stock shelves, 6 door.
[[nodiscard]] Vec2 townSupplyPoint(int index);
[[nodiscard]] bool townSupplyReachable(Vec2 center, int index, bool open);

// Facility centers normalized to each authored parcel, including reserve slots.
[[nodiscard]] std::optional<Vec2> homeTownFacilityCenter(std::string_view plotId,
                                                        std::string_view facilityId);
