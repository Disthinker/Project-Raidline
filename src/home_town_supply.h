#pragma once

#include "home_founding_types.h"

struct ProfileState;

inline constexpr std::array<std::string_view, 6> kTownSupplyKeys{
    "food.island_left", "food.island_right", "food.cooler_right",
    "food.counter", "food.stock_boxes", "food.stock_shelf"};

[[nodiscard]] std::string_view townSupplyItemId(int index);
[[nodiscard]] std::string_view townSupplyItemName(int index);
[[nodiscard]] bool validTownSupply(const HomeTownSupply &supply);
[[nodiscard]] HomeTownActionResult operateHomeTownSupply(
    ProfileState &profile, const ContentRegistry &content, int index,
    std::string_view action, Vec2 center, int damage = 0);
