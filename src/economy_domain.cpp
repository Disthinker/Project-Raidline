#include "gun_presets.h"
#include "economy_domain.h"
#include "home_town_progress.h"

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <type_traits>
#include <vector>

#include "alpha_content_ids.h"
#include "base_construction_domain.h"
#include "inventory_ownership.h"

namespace
{
EconomyReceipt failure(
    DomainErrorCode error,
    std::string message,
    ProfileRevision revision)
{
    return EconomyReceipt{
        false, false, error, std::move(message), revision, 0};
}

bool hasChildren(const ProfileState &profile, AssetInstanceId ownerId) noexcept
{
    for (const auto &[id, asset] : profile.assets.records())
    {
        static_cast<void>(id);
        const auto *stored = std::get_if<StoredAssetLocation>(&asset.location);
        if (stored != nullptr &&
            stored->container.kind == ProfileContainerKind::AssetCompartment &&
            stored->container.ownerAssetId == ownerId)
        {
            return true;
        }
    }
    return false;
}

struct RaidCapabilityInventory
{
    bool weapon{};
    bool magazine{};
    std::uint64_t ammunition{};
};

RaidCapabilityInventory raidCapabilityInventory(
    const ProfileState &profile,
    const ContentRegistry &content)
{
    RaidCapabilityInventory result;
    std::vector<ItemDefinitionId> compatibleMagazineDefinitions;
    std::vector<ItemDefinitionId> ownedMagazineDefinitions;
    for (const auto &[id, asset] : profile.assets.records())
    {
        if (std::holds_alternative<RaidGroundAssetLocation>(asset.location) ||
            assetAwaitingRecovery(profile, id))
        {
            continue;
        }

        const ItemDefinition &definition = content.item(asset.definitionId);
        if (definition.weaponUse && definition.weaponUse->fixedCapacity) {
            result.weapon = true;
            result.magazine = true;
        }
        if (definition.category == ItemCategory::Weapon &&
            !definition.compatibleMagazineDefinitionIds.empty())
        {
            result.weapon = true;
            compatibleMagazineDefinitions.insert(
                compatibleMagazineDefinitions.end(),
                definition.compatibleMagazineDefinitionIds.begin(),
                definition.compatibleMagazineDefinitionIds.end());
        }
        if (definition.category == ItemCategory::Magazine)
        {
            ownedMagazineDefinitions.push_back(definition.definitionId);
        }
        if (definition.category == ItemCategory::Ammunition)
        {
            result.ammunition += asset.quantity;
        }
        for (const MagazineRoundRecord &round : asset.magazineRounds)
        {
            if (content.item(round.definitionId).category ==
                ItemCategory::Ammunition)
            {
                ++result.ammunition;
            }
        }
        if (asset.chamberedRound.has_value() &&
            content.item(asset.chamberedRound->definitionId).category ==
                ItemCategory::Ammunition)
        {
            ++result.ammunition;
        }
    }
    result.magazine = result.magazine || std::any_of(
        ownedMagazineDefinitions.begin(),
        ownedMagazineDefinitions.end(),
        [&compatibleMagazineDefinitions](const ItemDefinitionId &owned)
        {
            return std::find(
                       compatibleMagazineDefinitions.begin(),
                       compatibleMagazineDefinitions.end(),
                       owned) != compatibleMagazineDefinitions.end();
        });
    return result;
}

bool createFirstFit(
    ProfileState &profile,
    const ContentRegistry &content,
    const ItemDefinition &definition,
    std::uint32_t quantity,
    const std::optional<std::string> &reliefBatchId)
{
    const auto origin = findFirstProfileFit(
        profile,
        content,
        ProfileContainerId::stash(),
        definition,
        ItemOrientation::Degrees0);
    if (!origin.has_value())
    {
        return false;
    }
    static_cast<void>(profile.assets.create(
        definition,
        StoredAssetLocation{ProfileContainerId::stash(), *origin},
        quantity,
        reliefBatchId));
    return true;
}

EconomyReceipt applyWeaponSalvage(ProfileState &candidate, const ContentRegistry &content,
                                 const SalvageWeaponCommand &command)
{
    const auto plan = queryWeaponSalvage(candidate, content, command.instanceId);
    if (!plan.canCommit)
        return failure(plan.error, plan.message, candidate.revision);
    const auto output = candidate.assets.create(content.item(kWeaponSalvageMaterialId),
        StoredAssetLocation{ProfileContainerId::stash(), *plan.outputPosition}, kWeaponSalvageMaterialQuantity);
    candidate.assets.findMutable(output)->orientation = plan.outputOrientation;
    static_cast<void>(candidate.assets.erase(command.instanceId));
    return {true, false, DomainErrorCode::None, {}, candidate.revision, 0};
}

EconomyReceipt applyPurchase(
    ProfileState &candidate,
    const ContentRegistry &content,
    const PurchaseCommand &command)
{
    const ItemDefinition *definition{};
    try
    {
        definition = &content.item(command.definitionId);
    }
    catch (...)
    {
        return failure(
            DomainErrorCode::IllegalDestination,
            "supply definition does not exist",
            candidate.revision);
    }
    if (command.quantity == 0 || definition->marketBuyPrice == 0)
    {
        return failure(
            DomainErrorCode::InvalidQuantity,
            "item is not available from fixed supply",
            candidate.revision);
    }

    const std::uint64_t cost =
        static_cast<std::uint64_t>(definition->marketBuyPrice) *
        command.quantity;
    if (cost > candidate.currency)
    {
        return failure(
            DomainErrorCode::Capacity,
            "currency is insufficient",
            candidate.revision);
    }

    std::uint32_t remaining = command.quantity;
    while (remaining > 0)
    {
        const std::uint32_t stack =
            std::min(remaining, definition->maxStackSize);
        if (!createFirstFit(
                candidate,
                content,
                *definition,
                stack,
                std::nullopt))
        {
            return failure(
                DomainErrorCode::Capacity,
                "Stash cannot hold the purchase",
                candidate.revision);
        }
        remaining -= stack;
    }
    candidate.currency -= static_cast<std::uint32_t>(cost);
    return EconomyReceipt{
        true,
        false,
        DomainErrorCode::None,
        {},
        candidate.revision,
        -static_cast<std::int64_t>(cost)};
}

EconomyReceipt quoteRecycle(
    const ProfileState &candidate,
    const ContentRegistry &content,
    const RecycleCommand &command,
    std::vector<AssetInstanceId> &components,
    bool unitOnly)
{
    const AssetRecord *asset = candidate.assets.find(command.instanceId);
    if (asset == nullptr)
    {
        return failure(
            DomainErrorCode::MissingAsset,
            "asset does not exist",
            candidate.revision);
    }
    if (assetAwaitingRecovery(candidate, asset->instanceId))
    {
        return failure(
            DomainErrorCode::IllegalDestination,
            "lost Raid assets require a recovery transaction",
            candidate.revision);
    }
    if (std::holds_alternative<InstalledWeaponComponentLocation>(asset->location) ||
        std::holds_alternative<InstalledDeviceBatteryLocation>(asset->location))
        return failure(DomainErrorCode::IllegalDestination, "USE GUNSMITH TO REMOVE COMPONENTS", candidate.revision);
    for (const auto &[id, child] : candidate.assets.records())
    {
        static_cast<void>(id);
        if (const auto *mount = std::get_if<InstalledHelmetDeviceLocation>(&child.location);
            mount && mount->helmetAssetId == command.instanceId)
            return failure(DomainErrorCode::IllegalDestination, "REMOVE NIGHT VISION DEVICE BEFORE RECYCLING", candidate.revision);
    }
    const ItemDefinition &definition = content.item(asset->definitionId);
    if (hasStoredAmmunition(*asset) || installedMagazine(candidate, command.instanceId) ||
        std::holds_alternative<InstalledMagazineLocation>(asset->location))
        return failure(DomainErrorCode::IllegalDestination, "asset cannot be recycled", candidate.revision);
    if (isMedicalReserveAsset(*asset) || asset->reliefBatchId.has_value() ||
        definition.marketRecyclePrice == 0 ||
        hasChildren(candidate, asset->instanceId))
    {
        return failure(
            DomainErrorCode::IllegalDestination,
            "asset cannot be recycled",
            candidate.revision);
    }

    std::uint64_t value = static_cast<std::uint64_t>(definition.marketRecyclePrice) *
                          (unitOnly ? 1U : asset->quantity);
    for (const auto &[id, child] : candidate.assets.records())
    {
        const auto *parent = std::get_if<InstalledWeaponComponentLocation>(&child.location);
        if (parent && parent->weaponAssetId == command.instanceId)
        {
            if (child.reliefBatchId) return failure(DomainErrorCode::IllegalDestination, "asset cannot be recycled", candidate.revision);
            components.push_back(id);
            value += content.item(child.definitionId).marketRecyclePrice;
        }
    }
    if (value > std::numeric_limits<std::uint32_t>::max() - candidate.currency)
    {
        return failure(
            DomainErrorCode::Capacity,
            "currency would overflow",
            candidate.revision);
    }
    const auto componentRoots = components;
    for (const auto &[id, child] : candidate.assets.records())
        if (const auto *battery = std::get_if<InstalledDeviceBatteryLocation>(&child.location); battery &&
            (battery->deviceAssetId == command.instanceId || std::find(componentRoots.begin(), componentRoots.end(), battery->deviceAssetId) != componentRoots.end()))
        {
            if (child.reliefBatchId) return failure(DomainErrorCode::IllegalDestination, "asset cannot be recycled", candidate.revision);
            components.push_back(id);
            value += content.item(child.definitionId).marketRecyclePrice;
        }
    if (value > std::numeric_limits<std::uint32_t>::max() - candidate.currency)
        return failure(DomainErrorCode::Capacity, "currency would overflow", candidate.revision);
    return EconomyReceipt{
        true,
        false,
        DomainErrorCode::None,
        {},
        candidate.revision,
        static_cast<std::int64_t>(value)};
}

EconomyReceipt applyRecycle(
    ProfileState &candidate,
    const ContentRegistry &content,
    const RecycleCommand &command)
{
    std::vector<AssetInstanceId> components;
    const auto quote = quoteRecycle(candidate, content, command, components, false);
    if (!quote.succeeded) return quote;
    for (auto id : components) static_cast<void>(candidate.assets.erase(id));
    static_cast<void>(candidate.assets.erase(command.instanceId));
    candidate.currency += static_cast<std::uint32_t>(quote.currencyDelta);
    return quote;
}

constexpr std::uint32_t merchantOrderCap = 999;

struct MerchantPlacement
{
    AssetInstanceId stack{}; // zero creates a new stack at origin
    GridPosition origin{};
    ItemOrientation orientation{};
    std::uint32_t units{};
};

struct MerchantOrder
{
    std::vector<MerchantPlacement> placements;
    std::vector<AssetInstanceId> attachments;
};

MerchantLimit planPurchase(const ProfileState &profile, const ContentRegistry &content,
                           const MerchantTradeCommand &command, const ItemDefinition &definition,
                           MerchantOrder &order)
{
    if (!definition.marketBuyPrice)
        return {0, DomainErrorCode::IllegalDestination, "商店不供应此物品"};
    if (command.unitPrice != definition.marketBuyPrice)
        return {0, DomainErrorCode::StaleRevision, "价格已变，请重新选择"};
    const auto funds = profile.currency / definition.marketBuyPrice;
    const auto affordable = std::min(funds, merchantOrderCap);
    const char *bound = funds > merchantOrderCap ? "单次数量上限" : "资金不足";
    if (!affordable)
        return {0, DomainErrorCode::Capacity, "资金不足"};

    // Plan in stable instance order, then page order. The compact occupancy map
    // avoids rescanning the entire asset registry for each cell of each stack.
    const auto container = command.container;
    const auto size = profileContainerSize(profile, content, container);
    std::vector<std::uint8_t> occupied(static_cast<std::size_t>(size.width) * size.height);
    const auto reserve = [&](GridPosition p, InventoryFootprint shape) {
        if (p.x < 0 || p.y < 0 || p.x > size.width - shape.width || p.y > size.height - shape.height)
            return false;
        for (int y = p.y; y < p.y + shape.height; ++y)
            for (int x = p.x; x < p.x + shape.width; ++x)
                if (occupied[y * size.width + x]) return false;
        for (int y = p.y; y < p.y + shape.height; ++y)
            std::fill_n(occupied.begin() + y * size.width + p.x, shape.width, 1);
        return true;
    };

    std::uint32_t count{};
    for (const auto *asset : assetsInContainer(profile, container))
    {
        const auto origin = std::get<StoredAssetLocation>(asset->location).origin;
        if (!reserve(origin, inventoryFootprint(content.item(asset->definitionId), asset->orientation)))
            return {0, DomainErrorCode::InvalidProfile, "物品位置冲突"};
        if (asset->definitionId != definition.definitionId || asset->reliefBatchId ||
            asset->remainingCharges != definition.maximumCharges || asset->quantity >= definition.maxStackSize)
            continue;
        const auto add = std::min(affordable - count, definition.maxStackSize - asset->quantity);
        order.placements.push_back({asset->instanceId, origin, asset->orientation, add});
        count += add;
        if (count == affordable) return {count, DomainErrorCode::None, bound};
    }

    // Keep the same page boundaries as findFirstProfileFit. Only the query's
    // private map is changed, even when more than one new stack will be needed.
    const bool paged = container.kind == ProfileContainerKind::Stash && profile.stashLayoutVersion == 1;
    const int columns = paged ? 8 : size.width;
    const int rows = paged ? 8 : size.height;
    auto next = profile.assets.nextAssetId();
    for (int top = 0; top < size.height; top += rows)
        for (int left = 0; left < size.width; left += columns)
            for (int y = top; y < top + rows; ++y)
                for (int x = left; x < left + columns; ++x)
                {
                    if (!next || next == std::numeric_limits<AssetInstanceId>::max())
                        return {count, count ? DomainErrorCode::None : DomainErrorCode::Capacity, "物品编号已用尽"};
                    if (occupied[y * size.width + x]) continue;
                    for (auto orientation : {ItemOrientation::Degrees0, ItemOrientation::Degrees90})
                    {
                        if (orientation == ItemOrientation::Degrees90 &&
                            (!definition.canRotate || definition.inventoryWidthCells == definition.inventoryHeightCells))
                            break;
                        const GridPosition origin{x, y};
                        if (!profilePlacementWithinContainer(profile, content, container, origin, definition, orientation) ||
                            !reserve(origin, inventoryFootprint(definition, orientation)))
                            continue;
                        const auto add = std::min(affordable - count, definition.maxStackSize);
                        order.placements.push_back({0, origin, orientation, add});
                        ++next;
                        count += add;
                        if (count == affordable) return {count, DomainErrorCode::None, bound};
                        break;
                    }
                }
    return {count, count ? DomainErrorCode::None : DomainErrorCode::Capacity,
            container.kind == ProfileContainerKind::Stash ? "仓库空间不足" : "背包空间不足"};
}

MerchantLimit planMerchantTrade(const ProfileState &profile, const ContentRegistry &content,
                                const MerchantTradeCommand &command, MerchantOrder &order)
{
    if (profile.pendingRaid)
        return {0, DomainErrorCode::IllegalDestination, "对局中无法交易"};
    if (profile.revision == std::numeric_limits<ProfileRevision>::max())
        return {0, DomainErrorCode::RevisionOverflow, "存档版本已达上限"};
    if (command.container != ProfileContainerId::stash())
    {
        const auto pack = equippedAsset(profile, EquipmentSlotKind::Backpack);
        if (!pack || command.container != ProfileContainerId::compartment(*pack, 0) ||
            content.item(profile.assets.find(*pack)->definitionId).containerCompartments.size() != 1)
            return {0, DomainErrorCode::IllegalDestination, "请选择仓库或当前装备的背包"};
    }
    if (!command.instanceId)
    {
        try { return planPurchase(profile, content, command, content.item(command.definitionId), order); }
        catch (const std::out_of_range &)
        {
            return {0, DomainErrorCode::IllegalDestination, "物品不存在"};
        }
    }

    const auto *asset = profile.assets.find(command.instanceId);
    if (!asset)
        return {0, DomainErrorCode::MissingAsset, "物品已不存在"};
    const auto *stored = std::get_if<StoredAssetLocation>(&asset->location);
    if (asset->definitionId != command.definitionId || !stored || stored->container != command.container)
        return {0, DomainErrorCode::IllegalDestination, "物品已变动，请重新选择"};
    if (asset->reliefBatchId)
        return {0, DomainErrorCode::IllegalDestination, "救济物品不可出售"};
    if (installedMagazine(profile, command.instanceId) || hasChildren(profile, command.instanceId))
        return {0, DomainErrorCode::IllegalDestination, "内含物品，不可出售"};

    // Quote one unit so wallet headroom can restrict a partial sale without
    // rejecting the entire stack. Attached items belong to nonstackable roots.
    const auto quote = quoteRecycle(profile, content, {command.instanceId}, order.attachments, true);
    if (!quote.succeeded)
        return {0, quote.error, quote.error == DomainErrorCode::Capacity ? "资金已达上限" : "物品或其附件不可出售"};
    if (command.unitPrice != static_cast<std::uint64_t>(quote.currencyDelta))
        return {0, DomainErrorCode::StaleRevision, "价格已变，请重新选择"};
    const auto room = (std::numeric_limits<std::uint32_t>::max() - profile.currency) / command.unitPrice;
    if (room < asset->quantity && room <= merchantOrderCap)
        return {static_cast<std::uint32_t>(room), DomainErrorCode::None, "资金已达上限"};
    if (asset->quantity > merchantOrderCap)
        return {merchantOrderCap, DomainErrorCode::None, "单次数量上限"};
    return {asset->quantity, DomainErrorCode::None, "库存上限"};
}

EconomyReceipt applyMerchantTrade(ProfileState &candidate, const ContentRegistry &content,
                                   const MerchantTradeCommand &command)
{
    MerchantOrder order;
    const auto limit = planMerchantTrade(candidate, content, command, order);
    if (!limit.maximum)
        return failure(limit.error, limit.message, candidate.revision);
    if (!command.quantity)
        return failure(DomainErrorCode::InvalidQuantity, "交易数量必须大于零", candidate.revision);
    if (command.quantity > limit.maximum)
        return failure(command.instanceId && command.quantity > candidate.assets.find(command.instanceId)->quantity
                           ? DomainErrorCode::InvalidQuantity : DomainErrorCode::Capacity,
                       limit.message, candidate.revision);

    // Both sides are bounded by the wallet. No client quote is trusted.
    const auto value = static_cast<std::uint32_t>(command.quantity * command.unitPrice);
    if (command.instanceId)
    {
        auto *asset = candidate.assets.findMutable(command.instanceId);
        if (command.quantity == asset->quantity)
        {
            for (auto id : order.attachments) static_cast<void>(candidate.assets.erase(id));
            static_cast<void>(candidate.assets.erase(command.instanceId));
        }
        else asset->quantity -= command.quantity;
        candidate.currency += value;
        return {true, false, DomainErrorCode::None, {}, candidate.revision, value};
    }

    const auto &definition = content.item(command.definitionId);
    auto remaining = command.quantity;
    for (const auto &place : order.placements)
    {
        const auto add = std::min(remaining, place.units);
        if (place.stack)
            candidate.assets.findMutable(place.stack)->quantity += add;
        else
        {
            const auto id = candidate.assets.create(definition, StoredAssetLocation{command.container, place.origin}, add);
            candidate.assets.findMutable(id)->orientation = place.orientation;
        }
        remaining -= add;
        if (!remaining) break;
    }
    candidate.currency -= value;
    return {true, false, DomainErrorCode::None, {}, candidate.revision, -static_cast<std::int64_t>(value)};
}

EconomyReceipt applyRelief(
    ProfileState &candidate,
    const ContentRegistry &content,
    const ClaimReliefCommand &command)
{
    if (command.batchId.empty() || !isReliefEligible(candidate, content))
    {
        return failure(
            DomainErrorCode::IllegalDestination,
            "profile is not eligible for relief",
            candidate.revision);
    }

    const auto create =
        [&candidate, &content, &command](
            const ItemDefinitionId &id,
            std::uint32_t quantity = 1)
        {
            return createFirstFit(
                candidate,
                content,
                content.item(id),
                quantity,
                command.batchId);
        };

    if (!create(alpha_content::rifle) ||
        !create(alpha_content::chestRig) ||
        !create(alpha_content::magazine) ||
        !create(alpha_content::magazine) ||
        !create(alpha_content::ammunition, 60) ||
        !create(alpha_content::medkit))
    {
        return failure(
            DomainErrorCode::Capacity,
            "Stash cannot hold the relief batch",
            candidate.revision);
    }

    return EconomyReceipt{
        true, false, DomainErrorCode::None, {}, candidate.revision, 0};
}

EconomyReceipt apply(
    ProfileState &candidate,
    const ContentRegistry &content,
    const EconomyCommand &command)
{
    return std::visit(
        [&candidate, &content](const auto &typed)
        {
            using Command = std::decay_t<decltype(typed)>;
            if constexpr (std::is_same_v<Command, PurchaseCommand>)
            {
                return applyPurchase(candidate, content, typed);
            }
            else if constexpr (std::is_same_v<Command, RecycleCommand>)
            {
                return applyRecycle(candidate, content, typed);
            }
            else if constexpr (std::is_same_v<Command, SetSupplyTargetCommand>)
            {
                if (candidate.pendingRaid || typed.quantity > 9999 ||
                    std::none_of(content.items().begin(), content.items().end(),
                        [&](const auto &def) { return def.definitionId == typed.item; }))
                    return failure(DomainErrorCode::IllegalDestination, "Invalid supply target", candidate.revision);
                if (typed.quantity) candidate.supplyTargets[typed.item] = typed.quantity;
                else candidate.supplyTargets.erase(typed.item);
                return EconomyReceipt{true,false,DomainErrorCode::None,{},candidate.revision,0};
            }
            else if constexpr (std::is_same_v<Command, MerchantTradeCommand>)
            {
                return applyMerchantTrade(candidate, content, typed);
            }
            else if constexpr (std::is_same_v<Command, SalvageWeaponCommand>)
            {
                return applyWeaponSalvage(candidate, content, typed);
            }
            else
            {
                return applyRelief(candidate, content, typed);
            }
        },
        command);
}
}

EconomyReceipt queryUnitResale(const ProfileState &p, const ContentRegistry &c, AssetInstanceId id)
{
    std::vector<AssetInstanceId> attachments;
    return quoteRecycle(p,c,{id},attachments,true);
}

MerchantLimit queryMerchantLimit(const ProfileState &profile, const ContentRegistry &content,
                                 const MerchantTradeCommand &command)
{
    MerchantOrder order;
    return planMerchantTrade(profile, content, command, order);
}

WeaponSalvagePlan queryWeaponSalvage(const ProfileState &profile, const ContentRegistry &content,
                                    AssetInstanceId weaponId)
{
    if (profile.pendingRaid || profile.activeBaseDefense || profile.homePerimeter.activeOuting)
        return {false, DomainErrorCode::IllegalDestination, "SALVAGE REQUIRES AN IDLE BASE"};
    if (!baseFacilityInstalled(profile, baseFacilityDefinitionId(BaseFacilityUpgradeTarget::Workshop)))
        return {false, DomainErrorCode::IllegalDestination, "SALVAGE REQUIRES AN INSTALLED WORKSHOP"};
    const auto *weapon = profile.assets.find(weaponId);
    if (!weapon)
        return {false, DomainErrorCode::MissingAsset, "SALVAGE REQUIRES A WEAPON IN YOUR STASH"};
    const auto *location = std::get_if<StoredAssetLocation>(&weapon->location);
    if (weapon->reliefBatchId || assetAwaitingRecovery(profile, weaponId) ||
        std::holds_alternative<BaseServiceAssetLocation>(weapon->location) ||
        (profile.gunsmithMaintenanceJob && profile.gunsmithMaintenanceJob->weaponAssetId == weaponId) ||
        (profile.baseReloadRecovery && profile.baseReloadRecovery->weaponAssetId == weaponId))
        return {false, DomainErrorCode::IllegalDestination, "RESERVED WEAPONS CANNOT BE SALVAGED"};
    if (!location || location->container != ProfileContainerId::stash() || !content.item(weapon->definitionId).weaponUse)
        return {false, DomainErrorCode::IllegalDestination, "SALVAGE REQUIRES A WEAPON IN YOUR STASH"};
    if (hasStoredAmmunition(*weapon) || installedMagazine(profile, weaponId))
        return {false, DomainErrorCode::IllegalDestination, "UNLOAD THE CHAMBER AND REMOVE THE MAGAZINE"};
    const auto &material = content.item(kWeaponSalvageMaterialId);
    for (const auto &[id, child] : profile.assets.records())
    {
        const auto *mount = std::get_if<InstalledWeaponComponentLocation>(&child.location);
        if (mount && mount->weaponAssetId == weaponId)
            return {false, DomainErrorCode::IllegalDestination, "REMOVE ALL WEAPON ATTACHMENTS"};
        const auto *stored = std::get_if<StoredAssetLocation>(&child.location);
        if (stored && stored->container.kind == ProfileContainerKind::AssetCompartment &&
            stored->container.ownerAssetId == weaponId)
            return {false, DomainErrorCode::IllegalDestination, "RESERVED WEAPONS CANNOT BE SALVAGED"};
    }
    // Reserve space for the material before destroying the gun. This also observes page boundaries and loan reservations.
    for (const auto orientation : {ItemOrientation::Degrees0, ItemOrientation::Degrees90})
    {
        if (orientation == ItemOrientation::Degrees90 &&
            (!material.canRotate || material.inventoryWidthCells == material.inventoryHeightCells))
            break;
        const auto origin = findFirstProfileFit(profile, content, ProfileContainerId::stash(), material, orientation);
        if (origin)
            return {true, DomainErrorCode::None, {}, origin, orientation};
    }
    return {false, DomainErrorCode::Capacity, "STASH CANNOT HOLD THE SALVAGE MATERIAL"};
}

bool hasMinimumRaidCapability(
    const ProfileState &profile,
    const ContentRegistry &content) noexcept
{
    try
    {
        const RaidCapabilityInventory inventory =
            raidCapabilityInventory(profile, content);
        return inventory.weapon && inventory.magazine &&
               inventory.ammunition >= 30;
    }
    catch (...)
    {
        return false;
    }
}

bool isReliefEligible(
    const ProfileState &profile,
    const ContentRegistry &content) noexcept
{
    if ((!homeTownExpeditionReady(profile) &&
         !profile.homeFounding.town.depletedRooms.contains("police")) ||
        hasMinimumRaidCapability(profile, content))
    {
        return false;
    }

    try
    {
        const RaidCapabilityInventory inventory =
            raidCapabilityInventory(profile, content);

        std::uint64_t required{};
        if (!inventory.weapon)
        {
            required += content.item(alpha_content::rifle).marketBuyPrice;
        }
        if (!inventory.magazine)
        {
            required += content.item(alpha_content::magazine).marketBuyPrice;
        }
        if (inventory.ammunition < 30)
        {
            required += (30 - inventory.ammunition) *
                content.item(alpha_content::ammunition).marketBuyPrice;
        }
        return required > profile.currency;
    }
    catch (...)
    {
        return false;
    }
}

EconomyReceipt executeEconomy(
    ProfileState &profile,
    const ContentRegistry &content,
    const EconomyCommand &command,
    const CommandContext &context)
{
    if (context.transactionId.empty())
    {
        return failure(
            DomainErrorCode::InvalidTransaction,
            "transaction ID must not be empty",
            profile.revision);
    }
    if (profile.committedTransactions.contains(context.transactionId))
    {
        return EconomyReceipt{
            true, true, DomainErrorCode::None, {}, profile.revision, 0};
    }
    if (context.expectedRevision != profile.revision)
    {
        return failure(
            DomainErrorCode::StaleRevision,
            "profile revision is stale",
            profile.revision);
    }
    if (profile.revision == std::numeric_limits<ProfileRevision>::max())
    {
        return failure(
            DomainErrorCode::RevisionOverflow,
            "profile revision cannot advance",
            profile.revision);
    }

    ProfileState candidate = profile;
    learnGunComponents(candidate, content); // include a legacy part even if this transaction sells it
    EconomyReceipt receipt = apply(candidate, content, command);
    if (!receipt.succeeded)
    {
        receipt.revision = profile.revision;
        return receipt;
    }
    learnGunComponents(candidate, content);
    candidate.committedTransactions.insert(context.transactionId);
    ++candidate.revision;
    const ProfileValidationResult validation =
        validateProfileState(candidate, content);
    if (!validation.valid)
    {
        return failure(
            DomainErrorCode::InvalidProfile,
            validation.message,
            profile.revision);
    }
    profile = std::move(candidate);
    receipt.revision = profile.revision;
    return receipt;
}
