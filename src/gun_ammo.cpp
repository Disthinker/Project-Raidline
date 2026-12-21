#include "gun_ammo.h"

#include <algorithm>

bool compatibleWithChamber(const AssetRecord &weapon, const ItemDefinitionId &magazine,
                           const ContentRegistry &content) noexcept
{
    return !weapon.chamberedRound ||
        content.ammunitionFitsMagazine(weapon.chamberedRound->definitionId, magazine);
}

std::uint32_t feedRoom(const ItemDefinition &definition, const AssetRecord &feed) noexcept
{
    const auto fixed = fixedFeedCapacity(definition);
    const auto capacity = fixed ? fixed : definition.magazineCapacity;
    const auto count = feed.magazineRounds.size() + (fixed && feed.chamberedRound ? 1U : 0U);
    return count >= capacity ? 0U : capacity - static_cast<std::uint32_t>(count);
}

bool validFixedFeed(const AssetRecord &weapon, const ItemDefinition &definition,
                    const ContentRegistry &content) noexcept
{
    const auto capacity = fixedFeedCapacity(definition);
    if (!capacity || weapon.magazineRounds.size() + (weapon.chamberedRound ? 1U : 0U) > capacity)
        return false;
    // The caller also validates the chamber for all weapons.
    return std::all_of(weapon.magazineRounds.begin(), weapon.magazineRounds.end(),
        [&](const MagazineRoundRecord &round) {
            return content.ammunitionFitsWeapon(round.definitionId, weapon.definitionId) &&
                (!round.reliefBatchId || !round.reliefBatchId->empty());
        });
}

std::optional<AssetInstanceId> selectFixedFeedAmmunition(
    const ProfileState &profile, const ContentRegistry &content, AssetInstanceId id)
{
    const auto *weapon = profile.assets.find(id);
    if (!weapon) return std::nullopt;
    const auto &definition = content.item(weapon->definitionId);
    if (!fixedFeedCapacity(definition) || !feedRoom(definition, *weapon)) return std::nullopt;
    // Stable across save/load. Automatic R only draws from carried stacks.
    std::optional<AssetInstanceId> selected;
    for (const auto &[key, asset] : profile.assets.records())
    {
        if ((!selected || key < *selected) && asset.quantity &&
            std::holds_alternative<StoredAssetLocation>(asset.location) &&
            content.ammunitionFitsWeapon(asset.definitionId, weapon->definitionId) &&
            assetIsCarried(profile, key))
            selected = key;
    }
    return selected;
}
