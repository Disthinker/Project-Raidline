#pragma once

#include "inventory_domain.h"

#include <stdexcept>
#include <string>

namespace raidline::test {

// A compatibility test owns this instance before the current catalog is opened.
inline AssetInstanceId addHistoricalGunsmithAsset(ProfileState &profile,
    const ContentRegistry &content, const ItemDefinitionId &id, std::uint32_t quantity = 1)
{
    const auto &item = content.item(id);
    const auto stash = ProfileContainerId::stash();
    const auto fit = findFirstProfileFit(profile, content, stash, item, ItemOrientation::Degrees0);
    if (!fit) throw std::runtime_error{"No storage for historical fixture item " + std::string{id.value()}};
    return profile.assets.create(item, StoredAssetLocation{stash, *fit}, quantity);
}
} // namespace raidline::test
