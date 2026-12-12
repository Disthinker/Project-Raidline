#include "profile_validation.h"
#include "inventory_domain.h"
#include "raid_fire_support_domain.h"
#include "raid_lifecycle.h"
#include "raid_squad_domain.h"
#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>
#include <numeric>

namespace profile_validation
{
namespace
{
bool isHospitalLungeSlot(const RaidEnemySnapshot &enemy)
{
        return enemy.spaceId == kHospitalFloorplanSpaceId &&
            enemy.position.x == kHospitalLowLungeSpawnPosition.x &&
            enemy.position.y == kHospitalLowLungeSpawnPosition.y;
}
}

ProfileValidationResult PendingRaidChecks::validateLoot()
{
    std::set<AssetInstanceId> snapshotLoot;
    std::set<std::uint32_t> snapshotSlots;
    bool foundNightVisionSlot{};
    bool foundHospitalPharmacySlot{};
    bool foundHospitalSplintSlot{};
    bool foundDepotMaterial{};
    hospitalFractureEncounter =
        raid.mapDefinitionId == kHospitalFloorplanMapId && regionalMissionCount == 0U &&
        supportsRaidFractureContent(content.contentVersion()) &&
        std::any_of(raid.enemies.begin(), raid.enemies.end(), [&](const auto &enemy) {
            return isHospitalLungeSlot(enemy) && isLowLungeEnemyVariant(enemy.variant);
        });
    bool foundSealedCrateLoot{};
    bool foundFuelLoot{};
    std::optional<std::uint32_t> firstSelectedFreightKeySlot;
    std::optional<std::uint32_t> firstSelectedBlueprintResourceSlot;
    std::optional<std::uint32_t> blueprintSlot;
    const bool blueprintRaid = supportsArmorReadinessContent(content.contentVersion()) &&
        raid.mapDefinitionId == kArmorRepairBlueprintMapId &&
        !resourceEcologyRules && regionalMissionCount == 0U;
    std::optional<std::uint32_t> firstTradeResourceSlot;
    std::optional<std::uint32_t> tradeDocumentSlot;
    if (raid.fieldIntelligenceTrade)
    {
        const auto &trade = *raid.fieldIntelligenceTrade;
        if (trade.hasBarteredOffer() && !supportsFieldBarterContent(content.contentVersion()))
            return {false, "field barter is unavailable in this content"};
        if (!supportsFieldIntelligenceTradeContent(content.contentVersion()) ||
            raid.mapDefinitionId != kFieldIntelligenceSourceMapId ||
            resourceEcologyRules || regionalMissionCount != 0U ||
            (trade.extraCategory != RaidIntelligenceCategory::Resource &&
             trade.extraCategory != RaidIntelligenceCategory::Enemy) ||
            std::none_of(raidMap->fieldIntelligenceTradePositions.begin(),
                raidMap->fieldIntelligenceTradePositions.end(), [&](Vec2 point) {
                    return point.x == trade.position.x && point.y == trade.position.y;
                }))
            return {false, "pending Raid field intelligence trade is outside its ordinary Riverside activity"};

        const auto &target = content.map(kFieldIntelligenceTargetMapId);
        const auto transport = RaidIntelligenceCategory::Transport;
        const std::uint32_t spent =
            (trade.transportPurchased ? raidMap->operationBriefing.price(transport) : 0U) +
            (trade.extraPurchased ? raidMap->operationBriefing.price(trade.extraCategory) : 0U) +
            (trade.frontierTransportPurchased ? target.operationBriefing.price(transport) : 0U);
        const std::uint32_t proceeds = trade.fileSold ? kFieldIntelligenceSalePrice : 0U;
        if (spent > proceeds || trade.balance != proceeds - spent ||
            (trade.transportPurchased && !raid.intelligence.has(transport)) ||
            (trade.extraPurchased && !raid.intelligence.has(trade.extraCategory)) ||
            trade.balance > std::numeric_limits<std::uint32_t>::max() - profile.currency ||
            (trade.frontierTransportPurchased &&
             profile.raidIntelligence.count(kFieldIntelligenceTargetMapId, transport) ==
                    kRaidIntelligenceArchiveLimit))
            return {false, "pending Raid field intelligence trade balance or entitlement is invalid"};
    }
    if ((raid.freightKeyLootSlotId &&
         (raid.mapDefinitionId != kFreightKeySourceMapId || resourceEcologyRules || regionalMissionCount != 0U)) ||
        (raid.sealedFreightCrate &&
         (raid.mapDefinitionId != kFreightCrateMapId || regionalMissionCount != 0U)))
        return {false, "pending Raid freight snapshot is outside ordinary activity"};
    if (raid.fuelExtractionLootAssetId &&
        (!supportsFuelExtractionContent(content.contentVersion()) ||
         raid.mapDefinitionId != kFreightCrateMapId || regionalMissionCount != 0U ||
         !raid.sealedFreightCrate))
        return {false, "pending Raid fuel extraction is outside ordinary Frontier activity"};
    for (std::size_t lootIndex{};
         lootIndex < raid.loot.size(); ++lootIndex)
    {
        const RaidLootSnapshot &loot = raid.loot[lootIndex];
        const AssetRecord *asset = profile.assets.find(loot.assetId);
        const std::size_t regularSlotCount = resourceEcologyRules
            ? expectedResourceLootCount
            : raidMap->raidLootSlots.size();
        const std::size_t advancedSlotCount =
            raidMap->highRisk.advancedLootSlots.size();
        bool validSlot{};
        bool validPosition{};
        bool nightVisionSlot{};
        bool hospitalFloorplanSlot{};
        bool hospitalPharmacySlot{};
        bool hospitalSplintSlot{};
        bool freightKeySlot{};
        bool sealedFreightSlot{};
        bool fuelSlot{};
        const RaidSelfRecoveryRootSnapshot *recoveryRoot{};
        if (raid.selfRecovery.has_value())
        {
            const auto found = std::find_if(
                raid.selfRecovery->roots.begin(),
                raid.selfRecovery->roots.end(),
                [&](const RaidSelfRecoveryRootSnapshot &root)
                { return root.assetId == loot.assetId; });
            if (found != raid.selfRecovery->roots.end())
            {
                recoveryRoot = &*found;
            }
        }
        if (recoveryRoot != nullptr)
        {
            validSlot = loot.slotIndex == recoveryRoot->lootSlotIndex;
            validPosition = loot.position.x == recoveryRoot->position.x &&
                loot.position.y == recoveryRoot->position.y &&
                !loot.requiresHighRisk &&
                loot.spaceId == outdoorRaidSpaceId();
        }
        else if (loot.spaceId == outdoorRaidSpaceId())
        {
            validSlot = loot.requiresHighRisk
                ? loot.slotIndex >= regularSlotCount &&
                      loot.slotIndex < regularSlotCount + advancedSlotCount
                : loot.slotIndex < regularSlotCount;
            if (validSlot)
            {
                if (raid.fieldIntelligenceTrade && !loot.requiresHighRisk &&
                    raidMap->raidLootSlots[loot.slotIndex].route == "resource" &&
                    (!firstTradeResourceSlot || loot.slotIndex < *firstTradeResourceSlot))
                    firstTradeResourceSlot = loot.slotIndex;
                if (blueprintRaid && !loot.requiresHighRisk &&
                    raidMap->raidLootSlots[loot.slotIndex].route == "resource" &&
                    (!firstSelectedBlueprintResourceSlot ||
                     loot.slotIndex < *firstSelectedBlueprintResourceSlot))
                {
                    firstSelectedBlueprintResourceSlot = loot.slotIndex;
                }
                if (raid.freightKeyLootSlotId && !loot.requiresHighRisk)
                {
                    const auto &slot = raidMap->raidLootSlots[loot.slotIndex];
                    if (slot.route == "central")
                    {
                        if (!firstSelectedFreightKeySlot || loot.slotIndex < *firstSelectedFreightKeySlot)
                            firstSelectedFreightKeySlot = loot.slotIndex;
                        freightKeySlot = slot.id == *raid.freightKeyLootSlotId;
                    }
                }
                const RaidAnchorPlacementSnapshot *anchor =
                    districtLayoutRules && !resourceEcologyRules
                        ? findRaidAnchorPlacement(
                              raid.spatialLayout,
                              raidIndexedAnchorId("loot", lootIndex))
                        : nullptr;
                if (districtLayoutRules)
                {
                    if (loot.requiresHighRisk)
                    {
                        const std::size_t ordinal = loot.slotIndex -
                            regularSlotCount;
                        if (highRiskCrisisRules &&
                            raid.highRiskCrisis.has_value())
                        {
                            const auto point = std::find_if(
                                raid.spatialLayout.resourcePoints.begin(),
                                raid.spatialLayout.resourcePoints.end(),
                                [&](const RaidResourcePointSnapshot &value)
                                {
                                    return value.instanceId ==
                                        raid.highRiskCrisis
                                            ->resourcePointInstanceId;
                                });
                            if (point !=
                                raid.spatialLayout.resourcePoints.end())
                            {
                                validPosition =
                                    loot.resourcePointInstanceId ==
                                        point->instanceId &&
                                    loot.resourcePointSlotIndex ==
                                        point->capacity + ordinal &&
                                    loot.position.x ==
                                        point->bounds.position.x +
                                            point->bounds.size.x *
                                                static_cast<float>(
                                                    ordinal + 1U) /
                                                static_cast<float>(
                                                    advancedSlotCount +
                                                    1U) &&
                                    loot.position.y ==
                                        point->bounds.position.y +
                                            point->bounds.size.y * 0.5F;
                            }
                        }
                        else
                        {
                            const auto *resource =
                                findRaidAnchorPlacement(
                                    raid.spatialLayout,
                                    kRaidAnchorAdvancedResource);
                            validPosition = resource != nullptr &&
                                loot.position.x ==
                                    resource->bounds.position.x +
                                        resource->bounds.size.x *
                                            static_cast<float>(
                                                ordinal + 1U) /
                                            static_cast<float>(
                                                advancedSlotCount + 1U) &&
                                loot.position.y ==
                                    resource->bounds.position.y +
                                        resource->bounds.size.y * 0.5F;
                        }
                    }
                    else if (!resourceEcologyRules)
                        validPosition = anchor != nullptr &&
                            anchor->kind == RaidMapAnchorKind::Loot &&
                            loot.position.x ==
                                anchor->bounds.position.x +
                                    anchor->bounds.size.x * 0.5F &&
                            loot.position.y ==
                                anchor->bounds.position.y +
                                    anchor->bounds.size.y * 0.5F;
                    else
                    {
                        const auto point = std::find_if(
                            raid.spatialLayout.resourcePoints.begin(),
                            raid.spatialLayout.resourcePoints.end(),
                            [&](const RaidResourcePointSnapshot &value)
                            {
                                return value.instanceId ==
                                    loot.resourcePointInstanceId;
                            });
                        if (point != raid.spatialLayout.resourcePoints.end() &&
                            loot.resourcePointSlotIndex < point->capacity)
                        {
                            const Vec2 expected =
                                raidResourcePointLootPosition(
                                    *point,
                                    loot.resourcePointSlotIndex);
                            std::size_t pointBase{};
                            for (const RaidResourcePointSnapshot &value :
                                 raid.spatialLayout.resourcePoints)
                            {
                                if (value.instanceId == point->instanceId)
                                    break;
                                pointBase += value.capacity;
                            }
                            validSlot = loot.slotIndex == pointBase +
                                loot.resourcePointSlotIndex;
                            validPosition = loot.position.x == expected.x &&
                                loot.position.y == expected.y;
                        }
                    }
                }
                else
                {
                    const Vec2 expected = loot.requiresHighRisk
                        ? raidMap->highRisk.advancedLootSlots[
                              loot.slotIndex - regularSlotCount].position
                        : raidMap->raidLootSlots[loot.slotIndex].position;
                    validPosition = loot.position.x == expected.x &&
                        loot.position.y == expected.y;
                }
            }
        }
        else if (!loot.requiresHighRisk)
        {
            std::size_t firstInteriorSlot =
                regularSlotCount + advancedSlotCount;
            for (const RaidInteriorDefinition &interior :
                 raidMap->interiors)
            {
                const std::size_t end =
                    firstInteriorSlot + interior.lootSlots.size();
                if (loot.spaceId == interior.id)
                {
                    if (interior.id == kHospitalDepotSpaceId)
                    {
                        const auto &materials = content.lootTable(interior.lootTableId).snapshotEntries(raid.firstBatchItemSources);
                        const bool matchesRoll = std::any_of(materials.begin(), materials.end(),
                            [&](const LootContentEntry &entry) {
                                return loot.definitionId == entry.itemDefinitionId &&
                                    loot.quantity >= entry.minimumQuantity && loot.quantity <= entry.maximumQuantity;
                            });
                        if (!hospitalDepotRaid || foundDepotMaterial || loot.sceneContainerAssetId || !matchesRoll)
                            return {false, "pending Raid depot material is invalid"};
                        foundDepotMaterial = true;
                    }
                    validSlot = loot.slotIndex >= firstInteriorSlot &&
                        loot.slotIndex < end;
                    if (validSlot)
                    {
                        const auto &slot = interior.lootSlots[loot.slotIndex - firstInteriorSlot];
                        const Vec2 expected = slot.position;
                        validPosition = loot.position.x == expected.x &&
                            loot.position.y == expected.y;
                        nightVisionSlot = isHospitalNightVisionLootSlot(raid.mapDefinitionId, interior.id, slot.id);
                        hospitalFloorplanSlot = isHospitalFloorplanLootSlot(raid.mapDefinitionId, interior.id, slot.id);
                        hospitalPharmacySlot = isHospitalPharmacyLootSlot(raid.mapDefinitionId, interior.id, slot.id);
                        hospitalSplintSlot = isHospitalFractureLootSlot(raid.mapDefinitionId, interior.id, slot.id);
                        sealedFreightSlot = raid.sealedFreightCrate && interior.id == kFreightCrateSpaceId &&
                            slot.id == kFreightCrateSlotId;
                        fuelSlot = raid.fuelExtractionLootAssetId && interior.id == kFreightCrateSpaceId &&
                            slot.id == kRaidFuelLootSlotId;
                    }
                    break;
                }
                firstInteriorSlot = end;
            }
        }
        if (loot.sceneContainerAssetId != 0U)
        {
            const auto *root = profile.assets.find(loot.sceneContainerAssetId);
            const auto *scene = root ? std::get_if<RaidSceneContainerAssetLocation>(&root->location) : nullptr;
            if (!scene || scene->spaceId != loot.spaceId || loot.requiresHighRisk ||
                (!loot.collected && raidSceneContainerRoot(profile, loot.assetId) != loot.sceneContainerAssetId))
                return {false, "Raid scene Loot frozen origin is invalid"};
        }
        if (loot.assetId == 0 || loot.definitionId.value().empty() ||
            loot.quantity == 0 ||
            !snapshotLoot.insert(loot.assetId).second ||
            !snapshotSlots.insert(loot.slotIndex).second || !validSlot ||
            !validPosition ||
            !std::isfinite(loot.position.x) ||
            !std::isfinite(loot.position.y) ||
            (!loot.collected && asset == nullptr) ||
            (asset != nullptr &&
             !groundAssetIds.contains(loot.assetId) &&
             !assetIsCarried(profile, loot.assetId) &&
             !raidSceneContainerRoot(profile, loot.assetId) &&
             !(loot.collected && raidDroppedBackpackRoot(profile, loot.assetId))) ||
            (asset != nullptr &&
             asset->definitionId != loot.definitionId))
        {
            return {false, "pending Raid Loot ownership is invalid"};
        }
        bool fixedResourceOptic = false;
        if (highRiskCrisisRules && loot.requiresHighRisk &&
            raid.highRiskCrisis.has_value())
        {
            if (raid.highRiskCrisis->roadBlockade && loot.slotIndex == regularSlotCount)
            {
                if (loot.definitionId != kBlockadeSalvageItemId || loot.quantity != 1U)
                    return {false, "pending Raid road blockade salvage is invalid"};
            }
            else
            {
                const LootTableDefinition &table = content.lootTable(
                    raid.highRiskCrisis->advancedLootTableId);
                const auto &entries = table.snapshotEntries(raid.firstBatchItemSources);
                const auto entry = std::find_if(
                    entries.begin(), entries.end(),
                    [&](const LootContentEntry &value)
                    { return value.itemDefinitionId == loot.definitionId; });
                if (entry == entries.end() ||
                    loot.quantity < entry->minimumQuantity ||
                    loot.quantity > entry->maximumQuantity)
                {
                    return {false,
                            "pending Raid high-risk Loot table result is invalid"};
                }
            }
        }
        else if (resourceEcologyRules &&
            loot.spaceId == outdoorRaidSpaceId() &&
            !loot.requiresHighRisk && recoveryRoot == nullptr)
        {
            const auto point = std::find_if(
                raid.spatialLayout.resourcePoints.begin(),
                raid.spatialLayout.resourcePoints.end(),
                [&](const RaidResourcePointSnapshot &value)
                {
                    return value.instanceId ==
                        loot.resourcePointInstanceId;
                });
            if (point == raid.spatialLayout.resourcePoints.end())
                return {false, "pending Raid Loot resource point is invalid"};
            fixedResourceOptic = loot.definitionId == fixedRaidOpticId(raid.firstBatchItemSources) &&
                loot.quantity == 1U && hasFixedRaidResourceOptic(
                    content, raid, *point, loot.resourcePointSlotIndex);
            if (!fixedResourceOptic)
            {
                const LootTableDefinition &table = content.lootTable(
                    point->lootTableId);
                const auto &entries = table.snapshotEntries(raid.firstBatchItemSources);
                const auto entry = std::find_if(
                    entries.begin(), entries.end(),
                    [&](const LootContentEntry &value)
                    { return value.itemDefinitionId == loot.definitionId; });
                if (entry == entries.end() ||
                    loot.quantity < entry->minimumQuantity ||
                    loot.quantity > entry->maximumQuantity)
                    return {false, "pending Raid Loot table result is invalid"};
            }
        }
        else if (!loot.resourcePointInstanceId.empty() ||
                 loot.resourcePointSlotIndex != 0U)
        {
            return {false, "legacy Raid Loot has resource point metadata"};
        }
        if (loot.definitionId == kThrownIlluminationItemId && recoveryRoot == nullptr)
            return {false, "pending Raid field flare is outside its self-recovery source"};
        if (loot.definitionId == kFieldIntelligenceDocumentId && recoveryRoot == nullptr)
        {
            if (!raid.fieldIntelligenceTrade || tradeDocumentSlot || loot.quantity != 1U ||
                loot.requiresHighRisk || loot.sceneContainerAssetId ||
                loot.spaceId != outdoorRaidSpaceId())
                return {false, "pending Raid raw intelligence document is outside its field source"};
            tradeDocumentSlot = loot.slotIndex;
        }
        if (loot.definitionId == kArmorRepairBlueprintId && recoveryRoot == nullptr)
        {
            if (!blueprintRaid || blueprintSlot || loot.quantity != 1U ||
                loot.requiresHighRisk || loot.sceneContainerAssetId ||
                loot.spaceId != outdoorRaidSpaceId())
                return {false, "pending Raid armor repair blueprint is invalid"};
            blueprintSlot = loot.slotIndex;
        }
        if (loot.definitionId == fixedRaidOpticId(raid.firstBatchItemSources) &&
            !fixedResourceOptic && recoveryRoot == nullptr)
            return {false, "pending Raid optic is outside its fixed loot slot"};
        if (nightVisionSlot && raid.hospitalNightVisionLoot)
        {
            if (regionalMissionCount != 0U || loot.definitionId != kHospitalNightVisionId ||
                loot.quantity != 1U || loot.requiresHighRisk || loot.sceneContainerAssetId)
                return {false, "pending hospital night vision slot is invalid"};
            foundNightVisionSlot = true;
        }
        else if (loot.definitionId == kHospitalNightVisionId && recoveryRoot == nullptr)
            return {false, "pending Raid night vision is outside its fixed loot slot"};
        // Legacy Raid snapshots retain the original reception roll.
        if (loot.definitionId == kHospitalFloorplanItemId && recoveryRoot == nullptr &&
            (!hospitalFloorplanSlot || regionalMissionCount != 0U || loot.quantity != 1U ||
             loot.requiresHighRisk || loot.sceneContainerAssetId ||
             !supportsHospitalFloorplanRoutesContent(content.contentVersion())))
            return {false, "pending Raid hospital floor plan is outside its fixed loot slot"};
        if (hospitalPharmacySlot && raid.hospitalMedicalReserveEnabled)
        {
            if (loot.definitionId != kHospitalFirstAidStockId || loot.quantity != 1U ||
                loot.requiresHighRisk || loot.sceneContainerAssetId)
                return {false, "pending Raid hospital pharmacy slot is invalid"};
            foundHospitalPharmacySlot = true;
        }
        if (hospitalSplintSlot && hospitalFractureEncounter)
        {
            if (loot.definitionId != kRaidFieldSplintId || loot.quantity != 1U ||
                loot.requiresHighRisk || loot.sceneContainerAssetId)
                return {false, "pending Raid hospital splint slot is invalid"};
            foundHospitalSplintSlot = true;
        }
        else if (loot.definitionId == kRaidFieldSplintId && recoveryRoot == nullptr)
            return {false, "pending Raid field splint is outside its fixed hospital slot"};
        if (freightKeySlot)
        {
            if (loot.definitionId != kFreightCrateKeyId || loot.quantity != 1U || loot.sceneContainerAssetId)
                return {false, "pending Raid freight key slot is invalid"};
        }
        else if (loot.definitionId == kFreightCrateKeyId && recoveryRoot == nullptr)
            return {false, "pending Raid freight key is outside its selected source"};
        if (sealedFreightSlot)
        {
            const auto &sealed = *raid.sealedFreightCrate;
            if (loot.definitionId != kFreightCrateSupplyId || loot.quantity != 1U ||
                loot.sceneContainerAssetId != sealed.containerAssetId ||
                (!sealed.unlocked && loot.collected))
                return {false, "pending Raid sealed freight Loot is invalid"};
            foundSealedCrateLoot = true;
        }
        if (fuelSlot)
        {
            if (loot.assetId != *raid.fuelExtractionLootAssetId ||
                loot.definitionId != kRaidFuelCanId || loot.quantity != 1U ||
                loot.sceneContainerAssetId)
                return {false, "pending Raid extraction fuel Loot is invalid"};
            foundFuelLoot = true;
        }
        else if (loot.definitionId == kRaidFuelCanId && recoveryRoot == nullptr)
            return {false, "pending Raid extraction fuel is outside its fixed loot slot"};
    }
    if (hospitalDepotRaid && !foundDepotMaterial)
        return {false, "pending Raid depot material is missing"};
    if (raid.hospitalNightVisionLoot && !foundNightVisionSlot)
        return {false, "pending hospital night vision slot is missing"};
    if (raid.hospitalMedicalReserveEnabled && !foundHospitalPharmacySlot)
        return {false, "pending Raid hospital pharmacy slot is missing"};
    if (hospitalFractureEncounter && !foundHospitalSplintSlot)
        return {false, "pending Raid hospital splint slot is missing"};
    if (raid.freightKeyLootSlotId && (!firstSelectedFreightKeySlot ||
        raidMap->raidLootSlots[*firstSelectedFreightKeySlot].id != *raid.freightKeyLootSlotId))
        return {false, "pending Raid freight key source is not its first selected central slot"};
    if (raid.sealedFreightCrate && !foundSealedCrateLoot)
        return {false, "pending Raid sealed freight Loot is missing"};
    if (raid.fuelExtractionLootAssetId && !foundFuelLoot)
        return {false, "pending Raid extraction fuel Loot is missing"};
    if (raid.fieldIntelligenceTrade &&
        (!tradeDocumentSlot || tradeDocumentSlot != firstTradeResourceSlot))
        return {false, "pending Raid raw intelligence document is outside its selected resource slot"};
    if (blueprintSlot && blueprintSlot != firstSelectedBlueprintResourceSlot)
        return {false, "pending Raid armor repair blueprint is outside its selected resource slot"};
    for (AssetInstanceId groundAssetId : groundAssetIds)
    {
        if (!snapshotLoot.contains(groundAssetId))
        {
            return {false, "Raid ground asset is absent from snapshot"};
        }
    }
    return {true, {}};
}

ProfileValidationResult PendingRaidChecks::validateEncounters()
{
    if (!std::isfinite(raid.playerSpawn.x) ||
        !std::isfinite(raid.playerSpawn.y) ||
        !std::isfinite(raid.extractionPoint.position.x) ||
        !std::isfinite(raid.extractionPoint.position.y) ||
        !std::isfinite(raid.extractionPoint.size.x) ||
        !std::isfinite(raid.extractionPoint.size.y) ||
        raid.extractionPoint.size.x <= 0.0F ||
        raid.extractionPoint.size.y <= 0.0F)
    {
        return {false, "pending Raid geometry is invalid"};
    }
    for (const RaidEnemySnapshot &enemy : raid.enemies)
    {
        if (isLowLungeEnemyVariant(enemy.variant))
        {
            if (!hospitalFractureEncounter || !isHospitalLungeSlot(enemy) ||
                !validEnemyVariantVitals(*enemy.variant, enemy.maximumHealth, enemy.torsoArmor) ||
                !enemy.encounterGroupInstanceId.empty() || !enemy.sourceEnemyId.empty())
                return {false, "pending Raid low-lunge enemy is outside its fixed hospital slot"};
        }
        else if (!runnerEcologyRules && enemy.variant)
            return {false, "legacy Raid contains a versioned enemy variant"};
        if (enemy.torsoArmor && (!enemy.torsoArmor->valid() || enemy.torsoArmor->durability == 0))
            return {false, "invalid frozen enemy armor"};
        Vec2 spaceSize = raidMap->worldSize;
        if (enemy.spaceId != outdoorRaidSpaceId())
        {
            const auto interior = std::find_if(
                raid.interiors.begin(), raid.interiors.end(),
                [&](const RaidInteriorSnapshot &candidate)
                { return candidate.id == enemy.spaceId; });
            if (interior == raid.interiors.end())
            {
                return {false, "pending Raid enemy space is invalid"};
            }
            spaceSize = interior->worldSize;
        }
        if (!std::isfinite(enemy.position.x) ||
            !std::isfinite(enemy.position.y) ||
            !std::isfinite(enemy.size.x) ||
            !std::isfinite(enemy.size.y) ||
            enemy.size.x <= 0.0F || enemy.size.y <= 0.0F ||
            enemy.maximumHealth <= 0 || enemy.position.x < 0.0F ||
            enemy.position.y < 0.0F ||
            enemy.position.x + enemy.size.x > spaceSize.x ||
            enemy.position.y + enemy.size.y > spaceSize.y)
        {
            return {false, "pending Raid enemy is invalid"};
        }
    }
    if (encounterEcologyRules)
    {
        std::set<std::string> groupIds;
        std::set<std::uint32_t> memberIndices;
        std::size_t canonicalMemberIndex{}, canonicalGroupIndex{}, runnerGroups{};
        for (const RaidEncounterGroupSnapshot &group :
             raid.encounterGroups)
        {
            const auto definition = std::find_if(
                raidMap->proceduralOutdoor.encounterArchetypes.begin(),
                raidMap->proceduralOutdoor.encounterArchetypes.end(),
                [&](const RaidEncounterArchetypeDefinition &candidate)
                { return candidate.id == group.definitionId; });
            const bool patrolPointsValid = std::all_of(
                group.patrolPoints.begin(), group.patrolPoints.end(),
                [&](Vec2 point)
                {
                    return std::isfinite(point.x) &&
                        std::isfinite(point.y) && point.x >= 0.0F &&
                        point.y >= 0.0F && point.x <= raidMap->worldSize.x &&
                        point.y <= raidMap->worldSize.y;
                });
            if (group.instanceId.empty() ||
                !groupIds.insert(group.instanceId).second ||
                group.spaceId != outdoorRaidSpaceId() ||
                definition ==
                    raidMap->proceduralOutdoor.encounterArchetypes.end() ||
                group.kind != definition->kind ||
                group.activationDistance != definition->activationDistance ||
                !std::isfinite(group.homePosition.x) ||
                !std::isfinite(group.homePosition.y) ||
                group.homePosition.x < 0.0F ||
                group.homePosition.y < 0.0F ||
                group.homePosition.x > raidMap->worldSize.x ||
                group.homePosition.y > raidMap->worldSize.y ||
                group.memberEnemyIndices.size() <
                    definition->minimumMembers ||
                group.memberEnemyIndices.size() >
                    definition->maximumMembers ||
                group.patrolPoints.empty() || !patrolPointsValid)
            {
                return {false, "pending Raid encounter group is invalid"};
            }
            if (runnerEcologyRules &&
                group.instanceId != group.definitionId + ":" + std::to_string(canonicalGroupIndex))
                return {false, "runner Raid encounter identity is not canonical"};
            ++canonicalGroupIndex;
            for (std::uint32_t memberIndex : group.memberEnemyIndices)
            {
                if (memberIndex >= raid.enemies.size() ||
                    !memberIndices.insert(memberIndex).second ||
                    raid.enemies[memberIndex].spaceId !=
                        outdoorRaidSpaceId() ||
                    raid.enemies[memberIndex].encounterGroupInstanceId !=
                        group.instanceId)
                {
                    return {false,
                            "pending Raid encounter membership is invalid"};
                }
                if (runnerEcologyRules)
                {
                    if (memberIndex != canonicalMemberIndex++)
                        return {false, "runner Raid encounter member order is invalid"};
                    if (memberIndex == group.memberEnemyIndices.front())
                    {
                        if (definition->runnerMemberDefinition)
                        {
                            expectedEnemyKinds[memberIndex] = EnemyVariantKind::Runner;
                            ++runnerGroups;
                        }
                        else if (definition->armoredMemberDefinition)
                            expectedEnemyKinds[memberIndex] = EnemyVariantKind::Armored;
                    }
                }
            }
        }
        if (memberIndices.size() != outdoorEnemyCount)
        {
            return {false, "pending Raid encounter membership is incomplete"};
        }
        if (runnerEcologyRules && (runnerGroups < 2U || runnerGroups > 3U))
            return {false, "runner Raid must freeze two or three ambush replacements"};
        for (const RaidEncounterArchetypeDefinition &definition :
             raidMap->proceduralOutdoor.encounterArchetypes)
        {
            const std::size_t count = std::count_if(
                raid.encounterGroups.begin(), raid.encounterGroups.end(),
                [&](const RaidEncounterGroupSnapshot &group)
                { return group.definitionId == definition.id; });
            if (count < definition.minimumGroups ||
                count > definition.maximumGroups)
            {
                return {false, "pending Raid encounter count is invalid"};
            }
        }
    }
    else if (!raid.encounterGroups.empty() ||
             std::any_of(
                 raid.enemies.begin(), raid.enemies.end(),
                 [](const RaidEnemySnapshot &enemy)
                 { return !enemy.encounterGroupInstanceId.empty(); }))
    {
        return {false, "legacy Raid unexpectedly has encounter metadata"};
    }
    if (runnerEcologyRules)
    {
        const auto &guardArmor = content.enemyCombatDefinition(
            EnemyCombatDefinitionId{"enemy.infected.armored"}).torsoArmor;
        for (std::size_t index{}; index < raid.enemies.size(); ++index)
        {
            const auto &enemy = raid.enemies[index];
            const auto expectedKind = hospitalFractureEncounter && isHospitalLungeSlot(enemy)
                ? EnemyVariantKind::LowLunge : expectedEnemyKinds[index];
            if (!enemy.variant || !validEnemyVariantVitals(*enemy.variant, enemy.maximumHealth, enemy.torsoArmor) ||
                enemy.variant->kind != expectedKind)
                return {false, "runner Raid enemy variant is missing or does not match its frozen member"};
            if (enemy.variant->kind == EnemyVariantKind::Armored)
            {
                if (!guardArmor || enemy.torsoArmor != guardArmor)
                    return {false, "runner Raid armored guard differs from its original protection"};
            }
            else if (enemy.torsoArmor || !enemy.sourceEnemyId.empty())
                return {false, "runner Raid unarmored variant has guard-only state"};
            if (enemy.variant->kind == EnemyVariantKind::Runner && enemy.maximumHealth != 8)
                return {false, "runner Raid enemy has invalid maximum health"};
        }
    }
    return {true, {}};
}

ProfileValidationResult PendingRaidChecks::validateDeployments() const
{
    const auto enemyMatches = [](const RaidEnemySnapshot &snapshot,
                                 const EnemySpawnDefinition &definition)
    {
        return snapshot.position.x == definition.position.x &&
            snapshot.position.y == definition.position.y &&
            snapshot.size.x == definition.size.x &&
            snapshot.size.y == definition.size.y &&
            snapshot.maximumHealth == definition.maximumHealth;
    };
    const EnemyDeploymentDefinition &deployment =
        content.enemyDeployment(raid.enemyDeploymentId);
    std::vector<RaidEnemySnapshot> outdoorEnemies;
    std::copy_if(
        raid.enemies.begin(), raid.enemies.end(),
        std::back_inserter(outdoorEnemies),
        [](const RaidEnemySnapshot &enemy)
        { return enemy.spaceId == outdoorRaidSpaceId(); });
    const auto districtEnemyMatches = [](
        const RaidEnemySnapshot &snapshot,
        const EnemySpawnDefinition &definition)
    {
        return snapshot.size.x == definition.size.x &&
            snapshot.size.y == definition.size.y &&
            snapshot.maximumHealth == definition.maximumHealth;
    };
    bool outdoorEnemiesMatch{};
    if (expandedResourceEcologyRules && !deployment.enemies.empty())
    {
        outdoorEnemiesMatch = true;
        for (std::size_t index{}; index < outdoorEnemies.size(); ++index)
        {
            const auto &enemy = outdoorEnemies[index];
            const auto &source = deployment.enemies[index % deployment.enemies.size()];
            const bool matches = runnerEcologyRules && isRunnerEnemyVariant(enemy.variant)
                ? enemy.size.x == source.size.x && enemy.size.y == source.size.y && enemy.maximumHealth == 8
                : districtEnemyMatches(enemy, source);
            if (!matches)
            {
                outdoorEnemiesMatch = false;
                break;
            }
        }
    }
    else
    {
        outdoorEnemiesMatch =
            outdoorEnemies.size() == deployment.enemies.size() &&
            std::equal(
                outdoorEnemies.begin(), outdoorEnemies.end(),
                deployment.enemies.begin(), deployment.enemies.end(),
                [&](const RaidEnemySnapshot &snapshot,
                    const EnemySpawnDefinition &definition)
                {
                    // The armed encounter validator checks the specific post, identity and health.
                    if (!raid.armedScavengers.empty() && !snapshot.sourceEnemyId.empty())
                        return snapshot.size.x == definition.size.x && snapshot.size.y == definition.size.y;
                    return districtLayoutRules
                        ? districtEnemyMatches(snapshot, definition)
                        : enemyMatches(snapshot, definition);
                });
    }
    if (!outdoorEnemiesMatch)
    {
        return {false, "pending Raid outdoor enemies do not match deployment"};
    }
    for (std::size_t index{}; index < expectedInteriorCount; ++index)
    {
        const RaidInteriorDefinition &interior = raidMap->interiors[index];
        std::vector<RaidEnemySnapshot> interiorEnemies;
        std::copy_if(
            raid.enemies.begin(), raid.enemies.end(),
            std::back_inserter(interiorEnemies),
            [&](const RaidEnemySnapshot &enemy)
            { return enemy.spaceId == interior.id; });
        if (interiorEnemies.size() != interior.enemies.size() ||
            !std::equal(
                interiorEnemies.begin(), interiorEnemies.end(),
                interior.enemies.begin(), interior.enemies.end(),
                enemyMatches))
        {
            return {false,
                    "pending Raid interior enemies do not match content"};
        }
    }
    return {true, {}};
}

ProfileValidationResult PendingRaidChecks::validateCarriedAssetsAndRescue() const
{
    for (AssetInstanceId root : raid.carriedRootAssetIds)
    {
        const AssetRecord *asset = profile.assets.find(root);
        // The deployment snapshot records the roots that entered the
        // Raid, not permanent equipment-slot assignments. During a Raid
        // those roots may be moved between equipment and another carried
        // container, or temporarily follow a validated dropped backpack.
        if (asset == nullptr ||
            (!assetIsCarried(profile, root) && !raidDroppedBackpackRoot(profile, root)))
        {
            return {false, "pending Raid carried root is invalid"};
        }
    }
    if (raid.nightRendezvous)
    {
        const auto &rescue = *raid.nightRendezvous;
        if (rescue.escortStart)
            return {false, "night rendezvous cannot use a hospital escort"};
        const auto &definition = raidMap->nightRendezvous;
        WorldClockState arrival = raid.travel.startingWorldClock;
        const auto advance = advanceWorldClock(arrival, raid.travel.outboundMinutes);
        if (!profile.nightRendezvousUnlocked ||
            !supportsRaidNightRendezvousContent(content.contentVersion()) ||
            raid.mapDefinitionId != kRaidNightRendezvousMapId ||
            raid.selfRecovery || raid.outpostRestoration ||
            raid.baseSiteClearance || raid.basePerimeterSweep ||
            advance.saturated || !raidNightRendezvousWindowOpen(projectWorldClock(arrival)) ||
            !definition || rescue.definitionId != definition->id ||
            rescue.subjectKind != definition->subjectKind ||
            rescue.profession != definition->profession ||
            rescue.interactionDurationSeconds != definition->interactionDurationSeconds ||
            rescue.ordinaryResidentCount != definition->ordinaryResidentCount ||
            rescue.injuredResidentCount != definition->injuredResidentCount ||
            rescue.secured != profile.committedRescues.contains(rescue.definitionId) ||
            !raidNightRendezvousPlacementValid(*raidMap, raid, rescue.transferPoint))
            return {false, "pending Raid night rendezvous is invalid"};
    }
    if (const auto &source = raid.fireSupportReplacementSource)
    {
        const bool admitted = profile.committedTransactions.contains(
            raidFireSupportReplacementTransactionId(*source));
        if (!supportsRaidFireSupportContent(content.contentVersion()) ||
            !raid.rescue || raid.rescue->definitionId != kRaidFireSupportReplacementRescueId ||
            raid.mapDefinitionId != kRaidFireSupportReplacementMapId ||
            raid.selfRecovery || raid.outpostRestoration || raid.baseSiteClearance || raid.basePerimeterSweep ||
            (!profile.squadRoster.contains(RaidSquadRole::Fire) &&
                !profile.committedRescues.contains(kRaidFireSupportReplacementRescueId)) ||
            !profile.committedSettlements.contains(*source) ||
            (!admitted && (!profile.fireSupportReplacement ||
                profile.fireSupportReplacement->deathSettlementId != *source ||
                profile.fireSupportReplacement->readyWorldMinute > raid.travel.startingWorldClock.elapsedWorldMinutes)))
            return {false, "pending fire-support replacement rescue is invalid"};
    }
    if (raid.rescue.has_value())
    {
        const RaidRescueSnapshot &rescue = *raid.rescue;
        if (rescue.escortStart &&
            (raid.mapDefinitionId != kHospitalFloorplanMapId || rescue.definitionId != kHospitalMedicalRescueId ||
             !raid.hospitalMedicalReserveEnabled || regionalMissionCount != 0U ||
             raid.spatialLayout.layoutVersion != kHospitalLandmarkInteriorLayoutVersion ||
             !validHospitalEscortStart(*raidMap, raid.spatialLayout, rescue.transferPoint, *rescue.escortStart)))
            return {false, "hospital survivor escort has an invalid mission or street position"};
        const bool committed = raid.specialistRescue
            ? profile.committedTransactions.contains(raidSquadSourceId(raid.settlementId, *raid.specialistRescue) + ":admission")
            : raid.fireSupportReplacementSource
            ? profile.committedTransactions.contains(
                raidFireSupportReplacementTransactionId(*raid.fireSupportReplacementSource))
            : profile.committedRescues.contains(rescue.definitionId);
        if (!raidMap->rescue.has_value() ||
            rescue.definitionId != raidMap->rescue->id ||
            rescue.subjectKind != RaidRescueSubjectKind::OrdinaryResidents ||
            rescue.profession != raidMap->rescue->profession ||
            rescue.ordinaryResidentCount == 0U ||
            rescue.ordinaryResidentCount > 16U ||
            rescue.injuredResidentCount >
                rescue.ordinaryResidentCount ||
            !std::isfinite(rescue.interactionDurationSeconds) ||
            rescue.interactionDurationSeconds <= 0.0F ||
            rescue.interactionDurationSeconds > 30.0F ||
            !std::isfinite(rescue.transferPoint.position.x) ||
            !std::isfinite(rescue.transferPoint.position.y) ||
            !std::isfinite(rescue.transferPoint.size.x) ||
            !std::isfinite(rescue.transferPoint.size.y) ||
            rescue.transferPoint.size.x <= 0.0F ||
            rescue.transferPoint.size.y <= 0.0F ||
            rescue.secured != committed)
        {
            return {false, "pending Raid rescue is invalid"};
        }
    }
    return {true, {}};
}
} // namespace profile_validation
