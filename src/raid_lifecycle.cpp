#include "raid_corpse_search.h"
#include "raid_credential_extraction.h"
#include "tactical_device_domain.h"
#include "raid_lifecycle.h"
#include "home_town_progress.h"
#include "weapon_ammo_domain.h"
#include "base_wish_expedition.h"

#include "base_construction_domain.h"
#include "base_engineering_training_domain.h"
#include "base_emergency_power_domain.h"
#include "recovery_task_domain.h"
#include "base_manufacturing_domain.h"
#include "base_morale_domain.h"
#include "base_siege_domain.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <set>
#include <type_traits>

#include "base_resource_domain.h"
#include "regional_operations_domain.h"
#include "base_population_domain.h"
#include "base_resident_medical_domain.h"
#include "lost_raid_domain.h"
#include "raid_squad_domain.h"
#include "raid_map_generation.h"
#include "stable_random.h"

namespace
{
DeployReceipt deployFailure(
    RaidLifecycleError error,
    std::string message,
    ProfileRevision revision)
{
    return {false, false, error, std::move(message), revision};
}

RaidSettlementReceipt settlementFailure(
    RaidLifecycleError error,
    std::string message,
    ProfileRevision revision,
    RaidResultOutcome outcome)
{
    return {false, false, error, std::move(message), revision, outcome};
}

const LootContentEntry &rollLoot(
    const LootTableDefinition &table,
    Pcg32 &random)
{
    std::uint64_t total{};
    for (const LootContentEntry &entry : table.entries)
    {
        total += entry.weight;
    }
    std::uint64_t value = random.bounded(static_cast<std::uint32_t>(total));
    for (const LootContentEntry &entry : table.entries)
    {
        if (value < entry.weight)
        {
            return entry;
        }
        value -= entry.weight;
    }
    return table.entries.back();
}

struct FrozenResourcePointRequest
{
    std::string instanceId;
    const RaidResourcePointArchetypeDefinition *definition{};
};

const RaidAnchorPlacementSnapshot *crisisTarget(
    const RaidGeneratedMapLayout &layout, const std::vector<FrozenResourcePointRequest> &requests,
    const HighRiskCrisisDefinition &crisis, Pcg32 random)
{
    std::vector<const RaidAnchorPlacementSnapshot *> candidates;
    bool highValue = false;
    for (const auto &request : requests)
    {
        const auto *anchor = findRaidAnchorPlacement(layout, request.instanceId);
        if (!anchor)
            continue;
        const auto district =
            std::find_if(layout.districts.begin(), layout.districts.end(),
                         [&](const auto &d) { return d.instanceId == anchor->districtInstanceId; });
        if (district == layout.districts.end() ||
            std::find(crisis.allowedDistrictKinds.begin(), crisis.allowedDistrictKinds.end(),
                      district->kind) == crisis.allowedDistrictKinds.end())
            continue;
        const bool premium = request.definition->riskTier >= 2U;
        if (!highValue && premium)
        {
            highValue = true;
            candidates.clear();
        }
        if (!highValue || premium)
            candidates.push_back(anchor);
    }
    if (candidates.empty())
        return nullptr;
    std::sort(candidates.begin(), candidates.end(), [](auto *a, auto *b) { return a->id < b->id; });
    return candidates[random.bounded(static_cast<std::uint32_t>(candidates.size()))];
}

std::vector<std::size_t> selectLootSlots(
    const MapDefinition &map,
    Pcg32 &random)
{
    std::vector<std::size_t> selected;
    std::set<std::size_t> used;
    for (const std::string_view route : {"central", "perimeter", "resource"})
    {
        std::vector<std::size_t> candidates;
        for (std::size_t index = 0; index < map.raidLootSlots.size(); ++index)
        {
            if (map.raidLootSlots[index].route == route)
            {
                candidates.push_back(index);
            }
        }
        const std::size_t selectedIndex = candidates[
            random.bounded(static_cast<std::uint32_t>(candidates.size()))];
        selected.push_back(selectedIndex);
        used.insert(selectedIndex);
    }

    const std::size_t target = 6U + random.bounded(4U);
    while (selected.size() < target)
    {
        const std::size_t candidate = random.bounded(
            static_cast<std::uint32_t>(map.raidLootSlots.size()));
        if (used.insert(candidate).second)
        {
            selected.push_back(candidate);
        }
    }
    std::sort(selected.begin(), selected.end());
    return selected;
}

bool blueprintRecoverableInBase(
    const ProfileState &profile,
    const AssetRecord &blueprint)
{
    if (assetIsBaseAccessible(profile, blueprint.instanceId))
        return true;

    const AssetRecord *asset = &blueprint;
    std::set<AssetInstanceId> visited;
    while (asset != nullptr && visited.insert(asset->instanceId).second)
    {
        if (const auto *ground = std::get_if<BaseGroundAssetLocation>(&asset->location))
        {
            return ground->baseSiteDefinitionId ==
                profile.regionalOperations.technologyCore.baseSiteDefinitionId;
        }
        const auto *stored = std::get_if<StoredAssetLocation>(&asset->location);
        if (stored == nullptr ||
            stored->container.kind != ProfileContainerKind::AssetCompartment)
        {
            return false;
        }
        asset = profile.assets.find(stored->container.ownerAssetId);
    }
    return false;
}

std::vector<ProfileContainerId> carriedContainers(
    const ProfileState &profile,
    const ContentRegistry &content,
    EquipmentSlotKind slot)
{
    std::vector<ProfileContainerId> result;
    const auto owner = equippedAsset(profile, slot);
    if (!owner.has_value())
    {
        return result;
    }
    const AssetRecord *asset = profile.assets.find(*owner);
    if (asset == nullptr)
    {
        return result;
    }
    const auto &definition = content.item(asset->definitionId);
    for (std::size_t index = 0;
         index < definition.containerCompartments.size();
         ++index)
    {
        result.push_back(ProfileContainerId::compartment(
            *owner,
            static_cast<std::uint32_t>(index)));
    }
    return result;
}

bool hasStoredChildren(
    const ProfileState &profile,
    AssetInstanceId ownerId) noexcept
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

std::set<AssetInstanceId> assetTreeIds(
    const ProfileState &profile,
    AssetInstanceId rootId)
{
    std::set<AssetInstanceId> result{rootId};
    bool changed = true;
    while (changed)
    {
        changed = false;
        for (const auto &[assetId, asset] : profile.assets.records())
        {
            bool child{};
            if (const auto *stored =
                    std::get_if<StoredAssetLocation>(&asset.location))
            {
                child = stored->container.kind ==
                        ProfileContainerKind::AssetCompartment &&
                    result.contains(stored->container.ownerAssetId);
            }
            else if (const auto *installed =
                         std::get_if<InstalledMagazineLocation>(
                             &asset.location))
            {
                child = result.contains(installed->weaponAssetId);
            }
            if (const auto *component = std::get_if<InstalledWeaponComponentLocation>(&asset.location))
                child = result.contains(component->weaponAssetId);
            if (const auto *device = std::get_if<InstalledHelmetDeviceLocation>(&asset.location))
                child = result.contains(device->helmetAssetId);
            if (const auto *battery = std::get_if<InstalledDeviceBatteryLocation>(&asset.location))
                child = result.contains(battery->deviceAssetId);
            if (const auto *retained = std::get_if<RetainedRaidMagazineLocation>(&asset.location))
                child = result.contains(retained->weaponAssetId);
            if (child && result.insert(assetId).second)
            {
                changed = true;
            }
        }
    }
    return result;
}

// Abnormal Raid rollback removes exactly the generated quantity even when a
// picked stack was merged into a pre-Raid carried stack. Successful extraction
// never calls this helper and preserves the merged stack in place.
bool consumeCollectedLoot(
    ProfileState &profile,
    const RaidLootSnapshot &loot)
{
    std::vector<AssetInstanceId> sources;
    if (const AssetRecord *original = profile.assets.find(loot.assetId);
        original != nullptr && assetIsCarried(profile, loot.assetId) &&
        original->definitionId == loot.definitionId &&
        !original->reliefBatchId.has_value() &&
        !hasStoredChildren(profile, loot.assetId))
    {
        sources.push_back(loot.assetId);
    }
    for (const auto &[id, asset] : profile.assets.records())
    {
        if (id == loot.assetId || !assetIsCarried(profile, id) ||
            asset.definitionId != loot.definitionId ||
            asset.reliefBatchId.has_value() || hasStoredChildren(profile, id))
        {
            continue;
        }
        sources.push_back(id);
    }

    std::uint64_t available{};
    for (AssetInstanceId id : sources)
    {
        available += profile.assets.find(id)->quantity;
    }
    if (available < loot.quantity)
    {
        return false;
    }

    std::uint32_t remaining = loot.quantity;
    for (AssetInstanceId id : sources)
    {
        if (remaining == 0)
        {
            break;
        }
        AssetRecord *asset = profile.assets.findMutable(id);
        const std::uint32_t consumed = std::min(remaining, asset->quantity);
        asset->quantity -= consumed;
        remaining -= consumed;
        if (asset->quantity == 0)
        {
            static_cast<void>(profile.assets.erase(id));
        }
    }
    return true;
}

bool advanceProfileWorldTime(
    ProfileState &profile,
    const ContentRegistry &content,
    std::uint32_t minutes) noexcept
{
    const WorldClockAdvanceResult advanced =
        advanceWorldClock(profile.worldClock, minutes);
    if (advanced.minutesApplied != minutes)
    {
        return false;
    }
    static_cast<void>(synchronizeBaseWorkThrough(profile, content, advanced.minutesApplied));
    return true;
}

void ageLostRaidRecords(ProfileState &profile)
{
    std::vector<std::string> expiredRecordIds;
    for (auto &[recordId, record] : profile.lostRaidRecords)
    {
        if (record.subsequentRaidSettlementCount >=
            kLostRaidRecordRetainedSettlementCount)
        {
            expiredRecordIds.push_back(recordId);
        }
        else
        {
            ++record.subsequentRaidSettlementCount;
        }
    }

    for (const std::string &recordId : expiredRecordIds)
    {
        std::vector<AssetInstanceId> expiredAssets;
        for (const auto &[assetId, asset] : profile.assets.records())
        {
            static_cast<void>(asset);
            const std::optional<std::string> owner =
                lostRaidRecordForAsset(profile, assetId);
            if (owner.has_value() && *owner == recordId)
            {
                expiredAssets.push_back(assetId);
            }
        }
        for (AssetInstanceId assetId : expiredAssets)
        {
            static_cast<void>(profile.assets.erase(assetId));
        }
        profile.lostRaidRecords.erase(recordId);
        forgetRaidFireSupportLostRecord(profile, recordId);
    }
}

std::optional<std::string> createLostRaidRecord(
    ProfileState &profile,
    const ContentRegistry &content,
    const PendingRaidSnapshot &raid,
    RaidResultOutcome outcome)
{
    std::vector<std::pair<AssetInstanceId, EquipmentSlotKind>> roots;
    for (const auto &[assetId, asset] : profile.assets.records())
    {
        if (const auto *equipped =
                std::get_if<EquippedAssetLocation>(&asset.location))
        {
            roots.emplace_back(assetId, equipped->slot);
        }
    }
    if (roots.empty())
    {
        return std::nullopt;
    }

    const MapDefinition &map = content.map(raid.mapDefinitionId);
    LostRaidRecord record{
        raid.settlementId,
        raid.raidId,
        raid.settlementId,
        raid.mapDefinitionId,
        map.operationBriefing.difficulty,
        outcome,
        profile.worldClock.elapsedWorldMinutes,
        0U};
    if (!profile.lostRaidRecords.emplace(record.recordId, record).second)
    {
        return std::nullopt;
    }
    for (const auto &[assetId, slot] : roots)
    {
        profile.assets.findMutable(assetId)->location =
            LostRaidAssetLocation{record.recordId, slot};
    }
    return record.recordId;
}

constexpr float kPursuitPlayerHalfSize = 16.0F;
constexpr float kPursuitPlayerClearance = kPursuitPlayerHalfSize + 2.0F;
constexpr float kPursuitPatrolOffset = 92.0F;
constexpr float kPursuitSearchMargin = 64.0F;

bool samePoint(Vec2 left, Vec2 right) noexcept
{
    return left.x == right.x && left.y == right.y;
}

bool pursuitPointWithin(Vec2 point, ContentRect bounds, Vec2 clearance = {}) noexcept
{
    return point.x >= bounds.position.x + clearance.x &&
        point.y >= bounds.position.y + clearance.y &&
        point.x <= bounds.position.x + bounds.size.x - clearance.x &&
        point.y <= bounds.position.y + bounds.size.y - clearance.y;
}

Vec2 pursuitCentre(ContentRect bounds) noexcept
{
    return {bounds.position.x + bounds.size.x * 0.5F,
        bounds.position.y + bounds.size.y * 0.5F};
}

bool pursuitSegmentClear(Vec2 start, Vec2 finish, Vec2 padding,
                         const RaidGeneratedMapLayout &layout) noexcept
{
    return std::none_of(layout.ballisticBlockers.begin(), layout.ballisticBlockers.end(),
        [&](ContentRect blocker)
        {
            return raidSightSegmentIntersectsRectInterior(start, finish,
                {{blocker.position.x - padding.x, blocker.position.y - padding.y},
                 {blocker.size.x + padding.x * 2.0F, blocker.size.y + padding.y * 2.0F}});
        });
}

// Connecting the clearance corners gives a deterministic path proof for
// the fixed outdoor maps' rectangular blockers.
bool fixedRaidPlayerPaths(const MapDefinition &map, const PendingRaidSnapshot &raid,
                         Vec2 objective, std::optional<Vec2> secondaryObjective)
{
    constexpr Vec2 clearance{kPursuitPlayerClearance, kPursuitPlayerClearance};
    const Vec2 spawnCenter{raid.playerSpawn.x + kPursuitPlayerHalfSize,
        raid.playerSpawn.y + kPursuitPlayerHalfSize};
    std::vector<Vec2> nodes{objective, spawnCenter, pursuitCentre(raid.extractionPoint),
        pursuitCentre(map.highRisk.emergencyExtractionPoint)};
    if (secondaryObjective)
        nodes.push_back(*secondaryObjective);
    const std::size_t required = nodes.size();
    for (const auto &blocker : raid.spatialLayout.ballisticBlockers)
    {
        const Vec2 first{blocker.position.x - clearance.x, blocker.position.y - clearance.y};
        const Vec2 last{blocker.position.x + blocker.size.x + clearance.x,
            blocker.position.y + blocker.size.y + clearance.y};
        for (const Vec2 corner : {first, Vec2{first.x, last.y}, last, Vec2{last.x, first.y}})
            if (pursuitPointWithin(corner, map.walkableBounds, clearance))
                nodes.push_back(corner);
    }
    std::vector<bool> connected(nodes.size());
    std::vector<std::size_t> queue;
    if (!pursuitPointWithin(objective, map.walkableBounds, clearance) ||
        !pursuitSegmentClear(objective, objective, clearance, raid.spatialLayout))
        return false;
    connected[0] = true;
    queue.push_back(0U);
    for (std::size_t first = 0U; first < queue.size(); ++first)
    {
        for (std::size_t next = 0U; next < nodes.size(); ++next)
        {
            if (!connected[next] && pursuitPointWithin(nodes[next], map.walkableBounds, clearance) &&
                pursuitSegmentClear(nodes[queue[first]], nodes[next], clearance, raid.spatialLayout))
            {
                connected[next] = true;
                queue.push_back(next);
            }
        }
    }
    return std::all_of(connected.begin(), connected.begin() + required, [](bool value) { return value; });
}

ContentRect pursuitSearchArea(const MapDefinition &map, const std::array<Vec2, 2> &points) noexcept
{
    const Vec2 low{
        std::max(map.walkableBounds.position.x, std::min(points[0].x, points[1].x) - kPursuitSearchMargin),
        std::max(map.walkableBounds.position.y, std::min(points[0].y, points[1].y) - kPursuitSearchMargin)};
    const Vec2 high{
        std::min(map.walkableBounds.position.x + map.walkableBounds.size.x,
            std::max(points[0].x, points[1].x) + kPursuitSearchMargin),
        std::min(map.walkableBounds.position.y + map.walkableBounds.size.y,
            std::max(points[0].y, points[1].y) + kPursuitSearchMargin)};
    return {low, {high.x - low.x, high.y - low.y}};
}

std::optional<RaidLostWeaponPursuitSnapshot> choosePursuitEncounter(
    const MapDefinition &map, const PendingRaidSnapshot &raid)
{
    std::vector<RaidLostWeaponPursuitSnapshot> eligible;
    for (const auto &enemy : raid.enemies)
    {
        if (enemy.spaceId != outdoorRaidSpaceId() || enemy.torsoArmor || enemy.variant)
            continue;
        const Vec2 centre = pursuitCentre({enemy.position, enemy.size});
        for (const Vec2 direction : {Vec2{kPursuitPatrolOffset, 0.0F}, Vec2{0.0F, kPursuitPatrolOffset}})
        {
            const std::array<Vec2, 2> points{
                Vec2{centre.x - direction.x, centre.y - direction.y},
                Vec2{centre.x + direction.x, centre.y + direction.y}};
            RaidLostWeaponPursuitSnapshot pursuit{
                enemy.position, points, pursuitSearchArea(map, points), points[0], 0U, std::nullopt, false};
            if (raidPursuitGeometryValid(map, raid, pursuit))
                eligible.push_back(pursuit);
        }
    }
    if (eligible.empty())
        return std::nullopt;
    Pcg32 random{raid.seed, 0x70757273756974ULL};
    return eligible[random.bounded(static_cast<std::uint32_t>(eligible.size()))];
}
}

std::optional<AssetInstanceId> selectRaidPursuitWeapon(
    const AssetRegistry &assets, const ContentRegistry &content,
    const LostRaidRecord &record)
{
    if (record.mapDefinitionId != kFieldIntelligenceSourceMapId ||
        record.outcome != RaidResultOutcome::PlayerDead ||
        record.subsequentRaidSettlementCount == 0U ||
        record.subsequentRaidSettlementCount > kLostRaidRecordRetainedSettlementCount)
        return std::nullopt;
    for (const auto slot : {EquipmentSlotKind::PrimaryWeapon, EquipmentSlotKind::SecondaryWeapon})
    {
        for (const auto &[id, asset] : assets.records())
        {
            const auto *lost = std::get_if<LostRaidAssetLocation>(&asset.location);
            if (!lost || lost->recordId != record.recordId || lost->sourceSlot != slot)
                continue;
            const auto &definition = content.item(asset.definitionId);
            if (definition.weaponUse && itemCanEquipInSlot(definition, slot))
                return id;
        }
    }
    return std::nullopt;
}

bool raidPursuitGeometryValid(
    const MapDefinition &map, const PendingRaidSnapshot &raid,
    const RaidLostWeaponPursuitSnapshot &pursuit)
{
    if (map.id != kFieldIntelligenceSourceMapId || map.proceduralOutdoor.enabled ||
        !map.highRisk.enabled)
        return false;
    const RaidEnemySnapshot *carrier{};
    for (const auto &enemy : raid.enemies)
    {
        if (enemy.spaceId != outdoorRaidSpaceId() || !samePoint(enemy.position, pursuit.carrierSpawn))
            continue;
        if (carrier || enemy.torsoArmor || enemy.variant || !enemy.encounterGroupInstanceId.empty())
            return false;
        carrier = &enemy;
    }
    if (!carrier || carrier->size.x < kPursuitPlayerHalfSize * 2.0F ||
        carrier->size.y < kPursuitPlayerHalfSize * 2.0F ||
        !samePoint(pursuit.fallbackSearchPosition, pursuit.patrolPoints[0]) ||
        pursuit.searchArea != pursuitSearchArea(map, pursuit.patrolPoints))
        return false;
    const Vec2 center = pursuitCentre({carrier->position, carrier->size});
    const auto patrol = [&](Vec2 offset)
    {
        return samePoint(pursuit.patrolPoints[0], {center.x - offset.x, center.y - offset.y}) &&
            samePoint(pursuit.patrolPoints[1], {center.x + offset.x, center.y + offset.y});
    };
    if (!patrol({kPursuitPatrolOffset, 0.0F}) && !patrol({0.0F, kPursuitPatrolOffset}))
        return false;
    const Vec2 clearance{carrier->size.x * 0.5F + 2.0F, carrier->size.y * 0.5F + 2.0F};
    const auto waypointLegal = [&](Vec2 point)
    {
        if (!pursuitPointWithin(point, map.walkableBounds, clearance) ||
            !pursuitSegmentClear(center, point, clearance, raid.spatialLayout))
            return false;
        for (const auto bounds : {raid.extractionPoint, map.highRisk.emergencyExtractionPoint,
                                  map.highRisk.conditionalExtractionPoint, map.highRisk.activationControlPoint})
            if (pursuitPointWithin(point, bounds))
                return false;
        return !raid.rescue || !pursuitPointWithin(point, raid.rescue->transferPoint);
    };
    constexpr Vec2 bodyClearance{26.0F, 18.0F};
    return pursuitPointWithin(pursuit.fallbackSearchPosition, map.walkableBounds, bodyClearance) &&
        (pursuitSegmentClear(pursuit.fallbackSearchPosition, pursuit.fallbackSearchPosition,
             bodyClearance, raid.spatialLayout)) &&
        std::all_of(pursuit.patrolPoints.begin(), pursuit.patrolPoints.end(), waypointLegal) &&
        fixedRaidPlayerPaths(map, raid, pursuit.fallbackSearchPosition, pursuit.deathPosition);
}

bool hasFixedRaidResourceOptic(
    const ContentRegistry &content,
    const PendingRaidSnapshot &raid,
    const RaidResourcePointSnapshot &point,
    std::uint32_t localSlot) noexcept
{
    return localSlot == 0U &&
        opticsCompatibleContent(content.contentVersion()) &&
        raid.mapDefinitionId.value() == "map.raid.frontier_exchange" &&
        point.instanceId == "resource_point.frontier.fabrication_stock:0" &&
        point.definitionId == "resource_point.frontier.fabrication_stock" &&
        point.lootTableId.value() == "loot.frontier.fabrication_stock_v1" &&
        !raid.selfRecovery && !raid.outpostRestoration &&
        !raid.baseSiteClearance && !raid.basePerimeterSweep;
}

RaidTravelPreview queryRaidTravel(
    const ProfileState &profile,
    const ContentRegistry &content,
    const MapDefinition &map) noexcept
{
    const RegionalRoutePlan route = queryRegionalRoute(
        profile, content, map.id);
    if (!route.reachable || route.travelMinutes == 0U ||
        route.travelMinutes > std::numeric_limits<std::uint32_t>::max() / 2U)
    {
        return {};
    }
    const std::uint32_t returnMinutes = route.travelMinutes;
    const std::uint32_t failureMinutes = route.travelMinutes * 2U;
    WorldClockState arrivalClock = profile.worldClock;
    static_cast<void>(advanceWorldClock(
        arrivalClock,
        route.travelMinutes));
    WorldClockState extractedClock = arrivalClock;
    static_cast<void>(advanceWorldClock(
        extractedClock,
        returnMinutes));
    WorldClockState failureClock = arrivalClock;
    static_cast<void>(advanceWorldClock(
        failureClock,
        failureMinutes));
    return RaidTravelPreview{
        true,
        route.travelMinutes,
        returnMinutes,
        failureMinutes,
        projectWorldClock(profile.worldClock),
        projectWorldClock(arrivalClock),
        projectWorldClock(extractedClock),
        projectWorldClock(failureClock),
        route.routeIds,
        route.usesOnlineOutpost};
}

bool raidNightRendezvousWindowOpen(const WorldClockProjection &arrival) noexcept
{
    constexpr std::uint64_t firstOpeningDay = 3U;
    constexpr std::uint64_t daysBetweenOpenings = 4U;
    return arrival.day >= firstOpeningDay &&
        (arrival.day - firstOpeningDay) % daysBetweenOpenings == 0U &&
        arrival.hour >= 18U && arrival.hour < 22U;
}

RaidNightRendezvousPreview queryRaidNightRendezvous(
    const ProfileState &profile, const MapDefinition &map, const RaidTravelPreview &travel) noexcept
{
    using Availability = RaidNightRendezvousAvailability;
    if (map.id != kRaidNightRendezvousMapId || !map.nightRendezvous)
        return {};
    if (profile.committedRescues.contains(map.nightRendezvous->id))
        return {Availability::AlreadySecured};
    if (!profile.nightRendezvousUnlocked)
        return {Availability::Locked};
    if (!travel.reachable)
        return {Availability::Unavailable};

    constexpr std::uint64_t firstOpeningDay = 3U;
    constexpr std::uint64_t daysBetweenOpenings = 4U;
    const auto &arrival = travel.arrival;
    if (raidNightRendezvousWindowOpen(arrival))
        return {Availability::Available, arrival.day};
    if (arrival.day < firstOpeningDay)
        return {Availability::Missed, firstOpeningDay};
    const auto phase = (arrival.day - firstOpeningDay) % daysBetweenOpenings;
    if (phase == 0U && arrival.hour < 18U)
        return {Availability::Missed, arrival.day};
    return {Availability::Missed, arrival.day + daysBetweenOpenings - phase};
}

bool raidNightRendezvousPlacementValid(
    const MapDefinition &map, const PendingRaidSnapshot &raid, ContentRect bounds)
{
    if (map.id != kRaidNightRendezvousMapId || raid.mapDefinitionId != map.id ||
        map.proceduralOutdoor.enabled || !map.nightRendezvous ||
        map.nightRendezvous->transferPoint != bounds)
        return false;

    const Vec2 minimum = bounds.position;
    const Vec2 maximum{minimum.x + bounds.size.x, minimum.y + bounds.size.y};
    const auto overlaps = [&](ContentRect other)
    {
        return minimum.x < other.position.x + other.size.x && maximum.x > other.position.x &&
            minimum.y < other.position.y + other.size.y && maximum.y > other.position.y;
    };
    if (!pursuitPointWithin(minimum, map.walkableBounds) ||
        !pursuitPointWithin(maximum, map.walkableBounds) ||
        overlaps(raid.extractionPoint) ||
        overlaps(map.highRisk.emergencyExtractionPoint) ||
        overlaps(map.highRisk.conditionalExtractionPoint) ||
        overlaps(map.highRisk.activationControlPoint) ||
        overlaps(map.highRisk.advancedResourceArea) ||
        overlaps(map.storageCabinet.bounds) ||
        (map.rescue && overlaps(map.rescue->transferPoint)) ||
        std::any_of(raid.spatialLayout.ballisticBlockers.begin(),
                    raid.spatialLayout.ballisticBlockers.end(), overlaps))
        return false;
    const Vec2 center = pursuitCentre(bounds);
    const Vec2 spawn{raid.playerSpawn.x + kPursuitPlayerHalfSize,
                     raid.playerSpawn.y + kPursuitPlayerHalfSize};
    if (pursuitPointWithin(spawn, bounds) ||
        std::any_of(raid.interiors.begin(), raid.interiors.end(), [&](const auto &interior)
        {
            return overlaps(interior.exteriorEntrance) ||
                pursuitPointWithin(interior.exteriorReturn, bounds);
        }))
        return false;
    return fixedRaidPlayerPaths(map, raid, center, std::nullopt);
}

namespace
{
bool nearRaidRect(Vec2 center, ContentRect rect, float radius) noexcept
{
    const float dx = std::max({0.0F, rect.position.x - center.x, center.x - (rect.position.x + rect.size.x)});
    const float dy = std::max({0.0F, rect.position.y - center.y, center.y - (rect.position.y + rect.size.y)});
    return dx * dx + dy * dy <= radius * radius;
}

bool ordinaryBarrelMap(const MapDefinition &map, const PendingRaidSnapshot &raid) noexcept
{
    return raid.mapDefinitionId == map.id && (map.id == kHospitalFloorplanMapId || map.id == kFreightCrateMapId) &&
        !raid.selfRecovery && !raid.outpostRestoration && !raid.baseSiteClearance && !raid.basePerimeterSweep;
}

// Each starting point is an actual door approach or resource socket already reached by the
// generator's path proof. A short clear passage from one of these keeps the barrel accessible.
template<class Visitor>
bool visitBarrelApproaches(const PendingRaidSnapshot &raid, Visitor visitor)
{
    for (const auto &landmark : raid.spatialLayout.landmarks)
    {
        if (landmark.definitionId != "landmark.hospital.transport_depot" &&
            landmark.definitionId != "landmark.frontier.freight_exchange") continue;
        for (const Vec2 socket : landmark.roadSockets)
            if (visitor(socket)) return true;
    }
    for (const auto &point : raid.spatialLayout.resourcePoints)
        if ((point.definitionId == "resource_point.hospital.service_stock" ||
             point.definitionId == "resource_point.frontier.fabrication_stock") &&
            visitor(raidResourcePointLootPosition(point, 0))) return true;
    for (const auto &point : raid.spatialLayout.resourcePoints)
        if (visitor(raidResourcePointLootPosition(point, 0))) return true;
    return false;
}
}

bool validRaidVolatileBarrelPlacement(const MapDefinition &map, const PendingRaidSnapshot &raid, Vec2 center) noexcept
{
    constexpr float clearance = 25.0F;
    constexpr float safe = kRaidVolatileBarrelBlastRadius + kRaidVolatileBarrelRadius;
    if (!ordinaryBarrelMap(map, raid) || !pursuitPointWithin(center, map.walkableBounds, {clearance, clearance}) ||
        nearRaidRect(center, {raid.playerSpawn, {50, 50}}, safe) || nearRaidRect(center, raid.extractionPoint, safe))
        return false;
    if (raid.rescue && (nearRaidRect(center, raid.rescue->transferPoint, safe) ||
        (raid.rescue->escortStart && nearRaidRect(center, {*raid.rescue->escortStart, {}}, safe)))) return false;
    if (raid.fieldIntelligenceTrade && nearRaidRect(center, {raid.fieldIntelligenceTrade->position, {}}, safe)) return false;
    for (const auto &room : raid.interiors)
        if (nearRaidRect(center, room.exteriorEntrance, safe) || nearRaidRect(center, {room.exteriorReturn, {50, 50}}, safe))
            return false;
    if (raid.highRiskCrisis && raid.highRiskCrisis->roadBlockade &&
        nearRaidRect(center, raid.highRiskCrisis->roadBlockade->bounds, clearance)) return false;
    for (const auto &anchor : raid.spatialLayout.anchorPlacements)
    {
        float protectedRadius = clearance;
        switch (anchor.kind)
        {
        case RaidMapAnchorKind::PlayerSpawn:
        case RaidMapAnchorKind::NormalExtraction:
        case RaidMapAnchorKind::EmergencyExtraction:
        case RaidMapAnchorKind::ConditionalExtraction:
        case RaidMapAnchorKind::CredentialExtraction:
        case RaidMapAnchorKind::InteriorEntrance:
        case RaidMapAnchorKind::Rescue:
        case RaidMapAnchorKind::HighRiskControl: protectedRadius = safe; break;
        default: break;
        }
        if (nearRaidRect(center, anchor.bounds, protectedRadius)) return false;
    }
    for (const auto &blocker : raid.spatialLayout.ballisticBlockers)
        if (nearRaidRect(center, blocker, clearance)) return false;
    return visitBarrelApproaches(raid, [&](Vec2 approach) {
        return nearRaidRect(center, {approach, {}}, 740.0F) &&
            pursuitSegmentClear(approach, center, {clearance, clearance}, raid.spatialLayout);
    });
}

std::vector<RaidVolatileBarrelSpawn> selectRaidVolatileBarrels(const MapDefinition &map, const PendingRaidSnapshot &raid)
{
    std::vector<RaidVolatileBarrelSpawn> result;
    if (!ordinaryBarrelMap(map, raid)) return result;
    constexpr std::array<Vec2, 8> directions{{{1,0},{1,1},{0,1},{-1,1},{-1,0},{-1,-1},{0,-1},{1,-1}}};
    Pcg32 layoutRandom{raid.seed, 0x62617272656c7331ULL};
    const auto tryLocation = [&](Vec2 reference)
    {
        const auto first = layoutRandom.bounded(static_cast<std::uint32_t>(directions.size()));
        for (const float step : {208.0F, 320.0F, 496.0F})
            for (std::size_t i = 0; i < directions.size(); ++i)
            {
                const auto direction = directions[(first + i) % directions.size()];
                const Vec2 center{reference.x + direction.x * step, reference.y + direction.y * step};
                if (!result.empty() && nearRaidRect(center, {result.front().center, {}}, 480)) continue;
                if (!validRaidVolatileBarrelPlacement(map, raid, center)) continue;
                if (std::any_of(raid.enemies.begin(), raid.enemies.end(), [&](const auto &enemy) {
                        return enemy.spaceId == outdoorRaidSpaceId() && nearRaidRect(center, {enemy.position, enemy.size}, 32);
                    }) || std::any_of(raid.loot.begin(), raid.loot.end(), [&](const auto &item) {
                        return item.spaceId == outdoorRaidSpaceId() && nearRaidRect(center, {item.position, {}}, 48);
                    })) continue;
                result.push_back({static_cast<std::uint32_t>(result.size() + 1), center});
                return result.size() == 2;
            }
        return false;
    };
    visitBarrelApproaches(raid, tryLocation);
    return result;
}

namespace
{
const RaidLootSnapshot *selectFieldClueReward(const MapDefinition &map, const PendingRaidSnapshot &raid)
{
    if (raid.mapDefinitionId != kFieldIntelligenceSourceMapId || map.id != raid.mapDefinitionId ||
        map.proceduralOutdoor.enabled || !raid.fieldIntelligenceTrade || raid.selfRecovery ||
        raid.outpostRestoration || raid.baseSiteClearance || raid.basePerimeterSweep ||
        raid.nightRendezvous || raid.loot.empty())
        return {};

    // The two scavengers have already received their rolls. Rotate among the remaining
    // frozen slots without consuming randomness or changing any item, position or identity.
    const auto first = static_cast<std::size_t>(raid.seed % raid.loot.size());
    for (std::size_t i = 0; i < raid.loot.size(); ++i)
    {
        const auto &loot = raid.loot[(first + i) % raid.loot.size()];
        if (!loot.assetId || !loot.quantity || loot.requiresHighRisk || loot.spaceId != outdoorRaidSpaceId() ||
            loot.slotIndex >= map.raidLootSlots.size() || loot.corpseContainerAssetId || loot.sceneContainerAssetId ||
            loot.definitionId == kFieldIntelligenceDocumentId || loot.definitionId == kFreightCrateKeyId ||
            !samePoint(loot.position, map.raidLootSlots[loot.slotIndex].position))
            continue;
        constexpr float clearance = 24.0F;
        const Vec2 point = loot.position;
        if (nearRaidRect(point, raid.extractionPoint, clearance) ||
            nearRaidRect(point, {raid.playerSpawn, {kPursuitPlayerHalfSize * 2, kPursuitPlayerHalfSize * 2}}, clearance) ||
            nearRaidRect(point, map.highRisk.emergencyExtractionPoint, clearance) ||
            nearRaidRect(point, map.highRisk.conditionalExtractionPoint, clearance) ||
            nearRaidRect(point, map.highRisk.activationControlPoint, clearance) ||
            nearRaidRect(point, {raid.fieldIntelligenceTrade->position, {}}, clearance) ||
            (raid.rescue && nearRaidRect(point, raid.rescue->transferPoint, clearance)))
            continue;
        constexpr Vec2 bodyClearance{kPursuitPlayerClearance, kPursuitPlayerClearance};
        if (pursuitPointWithin(point, map.walkableBounds, bodyClearance) &&
            pursuitSegmentClear(point, point, bodyClearance, raid.spatialLayout))
            return &loot;
    }
    return {};
}
}

bool validRaidFieldClueCache(const MapDefinition &map, const PendingRaidSnapshot &raid)
{
    if (!raid.fieldClueCache || !raid.fieldClueCache->rewardAssetId)
        return false;
    const auto *expected = selectFieldClueReward(map, raid);
    return expected && raid.fieldClueCache->rewardAssetId == expected->assetId;
}

namespace
{
std::optional<Vec2> scavengerRetreatPoint(const MapDefinition &map, const PendingRaidSnapshot &raid,
    const RaidArmedScavengerSnapshot &actor) noexcept
{
    if (map.id != kFieldIntelligenceSourceMapId || raid.mapDefinitionId != map.id || map.proceduralOutdoor.enabled ||
        !raid.fieldIntelligenceTrade || raid.selfRecovery || raid.outpostRestoration || raid.baseSiteClearance ||
        raid.basePerimeterSweep || raid.nightRendezvous || raid.fireSupport)
        return {};
    const bool west = actor.sourceEnemyId == "riverside-scavenger:0";
    if (!west && actor.sourceEnemyId != "riverside-scavenger:1") return {};
    const std::size_t ordinal = west ? 0 : 1;
    if (raid.enemies.size() <= ordinal) return {};
    const auto &spawn = raid.enemies[ordinal];
    if (spawn.sourceEnemyId != actor.sourceEnemyId || spawn.spaceId != outdoorRaidSpaceId()) return {};
    const Vec2 origin = pursuitCentre({spawn.position, spawn.size});
    const Vec2 clearance{spawn.size.x * 0.5F + 2, spawn.size.y * 0.5F + 2};
    const auto &bounds = map.walkableBounds;
    const bool north = origin.y < raid.fieldIntelligenceTrade->position.y;
    const Vec2 exit{
        west ? bounds.position.x + clearance.x + 2 : bounds.position.x + bounds.size.x - clearance.x - 2,
        north ? bounds.position.y + clearance.y + 48.0F + static_cast<float>(raid.seed % 3) * 24.0F
              : bounds.position.y + bounds.size.y - clearance.y - 2};
    // Both sides of the bus have a foot-width clear lane to the outer street.
    // Prove the two legs with this actor's entire body before exposing the route.
    const Vec2 corner{exit.x, origin.y};
    if (!pursuitPointWithin(origin, bounds, clearance) || !pursuitPointWithin(exit, bounds, clearance) ||
        !pursuitSegmentClear(origin, corner, clearance, raid.spatialLayout) ||
        !pursuitSegmentClear(corner, exit, clearance, raid.spatialLayout) ||
        nearRaidRect(exit, raid.extractionPoint, std::max(clearance.x, clearance.y)))
        return {};
    return exit;
}
}

bool validRaidScavengerRetreatPoint(const MapDefinition &map, const PendingRaidSnapshot &raid,
    const RaidArmedScavengerSnapshot &actor, Vec2 point) noexcept
{
    const auto expected = scavengerRetreatPoint(map, raid, actor);
    return expected && samePoint(point, *expected);
}

DeployReceipt executeDeploy(
    ProfileState &profile,
    const ContentRegistry &content,
    const DeployCommand &command,
    const CommandContext &context,
    const RaidDeploymentProgressCallback &progress)
{
    if (context.transactionId.empty() || command.raidId.empty() ||
        command.settlementId.empty() || command.seed == 0 ||
        command.mapDefinitionId.value().empty())
    {
        return deployFailure(
            RaidLifecycleError::InvalidCommand,
            "Deploy command is invalid",
            profile.revision);
    }
    if (profile.committedTransactions.contains(context.transactionId))
    {
        return {true, true, RaidLifecycleError::None, {}, profile.revision};
    }
    if (context.expectedRevision != profile.revision)
    {
        return deployFailure(
            RaidLifecycleError::StaleRevision,
            "profile revision is stale",
            profile.revision);
    }
    if (profile.pendingRaid.has_value())
    {
        return deployFailure(
            RaidLifecycleError::RaidAlreadyPending,
            "a Raid is already pending",
            profile.revision);
    }
    const auto &effects=profile.basePlayerEffects;
    if(profile.baseReloadRecovery || (effects && (effects->grenade.flight || effects->grenade.fuse || effects->grenade.explosion || effects->noiseDecoy.flight || effects->noiseDecoy.source)))
        return deployFailure(RaidLifecycleError::InvalidCommand,"Finish the Base player action before deploying",profile.revision);
    if (!profile.homeFounding.established || !homeTownExpeditionReady(profile))
        return deployFailure(RaidLifecycleError::InvalidCommand,
            "Establish your main base before deploying", profile.revision);
    if (profile.baseSiege.warningActive || profile.activeBaseDefense)
    {
        return deployFailure(
            RaidLifecycleError::InvalidCommand,
            "resolve the Base siege warning before deploying",
            profile.revision);
    }
    if (profile.revision == std::numeric_limits<ProfileRevision>::max())
    {
        return deployFailure(
            RaidLifecycleError::RevisionOverflow,
            "profile revision cannot advance",
            profile.revision);
    }

    ProfileState candidate = profile;
    candidate.basePlayerEffects.reset();
    const MapDefinition *map{};
    try
    {
        map = &content.map(command.mapDefinitionId);
    }
    catch (...)
    {
        return deployFailure(
            RaidLifecycleError::InvalidCommand,
            "Deploy map does not exist",
            profile.revision);
    }
    if (map->spawnExtractionPairs.size() != 3 ||
        map->raidEnemyDeploymentIds.size() != 3 ||
        map->raidLootSlots.size() < 9)
    {
        return deployFailure(
            RaidLifecycleError::InvalidCommand,
            "Deploy map has no validated Alpha configuration",
            profile.revision);
    }
    reportRaidDeploymentProgress(
        progress, 0.16F, RaidDeploymentProgressStage::PreparingSnapshot);

    const std::size_t regionalMissionCount =
        static_cast<std::size_t>(command.selfRecoveryRecordId.has_value()) +
        static_cast<std::size_t>(command.outpostRestorationId.has_value()) +
        static_cast<std::size_t>(command.baseSiteClearanceId.has_value()) +
        static_cast<std::size_t>(command.basePerimeterSweepId.has_value());
    if (regionalMissionCount > 1U)
    {
        return deployFailure(
            RaidLifecycleError::InvalidCommand,
            "regional mission modes cannot be combined",
            profile.revision);
    }
    if ((command.fireSupport || !command.squad.empty() || command.specialistRescue) && regionalMissionCount != 0U)
        return deployFailure(RaidLifecycleError::InvalidCommand,
            "FIRE SUPPORT REQUIRES AN ELIGIBLE ORDINARY RAID", profile.revision);

    if (command.specialistRescue && (!supportsRaidFireSupportContent(content.contentVersion()) ||
        !map->rescue || !canRecruitRaidSpecialist(profile,map->id,*command.specialistRescue)))
        return deployFailure(RaidLifecycleError::InvalidCommand,"specialist rescue unavailable",profile.revision);

    // Regional recovery and settlement missions retain their published outdoor geometry.
    std::optional<MapDefinition> historicalHospital;
    if (map->id == kHospitalFloorplanMapId &&
        isHospitalHybridLayoutVersion(map->proceduralOutdoor.layoutVersion) &&
        (regionalMissionCount != 0U || !supportsHospitalHybridOutdoorContent(content.contentVersion())))
    {
        historicalHospital.emplace(*map);
        historicalHospital->proceduralOutdoor.layoutVersion = kHospitalLegacyOutdoorLayoutVersion;
        std::erase_if(historicalHospital->interiors, [](const auto &space) { return space.id == kHospitalDepotSpaceId; });
        map = &*historicalHospital;
    }

    std::optional<RegionalOutpostRestorationSnapshot> outpostRestoration;
    if (command.outpostRestorationId.has_value())
    {
        try
        {
            const RegionalOutpostDefinition &definition =
                content.regionalOutpost(*command.outpostRestorationId);
            const auto state = candidate.regionalOperations.outposts.find(
                definition.id);
            if (definition.restorationMapDefinitionId !=
                    command.mapDefinitionId ||
                state == candidate.regionalOperations.outposts.end() ||
                !state->second.unlocked || !state->second.established ||
                !state->second.disrupted ||
                assignedRegionalOutpostStaff(state->second) !=
                    definition.requiredStaff)
            {
                return deployFailure(
                    RaidLifecycleError::InvalidCommand,
                    "outpost restoration deployment is unavailable",
                    profile.revision);
            }
            outpostRestoration = RegionalOutpostRestorationSnapshot{
                definition.id,
                false};
        }
        catch (...)
        {
            return deployFailure(
                RaidLifecycleError::InvalidCommand,
                "outpost restoration definition does not exist",
                profile.revision);
        }
    }
    std::optional<RegionalBaseSiteClearanceSnapshot> baseSiteClearance;
    if (command.baseSiteClearanceId.has_value())
    {
        const RegionalBaseSiteClearancePlan plan =
            queryRegionalBaseSiteClearance(
                candidate, content, *command.baseSiteClearanceId);
        if (!plan.canDeploy || plan.mapDefinitionId != command.mapDefinitionId)
        {
            return deployFailure(
                RaidLifecycleError::InvalidCommand,
                plan.message.empty()
                    ? "Base site clearance deployment is unavailable"
                    : plan.message,
                profile.revision);
        }
        baseSiteClearance = RegionalBaseSiteClearanceSnapshot{
            *command.baseSiteClearanceId,
            false};
    }
    std::optional<BasePerimeterSweepSnapshot> basePerimeterSweep;
    if (command.basePerimeterSweepId.has_value())
    {
        const BasePerimeterSweepPlan plan = queryBasePerimeterSweep(
            candidate, content);
        if (!plan.canDeploy ||
            plan.baseSiteDefinitionId != *command.basePerimeterSweepId ||
            plan.mapDefinitionId != command.mapDefinitionId)
        {
            return deployFailure(
                RaidLifecycleError::InvalidCommand,
                plan.message.empty()
                    ? "Base perimeter sweep deployment is unavailable"
                    : plan.message,
                profile.revision);
        }
        basePerimeterSweep = BasePerimeterSweepSnapshot{
            plan.baseSiteDefinitionId,
            plan.threatReductionUnits,
            false};
    }
    const RaidTravelPreview travel = queryRaidTravel(
        candidate, content, *map);
    if (!travel.reachable)
    {
        return deployFailure(
            RaidLifecycleError::InvalidCommand,
            "Deploy destination has no active regional route",
            profile.revision);
    }

    std::optional<LostRaidRecord> selfRecoveryRecord;
    std::vector<std::pair<AssetInstanceId, EquipmentSlotKind>>
        selfRecoveryRoots;
    if (command.selfRecoveryRecordId.has_value())
    {
        const auto record = candidate.lostRaidRecords.find(
            *command.selfRecoveryRecordId);
        if (command.selfRecoveryRecordId->empty() ||
            record == candidate.lostRaidRecords.end() ||
            record->second.mapDefinitionId != command.mapDefinitionId)
        {
            return deployFailure(
                RaidLifecycleError::InvalidCommand,
                "self-recovery record is unavailable on this map",
                profile.revision);
        }
        selfRecoveryRecord = record->second;
        for (const auto &[assetId, asset] : candidate.assets.records())
        {
            const auto *lost =
                std::get_if<LostRaidAssetLocation>(&asset.location);
            if (lost != nullptr && lost->recordId == record->first)
            {
                selfRecoveryRoots.emplace_back(assetId, lost->sourceSlot);
            }
        }
        if (selfRecoveryRoots.empty())
        {
            return deployFailure(
                RaidLifecycleError::InvalidProfile,
                "self-recovery record has no owned roots",
                profile.revision);
        }
    }

    for (std::size_t index = 0;
         index < kRaidIntelligenceCategoryCount;
         ++index)
    {
        if (!command.intelligence.selected[index])
        {
            continue;
        }
        const auto found = candidate.raidIntelligence.counts.find(
            command.mapDefinitionId);
        if (found == candidate.raidIntelligence.counts.end() ||
            found->second[index] == 0U)
        {
            return deployFailure(
                RaidLifecycleError::InsufficientIntelligence,
                "selected Raid intelligence is unavailable",
                profile.revision);
        }
    }

    Pcg32 configurationRandom{command.seed, 0x6d61702d636f6e66ULL};
    Pcg32 lootRandom{command.seed, 0x6c6f6f742d726169ULL};
    Pcg32 resourcePointRandom{command.seed, 0x7265736f75726365ULL};
    Pcg32 resourceLootRandom{command.seed, 0x7265732d6c6f6f74ULL};
    Pcg32 enemyPopulationRandom{command.seed, 0x656e656d792d706fULL};
    Pcg32 encounterRandom{command.seed, 0x656e636f756e7465ULL};
    Pcg32 crisisRandom{command.seed, 0x6372697369732d76ULL};
    Pcg32 advancedLootRandom{command.seed, 0x686967682d6c6f6fULL};
    Pcg32 interiorLootRandom{command.seed, 0x696e746572696f72ULL};
    const std::size_t pairIndex = configurationRandom.bounded(3U);
    const std::size_t deploymentIndex = configurationRandom.bounded(3U);
    const auto &pair = map->spawnExtractionPairs[pairIndex];
    const auto &deployment = content.enemyDeployment(
        map->raidEnemyDeploymentIds[deploymentIndex]);
    const bool resourceEcologyRules = map->proceduralOutdoor.enabled &&
        map->proceduralOutdoor.layoutVersion >= 4U;
    const bool encounterEcologyRules = resourceEcologyRules &&
        !map->proceduralOutdoor.encounterArchetypes.empty();
    const bool highRiskCrisisRules = encounterEcologyRules &&
        !map->highRisk.crises.empty();
    const HighRiskCrisisDefinition *highRiskCrisis = highRiskCrisisRules
        ? &map->highRisk.crises[crisisRandom.bounded(
              static_cast<std::uint32_t>(map->highRisk.crises.size()))]
        : nullptr;
    std::vector<FrozenResourcePointRequest> resourcePointRequests;
    std::size_t regularLootSlotCount{};
    if (resourceEcologyRules)
    {
        for (const RaidResourcePointArchetypeDefinition &archetype :
             map->proceduralOutdoor.resourcePointArchetypes)
        {
            const std::uint32_t count = archetype.minimumInstances +
                resourcePointRandom.bounded(
                    archetype.maximumInstances -
                        archetype.minimumInstances + 1U);
            for (std::uint32_t ordinal{}; ordinal < count; ++ordinal)
            {
                resourcePointRequests.push_back({
                    archetype.id + ":" + std::to_string(ordinal),
                    &archetype});
                regularLootSlotCount += raidResourcePointCapacity(map->proceduralOutdoor.layoutVersion,
                    archetype, resourcePointRequests.back().instanceId);
            }
        }
    }
    else
    {
        regularLootSlotCount = map->raidLootSlots.size();
    }

    PendingRaidSnapshot snapshot;
    snapshot.firstBatchItemSources = content.contentVersion() == kGunsmithFirstBatchContentVersion;
    snapshot.wishFocus = freezeBaseWishFocus(candidate, content);
    snapshot.raidId = command.raidId;
    snapshot.settlementId = command.settlementId;
    snapshot.backpackRecoveryEnabled = regionalMissionCount == 0U &&
        supportsRaidBackpackRecoveryContent(content.contentVersion());
    snapshot.freightBreachEnabled = regionalMissionCount == 0U &&
        command.mapDefinitionId == kFreightCrateMapId &&
        supportsFreightBreachContent(content.contentVersion());
    snapshot.hospitalMedicalReserveEnabled = regionalMissionCount == 0U &&
        command.mapDefinitionId == kHospitalFloorplanMapId &&
        supportsHospitalMedicalReserveContent(content.contentVersion());
    const bool hospitalFractureRules = regionalMissionCount == 0U &&
        command.mapDefinitionId == kHospitalFloorplanMapId &&
        supportsRaidFractureContent(content.contentVersion());
    if (regionalMissionCount == 0U && !map->fieldIntelligenceTradePositions.empty())
    {
        Pcg32 tradeRandom{command.seed, 0x6669656c642d7472ULL};
        const auto positionIndex = tradeRandom.bounded(
            static_cast<std::uint32_t>(map->fieldIntelligenceTradePositions.size()));
        const auto extraCategory = tradeRandom.bounded(2U) == 0U
            ? RaidIntelligenceCategory::Resource : RaidIntelligenceCategory::Enemy;
        snapshot.fieldIntelligenceTrade = RaidFieldIntelligenceTrade{
            map->fieldIntelligenceTradePositions[positionIndex], extraCategory};
    }
    if (snapshot.backpackRecoveryEnabled || command.fireSupport || !command.squad.empty())
        snapshot.startingAssets = profile.assets;
    const bool corpseTrial = command.mapDefinitionId == MapDefinitionId{"map.raid.frontier_exchange"} &&
        std::any_of(map->proceduralOutdoor.encounterArchetypes.begin(), map->proceduralOutdoor.encounterArchetypes.end(),
            [](const auto &group) { return group.id == "encounter.frontier.resource_guard" && group.armoredMemberDefinition.has_value(); });
    const bool runnerEcologyRules = regionalMissionCount == 0U && corpseTrial && highRiskCrisisRules &&
        runnerCompatibleContent(content.contentVersion()) &&
        std::any_of(map->proceduralOutdoor.encounterArchetypes.begin(), map->proceduralOutdoor.encounterArchetypes.end(),
            [](const auto &group) { return group.id == "encounter.frontier.route_ambush" && group.runnerMemberDefinition.has_value(); });
    snapshot.rulesVersion = runnerEcologyRules ? std::string{kRaidRunnerRulesVersion} : highRiskCrisisRules
        ? (corpseTrial
            ? std::string{kRaidCorpseRulesVersion} : "content-beta-loot-economy-29")
        : encounterEcologyRules
        ? "procedural-frontier-loot-identity-27"
        : resourceEcologyRules
        ? "procedural-frontier-resource-ecology-24"
        : map->proceduralOutdoor.enabled &&
              map->proceduralOutdoor.layoutVersion >= 3U
        ? "procedural-frontier-district-layout-22"
        : "procedural-playable-outdoor-layout-21";
    snapshot.mapDefinitionId = command.mapDefinitionId;
    snapshot.seed = command.seed;
    snapshot.spawnExtractionPairId = pair.id;
    snapshot.enemyDeploymentId = deployment.id;
    snapshot.playerSpawn = pair.playerSpawn;
    snapshot.extractionPoint = pair.extractionPoint;
    snapshot.startingHealth = candidate.currentHealth;
    snapshot.startingMedicalStatus = candidate.medicalStatus;
    snapshot.intelligence = command.intelligence;
    snapshot.travel = RaidTravelSnapshot{
        travel.outboundMinutes,
        travel.returnMinutes,
        travel.failureRegroupMinutes,
        candidate.worldClock,
        candidate.baseResources,
        candidate.basePriority,
        candidate.baseMorale,
        candidate.baseCommunityEvent,
        candidate.baseConstruction,
        candidate.baseWorkforce,
        candidate.basePopulation.bedCapacity,
        candidate.basePopulation.injuredResidents,
        candidate.basePopulation.injuredByProfession,
        candidate.residentMedical,
        candidate.raidIntelligence};
    snapshot.travel.routeIds = travel.routeIds;
    snapshot.travel.startingRegionalOperations =
        candidate.regionalOperations;
    snapshot.travel.startingBaseSiege = candidate.baseSiege;
    snapshot.travel.startingEmergencyPower = candidate.emergencyPower;
    if (candidate.baseManufacturing.activeOrder)
        snapshot.travel.startingManufacturingPowerBonusMinutes =
            candidate.baseManufacturing.activeOrder->emergencyPowerBonusMinutes;
    snapshot.outpostRestoration = std::move(outpostRestoration);
    snapshot.baseSiteClearance = std::move(baseSiteClearance);
    snapshot.basePerimeterSweep = std::move(basePerimeterSweep);
    if (regionalMissionCount == 0U && map->credentialExtraction)
    {
        snapshot.credentialExtraction = RaidCredentialExtractionSnapshot{
            *map->credentialExtraction,
            candidate.raidExtractionPermissions.contains(
                map->credentialExtraction->permissionId),
            false,
            std::string{kRaidCredentialExtractionRulesVersion}};
    }
    for (std::size_t index = 0;
         index < kRaidIntelligenceCategoryCount;
         ++index)
    {
        if (command.intelligence.selected[index])
        {
            --candidate.raidIntelligence.counts[command.mapDefinitionId][index];
        }
    }
    if (const auto found = candidate.raidIntelligence.counts.find(
            command.mapDefinitionId);
        found != candidate.raidIntelligence.counts.end() &&
        found->second == std::array<std::uint32_t,
                                    kRaidIntelligenceCategoryCount>{})
    {
        candidate.raidIntelligence.counts.erase(found);
    }
    snapshot.specialistRescue = command.specialistRescue;
    if (regionalMissionCount == 0U && !snapshot.specialistRescue)
        snapshot.fireSupportReplacementSource = readyRaidFireSupportReplacement(candidate, content, command.mapDefinitionId);
    if (map->rescue.has_value() &&
        (map->rescue->id != kHospitalMedicalRescueId || snapshot.hospitalMedicalReserveEnabled) &&
        (!candidate.committedRescues.contains(map->rescue->id) || snapshot.fireSupportReplacementSource || snapshot.specialistRescue))
    {
        snapshot.rescue = RaidRescueSnapshot{
            map->rescue->id,
            map->rescue->subjectKind,
            map->rescue->transferPoint,
            map->rescue->interactionDurationSeconds,
            map->rescue->ordinaryResidentCount,
            map->rescue->injuredResidentCount,
            map->rescue->profession,
            false};
    }
    const bool hospitalDepot = map->id == kHospitalFloorplanMapId &&
        map->proceduralOutdoor.layoutVersion == kHospitalLandmarkInteriorLayoutVersion;
    const std::size_t outdoorEnemyTarget = resourceEcologyRules
        ? static_cast<std::size_t>(
              map->proceduralOutdoor.minimumInitialEnemies +
              enemyPopulationRandom.bounded(
                  map->proceduralOutdoor.maximumInitialEnemies -
                      map->proceduralOutdoor.minimumInitialEnemies + 1U)) - (hospitalDepot ? 1U : 0U)
        : deployment.enemies.size();
    if (encounterEcologyRules)
    {
        std::vector<const RaidEncounterArchetypeDefinition *> groups;
        for (const RaidEncounterArchetypeDefinition &archetype :
             map->proceduralOutdoor.encounterArchetypes)
        {
            const std::uint32_t count = archetype.minimumGroups +
                encounterRandom.bounded(
                    archetype.maximumGroups - archetype.minimumGroups + 1U);
            for (std::uint32_t ordinal{}; ordinal < count; ++ordinal)
                groups.push_back(&archetype);
        }
        const auto maximumCapacity = [&groups]()
        {
            return std::accumulate(
                groups.begin(), groups.end(), std::size_t{},
                [](std::size_t total,
                   const RaidEncounterArchetypeDefinition *archetype)
                { return total + archetype->maximumMembers; });
        };
        while (maximumCapacity() < outdoorEnemyTarget)
        {
            std::vector<const RaidEncounterArchetypeDefinition *> candidates;
            for (const RaidEncounterArchetypeDefinition &archetype :
                 map->proceduralOutdoor.encounterArchetypes)
            {
                const std::size_t count = static_cast<std::size_t>(
                    std::count(groups.begin(), groups.end(), &archetype));
                if (count < archetype.maximumGroups)
                    candidates.push_back(&archetype);
            }
            if (candidates.empty())
            {
                return deployFailure(
                    RaidLifecycleError::InvalidCommand,
                    "encounter content cannot hold the enemy population",
                    profile.revision);
            }
            groups.push_back(candidates[encounterRandom.bounded(
                static_cast<std::uint32_t>(candidates.size()))]);
        }
        std::vector<std::uint32_t> memberCounts;
        memberCounts.reserve(groups.size());
        std::size_t assigned{};
        for (const RaidEncounterArchetypeDefinition *archetype : groups)
        {
            memberCounts.push_back(archetype->minimumMembers);
            assigned += archetype->minimumMembers;
        }
        if (assigned > outdoorEnemyTarget)
        {
            return deployFailure(
                RaidLifecycleError::InvalidCommand,
                "encounter content exceeds the enemy population",
                profile.revision);
        }
        while (assigned < outdoorEnemyTarget)
        {
            std::vector<std::size_t> candidates;
            for (std::size_t index{}; index < groups.size(); ++index)
            {
                if (memberCounts[index] < groups[index]->maximumMembers)
                    candidates.push_back(index);
            }
            if (candidates.empty())
            {
                return deployFailure(
                    RaidLifecycleError::InvalidCommand,
                    "encounter content cannot distribute the enemy population",
                    profile.revision);
            }
            const std::size_t selected = candidates[encounterRandom.bounded(
                static_cast<std::uint32_t>(candidates.size()))];
            ++memberCounts[selected];
            ++assigned;
        }
        snapshot.encounterGroups.reserve(groups.size());
        for (std::size_t groupIndex{}; groupIndex < groups.size(); ++groupIndex)
        {
            const RaidEncounterArchetypeDefinition &archetype =
                *groups[groupIndex];
            RaidEncounterGroupSnapshot group;
            group.instanceId = archetype.id + ":" +
                std::to_string(groupIndex);
            group.definitionId = archetype.id;
            group.kind = archetype.kind;
            group.activationDistance = archetype.activationDistance;
            for (std::uint32_t member{}; member < memberCounts[groupIndex];
                 ++member)
            {
                const std::size_t enemyIndex = snapshot.enemies.size();
                const EnemySpawnDefinition &enemy = deployment.enemies[
                    enemyIndex % deployment.enemies.size()];
                snapshot.enemies.push_back(RaidEnemySnapshot{
                    enemy.position,
                    enemy.size,
                    enemy.maximumHealth,
                    outdoorRaidSpaceId(),
                    group.instanceId});
                if (member == 0 && archetype.armoredMemberDefinition)
                    snapshot.enemies.back().torsoArmor = content.enemyCombatDefinition(*archetype.armoredMemberDefinition).torsoArmor;
                group.memberEnemyIndices.push_back(
                    static_cast<std::uint32_t>(enemyIndex));
            }
            snapshot.encounterGroups.push_back(std::move(group));
        }
    }
    else
    {
        for (std::size_t index{}; index < outdoorEnemyTarget; ++index)
        {
            const EnemySpawnDefinition &enemy =
                deployment.enemies[index % deployment.enemies.size()];
            snapshot.enemies.push_back(RaidEnemySnapshot{
                enemy.position, enemy.size, enemy.maximumHealth});
        }
    }
    bool hospitalLungePlaced{};
    for (std::size_t interiorIndex{};
         interiorIndex < map->interiors.size(); ++interiorIndex)
    {
        const RaidInteriorDefinition &interior =
            map->interiors[interiorIndex];
        RaidInteriorSnapshot frozen;
        frozen.id = interior.id;
        frozen.displayName = interior.displayName;
        frozen.layoutKnown =
            candidate.raidInteriorIntelligence.knows(interior.id);
        frozen.worldSize = interior.worldSize;
        frozen.exteriorEntrance = interior.exteriorEntrance;
        frozen.exteriorReturn = interior.exteriorReturn;
        frozen.interiorSpawn = interior.interiorSpawn;
        frozen.interiorExit = interior.interiorExit;
        frozen.ballisticBlockers.reserve(
            interior.ballisticBlockers.size());
        for (const BallisticBlockerDefinition &blocker :
             interior.ballisticBlockers)
        {
            frozen.ballisticBlockers.push_back(blocker.bounds);
        }
        snapshot.interiors.push_back(std::move(frozen));
        for (const EnemySpawnDefinition &enemy : interior.enemies)
        {
            snapshot.enemies.push_back(RaidEnemySnapshot{
                enemy.position,
                enemy.size,
                enemy.maximumHealth,
                interior.id});
            if (hospitalFractureRules && interior.id == kHospitalFloorplanSpaceId &&
                enemy.position.x == kHospitalLowLungeSpawnPosition.x &&
                enemy.position.y == kHospitalLowLungeSpawnPosition.y)
            {
                const auto &definition = content.enemyCombatDefinition(kHospitalLowLungeEnemyId);
                if (hospitalLungePlaced || !definition.movement ||
                    !validEnemyVariantVitals({EnemyVariantKind::LowLunge, *definition.movement},
                        definition.maximumHealth, definition.torsoArmor))
                    return deployFailure(RaidLifecycleError::InvalidProfile,
                        "hospital low-lunge encounter is invalid", profile.revision);
                snapshot.enemies.back().maximumHealth = definition.maximumHealth;
                snapshot.enemies.back().variant =
                    EnemyVariantSnapshot{EnemyVariantKind::LowLunge, *definition.movement};
                hospitalLungePlaced = true;
            }
        }
    }
    if (hospitalFractureRules && !hospitalLungePlaced)
        return deployFailure(RaidLifecycleError::InvalidProfile,
            "hospital low-lunge spawn is missing", profile.revision);
    for (EquipmentSlotKind slot : {
             EquipmentSlotKind::PrimaryWeapon,
             EquipmentSlotKind::SecondaryWeapon,
             EquipmentSlotKind::Sidearm,
             EquipmentSlotKind::ChestRig,
             EquipmentSlotKind::Backpack,
             EquipmentSlotKind::Helmet,
             EquipmentSlotKind::BodyArmor,
             EquipmentSlotKind::QuickMelee})
    {
        if (const auto root = equippedAsset(candidate, slot))
        {
            snapshot.carriedRootAssetIds.push_back(*root);
        }
    }

    const LootTableDefinition &lootTable =
        content.lootTable(map->raidLootTableId);
    const bool freightAccessRules = regionalMissionCount == 0U &&
        crossMapFreightCompatibleContent(content.contentVersion());
    const bool freightKeySource = freightAccessRules && map->id == kFreightKeySourceMapId;
    const auto &workshop = candidate.baseManufacturing;
    const bool blueprintSource = regionalMissionCount == 0U &&
        supportsArmorReadinessContent(content.contentVersion()) &&
        map->id == kArmorRepairBlueprintMapId &&
        !workshop.armorRepairRecipeUnlocked &&
        (!workshop.activeOrder || workshop.activeOrder->recipeDefinitionId != kArmorRepairResearchId) &&
        std::none_of(candidate.assets.records().begin(), candidate.assets.records().end(),
            [&candidate](const auto &entry) {
                const auto &asset = entry.second;
                return asset.definitionId == kArmorRepairBlueprintId &&
                    blueprintRecoverableInBase(candidate, asset);
            });
    bool blueprintPlaced = false;
    bool intelligenceDocumentPlaced = false;
    if (!resourceEcologyRules)
    {
        for (const std::size_t slotIndex : selectLootSlots(*map, lootRandom))
        {
            const LootContentEntry &entry = rollLoot(lootTable, lootRandom);
            const std::uint32_t range =
                entry.maximumQuantity - entry.minimumQuantity + 1U;
            const auto &slot = map->raidLootSlots[slotIndex];
            std::uint32_t quantity = entry.minimumQuantity +
                lootRandom.bounded(range);
            // Replace the first selected slot of the corresponding route
            // after drawing both item and quantity from the original stream.
            const bool freightKeySlot = freightKeySource && slot.route == "central" &&
                !snapshot.freightKeyLootSlotId;
            const bool blueprintSlot = blueprintSource && !blueprintPlaced &&
                slot.route == "resource";
            const bool intelligenceDocumentSlot = snapshot.fieldIntelligenceTrade &&
                !intelligenceDocumentPlaced && slot.route == "resource";
            const ItemDefinitionId &item = freightKeySlot ? kFreightCrateKeyId
                : blueprintSlot ? kArmorRepairBlueprintId
                : intelligenceDocumentSlot ? kFieldIntelligenceDocumentId : entry.itemDefinitionId;
            if (freightKeySlot || blueprintSlot || intelligenceDocumentSlot)
                quantity = 1U;
            if (freightKeySlot)
                snapshot.freightKeyLootSlotId = slot.id;
            if (blueprintSlot)
                blueprintPlaced = true;
            if (intelligenceDocumentSlot)
                intelligenceDocumentPlaced = true;
            const AssetInstanceId assetId = candidate.assets.create(
                content.item(item),
                RaidGroundAssetLocation{
                    command.raidId,
                    static_cast<std::uint32_t>(slotIndex)},
                quantity);
            snapshot.loot.push_back(RaidLootSnapshot{
                assetId,
                item,
                quantity,
                static_cast<std::uint32_t>(slotIndex),
                slot.position,
                false,
                false});
        }
    }
    if (freightKeySource && !snapshot.freightKeyLootSlotId)
        return deployFailure(RaidLifecycleError::InvalidProfile,
            "freight crate key source slot was not selected", profile.revision);

    if (snapshot.fieldIntelligenceTrade && !intelligenceDocumentPlaced)
        return deployFailure(RaidLifecycleError::InvalidProfile,
            "raw intelligence document source slot was not selected", profile.revision);

    if (blueprintSource && !blueprintPlaced)
        return deployFailure(RaidLifecycleError::InvalidProfile,
            "armor repair blueprint source slot was not selected", profile.revision);

    const LootTableDefinition &advancedLootTable = content.lootTable(
        highRiskCrisis != nullptr
            ? highRiskCrisis->advancedLootTableId
            : map->highRisk.advancedLootTableId);
    for (std::size_t advancedIndex = 0U;
         advancedIndex < map->highRisk.advancedLootSlots.size();
         ++advancedIndex)
    {
        const LootContentEntry &entry =
            rollLoot(advancedLootTable, advancedLootRandom);
        const std::uint32_t range =
            entry.maximumQuantity - entry.minimumQuantity + 1U;
        const std::uint32_t quantity =
            entry.minimumQuantity + advancedLootRandom.bounded(range);
        const std::size_t slotIndex = regularLootSlotCount + advancedIndex;
        const AssetInstanceId assetId = candidate.assets.create(
            content.item(entry.itemDefinitionId),
            RaidGroundAssetLocation{command.raidId,
                                    static_cast<std::uint32_t>(slotIndex)},
            quantity);
        snapshot.loot.push_back(RaidLootSnapshot{
            assetId,
            entry.itemDefinitionId,
            quantity,
            static_cast<std::uint32_t>(slotIndex),
            map->highRisk.advancedLootSlots[advancedIndex].position,
            true,
            false});
    }

    std::size_t interiorSlotIndex = regularLootSlotCount +
        map->highRisk.advancedLootSlots.size();
    const bool nightVisionLootRules = regionalMissionCount == 0U &&
        hospitalNightCompatibleContent(content.contentVersion());
    const bool hospitalFloorplanLootRules = regionalMissionCount == 0U &&
        supportsHospitalFloorplanRoutesContent(content.contentVersion());
    const bool sealedFreightRules = freightAccessRules && map->id == kFreightCrateMapId;
    const bool fuelExtractionRules = sealedFreightRules &&
        supportsFuelExtractionContent(content.contentVersion());
    std::optional<AssetInstanceId> freightSupplyAssetId;
    bool hospitalSplintPlaced{};
    for (std::size_t interiorIndex{};
         interiorIndex < map->interiors.size(); ++interiorIndex)
    {
        const RaidInteriorDefinition &interior =
            map->interiors[interiorIndex];
        const LootTableDefinition &interiorLootTable =
            content.lootTable(interior.lootTableId);
        Pcg32 depotLootRandom{command.seed, 0x6465706f742d6c74ULL};
        const bool depot = hospitalDepot && interior.id == kHospitalDepotSpaceId;
        const auto depotSlot = depot ? depotLootRandom.bounded(static_cast<std::uint32_t>(interior.lootSlots.size())) : 0U;
        Pcg32 &slotRandom = depot ? depotLootRandom : interiorLootRandom;
        for (std::size_t slotOrdinal{}; slotOrdinal < interior.lootSlots.size(); ++slotOrdinal, ++interiorSlotIndex)
        {
            if (depot && slotOrdinal != depotSlot)
                continue;
            const RaidLootSlotDefinition &slot = interior.lootSlots[slotOrdinal];
            const LootContentEntry &entry =
                rollLoot(interiorLootTable, slotRandom);
            const std::uint32_t range =
                entry.maximumQuantity - entry.minimumQuantity + 1U;
            std::uint32_t quantity = entry.minimumQuantity +
                slotRandom.bounded(range);
            // Keep both original random draws for fixed rewards.
            const bool nightVisionSlot = nightVisionLootRules &&
                isHospitalNightVisionLootSlot(map->id, interior.id, slot.id);
            const bool hospitalFloorplanSlot = hospitalFloorplanLootRules &&
                isHospitalFloorplanLootSlot(map->id, interior.id, slot.id);
            const bool hospitalPharmacySlot = snapshot.hospitalMedicalReserveEnabled &&
                isHospitalPharmacyLootSlot(map->id, interior.id, slot.id);
            const bool hospitalSplintSlot = hospitalFractureRules &&
                isHospitalFractureLootSlot(map->id, interior.id, slot.id);
            const bool sealedFreightSlot = sealedFreightRules && interior.id == kFreightCrateSpaceId &&
                slot.id == kFreightCrateSlotId;
            const bool fuelSlot = fuelExtractionRules && interior.id == kFreightCrateSpaceId &&
                slot.id == kRaidFuelLootSlotId;
            const ItemDefinitionId &item = nightVisionSlot
                ? kHospitalNightVisionId
                : hospitalFloorplanSlot ? kHospitalFloorplanItemId
                : hospitalPharmacySlot ? kHospitalFirstAidStockId
                : hospitalSplintSlot ? kRaidFieldSplintId
                : sealedFreightSlot ? kFreightCrateSupplyId
                : fuelSlot ? kRaidFuelCanId : entry.itemDefinitionId;
            if (nightVisionSlot)
                snapshot.hospitalNightVisionLoot = true;
            if (hospitalSplintSlot)
                hospitalSplintPlaced = true;
            if (nightVisionSlot || hospitalFloorplanSlot || hospitalPharmacySlot ||
                hospitalSplintSlot || sealedFreightSlot || fuelSlot)
                quantity = 1U;
            const AssetInstanceId assetId = candidate.assets.create(
                content.item(item),
                RaidGroundAssetLocation{
                    command.raidId,
                    static_cast<std::uint32_t>(interiorSlotIndex)},
                quantity);
            snapshot.loot.push_back(RaidLootSnapshot{
                assetId,
                item,
                quantity,
                static_cast<std::uint32_t>(interiorSlotIndex),
                slot.position,
                false,
                false,
                interior.id});
            if (sealedFreightSlot) freightSupplyAssetId = assetId;
            if (fuelSlot) snapshot.fuelExtractionLootAssetId = assetId;
        }
    }
    if (fuelExtractionRules && !snapshot.fuelExtractionLootAssetId)
        return deployFailure(RaidLifecycleError::InvalidProfile,
            "fuel extraction requires the fixed service bay Loot slot", profile.revision);

    if (hospitalFractureRules && !hospitalSplintPlaced)
        return deployFailure(RaidLifecycleError::InvalidProfile,
            "hospital splint Loot slot is missing", profile.revision);

    if (selfRecoveryRecord && supportsLostWeaponPursuitContent(content.contentVersion()))
    {
        if (const auto weapon = selectRaidPursuitWeapon(candidate.assets, content, *selfRecoveryRecord))
        {
            RaidMapGenerationAnchors anchors;
            anchors.playerSpawn = snapshot.playerSpawn;
            anchors.extractionPoint = snapshot.extractionPoint;
            // Riverside is an authored map. This yields its existing static
            // blockers without changing any of the mission's rolled values.
            snapshot.spatialLayout = generateRaidMapLayout(*map, snapshot.seed, anchors);
            if (auto pursuit = choosePursuitEncounter(*map, snapshot))
            {
                if (candidate.assets.nextAssetId() == std::numeric_limits<AssetInstanceId>::max())
                    return deployFailure(RaidLifecycleError::Capacity,
                        "pursuit corpse identity space exhausted", profile.revision);
                const auto *lost = std::get_if<LostRaidAssetLocation>(
                    &candidate.assets.find(*weapon)->location);
                RaidSelfRecoverySnapshot recovery;
                recovery.sourceRecord = *selfRecoveryRecord;
                recovery.roots.push_back({*weapon, lost->sourceSlot});
                pursuit->corpseAssetId = candidate.assets.create(
                    content.item(kRaidLostWeaponPursuitCorpseId),
                    RaidSceneContainerAssetLocation{
                        snapshot.raidId, outdoorRaidSpaceId(), pursuit->fallbackSearchPosition});
                recovery.pursuit = *pursuit;
                snapshot.selfRecovery = std::move(recovery);
                snapshot.startingAssets = profile.assets;
            }
        }
    }
    if (selfRecoveryRecord.has_value() && !snapshot.selfRecovery.has_value())
    {
        std::set<std::size_t> occupiedRegularSlots;
        for (const RaidLootSnapshot &loot : snapshot.loot)
        {
            if (loot.spaceId == outdoorRaidSpaceId() &&
                !loot.requiresHighRisk &&
                loot.slotIndex < map->raidLootSlots.size())
            {
                occupiedRegularSlots.insert(loot.slotIndex);
            }
        }
        if (occupiedRegularSlots.size() == map->raidLootSlots.size())
        {
            const auto removed = std::find_if(
                snapshot.loot.rbegin(), snapshot.loot.rend(),
                [&](const RaidLootSnapshot &loot)
                {
                    return loot.spaceId == outdoorRaidSpaceId() &&
                        !loot.requiresHighRisk &&
                        loot.slotIndex < map->raidLootSlots.size();
                });
            if (removed == snapshot.loot.rend())
            {
                return deployFailure(
                    RaidLifecycleError::InvalidCommand,
                    "self-recovery cache has no legal map location",
                    profile.revision);
            }
            const std::size_t freed = removed->slotIndex;
            static_cast<void>(candidate.assets.erase(removed->assetId));
            snapshot.loot.erase(std::next(removed).base());
            occupiedRegularSlots.erase(freed);
        }

        std::vector<std::size_t> candidates;
        for (std::size_t index{}; index < map->raidLootSlots.size(); ++index)
        {
            if (!occupiedRegularSlots.contains(index))
            {
                candidates.push_back(index);
            }
        }
        if (candidates.empty())
        {
            return deployFailure(
                RaidLifecycleError::InvalidCommand,
                "self-recovery cache has no legal map location",
                profile.revision);
        }
        Pcg32 recoveryRandom{command.seed, 0x7265636f76657279ULL};
        const std::size_t cacheSlot = candidates[
            recoveryRandom.bounded(
                static_cast<std::uint32_t>(candidates.size()))];
        const Vec2 cachePosition = map->raidLootSlots[cacheSlot].position;
        RaidSelfRecoverySnapshot recovery;
        recovery.sourceRecord = *selfRecoveryRecord;
        recovery.cachePosition = cachePosition;
        const std::uint32_t firstSyntheticSlot = static_cast<std::uint32_t>(
            regularLootSlotCount +
            map->highRisk.advancedLootSlots.size() +
            std::accumulate(
                map->interiors.begin(), map->interiors.end(), std::size_t{},
                [](std::size_t total, const RaidInteriorDefinition &interior)
                { return total + interior.lootSlots.size(); }));
        for (std::size_t index{}; index < selfRecoveryRoots.size(); ++index)
        {
            const float column = static_cast<float>(index % 3U) - 1.0F;
            const float row = static_cast<float>(index / 3U);
            recovery.roots.push_back(RaidSelfRecoveryRootSnapshot{
                selfRecoveryRoots[index].first,
                selfRecoveryRoots[index].second,
                firstSyntheticSlot + static_cast<std::uint32_t>(index),
                Vec2{cachePosition.x + column * 32.0F,
                     cachePosition.y + row * 32.0F}});
        }
        snapshot.selfRecovery = std::move(recovery);
    }

    RaidMapGenerationAnchors generationAnchors;
    generationAnchors.playerSpawn = snapshot.playerSpawn;
    generationAnchors.extractionPoint = snapshot.extractionPoint;
    const bool districtLayout = map->proceduralOutdoor.enabled &&
        map->proceduralOutdoor.layoutVersion >= 3U;
    if (districtLayout)
    {
        const auto addRequest = [&generationAnchors](
                                    std::string id,
                                    RaidMapAnchorKind kind,
                                    Vec2 size)
        {
            generationAnchors.requests.push_back(
                RaidMapAnchorRequest{std::move(id), kind, size});
        };
        addRequest(std::string{kRaidAnchorPlayerSpawn},
                   RaidMapAnchorKind::PlayerSpawn,
                   {50.0F, 50.0F});
        addRequest(std::string{kRaidAnchorNormalExtraction},
                   RaidMapAnchorKind::NormalExtraction,
                   snapshot.extractionPoint.size);
        addRequest(std::string{kRaidAnchorEmergencyExtraction},
                   RaidMapAnchorKind::EmergencyExtraction,
                   map->highRisk.emergencyExtractionPoint.size);
        addRequest(std::string{kRaidAnchorConditionalExtraction},
                   RaidMapAnchorKind::ConditionalExtraction,
                   map->highRisk.conditionalExtractionPoint.size);
        addRequest(std::string{kRaidAnchorHighRiskControl},
                   RaidMapAnchorKind::HighRiskControl,
                   map->highRisk.activationControlPoint.size);
        addRequest(std::string{kRaidAnchorAdvancedResource},
                   RaidMapAnchorKind::AdvancedResource,
                   map->highRisk.advancedResourceArea.size);
        if (snapshot.rescue.has_value() && snapshot.rescue->definitionId != kHospitalMedicalRescueId)
        {
            addRequest(std::string{kRaidAnchorRescue},
                       RaidMapAnchorKind::Rescue,
                       snapshot.rescue->transferPoint.size);
        }
        if (snapshot.selfRecovery.has_value() && !snapshot.selfRecovery->pursuit)
        {
            addRequest(std::string{kRaidAnchorSelfRecovery},
                       RaidMapAnchorKind::SelfRecovery,
                       {96.0F, 96.0F});
        }
        if (encounterEcologyRules)
        {
            std::size_t guardOrdinal{};
            for (std::size_t index{}; index < snapshot.encounterGroups.size();
                 ++index)
            {
                const RaidEncounterGroupSnapshot &group =
                    snapshot.encounterGroups[index];
                const auto archetype = std::find_if(
                    map->proceduralOutdoor.encounterArchetypes.begin(),
                    map->proceduralOutdoor.encounterArchetypes.end(),
                    [&](const RaidEncounterArchetypeDefinition &candidate)
                    { return candidate.id == group.definitionId; });
                if (archetype ==
                    map->proceduralOutdoor.encounterArchetypes.end())
                {
                    return deployFailure(
                        RaidLifecycleError::InvalidCommand,
                        "encounter snapshot references unknown content",
                        profile.revision);
                }
                const Vec2 footprint = group.kind == RaidEncounterKind::Patrol
                    ? Vec2{640.0F, 480.0F}
                    : group.kind == RaidEncounterKind::Guard
                    ? Vec2{320.0F, 240.0F}
                    : Vec2{400.0F, 320.0F};
                RaidMapAnchorRequest request{
                    raidIndexedAnchorId("encounter", index),
                    RaidMapAnchorKind::Enemy,
                    footprint,
                    archetype->allowedDistrictKinds};
                request.minimumPlayerSpawnDistance =
                    map->proceduralOutdoor.minimumEnemySpawnDistance;
                if (group.kind == RaidEncounterKind::Guard)
                {
                    request.landmarkDefinitionId =
                        map->proceduralOutdoor.landmarkTemplates[
                            guardOrdinal % map->proceduralOutdoor
                                .landmarkTemplates.size()].id;
                    ++guardOrdinal;
                }
                generationAnchors.requests.push_back(std::move(request));
            }
        }
        else
        {
            for (std::size_t index{};
                 index < snapshot.enemies.size(); ++index)
            {
                const RaidEnemySnapshot &enemy = snapshot.enemies[index];
                if (enemy.spaceId == outdoorRaidSpaceId())
                {
                    addRequest(raidIndexedAnchorId("enemy", index),
                               RaidMapAnchorKind::Enemy,
                               enemy.size);
                }
            }
        }
        for (std::size_t index{}; index < snapshot.loot.size(); ++index)
        {
            const RaidLootSnapshot &loot = snapshot.loot[index];
            if (loot.spaceId == outdoorRaidSpaceId() &&
                !loot.requiresHighRisk)
            {
                addRequest(raidIndexedAnchorId("loot", index),
                           RaidMapAnchorKind::Loot,
                           {32.0F, 32.0F});
            }
        }
        const float resourceCellWidth = map->walkableBounds.size.x /
            static_cast<float>(map->proceduralOutdoor.columns);
        const float resourceCellHeight = map->walkableBounds.size.y /
            static_cast<float>(map->proceduralOutdoor.rows);
        for (const FrozenResourcePointRequest &request :
             resourcePointRequests)
        {
            generationAnchors.requests.push_back(RaidMapAnchorRequest{
                request.instanceId,
                RaidMapAnchorKind::ResourcePoint,
                {request.definition->footprintCells.x * resourceCellWidth,
                 request.definition->footprintCells.y * resourceCellHeight},
                request.definition->allowedDistrictKinds,
                request.definition->landmarkDefinitionId});
        }
        for (std::size_t index{};
             index < map->highRisk.pressureSpawns.size(); ++index)
        {
            addRequest(raidIndexedAnchorId("pressure", index),
                       RaidMapAnchorKind::PressureSpawn,
                       map->highRisk.pressureSpawns[index].size);
        }
        for (std::size_t index{}; index < snapshot.interiors.size(); ++index)
        {
            addRequest(raidIndexedAnchorId("interior", index),
                       RaidMapAnchorKind::InteriorEntrance,
                       snapshot.interiors[index].exteriorEntrance.size);
            if (hospitalDepot)
                generationAnchors.requests.back().landmarkDefinitionId = map->interiors[index].landmarkDefinitionId;
        }
        if (snapshot.credentialExtraction)
            addRequest(std::string{kRaidAnchorCredentialExtraction},
                       RaidMapAnchorKind::CredentialExtraction,
                       snapshot.credentialExtraction->definition.extractionPoint.size);
    }
    else
    {
        generationAnchors.occupiedRegions = {
            map->highRisk.emergencyExtractionPoint,
            map->highRisk.conditionalExtractionPoint,
            map->highRisk.activationControlPoint,
            map->highRisk.advancedResourceArea};
        for (const RaidEnemySnapshot &enemy : snapshot.enemies)
        {
            if (enemy.spaceId != outdoorRaidSpaceId())
                continue;
            generationAnchors.occupiedRegions.push_back(
                ContentRect{enemy.position, enemy.size});
            generationAnchors.reachablePoints.push_back(
                Vec2{enemy.position.x + enemy.size.x * 0.5F,
                     enemy.position.y + enemy.size.y * 0.5F});
        }
        for (const RaidLootSnapshot &loot : snapshot.loot)
        {
            if (loot.spaceId == outdoorRaidSpaceId())
                generationAnchors.reachablePoints.push_back(loot.position);
        }
        if (snapshot.selfRecovery.has_value() && !snapshot.selfRecovery->pursuit)
            generationAnchors.reachablePoints.push_back(
                snapshot.selfRecovery->cachePosition);
        for (const EnemySpawnDefinition &spawn : map->highRisk.pressureSpawns)
            generationAnchors.occupiedRegions.push_back(
                ContentRect{spawn.position, spawn.size});
        const auto addReachableRegion = [&generationAnchors](
                                            ContentRect region)
        {
            generationAnchors.reachablePoints.push_back(
                Vec2{region.position.x + region.size.x * 0.5F,
                     region.position.y + region.size.y * 0.5F});
        };
        addReachableRegion(map->highRisk.activationControlPoint);
        addReachableRegion(map->highRisk.advancedResourceArea);
        addReachableRegion(map->highRisk.emergencyExtractionPoint);
        addReachableRegion(map->highRisk.conditionalExtractionPoint);
        if (snapshot.rescue.has_value())
        {
            generationAnchors.occupiedRegions.push_back(
                snapshot.rescue->transferPoint);
            addReachableRegion(snapshot.rescue->transferPoint);
        }
        for (std::size_t interiorIndex{};
             interiorIndex < map->interiors.size(); ++interiorIndex)
        {
            const RaidExteriorPlacementDefinition *placement =
                selectRaidExteriorPlacement(
                    map->interiors[interiorIndex],
                    snapshot.seed,
                    interiorIndex,
                    generationAnchors);
            if (placement == nullptr)
            {
                return deployFailure(
                    RaidLifecycleError::InvalidCommand,
                    "Raid special location has no legal exterior placement",
                    profile.revision);
            }
            RaidInteriorSnapshot &interior =
                snapshot.interiors[interiorIndex];
            interior.exteriorEntrance = placement->entrance;
            interior.exteriorReturn = placement->returnPoint;
            appendRaidExteriorPlacementAnchors(
                generationAnchors, *placement);
        }
    }
    reportRaidDeploymentProgress(
        progress, 0.30F, RaidDeploymentProgressStage::GeneratingLayout);
    // Changing the pavement must not convert a seed with no blockade into a
    // salvage reward. Use the accepted layout only to decide eligibility;
    // a qualifying encounter still needs a certified detour on the new map.
    bool blockadeEligible = true;
    if (map->id == kFreightCrateMapId && map->proceduralOutdoor.roadNetworkV1 && highRiskCrisis &&
        regionalMissionCount == 0U)
    {
        const auto prior = generateRaidMapLayout(*map, snapshot.seed, generationAnchors);
        const auto *focus =
            crisisTarget(prior, resourcePointRequests, *highRiskCrisis, crisisRandom);
        blockadeEligible =
            focus &&
            chooseFrontierRoadBlockade(*map, prior, focus->bounds, command.seed).has_value();
    }
    std::optional<RaidRoadBlockadeSnapshot> certifiedBlockade;
    const auto certifyRoads = [&](const RaidGeneratedMapLayout &layout) {
        if (!highRiskCrisis || regionalMissionCount || !blockadeEligible)
            return true;
        const auto *focus =
            crisisTarget(layout, resourcePointRequests, *highRiskCrisis, crisisRandom);
        if (!focus)
            return false;
        certifiedBlockade = chooseFrontierRoadBlockade(*map, layout, focus->bounds, command.seed);
        return certifiedBlockade.has_value();
    };
    snapshot.spatialLayout = generateRaidMapLayout(
        *map, snapshot.seed, generationAnchors, map->proceduralOutdoor.roadNetworkV1, certifyRoads);
    snapshot.outdoorSurfacesV1 = map->id == kFreightCrateMapId &&
        !snapshot.spatialLayout.roadNetwork.empty() && !command.selfRecoveryRecordId &&
        !command.outpostRestorationId && !command.baseSiteClearanceId &&
        !command.basePerimeterSweepId && !command.specialistRescue;
    if (snapshot.rescue && snapshot.rescue->definitionId == kHospitalMedicalRescueId)
    {
        // Choose a reachable transfer point on the finished map without
        // rerolling the existing entrances, extractions, props or loot.
        auto anchor = selectHospitalRescueAnchor(*map, snapshot.spatialLayout,
                                                snapshot.rescue->transferPoint.size);
        if (!anchor)
            return deployFailure(RaidLifecycleError::InvalidCommand,
                "generated hospital has no reachable rescue site", profile.revision);
        snapshot.spatialLayout.anchorPlacements.push_back(std::move(*anchor));
        snapshot.spatialLayout.layoutHash = raidMapLayoutHash(snapshot.spatialLayout);
    }
    reportRaidDeploymentProgress(
        progress, 0.68F, RaidDeploymentProgressStage::FreezingLoot);

    if (districtLayout)
    {
        const auto placement = [&snapshot](std::string_view id)
            -> const RaidAnchorPlacementSnapshot *
        {
            return findRaidAnchorPlacement(snapshot.spatialLayout, id);
        };
        const auto center = [](ContentRect bounds) noexcept
        {
            return Vec2{bounds.position.x + bounds.size.x * 0.5F,
                        bounds.position.y + bounds.size.y * 0.5F};
        };
        const auto *player = placement(kRaidAnchorPlayerSpawn);
        const auto *extraction = placement(kRaidAnchorNormalExtraction);
        if (player == nullptr || extraction == nullptr)
        {
            return deployFailure(
                RaidLifecycleError::InvalidCommand,
                "generated Raid omitted mandatory anchors",
                profile.revision);
        }
        snapshot.playerSpawn = player->bounds.position;
        snapshot.extractionPoint = extraction->bounds;
        if (snapshot.credentialExtraction)
        {
            const auto *anchor = placement(kRaidAnchorCredentialExtraction);
            if (anchor == nullptr)
                return deployFailure(
                    RaidLifecycleError::InvalidCommand,
                    "generated Raid omitted credential extraction anchor",
                    profile.revision);
            snapshot.credentialExtraction->definition.extractionPoint = anchor->bounds;
        }
        if (snapshot.rescue.has_value())
        {
            const auto *anchor = placement(kRaidAnchorRescue);
            if (anchor == nullptr)
                return deployFailure(
                    RaidLifecycleError::InvalidCommand,
                    "generated Raid omitted rescue anchor",
                    profile.revision);
            snapshot.rescue->transferPoint = anchor->bounds;
            if (hospitalDepot && regionalMissionCount == 0U && snapshot.rescue->definitionId == kHospitalMedicalRescueId)
            {
                snapshot.rescue->escortStart = selectHospitalEscortStart(*map, snapshot.spatialLayout, anchor->bounds);
                if (!snapshot.rescue->escortStart)
                    return deployFailure(RaidLifecycleError::InvalidCommand,
                        "generated hospital lacks a walkable survivor escort route", profile.revision);
            }
        }
        if (encounterEcologyRules)
        {
            for (std::size_t groupIndex{};
                 groupIndex < snapshot.encounterGroups.size(); ++groupIndex)
            {
                RaidEncounterGroupSnapshot &group =
                    snapshot.encounterGroups[groupIndex];
                const auto *anchor = placement(
                    raidIndexedAnchorId("encounter", groupIndex));
                const auto archetype = std::find_if(
                    map->proceduralOutdoor.encounterArchetypes.begin(),
                    map->proceduralOutdoor.encounterArchetypes.end(),
                    [&](const RaidEncounterArchetypeDefinition &candidate)
                    { return candidate.id == group.definitionId; });
                if (anchor == nullptr || archetype ==
                    map->proceduralOutdoor.encounterArchetypes.end())
                {
                    return deployFailure(
                        RaidLifecycleError::InvalidCommand,
                        "generated Raid omitted encounter group anchor",
                        profile.revision);
                }
                group.homePosition = center(anchor->bounds);
                group.patrolPoints = {group.homePosition};
                if (group.kind == RaidEncounterKind::Patrol)
                {
                    const float horizontal = std::min(
                        archetype->patrolRadius,
                        anchor->bounds.size.x * 0.35F);
                    const float vertical = std::min(
                        archetype->patrolRadius * 0.6F,
                        anchor->bounds.size.y * 0.30F);
                    group.patrolPoints = {
                        {group.homePosition.x - horizontal,
                         group.homePosition.y - vertical},
                        {group.homePosition.x + horizontal,
                         group.homePosition.y - vertical},
                        {group.homePosition.x + horizontal,
                         group.homePosition.y + vertical},
                        {group.homePosition.x - horizontal,
                         group.homePosition.y + vertical}};
                }
                constexpr std::uint32_t columns{3U};
                constexpr float horizontalSpacing{90.0F};
                constexpr float verticalSpacing{90.0F};
                const std::uint32_t rows = static_cast<std::uint32_t>(
                    (group.memberEnemyIndices.size() + columns - 1U) /
                    columns);
                for (std::size_t member{};
                     member < group.memberEnemyIndices.size(); ++member)
                {
                    RaidEnemySnapshot &enemy = snapshot.enemies[
                        group.memberEnemyIndices[member]];
                    const std::uint32_t column =
                        static_cast<std::uint32_t>(member) % columns;
                    const std::uint32_t row =
                        static_cast<std::uint32_t>(member) / columns;
                    enemy.position = {
                        group.homePosition.x - enemy.size.x * 0.5F +
                            (static_cast<float>(column) - 1.0F) *
                                horizontalSpacing,
                        group.homePosition.y - enemy.size.y * 0.5F +
                            (static_cast<float>(row) -
                             (static_cast<float>(rows) - 1.0F) * 0.5F) *
                                verticalSpacing};
                }
            }
        }
        else
        {
            for (std::size_t index{};
                 index < snapshot.enemies.size(); ++index)
            {
                RaidEnemySnapshot &enemy = snapshot.enemies[index];
                if (enemy.spaceId != outdoorRaidSpaceId())
                {
                    continue;
                }
                const auto *anchor = placement(
                    raidIndexedAnchorId("enemy", index));
                if (anchor == nullptr)
                {
                    return deployFailure(
                        RaidLifecycleError::InvalidCommand,
                        "generated Raid omitted enemy anchor",
                        profile.revision);
                }
                enemy.position = anchor->bounds.position;
            }
        }
        for (std::size_t index{}; index < snapshot.loot.size(); ++index)
        {
            RaidLootSnapshot &loot = snapshot.loot[index];
            if (loot.spaceId != outdoorRaidSpaceId())
                continue;
            if (loot.requiresHighRisk)
            {
                if (highRiskCrisisRules)
                    continue;
                const auto *resource = placement(kRaidAnchorAdvancedResource);
                if (resource == nullptr)
                    return deployFailure(
                        RaidLifecycleError::InvalidCommand,
                        "generated Raid omitted advanced resource anchor",
                        profile.revision);
                const std::size_t ordinal = loot.slotIndex -
                    regularLootSlotCount;
                const std::size_t count =
                    map->highRisk.advancedLootSlots.size();
                loot.position = {
                    resource->bounds.position.x +
                        resource->bounds.size.x *
                            static_cast<float>(ordinal + 1U) /
                            static_cast<float>(count + 1U),
                    resource->bounds.position.y +
                        resource->bounds.size.y * 0.5F};
            }
            else
            {
                const auto *anchor = placement(
                    raidIndexedAnchorId("loot", index));
                if (anchor == nullptr)
                    return deployFailure(
                        RaidLifecycleError::InvalidCommand,
                        "generated Raid omitted loot anchor",
                        profile.revision);
                loot.position = center(anchor->bounds);
            }
        }
        if (snapshot.selfRecovery.has_value())
        {
            const auto *anchor = placement(kRaidAnchorSelfRecovery);
            if (anchor == nullptr)
                return deployFailure(
                    RaidLifecycleError::InvalidCommand,
                    "generated Raid omitted self-recovery anchor",
                    profile.revision);
            RaidSelfRecoverySnapshot &recovery = *snapshot.selfRecovery;
            recovery.cachePosition = center(anchor->bounds);
            for (std::size_t index{}; index < recovery.roots.size(); ++index)
            {
                const float column = static_cast<float>(index % 3U) - 1.0F;
                const float row = static_cast<float>(index / 3U);
                recovery.roots[index].position = {
                    recovery.cachePosition.x + column * 32.0F,
                    recovery.cachePosition.y + row * 32.0F};
            }
        }
        for (std::size_t index{}; index < snapshot.interiors.size(); ++index)
        {
            const auto *anchor = placement(
                raidIndexedAnchorId("interior", index));
            if (anchor == nullptr)
                return deployFailure(
                    RaidLifecycleError::InvalidCommand,
                    "generated Raid omitted interior anchor",
                    profile.revision);
            RaidInteriorSnapshot &interior = snapshot.interiors[index];
            interior.exteriorEntrance = anchor->bounds;
            interior.exteriorReturn = raidExteriorReturnPoint(*map, anchor->bounds);
        }
        if (resourceEcologyRules)
        {
            std::uint32_t globalSlot{};
            for (const FrozenResourcePointRequest &request :
                 resourcePointRequests)
            {
                const auto *anchor = placement(request.instanceId);
                if (anchor == nullptr)
                {
                    return deployFailure(
                        RaidLifecycleError::InvalidCommand,
                        "generated Raid omitted resource point anchor",
                        profile.revision);
                }
                RaidResourcePointSnapshot resourcePoint{
                    request.instanceId,
                    request.definition->id,
                    request.definition->displayName,
                    request.definition->kind,
                    request.definition->lootTableId,
                    request.definition->riskTier,
                    raidResourcePointCapacity(map->proceduralOutdoor.layoutVersion, *request.definition, request.instanceId),
                    anchor->bounds,
                    anchor->districtInstanceId,
                    request.definition->landmarkDefinitionId};
                const LootTableDefinition &resourceTable =
                    content.lootTable(resourcePoint.lootTableId);
                for (std::uint32_t localSlot{};
                     localSlot < request.definition->capacity; ++localSlot)
                {
                    const LootContentEntry &entry = rollLoot(
                        resourceTable, resourceLootRandom);
                    const std::uint32_t range = entry.maximumQuantity -
                        entry.minimumQuantity + 1U;
                    const std::uint32_t rolledQuantity = entry.minimumQuantity +
                        resourceLootRandom.bounded(range);
                    // Consume the original draw for the slot transferred to the depot, preserving subsequent rolls.
                    if (localSlot >= resourcePoint.capacity)
                        continue;
                    // Keep both original draws so only this slot changes.
                    const bool fixedOptic = hasFixedRaidResourceOptic(
                        content, snapshot, resourcePoint, localSlot);
                    const ItemDefinitionId &itemId =
                        fixedOptic ? fixedRaidOpticId(snapshot.firstBatchItemSources) : entry.itemDefinitionId;
                    const std::uint32_t quantity = fixedOptic ? 1U : rolledQuantity;
                    const AssetInstanceId assetId = candidate.assets.create(
                        content.item(itemId),
                        RaidGroundAssetLocation{command.raidId, globalSlot},
                        quantity);
                    snapshot.loot.push_back(RaidLootSnapshot{
                        assetId,
                        itemId,
                        quantity,
                        globalSlot,
                        raidResourcePointLootPosition(
                            resourcePoint, localSlot),
                        false,
                        false,
                        outdoorRaidSpaceId(),
                        resourcePoint.instanceId,
                        localSlot});
                    ++globalSlot;
                }
                snapshot.spatialLayout.resourcePoints.push_back(
                    std::move(resourcePoint));
            }
            if (globalSlot != regularLootSlotCount)
            {
                return deployFailure(
                    RaidLifecycleError::InvalidCommand,
                    "generated Raid resource capacity drifted",
                    profile.revision);
            }
            snapshot.spatialLayout.layoutHash = raidMapLayoutHash(
                snapshot.spatialLayout);
        }
        if (highRiskCrisis != nullptr)
        {
            const auto *focus = crisisTarget(snapshot.spatialLayout, resourcePointRequests,
                                             *highRiskCrisis, crisisRandom);
            const auto found =
                std::find_if(snapshot.spatialLayout.resourcePoints.begin(),
                             snapshot.spatialLayout.resourcePoints.end(), [&](const auto &point) {
                                 return focus && point.instanceId == focus->id;
                             });
            if (found == snapshot.spatialLayout.resourcePoints.end())
                return deployFailure(RaidLifecycleError::InvalidCommand,
                                     "high-risk crisis has no compatible resource point",
                                     profile.revision);
            const RaidResourcePointSnapshot &target = *found;
            RaidHighRiskCrisisSnapshot crisis;
            crisis.definitionId = highRiskCrisis->id;
            crisis.displayName = highRiskCrisis->displayName;
            crisis.warning = highRiskCrisis->warning;
            crisis.districtInstanceId = target.districtInstanceId;
            crisis.resourcePointInstanceId = target.instanceId;
            crisis.focusArea = target.bounds;
            crisis.initialWaveDelaySeconds =
                highRiskCrisis->initialWaveDelaySeconds;
            crisis.waveIntervalSeconds = highRiskCrisis->waveIntervalSeconds;
            crisis.waveSize = highRiskCrisis->waveSize;
            crisis.activeEnemyCap = highRiskCrisis->activeEnemyCap;
            crisis.advancedLootTableId =
                highRiskCrisis->advancedLootTableId;
            if (blockadeEligible && regionalMissionCount == 0U && map->id == kFreightCrateMapId &&
                supportsFrontierHighRiskBlockadeContent(content.contentVersion()))
                crisis.roadBlockade = certifiedBlockade
                                          ? certifiedBlockade
                                          : chooseFrontierRoadBlockade(*map, snapshot.spatialLayout,
                                                                       target.bounds, command.seed);

            struct PressureCandidate
            {
                const RaidAnchorPlacementSnapshot *anchor{};
                std::size_t sourceIndex{};
                float squaredDistance{};
            };
            std::vector<PressureCandidate> pressureCandidates;
            const Vec2 focusCenter = center(target.bounds);
            for (std::size_t index{};
                 index < map->highRisk.pressureSpawns.size(); ++index)
            {
                const auto *anchor = placement(
                    raidIndexedAnchorId("pressure", index));
                if (anchor == nullptr)
                {
                    return deployFailure(
                        RaidLifecycleError::InvalidCommand,
                        "generated Raid omitted crisis pressure anchor",
                        profile.revision);
                }
                const Vec2 anchorCenter = center(anchor->bounds);
                const float dx = anchorCenter.x - focusCenter.x;
                const float dy = anchorCenter.y - focusCenter.y;
                pressureCandidates.push_back(
                    {anchor, index, dx * dx + dy * dy});
            }
            std::sort(
                pressureCandidates.begin(), pressureCandidates.end(),
                [](const PressureCandidate &left,
                   const PressureCandidate &right)
                {
                    if (left.squaredDistance != right.squaredDistance)
                        return left.squaredDistance < right.squaredDistance;
                    return left.anchor->id < right.anchor->id;
                });
            for (std::size_t index{};
                 index < highRiskCrisis->pressureSpawnCount; ++index)
            {
                const PressureCandidate &candidate =
                    pressureCandidates[index];
                crisis.pressureSpawns.push_back({
                    candidate.anchor->id,
                    candidate.anchor->bounds.position,
                    candidate.anchor->bounds.size,
                    map->highRisk.pressureSpawns[
                        candidate.sourceIndex].maximumHealth});
            }

            std::size_t advancedOrdinal{};
            for (RaidLootSnapshot &loot : snapshot.loot)
            {
                if (loot.spaceId != outdoorRaidSpaceId() ||
                    !loot.requiresHighRisk)
                {
                    continue;
                }
                loot.position = {
                    target.bounds.position.x + target.bounds.size.x *
                        static_cast<float>(advancedOrdinal + 1U) /
                        static_cast<float>(
                            map->highRisk.advancedLootSlots.size() + 1U),
                    target.bounds.position.y + target.bounds.size.y * 0.5F};
                loot.resourcePointInstanceId = target.instanceId;
                loot.resourcePointSlotIndex =
                    target.capacity +
                    static_cast<std::uint32_t>(advancedOrdinal);
                if (advancedOrdinal == 0U && crisis.roadBlockade)
                {
                    // Keep the original draw and allocated instance ID. This
                    // fresh loot has not acquired any contents or other owners.
                    AssetRecord &asset = *candidate.assets.findMutable(loot.assetId);
                    AssetRecord replacement;
                    replacement.instanceId = asset.instanceId;
                    replacement.definitionId = kBlockadeSalvageItemId;
                    replacement.location = asset.location;
                    asset = std::move(replacement);
                    loot.definitionId = kBlockadeSalvageItemId;
                    loot.quantity = 1U;
                }
                ++advancedOrdinal;
            }
            snapshot.highRiskCrisis = std::move(crisis);
        }
    }

    // Freeze two existing interior rolls in fixed scene storage. No additional
    // reward roll or ground duplicate is introduced.
    for (const auto &interior : map->interiors)
    {
        if (interior.id != RaidSpaceDefinitionId{"raid_space.frontier_exchange.office"} &&
            interior.id != RaidSpaceDefinitionId{"raid_space.frontier_exchange.freight_service_bay"}) continue;
        if (interior.lootSlots.size() < 2U) continue;
        if (!snapshot.startingAssets) snapshot.startingAssets = profile.assets;
        const auto containerId = candidate.assets.create(
            content.item(ItemDefinitionId{"item.container.base_storage_crate"}),
            RaidSceneContainerAssetLocation{snapshot.raidId, interior.id, interior.lootSlots.front().position});
        std::size_t moved{};
        for (auto &loot : snapshot.loot)
        {
            if (loot.spaceId != interior.id || moved >= 2U) continue;
            auto *asset = candidate.assets.findMutable(loot.assetId);
            const auto container = ProfileContainerId::compartment(containerId, 0);
            const auto fit = findFirstProfileFit(candidate, content, container,
                content.item(asset->definitionId), asset->orientation, asset->instanceId);
            if (!fit) return deployFailure(RaidLifecycleError::InvalidProfile,
                "frozen scene Loot does not fit its container", profile.revision);
            asset->location = StoredAssetLocation{container, *fit};
            loot.sceneContainerAssetId = containerId;
            ++moved;
        }
    }
    if (runnerEcologyRules)
    {
        // Freeze variants only after all original random draws and geometry
        // allocation. Replacing one stable member never changes population,
        // group ordering, locations, or any resource/Loot random stream.
        for (auto &enemy : snapshot.enemies)
            enemy.variant = ordinaryEnemyVariantSnapshot(enemy.torsoArmor.has_value());
        for (const auto &group : snapshot.encounterGroups)
        {
            if (group.definitionId != "encounter.frontier.route_ambush") continue;
            const auto archetype = std::find_if(map->proceduralOutdoor.encounterArchetypes.begin(),
                map->proceduralOutdoor.encounterArchetypes.end(),
                [&](const auto &value) { return value.id == group.definitionId; });
            if (archetype == map->proceduralOutdoor.encounterArchetypes.end() ||
                !archetype->runnerMemberDefinition || group.memberEnemyIndices.empty())
                return deployFailure(RaidLifecycleError::InvalidProfile, "runner encounter is incomplete", profile.revision);
            const auto &definition = content.enemyCombatDefinition(*archetype->runnerMemberDefinition);
            auto &enemy = snapshot.enemies.at(group.memberEnemyIndices.front());
            enemy.maximumHealth = definition.maximumHealth;
            enemy.torsoArmor.reset();
            enemy.variant = EnemyVariantSnapshot{EnemyVariantKind::Runner, *definition.movement};
        }
    }
    if (regionalMissionCount == 0U &&
        queryRaidNightRendezvous(candidate, *map, travel).availability ==
            RaidNightRendezvousAvailability::Available)
    {
        const auto &definition = *map->nightRendezvous;
        if (raidNightRendezvousPlacementValid(*map, snapshot, definition.transferPoint))
        {
            snapshot.nightRendezvous = RaidRescueSnapshot{
                definition.id, definition.subjectKind, definition.transferPoint,
                definition.interactionDurationSeconds, definition.ordinaryResidentCount,
                definition.injuredResidentCount, definition.profession, false};
        }
    }
    candidate.pendingRaid = std::move(snapshot);
    if (regionalMissionCount == 0U && command.mapDefinitionId == kFieldIntelligenceSourceMapId &&
        supportsRiversideArmedScavengersContent(content.contentVersion()))
    {
        const auto armed = freezeRaidArmedScavengersInCandidate(candidate, content);
        if (!armed.valid) return deployFailure(RaidLifecycleError::InvalidProfile, armed.message, profile.revision);
    }
    const auto corpseFreeze = freezeRaidCorpseLoot(candidate, content);
    if (!corpseFreeze.valid) return deployFailure(RaidLifecycleError::InvalidProfile, corpseFreeze.message, profile.revision);
    const bool currentOutdoorContent = std::any_of(content.maps().begin(), content.maps().end(), [](const auto &district) {
            return district.id == kHospitalFloorplanMapId &&
                district.proceduralOutdoor.layoutVersion == kHospitalLandmarkInteriorLayoutVersion;
        });
    const bool ordinaryRiverside = regionalMissionCount == 0U && currentOutdoorContent &&
        map->id == kFieldIntelligenceSourceMapId && candidate.pendingRaid->fieldIntelligenceTrade &&
        !candidate.pendingRaid->nightRendezvous;
    if (ordinaryRiverside && supportsFieldClueCacheContent(content.contentVersion()))
    {
        auto &raid = *candidate.pendingRaid;
        const auto *reward = selectFieldClueReward(*map, raid);
        if (!reward || !fixedRaidPlayerPaths(*map, raid, reward->position, std::nullopt))
            return deployFailure(RaidLifecycleError::InvalidProfile, "no reachable ordinary field cache roll", profile.revision);
        raid.fieldClueCache = RaidFieldCacheSnapshot{reward->assetId, std::nullopt};
    }
    if (ordinaryRiverside && supportsRaidScavengerRetreatContent(content.contentVersion()))
    {
        auto &raid = *candidate.pendingRaid;
        for (auto &actor : raid.armedScavengers)
        {
            actor.retreatPoint = scavengerRetreatPoint(*map, raid, actor);
            if (!actor.retreatPoint)
                return deployFailure(RaidLifecycleError::InvalidProfile, "no reachable armed scavenger exit", profile.revision);
        }
    }
    if (regionalMissionCount == 0U && supportsRaidVolatileBarrelsContent(content.contentVersion()) &&
        (map->id == kHospitalFloorplanMapId || map->id == kFreightCrateMapId) && currentOutdoorContent)
    {
        auto &raid = *candidate.pendingRaid;
        raid.volatileBarrels = selectRaidVolatileBarrels(*map, raid);
        if (raid.volatileBarrels.size() != 2)
            return deployFailure(RaidLifecycleError::InvalidCommand, "no safe outdoor barrel sites", profile.revision);
    }
    if (sealedFreightRules)
    {
        // Allocate after both existing scene and corpse containers to keep
        // their frozen asset identities stable.
        auto &raid = *candidate.pendingRaid;
        const auto supply = std::find_if(raid.loot.begin(), raid.loot.end(),
            [&](const auto &loot) { return loot.assetId == freightSupplyAssetId; });
        if (supply == raid.loot.end() || supply->sceneContainerAssetId)
            return deployFailure(RaidLifecycleError::InvalidProfile,
                "sealed freight crate Loot slot is unavailable", profile.revision);
        if (candidate.assets.nextAssetId() == std::numeric_limits<AssetInstanceId>::max())
            return deployFailure(RaidLifecycleError::Capacity,
                "sealed freight crate asset identity space exhausted", profile.revision);
        const auto containerId = candidate.assets.create(
            content.item(ItemDefinitionId{"item.container.base_storage_crate"}),
            RaidSceneContainerAssetLocation{raid.raidId, supply->spaceId, supply->position});
        auto *asset = candidate.assets.findMutable(supply->assetId);
        const auto container = ProfileContainerId::compartment(containerId, 0);
        const auto fit = findFirstProfileFit(candidate, content, container,
            content.item(asset->definitionId), asset->orientation, asset->instanceId);
        if (!fit) return deployFailure(RaidLifecycleError::InvalidProfile,
            "sealed freight crate Loot does not fit its container", profile.revision);
        asset->location = StoredAssetLocation{container, *fit};
        supply->sceneContainerAssetId = containerId;
        raid.sealedFreightCrate = RaidSealedFreightCrateSnapshot{containerId, false};

        // Rehouse the final office roll beside the open chest. Preserve all
        // existing item IDs, reward rolls, and the separate freight seal.
        if (content.contentVersion() == kGunsmithFirstBatchContentVersion)
        {
            const auto roll = std::ranges::find_if(raid.loot, [](const auto &loot) {
                return loot.spaceId == kRaidPickBoxOffice && !loot.sceneContainerAssetId;
            });
            if (roll == raid.loot.end() || candidate.assets.nextAssetId() == std::numeric_limits<AssetInstanceId>::max())
                return deployFailure(RaidLifecycleError::InvalidProfile, "missing office lockbox roll", profile.revision);
            const auto root = candidate.assets.create(
                content.item(ItemDefinitionId{"item.container.base_storage_crate"}),
                RaidSceneContainerAssetLocation{raid.raidId, kRaidPickBoxOffice, kRaidPickBoxPosition});
            auto &item = *candidate.assets.findMutable(roll->assetId);
            const auto storage = ProfileContainerId::compartment(root, 0);
            const auto cell = findFirstProfileFit(candidate, content, storage, content.item(item.definitionId),
                item.orientation, item.instanceId);
            if (!cell) return deployFailure(RaidLifecycleError::InvalidProfile, "office lockbox capacity", profile.revision);
            item.location = StoredAssetLocation{storage, *cell};
            roll->sceneContainerAssetId = root;
            raid.pickBox = RaidPickBoxSnapshot{root};
        }
    }
    if (command.fireSupport)
    {
        const auto prepared = prepareRaidFireSupportInCandidate(candidate, content, *command.fireSupport);
        if (!prepared.valid)
            return deployFailure(RaidLifecycleError::InvalidCommand, prepared.message, profile.revision);
    }
    if (!command.squad.empty())
    {
        const auto prepared = prepareRaidSquadInCandidate(candidate,content,command.squad);
        if (!prepared.valid) return deployFailure(RaidLifecycleError::InvalidCommand,prepared.message,profile.revision);
    }
    if (!advanceProfileWorldTime(
            candidate,
            content,
            candidate.pendingRaid->travel.outboundMinutes))
    {
        return deployFailure(
            RaidLifecycleError::RevisionOverflow,
            "world clock cannot apply outbound travel",
            profile.revision);
    }
    candidate.lastRaidResult.reset();
    candidate.committedTransactions.insert(context.transactionId);
    ++candidate.revision;
    reportRaidDeploymentProgress(
        progress, 0.78F, RaidDeploymentProgressStage::ValidatingSnapshot);
    const ProfileValidationResult validation =
        validateProfileState(candidate, content);
    if (!validation.valid)
    {
        return deployFailure(
            RaidLifecycleError::InvalidProfile,
            validation.message,
            profile.revision);
    }
    profile = std::move(candidate);
    return {true, false, RaidLifecycleError::None, {}, profile.revision};
}

bool isCarriedRaidFuel(const ProfileState &profile, AssetInstanceId assetId)
{
    const AssetRecord *asset = profile.assets.find(assetId);
    return asset != nullptr && asset->definitionId == kRaidFuelCanId &&
        asset->quantity == 1U && std::holds_alternative<StoredAssetLocation>(asset->location) &&
        assetIsCarried(profile, assetId);
}

std::optional<AssetInstanceId> findCarriedRaidFuel(const ProfileState &profile)
{
    // AssetRegistry records are ordered by their stable instance ID.
    for (const auto &[id, asset] : profile.assets.records())
        if (asset.definitionId == kRaidFuelCanId && isCarriedRaidFuel(profile, id))
            return id;
    return std::nullopt;
}

RaidSettlementReceipt settlePendingRaid(
    ProfileState &profile,
    const ContentRegistry &content,
    std::string_view settlementId,
    RaidResultOutcome outcome,
    std::optional<RaidFuelExtractionCompletion> fuel)
{
    const std::string id{settlementId};
    if (id.empty())
    {
        return settlementFailure(
            RaidLifecycleError::InvalidCommand,
            "Settlement ID is empty",
            profile.revision,
            outcome);
    }
    if (outcome == RaidResultOutcome::AbnormalQuit)
    {
        return settlementFailure(
            RaidLifecycleError::InvalidCommand,
            "abnormal Raid exit must restore the pre-Raid profile",
            profile.revision,
            outcome);
    }
    if (profile.committedSettlements.contains(id))
    {
        return {true, true, RaidLifecycleError::None, {},
                profile.revision, outcome};
    }
    if (!profile.pendingRaid.has_value() ||
        profile.pendingRaid->settlementId != id)
    {
        return settlementFailure(
            RaidLifecycleError::MissingPendingRaid,
            "pending Raid does not match Settlement ID",
            profile.revision,
            outcome);
    }
    if (fuel && (outcome != RaidResultOutcome::Extracted ||
                 !profile.pendingRaid->fuelExtractionLootAssetId ||
                 fuel->raidId != profile.pendingRaid->raidId ||
                 !isCarriedRaidFuel(profile, fuel->fuelAssetId)))
        return settlementFailure(RaidLifecycleError::InvalidCommand,
            "fuel extraction requires its bound carried fuel", profile.revision, outcome);
    if (profile.revision == std::numeric_limits<ProfileRevision>::max())
    {
        return settlementFailure(
            RaidLifecycleError::RevisionOverflow,
            "profile revision cannot advance",
            profile.revision,
            outcome);
    }

    ProfileState candidate = profile;
    // Abandoned overflow cells are not rewards or carried loss roots.
    std::vector<AssetInstanceId> abandonedCells;
    bool hasDroppedBackpacks{};
    for (const auto &[id, asset] : candidate.assets.records())
    {
        if (std::holds_alternative<RaidDroppedBatteryLocation>(asset.location) ||
            std::holds_alternative<RaidDroppedMagazineLocation>(asset.location)) abandonedCells.push_back(id);
        hasDroppedBackpacks = hasDroppedBackpacks ||
            std::holds_alternative<RaidDroppedBackpackLocation>(asset.location);
    }
    for (auto id : abandonedCells) static_cast<void>(candidate.assets.erase(id));

    const PendingRaidSnapshot raidSnapshot = *candidate.pendingRaid;
    if (raidSnapshot.credentialExtraction || fuel || hasDroppedBackpacks ||
        raidSnapshot.fieldIntelligenceTrade || raidSnapshot.nightRendezvous ||
        raidSnapshot.fireSupport || raidSnapshot.fireSupportReplacementSource || !raidSnapshot.squadMembers.empty() || raidSnapshot.specialistRescue ||
        (raidSnapshot.selfRecovery && raidSnapshot.selfRecovery->pursuit))
    {
        // Validate pending-only facts before settlement removes their sources.
        const ProfileValidationResult validation =
            validateProfileState(profile, content);
        if (!validation.valid)
            return settlementFailure(
                RaidLifecycleError::InvalidProfile,
                validation.message, profile.revision, outcome);
    }
    if (fuel)
        static_cast<void>(candidate.assets.erase(fuel->fuelAssetId));
    std::uint32_t fieldTradeBalance{};
    if (outcome == RaidResultOutcome::Extracted && raidSnapshot.fieldIntelligenceTrade)
    {
        const auto &trade = *raidSnapshot.fieldIntelligenceTrade;
        fieldTradeBalance = trade.balance;
        if (fieldTradeBalance > std::numeric_limits<std::uint32_t>::max() - candidate.currency)
            return settlementFailure(RaidLifecycleError::InvalidProfile,
                "field trade balance exceeds the base currency limit", profile.revision, outcome);
        if (trade.frontierTransportPurchased)
        {
            auto &counts = candidate.raidIntelligence.counts[kFieldIntelligenceTargetMapId];
            auto &uses = counts[raidIntelligenceCategoryIndex(RaidIntelligenceCategory::Transport)];
            if (uses >= kRaidIntelligenceArchiveLimit)
                return settlementFailure(RaidLifecycleError::InvalidProfile,
                    "field trade exceeds the intelligence archive limit", profile.revision, outcome);
            ++uses;
        }
        candidate.currency += fieldTradeBalance;
    }
    std::vector<RaidExtractionPermissionDefinitionId> newlyUnlockedPermissions;
    if (outcome == RaidResultOutcome::Extracted &&
        raidSnapshot.credentialExtraction &&
        raidSnapshot.credentialExtraction->investigationCompleted)
    {
        const auto &permission =
            raidSnapshot.credentialExtraction->definition.permissionId;
        if (!candidate.raidExtractionPermissions.contains(permission))
            newlyUnlockedPermissions.push_back(permission);
    }
    std::vector<ItemDefinitionId> returned;
    if (outcome == RaidResultOutcome::Extracted)
    {
        for (const auto &[assetId, asset] : candidate.assets.records())
        {
            static_cast<void>(assetId);
            if (assetIsCarried(candidate, asset.instanceId))
            {
                returned.push_back(asset.definitionId);
            }
        }
        // Successful extraction confirms ownership but never rewrites the
        // location of a carried asset. Loot therefore stays in the exact
        // equipment slot or container cell chosen during the Raid. Future
        // carried roots (for example a vehicle cargo hold) must follow the
        // same location-preserving settlement rule.
    }

    ageLostRaidRecords(candidate);
    std::optional<RaidFireSupportResult> fireSupportResult;
    if (raidSnapshot.fireSupport)
    {
        fireSupportResult.emplace();
        const auto support = settleRaidFireSupportLoansInCandidate(candidate, content, outcome, *fireSupportResult);
        if (!support.valid)
            return settlementFailure(RaidLifecycleError::InvalidProfile, support.message, profile.revision, outcome);
    }
    std::map<RaidSquadRole,RaidFireSupportResult> squadResults;
    if (!raidSnapshot.squadMembers.empty() || !raidSnapshot.fireSupportCargo.empty())
    {
        const auto result = settleRaidSquadLoansInCandidate(candidate,content,outcome,squadResults,
            fireSupportResult ? &*fireSupportResult : nullptr);
        if (!result.valid) return settlementFailure(RaidLifecycleError::InvalidProfile,result.message,profile.revision,outcome);
    }
    std::set<AssetInstanceId> eraseIds;
    for (const auto &[assetId, asset] : candidate.assets.records())
    {
        const bool onGround =
            std::holds_alternative<RaidGroundAssetLocation>(asset.location) ||
            std::holds_alternative<RaidDroppedBackpackLocation>(asset.location) ||
            std::holds_alternative<RaidSceneContainerAssetLocation>(asset.location) ||
            std::holds_alternative<RaidCorpseContainerAssetLocation>(asset.location);
        if (onGround)
        {
            const std::set<AssetInstanceId> tree =
                assetTreeIds(candidate, assetId);
            eraseIds.insert(tree.begin(), tree.end());
        }
    }
    for (AssetInstanceId assetId : eraseIds)
    {
        static_cast<void>(candidate.assets.erase(assetId));
    }
    applySettledRaidBaseThreat(candidate);
    const RegionalOutpostThreatAdvance outpostThreat =
        applySettledRegionalRouteUsage(
            candidate,
            content,
            raidSnapshot.travel.routeIds);
    if (!outpostThreat.succeeded)
    {
        return settlementFailure(
            RaidLifecycleError::InvalidProfile,
            outpostThreat.message,
            profile.revision,
            outcome);
    }
    if (outcome == RaidResultOutcome::Extracted &&
        raidSnapshot.outpostRestoration.has_value() &&
        raidSnapshot.outpostRestoration->objectiveSecured)
    {
        const auto state = candidate.regionalOperations.outposts.find(
            raidSnapshot.outpostRestoration->outpostDefinitionId);
        if (state == candidate.regionalOperations.outposts.end() ||
            !state->second.established || !state->second.disrupted)
        {
            return settlementFailure(
                RaidLifecycleError::InvalidProfile,
                "outpost restoration target is no longer disrupted",
                profile.revision,
                outcome);
        }
        state->second.disrupted = false;
        state->second.shortcutOperationsSinceRestoration = 0U;
    }
    if (outcome == RaidResultOutcome::Extracted &&
        raidSnapshot.baseSiteClearance.has_value() &&
        raidSnapshot.baseSiteClearance->objectiveSecured)
    {
        const RegionalBaseSiteDefinition &definition =
            content.regionalBaseSite(
                raidSnapshot.baseSiteClearance->baseSiteDefinitionId);
        const auto state = candidate.regionalOperations.baseSites.find(
            definition.id);
        if (state == candidate.regionalOperations.baseSites.end() ||
            state->second.unlocked ||
            !definition.outpostDefinitionId.has_value())
        {
            return settlementFailure(
                RaidLifecycleError::InvalidProfile,
                "Base site clearance target is no longer locked",
                profile.revision,
                outcome);
        }
        auto outpost = candidate.regionalOperations.outposts.find(
            *definition.outpostDefinitionId);
        if (outpost == candidate.regionalOperations.outposts.end() ||
            outpost->second.unlocked)
        {
            return settlementFailure(
                RaidLifecycleError::InvalidProfile,
                "Base site clearance outpost state is invalid",
                profile.revision,
                outcome);
        }
        state->second.unlocked = true;
        outpost->second.unlocked = true;
    }
    std::uint32_t baseThreatReducedUnits{};
    if (outcome == RaidResultOutcome::Extracted &&
        raidSnapshot.basePerimeterSweep.has_value() &&
        raidSnapshot.basePerimeterSweep->objectiveSecured)
    {
        const RegionalBaseSiteDefinition &definition =
            content.regionalBaseSite(
                raidSnapshot.basePerimeterSweep->baseSiteDefinitionId);
        if (definition.nodeId !=
                candidate.regionalOperations.activeBaseNodeId ||
            raidSnapshot.basePerimeterSweep->threatReductionUnits == 0U ||
            raidSnapshot.basePerimeterSweep->threatReductionUnits >
                kBaseSiegeThreatThreshold)
        {
            return settlementFailure(
                RaidLifecycleError::InvalidProfile,
                "Base perimeter sweep target is no longer valid",
                profile.revision,
                outcome);
        }
        baseThreatReducedUnits =
            applyBasePerimeterSweepThreatReduction(
                candidate,
                raidSnapshot.basePerimeterSweep->threatReductionUnits);
    }
    std::optional<std::string> lostRecordId;
    if (outcome != RaidResultOutcome::Extracted)
    {
        const auto retained = retainRaidReloadMagazinesForLossInCandidate(
            candidate, content, raidSnapshot.raidId);
        if (!retained.valid)
            return settlementFailure(RaidLifecycleError::InvalidProfile,
                retained.message, profile.revision, outcome);
        lostRecordId = createLostRaidRecord(
            candidate, content, raidSnapshot, outcome);
    }
    if (outcome != RaidResultOutcome::Extracted)
    {
        candidate.currentHealth = playerHealthLimit(candidate);
        candidate.medicalStatus = MedicalStatusState{};
    }
    const std::uint32_t travelMinutes =
        outcome == RaidResultOutcome::PlayerDead
            ? raidSnapshot.travel.failureRegroupMinutes
            : raidSnapshot.travel.returnMinutes;
    if (!advanceProfileWorldTime(candidate, content, travelMinutes))
    {
        return settlementFailure(
            RaidLifecycleError::RevisionOverflow,
            "world clock cannot apply Raid return travel",
            profile.revision,
            outcome);
    }
    if (lostRecordId.has_value())
    {
        candidate.lostRaidRecords.at(*lostRecordId).createdWorldMinute =
            candidate.worldClock.elapsedWorldMinutes;
    }
    candidate.pendingRaid.reset();
    // Enrol the selected individual only on settlement. An abandoned first
    // deployment restores the original, still-unnamed combat resident.
    if (fireSupportResult && std::ranges::find(raidSnapshot.squadOrder,RaidSquadRole::Fire) != raidSnapshot.squadOrder.end())
    {
        const auto enrolled = candidate.squadRoster.try_emplace(RaidSquadRole::Fire).second;
        if (enrolled) candidate.fireSupportReplacement.reset();
    }
    if (fireSupportResult && fireSupportResult->died)
    {
        if (fireSupportResult->lostRecordId)
            candidate.lostRaidRecords.at(*fireSupportResult->lostRecordId).createdWorldMinute =
                candidate.worldClock.elapsedWorldMinutes;
        const auto casualty = applyRaidFireSupportCasualtyInCandidate(candidate, id);
        if (!casualty.valid)
            return settlementFailure(RaidLifecycleError::InvalidProfile, casualty.message, profile.revision, outcome);
    }
    const auto squadReturn = applyRaidSquadReturnInCandidate(candidate,raidSnapshot,squadResults,
        fireSupportResult ? &*fireSupportResult : nullptr);
    if (!squadReturn.valid) return settlementFailure(RaidLifecycleError::InvalidProfile,squadReturn.message,profile.revision,outcome);
    for (const auto &permission : newlyUnlockedPermissions)
        candidate.raidExtractionPermissions.insert(permission);
    static_cast<void>(applyBaseManufacturingThrough(candidate, content));
    static_cast<void>(applyBaseEngineeringTrainingThrough(candidate, content));
    if (supportsRaidNightRendezvousContent(content.contentVersion()) &&
        outcome == RaidResultOutcome::Extracted &&
        !raidSnapshot.selfRecovery && !raidSnapshot.outpostRestoration &&
        !raidSnapshot.baseSiteClearance && !raidSnapshot.basePerimeterSweep)
        candidate.nightRendezvousUnlocked = true;
    std::uint32_t rescuedOrdinary{};
    std::uint32_t rescuedInjured{};
    for (const auto *rescue : {&raidSnapshot.rescue, &raidSnapshot.nightRendezvous})
    {
        if (*rescue && (*rescue)->secured)
        {
            const bool specialist = raidSnapshot.specialistRescue && rescue == &raidSnapshot.rescue;
            rescuedOrdinary += specialist ? 1U : (*rescue)->ordinaryResidentCount;
            rescuedInjured += specialist ? 0U : (*rescue)->injuredResidentCount;
        }
    }
    candidate.committedSettlements.insert(id);
    candidate.lastRaidResult = LastRaidResult{
        id,
        outcome,
        std::move(returned),
        fieldTradeBalance,
        travelMinutes,
        rescuedOrdinary,
        rescuedInjured,
        lostRecordId,
        baseThreatReducedUnits};
    candidate.lastRaidResult->unlockedExtractionPermissions =
        std::move(newlyUnlockedPermissions);
    candidate.lastRaidResult->fuelExtractionPaid = fuel.has_value();
    candidate.lastRaidResult->fireSupport = std::move(fireSupportResult);
    candidate.lastRaidResult->squadResults = std::move(squadResults);
    if (raidSnapshot.wishFocus)
        candidate.lastRaidResult->wishReturn = summarizeBaseWishReturn(
            candidate, content, *raidSnapshot.wishFocus,
            outcome == RaidResultOutcome::Extracted);
    ++candidate.revision;
    const ProfileValidationResult validation =
        validateProfileState(candidate, content);
    if (!validation.valid)
    {
        return settlementFailure(
            RaidLifecycleError::InvalidProfile,
            validation.message,
            profile.revision,
            outcome);
    }
    profile = std::move(candidate);
    return {true, false, RaidLifecycleError::None, {},
            profile.revision, outcome};
}

RaidRollbackReceipt rollbackPendingRaidToBase(
    ProfileState &profile,
    const ContentRegistry &content)
{
    if (!profile.pendingRaid.has_value())
    {
        return {false, RaidLifecycleError::MissingPendingRaid,
                "no pending Raid can be rolled back", profile.revision};
    }
    if (profile.revision == std::numeric_limits<ProfileRevision>::max())
    {
        return {false, RaidLifecycleError::RevisionOverflow,
                "profile revision cannot advance", profile.revision};
    }

    ProfileState candidate = profile;
    std::set<AssetInstanceId> selfRecoveryAssetIds;
    if (candidate.pendingRaid->selfRecovery.has_value())
    {
        const RaidSelfRecoverySnapshot recovery =
            *candidate.pendingRaid->selfRecovery;
        for (const RaidSelfRecoveryRootSnapshot &root : recovery.roots)
        {
            selfRecoveryAssetIds.insert(root.assetId);
        }
        if (recovery.pursuit && recovery.pursuit->claimed)
        {
            if (!candidate.pendingRaid->startingAssets)
                return {false, RaidLifecycleError::InvalidProfile,
                        "pursuit rollback asset snapshot missing", profile.revision};
            const auto [record, added] = candidate.lostRaidRecords.emplace(
                recovery.sourceRecord.recordId, recovery.sourceRecord);
            if (!added && record->second != recovery.sourceRecord)
                return {false, RaidLifecycleError::InvalidProfile,
                        "pursuit original record changed", profile.revision};
        }
        else if (recovery.opened)
        {
            if (!candidate.lostRaidRecords.emplace(
                    recovery.sourceRecord.recordId,
                    recovery.sourceRecord).second)
            {
                return {false, RaidLifecycleError::InvalidProfile,
                        "self-recovery record cannot be restored",
                        profile.revision};
            }
            for (const RaidSelfRecoveryRootSnapshot &root : recovery.roots)
            {
                AssetRecord *asset = candidate.assets.findMutable(root.assetId);
                if (asset == nullptr)
                {
                    return {false, RaidLifecycleError::InvalidProfile,
                            "self-recovery asset cannot be restored",
                            profile.revision};
                }
                asset->location = LostRaidAssetLocation{
                    recovery.sourceRecord.recordId,
                    root.sourceSlot};
            }
        }
    }
    const int startingHealth = candidate.pendingRaid->startingHealth;
    const MedicalStatusState startingMedicalStatus =
        candidate.pendingRaid->startingMedicalStatus;
    const WorldClockState startingWorldClock =
        candidate.pendingRaid->travel.startingWorldClock;
    const BaseResourceState startingBaseResources =
        candidate.pendingRaid->travel.startingBaseResources;
    const BasePriorityState startingBasePriority =
        candidate.pendingRaid->travel.startingBasePriority;
    const BaseMoraleState startingBaseMorale =
        candidate.pendingRaid->travel.startingBaseMorale;
    const BaseCommunityEventState startingBaseCommunityEvent =
        candidate.pendingRaid->travel.startingBaseCommunityEvent;
    const BaseConstructionState startingBaseConstruction =
        candidate.pendingRaid->travel.startingBaseConstruction;
    const BaseWorkforceState startingBaseWorkforce =
        candidate.pendingRaid->travel.startingBaseWorkforce;
    const std::uint32_t startingBedCapacity =
        candidate.pendingRaid->travel.startingBedCapacity;
    const std::uint32_t startingInjuredResidents =
        candidate.pendingRaid->travel.startingInjuredResidents;
    const BaseProfessionCounts startingInjuredByProfession =
        candidate.pendingRaid->travel.startingInjuredByProfession;
    const BaseResidentMedicalState startingResidentMedical =
        candidate.pendingRaid->travel.startingResidentMedical;
    const RaidIntelligenceArchiveState startingRaidIntelligence =
        candidate.pendingRaid->travel.startingRaidIntelligence;
    const bool restoreRegionalOperations =
        candidate.pendingRaid->rulesVersion ==
            "regional-route-network-17" ||
        candidate.pendingRaid->rulesVersion ==
            "regional-outpost-restoration-18" ||
        candidate.pendingRaid->rulesVersion ==
            "regional-base-site-clearance-19" ||
        candidate.pendingRaid->rulesVersion ==
            "regional-base-perimeter-sweep-20" ||
        candidate.pendingRaid->rulesVersion ==
            "procedural-playable-outdoor-layout-21";
    const RegionalOperationsState startingRegionalOperations =
        candidate.pendingRaid->travel.startingRegionalOperations;
    const BaseSiegeState startingBaseSiege =
        candidate.pendingRaid->travel.startingBaseSiege;
    std::set<AssetInstanceId> generatedLoot;
    for (const RaidLootSnapshot &loot : candidate.pendingRaid->loot)
    {
        if (candidate.pendingRaid->startingAssets) break;
        if (selfRecoveryAssetIds.contains(loot.assetId))
        {
            continue;
        }
        if (loot.collected)
        {
            if (!consumeCollectedLoot(candidate, loot))
            {
                return {false, RaidLifecycleError::InvalidProfile,
                        "collected Loot cannot be rolled back",
                        profile.revision};
            }
        }
        else
        {
            generatedLoot.insert(loot.assetId);
        }
    }
    for (AssetInstanceId assetId : generatedLoot)
    {
        static_cast<void>(candidate.assets.erase(assetId));
    }
    if (candidate.pendingRaid->startingAssets)
        candidate.assets = *candidate.pendingRaid->startingAssets;
    candidate.currentHealth = startingHealth;
    candidate.medicalStatus = startingMedicalStatus;
    candidate.worldClock = startingWorldClock;
    static_cast<void>(applyRecoveryTaskThrough(candidate));
    candidate.baseResources = startingBaseResources;
    candidate.basePriority = startingBasePriority;
    candidate.baseMorale = startingBaseMorale;
    candidate.baseCommunityEvent = startingBaseCommunityEvent;
    candidate.baseConstruction = startingBaseConstruction;
    if (!candidate.baseConstruction.facilities.contains(kBaseGeneratorFacilityId))
    {
        for (auto &[site, placements] : candidate.baseFacilityLayout.placements)
        {
            static_cast<void>(site);
            placements.erase(kBaseGeneratorFacilityId);
        }
    }
    candidate.baseWorkforce = startingBaseWorkforce;
    candidate.basePopulation.bedCapacity = startingBedCapacity;
    candidate.basePopulation.injuredResidents = startingInjuredResidents;
    candidate.basePopulation.injuredByProfession =
        startingInjuredByProfession;
    candidate.residentMedical = startingResidentMedical;
    if (const auto &treatment = startingResidentMedical.activeTreatment; treatment && treatment->squadPatient)
    {
        auto patient = candidate.squadRoster.find(*treatment->squadPatient);
        if (patient == candidate.squadRoster.end())
            return {false,RaidLifecycleError::InvalidProfile,"missing patient during raid rollback",profile.revision};
        patient->second.status = RaidSquadResidentStatus::Wounded;
    }
    candidate.raidIntelligence = startingRaidIntelligence;
    if (restoreRegionalOperations)
    {
        candidate.regionalOperations = startingRegionalOperations;
    }
    candidate.baseSiege = startingBaseSiege;
    candidate.emergencyPower = candidate.pendingRaid->travel.startingEmergencyPower;
    if (candidate.baseManufacturing.activeOrder)
        candidate.baseManufacturing.activeOrder->emergencyPowerBonusMinutes =
            candidate.pendingRaid->travel.startingManufacturingPowerBonusMinutes;
    candidate.pendingRaid.reset();
    candidate.lastRaidResult.reset();
    ++candidate.revision;

    const ProfileValidationResult validation =
        validateProfileState(candidate, content);
    if (!validation.valid)
    {
        return {false, RaidLifecycleError::InvalidProfile,
                validation.message, profile.revision};
    }
    profile = std::move(candidate);
    return {true, RaidLifecycleError::None, {}, profile.revision};
}

bool raidBackpackPlacementValid(
    const PendingRaidSnapshot &raid,
    const MapDefinition &map,
    const RaidDroppedBackpackLocation &location) noexcept
{
    if (!raid.backpackRecoveryEnabled || location.raidId != raid.raidId ||
        !std::isfinite(location.position.x) || !std::isfinite(location.position.y))
        return false;

    ContentRect walkable = map.walkableBounds;
    std::span<const ContentRect> blockers{raid.spatialLayout.ballisticBlockers};
    if (location.spaceId != outdoorRaidSpaceId())
    {
        const auto interior = std::find_if(raid.interiors.begin(), raid.interiors.end(),
            [&](const auto &space) { return space.id == location.spaceId; });
        if (interior == raid.interiors.end())
            return false;
        walkable = {{}, interior->worldSize};
        blockers = interior->ballisticBlockers;
    }

    const Rect bounds = raidBackpackGroundBounds(location.position);
    if (bounds.position.x < walkable.position.x || bounds.position.y < walkable.position.y ||
        bounds.position.x + bounds.size.x > walkable.position.x + walkable.size.x ||
        bounds.position.y + bounds.size.y > walkable.position.y + walkable.size.y)
        return false;
    return std::none_of(blockers.begin(), blockers.end(), [&](const ContentRect &blocker) {
        return bounds.position.x < blocker.position.x + blocker.size.x &&
            bounds.position.x + bounds.size.x > blocker.position.x &&
            bounds.position.y < blocker.position.y + blocker.size.y &&
            bounds.position.y + bounds.size.y > blocker.position.y;
    });
}

namespace
{
InventoryReceipt backpackFailure(
    const ProfileState &profile, DomainErrorCode error, const char *message)
{
    return {false, false, error, message, profile.revision};
}

bool backpackAccessMatches(const ProfileState &profile, const RaidReloadWorldAccess &access)
{
    return profile.pendingRaid && profile.pendingRaid->backpackRecoveryEnabled &&
        access.activity && access.activity->activity == WeaponActionActivity::Raid &&
        weaponActionScopeMatches(profile, *access.activity) &&
        access.observation && access.currentObservation &&
        access.observation->matches(*access.currentObservation) &&
        access.observation->spaceId == access.spaceId &&
        access.observation->observer.x == access.playerCenter.x &&
        access.observation->observer.y == access.playerCenter.y;
}

std::optional<InventoryReceipt> backpackTransactionStatus(
    const ProfileState &profile, const CommandContext &context)
{
    if (context.transactionId.empty())
        return backpackFailure(profile, DomainErrorCode::InvalidTransaction, "transaction ID must not be empty");
    if (profile.committedTransactions.contains(context.transactionId))
        return InventoryReceipt{true, true, DomainErrorCode::None, {}, profile.revision};
    if (context.expectedRevision != profile.revision)
        return backpackFailure(profile, DomainErrorCode::StaleRevision, "profile revision is stale");
    if (profile.revision == std::numeric_limits<ProfileRevision>::max())
        return backpackFailure(profile, DomainErrorCode::RevisionOverflow, "profile revision cannot advance");
    return std::nullopt;
}

bool backpackInReach(Vec2 point, Vec2 player) noexcept
{
    const float dx = point.x - player.x, dy = point.y - player.y;
    return dx * dx + dy * dy <= kRaidBackpackInteractionRange * kRaidBackpackInteractionRange;
}

InventoryReceipt moveBackpack(
    ProfileState &profile, AssetRecord &asset, AssetLocation location, const CommandContext &context)
{
    static_assert(std::is_nothrow_move_assignable_v<AssetLocation>);
    // Allocate the transaction record before the single no-throw ownership change.
    profile.committedTransactions.insert(context.transactionId);
    asset.location = std::move(location);
    ++profile.revision;
    return {true, false, DomainErrorCode::None, {}, profile.revision};
}
}

InventoryReceipt dropRaidBackpack(
    ProfileState &profile,
    const ContentRegistry &content,
    AssetInstanceId assetId,
    Vec2 landing,
    const CommandContext &context,
    const RaidReloadWorldAccess &access,
    std::span<const AssetInstanceId> lockedAssets)
{
    if (!backpackAccessMatches(profile, access))
        return backpackFailure(profile, DomainErrorCode::IllegalDestination,
            "backpack recovery requires current Raid access");
    if (const auto receipt = backpackTransactionStatus(profile, context))
        return *receipt;

    auto *asset = profile.assets.findMutable(assetId);
    const auto *equipped = asset ? std::get_if<EquippedAssetLocation>(&asset->location) : nullptr;
    const auto &raid = *profile.pendingRaid;
    if (!asset || !equipped || equipped->slot != EquipmentSlotKind::Backpack ||
        asset->quantity != 1U || !itemCanEquipInSlot(content.item(asset->definitionId), EquipmentSlotKind::Backpack) ||
        !raidBackpackHasDeploymentOrigin(raid, *asset))
        return backpackFailure(profile, DomainErrorCode::MissingAsset, "equipped backpack is unavailable");
    if (!lockedAssets.empty())
    {
        const auto tree = assetTreeIds(profile, assetId);
        if (std::any_of(lockedAssets.begin(), lockedAssets.end(),
            [&](AssetInstanceId id) { return tree.contains(id); }))
            return backpackFailure(profile, DomainErrorCode::IllegalDestination, "backpack is in use");
    }

    RaidDroppedBackpackLocation location{raid.raidId, access.spaceId, landing};
    const bool atFeet = landing.x == access.playerCenter.x && landing.y == access.playerCenter.y;
    if (!backpackInReach(landing, access.playerCenter) ||
        !raidBackpackPlacementValid(raid, content.map(raid.mapDefinitionId), location) ||
        (!atFeet && !access.observation->pointVisible(landing)))
        return backpackFailure(profile, DomainErrorCode::IllegalDestination, "backpack drop position is blocked");
    return moveBackpack(profile, *asset, std::move(location), context);
}

InventoryReceipt pickupRaidBackpack(
    ProfileState &profile,
    const ContentRegistry &content,
    AssetInstanceId assetId,
    const CommandContext &context,
    const RaidReloadWorldAccess &access)
{
    if (!backpackAccessMatches(profile, access))
        return backpackFailure(profile, DomainErrorCode::IllegalDestination,
            "backpack recovery requires current Raid access");
    if (const auto receipt = backpackTransactionStatus(profile, context))
        return *receipt;

    auto *asset = profile.assets.findMutable(assetId);
    const auto *ground = asset ? std::get_if<RaidDroppedBackpackLocation>(&asset->location) : nullptr;
    const auto &raid = *profile.pendingRaid;
    if (!ground || ground->raidId != raid.raidId || ground->spaceId != access.spaceId)
        return backpackFailure(profile, DomainErrorCode::IllegalDestination,
            "backpack is outside current observation");
    if (!backpackInReach(ground->position, access.playerCenter))
        return backpackFailure(profile, DomainErrorCode::IllegalDestination, "backpack is too far away");
    if (asset->quantity != 1U || !itemCanEquipInSlot(content.item(asset->definitionId), EquipmentSlotKind::Backpack) ||
        !raidBackpackHasDeploymentOrigin(raid, *asset) ||
        !raidBackpackPlacementValid(raid, content.map(raid.mapDefinitionId), *ground))
        return backpackFailure(profile, DomainErrorCode::InvalidProfile, "dropped Raid backpack is invalid");
    if (!access.observation->pointVisible(ground->position))
        return backpackFailure(profile, DomainErrorCode::IllegalDestination,
            "backpack is outside current observation");
    if (equippedAsset(profile, EquipmentSlotKind::Backpack))
        return backpackFailure(profile, DomainErrorCode::Capacity, "backpack slot must be empty");
    return moveBackpack(profile, *asset, EquippedAssetLocation{EquipmentSlotKind::Backpack}, context);
}

namespace
{
InventoryReceipt pickupRaidLootImpl(
    ProfileState &profile,
    const ContentRegistry &content,
    AssetInstanceId assetId,
    const CommandContext &context,
    const RaidVisibilityProjection *observation,
    const RaidObservationKey *currentObservation,
    const RaidReloadWorldAccess *reloadAccess,
    bool searchingFieldCache)
{
    const bool cached = profile.pendingRaid && profile.pendingRaid->fieldClueCache &&
        profile.pendingRaid->fieldClueCache->rewardAssetId == assetId;
    if (cached != searchingFieldCache)
        return {false, false, DomainErrorCode::IllegalDestination, "FIELD CACHE UNAVAILABLE", profile.revision};
    if (const auto *backpack = profile.assets.find(assetId);
        backpack && std::holds_alternative<RaidDroppedBackpackLocation>(backpack->location))
    {
        if (!reloadAccess)
            return backpackFailure(profile, DomainErrorCode::IllegalDestination,
                "backpack recovery requires current Raid access");
        return pickupRaidBackpack(profile, content, assetId, context, *reloadAccess);
    }
    if (const auto *magazine = profile.assets.find(assetId);
        magazine && std::holds_alternative<RaidDroppedMagazineLocation>(magazine->location))
    {
        if (!reloadAccess)
            return {false, false, DomainErrorCode::IllegalDestination,
                "dropped magazine requires current world access", profile.revision};
        return pickupDroppedMagazine(profile, content, assetId, context, *reloadAccess);
    }
    if (const auto *cell = profile.assets.find(assetId); cell && std::holds_alternative<RaidDroppedBatteryLocation>(cell->location))
        return pickupDroppedBattery(profile, content, assetId, context, observation, currentObservation);

    const AssetRecord *asset = profile.assets.find(assetId);
    if (asset == nullptr ||
        !std::holds_alternative<RaidGroundAssetLocation>(asset->location))
    {
        return {false, false, DomainErrorCode::MissingAsset,
                "Raid Loot is not on the ground", profile.revision};
    }
    if (!profile.pendingRaid.has_value())
    {
        return {false, false, DomainErrorCode::InvalidProfile,
                "Raid Loot has no pending Raid", profile.revision};
    }
    const auto snapshot = std::find_if(
        profile.pendingRaid->loot.begin(),
        profile.pendingRaid->loot.end(),
        [assetId](const RaidLootSnapshot &loot)
        { return loot.assetId == assetId && !loot.collected; });
    if (snapshot == profile.pendingRaid->loot.end())
    {
        return {false, false, DomainErrorCode::InvalidProfile,
                "Raid Loot snapshot is unavailable", profile.revision};
    }

    const ItemDefinition &definition = content.item(asset->definitionId);
    {
        const Vec2 size=definition.worldRenderSize;
        const Rect bounds{{snapshot->position.x-size.x*0.5F,snapshot->position.y-size.y*0.5F},size};
        if(!observation || !currentObservation || !observation->matches(*currentObservation) || observation->spaceId!=snapshot->spaceId ||
           !observation->boundsVisible(bounds))
            return {false,false,DomainErrorCode::IllegalDestination,"Raid Loot is outside observed space",profile.revision};
        const auto p=observation->observer;
        const float dx=p.x-snapshot->position.x,dy=p.y-snapshot->position.y;
        if(dx*dx+dy*dy>72.0F*72.0F)
            return {false,false,DomainErrorCode::IllegalDestination,"Raid Loot is no longer in range",profile.revision};
    }
    const auto commitMove = [&](const InventoryCommand &command)
    {
        snapshot->collected = true;
        InventoryReceipt receipt;
        try
        {
            receipt = executeInventory(
                profile,
                content,
                command,
                context);
        }
        catch (...)
        {
            snapshot->collected = false;
            throw;
        }
        if (!receipt.succeeded)
        {
            snapshot->collected = false;
        }
        return receipt;
    };
    if (searchingFieldCache)
    {
        // A search transfers the entire frozen instance. A partial merge would
        // destroy its identity or leave part of a supposedly empty cache behind.
        for (auto slot : {EquipmentSlotKind::Backpack, EquipmentSlotKind::ChestRig})
            for (const auto &container : carriedContainers(profile, content, slot))
                for (auto orientation : {ItemOrientation::Degrees0, ItemOrientation::Degrees90})
                    if (canUseItemOrientation(definition, orientation))
                        if (const auto cell = findFirstProfileFit(profile, content, container, definition, orientation))
                            return commitMove(InventoryMoveCommand{assetId, 0, {container, *cell}, orientation});
        return {false, false, DomainErrorCode::Capacity, "FIELD CACHE STORAGE FULL", profile.revision};
    }
    for (EquipmentSlotKind slot : {
             EquipmentSlotKind::PrimaryWeapon,
             EquipmentSlotKind::SecondaryWeapon,
             EquipmentSlotKind::Sidearm,
             EquipmentSlotKind::ChestRig,
             EquipmentSlotKind::Backpack,
             EquipmentSlotKind::Helmet,
             EquipmentSlotKind::BodyArmor,
             EquipmentSlotKind::QuickMelee})
    {
        if (itemCanEquipInSlot(definition, slot) &&
            !equippedAsset(profile, slot).has_value())
        {
            return commitMove(InventoryEquipCommand{assetId, slot});
        }
    }
    for (EquipmentSlotKind slot : {
             EquipmentSlotKind::Backpack,
             EquipmentSlotKind::ChestRig})
    {
        for (ProfileContainerId container :
             carriedContainers(profile, content, slot))
        {
            for (const auto &[candidateId, candidate] :
                 profile.assets.records())
            {
                static_cast<void>(candidateId);
                const auto *stored =
                    std::get_if<StoredAssetLocation>(&candidate.location);
                if (stored == nullptr || stored->container != container ||
                    candidate.definitionId != asset->definitionId ||
                    candidate.reliefBatchId != asset->reliefBatchId ||
                    definition.maxStackSize <= 1 ||
                    candidate.quantity >= definition.maxStackSize)
                {
                    continue;
                }
                return commitMove(
                    InventoryMoveCommand{
                        assetId,
                        0,
                        *stored,
                        candidate.orientation});
            }
            const auto origin = findFirstProfileFit(
                profile,
                content,
                container,
                definition,
                asset->orientation);
            if (!origin.has_value())
            {
                continue;
            }
            return commitMove(
                InventoryMoveCommand{
                    assetId,
                    0,
                    StoredAssetLocation{container, *origin},
                    asset->orientation});
        }
    }
    return {false, false, DomainErrorCode::Capacity,
            "equipped containers cannot hold this Loot", profile.revision};
}
}

InventoryReceipt pickupRaidLoot(
    ProfileState &profile, const ContentRegistry &content, AssetInstanceId assetId,
    const CommandContext &context, const RaidVisibilityProjection *observation,
    const RaidObservationKey *currentObservation, const RaidReloadWorldAccess *reloadAccess)
{
    return pickupRaidLootImpl(profile, content, assetId, context, observation, currentObservation, reloadAccess, false);
}

InventoryReceipt collectRaidFieldCache(ProfileState &profile, const ContentRegistry &content,
    const CommandContext &context, const RaidVisibilityProjection &observation, const RaidObservationKey &key)
{
    if (!profile.pendingRaid || !profile.pendingRaid->fieldClueCache ||
        profile.committedTransactions.contains(context.transactionId))
        return {false, false, DomainErrorCode::IllegalDestination, "FIELD CACHE UNAVAILABLE", profile.revision};
    return pickupRaidLootImpl(profile, content, profile.pendingRaid->fieldClueCache->rewardAssetId,
        context, &observation, &key, nullptr, true);
}
