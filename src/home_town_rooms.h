#pragma once

#include "home_region_layout.h"
#include "rect.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include "town_scene.h"

[[nodiscard]] bool survivalReachable(std::string_view id,Vec2 center,int index);
[[nodiscard]] bool survivalGroundReachable(std::string_view id,Vec2 eye,Vec2 point);
[[nodiscard]] bool survivalVisible(std::string_view id,Vec2 eye,Vec2 target);
[[nodiscard]] Vec2 survivalSafeCenter(std::string_view id,Vec2 center);
// Pre-armament saves only. Preserve already valid positions.
[[nodiscard]] bool legacyPoliceArrival(Vec2 center) noexcept;
[[nodiscard]] Vec2 restorePoliceExterior(Vec2 center,float halfWidth=20.F) noexcept;
struct HomeTownDoor
{
    std::string_view id;
    std::string_view name;
    Vec2 outdoorPoint;
    Vec2 insidePoint;
};

// Only authored furniture allows grazing. Structural walls, door leaves,
// fortifications and dropped objects never inherit the rule by their size.
enum class TownOcclusion { Solid, Low, Narrow, Tall };
struct TownFixture {
    std::string_view key;
    Rect bounds;
    TownOcclusion kind;
    int left{},right{},front{};
    float rear{}; // optional measured worktop / island contact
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
    // Authored furniture is part of this room instance. Reordering the
    // blocker list cannot change material or turn a partition into a prop.
    std::vector<TownFixture> furniture{};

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
// 7..11 house and shops, 12 police archive, 13..15 share the fourth safe.
[[nodiscard]] Vec2 townSupplyPoint(int index);
[[nodiscard]] bool townSupplyReachable(Vec2 center, int index, bool open);

// Facility centers normalized to each authored parcel, including reserve slots.
[[nodiscard]] std::optional<Vec2> homeTownFacilityCenter(std::string_view plotId,
                                                        std::string_view facilityId);
