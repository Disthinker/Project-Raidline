#include "profile_validation.h"
#include "base_construction_domain.h"
#include "base_population_domain.h"
#include "base_resident_medical_domain.h"
#include "base_resource_domain.h"
#include "base_siege_domain.h"
#include "base_workforce_domain.h"
#include "raid_lifecycle.h"
#include "regional_operations_domain.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

namespace profile_validation
{
ProfileValidationResult PendingRaidChecks::validateSpatialLayout() const
{
    if (spatialLayoutRules)
    {
        const auto insideWalkable = [this](ContentRect rect) noexcept
        {
            return std::isfinite(rect.position.x) &&
                std::isfinite(rect.position.y) &&
                std::isfinite(rect.size.x) &&
                std::isfinite(rect.size.y) && rect.size.x > 0.0F &&
                rect.size.y > 0.0F &&
                rect.position.x >=
                    raidMap->walkableBounds.position.x &&
                rect.position.y >=
                    raidMap->walkableBounds.position.y &&
                rect.position.x + rect.size.x <=
                    raidMap->walkableBounds.position.x +
                        raidMap->walkableBounds.size.x &&
                rect.position.y + rect.size.y <=
                    raidMap->walkableBounds.position.y +
                        raidMap->walkableBounds.size.y;
        };
        const ProceduralOutdoorDefinition &procedural =
            raidMap->proceduralOutdoor;
        const bool legacyScatterLayoutRules =
            spatialLayoutRules && !playableOutdoorRules;
        const bool generatedCountValid = !procedural.enabled ||
            raid.spatialLayout.usedFallback ||
            (legacyScatterLayoutRules
                 ? raid.spatialLayout.ballisticBlockers.size() >= 18U &&
                       raid.spatialLayout.ballisticBlockers.size() <= 26U
                 : legacyPlayableOutdoorRules
                     ? raid.spatialLayout.ballisticBlockers.size() >= 70U &&
                           raid.spatialLayout.ballisticBlockers.size() <= 95U
                     : raid.spatialLayout.ballisticBlockers.size() >=
                               procedural.minimumBlockers &&
                           raid.spatialLayout.ballisticBlockers.size() <=
                               procedural.maximumBlockers);
        const auto frozenVersion = raid.spatialLayout.layoutVersion;
        bool districtVersionValid = frozenVersion == (legacyDistrictLayoutRules ? 3U : procedural.layoutVersion);
        if (!legacyDistrictLayoutRules && raid.mapDefinitionId == kHospitalFloorplanMapId &&
            (procedural.layoutVersion == kHospitalLegacyOutdoorLayoutVersion ||
             isHospitalHybridLayoutVersion(procedural.layoutVersion)))
        {
            districtVersionValid = frozenVersion == kHospitalLegacyOutdoorLayoutVersion ||
                (isHospitalHybridLayoutVersion(frozenVersion) && regionalMissionCount == 0U &&
                 supportsHospitalHybridOutdoorContent(content.contentVersion()));
        }
        const bool layoutVersionValid = !playableOutdoorRules ||
            (!procedural.enabled
                 ? raid.spatialLayout.layoutVersion == 0U &&
                       raid.spatialLayout.roadCells.empty()
                 : legacyPlayableOutdoorRules
                     ? raid.spatialLayout.layoutVersion == 2U &&
                           !raid.spatialLayout.roadCells.empty()
                     : districtVersionValid &&
                           !raid.spatialLayout.roadCells.empty());
        const bool fallbackStateValid =
            raid.spatialLayout.usedFallback
                ? raid.spatialLayout.fallbackReason ==
                      RaidMapFallbackReason::AttemptsExhausted
                : raid.spatialLayout.fallbackReason ==
                      RaidMapFallbackReason::None;
        bool fixedLayoutValid = procedural.enabled ||
            raid.spatialLayout.ballisticBlockers.size() ==
                raidMap->ballisticBlockers.size();
        if (!procedural.enabled && fixedLayoutValid)
        {
            for (std::size_t index{};
                 index < raidMap->ballisticBlockers.size();
                 ++index)
            {
                fixedLayoutValid = fixedLayoutValid &&
                    raid.spatialLayout.ballisticBlockers[index] ==
                        raidMap->ballisticBlockers[index].bounds;
            }
        }
        RaidMapGenerationAnchors anchors;
        anchors.playerSpawn = raid.playerSpawn;
        anchors.extractionPoint = raid.extractionPoint;
        anchors.occupiedRegions = {
            raidMap->highRisk.emergencyExtractionPoint,
            raidMap->highRisk.conditionalExtractionPoint,
            raidMap->highRisk.activationControlPoint,
            raidMap->highRisk.advancedResourceArea};
        if (raid.credentialExtraction)
        {
            const auto bounds = raid.credentialExtraction->definition.extractionPoint;
            anchors.occupiedRegions.push_back(bounds);
            anchors.reachablePoints.push_back(Vec2{
                bounds.position.x + bounds.size.x * 0.5F,
                bounds.position.y + bounds.size.y * 0.5F});
        }
        for (const RaidEnemySnapshot &enemy : raid.enemies)
        {
            if (enemy.spaceId != outdoorRaidSpaceId())
            {
                continue;
            }
            anchors.occupiedRegions.push_back(
                ContentRect{enemy.position, enemy.size});
            anchors.reachablePoints.push_back(
                Vec2{enemy.position.x + enemy.size.x * 0.5F,
                     enemy.position.y + enemy.size.y * 0.5F});
        }
        for (const RaidLootSnapshot &loot : raid.loot)
        {
            if (loot.spaceId != outdoorRaidSpaceId())
            {
                continue;
            }
            if (selfRecoveryRootIds.contains(loot.assetId))
            {
                continue;
            }
            anchors.reachablePoints.push_back(loot.position);
        }
        if (raid.selfRecovery.has_value() && !pursuit)
        {
            anchors.reachablePoints.push_back(
                raid.selfRecovery->cachePosition);
        }
        for (const EnemySpawnDefinition &spawn :
             raidMap->highRisk.pressureSpawns)
        {
            anchors.occupiedRegions.push_back(
                ContentRect{spawn.position, spawn.size});
        }
        const auto addRegion = [&anchors](ContentRect region)
        {
            anchors.reachablePoints.push_back(
                Vec2{region.position.x + region.size.x * 0.5F,
                     region.position.y + region.size.y * 0.5F});
        };
        addRegion(raidMap->highRisk.emergencyExtractionPoint);
        addRegion(raidMap->highRisk.conditionalExtractionPoint);
        addRegion(raidMap->highRisk.activationControlPoint);
        addRegion(raidMap->highRisk.advancedResourceArea);
        if (raid.rescue.has_value())
        {
            anchors.occupiedRegions.push_back(
                raid.rescue->transferPoint);
            addRegion(raid.rescue->transferPoint);
        }
        for (std::size_t interiorIndex{};
             interiorIndex < raid.interiors.size(); ++interiorIndex)
        {
            const RaidInteriorSnapshot &interior =
                raid.interiors[interiorIndex];
            if (specialLocationRules && !districtLayoutRules)
            {
                const RaidInteriorDefinition &definition =
                    raidMap->interiors[interiorIndex];
                const auto placement = std::find_if(
                    definition.exteriorPlacements.begin(),
                    definition.exteriorPlacements.end(),
                    [&](const RaidExteriorPlacementDefinition &candidate)
                    {
                        return candidate.entrance ==
                                interior.exteriorEntrance &&
                            candidate.returnPoint.x ==
                                interior.exteriorReturn.x &&
                            candidate.returnPoint.y ==
                                interior.exteriorReturn.y;
                    });
                if (placement == definition.exteriorPlacements.end() ||
                    !raidExteriorPlacementIsLegal(*placement, anchors))
                {
                    return {false,
                            "pending Raid special location is invalid"};
                }
            }
            if (multipleInteriorRules)
            {
                appendRaidExteriorPlacementAnchors(
                    anchors,
                    RaidExteriorPlacementDefinition{
                        {},
                        interior.exteriorEntrance,
                        interior.exteriorReturn});
            }
            else
            {
                anchors.occupiedRegions.push_back(
                    interior.exteriorEntrance);
                addRegion(interior.exteriorEntrance);
            }
        }
        const std::uint64_t expectedLayoutHash = playableOutdoorRules
            ? raidMapLayoutHash(raid.spatialLayout)
            : raidMapLayoutHash(raid.spatialLayout.ballisticBlockers);
        bool districtSnapshotValid = true;
        if (districtLayoutRules)
        {
            std::set<std::string> anchorIds;
            std::set<std::uint16_t> districtIds;
            for (const RaidDistrictSnapshot &district :
                 raid.spatialLayout.districts)
                districtSnapshotValid = districtSnapshotValid &&
                    district.instanceId != 0U &&
                    districtIds.insert(district.instanceId).second &&
                    !district.definitionId.empty() &&
                    !district.displayName.empty() &&
                    !district.cells.empty();
            for (const RaidAnchorPlacementSnapshot &placement :
                 raid.spatialLayout.anchorPlacements)
                districtSnapshotValid = districtSnapshotValid &&
                    !placement.id.empty() &&
                    anchorIds.insert(placement.id).second &&
                    districtIds.contains(placement.districtInstanceId) &&
                    insideWalkable(placement.bounds);
            const auto matchesRect = [&](std::string_view id,
                                         RaidMapAnchorKind kind,
                                         ContentRect bounds)
            {
                const auto *placement = findRaidAnchorPlacement(
                    raid.spatialLayout, id);
                return placement != nullptr && placement->kind == kind &&
                    placement->bounds == bounds;
            };
            const auto matchesPoint = [&](std::string_view id,
                                          RaidMapAnchorKind kind,
                                          Vec2 point,
                                          bool useCenter)
            {
                const auto *placement = findRaidAnchorPlacement(
                    raid.spatialLayout, id);
                if (placement == nullptr || placement->kind != kind)
                    return false;
                const Vec2 expected = useCenter
                    ? Vec2{placement->bounds.position.x +
                               placement->bounds.size.x * 0.5F,
                           placement->bounds.position.y +
                               placement->bounds.size.y * 0.5F}
                    : placement->bounds.position;
                return point.x == expected.x && point.y == expected.y;
            };
            const bool hybridHospital = isHospitalHybridLayoutVersion(frozenVersion);
            // Each authored hospital district occupies one connected region.
            const auto expectedDistricts = hybridHospital ? procedural.districtArchetypes.size() : 8U;
            const auto expectedLandmarks = hybridHospital ? procedural.landmarkTemplates.size() : 3U;
            districtSnapshotValid = districtSnapshotValid &&
                districtVersionValid &&
                raid.spatialLayout.districts.size() == expectedDistricts &&
                raid.spatialLayout.landmarks.size() == expectedLandmarks &&
                !raid.spatialLayout.terrainSpans.empty() &&
                !raid.spatialLayout.props.empty() &&
                matchesPoint(kRaidAnchorPlayerSpawn,
                             RaidMapAnchorKind::PlayerSpawn,
                             raid.playerSpawn, false) &&
                matchesRect(kRaidAnchorNormalExtraction,
                            RaidMapAnchorKind::NormalExtraction,
                            raid.extractionPoint) &&
                findRaidAnchorPlacement(
                    raid.spatialLayout,
                    kRaidAnchorEmergencyExtraction) != nullptr &&
                findRaidAnchorPlacement(
                    raid.spatialLayout,
                    kRaidAnchorConditionalExtraction) != nullptr &&
                findRaidAnchorPlacement(
                    raid.spatialLayout,
                    kRaidAnchorHighRiskControl) != nullptr &&
                findRaidAnchorPlacement(
                    raid.spatialLayout,
                    kRaidAnchorAdvancedResource) != nullptr;
            std::set<std::string> resourcePointIds;
            std::size_t resourceCapacity{};
            if (resourceEcologyRules)
            {
                districtSnapshotValid = districtSnapshotValid &&
                    !raid.spatialLayout.resourcePoints.empty();
                for (const RaidResourcePointSnapshot &resourcePoint :
                     raid.spatialLayout.resourcePoints)
                {
                    const auto definition = std::find_if(
                        raidMap->proceduralOutdoor
                            .resourcePointArchetypes.begin(),
                        raidMap->proceduralOutdoor
                            .resourcePointArchetypes.end(),
                        [&](const RaidResourcePointArchetypeDefinition &value)
                        { return value.id == resourcePoint.definitionId; });
                    const auto *anchor = findRaidAnchorPlacement(
                        raid.spatialLayout, resourcePoint.instanceId);
                    const auto district = std::find_if(
                        raid.spatialLayout.districts.begin(),
                        raid.spatialLayout.districts.end(),
                        [&](const RaidDistrictSnapshot &value)
                        {
                            return value.instanceId ==
                                resourcePoint.districtInstanceId;
                        });
                    const auto landmark = std::find_if(
                        raid.spatialLayout.landmarks.begin(),
                        raid.spatialLayout.landmarks.end(),
                        [&](const RaidLandmarkPlacementSnapshot &value)
                        {
                            return value.definitionId ==
                                resourcePoint.landmarkDefinitionId;
                        });
                    const bool districtAllowed =
                        definition != raidMap->proceduralOutdoor
                            .resourcePointArchetypes.end() &&
                        district != raid.spatialLayout.districts.end() &&
                        (definition->allowedDistrictKinds.empty() ||
                         std::find(
                             definition->allowedDistrictKinds.begin(),
                             definition->allowedDistrictKinds.end(),
                             district->kind) !=
                             definition->allowedDistrictKinds.end());
                    const bool landmarkBindingValid =
                        definition != raidMap->proceduralOutdoor
                            .resourcePointArchetypes.end() &&
                        (definition->landmarkDefinitionId.empty()
                             ? landmark ==
                                   raid.spatialLayout.landmarks.end()
                             : landmark !=
                                       raid.spatialLayout.landmarks.end() &&
                                   landmark->districtInstanceId ==
                                       resourcePoint.districtInstanceId);
                    const bool legacyOrdinaryLootTable =
                        (resourcePoint.definitionId ==
                             "resource_point.frontier.maintenance_cache" ||
                         resourcePoint.definitionId ==
                             "resource_point.frontier.roadside_salvage" ||
                         resourcePoint.definitionId ==
                             "resource_point.frontier.service_supplies") &&
                        resourcePoint.lootTableId ==
                            LootTableDefinitionId{"loot.raid.alpha"};
                    const bool legacyHighValueLootTable =
                        (resourcePoint.definitionId ==
                             "resource_point.frontier.secured_cargo" ||
                         resourcePoint.definitionId ==
                             "resource_point.frontier.freight_manifest" ||
                         resourcePoint.definitionId ==
                             "resource_point.frontier.fabrication_stock") &&
                        resourcePoint.lootTableId == LootTableDefinitionId{
                            "loot.raid.high_risk_v1"};
                    const bool lootTableValid =
                        definition != raidMap->proceduralOutdoor
                            .resourcePointArchetypes.end() &&
                        (resourcePoint.lootTableId ==
                             definition->lootTableId ||
                         (!frontierLootIdentityRules &&
                          (legacyOrdinaryLootTable ||
                           legacyHighValueLootTable)));
                    districtSnapshotValid = districtSnapshotValid &&
                        !resourcePoint.instanceId.empty() &&
                        resourcePointIds.insert(
                            resourcePoint.instanceId).second &&
                        definition != raidMap->proceduralOutdoor
                            .resourcePointArchetypes.end() &&
                        resourcePoint.displayName == definition->displayName &&
                        resourcePoint.kind == definition->kind &&
                        lootTableValid &&
                        resourcePoint.riskTier == definition->riskTier &&
                        resourcePoint.capacity == raidResourcePointCapacity(
                            frozenVersion, *definition, resourcePoint.instanceId) &&
                        resourcePoint.capacity > 0U &&
                        anchor != nullptr &&
                        anchor->kind == RaidMapAnchorKind::ResourcePoint &&
                        resourcePoint.bounds == anchor->bounds &&
                        resourcePoint.districtInstanceId ==
                            anchor->districtInstanceId &&
                        districtAllowed &&
                        resourcePoint.landmarkDefinitionId ==
                            definition->landmarkDefinitionId &&
                        landmarkBindingValid &&
                        insideWalkable(resourcePoint.bounds);
                    resourceCapacity += resourcePoint.capacity;
                }
                for (const RaidResourcePointArchetypeDefinition &definition :
                     raidMap->proceduralOutdoor.resourcePointArchetypes)
                {
                    const std::size_t count = std::count_if(
                        raid.spatialLayout.resourcePoints.begin(),
                        raid.spatialLayout.resourcePoints.end(),
                        [&](const RaidResourcePointSnapshot &value)
                        { return value.definitionId == definition.id; });
                    districtSnapshotValid = districtSnapshotValid &&
                        count >= definition.minimumInstances &&
                        count <= definition.maximumInstances;
                }
                districtSnapshotValid = districtSnapshotValid &&
                    resourceCapacity == outdoorRegularLootCount;
            }
            else
            {
                districtSnapshotValid = districtSnapshotValid &&
                    raid.spatialLayout.resourcePoints.empty();
            }
            if (raid.rescue.has_value())
            {
                districtSnapshotValid = districtSnapshotValid &&
                    matchesRect(kRaidAnchorRescue,
                                RaidMapAnchorKind::Rescue,
                                raid.rescue->transferPoint);
                if (raid.rescue->definitionId == kHospitalMedicalRescueId)
                {
                    const auto *anchor = findRaidAnchorPlacement(raid.spatialLayout, kRaidAnchorRescue);
                    districtSnapshotValid = districtSnapshotValid && anchor &&
                        std::any_of(raid.spatialLayout.districts.begin(), raid.spatialLayout.districts.end(),
                            [anchor](const auto &district) {
                                return district.instanceId == anchor->districtInstanceId &&
                                    (isHospitalRescueDistrictInstance(district.definitionId, kHospitalRescueParkingDistrict) ||
                                     isHospitalRescueDistrictInstance(district.definitionId, kHospitalRescueCampusDistrict));
                            });
                }
            }
            if (encounterEcologyRules)
            {
                const auto *playerAnchor = findRaidAnchorPlacement(
                    raid.spatialLayout,
                    kRaidAnchorPlayerSpawn);
                for (std::size_t index{};
                     index < raid.encounterGroups.size(); ++index)
                {
                    const RaidEncounterGroupSnapshot &group =
                        raid.encounterGroups[index];
                    const auto *anchor = findRaidAnchorPlacement(
                        raid.spatialLayout,
                        raidIndexedAnchorId("encounter", index));
                    if (anchor == nullptr)
                    {
                        districtSnapshotValid = false;
                        continue;
                    }
                    const Vec2 anchorCenter{
                        anchor->bounds.position.x +
                            anchor->bounds.size.x * 0.5F,
                        anchor->bounds.position.y +
                            anchor->bounds.size.y * 0.5F};
                    const auto definition = std::find_if(
                        raidMap->proceduralOutdoor
                            .encounterArchetypes.begin(),
                        raidMap->proceduralOutdoor
                            .encounterArchetypes.end(),
                        [&](const RaidEncounterArchetypeDefinition &value)
                        { return value.id == group.definitionId; });
                    const auto district = std::find_if(
                        raid.spatialLayout.districts.begin(),
                        raid.spatialLayout.districts.end(),
                        [&](const RaidDistrictSnapshot &value)
                        {
                            return value.instanceId ==
                                anchor->districtInstanceId;
                        });
                    const bool districtAllowed =
                        definition != raidMap->proceduralOutdoor
                            .encounterArchetypes.end() &&
                        district != raid.spatialLayout.districts.end() &&
                        std::find(
                            definition->allowedDistrictKinds.begin(),
                            definition->allowedDistrictKinds.end(),
                            district->kind) !=
                            definition->allowedDistrictKinds.end();
                    bool outsidePlayerSpawn =
                        !protectedEncounterSpawnRules;
                    if (protectedEncounterSpawnRules &&
                        playerAnchor != nullptr)
                    {
                        const Vec2 playerCenter{
                            playerAnchor->bounds.position.x +
                                playerAnchor->bounds.size.x * 0.5F,
                            playerAnchor->bounds.position.y +
                                playerAnchor->bounds.size.y * 0.5F};
                        const float radius = raidMap->proceduralOutdoor
                            .minimumEnemySpawnDistance;
                        const ContentRect exclusion{
                            {playerCenter.x - radius,
                             playerCenter.y - radius},
                            {radius * 2.0F, radius * 2.0F}};
                        outsidePlayerSpawn =
                            !overlaps(exclusion, anchor->bounds);
                    }
                    districtSnapshotValid = districtSnapshotValid &&
                        anchor != nullptr &&
                        anchor->kind == RaidMapAnchorKind::Enemy &&
                        districtAllowed &&
                        outsidePlayerSpawn &&
                        group.homePosition.x == anchorCenter.x &&
                        group.homePosition.y == anchorCenter.y;
                    for (std::uint32_t memberIndex :
                         group.memberEnemyIndices)
                    {
                        if (memberIndex >= raid.enemies.size())
                        {
                            districtSnapshotValid = false;
                            continue;
                        }
                        const RaidEnemySnapshot &enemy =
                            raid.enemies[memberIndex];
                        districtSnapshotValid = districtSnapshotValid &&
                            enemy.position.x >= anchor->bounds.position.x &&
                            enemy.position.y >= anchor->bounds.position.y &&
                            enemy.position.x + enemy.size.x <=
                                anchor->bounds.position.x +
                                    anchor->bounds.size.x &&
                            enemy.position.y + enemy.size.y <=
                                anchor->bounds.position.y +
                                    anchor->bounds.size.y;
                    }
                }
            }
            else
            {
                for (std::size_t index{};
                     index < raid.enemies.size(); ++index)
                {
                    const RaidEnemySnapshot &enemy = raid.enemies[index];
                    if (enemy.spaceId == outdoorRaidSpaceId())
                    {
                        districtSnapshotValid = districtSnapshotValid &&
                            matchesPoint(
                                raidIndexedAnchorId("enemy", index),
                                RaidMapAnchorKind::Enemy,
                                enemy.position, false);
                    }
                }
            }
            for (std::size_t index{}; index < raid.loot.size(); ++index)
            {
                const RaidLootSnapshot &loot = raid.loot[index];
                if (loot.spaceId == outdoorRaidSpaceId() &&
                    !selfRecoveryRootIds.contains(loot.assetId))
                {
                    if (loot.requiresHighRisk)
                    {
                        const std::size_t ordinal = loot.slotIndex -
                            (resourceEcologyRules
                                 ? expectedResourceLootCount
                                 : raidMap->raidLootSlots.size());
                        const std::size_t count = raidMap->highRisk
                            .advancedLootSlots.size();
                        if (highRiskCrisisRules &&
                            raid.highRiskCrisis.has_value())
                        {
                            const ContentRect focus =
                                raid.highRiskCrisis->focusArea;
                            const auto targetPoint = std::find_if(
                                raid.spatialLayout.resourcePoints.begin(),
                                raid.spatialLayout.resourcePoints.end(),
                                [&](const RaidResourcePointSnapshot &value)
                                {
                                    return value.instanceId ==
                                        raid.highRiskCrisis
                                            ->resourcePointInstanceId;
                                });
                            districtSnapshotValid = districtSnapshotValid &&
                                targetPoint !=
                                    raid.spatialLayout.resourcePoints.end() &&
                                loot.resourcePointInstanceId ==
                                    raid.highRiskCrisis
                                        ->resourcePointInstanceId &&
                                loot.resourcePointSlotIndex ==
                                    targetPoint->capacity + ordinal;
                            districtSnapshotValid = districtSnapshotValid &&
                                loot.position.x ==
                                    focus.position.x + focus.size.x *
                                        static_cast<float>(ordinal + 1U) /
                                        static_cast<float>(count + 1U) &&
                                loot.position.y ==
                                    focus.position.y +
                                        focus.size.y * 0.5F;
                        }
                        else
                        {
                            const auto *resource =
                                findRaidAnchorPlacement(
                                    raid.spatialLayout,
                                    kRaidAnchorAdvancedResource);
                            districtSnapshotValid = districtSnapshotValid &&
                                resource != nullptr &&
                                loot.position.x ==
                                    resource->bounds.position.x +
                                        resource->bounds.size.x *
                                            static_cast<float>(
                                                ordinal + 1U) /
                                            static_cast<float>(count + 1U) &&
                                loot.position.y ==
                                    resource->bounds.position.y +
                                        resource->bounds.size.y * 0.5F;
                        }
                    }
                    else if (!resourceEcologyRules)
                        districtSnapshotValid = districtSnapshotValid &&
                            matchesPoint(
                                raidIndexedAnchorId("loot", index),
                                RaidMapAnchorKind::Loot,
                                loot.position, true);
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
                        const Vec2 expected = point ==
                                raid.spatialLayout.resourcePoints.end()
                            ? Vec2{}
                            : raidResourcePointLootPosition(
                                  *point,
                                  loot.resourcePointSlotIndex);
                        districtSnapshotValid = districtSnapshotValid &&
                            point != raid.spatialLayout.resourcePoints.end() &&
                            loot.resourcePointSlotIndex < point->capacity &&
                            loot.position.x == expected.x &&
                            loot.position.y == expected.y;
                    }
                }
            }
            for (std::size_t index{}; index < raid.interiors.size(); ++index)
                districtSnapshotValid = districtSnapshotValid &&
                    matchesRect(raidIndexedAnchorId("interior", index),
                                RaidMapAnchorKind::InteriorEntrance,
                                raid.interiors[index].exteriorEntrance);
            const std::size_t expectedAnchorCount = 6U +
                static_cast<std::size_t>(raid.credentialExtraction.has_value()) +
                static_cast<std::size_t>(raid.rescue.has_value()) +
                static_cast<std::size_t>(raid.selfRecovery.has_value()) +
                (encounterEcologyRules
                     ? raid.encounterGroups.size()
                     : outdoorEnemyCount) +
                (resourceEcologyRules
                     ? raid.spatialLayout.resourcePoints.size()
                     : outdoorRegularLootCount) +
                raidMap->highRisk.pressureSpawns.size() +
                raid.interiors.size();
            districtSnapshotValid = districtSnapshotValid &&
                raid.spatialLayout.anchorPlacements.size() ==
                    expectedAnchorCount;
        }
        if (raid.spatialLayout.layoutHash == 0U ||
            raid.spatialLayout.layoutHash != expectedLayoutHash)
            return {false, "pending Raid spatial layout hash is invalid"};
        if (!layoutVersionValid)
            return {false, "pending Raid spatial layout version is invalid"};
        if (!fallbackStateValid)
            return {false, "pending Raid spatial fallback is invalid"};
        if (!generatedCountValid || !fixedLayoutValid)
            return {false, "pending Raid spatial blocker set is invalid"};
        if (!districtSnapshotValid)
            return {false, "pending Raid district snapshot is invalid"};
        if ((procedural.enabled &&
             (raid.spatialLayout.generationAttempt == 0U ||
              raid.spatialLayout.generationAttempt >
                  procedural.maximumAttempts)) ||
            (!procedural.enabled &&
             (raid.spatialLayout.generationAttempt != 0U ||
              raid.spatialLayout.usedFallback)))
            return {false, "pending Raid generation attempt is invalid"};
        if (std::any_of(
                raid.spatialLayout.ballisticBlockers.begin(),
                raid.spatialLayout.ballisticBlockers.end(),
                [&insideWalkable](ContentRect blocker)
                { return !insideWalkable(blocker); }))
            return {false, "pending Raid spatial blocker bounds are invalid"};
        if (procedural.enabled && !legacyPlayableOutdoorRules &&
            !raidMapLayoutConnectsAnchors(
                *raidMap, raid.spatialLayout, anchors))
            return {false, "pending Raid spatial connectivity is invalid"};
    }
    return {true, {}};
}

ProfileValidationResult PendingRaidChecks::validateHighRiskCrisis() const
{
    if (highRiskCrisisRules != raid.highRiskCrisis.has_value())
    {
        return {false, "pending Raid high-risk crisis rules are invalid"};
    }
    if (raid.highRiskCrisis.has_value())
    {
        const RaidHighRiskCrisisSnapshot &crisis = *raid.highRiskCrisis;
        const bool legacyCrisisLootTable =
            raid.rulesVersion ==
                "procedural-frontier-high-risk-crisis-28" &&
            ((crisis.definitionId ==
                  "crisis.frontier.road_convergence" &&
              crisis.advancedLootTableId == LootTableDefinitionId{
                  "loot.frontier.service_supplies_v1"}) ||
             (crisis.definitionId ==
                  "crisis.frontier.industrial_breach" &&
              crisis.advancedLootTableId == LootTableDefinitionId{
                  "loot.frontier.fabrication_stock_v1"}) ||
             (crisis.definitionId ==
                  "crisis.frontier.freight_lockdown" &&
              crisis.advancedLootTableId == LootTableDefinitionId{
                  "loot.frontier.freight_manifest_v1"}));
        const auto definition = std::find_if(
            raidMap->highRisk.crises.begin(),
            raidMap->highRisk.crises.end(),
            [&](const HighRiskCrisisDefinition &candidate)
            { return candidate.id == crisis.definitionId; });
        const auto resourcePoint = std::find_if(
            raid.spatialLayout.resourcePoints.begin(),
            raid.spatialLayout.resourcePoints.end(),
            [&](const RaidResourcePointSnapshot &candidate)
            {
                return candidate.instanceId ==
                    crisis.resourcePointInstanceId;
            });
        const auto district = std::find_if(
            raid.spatialLayout.districts.begin(),
            raid.spatialLayout.districts.end(),
            [&](const RaidDistrictSnapshot &candidate)
            { return candidate.instanceId == crisis.districtInstanceId; });
        if (definition == raidMap->highRisk.crises.end() ||
            resourcePoint == raid.spatialLayout.resourcePoints.end() ||
            district == raid.spatialLayout.districts.end() ||
            crisis.displayName != definition->displayName ||
            crisis.warning != definition->warning ||
            crisis.districtInstanceId !=
                resourcePoint->districtInstanceId ||
            !(crisis.focusArea == resourcePoint->bounds) ||
            std::find(
                definition->allowedDistrictKinds.begin(),
                definition->allowedDistrictKinds.end(),
                district->kind) ==
                definition->allowedDistrictKinds.end() ||
            crisis.initialWaveDelaySeconds !=
                definition->initialWaveDelaySeconds ||
            crisis.waveIntervalSeconds !=
                definition->waveIntervalSeconds ||
            crisis.waveSize != definition->waveSize ||
            crisis.activeEnemyCap != definition->activeEnemyCap ||
            crisis.activeEnemyCap < outdoorEnemyCount ||
            (crisis.advancedLootTableId !=
                 definition->advancedLootTableId &&
             !legacyCrisisLootTable) ||
            crisis.pressureSpawns.size() !=
                definition->pressureSpawnCount)
        {
            return {false, "pending Raid high-risk crisis is invalid"};
        }
        if (const auto &blockade = crisis.roadBlockade)
        {
            const auto insideWalkable = [&](Vec2 point)
            {
                const auto &walkable = raidMap->walkableBounds;
                return point.x >= walkable.position.x && point.y >= walkable.position.y &&
                    point.x <= walkable.position.x + walkable.size.x &&
                    point.y <= walkable.position.y + walkable.size.y;
            };
            const auto &bounds = blockade->bounds;
            const Vec2 farCorner{bounds.position.x + bounds.size.x,
                                 bounds.position.y + bounds.size.y};
            if (!supportsFrontierHighRiskBlockadeContent(content.contentVersion()) ||
                regionalMissionCount != 0U || raid.mapDefinitionId != kFreightCrateMapId ||
                !(bounds.size.x > 0.0F && bounds.size.y > 0.0F) ||
                !insideWalkable(bounds.position) || !insideWalkable(farCorner) ||
                !insideWalkable(blockade->routeEntry) || !insideWalkable(blockade->routeExit) ||
                !std::all_of(blockade->detourCorners.begin(), blockade->detourCorners.end(), insideWalkable) ||
                !(blockade->detourExtraDistance >= kRaidRoadBlockadeMinimumDetour &&
                  blockade->detourExtraDistance <= kRaidRoadBlockadeMaximumDetour))
                return {false, "pending Raid road blockade is invalid"};
        }
        std::set<std::string> pressureAnchorIds;
        for (const RaidHighRiskPressureSpawnSnapshot &spawn :
             crisis.pressureSpawns)
        {
            const auto *anchor = findRaidAnchorPlacement(
                raid.spatialLayout, spawn.anchorId);
            const auto source = std::find_if(
                raidMap->highRisk.pressureSpawns.begin(),
                raidMap->highRisk.pressureSpawns.end(),
                [&](const EnemySpawnDefinition &candidate)
                {
                    const std::size_t index = static_cast<std::size_t>(
                        &candidate -
                        raidMap->highRisk.pressureSpawns.data());
                    return spawn.anchorId ==
                        raidIndexedAnchorId("pressure", index);
                });
            if (spawn.anchorId.empty() ||
                !pressureAnchorIds.insert(spawn.anchorId).second ||
                anchor == nullptr ||
                anchor->kind != RaidMapAnchorKind::PressureSpawn ||
                source == raidMap->highRisk.pressureSpawns.end() ||
                spawn.position.x != anchor->bounds.position.x ||
                spawn.position.y != anchor->bounds.position.y ||
                spawn.size.x != anchor->bounds.size.x ||
                spawn.size.y != anchor->bounds.size.y ||
                spawn.maximumHealth != source->maximumHealth)
            {
                return {false,
                        "pending Raid high-risk pressure source is invalid"};
            }
        }
    }
    return {true, {}};
}

ProfileValidationResult PendingRaidChecks::validateInteriors() const
{
    if (interiorRules)
    {
        const auto validRectInSpace = [](ContentRect rect,
                                         Vec2 worldSize) noexcept
        {
            return std::isfinite(rect.position.x) &&
                std::isfinite(rect.position.y) &&
                std::isfinite(rect.size.x) &&
                std::isfinite(rect.size.y) && rect.size.x > 0.0F &&
                rect.size.y > 0.0F && rect.position.x >= 0.0F &&
                rect.position.y >= 0.0F &&
                rect.position.x + rect.size.x <= worldSize.x &&
                rect.position.y + rect.size.y <= worldSize.y;
        };
        for (std::size_t index{}; index < raid.interiors.size(); ++index)
        {
            const RaidInteriorSnapshot &snapshot = raid.interiors[index];
            const RaidInteriorDefinition &definition =
                raidMap->interiors[index];
            const bool blockersMatch =
                snapshot.ballisticBlockers.size() ==
                    definition.ballisticBlockers.size() &&
                std::equal(
                    snapshot.ballisticBlockers.begin(),
                    snapshot.ballisticBlockers.end(),
                    definition.ballisticBlockers.begin(),
                    [](ContentRect bounds,
                       const BallisticBlockerDefinition &blocker)
                    { return bounds == blocker.bounds; });
            const RaidAnchorPlacementSnapshot *districtPortal =
                districtLayoutRules
                    ? findRaidAnchorPlacement(
                          raid.spatialLayout,
                          raidIndexedAnchorId("interior", index))
                    : nullptr;
            if (hospitalDepotRaid)
            {
                const auto landmark = std::find_if(raid.spatialLayout.landmarks.begin(),
                    raid.spatialLayout.landmarks.end(), [&](const RaidLandmarkPlacementSnapshot &entry)
                    { return entry.definitionId == definition.landmarkDefinitionId; });
                if (!districtPortal || landmark == raid.spatialLayout.landmarks.end() || landmark->roadSockets.empty())
                    return {false, "pending Raid hospital landmark entrance is missing"};
                const auto &entrance = districtPortal->bounds;
                const Vec2 center{entrance.position.x + entrance.size.x * 0.5F,
                                  entrance.position.y + entrance.size.y * 0.5F};
                const auto returnPoint = raidExteriorReturnPoint(*raidMap, entrance);
                if (center.x != landmark->roadSockets.front().x || center.y != landmark->roadSockets.front().y ||
                    snapshot.exteriorReturn.x != returnPoint.x || snapshot.exteriorReturn.y != returnPoint.y)
                    return {false, "pending Raid hospital entrance is bound to the wrong landmark"};
            }
            const bool portalMatches = districtLayoutRules
                ? districtPortal != nullptr &&
                      districtPortal->bounds == snapshot.exteriorEntrance &&
                      std::isfinite(snapshot.exteriorReturn.x) &&
                      std::isfinite(snapshot.exteriorReturn.y) &&
                      snapshot.exteriorReturn.x >= 0.0F &&
                      snapshot.exteriorReturn.y >= 0.0F &&
                      snapshot.exteriorReturn.x <= raidMap->worldSize.x &&
                      snapshot.exteriorReturn.y <= raidMap->worldSize.y
                : specialLocationRules
                ? std::any_of(
                      definition.exteriorPlacements.begin(),
                      definition.exteriorPlacements.end(),
                      [&](const RaidExteriorPlacementDefinition &placement)
                      {
                          return placement.entrance ==
                                  snapshot.exteriorEntrance &&
                              placement.returnPoint.x ==
                                  snapshot.exteriorReturn.x &&
                              placement.returnPoint.y ==
                                  snapshot.exteriorReturn.y;
                      })
                : snapshot.exteriorEntrance ==
                          definition.exteriorEntrance &&
                      snapshot.exteriorReturn.x ==
                          definition.exteriorReturn.x &&
                      snapshot.exteriorReturn.y ==
                          definition.exteriorReturn.y;
            if (snapshot.id != definition.id ||
                snapshot.displayName != definition.displayName ||
                (buildingIntelligenceRules &&
                 snapshot.layoutKnown !=
                     profile.raidInteriorIntelligence.knows(snapshot.id)) ||
                (!buildingIntelligenceRules && snapshot.layoutKnown) ||
                snapshot.worldSize.x != definition.worldSize.x ||
                snapshot.worldSize.y != definition.worldSize.y ||
                !portalMatches ||
                snapshot.interiorSpawn.x != definition.interiorSpawn.x ||
                snapshot.interiorSpawn.y != definition.interiorSpawn.y ||
                snapshot.interiorExit != definition.interiorExit ||
                !std::isfinite(snapshot.worldSize.x) ||
                !std::isfinite(snapshot.worldSize.y) ||
                snapshot.worldSize.x <= 0.0F ||
                snapshot.worldSize.y <= 0.0F ||
                !validRectInSpace(
                    snapshot.interiorExit, snapshot.worldSize) ||
                !blockersMatch ||
                std::any_of(
                    snapshot.ballisticBlockers.begin(),
                    snapshot.ballisticBlockers.end(),
                    [&](ContentRect blocker)
                    { return !validRectInSpace(blocker, snapshot.worldSize); }))
            {
                return {false, "pending Raid interior snapshot is invalid"};
            }
        }
    }
    return {true, {}};
}

ProfileValidationResult PendingRaidChecks::validateTravel() const
{
    if (travelRules)
    {
        const BaseResourceBundle &startingPool =
            raid.travel.startingBaseResources.pool;
        const BaseResourceBundle &startingShortfall =
            raid.travel.startingBaseResources.lastShortfall;
        const std::uint64_t startingCompletedDays =
            projectWorldClock(
                raid.travel.startingWorldClock).completedDays;
        const bool outboundWouldOverflow =
            raid.travel.startingWorldClock.elapsedWorldMinutes >
                std::numeric_limits<std::uint64_t>::max() -
                    raid.travel.outboundMinutes;
        bool startingConstructionValid =
            raid.travel.startingBaseConstruction.materialUnits <=
                content.maximumBaseConstructionMaterials() &&
            raid.travel.startingBedCapacity <= kMaximumBedCapacity &&
            raid.travel.startingInjuredResidents <=
                profile.basePopulation.ordinaryResidents;
        for (const auto &[definitionId, placement] :
             raid.travel.startingBaseConstruction.facilities)
        {
            try
            {
                static_cast<void>(content.baseFacility(definitionId));
            }
            catch (...)
            {
                startingConstructionValid = false;
            }
            startingConstructionValid = startingConstructionValid &&
                (placement ==
                     BaseConstructionState::FacilityPlacement::Installed ||
                 placement ==
                     BaseConstructionState::FacilityPlacement::Reserve);
            const auto reserveStarted = raid.travel
                .startingBaseConstruction
                .facilityReserveStartedWorldMinutes.find(definitionId);
            startingConstructionValid = startingConstructionValid &&
                ((placement ==
                      BaseConstructionState::FacilityPlacement::Reserve) ==
                 (reserveStarted != raid.travel.startingBaseConstruction
                     .facilityReserveStartedWorldMinutes.end())) &&
                (reserveStarted == raid.travel.startingBaseConstruction
                     .facilityReserveStartedWorldMinutes.end() ||
                 reserveStarted->second <= raid.travel.startingWorldClock
                     .elapsedWorldMinutes);
        }
        for (const auto &[definitionId, reserveStarted] : raid.travel
                 .startingBaseConstruction
                 .facilityReserveStartedWorldMinutes)
        {
            static_cast<void>(reserveStarted);
            startingConstructionValid = startingConstructionValid &&
                raid.travel.startingBaseConstruction.facilities.contains(
                    definitionId);
        }
        const auto startingOwnsFacility = [&](std::string_view value)
        {
            return raid.travel.startingBaseConstruction.facilities.contains(
                BaseFacilityDefinitionId{std::string{value}});
        };
        startingConstructionValid = startingConstructionValid &&
            startingOwnsFacility("base_facility.warehouse") &&
            (raid.travel.startingBaseConstruction.dormitoryLevel > 0U) ==
                startingOwnsFacility("base_facility.dormitory") &&
            (raid.travel.startingBaseConstruction.kitchenWaterLevel > 0U) ==
                startingOwnsFacility("base_facility.kitchen_water") &&
            (raid.travel.startingBaseConstruction.workshopLevel > 0U) ==
                startingOwnsFacility("base_facility.workshop") &&
            (raid.travel.startingBaseConstruction.medicalLevel > 0U) ==
                startingOwnsFacility("base_facility.medical");
        startingConstructionValid = startingConstructionValid &&
            publishedBaseFacilityLevel(
                raid.travel.startingBaseConstruction,
                BaseFacilityUpgradeTarget::Dormitory,
                content) &&
            publishedBaseFacilityLevel(
                raid.travel.startingBaseConstruction,
                BaseFacilityUpgradeTarget::KitchenWater,
                content) &&
            publishedBaseFacilityLevel(
                raid.travel.startingBaseConstruction,
                BaseFacilityUpgradeTarget::Workshop,
                content) &&
            publishedBaseFacilityLevel(
                raid.travel.startingBaseConstruction,
                BaseFacilityUpgradeTarget::Medical,
                content);
        if (raid.travel.startingBaseConstruction.activeProject
                .has_value())
        {
            const ActiveBaseConstructionProject &active =
                *raid.travel.startingBaseConstruction.activeProject;
            try
            {
                const BaseConstructionProjectDefinition &definition =
                    content.baseConstructionProject(active.definitionId);
                const std::uint32_t maximum =
                    content.maximumBaseConstructionMaterials();
                std::uint64_t projectProgressWorldMinute =
                    raid.travel.startingWorldClock.elapsedWorldMinutes;
                const BaseFacilityDefinitionId facilityId =
                    baseFacilityDefinitionId(definition.target);
                const auto reserveStarted = raid.travel
                    .startingBaseConstruction
                    .facilityReserveStartedWorldMinutes.find(facilityId);
                if (reserveStarted != raid.travel.startingBaseConstruction
                        .facilityReserveStartedWorldMinutes.end())
                {
                    projectProgressWorldMinute = reserveStarted->second;
                }
                startingConstructionValid = startingConstructionValid &&
                    baseFacilityLevel(
                        raid.travel.startingBaseConstruction,
                        definition.target) == definition.requiredLevel &&
                    active.lockedMaterialUnits == definition.materialCost &&
                    active.committedWorkers == definition.workerCount &&
                    active.committedWorkers <=
                        profile.basePopulation.ordinaryResidents -
                            raid.travel.startingInjuredResidents &&
                    active.startedWorldMinute <
                        active.completionWorldMinute &&
                    active.completionWorldMinute -
                            active.startedWorldMinute ==
                        definition.durationMinutes &&
                    active.completionWorldMinute >
                        projectProgressWorldMinute &&
                    active.lockedMaterialUnits <= maximum &&
                    raid.travel.startingBaseConstruction.materialUnits <=
                        maximum - active.lockedMaterialUnits;
            }
            catch (...)
            {
                startingConstructionValid = false;
            }
        }
        ProfileState startingWorkforceProfile = profile;
        startingWorkforceProfile.baseConstruction =
            raid.travel.startingBaseConstruction;
        startingWorkforceProfile.baseWorkforce =
            raid.travel.startingBaseWorkforce;
        startingWorkforceProfile.basePopulation.injuredResidents =
            raid.travel.startingInjuredResidents;
        startingWorkforceProfile.basePopulation.injuredByProfession =
            raid.travel.startingInjuredByProfession;
        std::uint64_t startingInjuredProfessionTotal{};
        bool startingInjuredProfessionsValid = true;
        for (std::size_t index = 0;
             index < kBaseResidentProfessionCount;
             ++index)
        {
            startingInjuredProfessionTotal +=
                raid.travel.startingInjuredByProfession[index];
            startingInjuredProfessionsValid =
                startingInjuredProfessionsValid &&
                raid.travel.startingInjuredByProfession[index] <=
                    profile.basePopulation.professionResidents[index];
        }
        const BaseWorkforceProjection startingWorkforce =
            projectBaseWorkforce(startingWorkforceProfile);
        const bool startingWorkforceValid =
            startingInjuredProfessionsValid &&
            startingInjuredProfessionTotal ==
                raid.travel.startingInjuredResidents &&
            startingWorkforce.assignedResidents <=
                startingWorkforce.healthyResidents &&
            (!raid.travel.startingBaseWorkforce.workshopWorker.has_value() ||
             baseFacilityAcceptsProfession(
                 BaseFacilityStaffingKind::Workshop,
                 *raid.travel.startingBaseWorkforce.workshopWorker)) &&
            (!raid.travel.startingBaseWorkforce.medicalWorker.has_value() ||
             baseFacilityAcceptsProfession(
                 BaseFacilityStaffingKind::Medical,
                 *raid.travel.startingBaseWorkforce.medicalWorker));
        bool startingResidentMedicalValid = true;
        if (raid.travel.startingResidentMedical.activeTreatment.has_value())
        {
            const ActiveResidentTreatment &treatment =
                *raid.travel.startingResidentMedical.activeTreatment;
            const ResidentMedicalDefinition &definition =
                content.residentMedical();
            const auto reserve = raid.travel.startingBaseConstruction.facilityReserveStartedWorldMinutes.find(
                BaseFacilityDefinitionId{"base_facility.medical"});
            const auto treatmentMinute = (treatment.usesMedicalReserve || treatment.emergencyPowerBonusMinutes) &&
                reserve != raid.travel.startingBaseConstruction.facilityReserveStartedWorldMinutes.end()
                ? reserve->second : raid.travel.startingWorldClock.elapsedWorldMinutes;
            startingResidentMedicalValid =
                treatment.jobId > 0U &&
                treatment.jobId < profile.nextBaseServiceJobId &&
                treatment.startedWorldMinute <
                    treatment.completionWorldMinute &&
                treatment.startedWorldMinute <=
                    raid.travel.startingWorldClock.elapsedWorldMinutes &&
                validPowerJobBonus(treatment.emergencyPowerBonusMinutes, treatment.startedWorldMinute,
                                  treatment.completionWorldMinute, treatmentMinute) &&
                treatment.completionWorldMinute - treatment.emergencyPowerBonusMinutes > treatmentMinute &&
                treatment.completionWorldMinute -
                        treatment.startedWorldMinute ==
                    applyBaseFacilityTaskDuration(
                        definition.durationMinutes,
                        BaseFacilityStaffingKind::Medical,
                        treatment.workerProfession,
                        raid.travel.startingBaseConstruction.medicalLevel,
                        content.baseWorkforce()) &&
                validResidentTreatmentCost(treatment, content) &&
                raid.travel.startingInjuredResidents > 0U;
        }
        const auto &startingPower = raid.travel.startingEmergencyPower;
        const auto &startingTreatment = raid.travel.startingResidentMedical.activeTreatment;
        const auto &currentOrder = profile.baseManufacturing.activeOrder;
        const auto startingMinute = raid.travel.startingWorldClock.elapsedWorldMinutes;
        const auto startingWorkshop = currentOrder && !currentOrder->outputReady &&
            currentOrder->recipeDefinitionId != kArmorRepairResearchId
            ? std::optional{currentOrder->jobId} : std::nullopt;
        if ((startingPower && !validEmergencyPower(*startingPower, raid.travel.startingBaseConstruction,
                startingMinute, startingWorkshop,
                startingTreatment ? std::optional{startingTreatment->jobId} : std::nullopt)) ||
            (raid.travel.startingManufacturingPowerBonusMinutes &&
             (!currentOrder || raid.travel.startingManufacturingPowerBonusMinutes > currentOrder->emergencyPowerBonusMinutes ||
              !validPowerJobBonus(raid.travel.startingManufacturingPowerBonusMinutes, currentOrder->startedWorldMinute,
                                  currentOrder->completionWorldMinute, startingMinute))))
            return {false, "pending Raid starting emergency power is invalid"};
        bool regionalTravelValid = true;
        if (raid.rulesVersion == "regional-route-network-17" ||
            raid.rulesVersion == "regional-outpost-restoration-18" ||
            raid.rulesVersion == "regional-base-site-clearance-19" ||
            raid.rulesVersion == "regional-base-perimeter-sweep-20" ||
            playableOutdoorRules)
        {
            ProfileState startingRouteProfile = profile;
            startingRouteProfile.regionalOperations =
                raid.travel.startingRegionalOperations;
            const RegionalRoutePlan route = queryRegionalRoute(
                startingRouteProfile, content, raid.mapDefinitionId);
            regionalTravelValid =
                route.reachable &&
                route.routeIds == raid.travel.routeIds &&
                route.travelMinutes == raid.travel.outboundMinutes &&
                route.travelMinutes == raid.travel.returnMinutes &&
                route.travelMinutes <=
                    std::numeric_limits<std::uint32_t>::max() / 2U &&
                route.travelMinutes * 2U ==
                    raid.travel.failureRegroupMinutes &&
                raid.travel.startingRegionalOperations ==
                    profile.regionalOperations;
        }
        else
        {
            regionalTravelValid = raid.travel.routeIds.empty();
        }
        const BaseSiegeState &startingSiege =
            raid.travel.startingBaseSiege;
        const bool startingSiegeValid =
            startingSiege.raidThreatUnits <=
                kBaseSiegeThreatThreshold &&
            startingSiege.populationThreatUnits <=
                kBaseSiegeThreatThreshold &&
            startingSiege.siteThreatUnits <=
                kBaseSiegeThreatThreshold &&
            static_cast<std::uint64_t>(
                startingSiege.raidThreatUnits) +
                    startingSiege.populationThreatUnits +
                    startingSiege.siteThreatUnits <=
                kBaseSiegeThreatThreshold &&
            startingSiege.resolvedDayCount <= startingCompletedDays &&
            !startingSiege.warningActive &&
            startingSiege.warningRemainingSeconds == 0U;
        if (!startingSiegeValid)
        {
            return {false,
                    "pending Raid starting Base siege snapshot is invalid"};
        }
        if (!regionalTravelValid)
        {
            return {false,
                    "pending Raid regional travel snapshot is invalid"};
        }
        if (raid.travel.outboundMinutes == 0U ||
            raid.travel.returnMinutes == 0U ||
            raid.travel.failureRegroupMinutes <
                raid.travel.returnMinutes ||
            outboundWouldOverflow ||
            profile.worldClock.elapsedWorldMinutes <
                raid.travel.startingWorldClock.elapsedWorldMinutes +
                    raid.travel.outboundMinutes ||
            startingPool.food > kMaximumBaseResource ||
            startingPool.hygiene > kMaximumBaseResource ||
            startingPool.morale > kMaximumBaseResource ||
            startingPool.security > kMaximumBaseResource ||
            startingShortfall.food > kMaximumBaseResource ||
            startingShortfall.hygiene > kMaximumBaseResource ||
            startingShortfall.morale > kMaximumBaseResource ||
            startingShortfall.security > kMaximumBaseResource ||
            raid.travel.startingBaseResources
                    .resolvedDemandCycleCount > startingCompletedDays ||
            !validBasePriorityState(
                raid.travel.startingBasePriority,
                raid.travel.startingWorldClock.elapsedWorldMinutes,
                content) ||
            !validBaseMoraleSnapshot(
                raid.travel.startingBaseMorale,
                raid.travel.startingBaseCommunityEvent,
                profile.profileId,
                raid.travel.startingWorldClock,
                content) ||
             !startingConstructionValid || !startingWorkforceValid ||
            !startingResidentMedicalValid ||
            !validIntelligenceArchive(content,
                raid.travel.startingRaidIntelligence))
        {
            return {false, "pending Raid travel snapshot is invalid"};
        }
    }
    return {true, {}};
}
} // namespace profile_validation
