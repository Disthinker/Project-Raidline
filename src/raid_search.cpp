#include "raid_search.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <tuple>
#include <variant>

#include "alpha_content_ids.h"
#include "game_session.h"

float RaidSearch::itemSeconds(const ItemDefinition &item) noexcept
{
    // One duration per stack. Protected quest items have no resale value.
    const auto &id = item.definitionId;
    if (id == kFreightCrateKeyId || id == kArmorRepairBlueprintId ||
        id == kRaidFuelCanId || id == alpha_content::medkit)
        return .85F;
    const auto value = item.marketRecyclePrice;
    if (value <= 10) return .30F;
    if (value <= 20) return .45F;
    if (value < 35) return .60F;
    if (value < 70) return .85F;
    return 1.20F;
}

namespace
{
std::vector<AssetInstanceId> unseenSlots(const ProfileState &profile, AssetInstanceId root)
{
    std::vector<AssetInstanceId> ids;
    for (const auto &[id, asset] : profile.assets.records())
        if (const auto *slot = std::get_if<StoredAssetLocation>(&asset.location);
            slot && slot->container.kind == ProfileContainerKind::AssetCompartment &&
            slot->container.ownerAssetId == root)
            ids.push_back(id);
    std::ranges::sort(ids, std::greater{}, [&](AssetInstanceId id) {
        const auto &slot = std::get<StoredAssetLocation>(profile.assets.find(id)->location);
        return std::tuple{slot.container.compartmentIndex, slot.origin.y, slot.origin.x, id};
    });
    // A pursuit item stays in its lost record until a legal claim commits.
    if (const auto *item = raidPursuitCorpseWeapon(profile, root))
        ids.push_back(item->instanceId);
    return ids;
}
}

void GameSession::beginRaidSearch(AssetInstanceId id)
{
    endRaidSearch();
    if (!raidSceneContainerAvailable(id)) return;
    raidSearch_.active_ = id;
    if (!raidSearch_.pending_.contains(id))
        raidSearch_.pending_.emplace(id, unseenSlots(profile_, id));
    else
        raidSearchTransferred(id);
}

void GameSession::endRaidSearch()
{
    raidSearch_.active_ = 0;
    raidSearch_.elapsed_ = 0.F;
}

void GameSession::advanceRaidSearch(float seconds)
{
    if (!raidSearch_.active_ || !std::isfinite(seconds) || seconds <= 0.F) return;
    if (!raidSceneContainerAvailable(raidSearch_.active_))
    {
        endRaidSearch();
        return;
    }
    auto &queue = raidSearch_.pending_.at(raidSearch_.active_);
    while (!queue.empty())
    {
        const auto *item = profile_.assets.find(queue.back());
        if (item)
        {
            const float duration = RaidSearch::itemSeconds(publishedContentRegistry().item(item->definitionId));
            const float total = raidSearch_.elapsed_ + seconds;
            if (total + 1e-6F < duration)
            {
                raidSearch_.elapsed_ = total;
                return;
            }
            seconds = std::max(0.F, total - duration);
        }
        raidSearch_.elapsed_ = 0.F;
        queue.pop_back();
    }
}

bool GameSession::raidSearchKnown(AssetInstanceId item) const
{
    for (const auto &[root, ids] : raidSearch_.pending_)
        if (std::ranges::find(ids, item) != ids.end()) return false;
    return true;
}

bool GameSession::raidSearchComplete(AssetInstanceId id) const
{
    const auto it = raidSearch_.pending_.find(id);
    return it != raidSearch_.pending_.end() && it->second.empty();
}

AssetInstanceId GameSession::raidSearchCurrent() const
{
    const auto it = raidSearch_.pending_.find(raidSearch_.active_);
    return it != raidSearch_.pending_.end() && !it->second.empty() ? it->second.back() : 0;
}

float GameSession::raidSearchElapsed() const
{
    return raidSearch_.elapsed_;
}

bool GameSession::raidSearchPermits(AssetInstanceId id, const InventoryCommand &command) const
{
    // Being within reach is insufficient. A never-opened root has no pending
    // queue, and closing a known one must also invalidate delayed drops.
    if (!id || id != raidSearch_.active_) return false;
    const auto requested = std::visit([](const auto &op) { return op.instanceId; }, command);
    if (!raidSearchKnown(requested)) return false;
    const auto *move = std::get_if<InventoryMoveCommand>(&command);
    if (!move || move->destination.container.kind != ProfileContainerKind::AssetCompartment) return true;

    const auto &destination = move->destination;
    if (!raidSearchKnown(destination.container.ownerAssetId)) return false;
    if (destination.container.ownerAssetId != id) return true;

    // Even a partial overlap with an unknown cell must not reveal a compatible
    // stack, swap an item out, or allow a quick deposit to merge into it.
    const auto *source = profile_.assets.find(requested);
    if (!source) return false;
    const auto &content = publishedContentRegistry();
    const auto &definition = content.item(source->definitionId);
    if (!profilePlacementWithinContainer(profile_, content, destination.container,
                                         destination.origin, definition, move->destinationOrientation))
        return false;
    const auto shape = inventoryFootprint(definition, move->destinationOrientation);
    for (int y = 0; y < shape.height; ++y)
        for (int x = 0; x < shape.width; ++x)
            if (const auto occupant = profileAssetAtCell(profile_, content, destination.container,
                    {destination.origin.x + x, destination.origin.y + y});
                occupant && !raidSearchKnown(*occupant))
                return false;
    return true;
}

void GameSession::raidSearchTransferred(AssetInstanceId id)
{
    const auto it = raidSearch_.pending_.find(id);
    if (it == raidSearch_.pending_.end() || it->second.empty()) return;
    const auto current = it->second.back();
    const auto *pursuit = raidPursuitCorpseWeapon(profile_, id);
    std::erase_if(it->second, [&](AssetInstanceId item) {
        if (pursuit && pursuit->instanceId == item) return false;
        const auto *asset = profile_.assets.find(item);
        const auto *slot = asset ? std::get_if<StoredAssetLocation>(&asset->location) : nullptr;
        return !slot || slot->container.kind != ProfileContainerKind::AssetCompartment ||
               slot->container.ownerAssetId != id;
    });
    if (id == raidSearch_.active_ && current != raidSearchCurrent())
        raidSearch_.elapsed_ = 0.F;
}
