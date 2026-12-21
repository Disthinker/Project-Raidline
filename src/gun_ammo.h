#pragma once

#include "profile_state.h"

// Fixed feeds live in the weapon's ordered round list. Its chamber counts
// towards capacity. No detachable child or duplicated ammunition is created.
[[nodiscard]] inline std::uint32_t fixedFeedCapacity(const ItemDefinition &definition) noexcept
{
    return definition.weaponUse ? definition.weaponUse->fixedCapacity : 0U;
}

[[nodiscard]] std::uint32_t feedRoom(const ItemDefinition &, const AssetRecord &) noexcept;
[[nodiscard]] bool compatibleWithChamber(const AssetRecord &weapon,
    const ItemDefinitionId &magazine, const ContentRegistry &) noexcept;
[[nodiscard]] bool validFixedFeed(const AssetRecord &, const ItemDefinition &,
                                  const ContentRegistry &) noexcept;
[[nodiscard]] std::optional<AssetInstanceId> selectFixedFeedAmmunition(
    const ProfileState &, const ContentRegistry &, AssetInstanceId weapon);
