#pragma once

#include "profile_state.h"
#include <optional>

inline constexpr std::array<std::string_view, kTownSupplyCount> kTownSupplyKeys{
    "food.island_left", "food.island_right", "food.cooler_right",
    "food.counter", "food.stock_boxes", "food.stock_shelf", {},
    "house.kitchen","house.nightstand","tools.drivers","clothes.rack","clothes.staff",
    "police.file","police.safe.g17","police.safe.magazine","police.safe.ammo"};

[[nodiscard]] int townSupplyNextUnknown(const HomeTownSupply &, int index);
[[nodiscard]] GridPosition townSupplyOrigin(int index);

[[nodiscard]] std::string_view townSupplyItemId(int index);
[[nodiscard]] std::string_view townSupplyItemName(int index);
// Pickup audio follows committed withdrawals only, never deposits or reopening.
[[nodiscard]] inline bool townSupplyWithdrew(const HomeTownSupply &before,
                                              const HomeTownSupply &after) noexcept
{
    for (std::size_t i=0;i<before.remaining.size();++i)
    {
        const auto total=[i](const auto &s){
            std::uint64_t n=s.remaining[i];
            for(const auto &p:s.deposits[i]) n+=p.quantity;
            return n;
        };
        if(total(before)>total(after)) return true;
    }
    return false;
}
[[nodiscard]] InventoryGridSize townSupplySize(int index);
[[nodiscard]] std::vector<TownDeposit> townSupplyStacks(const HomeTownSupply &,int index);
[[nodiscard]] bool townCanDeposit(const HomeTownSupply &,int index,GridPosition,
                                  const AssetRecord &,const ContentRegistry &);
[[nodiscard]] bool validTownSupply(const HomeTownSupply &supply);
[[nodiscard]] HomeTownActionResult operateHomeTownSupply(
    ProfileState &profile, const ContentRegistry &content, int index,
    std::string_view action, Vec2 center, int damage = 0,
        AssetInstanceId source = {}, std::optional<StoredAssetLocation> destination = std::nullopt,
        std::optional<GridPosition> cell = std::nullopt);
