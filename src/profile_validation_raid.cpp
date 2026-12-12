#include "profile_validation.h"
#include "base_siege_domain.h"
#include "inventory_domain.h"
#include "raid_corpse_search.h"
#include "raid_lifecycle.h"
#include "raid_squad_domain.h"
#include "regional_operations_domain.h"
#include "self_recovery_domain.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

namespace profile_validation
{
bool overlaps(ContentRect left, ContentRect right) noexcept
{
    return left.position.x < right.position.x + right.size.x &&
           left.position.x + left.size.x > right.position.x &&
           left.position.y < right.position.y + right.size.y &&
           left.position.y + left.size.y > right.position.y;
}

ProfileValidationResult PendingRaidChecks::validate()
{
    if (const auto result = validateActivity(); !result.valid)
        return result;
    if (const auto result = validateCredential(); !result.valid)
        return result;
    if (const auto result = validateStartingAssets(); !result.valid)
        return result;
    resolveRuleVersion();
    if (const auto result = validatePopulation(); !result.valid)
        return result;
    if (const auto result = validateRegionalMissions(); !result.valid)
        return result;
    if (const auto result = validateRecovery(); !result.valid)
        return result;
    if (const auto result = validateSpatialLayout(); !result.valid)
        return result;
    if (const auto result = validateHighRiskCrisis(); !result.valid)
        return result;
    if (const auto result = validateInteriors(); !result.valid)
        return result;
    if (const auto result = validateTravel(); !result.valid)
        return result;
    if (const auto result = validateLoot(); !result.valid)
        return result;
    if (const auto result = validateEncounters(); !result.valid)
        return result;
    if (const auto result = validateDeployments(); !result.valid)
        return result;
    return validateCarriedAssetsAndRescue();
}

void PendingRaidChecks::resolveRuleVersion()
{
    legacyPlayableOutdoorRules =
        raid.rulesVersion == "procedural-playable-outdoor-layout-21";
    legacyDistrictLayoutRules =
        raid.rulesVersion == "procedural-frontier-district-layout-22";
    legacyResourceEcologyRules =
        raid.rulesVersion == "procedural-frontier-resource-ecology-23";
    highRiskCrisisRules =
        raid.rulesVersion == "procedural-frontier-high-risk-crisis-28" ||
        raid.rulesVersion == "content-beta-loot-economy-29" || supportsRaidCorpseRules(raid.rulesVersion);
    frontierLootIdentityRules =
        raid.rulesVersion == "procedural-frontier-loot-identity-27" ||
        highRiskCrisisRules;
    expandedResourceEcologyRules =
        raid.rulesVersion == "procedural-frontier-resource-ecology-24" ||
        raid.rulesVersion == "procedural-frontier-encounter-ecology-25" ||
        raid.rulesVersion == "procedural-frontier-encounter-ecology-26" ||
        frontierLootIdentityRules;
    encounterEcologyRules =
        raid.rulesVersion == "procedural-frontier-encounter-ecology-25" ||
        raid.rulesVersion == "procedural-frontier-encounter-ecology-26" ||
        frontierLootIdentityRules;
    protectedEncounterSpawnRules =
        raid.rulesVersion == "procedural-frontier-encounter-ecology-26" ||
        frontierLootIdentityRules;
    resourceEcologyRules =
        legacyResourceEcologyRules || expandedResourceEcologyRules;
    districtLayoutRules =
        legacyDistrictLayoutRules || resourceEcologyRules;
    playableOutdoorRules =
        legacyPlayableOutdoorRules || districtLayoutRules;

    // Historical versions form a suffix chain. Do not infer support from
    // numeric suffixes: unknown versions must not gain newer capabilities.
    basePerimeterSweepRules =
        raid.rulesVersion == "regional-base-perimeter-sweep-20" ||
        playableOutdoorRules;
    baseSiteClearanceRules =
        raid.rulesVersion == "regional-base-site-clearance-19" ||
        basePerimeterSweepRules;
    outpostRestorationRules =
        raid.rulesVersion == "regional-outpost-restoration-18" ||
        baseSiteClearanceRules;
    selfRecoveryRules =
        raid.rulesVersion == "raid-self-recovery-16" ||
        raid.rulesVersion == "regional-route-network-17" ||
        outpostRestorationRules;
    multipleInteriorRules =
        raid.rulesVersion == "raid-second-representative-location-15" ||
        selfRecoveryRules;
    buildingIntelligenceRules =
        raid.rulesVersion == "raid-building-intelligence-14" ||
        multipleInteriorRules;
    specialLocationRules =
        raid.rulesVersion == "raid-special-location-placement-13" ||
        buildingIntelligenceRules;
    interiorRules =
        raid.rulesVersion == "raid-interior-spaces-12" ||
        specialLocationRules;
    spatialLayoutRules =
        raid.rulesVersion == "procedural-outdoor-layout-11" ||
        interiorRules;
    travelRules =
        raid.rulesVersion == "raid-travel-time-4" ||
        raid.rulesVersion == "base-periodic-priority-5" ||
        raid.rulesVersion == "raid-ordinary-rescue-6" ||
        raid.rulesVersion == "raid-resident-medical-7" ||
        raid.rulesVersion == "base-morale-events-8" ||
        raid.rulesVersion == "base-workforce-facilities-9" ||
        raid.rulesVersion == "regional-map-intelligence-10" ||
        spatialLayoutRules;
    advancedLootRules =
        raid.rulesVersion == "raid-control-resource-2" ||
        raid.rulesVersion == "raid-conditional-extraction-3" ||
        travelRules;
}

ProfileValidationResult PendingRaidChecks::validateActivity()
{
    try
    {
        raidMap = &content.map(raid.mapDefinitionId);
    }
    catch (...)
    {
        return {false, "pending Raid map is invalid"};
    }
    if (!supportsRaidScavengerRetreatContent(content.contentVersion()) &&
        std::any_of(raid.armedScavengers.begin(), raid.armedScavengers.end(),
            [](const auto &actor) { return actor.retreatPoint.has_value() || actor.escaped; }))
        return {false, "scavenger retreat requires compatible content"};
    if (raid.fieldClueCache)
    {
        if (!supportsFieldClueCacheContent(content.contentVersion()) || raid.mapDefinitionId != kFieldIntelligenceSourceMapId ||
            !raid.fieldIntelligenceTrade || raid.selfRecovery || raid.outpostRestoration ||
            raid.baseSiteClearance || raid.basePerimeterSweep || !validRaidFieldClueCache(*raidMap, raid))
            return {false, "invalid frozen riverside cache"};
        if (const auto document = raid.fieldClueCache->decodedDocumentId)
        {
            const auto original = std::find_if(raid.loot.begin(), raid.loot.end(), [&](const auto &slot) {
                return slot.assetId == *document && slot.definitionId == kFieldIntelligenceDocumentId &&
                    slot.quantity == 1 && slot.collected;
            });
            if (original == raid.loot.end() || profile.assets.find(*document))
                return {false, "riverside cache clue must consume one collected field document"};
        }
    }
    if (!raid.volatileBarrels.empty())
    {
        if (!supportsRaidVolatileBarrelsContent(content.contentVersion()) ||
            raid.volatileBarrels.size() != 2 || raid.selfRecovery || raid.outpostRestoration ||
            raid.baseSiteClearance || raid.basePerimeterSweep ||
            (raid.mapDefinitionId != MapDefinitionId{"map.raid.frontier_exchange"} &&
             raid.mapDefinitionId != kHospitalFloorplanMapId))
            return {false, "invalid volatile barrel deployment"};
        for (std::size_t index = 0; index < raid.volatileBarrels.size(); ++index)
        {
            const auto &barrel = raid.volatileBarrels[index];
            if (barrel.id != index + 1 ||
                !validRaidVolatileBarrelPlacement(*raidMap, raid, barrel.center))
                return {false, "invalid frozen volatile barrel position"};
        }
        const float dx = raid.volatileBarrels[0].center.x - raid.volatileBarrels[1].center.x;
        const float dy = raid.volatileBarrels[0].center.y - raid.volatileBarrels[1].center.y;
        if (dx * dx + dy * dy <
            4.0F * kRaidVolatileBarrelRadius * kRaidVolatileBarrelRadius)
            return {false, "overlapping frozen volatile barrels"};
    }
    if (raid.backpackRecoveryEnabled &&
        (!supportsRaidBackpackRecoveryContent(content.contentVersion()) || !raid.startingAssets ||
         raid.selfRecovery || raid.outpostRestoration || raid.baseSiteClearance || raid.basePerimeterSweep))
        return {false, "backpack recovery requires an ordinary Raid with exact pre-deploy assets"};
    runnerEcologyRules = raid.rulesVersion == kRaidRunnerRulesVersion;
    if (runnerEcologyRules &&
        (raid.mapDefinitionId != MapDefinitionId{"map.raid.frontier_exchange"} ||
         raid.selfRecovery || raid.outpostRestoration || raid.baseSiteClearance || raid.basePerimeterSweep ||
         std::none_of(raidMap->proceduralOutdoor.encounterArchetypes.begin(),
            raidMap->proceduralOutdoor.encounterArchetypes.end(),
            [](const auto &group) { return group.id == "encounter.frontier.route_ambush" && group.runnerMemberDefinition.has_value(); })))
        return {false, "runner Raid rules are outside ordinary Frontier activity"};
    if (runnerEcologyRules) expectedEnemyKinds.resize(raid.enemies.size(), EnemyVariantKind::Basic);
    return {true, {}};
}

ProfileValidationResult PendingRaidChecks::validateCredential() const
{
    if (raid.credentialExtraction)
    {
        const auto &snapshot = *raid.credentialExtraction;
        const auto &frozen = snapshot.definition;
        if (!raidMap->credentialExtraction)
            return {false, "pending Raid credential belongs to a different map"};
        const auto &definition = *raidMap->credentialExtraction;
        const auto *anchor = findRaidAnchorPlacement(raid.spatialLayout, kRaidAnchorCredentialExtraction);
        const bool finiteExit = std::isfinite(frozen.extractionPoint.position.x) &&
            std::isfinite(frozen.extractionPoint.position.y) &&
            std::isfinite(frozen.extractionPoint.size.x) && std::isfinite(frozen.extractionPoint.size.y);
        const bool insideExit = finiteExit && frozen.extractionPoint.size.x > 0.0F &&
            frozen.extractionPoint.size.y > 0.0F &&
            frozen.extractionPoint.position.x >= raidMap->walkableBounds.position.x &&
            frozen.extractionPoint.position.y >= raidMap->walkableBounds.position.y &&
            frozen.extractionPoint.position.x + frozen.extractionPoint.size.x <=
                raidMap->walkableBounds.position.x + raidMap->walkableBounds.size.x &&
            frozen.extractionPoint.position.y + frozen.extractionPoint.size.y <=
                raidMap->walkableBounds.position.y + raidMap->walkableBounds.size.y;
        if (snapshot.rulesVersion != "credential-extraction-1" ||
            !supportsRaidCorpseRules(raid.rulesVersion) ||
            raid.selfRecovery || raid.outpostRestoration || raid.baseSiteClearance || raid.basePerimeterSweep ||
            frozen.permissionId != definition.permissionId ||
            frozen.investigationPointId != definition.investigationPointId ||
            frozen.investigationSpaceId != definition.investigationSpaceId ||
            frozen.investigationPoint.x != definition.investigationPoint.x ||
            frozen.investigationPoint.y != definition.investigationPoint.y ||
            frozen.investigationRadius != definition.investigationRadius ||
            frozen.investigationDurationSeconds != definition.investigationDurationSeconds ||
            frozen.extractionDurationSeconds != definition.extractionDurationSeconds ||
            frozen.extractionPoint.size.x != definition.extractionPoint.size.x ||
            frozen.extractionPoint.size.y != definition.extractionPoint.size.y ||
            !insideExit ||
            snapshot.unlockedAtDeploy != profile.raidExtractionPermissions.contains(frozen.permissionId) ||
            std::none_of(raid.interiors.begin(), raid.interiors.end(),
                [&](const auto &interior) { return interior.id == frozen.investigationSpaceId; }) ||
            anchor == nullptr || anchor->kind != RaidMapAnchorKind::CredentialExtraction ||
            anchor->bounds != frozen.extractionPoint)
            return {false, "pending Raid credential snapshot is invalid"};
        if (std::any_of(raid.spatialLayout.anchorPlacements.begin(), raid.spatialLayout.anchorPlacements.end(),
                [&](const auto &other)
                { return other.id != kRaidAnchorCredentialExtraction &&
                         overlaps(other.bounds, frozen.extractionPoint); }) ||
            std::any_of(raid.spatialLayout.ballisticBlockers.begin(), raid.spatialLayout.ballisticBlockers.end(),
                [&](ContentRect blocker) { return overlaps(blocker, frozen.extractionPoint); }))
            return {false, "pending Raid credential extraction overlaps an occupied anchor"};
    }
    else if (findRaidAnchorPlacement(raid.spatialLayout, kRaidAnchorCredentialExtraction) != nullptr)
        return {false, "pending Raid credential anchor is missing its snapshot"};
    return {true, {}};
}

ProfileValidationResult PendingRaidChecks::validateStartingAssets() const
{
    std::set<RaidSpaceDefinitionId> sceneSpaces;
    bool foundSealedCrate{};
    bool foundPickBox{};
    for (const auto &[id, asset] : profile.assets.records())
        if (const auto *backpack = std::get_if<RaidDroppedBackpackLocation>(&asset.location))
        {
            if (!raidBackpackHasDeploymentOrigin(raid, asset) ||
                !raidBackpackPlacementValid(raid, *raidMap, *backpack))
                return {false, "dropped Raid backpack origin or placement is invalid"};
        }
        else if (const auto *scene = std::get_if<RaidSceneContainerAssetLocation>(&asset.location))
        {
            if (pursuit && pursuit->corpseAssetId == id)
                continue;
            const bool isSealed = raid.sealedFreightCrate && raid.sealedFreightCrate->containerAssetId == id;
            const bool pick = raid.pickBox && raid.pickBox->containerAssetId == id;
            if (pick)
                foundPickBox = true;
            else if (isSealed)
                foundSealedCrate = true;
            else if (!sceneSpaces.insert(scene->spaceId).second)
                return {false, "duplicate Raid scene container"};
            const auto origins = std::count_if(raid.loot.begin(), raid.loot.end(),
                [&](const auto &loot) { return loot.sceneContainerAssetId == id; });
            if (origins != (isSealed || pick ? 1 : 2)) return {false, "Raid scene container frozen rolls are invalid"};
            if ((isSealed && !raid.sealedFreightCrate->unlocked) || (pick && !raid.pickBox->unlocked))
            {
                const auto stored = std::count_if(profile.assets.records().begin(),
                    profile.assets.records().end(), [&](const auto &entry) {
                        const auto *location = std::get_if<StoredAssetLocation>(&entry.second.location);
                        return location && location->container == ProfileContainerId::compartment(id, 0);
                    });
                if (stored != 1) return {false, "locked freight crate contents are invalid"};
            }
        }
    if (foundPickBox != raid.pickBox.has_value()) return {false, "office lockbox snapshot is incomplete"};
    if (raid.sealedFreightCrate && !foundSealedCrate)
        return {false, "sealed freight crate is missing"};
    if (raid.startingAssets)
    {
        // Legacy rollback snapshots were created only for the two Frontier
        // scene containers. Backpack recovery also needs exact baselines on
        // ordinary maps that do not have these containers.
        std::size_t expectedSceneSpaces = 2U;
        if (raid.backpackRecoveryEnabled || pursuit)
            expectedSceneSpaces = static_cast<std::size_t>(std::count_if(
                raidMap->interiors.begin(), raidMap->interiors.end(), [](const auto &interior) {
                    return interior.lootSlots.size() >= 2U &&
                        (interior.id == RaidSpaceDefinitionId{"raid_space.frontier_exchange.office"} ||
                         interior.id == kFreightCrateSpaceId);
                }));
        if (sceneSpaces.size() != expectedSceneSpaces)
            return {false, "Raid scene container snapshot is incomplete"};
        const auto graph = validateInventoryAssetGraph(
            *raid.startingAssets, content, profile.stashLayoutVersion, profile.chestRigLayoutVersion);
        if (!graph.valid) return {false, "Raid scene rollback asset graph is invalid: " + graph.message};
        std::set<std::pair<AssetInstanceId, RaidReloadMagazineRole>> rollbackRetainedRoles;
        for (const auto &[id, asset] : raid.startingAssets->records())
        {
            if (std::holds_alternative<RaidGroundAssetLocation>(asset.location) ||
                std::holds_alternative<RaidSceneContainerAssetLocation>(asset.location) ||
                std::holds_alternative<RaidCorpseContainerAssetLocation>(asset.location) ||
                std::holds_alternative<RaidReloadHeldMagazineLocation>(asset.location) ||
                std::holds_alternative<RaidDroppedMagazineLocation>(asset.location) ||
                std::holds_alternative<RaidDroppedBackpackLocation>(asset.location) ||
                std::holds_alternative<BaseReloadHeldMagazineLocation>(asset.location) ||
                std::holds_alternative<TrainingHeldMagazineLocation>(asset.location) ||
                std::holds_alternative<TrainingDroppedMagazineLocation>(asset.location))
                return {false, "Raid rollback contains generated scene assets"};
            if (const auto *retained = std::get_if<RetainedRaidMagazineLocation>(&asset.location))
            {
                const auto *weapon = raid.startingAssets->find(retained->weaponAssetId);
                const auto *lost = weapon ? std::get_if<LostRaidAssetLocation>(&weapon->location) : nullptr;
                const auto *task = weapon ? std::get_if<RecoveryTaskAssetLocation>(&weapon->location) : nullptr;
                const bool lostOwner = lost && (profile.lostRaidRecords.contains(lost->recordId) ||
                    (raid.selfRecovery && raid.selfRecovery->sourceRecord.recordId == lost->recordId));
                const bool taskOwner = task && profile.recoveryTask && task->taskId == profile.recoveryTask->taskId;
                const auto &magazineDefinition = content.item(asset.definitionId);
                const bool roundsValid = asset.magazineRounds.size() <= magazineDefinition.magazineCapacity &&
                    std::all_of(asset.magazineRounds.begin(), asset.magazineRounds.end(), [&](const auto &round) {
                        return content.ammunitionFitsMagazine(round.definitionId, asset.definitionId) &&
                            (!round.reliefBatchId || !round.reliefBatchId->empty());
                    });
                if ((!lostOwner && !taskOwner) ||
                    !roundsValid || !itemCanEquipInSlot(content.item(weapon->definitionId),
                        lost ? lost->sourceSlot : task->sourceSlot) ||
                    !rollbackRetainedRoles.emplace(retained->weaponAssetId, retained->role).second ||
                    (taskOwner && profile.recoveryTask->recoveredAssetIds.contains(id) !=
                        profile.recoveryTask->recoveredAssetIds.contains(retained->weaponAssetId)))
                    return {false, "Raid rollback retained magazine owner is invalid"};
            }
        }
    }
    return {true, {}};
}

ProfileValidationResult PendingRaidChecks::validatePopulation()
{
    if (raid.selfRecovery.has_value())
    {
        for (const RaidSelfRecoveryRootSnapshot &root :
             raid.selfRecovery->roots)
        {
            selfRecoveryRootIds.insert(root.assetId);
        }
    }
    const std::size_t advancedLootCount = static_cast<std::size_t>(
        std::count_if(raid.loot.begin(),
                      raid.loot.end(),
                      [](const RaidLootSnapshot &loot)
                      { return loot.requiresHighRisk; }));
    outdoorEnemyCount = static_cast<std::size_t>(
        std::count_if(
            raid.enemies.begin(), raid.enemies.end(),
            [](const RaidEnemySnapshot &enemy)
            { return enemy.spaceId == outdoorRaidSpaceId(); }));
    const std::size_t interiorEnemyCount =
        raid.enemies.size() - outdoorEnemyCount;
    outdoorRegularLootCount = static_cast<std::size_t>(
        std::count_if(
            raid.loot.begin(), raid.loot.end(),
            [&](const RaidLootSnapshot &loot)
            {
                return !loot.requiresHighRisk &&
                    loot.spaceId == outdoorRaidSpaceId() &&
                    !selfRecoveryRootIds.contains(loot.assetId);
            }));
    const std::size_t interiorLootCount = static_cast<std::size_t>(
        std::count_if(
            raid.loot.begin(), raid.loot.end(),
            [](const RaidLootSnapshot &loot)
            { return loot.spaceId != outdoorRaidSpaceId(); }));
    expectedResourceLootCount = resourceEcologyRules
        ? std::accumulate(
              raid.spatialLayout.resourcePoints.begin(),
              raid.spatialLayout.resourcePoints.end(),
              std::size_t{},
              [](std::size_t total,
                 const RaidResourcePointSnapshot &resourcePoint)
              { return total + resourcePoint.capacity; })
        : 0U;
    std::size_t expectedInteriorEnemyCount{};
    std::size_t expectedInteriorLootCount{};
    hospitalDepotRaid = raid.spatialLayout.layoutVersion == kHospitalLandmarkInteriorLayoutVersion;
    const bool hospitalMap = raid.mapDefinitionId == kHospitalFloorplanMapId;
    if (hospitalDepotRaid && (!hospitalMap || raidMap->interiors.size() != 2U ||
        raidMap->interiors.back().id != kHospitalDepotSpaceId))
        return {false, "pending Raid hospital depot layout has no matching definitions"};
    // Older hospital layouts froze only the main building, including special missions.
    const bool singleInterior = !multipleInteriorRules || (hospitalMap && !hospitalDepotRaid);
    expectedInteriorCount = singleInterior
        ? std::min<std::size_t>(raidMap->interiors.size(), 1U) : raidMap->interiors.size();
    for (std::size_t index{}; index < expectedInteriorCount; ++index)
    {
        const RaidInteriorDefinition &interior = raidMap->interiors[index];
        expectedInteriorEnemyCount += interior.enemies.size();
        expectedInteriorLootCount += interior.id == kHospitalDepotSpaceId ? 1U : interior.lootSlots.size();
    }
    const auto budgetedOutdoorEnemyCount = outdoorEnemyCount + (hospitalDepotRaid ? 1U : 0U);
    if (raid.raidId.empty() || raid.settlementId.empty() ||
        raid.rulesVersion.empty() || raid.mapDefinitionId.value().empty() ||
        raid.spawnExtractionPairId.empty() ||
        raid.enemyDeploymentId.value().empty() || raid.seed == 0 ||
        raid.startingHealth <= 0 || raid.startingHealth > 100 ||
        !validMedicalStatus(raid.startingMedicalStatus) ||
        (raid.startingMedicalStatus.legFractured && !supportsRaidFractureContent(content.contentVersion())) ||
        (expandedResourceEcologyRules
             ? budgetedOutdoorEnemyCount <
                       raidMap->proceduralOutdoor.minimumInitialEnemies ||
                   budgetedOutdoorEnemyCount >
                       raidMap->proceduralOutdoor.maximumInitialEnemies
             : outdoorEnemyCount < 4 || outdoorEnemyCount > 6) ||
        (resourceEcologyRules
             ? outdoorRegularLootCount != expectedResourceLootCount
             : outdoorRegularLootCount < 6 ||
                   outdoorRegularLootCount > 9) ||
        (interiorRules &&
         (raid.interiors.size() != expectedInteriorCount ||
          interiorEnemyCount != expectedInteriorEnemyCount ||
          interiorLootCount != expectedInteriorLootCount)) ||
        (!interiorRules &&
         (!raid.interiors.empty() || interiorEnemyCount != 0U ||
          interiorLootCount != 0U)) ||
        (advancedLootRules &&
         advancedLootCount != raidMap->highRisk.advancedLootSlots.size()) ||
        (!advancedLootRules && advancedLootCount != 0U))
    {
        return {false, "pending Raid header is invalid"};
    }
    return {true, {}};
}

ProfileValidationResult PendingRaidChecks::validateRegionalMissions()
{
    if (!selfRecoveryRules && raid.selfRecovery.has_value())
    {
        return {false, "pending Raid self-recovery rules are invalid"};
    }
    if (!outpostRestorationRules &&
        raid.outpostRestoration.has_value())
    {
        return {false,
                "pending Raid outpost restoration rules are invalid"};
    }
    if (!baseSiteClearanceRules && raid.baseSiteClearance.has_value())
    {
        return {false,
                "pending Raid Base site clearance rules are invalid"};
    }
    if (!basePerimeterSweepRules &&
        raid.basePerimeterSweep.has_value())
    {
        return {false,
                "pending Raid Base perimeter sweep rules are invalid"};
    }
    regionalMissionCount =
        static_cast<std::size_t>(raid.selfRecovery.has_value()) +
        static_cast<std::size_t>(raid.outpostRestoration.has_value()) +
        static_cast<std::size_t>(raid.baseSiteClearance.has_value()) +
        static_cast<std::size_t>(raid.basePerimeterSweep.has_value());
    if (regionalMissionCount > 1U)
    {
        return {false, "pending Raid mission modes cannot be combined"};
    }
    if (raid.hospitalMedicalReserveEnabled &&
        (!supportsHospitalMedicalReserveContent(content.contentVersion()) ||
         raid.mapDefinitionId != kHospitalFloorplanMapId || regionalMissionCount != 0U ||
         (!raid.rescue && !profile.committedRescues.contains(kHospitalMedicalRescueId))))
        return {false, "pending Raid hospital medical reserve is outside ordinary hospital activity"};
    if (raid.rescue && raid.rescue->definitionId == kHospitalMedicalRescueId &&
        (!raid.hospitalMedicalReserveEnabled || raid.rescue->ordinaryResidentCount != 1U ||
         raid.rescue->injuredResidentCount != 1U || raid.rescue->interactionDurationSeconds != 2.0F))
        return {false, "pending Raid hospital rescue is invalid"};
    if (raid.freightBreachEnabled &&
        (regionalMissionCount != 0U || raid.mapDefinitionId != kFreightCrateMapId ||
         !supportsFreightBreachContent(content.contentVersion()) ||
         std::none_of(raid.interiors.begin(), raid.interiors.end(), [](const auto &interior) {
             return interior.id == kFreightCrateSpaceId;
         })))
        return {false, "pending Raid freight breach requires an ordinary Frontier Exchange Raid"};
    if (raid.basePerimeterSweep.has_value())
    {
        try
        {
            const BasePerimeterSweepSnapshot &sweep =
                *raid.basePerimeterSweep;
            const RegionalBaseSiteDefinition &definition =
                content.regionalBaseSite(sweep.baseSiteDefinitionId);
            if (definition.nodeId != raid.travel
                    .startingRegionalOperations.activeBaseNodeId ||
                definition.perimeterSweepMapDefinitionId !=
                    raid.mapDefinitionId ||
                definition.perimeterSweepThreatReductionUnits !=
                    sweep.threatReductionUnits ||
                sweep.threatReductionUnits == 0U ||
                totalBaseThreat(raid.travel.startingBaseSiege) <
                    kBasePerimeterSweepMinimumThreat)
            {
                return {false,
                        "pending Raid Base perimeter sweep is invalid"};
            }
        }
        catch (...)
        {
            return {false,
                    "pending Raid Base perimeter sweep is invalid"};
        }
    }
    if (raid.baseSiteClearance.has_value())
    {
        if (raid.selfRecovery.has_value() ||
            raid.outpostRestoration.has_value())
        {
            return {false,
                    "pending Raid mission modes cannot be combined"};
        }
        try
        {
            const RegionalBaseSiteDefinition &definition =
                content.regionalBaseSite(
                    raid.baseSiteClearance->baseSiteDefinitionId);
            const auto state = raid.travel.startingRegionalOperations
                .baseSites.find(definition.id);
            const auto outpost = definition.outpostDefinitionId.has_value()
                ? raid.travel.startingRegionalOperations.outposts.find(
                      *definition.outpostDefinitionId)
                : raid.travel.startingRegionalOperations.outposts.end();
            if (!definition.clearanceMapDefinitionId.has_value() ||
                *definition.clearanceMapDefinitionId !=
                    raid.mapDefinitionId ||
                !definition.outpostDefinitionId.has_value() ||
                state == raid.travel.startingRegionalOperations
                    .baseSites.end() ||
                state->second.unlocked ||
                outpost == raid.travel.startingRegionalOperations
                    .outposts.end() ||
                outpost->second.unlocked)
            {
                return {false,
                        "pending Raid Base site clearance is invalid"};
            }
        }
        catch (...)
        {
            return {false,
                    "pending Raid Base site clearance is invalid"};
        }
    }
    if (raid.outpostRestoration.has_value())
    {
        if (raid.selfRecovery.has_value())
        {
            return {false,
                    "pending Raid mission modes cannot be combined"};
        }
        try
        {
            const RegionalOutpostRestorationSnapshot &restoration =
                *raid.outpostRestoration;
            const RegionalOutpostDefinition &definition =
                content.regionalOutpost(
                    restoration.outpostDefinitionId);
            const auto state = raid.travel.startingRegionalOperations
                .outposts.find(definition.id);
            if (definition.restorationMapDefinitionId !=
                    raid.mapDefinitionId ||
                state == raid.travel.startingRegionalOperations
                    .outposts.end() ||
                !state->second.unlocked ||
                !state->second.established ||
                !state->second.disrupted ||
                assignedRegionalOutpostStaff(state->second) !=
                    definition.requiredStaff)
            {
                return {false,
                        "pending Raid outpost restoration is invalid"};
            }
        }
        catch (...)
        {
            return {false,
                    "pending Raid outpost restoration is invalid"};
        }
    }
    return {true, {}};
}

ProfileValidationResult PendingRaidChecks::validateRecovery() const
{
    if (pursuit)
    {
        const auto &recovery = *raid.selfRecovery;
        const auto &source = recovery.sourceRecord;
        const auto record = profile.lostRaidRecords.find(source.recordId);
        if (!supportsLostWeaponPursuitContent(content.contentVersion()) ||
            raid.mapDefinitionId != kFieldIntelligenceSourceMapId ||
            source.mapDefinitionId != raid.mapDefinitionId ||
            !validLostRecordMetadata(profile, content, source) || recovery.opened || recovery.roots.size() != 1U ||
            !raid.startingAssets || (pursuit->claimed && !pursuit->deathPosition) ||
            (record != profile.lostRaidRecords.end() && record->second != source) ||
            (!pursuit->claimed && record == profile.lostRaidRecords.end()) ||
            (profile.recoveryTask && profile.recoveryTask->sourceRecord.recordId == source.recordId))
            return {false, "pending Raid pursuit record is invalid"};

        const auto &root = recovery.roots.front();
        const auto selected = selectRaidPursuitWeapon(*raid.startingAssets, content, source);
        const auto *before = raid.startingAssets->find(root.assetId);
        const auto *gun = profile.assets.find(root.assetId);
        const auto *lostBefore = before ? std::get_if<LostRaidAssetLocation>(&before->location) : nullptr;
        const auto *lostNow = gun ? std::get_if<LostRaidAssetLocation>(&gun->location) : nullptr;
        if (selected != root.assetId || !lostBefore || lostBefore->sourceSlot != root.sourceSlot ||
            !gun || gun->definitionId != before->definitionId || gun->quantity != 1U ||
            (pursuit->claimed
                ? lostNow != nullptr
                : !lostNow || lostNow->recordId != source.recordId || lostNow->sourceSlot != root.sourceSlot) ||
            std::any_of(raid.loot.begin(), raid.loot.end(),
                [&](const auto &loot) { return loot.assetId == root.assetId; }))
            return {false, "pending Raid pursuit weapon ownership is invalid"};

        const auto *asset = profile.assets.find(pursuit->corpseAssetId);
        const auto *corpse = asset ? std::get_if<RaidSceneContainerAssetLocation>(&asset->location) : nullptr;
        const Vec2 position = pursuit->deathPosition.value_or(pursuit->fallbackSearchPosition);
        if (!corpse || asset->definitionId != kRaidLostWeaponPursuitCorpseId || corpse->raidId != raid.raidId ||
            corpse->spaceId != outdoorRaidSpaceId() || corpse->position.x != position.x || corpse->position.y != position.y ||
            raid.startingAssets->find(pursuit->corpseAssetId) ||
            !raidLostWeaponCorpsePointClear(*raidMap, raid, position) ||
            std::any_of(profile.assets.records().begin(), profile.assets.records().end(),
                [&](const auto &entry)
                {
                    const auto *stored = std::get_if<StoredAssetLocation>(&entry.second.location);
                    return stored && stored->container.kind == ProfileContainerKind::AssetCompartment &&
                        stored->container.ownerAssetId == pursuit->corpseAssetId;
                }))
            return {false, "pending Raid pursuit corpse is invalid"};
    }
    else if (raid.selfRecovery.has_value())
    {
        const RaidSelfRecoverySnapshot &recovery = *raid.selfRecovery;
        const auto record = profile.lostRaidRecords.find(
            recovery.sourceRecord.recordId);
        const bool sourceOwnershipValid = recovery.opened
            ? record == profile.lostRaidRecords.end()
            : record != profile.lostRaidRecords.end() &&
                record->second == recovery.sourceRecord;
        const RaidAnchorPlacementSnapshot *recoveryAnchor =
            districtLayoutRules
                ? findRaidAnchorPlacement(
                      raid.spatialLayout, kRaidAnchorSelfRecovery)
                : nullptr;
        const bool cacheMatches = districtLayoutRules
            ? recoveryAnchor != nullptr &&
                recovery.cachePosition.x ==
                    recoveryAnchor->bounds.position.x +
                        recoveryAnchor->bounds.size.x * 0.5F &&
                recovery.cachePosition.y ==
                    recoveryAnchor->bounds.position.y +
                        recoveryAnchor->bounds.size.y * 0.5F
            : std::any_of(
                  raidMap->raidLootSlots.begin(),
                  raidMap->raidLootSlots.end(),
                  [&](const RaidLootSlotDefinition &slot)
                  {
                      return slot.position.x == recovery.cachePosition.x &&
                          slot.position.y == recovery.cachePosition.y;
                  });
        std::set<EquipmentSlotKind> sourceSlots;
        std::set<std::uint32_t> recoverySlots;
        bool rootsValid = !recovery.roots.empty();
        for (const RaidSelfRecoveryRootSnapshot &root : recovery.roots)
        {
            const AssetRecord *asset = profile.assets.find(root.assetId);
            const auto *lost = asset != nullptr
                ? std::get_if<LostRaidAssetLocation>(&asset->location)
                : nullptr;
            const auto *ground = asset != nullptr
                ? std::get_if<RaidGroundAssetLocation>(&asset->location)
                : nullptr;
            const bool carried = asset != nullptr &&
                assetIsCarried(profile, root.assetId);
            const auto loot = std::find_if(
                raid.loot.begin(), raid.loot.end(),
                [&](const RaidLootSnapshot &candidate)
                { return candidate.assetId == root.assetId; });
            const bool phaseValid = recovery.opened
                ? asset != nullptr && (carried ||
                    (ground != nullptr &&
                     ground->raidId == raid.raidId &&
                     ground->lootSlotIndex == root.lootSlotIndex)) &&
                    loot != raid.loot.end() &&
                    loot->slotIndex == root.lootSlotIndex &&
                    loot->position.x == root.position.x &&
                    loot->position.y == root.position.y &&
                    loot->collected == carried
                : lost != nullptr &&
                    lost->recordId == recovery.sourceRecord.recordId &&
                    lost->sourceSlot == root.sourceSlot &&
                    loot == raid.loot.end();
            rootsValid = rootsValid && root.assetId != 0U &&
                (recovery.sourceRecord.kind == LostRaidRecordKind::Player ||
                    (asset && isRaidSquadLossRoot(content, recovery.sourceRecord.kind, *asset, root.sourceSlot))) &&
                std::isfinite(root.position.x) &&
                std::isfinite(root.position.y) && phaseValid &&
                sourceSlots.insert(root.sourceSlot).second &&
                recoverySlots.insert(root.lootSlotIndex).second;
        }
        if (!validLostRecordMetadata(profile, content, recovery.sourceRecord) ||
            recovery.sourceRecord.mapDefinitionId != raid.mapDefinitionId ||
            !std::isfinite(recovery.cachePosition.x) ||
            !std::isfinite(recovery.cachePosition.y) ||
            !std::isfinite(recovery.interactionDurationSeconds) ||
            recovery.interactionDurationSeconds <= 0.0F ||
            recovery.interactionDurationSeconds > 10.0F ||
            !cacheMatches || !sourceOwnershipValid || !rootsValid)
        {
            return {false, "pending Raid self-recovery snapshot is invalid"};
        }
    }
    return {true, {}};
}
} // namespace profile_validation
