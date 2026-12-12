#include "gameplay_world.h"
#include "gameplay_world_geometry.h"
#include "profile_state.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <exception>
#include <limits>
#include <stdexcept>
#include <utility>
#include "collision.h"
#include "content_registry.h"
#include "inventory_transfer.h"

using namespace raidline::world_detail;

void GameplayWorld::spawnGroundItem(
    ItemId definitionId,
    Vec2 position,
    std::uint32_t quantity)
{
    if (nextItemInstanceId_ ==
        std::numeric_limits<ItemInstanceId>::max())
    {
        throw std::overflow_error{
            "GameplayWorld exhausted ItemInstanceId values"};
    }

    // 只有 GroundItem 成功创建后才递增 ID。
    // 若 definitionId 非法，ItemInstance 构造会抛出，
    // 当前 ID 不会被跳过。
    const ItemInstanceId instanceId =
        nextItemInstanceId_;

    groundItems_.emplace_back(
        ItemInstance{
            instanceId,
            definitionId,
            quantity},
        position);

    ++nextItemInstanceId_;
}

std::optional<std::size_t>
GameplayWorld::findPickupCandidate() const
{
    const Rect playerPickupBounds =
        playerBounds(player_);

    const Vec2 center =
        playerCenter(player_);

    std::optional<std::size_t> bestIndex;
    float bestDistanceSquared =
        std::numeric_limits<float>::max();

    for (
        std::size_t index = 0;
        index < groundItems_.size();
        ++index)
    {
        const GroundItem &groundItem =
            groundItems_[index];

        // 正常情况下，失效物品会立即从 groundItems_
        // 删除。这里仍采用 fail-safe 跳过。
        if (!groundItem.item().valid())
        {
            continue;
        }

        if (!isCollision(
                playerPickupBounds,
                groundItem.pickupBounds()))
        {
            continue;
        }

        const float candidateDistanceSquared =
            distanceSquared(
                center,
                groundItem.position());

        // 只在严格更近时替换。
        // 距离相同不会替换，因此保留较早的 vector 下标。
        if (
            !bestIndex.has_value() ||
            candidateDistanceSquared <
                bestDistanceSquared)
        {
            bestIndex = index;
            bestDistanceSquared =
                candidateDistanceSquared;
        }
    }

    return bestIndex;
}

void GameplayWorld::tryPickupOne()
{
    const std::optional<std::size_t> candidate =
        findPickupCandidate();

    if (!candidate.has_value())
    {
        return;
    }

    const std::size_t index =
        *candidate;

    GroundItem &groundItem =
        groundItems_[index];

    // Stack insertion completes planning and capacity reservation before it
    // changes any destination quantity or moves the ground item. Failure keeps
    // both the GroundItem and the inventory unchanged.
    const bool placed =
        tryInsertItemFirstFit(
            inventory_,
            std::move(
                groundItem.itemForTransfer()));

    if (!placed)
    {
        return;
    }

    // 只有所有权已经成功进入 Inventory 后，
    // 才删除 moved-from GroundItem。
    const auto erasePosition =
        groundItems_.begin() +
        static_cast<
            std::vector<GroundItem>::difference_type>(
            index);

    groundItems_.erase(
        erasePosition);
}

bool GameplayWorld::canInteractWithContainer() const noexcept
{
    return raidSession_.isActive() &&
           !player_.isControlled() &&
           storageCabinet_.canInteract(
        playerBounds(player_));
}

bool GameplayWorld::searchStorageCabinet()
{
    return searchStorageCabinet(
        lootRandom_);
}

bool GameplayWorld::searchStorageCabinet(
    LootRandomSource &random)
{
    if (!canInteractWithContainer())
    {
        return false;
    }

    if (storageCabinet_.isSearched())
    {
        return true;
    }

    if (!storageCabinet_.inventory().placedItems().empty())
    {
        return false;
    }

    const std::vector<LootStack> loot =
        defaultStorageCabinetLootTable().roll(random);

    const ItemInstanceId maximumId =
        std::numeric_limits<ItemInstanceId>::max();

    if (loot.size() >
        static_cast<std::size_t>(
            maximumId - nextItemInstanceId_))
    {
        return false;
    }

    GridInventory generatedInventory{
        InventoryGridSize{
            storageCabinet_.inventory().width(),
            storageCabinet_.inventory().height()}};

    generatedInventory.reserveForAdditionalItems(
        loot.size());

    ItemInstanceId candidateId =
        nextItemInstanceId_;

    for (const LootStack &stack : loot)
    {
        if (itemInstanceIdExists(candidateId))
        {
            return false;
        }

        ItemInstance item{
            candidateId,
            stack.definitionId,
            stack.quantity};

        const std::optional<GridPosition> origin =
            generatedInventory.findFirstFit(
                stack.definitionId);

        if (!origin.has_value() ||
            !generatedInventory.tryPlace(
                std::move(item),
                *origin))
        {
            return false;
        }

        ++candidateId;
    }

    if (!storageCabinet_.tryCommitSearchResult(
            std::move(generatedInventory)))
    {
        return false;
    }

    nextItemInstanceId_ = candidateId;
    return true;
}

bool GameplayWorld::itemInstanceIdExists(
    ItemInstanceId instanceId) const noexcept
{
    if (instanceId == 0 ||
        inventory_.quantityOf(instanceId).has_value() ||
        storageCabinet_.inventory()
            .quantityOf(instanceId)
            .has_value())
    {
        return true;
    }

    return std::any_of(
        groundItems_.begin(),
        groundItems_.end(),
        [instanceId](const GroundItem &groundItem)
        {
            return groundItem.item().instanceId() ==
                   instanceId;
        });
}

bool GameplayWorld::dropInventoryItem(
    ItemInstanceId instanceId)
{
    const auto placedIt = std::find_if(
        inventory_.placedItems().begin(),
        inventory_.placedItems().end(),
        [instanceId](const PlacedItem &placed)
        {
            return placed.item.instanceId() ==
                   instanceId;
        });

    if (placedIt == inventory_.placedItems().end())
    {
        return false;
    }

    return dropInventoryItem(
        instanceId,
        placedIt->item.orientation());
}

bool GameplayWorld::dropInventoryItem(
    ItemInstanceId instanceId,
    ItemOrientation orientation)
{
    const auto placedIt = std::find_if(
        inventory_.placedItems().begin(),
        inventory_.placedItems().end(),
        [instanceId](const PlacedItem &placed)
        {
            return placed.item.instanceId() ==
                   instanceId;
        });

    if (placedIt == inventory_.placedItems().end())
    {
        return false;
    }

    return dropInventoryItemQuantity(
        instanceId,
        placedIt->item.quantity(),
        orientation);
}

bool GameplayWorld::dropInventoryItemQuantity(
    ItemInstanceId instanceId,
    std::uint32_t quantity,
    ItemOrientation orientation)
{
    const auto placedIt = std::find_if(
        inventory_.placedItems().begin(),
        inventory_.placedItems().end(),
        [instanceId](const PlacedItem &placed)
        {
            return placed.item.instanceId() ==
                   instanceId;
        });

    if (placedIt == inventory_.placedItems().end() ||
        quantity == 0 ||
        quantity > placedIt->item.quantity())
    {
        return false;
    }

    const ItemDefinition &definition =
        itemDefinition(
            placedIt->item.definitionId());

    if (!canUseItemOrientation(
            definition,
            orientation))
    {
        return false;
    }

    const GridPosition sourceOrigin = placedIt->origin;
    const std::uint32_t sourceQuantity =
        placedIt->item.quantity();
    const bool partial = quantity < sourceQuantity;

    const Vec2 center = playerCenter(player_);
    const float playerFeetY =
        player_.position().y + player_.size();
    const Vec2 renderSize =
        orientedSize(
            definition.worldRenderSize,
            orientation);
    const float halfWidth = renderSize.x / 2.0f;
    const float halfHeight = renderSize.y / 2.0f;

    const Vec2 dropPosition{
        std::clamp(
            center.x,
            halfWidth,
            worldWidth() - halfWidth),
        std::clamp(
            playerFeetY,
            halfHeight,
            worldHeight() - halfHeight),
    };

    std::optional<ItemInstance> splitItem;
    if (partial)
    {
        if (nextItemInstanceId_ ==
            std::numeric_limits<ItemInstanceId>::max())
        {
            return false;
        }

        const bool splitIdAlreadyExists =
            inventory_.quantityOf(nextItemInstanceId_).has_value() ||
            storageCabinet_.inventory()
                .quantityOf(nextItemInstanceId_)
                .has_value() ||
            std::any_of(
                groundItems_.begin(),
                groundItems_.end(),
                [this](const GroundItem &groundItem)
                {
                    return groundItem.item().instanceId() ==
                           nextItemInstanceId_;
                });

        if (splitIdAlreadyExists)
        {
            return false;
        }

        splitItem.emplace(
            nextItemInstanceId_,
            placedIt->item.definitionId(),
            quantity);

        if (!splitItem->trySetOrientation(orientation))
        {
            return false;
        }
    }

    // 唯一可能抛出的容量增长发生在修改玩家背包之前。
    groundItems_.reserve(
        groundItems_.size() + 1);

    if (partial)
    {
        if (!inventory_.trySetItemQuantity(
                instanceId,
                sourceQuantity - quantity))
        {
            std::terminate();
        }

        groundItems_.emplace_back(
            std::move(*splitItem),
            dropPosition);
        ++nextItemInstanceId_;
        return true;
    }

    std::optional<ItemInstance> removed =
        inventory_.remove(instanceId);

    if (!removed.has_value())
    {
        return false;
    }

    if (!removed->trySetOrientation(orientation))
    {
        const bool restored = inventory_.tryPlace(
            std::move(*removed),
            sourceOrigin);

        if (!restored)
        {
            std::terminate();
        }

        return false;
    }

    // GroundItem 构造和已有元素移动均为 noexcept；reserve 后不再分配。
    groundItems_.emplace_back(
        std::move(*removed),
        dropPosition);

    return true;
}

bool GameplayWorld::transferInventoryItemQuantity(
    bool sourceIsPlayerInventory,
    ItemInstanceId instanceId,
    std::uint32_t quantity)
{
    GridInventory &source = sourceIsPlayerInventory
        ? inventory_
        : storageCabinet_.inventory();
    GridInventory &destination = sourceIsPlayerInventory
        ? storageCabinet_.inventory()
        : inventory_;

    const std::optional<std::uint32_t> sourceQuantity =
        source.quantityOf(instanceId);

    if (sourceQuantity.has_value() &&
        quantity < *sourceQuantity &&
        nextItemInstanceId_ ==
            std::numeric_limits<ItemInstanceId>::max())
    {
        return false;
    }

    const QuantityTransferResult result =
        tryTransferItemQuantityFirstFit(
            source,
            destination,
            instanceId,
            quantity,
            nextItemInstanceId_);

    if (result.consumedSplitInstanceId)
    {
        ++nextItemInstanceId_;
    }

    return result.succeeded;
}

bool GameplayWorld::placeInventoryItemQuantity(
    bool sourceIsPlayerInventory,
    bool destinationIsPlayerInventory,
    ItemInstanceId instanceId,
    std::uint32_t quantity,
    GridPosition destinationOrigin,
    ItemOrientation destinationOrientation)
{
    GridInventory &source = sourceIsPlayerInventory
        ? inventory_
        : storageCabinet_.inventory();
    GridInventory &destination = destinationIsPlayerInventory
        ? inventory_
        : storageCabinet_.inventory();

    const std::optional<std::uint32_t> sourceQuantity =
        source.quantityOf(instanceId);

    if (sourceQuantity.has_value() &&
        quantity < *sourceQuantity &&
        nextItemInstanceId_ ==
            std::numeric_limits<ItemInstanceId>::max())
    {
        return false;
    }

    const QuantityTransferResult result =
        tryPlaceItemQuantityAt(
            source,
            destination,
            instanceId,
            quantity,
            destinationOrigin,
            destinationOrientation,
            nextItemInstanceId_);

    if (result.consumedSplitInstanceId)
    {
        ++nextItemInstanceId_;
    }

    return result.succeeded;
}

int GameplayWorld::score() const noexcept
{
    return score_;
}

ItemInstanceId
GameplayWorld::nextItemInstanceId() const noexcept
{
    return nextItemInstanceId_;
}
