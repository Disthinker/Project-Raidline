#pragma once

#include "home_region_layout.h"
#include "rect.h"

#include <span>
#include <optional>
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
// Facility centers normalized to each authored parcel, including reserve slots.
[[nodiscard]] std::optional<Vec2> homeTownFacilityCenter(std::string_view plotId,
                                                        std::string_view facilityId);
