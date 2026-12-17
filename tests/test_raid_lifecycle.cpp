#include "raid_visibility_fixture.h"
#include <gtest/gtest.h>

#include "base_workforce_domain.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <numeric>
#include <set>
#include <tuple>

#include "alpha_content_ids.h"
#include "base_facility_layout_domain.h"
#include "base_manufacturing_domain.h"
#include "base_migration_domain.h"
#include "base_morale_domain.h"
#include "base_resource_domain.h"
#include "base_siege_domain.h"
#include "economy_domain.h"
#include "raid_lifecycle.h"
#include "raid_fire_support_domain.h"
#include "raid_corpse_search.h"
#include "lost_raid_domain.h"
#include "medical_domain.h"
#include "recovery_task_domain.h"
#include "raid_corpse_legacy_fixture.h"
#include "raid_credential_legacy_fixture.h"
#include "raid_optics_legacy_fixture.h"
#include "raid_runner_legacy_fixture.h"
#include "raid_rescue_domain.h"
#include "regional_operations_domain.h"

namespace
{
void checkOrdinaryBarrelSites(const MapDefinition &map, const PendingRaidSnapshot &raid)
{
    ASSERT_EQ(raid.volatileBarrels.size(), 2U);
    EXPECT_EQ(raid.volatileBarrels, selectRaidVolatileBarrels(map, raid));
    const auto &first = raid.volatileBarrels[0];
    const auto &second = raid.volatileBarrels[1];
    EXPECT_EQ(first.id, 1U);
    EXPECT_EQ(second.id, 2U);
    EXPECT_GT(std::hypot(first.center.x - second.center.x, first.center.y - second.center.y), 480.0F);
    for (const auto &barrel : raid.volatileBarrels)
    {
        EXPECT_TRUE(validRaidVolatileBarrelPlacement(map, raid, barrel.center));
        for (const auto &wall : raid.spatialLayout.ballisticBlockers)
        {
            const float x = std::clamp(barrel.center.x, wall.position.x, wall.position.x + wall.size.x);
            const float y = std::clamp(barrel.center.y, wall.position.y, wall.position.y + wall.size.y);
            EXPECT_GT(std::hypot(barrel.center.x - x, barrel.center.y - y), kRaidVolatileBarrelRadius);
        }
    }
    EXPECT_FALSE(validRaidVolatileBarrelPlacement(map, raid, raid.playerSpawn));
    EXPECT_FALSE(validRaidVolatileBarrelPlacement(map, raid, raid.extractionPoint.position));
    for (const auto &interior : raid.interiors)
    {
        EXPECT_FALSE(validRaidVolatileBarrelPlacement(map, raid, interior.exteriorEntrance.position));
        EXPECT_FALSE(validRaidVolatileBarrelPlacement(map, raid, interior.exteriorReturn));
    }
}
}

TEST(RaidLifecycleTest, FrontierRoadBlockadeChangesOnlyFirstAdvancedRoll)
{
    // Compare the 87 and 88 releases with their original loot pool.
    auto blockadeRelease = contentBeforeHospitalHybridOutdoorJson();
    blockadeRelease["content_version"] = kFrontierHighRiskBlockadeContentVersion;
    const auto current = ContentRegistry::fromJson(blockadeRelease.dump());
    const auto previous = contentBeforeFrontierRoadBlockade();
    for (const std::uint64_t seed : {2U, 11U})
    {
        SCOPED_TRACE(seed);
        auto profile = makeNewAlphaProfile("blockade-roll-contract", current);
        auto old = makeNewAlphaProfile("blockade-roll-contract", previous);
        const DeployCommand command{"blockade-raid", "blockade-settlement", seed, kFreightCrateMapId};
        const auto deployed = executeDeploy(profile, current, command, {profile.revision, "deploy"});
        ASSERT_TRUE(deployed.succeeded) << deployed.message;
        const auto oldDeployment = executeDeploy(old, previous, command, {old.revision, "deploy"});
        ASSERT_TRUE(oldDeployment.succeeded) << oldDeployment.message;
        const auto &raid = *profile.pendingRaid;
        const auto &oldRaid = *old.pendingRaid;
        ASSERT_TRUE(raid.highRiskCrisis && oldRaid.highRiskCrisis);
        EXPECT_FALSE(oldRaid.highRiskCrisis->roadBlockade);
        auto crisis = *raid.highRiskCrisis;
        crisis.roadBlockade.reset();
        EXPECT_EQ(crisis, *oldRaid.highRiskCrisis);
        EXPECT_EQ(raid.spatialLayout, oldRaid.spatialLayout);
        EXPECT_EQ(raid.enemies, oldRaid.enemies);
        EXPECT_EQ(raid.encounterGroups, oldRaid.encounterGroups);
        EXPECT_EQ(raid.spawnExtractionPairId, oldRaid.spawnExtractionPairId);
        EXPECT_EQ(profile.assets.nextAssetId(), old.assets.nextAssetId());

        auto expectedLoot = oldRaid.loot;
        ASSERT_EQ(raid.highRiskCrisis->roadBlockade.has_value(), seed == 2U);
        if (raid.highRiskCrisis->roadBlockade)
        {
            const auto firstAdvanced = std::find_if(expectedLoot.begin(), expectedLoot.end(), [](const auto &item) {
                return item.requiresHighRisk && item.spaceId == outdoorRaidSpaceId();
            });
            ASSERT_NE(firstAdvanced, expectedLoot.end());
            const auto id = firstAdvanced->assetId;
            EXPECT_NE(firstAdvanced->definitionId, kBlockadeSalvageItemId);
            firstAdvanced->definitionId = kBlockadeSalvageItemId;
            firstAdvanced->quantity = 1U;
            const auto *reward = profile.assets.find(id);
            ASSERT_NE(reward, nullptr);
            EXPECT_EQ(reward->definitionId, firstAdvanced->definitionId);
            EXPECT_EQ(reward->quantity, 1U);
            EXPECT_EQ(reward->location, old.assets.find(id)->location);
            EXPECT_EQ(reward->currentDurability, 0U);
            EXPECT_EQ(reward->remainingCharges, 0U);
            EXPECT_FALSE(reward->fireMode);
            auto tampered = profile;
            const auto first = static_cast<std::size_t>(firstAdvanced - expectedLoot.begin());
            tampered.pendingRaid->loot[first].quantity = 2U;
            EXPECT_FALSE(validateProfileState(tampered, current).valid);
        }
        EXPECT_EQ(raid.loot, expectedLoot);
    }
}

TEST(RaidLifecycleTest, FieldClueCacheReusesOneReachableOrdinaryRollWithoutChangingLootOrArmedScavengers)
{
    const auto &content = publishedContentRegistry();
    // Change the map layout alone so both runs use the same current weapons and loot.
    auto previousLayout = contentBeforeHospitalLandmarkInteriorsJson();
    previousLayout["content_version"] = content.contentVersion();
    const auto previous = ContentRegistry::fromJson(previousLayout.dump());
    const auto &map = content.map(kFieldIntelligenceSourceMapId);
    std::set<std::uint32_t> sites;
    for (std::uint64_t seed = 1; seed <= 48; ++seed)
    {
        SCOPED_TRACE(seed);
        const DeployCommand command{"field-cache-raid", "field-cache-return", seed, map.id};
        auto current = makeNewAlphaProfile("field-cache-budget", content);
        auto old = makeNewAlphaProfile("field-cache-budget", previous);
        const auto now = executeDeploy(current, content, command, {current.revision, "depart"});
        const auto then = executeDeploy(old, previous, command, {old.revision, "depart"});
        ASSERT_TRUE(then.succeeded) << then.message;
        ASSERT_TRUE(now.succeeded) << now.message;
        auto &raid = *current.pendingRaid;
        const auto &legacy = *old.pendingRaid;
        ASSERT_TRUE(raid.fieldClueCache);
        EXPECT_FALSE(raid.fieldClueCache->decodedDocumentId);
        EXPECT_FALSE(legacy.fieldClueCache);
        EXPECT_EQ(raid.loot, legacy.loot);
        EXPECT_EQ(raid.enemies, legacy.enemies);
        auto originalEquipment = raid.armedScavengers;
        for (auto &scavenger : originalEquipment) scavenger.retreatPoint.reset();
        EXPECT_EQ(originalEquipment, legacy.armedScavengers);
        EXPECT_EQ(raid.spatialLayout, legacy.spatialLayout);
        EXPECT_EQ(current.assets.nextAssetId(), old.assets.nextAssetId());
        EXPECT_TRUE(validRaidFieldClueCache(map, raid));
        const auto reward = raid.fieldClueCache->rewardAssetId;
        auto found = std::find_if(raid.loot.begin(), raid.loot.end(),
            [&](const auto &loot) { return loot.assetId == reward; });
        ASSERT_NE(found, raid.loot.end());
        ASSERT_LT(found->slotIndex, map.raidLootSlots.size());
        sites.insert(found->slotIndex);
        EXPECT_EQ(found->spaceId, outdoorRaidSpaceId());
        EXPECT_FALSE(found->collected || found->requiresHighRisk || found->sceneContainerAssetId || found->corpseContainerAssetId);
        const auto *asset = current.assets.find(reward);
        ASSERT_NE(asset, nullptr);
        ASSERT_TRUE(std::holds_alternative<RaidGroundAssetLocation>(asset->location));
        EXPECT_EQ(asset->location, old.assets.find(reward)->location);
        const auto &ordinary = content.lootTable(map.raidLootTableId).entries;
        EXPECT_TRUE(std::any_of(ordinary.begin(), ordinary.end(), [&](const auto &roll) {
            return roll.itemDefinitionId == found->definitionId && found->quantity >= roll.minimumQuantity &&
                found->quantity <= roll.maximumQuantity;
        }));

        // Read-back verifies the original slot even if its item was already collected or used.
        found->collected = true;
        EXPECT_TRUE(validRaidFieldClueCache(map, raid));
        for (const auto &other : raid.loot)
        {
            if (other.assetId == reward) continue;
            raid.fieldClueCache->rewardAssetId = other.assetId;
            EXPECT_FALSE(validRaidFieldClueCache(map, raid));
        }
        raid.fieldClueCache->rewardAssetId = reward;
        found->position.x += 7.0F;
        EXPECT_FALSE(validRaidFieldClueCache(map, raid));
    }
    EXPECT_GT(sites.size(), 2U);
}

TEST(RaidLifecycleTest, VolatileBarrelsAreAbsentFromLegacyCatalogsAndRiverside)
{
    const auto previous = contentBeforeHospitalLandmarkInteriors();
    for (const auto &map : {kHospitalFloorplanMapId, kFreightCrateMapId})
    {
        auto profile = makeNewAlphaProfile("previous-barrel-layout", previous);
        const auto deployed = executeDeploy(profile, previous, {"legacy-raid", "legacy-return", 14, map},
            {profile.revision, "legacy-deploy"});
        ASSERT_TRUE(deployed.succeeded) << deployed.message;
        EXPECT_TRUE(profile.pendingRaid->volatileBarrels.empty());
    }
    const auto &current = publishedContentRegistry();
    auto profile = makeNewAlphaProfile("current-riverside", current);
    const auto deployed = executeDeploy(profile, current, {"river-raid", "river-return", 14, kFieldIntelligenceSourceMapId},
        {profile.revision, "river-deploy"});
    ASSERT_TRUE(deployed.succeeded) << deployed.message;
    EXPECT_TRUE(profile.pendingRaid->volatileBarrels.empty());
}

TEST(RaidLifecycleTest, FrontierRoadBlockadeSalvageSettlesOnlyWithItsExistingCarriedAsset)
{
    const auto &content = publishedContentRegistry();
    const auto &salvage = content.item(kBlockadeSalvageItemId);
    EXPECT_EQ(salvage.inventoryWidthCells, 2);
    EXPECT_EQ(salvage.inventoryHeightCells, 2);
    EXPECT_EQ(salvage.unitWeightGrams, 3200U);
    EXPECT_EQ(salvage.baseConstructionMaterialValue, 5U);
    ASSERT_TRUE(salvage.baseContribution);
    EXPECT_EQ(salvage.baseContribution->security, 16U);
    EXPECT_EQ(salvage.marketRecyclePrice, 55U);

    auto profile = makeNewAlphaProfile("blockade-return-contract", content);
    static_cast<void>(profile.assets.create(content.item(ItemDefinitionId{"item.container.backpack_expedition"}),
        EquippedAssetLocation{EquipmentSlotKind::Backpack}));
    const auto beforeRaid = profile;
    const auto deployed = executeDeploy(profile, content,
        {"blockade-reward-raid", "blockade-reward-settlement", 2U, kFreightCrateMapId},
        {profile.revision, "blockade-reward-deploy"});
    ASSERT_TRUE(deployed.succeeded) << deployed.message;
    ASSERT_TRUE(profile.pendingRaid && profile.pendingRaid->highRiskCrisis);
    ASSERT_TRUE(profile.pendingRaid->highRiskCrisis->roadBlockade);
    const auto first = std::find_if(profile.pendingRaid->loot.begin(), profile.pendingRaid->loot.end(),
        [](const auto &loot) { return loot.requiresHighRisk; });
    ASSERT_NE(first, profile.pendingRaid->loot.end());
    const auto rewardId = first->assetId;
    ASSERT_EQ(first->definitionId, kBlockadeSalvageItemId);
    const auto pickup = pickupObservedRaidLoot(profile, content, rewardId, {profile.revision, "blockade-salvage-pickup"});
    ASSERT_TRUE(pickup.succeeded) << pickup.message;
    auto interrupted = profile;
    ASSERT_TRUE(rollbackPendingRaidToBase(interrupted, content).succeeded);
    EXPECT_FALSE(interrupted.pendingRaid);
    EXPECT_EQ(interrupted.assets.find(rewardId), nullptr);
    EXPECT_EQ(interrupted.assets.nextAssetId(), beforeRaid.assets.nextAssetId());

    const auto settled = settlePendingRaid(profile, content, "blockade-reward-settlement", RaidResultOutcome::Extracted);
    ASSERT_TRUE(settled.succeeded) << settled.message;
    ASSERT_TRUE(profile.lastRaidResult);
    EXPECT_EQ(std::count(profile.lastRaidResult->returnedItemDefinitionIds.begin(),
        profile.lastRaidResult->returnedItemDefinitionIds.end(), kBlockadeSalvageItemId), 1);
    ASSERT_NE(profile.assets.find(rewardId), nullptr);
    EXPECT_TRUE(assetIsCarried(profile, rewardId));
    const auto afterSettlement = profileStateFingerprint(profile);
    const auto replay = settlePendingRaid(profile, content, "blockade-reward-settlement", RaidResultOutcome::Extracted);
    EXPECT_TRUE(replay.succeeded);
    EXPECT_TRUE(replay.alreadyCommitted);
    EXPECT_EQ(profileStateFingerprint(profile), afterSettlement);
}

TEST(RaidLifecycleTest, HospitalRealDeployHasReachableConsumersAcross128Seeds)
{
    const auto &content = publishedContentRegistry();
    std::set<std::uint64_t> hashes;
    std::set<std::uint32_t> depotSlots;
    std::set<ItemDefinitionId> depotMaterials;
    const auto &map = content.map(kHospitalFloorplanMapId);
    const auto initial = makeNewAlphaProfile("hospital-seed-contract", content);
    for (std::uint64_t seed=1; seed<=128; ++seed)
    {
        SCOPED_TRACE(seed);
        auto profile = initial;
        const auto receipt = executeDeploy(profile, content,
            DeployCommand{"hospital-raid", "hospital-settlement", seed,
                MapDefinitionId{"map.raid.hospital_district"}},
            CommandContext{profile.revision,"hospital-deploy"});
        ASSERT_TRUE(receipt.succeeded) << receipt.message;
        ASSERT_TRUE(profile.pendingRaid);
        const auto &raid = *profile.pendingRaid;
        ASSERT_EQ(raid.interiors.size(), 2U);
        ASSERT_NO_FATAL_FAILURE(checkOrdinaryBarrelSites(map, raid));
        EXPECT_EQ(raid.interiors.front().worldSize.x, 2400);
        EXPECT_EQ(raid.interiors.back().id, kHospitalDepotSpaceId);
        const auto depotLoot = std::find_if(raid.loot.begin(), raid.loot.end(),
            [](const auto &entry) { return entry.spaceId == kHospitalDepotSpaceId; });
        ASSERT_NE(depotLoot, raid.loot.end());
        EXPECT_EQ(std::count_if(raid.loot.begin(), raid.loot.end(), [](const auto &entry)
            { return entry.spaceId == kHospitalDepotSpaceId; }), 1);
        EXPECT_EQ(depotLoot->quantity, 1U);
        const auto &sockets = map.interiors.back().lootSlots;
        const auto socket = std::find_if(sockets.begin(), sockets.end(),
            [&](const auto &s) { return s.position.x == depotLoot->position.x && s.position.y == depotLoot->position.y; });
        ASSERT_NE(socket, sockets.end());
        depotSlots.insert(static_cast<std::uint32_t>(socket - sockets.begin()));
        depotMaterials.insert(depotLoot->definitionId);
        auto baselineCapacity = 0U;
        for (const auto &point : raid.spatialLayout.resourcePoints)
        {
            const auto &archetypes = map.proceduralOutdoor.resourcePointArchetypes;
            const auto definition = std::find_if(archetypes.begin(), archetypes.end(),
                [&](const auto &d) { return d.id == point.definitionId; });
            ASSERT_NE(definition, archetypes.end());
            baselineCapacity += definition->capacity;
            EXPECT_EQ(point.capacity, definition->capacity -
                (point.instanceId == "resource_point.hospital.street_supplies:0" ? 1U : 0U));
        }
        EXPECT_EQ(std::count_if(raid.loot.begin(), raid.loot.end(), [](const auto &entry)
            { return !entry.requiresHighRisk && (entry.spaceId == outdoorRaidSpaceId() || entry.spaceId == kHospitalDepotSpaceId); }),
            baselineCapacity);
        EXPECT_EQ(std::count_if(raid.enemies.begin(), raid.enemies.end(), [](const auto &enemy)
            { return enemy.spaceId == kHospitalDepotSpaceId; }), 1);
        const auto outdoorEnemies = std::count_if(raid.enemies.begin(), raid.enemies.end(), [](const auto &enemy)
            { return enemy.spaceId == outdoorRaidSpaceId(); });
        EXPECT_GE(outdoorEnemies + 1, map.proceduralOutdoor.minimumInitialEnemies);
        EXPECT_LE(outdoorEnemies + 1, map.proceduralOutdoor.maximumInitialEnemies);
        ASSERT_TRUE(raid.highRiskCrisis);
        EXPECT_FALSE(raid.highRiskCrisis->roadBlockade);
        EXPECT_TRUE(raid.hospitalNightVisionLoot);
        EXPECT_TRUE(raid.hospitalMedicalReserveEnabled);
        ASSERT_TRUE(raid.rescue);
        EXPECT_EQ(raid.rescue->definitionId, kHospitalMedicalRescueId);
        EXPECT_EQ(raid.rescue->profession, BaseResidentProfession::Medical);
        EXPECT_EQ(raid.rescue->ordinaryResidentCount, 1U);
        EXPECT_EQ(raid.rescue->injuredResidentCount, 1U);
        EXPECT_FLOAT_EQ(raid.rescue->interactionDurationSeconds, 2.0F);
        const auto *rescue = findRaidAnchorPlacement(raid.spatialLayout, kRaidAnchorRescue);
        ASSERT_NE(rescue, nullptr);
        EXPECT_EQ(rescue->bounds, raid.rescue->transferPoint);
        const auto district = std::find_if(raid.spatialLayout.districts.begin(),
            raid.spatialLayout.districts.end(), [rescue](const RaidDistrictSnapshot &entry) {
                return entry.instanceId == rescue->districtInstanceId;
            });
        ASSERT_NE(district, raid.spatialLayout.districts.end());
        EXPECT_TRUE(isHospitalRescueDistrictInstance(district->definitionId, kHospitalRescueParkingDistrict) ||
                    isHospitalRescueDistrictInstance(district->definitionId, kHospitalRescueCampusDistrict));
        EXPECT_EQ(std::count_if(raid.loot.begin(), raid.loot.end(), [](const auto &loot) {
            return loot.definitionId == kHospitalNightVisionId;
        }), 1);
        EXPECT_EQ(std::count_if(raid.enemies.begin(), raid.enemies.end(), [](const auto &enemy) {
            return enemy.spaceId == kHospitalFloorplanSpaceId && isLowLungeEnemyVariant(enemy.variant);
        }), 1);
        EXPECT_EQ(std::count_if(raid.loot.begin(), raid.loot.end(), [](const auto &loot) {
            return loot.spaceId == kHospitalFloorplanSpaceId && loot.definitionId == kRaidFieldSplintId;
        }), 1);
        EXPECT_TRUE(validateProfileState(profile, content).valid);
        hashes.insert(raid.spatialLayout.layoutHash);
        for (const auto id : {kRaidAnchorPlayerSpawn, kRaidAnchorNormalExtraction,
             kRaidAnchorEmergencyExtraction, kRaidAnchorConditionalExtraction,
             kRaidAnchorHighRiskControl, kRaidAnchorAdvancedResource})
            ASSERT_NE(findRaidAnchorPlacement(raid.spatialLayout, id), nullptr);
    }
    EXPECT_GT(hashes.size(), 96U);
    EXPECT_EQ(depotSlots.size(), 2U);
    EXPECT_EQ(depotMaterials, (std::set<ItemDefinitionId>{
        ItemDefinitionId{"item.loot.scrap_parts"}, ItemDefinitionId{"item.loot.copper_wire_spool"}}));
}

namespace
{
ContentRegistry contentBeforeHospitalFracture()
{
    auto document = contentBeforeHospitalHybridOutdoorJson();
    document["content_version"] = kRaidLostWeaponPursuitContentVersion;
    return ContentRegistry::fromJson(document.dump());
}
}

TEST(RaidLifecycleTest, HospitalFractureChangesOnlyTheEmergencyEncounterAndLoot)
{
    const auto current = contentBeforeHospitalHybridOutdoor();
    const auto previous = contentBeforeHospitalFracture();
    const auto &interior = current.map(kHospitalFloorplanMapId).interiors.front();
    const auto emergency = std::find_if(interior.lootSlots.begin(), interior.lootSlots.end(),
        [&](const auto &slot) { return isHospitalFractureLootSlot(kHospitalFloorplanMapId, interior.id, slot.id); });
    ASSERT_NE(emergency, interior.lootSlots.end());

    for (const auto seed : {1U, 42U, 9917U, 47091U})
    {
        SCOPED_TRACE(seed);
        auto legacy = makeNewAlphaProfile("hospital-fracture-compare", previous);
        auto active = makeNewAlphaProfile("hospital-fracture-compare", current);
        const DeployCommand deploy{"hospital-fracture-raid", "hospital-fracture-return", seed, kHospitalFloorplanMapId};
        const auto before = executeDeploy(legacy, previous, deploy, {legacy.revision, "hospital-fracture-deploy"});
        const auto after = executeDeploy(active, current, deploy, {active.revision, "hospital-fracture-deploy"});
        ASSERT_TRUE(before.succeeded) << before.message;
        ASSERT_TRUE(after.succeeded) << after.message;
        const auto &oldRaid = *legacy.pendingRaid;
        const auto &newRaid = *active.pendingRaid;
        ASSERT_EQ(oldRaid.spatialLayout.layoutVersion, kHospitalLegacyOutdoorLayoutVersion);
        ASSERT_EQ(newRaid.spatialLayout.layoutVersion, kHospitalLegacyOutdoorLayoutVersion);
        EXPECT_EQ(newRaid.spatialLayout, oldRaid.spatialLayout);
        EXPECT_EQ(newRaid.interiors, oldRaid.interiors);
        EXPECT_EQ(newRaid.rescue, oldRaid.rescue);
        ASSERT_EQ(newRaid.enemies.size(), oldRaid.enemies.size());
        ASSERT_EQ(newRaid.loot.size(), oldRaid.loot.size());

        std::size_t replacedEnemies{};
        for (std::size_t i = 0; i < oldRaid.enemies.size(); ++i)
        {
            auto expected = oldRaid.enemies[i];
            if (expected.spaceId == kHospitalFloorplanSpaceId &&
                expected.position.x == kHospitalLowLungeSpawnPosition.x &&
                expected.position.y == kHospitalLowLungeSpawnPosition.y)
            {
                ++replacedEnemies;
                EXPECT_FALSE(expected.variant);
                expected.variant = lowLungeEnemyVariantSnapshot();
            }
            EXPECT_EQ(newRaid.enemies[i], expected);
        }
        EXPECT_EQ(replacedEnemies, 1U);

        std::size_t replacedDrops{};
        for (std::size_t i = 0; i < oldRaid.loot.size(); ++i)
        {
            auto expected = oldRaid.loot[i];
            if (expected.spaceId == interior.id && expected.position.x == emergency->position.x &&
                expected.position.y == emergency->position.y)
            {
                ++replacedDrops;
                expected.definitionId = kRaidFieldSplintId;
                expected.quantity = 1U;
            }
            EXPECT_EQ(newRaid.loot[i], expected);
        }
        EXPECT_EQ(replacedDrops, 1U);
        EXPECT_TRUE(validateProfileState(legacy, current).valid);
        EXPECT_TRUE(validateProfileState(active, current).valid);
    }
}

TEST(RaidLifecycleTest, HospitalMedicalReserveAddsOnlyRescueAndFixedPharmacyStock)
{
    const auto current = contentBeforeHospitalFracture();
    const auto previous = ContentRegistry::fromJson(contentBeforeHospitalMedicalReserveJson().dump());
    const auto &interior = current.map(kHospitalFloorplanMapId).interiors.front();
    const auto pharmacy = std::find_if(interior.lootSlots.begin(), interior.lootSlots.end(),
        [&](const auto &slot) {
            return isHospitalPharmacyLootSlot(kHospitalFloorplanMapId, interior.id, slot.id);
        });
    ASSERT_NE(pharmacy, interior.lootSlots.end());
    for (const auto seed : {9U, 42U, 9917U, 47091U})
    {
        SCOPED_TRACE(seed);
        auto legacy = makeNewAlphaProfile("hospital-medical-compare", previous);
        auto active = makeNewAlphaProfile("hospital-medical-compare", current);
        const DeployCommand deploy{"hospital-medical-compare", "hospital-medical-return", seed, kHospitalFloorplanMapId};
        const auto oldDeploy = executeDeploy(legacy, previous, deploy, {legacy.revision, "hospital-medical-deploy"});
        const auto newDeploy = executeDeploy(active, current, deploy, {active.revision, "hospital-medical-deploy"});
        ASSERT_TRUE(oldDeploy.succeeded) << oldDeploy.message;
        ASSERT_TRUE(newDeploy.succeeded) << newDeploy.message;
        const auto &oldRaid = *legacy.pendingRaid;
        const auto &newRaid = *active.pendingRaid;
        ASSERT_FALSE(oldRaid.rescue);
        ASSERT_TRUE(newRaid.rescue);
        EXPECT_FALSE(oldRaid.hospitalMedicalReserveEnabled);
        EXPECT_TRUE(newRaid.hospitalMedicalReserveEnabled);
        auto layout = newRaid.spatialLayout;
        ASSERT_EQ(layout.anchorPlacements.back().id, kRaidAnchorRescue);
        layout.anchorPlacements.pop_back();
        layout.layoutHash = raidMapLayoutHash(layout);
        EXPECT_EQ(layout, oldRaid.spatialLayout);
        EXPECT_EQ(newRaid.enemies, oldRaid.enemies);
        EXPECT_EQ(newRaid.interiors, oldRaid.interiors);
        ASSERT_EQ(newRaid.loot.size(), oldRaid.loot.size());
        std::size_t pharmacySlots{};
        for (std::size_t index{}; index < oldRaid.loot.size(); ++index)
        {
            auto expected = oldRaid.loot[index];
            if (expected.spaceId == interior.id &&
                expected.position.x == pharmacy->position.x && expected.position.y == pharmacy->position.y)
            {
                ++pharmacySlots;
                expected.definitionId = kHospitalFirstAidStockId;
                expected.quantity = 1U;
            }
            EXPECT_EQ(newRaid.loot[index], expected);
        }
        EXPECT_EQ(pharmacySlots, 1U);
        EXPECT_TRUE(validateProfileState(legacy, current).valid);
    }
}

TEST(RaidLifecycleTest, HospitalRescueUsesReachableCampusWhenParkingUnavailable)
{
    const auto &content = publishedContentRegistry();
    auto profile = makeNewAlphaProfile("hospital-rescue-fallback", content);
    const auto receipt = executeDeploy(profile, content,
        {"hospital-rescue-fallback", "hospital-rescue-return", 42U, kHospitalFloorplanMapId},
        {profile.revision, "hospital-rescue-deploy"});
    ASSERT_TRUE(receipt.succeeded) << receipt.message;
    const auto &raid = *profile.pendingRaid;
    ASSERT_TRUE(raid.rescue);
    auto layout = raid.spatialLayout;
    ASSERT_EQ(layout.anchorPlacements.back().id, kRaidAnchorRescue);
    layout.anchorPlacements.pop_back();
    const auto parking = std::find_if(layout.districts.begin(), layout.districts.end(),
        [](const RaidDistrictSnapshot &district) {
            return isHospitalRescueDistrictInstance(district.definitionId, kHospitalRescueParkingDistrict);
        });
    ASSERT_NE(parking, layout.districts.end());
    parking->cells.clear();
    const auto &map = content.map(kHospitalFloorplanMapId);
    const auto anchor = selectHospitalRescueAnchor(map, layout, raid.rescue->transferPoint.size);
    ASSERT_TRUE(anchor);
    const auto campus = std::find_if(layout.districts.begin(), layout.districts.end(),
        [](const RaidDistrictSnapshot &district) {
            return isHospitalRescueDistrictInstance(district.definitionId, kHospitalRescueCampusDistrict);
        });
    ASSERT_NE(campus, layout.districts.end());
    EXPECT_EQ(anchor->districtInstanceId, campus->instanceId);
    layout.anchorPlacements.push_back(*anchor);
    EXPECT_TRUE(raidMapLayoutConnectsAnchors(map, layout, {}));
}

TEST(RaidLifecycleTest, HospitalNightVisionChangesOnlyTheFrozenServiceSlotByDayOrNight)
{
    const auto current = contentBeforeHospitalFloorplanRoutes();
    const auto previous = contentBeforeHospitalNightOperations();
    const MapDefinitionId hospital{"map.raid.hospital_district"};
    const auto &interior = current.map(hospital).interiors.front();
    const auto service = std::find_if(interior.lootSlots.begin(), interior.lootSlots.end(),
        [](const auto &slot) { return slot.id == "hospital_service"; });
    ASSERT_NE(service, interior.lootSlots.end());
    for (const auto departure : {8U, 19U})
    {
        SCOPED_TRACE(departure);
        auto oldProfile = makeNewAlphaProfile("hospital-loot", previous);
        auto newProfile = makeNewAlphaProfile("hospital-loot", current);
        oldProfile.worldClock.elapsedWorldMinutes = newProfile.worldClock.elapsedWorldMinutes = departure * 60U;
        const DeployCommand deploy{"hospital-compare", "hospital-compare-end", 9917U, hospital};
        const auto oldResult = executeDeploy(oldProfile, previous, deploy, {oldProfile.revision, "old-hospital"});
        const auto newResult = executeDeploy(newProfile, current, deploy, {newProfile.revision, "new-hospital"});
        ASSERT_TRUE(oldResult.succeeded) << oldResult.message;
        ASSERT_TRUE(newResult.succeeded) << newResult.message;
        ASSERT_TRUE(oldProfile.pendingRaid);
        ASSERT_TRUE(newProfile.pendingRaid);
        const auto &oldRaid = *oldProfile.pendingRaid;
        auto &newRaid = *newProfile.pendingRaid;
        EXPECT_EQ(projectWorldClock(newProfile.worldClock).timeOfDay,
            departure == 8U ? WorldTimeOfDay::Day : WorldTimeOfDay::Night);
        EXPECT_FALSE(oldRaid.hospitalNightVisionLoot);
        EXPECT_TRUE(newRaid.hospitalNightVisionLoot);
        EXPECT_EQ(oldRaid.enemies, newRaid.enemies);
        EXPECT_EQ(oldRaid.spatialLayout.layoutHash, newRaid.spatialLayout.layoutHash);
        ASSERT_EQ(oldRaid.loot.size(), newRaid.loot.size());
        std::size_t replacements{};
        for (std::size_t i{}; i < oldRaid.loot.size(); ++i)
        {
            auto expected = oldRaid.loot[i];
            if (expected.spaceId == interior.id && expected.position.x == service->position.x &&
                expected.position.y == service->position.y)
            {
                ++replacements;
                expected.definitionId = kHospitalNightVisionId;
                expected.quantity = 1U;
            }
            EXPECT_EQ(expected, newRaid.loot[i]);
        }
        EXPECT_EQ(replacements, 1U);
        EXPECT_TRUE(validateProfileState(newProfile, current).valid);
        EXPECT_TRUE(validateProfileState(oldProfile, current).valid);
        newRaid.hospitalNightVisionLoot = false;
        EXPECT_FALSE(validateProfileState(newProfile, current).valid);
    }
}

TEST(RaidLifecycleTest, HospitalFloorplanChangesOnlyTheFrozenReceptionSlot)
{
    const auto current = ContentRegistry::fromJson(contentBeforeHospitalMedicalReserveJson().dump());
    const auto previous = contentBeforeHospitalFloorplanRoutes();
    const auto &interior = current.map(kHospitalFloorplanMapId).interiors.front();
    const auto reception = std::find_if(interior.lootSlots.begin(), interior.lootSlots.end(),
        [&](const auto &slot) {
            return isHospitalFloorplanLootSlot(kHospitalFloorplanMapId, interior.id, slot.id);
        });
    ASSERT_NE(reception, interior.lootSlots.end());
    EXPECT_EQ(reception->position.x, 880.0F);
    EXPECT_EQ(reception->position.y, 1200.0F);

    for (const auto seed : {9U, 9917U, 47091U})
    {
        SCOPED_TRACE(seed);
        auto oldProfile = makeNewAlphaProfile("hospital-floorplan-loot", previous);
        auto newProfile = makeNewAlphaProfile("hospital-floorplan-loot", current);
        const DeployCommand deploy{"floorplan-raid", "floorplan-settlement", seed, kHospitalFloorplanMapId};
        const auto oldResult = executeDeploy(oldProfile, previous, deploy,
            {oldProfile.revision, "old-floorplan-deploy"});
        const auto newResult = executeDeploy(newProfile, current, deploy,
            {newProfile.revision, "new-floorplan-deploy"});
        ASSERT_TRUE(oldResult.succeeded) << oldResult.message;
        ASSERT_TRUE(newResult.succeeded) << newResult.message;
        ASSERT_TRUE(oldProfile.pendingRaid);
        ASSERT_TRUE(newProfile.pendingRaid);
        const auto &oldRaid = *oldProfile.pendingRaid;
        const auto &newRaid = *newProfile.pendingRaid;
        EXPECT_TRUE(oldRaid.backpackRecoveryEnabled);
        EXPECT_TRUE(newRaid.backpackRecoveryEnabled);
        EXPECT_TRUE(oldRaid.hospitalNightVisionLoot);
        EXPECT_TRUE(newRaid.hospitalNightVisionLoot);
        EXPECT_EQ(oldRaid.enemies, newRaid.enemies);
        EXPECT_EQ(oldRaid.spatialLayout.layoutHash, newRaid.spatialLayout.layoutHash);
        ASSERT_EQ(oldRaid.loot.size(), newRaid.loot.size());
        std::size_t replacements{};
        for (std::size_t i{}; i < oldRaid.loot.size(); ++i)
        {
            auto expected = oldRaid.loot[i];
            if (expected.spaceId == interior.id && expected.position.x == reception->position.x &&
                expected.position.y == reception->position.y)
            {
                EXPECT_NE(expected.definitionId, kHospitalFloorplanItemId);
                expected.definitionId = kHospitalFloorplanItemId;
                expected.quantity = 1U;
                ++replacements;
            }
            EXPECT_EQ(expected, newRaid.loot[i]);
        }
        EXPECT_EQ(replacements, 1U);
        EXPECT_TRUE(validateProfileState(oldProfile, current).valid);
        EXPECT_TRUE(validateProfileState(newProfile, current).valid);
    }
}

namespace
{
AssetInstanceId firstAsset(
    const ProfileState &profile,
    const ItemDefinitionId &definitionId)
{
    const auto found = std::find_if(
        profile.assets.records().begin(),
        profile.assets.records().end(),
        [&definitionId](const auto &entry)
        {
            return entry.second.definitionId == definitionId;
        });
    return found == profile.assets.records().end() ? 0 : found->first;
}

DeployReceipt deploy(
    ProfileState &profile,
    std::uint64_t seed = 9917,
    MapDefinitionId mapDefinitionId = MapDefinitionId{"map.v0.test"});

TEST(RaidLifecycleTest, SiegeWarningBlocksDeployWithoutMutation)
{
    ProfileState profile = makeNewAlphaProfile(
        "siege-blocks-deploy", publishedContentRegistry());
    profile.baseSiege.raidThreatUnits = kBaseSiegeThreatThreshold;
    profile.baseSiege.warningActive = true;
    profile.baseSiege.warningRemainingSeconds = kBaseSiegeWarningSeconds;
    const std::uint64_t before = profileStateFingerprint(profile);

    const DeployReceipt receipt = deploy(profile, 44001U);

    EXPECT_FALSE(receipt.succeeded);
    EXPECT_EQ(profileStateFingerprint(profile), before);
}

TEST(RaidLifecycleTest, DeployReportsMonotonicRealLoadingStages)
{
    ProfileState profile = makeNewAlphaProfile(
        "deployment-progress", publishedContentRegistry());
    std::vector<RaidDeploymentProgress> observed;
    const DeployReceipt receipt = executeDeploy(
        profile,
        publishedContentRegistry(),
        DeployCommand{
            "progress-raid",
            "progress-settlement",
            7712100U,
            MapDefinitionId{"map.raid.frontier_exchange"}},
        CommandContext{profile.revision, "deploy:progress"},
        [&](const RaidDeploymentProgress &progress)
        { observed.push_back(progress); });

    ASSERT_TRUE(receipt.succeeded) << receipt.message;
    ASSERT_GE(observed.size(), 4U);
    EXPECT_EQ(
        observed.front().stage,
        RaidDeploymentProgressStage::PreparingSnapshot);
    EXPECT_EQ(
        observed.back().stage,
        RaidDeploymentProgressStage::ValidatingSnapshot);
    for (std::size_t index = 1U; index < observed.size(); ++index)
        EXPECT_GT(observed[index].completion, observed[index - 1U].completion);
}

TEST(RaidLifecycleTest, QueuedSiegeDuringSafetyStillAllowsDeploy)
{
    ProfileState profile = makeNewAlphaProfile(
        "siege-safety-allows-deploy", publishedContentRegistry());
    profile.baseSiege.raidThreatUnits = kBaseSiegeThreatThreshold;
    ASSERT_TRUE(projectBaseThreat(profile).siegeQueued);

    const DeployReceipt receipt = deploy(profile, 44004U);

    EXPECT_TRUE(receipt.succeeded) << receipt.message;
    EXPECT_TRUE(profile.pendingRaid.has_value());
}

TEST(RaidLifecycleTest, SettlementAddsThreatOnceAndRollbackRestoresEntryState)
{
    ProfileState settled = makeNewAlphaProfile(
        "siege-settlement", publishedContentRegistry());
    ASSERT_TRUE(deploy(settled, 44002U).succeeded);
    const std::string settlementId = settled.pendingRaid->settlementId;
    ASSERT_TRUE(settlePendingRaid(
        settled,
        publishedContentRegistry(),
        settlementId,
        RaidResultOutcome::Extracted).succeeded);
    EXPECT_EQ(
        settled.baseSiege.raidThreatUnits,
        kBaseSiegeRaidThreatUnits);
    const std::uint64_t committed = profileStateFingerprint(settled);
    const RaidSettlementReceipt replay = settlePendingRaid(
        settled,
        publishedContentRegistry(),
        settlementId,
        RaidResultOutcome::Extracted);
    EXPECT_TRUE(replay.succeeded);
    EXPECT_TRUE(replay.alreadyCommitted);
    EXPECT_EQ(profileStateFingerprint(settled), committed);

    ProfileState rolledBack = makeNewAlphaProfile(
        "siege-rollback", publishedContentRegistry());
    rolledBack.baseSiege.raidThreatUnits = 37U;
    ASSERT_TRUE(deploy(rolledBack, 44003U).succeeded);
    rolledBack.baseSiege.raidThreatUnits = 99U;
    rolledBack.baseSiege.populationThreatUnits = 40U;
    ASSERT_TRUE(rollbackPendingRaidToBase(
        rolledBack, publishedContentRegistry()).succeeded);
    EXPECT_EQ(rolledBack.baseSiege.raidThreatUnits, 37U);
    EXPECT_EQ(rolledBack.baseSiege.populationThreatUnits, 0U);
}

TEST(RaidLifecycleTest,
     BasePerimeterSweepKeepsNormalExtractionOpenAndRequiresObjective)
{
    const ContentRegistry &content = publishedContentRegistry();
    const RegionalBaseSiteDefinitionId siteId{
        "regional_base_site.greyline_yard"};
    ProfileState profile = makeNewAlphaProfile(
        "perimeter-early-extraction", content);
    profile.baseSiege.raidThreatUnits = 40U;

    const DeployReceipt deployed = executeDeploy(
        profile,
        content,
        DeployCommand{
            "perimeter-early-raid",
            "perimeter-early-settlement",
            44010U,
            MapDefinitionId{"map.v0.test"},
            {},
            std::nullopt,
            std::nullopt,
            std::nullopt,
            siteId},
        CommandContext{profile.revision, "deploy:perimeter-early"});
    ASSERT_TRUE(deployed.succeeded) << deployed.message;
    ASSERT_TRUE(profile.pendingRaid->basePerimeterSweep.has_value());
    EXPECT_TRUE(profile.pendingRaid->volatileBarrels.empty());
    EXPECT_FALSE(profile.pendingRaid->basePerimeterSweep->objectiveSecured);

    const RaidSettlementReceipt settled = settlePendingRaid(
        profile,
        content,
        "perimeter-early-settlement",
        RaidResultOutcome::Extracted);

    ASSERT_TRUE(settled.succeeded) << settled.message;
    EXPECT_EQ(totalBaseThreat(profile.baseSiege), 60U);
    ASSERT_TRUE(profile.lastRaidResult.has_value());
    EXPECT_EQ(profile.lastRaidResult->baseThreatReducedUnits, 0U);
}

TEST(RaidLifecycleTest,
     SecuredBasePerimeterSweepReducesThreatOnceAtExtraction)
{
    const ContentRegistry &content = publishedContentRegistry();
    const RegionalBaseSiteDefinitionId siteId{
        "regional_base_site.greyline_yard"};
    ProfileState profile = makeNewAlphaProfile(
        "perimeter-success", content);
    profile.baseSiege.raidThreatUnits = 70U;
    ASSERT_TRUE(executeDeploy(
        profile,
        content,
        DeployCommand{
            "perimeter-success-raid",
            "perimeter-success-settlement",
            44011U,
            MapDefinitionId{"map.v0.test"},
            {},
            std::nullopt,
            std::nullopt,
            std::nullopt,
            siteId},
        CommandContext{profile.revision, "deploy:perimeter-success"})
                    .succeeded);
    profile.pendingRaid->basePerimeterSweep->objectiveSecured = true;

    const RaidSettlementReceipt settled = settlePendingRaid(
        profile,
        content,
        "perimeter-success-settlement",
        RaidResultOutcome::Extracted);

    ASSERT_TRUE(settled.succeeded) << settled.message;
    EXPECT_EQ(totalBaseThreat(profile.baseSiege), 50U);
    ASSERT_TRUE(profile.lastRaidResult.has_value());
    EXPECT_EQ(profile.lastRaidResult->baseThreatReducedUnits, 40U);
    const std::uint64_t committed = profileStateFingerprint(profile);
    const RaidSettlementReceipt replay = settlePendingRaid(
        profile,
        content,
        "perimeter-success-settlement",
        RaidResultOutcome::Extracted);
    EXPECT_TRUE(replay.succeeded);
    EXPECT_TRUE(replay.alreadyCommitted);
    EXPECT_EQ(profileStateFingerprint(profile), committed);
}

TEST(RaidLifecycleTest,
     AshworksPerimeterSweepUsesFrozenFrontierLayoutAndSettlesOnce)
{
    const ContentRegistry &content = publishedContentRegistry();
    const RegionalBaseSiteDefinitionId siteId{
        "regional_base_site.ashworks_logistics_yard"};
    const RegionalOutpostDefinitionId outpostId{
        "regional_outpost.ashworks_logistics_yard"};
    const BaseFacilityDefinitionId kitchenWater{
        "base_facility.kitchen_water"};
    ProfileState profile = makeNewAlphaProfile(
        "ashworks-frontier-perimeter", content);
    profile.regionalOperations.baseSites.at(siteId).unlocked = true;
    RegionalOutpostState &outpost =
        profile.regionalOperations.outposts.at(outpostId);
    outpost.unlocked = true;
    outpost.established = true;
    profile.baseConstruction.kitchenWaterLevel = 1U;
    profile.baseConstruction.facilities[kitchenWater] =
        BaseConstructionState::FacilityPlacement::Installed;
    initializeBaseFacilityLayouts(profile, content);
    const BaseMigrationReceipt migrated = executeBaseMigration(
        profile,
        content,
        BaseMigrationCommand{siteId},
        CommandContext{profile.revision, "migrate:ashworks-perimeter"});
    ASSERT_TRUE(migrated.succeeded) << migrated.message;
    profile.baseSiege.raidThreatUnits = 70U;

    const DeployReceipt deployed = executeDeploy(
        profile,
        content,
        DeployCommand{
            "ashworks-frontier-perimeter-raid",
            "ashworks-frontier-perimeter-settlement",
            44014U,
            MapDefinitionId{"map.raid.frontier_exchange"},
            {},
            std::nullopt,
            std::nullopt,
            std::nullopt,
            siteId},
        CommandContext{profile.revision,
                       "deploy:ashworks-frontier-perimeter"});
    ASSERT_TRUE(deployed.succeeded) << deployed.message;
    ASSERT_TRUE(profile.pendingRaid.has_value());
    ASSERT_TRUE(profile.pendingRaid->basePerimeterSweep.has_value());
    EXPECT_EQ(profile.pendingRaid->mapDefinitionId,
              MapDefinitionId{"map.raid.frontier_exchange"});
    EXPECT_EQ(profile.pendingRaid->spatialLayout.layoutVersion, 4U);
    EXPECT_FALSE(profile.pendingRaid->spatialLayout.anchorPlacements.empty());
    EXPECT_TRUE(validateProfileState(profile, content).valid);

    profile.pendingRaid->basePerimeterSweep->objectiveSecured = true;
    const RaidSettlementReceipt settled = settlePendingRaid(
        profile,
        content,
        "ashworks-frontier-perimeter-settlement",
        RaidResultOutcome::Extracted);
    ASSERT_TRUE(settled.succeeded) << settled.message;
    ASSERT_TRUE(profile.lastRaidResult.has_value());
    EXPECT_EQ(profile.lastRaidResult->baseThreatReducedUnits, 40U);
    EXPECT_EQ(totalBaseThreat(profile.baseSiege), 50U);
    const std::uint64_t committed = profileStateFingerprint(profile);
    const RaidSettlementReceipt replay = settlePendingRaid(
        profile,
        content,
        "ashworks-frontier-perimeter-settlement",
        RaidResultOutcome::Extracted);
    EXPECT_TRUE(replay.succeeded);
    EXPECT_TRUE(replay.alreadyCommitted);
    EXPECT_EQ(profileStateFingerprint(profile), committed);
}

TEST(RaidLifecycleTest,
     FailedOrAbnormalBasePerimeterSweepDoesNotReduceThreat)
{
    const ContentRegistry &content = publishedContentRegistry();
    const RegionalBaseSiteDefinitionId siteId{
        "regional_base_site.greyline_yard"};
    ProfileState failed = makeNewAlphaProfile("perimeter-failed", content);
    failed.baseSiege.raidThreatUnits = 70U;
    ASSERT_TRUE(executeDeploy(
        failed,
        content,
        DeployCommand{
            "perimeter-failed-raid", "perimeter-failed-settlement",
            44012U, MapDefinitionId{"map.v0.test"}, {},
            std::nullopt, std::nullopt, std::nullopt, siteId},
        CommandContext{failed.revision, "deploy:perimeter-failed"})
                    .succeeded);
    failed.pendingRaid->basePerimeterSweep->objectiveSecured = true;
    ASSERT_TRUE(settlePendingRaid(
        failed,
        content,
        "perimeter-failed-settlement",
        RaidResultOutcome::PlayerDead).succeeded);
    EXPECT_EQ(totalBaseThreat(failed.baseSiege), 90U);
    EXPECT_EQ(failed.lastRaidResult->baseThreatReducedUnits, 0U);

    ProfileState rollback = makeNewAlphaProfile(
        "perimeter-rollback", content);
    rollback.baseSiege.raidThreatUnits = 70U;
    ASSERT_TRUE(executeDeploy(
        rollback,
        content,
        DeployCommand{
            "perimeter-rollback-raid", "perimeter-rollback-settlement",
            44013U, MapDefinitionId{"map.v0.test"}, {},
            std::nullopt, std::nullopt, std::nullopt, siteId},
        CommandContext{rollback.revision, "deploy:perimeter-rollback"})
                    .succeeded);
    rollback.pendingRaid->basePerimeterSweep->objectiveSecured = true;
    ASSERT_TRUE(rollbackPendingRaidToBase(rollback, content).succeeded);
    EXPECT_EQ(totalBaseThreat(rollback.baseSiege), 70U);
    EXPECT_FALSE(rollback.lastRaidResult.has_value());
}

void equipAlphaLoadout(ProfileState &profile)
{
    for (const auto &[definitionId, slot, transaction] :
         std::vector<std::tuple<ItemDefinitionId, EquipmentSlotKind, std::string>>{
             {alpha_content::rifle, EquipmentSlotKind::PrimaryWeapon, "equip-rifle"},
             {alpha_content::pistol, EquipmentSlotKind::Sidearm, "equip-pistol"},
             {alpha_content::helmet, EquipmentSlotKind::Helmet, "equip-helmet"},
             {alpha_content::bodyArmor, EquipmentSlotKind::BodyArmor, "equip-body-armor"},
             {alpha_content::chestRig, EquipmentSlotKind::ChestRig, "equip-chest"},
             {alpha_content::backpack, EquipmentSlotKind::Backpack, "equip-backpack"}})
    {
        const InventoryReceipt receipt = executeInventory(
            profile,
            publishedContentRegistry(),
            InventoryEquipCommand{firstAsset(profile, definitionId), slot},
            CommandContext{profile.revision, transaction});
        ASSERT_TRUE(receipt.succeeded) << receipt.message;
    }
}

DeployReceipt deploy(
    ProfileState &profile,
    std::uint64_t seed,
    MapDefinitionId mapDefinitionId)
{
    return executeDeploy(
        profile,
        publishedContentRegistry(),
        DeployCommand{
            "raid-alpha-test",
            "settlement-alpha-test",
            seed,
            std::move(mapDefinitionId)},
        CommandContext{profile.revision, "deploy-alpha-test"});
}

TEST(RaidLifecycleTest, TravelPreviewUsesMapTimeWithoutMutatingProfile)
{
    const ProfileState profile = makeNewAlphaProfile(
        "travel-preview", publishedContentRegistry());
    const std::uint64_t fingerprint = profileStateFingerprint(profile);
    const MapDefinition &map = publishedContentRegistry().map(
        MapDefinitionId{"map.raid.industrial"});

    const RaidTravelPreview preview = queryRaidTravel(
        profile, publishedContentRegistry(), map);

    EXPECT_EQ(preview.outboundMinutes, 150U);
    EXPECT_EQ(preview.returnMinutes, 150U);
    EXPECT_EQ(preview.failureRegroupMinutes, 300U);
    EXPECT_EQ(preview.departure.hour, 8U);
    EXPECT_EQ(preview.arrival.hour, 10U);
    EXPECT_EQ(preview.arrival.minute, 30U);
    EXPECT_EQ(preview.extractedReturn.hour, 13U);
    EXPECT_EQ(preview.failureReturn.hour, 15U);
    EXPECT_EQ(preview.failureReturn.minute, 30U);
    EXPECT_EQ(profileStateFingerprint(profile), fingerprint);
}

TEST(RaidLifecycleTest, NightRendezvousUsesActualArrivalAndOptionalShortcut)
{
    using Availability = RaidNightRendezvousAvailability;
    const auto &content = publishedContentRegistry();
    const auto &map = content.map(kRaidNightRendezvousMapId);
    auto profile = makeNewAlphaProfile("night-rendezvous-travel", content);
    profile.worldClock.elapsedWorldMinutes = 2U * kWorldMinutesPerDay + 20U * kWorldMinutesPerHour;
    auto travel = queryRaidTravel(profile, content, map);
    EXPECT_EQ(queryRaidNightRendezvous(profile, map, travel).availability, Availability::Locked);
    profile.nightRendezvousUnlocked = true;
    ASSERT_EQ(travel.outboundMinutes, 150U);
    EXPECT_EQ(travel.arrival.hour, 22U);
    EXPECT_EQ(travel.arrival.minute, 30U);
    auto forecast = queryRaidNightRendezvous(profile, map, travel);
    EXPECT_EQ(forecast.availability, Availability::Missed);
    EXPECT_EQ(forecast.nextOpeningDay, 7U);

    const RegionalOutpostDefinitionId relay{"regional_outpost.old_service_relay"};
    ASSERT_TRUE(executeEstablishRegionalOutpost(profile, content, {relay},
        {profile.revision, "night-rendezvous-relay"}).succeeded);
    const auto staffed = executeRegionalOutpostStaffing(profile, content, {relay, true},
        {profile.revision, "night-rendezvous-relay-staff"});
    ASSERT_TRUE(staffed.succeeded) << staffed.message;
    ASSERT_EQ(staffed.assignedStaff, 2U);
    travel = queryRaidTravel(profile, content, map);
    EXPECT_EQ(travel.outboundMinutes, 95U);
    EXPECT_EQ(travel.arrival.hour, 21U);
    EXPECT_EQ(travel.arrival.minute, 35U);
    forecast = queryRaidNightRendezvous(profile, map, travel);
    EXPECT_EQ(forecast.availability, Availability::Available);
    EXPECT_EQ(forecast.nextOpeningDay, 3U);

    const MapDefinition &hospital = content.map(kHospitalFloorplanMapId);
    EXPECT_EQ(queryRaidNightRendezvous(profile, hospital,
        queryRaidTravel(profile, content, hospital)).availability, Availability::NotApplicable);
}

TEST(RaidLifecycleTest, NightRendezvousChecksBothOpeningBoundariesAndRepeatsEveryFourDays)
{
    const auto opens = [](std::uint64_t day, std::uint32_t hour, std::uint32_t minute)
    {
        const WorldClockState clock{(day - 1U) * kWorldMinutesPerDay +
                                    hour * kWorldMinutesPerHour + minute};
        return raidNightRendezvousWindowOpen(projectWorldClock(clock));
    };
    EXPECT_FALSE(opens(2U, 20U, 0U));
    EXPECT_FALSE(opens(3U, 17U, 59U));
    EXPECT_TRUE(opens(3U, 18U, 0U));
    EXPECT_TRUE(opens(3U, 21U, 59U));
    EXPECT_FALSE(opens(3U, 22U, 0U));
    EXPECT_FALSE(opens(4U, 20U, 0U));
    EXPECT_TRUE(opens(7U, 20U, 0U));
}

TEST(RaidLifecycleTest, NightRendezvousFreezesASeparateRescueWithoutChangingAnyDraw)
{
    const auto &content = publishedContentRegistry();
    const auto &map = content.map(kRaidNightRendezvousMapId);
    std::set<std::string> pairs;
    for (std::uint64_t seed = 1U; seed <= 128U; ++seed)
    {
        SCOPED_TRACE(seed);
        auto ineligible = makeNewAlphaProfile("night-rendezvous-seeds", content);
        ineligible.worldClock.elapsedWorldMinutes = 2U * kWorldMinutesPerDay + 16U * kWorldMinutesPerHour;
        auto eligible = ineligible;
        eligible.nightRendezvousUnlocked = true;
        const DeployCommand command{"night-rendezvous-raid", "night-rendezvous-settle",
            seed, kRaidNightRendezvousMapId};
        const auto excluded = executeDeploy(ineligible, content, command,
            {ineligible.revision, "night-rendezvous-deploy"});
        const auto included = executeDeploy(eligible, content, command,
            {eligible.revision, "night-rendezvous-deploy"});
        ASSERT_TRUE(excluded.succeeded) << excluded.message;
        ASSERT_TRUE(included.succeeded) << included.message;
        const auto &oldRaid = *ineligible.pendingRaid;
        const auto &raid = *eligible.pendingRaid;
        ASSERT_TRUE(raid.nightRendezvous);
        EXPECT_FALSE(oldRaid.nightRendezvous);
        ASSERT_TRUE(raid.rescue);
        EXPECT_EQ(raid.rescue, oldRaid.rescue);
        EXPECT_EQ(raid.rescue->injuredResidentCount, 1U);
        EXPECT_EQ(raid.nightRendezvous->definitionId, kRaidNightRendezvousRescueId);
        EXPECT_EQ(raid.nightRendezvous->injuredResidentCount, 0U);
        EXPECT_EQ(raid.nightRendezvous->profession, BaseResidentProfession::Engineering);
        EXPECT_TRUE(raidNightRendezvousPlacementValid(map, raid, raid.nightRendezvous->transferPoint));
        EXPECT_FALSE(raidNightRendezvousPlacementValid(map, raid, raid.rescue->transferPoint));
        EXPECT_EQ(raid.spatialLayout, oldRaid.spatialLayout);
        EXPECT_EQ(raid.enemies, oldRaid.enemies);
        EXPECT_EQ(raid.loot, oldRaid.loot);
        EXPECT_EQ(raid.spawnExtractionPairId, oldRaid.spawnExtractionPairId);
        pairs.insert(raid.spawnExtractionPairId);
    }
    EXPECT_EQ(pairs.size(), 3U);
}

TEST(RaidLifecycleTest, NightRendezvousUnlockRequiresSuccessfulOrdinarySettlement)
{
    const auto &content = publishedContentRegistry();
    auto profile = makeNewAlphaProfile("night-rendezvous-unlock", content);
    const DeployCommand first{"first-raid", "first-settle", 1U, kRaidNightRendezvousMapId};
    ASSERT_TRUE(executeDeploy(profile, content, first, {profile.revision, "deploy-first"}).succeeded);
    ASSERT_TRUE(settlePendingRaid(profile, content, "first-settle", RaidResultOutcome::ActiveQuit).succeeded);
    EXPECT_FALSE(profile.nightRendezvousUnlocked);

    const DeployCommand second{"second-raid", "second-settle", 2U, kRaidNightRendezvousMapId};
    ASSERT_TRUE(executeDeploy(profile, content, second, {profile.revision, "deploy-second"}).succeeded);
    ASSERT_TRUE(settlePendingRaid(profile, content, "second-settle", RaidResultOutcome::Extracted).succeeded);
    EXPECT_TRUE(profile.nightRendezvousUnlocked);
}

TEST(RaidLifecycleTest, DeployFreezesAndAppliesOutboundTravel)
{
    ProfileState profile = makeNewAlphaProfile(
        "travel-deploy", publishedContentRegistry());
    const WorldClockState startingClock = profile.worldClock;
    const BaseResourceState startingResources = profile.baseResources;
    const BasePriorityState startingPriority = profile.basePriority;
    const BaseMoraleState startingMorale = profile.baseMorale;
    const BaseCommunityEventState startingEvent =
        profile.baseCommunityEvent;

    ASSERT_TRUE(deploy(
        profile, 77230, MapDefinitionId{"map.raid.riverside"}).succeeded);
    ASSERT_TRUE(profile.pendingRaid.has_value());
    EXPECT_EQ(
        profile.pendingRaid->rulesVersion,
        "procedural-playable-outdoor-layout-21");
    ASSERT_TRUE(profile.pendingRaid->rescue.has_value());
    EXPECT_EQ(
        profile.pendingRaid->rescue->definitionId,
        RescueDefinitionId{"rescue.ordinary.riverside_checkpoint"});
    EXPECT_FALSE(profile.pendingRaid->rescue->secured);
    EXPECT_EQ(profile.pendingRaid->travel.outboundMinutes, 90U);
    EXPECT_EQ(profile.pendingRaid->travel.returnMinutes, 90U);
    EXPECT_EQ(profile.pendingRaid->travel.failureRegroupMinutes, 180U);
    ASSERT_EQ(profile.pendingRaid->travel.routeIds.size(), 1U);
    EXPECT_EQ(
        profile.pendingRaid->travel.routeIds.front(),
        RegionRouteDefinitionId{"region_route.riverside_direct"});
    EXPECT_EQ(
        profile.pendingRaid->travel.startingRegionalOperations,
        profile.regionalOperations);
    EXPECT_EQ(profile.pendingRaid->travel.startingWorldClock, startingClock);
    EXPECT_EQ(profile.pendingRaid->travel.startingBaseResources,
              startingResources);
    EXPECT_EQ(profile.pendingRaid->travel.startingBasePriority,
              startingPriority);
    EXPECT_EQ(profile.pendingRaid->travel.startingBaseMorale,
              startingMorale);
    EXPECT_EQ(profile.pendingRaid->travel.startingBaseCommunityEvent,
              startingEvent);
    EXPECT_EQ(profile.worldClock.elapsedWorldMinutes,
              startingClock.elapsedWorldMinutes + 90U);

    ASSERT_TRUE(rollbackPendingRaidToBase(
        profile, publishedContentRegistry()).succeeded);
    EXPECT_EQ(profile.worldClock, startingClock);
    EXPECT_EQ(profile.baseResources, startingResources);
    EXPECT_EQ(profile.basePriority, startingPriority);
    EXPECT_EQ(profile.baseMorale, startingMorale);
    EXPECT_EQ(profile.baseCommunityEvent, startingEvent);
}

TEST(RaidLifecycleTest,
     OnlineOutpostRouteIsFrozenAndStaffingCannotChangeDuringRaid)
{
    const ContentRegistry &content = publishedContentRegistry();
    ProfileState profile = makeNewAlphaProfile(
        "travel-online-outpost", content);
    const RegionalOutpostDefinitionId outpostId{
        "regional_outpost.old_service_relay"};
    ASSERT_TRUE(executeEstablishRegionalOutpost(
        profile,
        content,
        EstablishRegionalOutpostCommand{outpostId},
        CommandContext{profile.revision, "travel-establish-outpost"})
                    .succeeded);
    ASSERT_TRUE(executeRegionalOutpostStaffing(
        profile,
        content,
        RegionalOutpostStaffingCommand{outpostId, true},
        CommandContext{profile.revision, "travel-staff-outpost"})
                    .succeeded);
    const std::uint64_t startingMinute =
        profile.worldClock.elapsedWorldMinutes;

    ASSERT_TRUE(deploy(
        profile, 17001U,
        MapDefinitionId{"map.raid.industrial"}).succeeded);
    ASSERT_TRUE(profile.pendingRaid.has_value());
    EXPECT_EQ(profile.pendingRaid->travel.outboundMinutes, 95U);
    EXPECT_EQ(profile.pendingRaid->travel.returnMinutes, 95U);
    EXPECT_EQ(profile.pendingRaid->travel.failureRegroupMinutes, 190U);
    ASSERT_EQ(profile.pendingRaid->travel.routeIds.size(), 2U);
    const std::uint64_t pendingFingerprint =
        profileStateFingerprint(profile);

    const RegionalOutpostStaffingReceipt blocked =
        executeRegionalOutpostStaffing(
            profile,
            content,
            RegionalOutpostStaffingCommand{outpostId, false},
            CommandContext{profile.revision, "travel-clear-pending"});
    EXPECT_FALSE(blocked.succeeded);
    EXPECT_EQ(profileStateFingerprint(profile), pendingFingerprint);

    const RaidSettlementReceipt settled = settlePendingRaid(
        profile,
        content,
        "settlement-alpha-test",
        RaidResultOutcome::Extracted);
    ASSERT_TRUE(settled.succeeded) << settled.message;
    EXPECT_EQ(
        profile.worldClock.elapsedWorldMinutes,
        startingMinute + 190U);
}

TEST(RaidLifecycleTest,
     ThreeSettledShortcutRaidsDisruptOnlyAfterFrozenReturn)
{
    const ContentRegistry &content = publishedContentRegistry();
    ProfileState profile = makeNewAlphaProfile(
        "travel-outpost-disruption", content);
    const RegionalOutpostDefinitionId outpostId{
        "regional_outpost.old_service_relay"};
    ASSERT_TRUE(executeEstablishRegionalOutpost(
        profile,
        content,
        EstablishRegionalOutpostCommand{outpostId},
        CommandContext{profile.revision, "threat-establish"})
                    .succeeded);
    ASSERT_TRUE(executeRegionalOutpostStaffing(
        profile,
        content,
        RegionalOutpostStaffingCommand{outpostId, true},
        CommandContext{profile.revision, "threat-staff"})
                    .succeeded);

    for (std::uint32_t index{}; index < 3U; ++index)
    {
        const std::string raidId = "threat-raid-" +
            std::to_string(index);
        const std::string settlementId = "threat-settlement-" +
            std::to_string(index);
        const DeployReceipt deployed = executeDeploy(
            profile,
            content,
            DeployCommand{
                raidId,
                settlementId,
                81000U + index,
                MapDefinitionId{"map.raid.industrial"}},
            CommandContext{
                profile.revision,
                "deploy:" + raidId});
        ASSERT_TRUE(deployed.succeeded) << deployed.message;
        ASSERT_TRUE(profile.pendingRaid.has_value());
        EXPECT_EQ(profile.pendingRaid->travel.outboundMinutes, 95U);
        EXPECT_EQ(
            profile.regionalOperations.outposts.at(outpostId)
                .shortcutOperationsSinceRestoration,
            index);

        const RaidSettlementReceipt settled = settlePendingRaid(
            profile,
            content,
            settlementId,
            RaidResultOutcome::Extracted);
        ASSERT_TRUE(settled.succeeded) << settled.message;
        const RegionalOutpostState &state =
            profile.regionalOperations.outposts.at(outpostId);
        EXPECT_EQ(
            state.shortcutOperationsSinceRestoration,
            index + 1U);
        EXPECT_EQ(state.disrupted, index == 2U);

        const std::uint64_t fingerprint = profileStateFingerprint(profile);
        const RaidSettlementReceipt replay = settlePendingRaid(
            profile,
            content,
            settlementId,
            RaidResultOutcome::Extracted);
        ASSERT_TRUE(replay.succeeded);
        EXPECT_TRUE(replay.alreadyCommitted);
        EXPECT_EQ(profileStateFingerprint(profile), fingerprint);
    }

    const RegionalRoutePlan direct = queryRegionalRoute(
        profile,
        content,
        MapDefinitionId{"map.raid.industrial"});
    ASSERT_TRUE(direct.reachable);
    EXPECT_FALSE(direct.usesOnlineOutpost);
    EXPECT_EQ(direct.travelMinutes, 150U);
}

TEST(RaidLifecycleTest,
     DirectRouteAndAbnormalRollbackDoNotAdvanceOutpostThreat)
{
    const ContentRegistry &content = publishedContentRegistry();
    ProfileState profile = makeNewAlphaProfile(
        "travel-outpost-no-threat", content);
    const RegionalOutpostDefinitionId outpostId{
        "regional_outpost.old_service_relay"};

    ASSERT_TRUE(deploy(
        profile,
        82001U,
        MapDefinitionId{"map.raid.industrial"}).succeeded);
    ASSERT_TRUE(settlePendingRaid(
        profile,
        content,
        "settlement-alpha-test",
        RaidResultOutcome::Extracted).succeeded);
    EXPECT_EQ(
        profile.regionalOperations.outposts.at(outpostId)
            .shortcutOperationsSinceRestoration,
        0U);

    ASSERT_TRUE(executeEstablishRegionalOutpost(
        profile,
        content,
        EstablishRegionalOutpostCommand{outpostId},
        CommandContext{profile.revision, "rollback-establish"})
                    .succeeded);
    ASSERT_TRUE(executeRegionalOutpostStaffing(
        profile,
        content,
        RegionalOutpostStaffingCommand{outpostId, true},
        CommandContext{profile.revision, "rollback-staff"})
                    .succeeded);
    ASSERT_TRUE(executeDeploy(
        profile,
        content,
        DeployCommand{
            "rollback-threat-raid",
            "rollback-threat-settlement",
            82002U,
            MapDefinitionId{"map.raid.industrial"}},
        CommandContext{profile.revision, "deploy:rollback-threat"})
                    .succeeded);
    ASSERT_TRUE(rollbackPendingRaidToBase(profile, content).succeeded);
    EXPECT_EQ(
        profile.regionalOperations.outposts.at(outpostId)
            .shortcutOperationsSinceRestoration,
        0U);
}

TEST(RaidLifecycleTest,
     RestorationOnlyCommitsAfterClearingButEarlyExtractionRemainsValid)
{
    const ContentRegistry &content = publishedContentRegistry();
    ProfileState profile = makeNewAlphaProfile(
        "outpost-restoration-success", content);
    const RegionalOutpostDefinitionId outpostId{
        "regional_outpost.old_service_relay"};
    ASSERT_TRUE(executeEstablishRegionalOutpost(
        profile, content, EstablishRegionalOutpostCommand{outpostId},
        CommandContext{profile.revision, "restore-establish"}).succeeded);
    ASSERT_TRUE(executeRegionalOutpostStaffing(
        profile, content, RegionalOutpostStaffingCommand{outpostId, true},
        CommandContext{profile.revision, "restore-staff"}).succeeded);
    RegionalOutpostState &outpost =
        profile.regionalOperations.outposts.at(outpostId);
    outpost.shortcutOperationsSinceRestoration = 3U;
    outpost.disrupted = true;

    const DeployReceipt deployed = executeDeploy(
        profile,
        content,
        DeployCommand{
            "restoration-raid",
            "restoration-settlement",
            83001U,
            MapDefinitionId{"map.raid.riverside"},
            {},
            std::nullopt,
            outpostId},
        CommandContext{profile.revision, "deploy:restoration"});
    ASSERT_TRUE(deployed.succeeded) << deployed.message;
    ASSERT_TRUE(profile.pendingRaid->outpostRestoration.has_value());
    EXPECT_TRUE(profile.pendingRaid->volatileBarrels.empty());
    EXPECT_FALSE(profile.pendingRaid->outpostRestoration->objectiveSecured);

    ProfileState earlyExtraction = profile;
    const RaidSettlementReceipt early = settlePendingRaid(
        earlyExtraction,
        content,
        "restoration-settlement",
        RaidResultOutcome::Extracted);
    ASSERT_TRUE(early.succeeded) << early.message;
    EXPECT_FALSE(earlyExtraction.pendingRaid.has_value());
    EXPECT_TRUE(earlyExtraction.regionalOperations.outposts.at(outpostId)
                    .disrupted);
    EXPECT_EQ(
        earlyExtraction.regionalOperations.outposts.at(outpostId)
            .shortcutOperationsSinceRestoration,
        3U);

    profile.pendingRaid->outpostRestoration->objectiveSecured = true;
    const RaidSettlementReceipt settled = settlePendingRaid(
        profile,
        content,
        "restoration-settlement",
        RaidResultOutcome::Extracted);
    ASSERT_TRUE(settled.succeeded) << settled.message;
    const RegionalOutpostState &restored =
        profile.regionalOperations.outposts.at(outpostId);
    EXPECT_FALSE(restored.disrupted);
    EXPECT_EQ(restored.shortcutOperationsSinceRestoration, 0U);
    EXPECT_TRUE(regionalOutpostOnline(profile, content, outpostId));
}

TEST(RaidLifecycleTest,
     FailedOrAbnormalRestorationKeepsDisruption)
{
    const ContentRegistry &content = publishedContentRegistry();
    const RegionalOutpostDefinitionId outpostId{
        "regional_outpost.old_service_relay"};
    for (const RaidResultOutcome outcome : {
             RaidResultOutcome::PlayerDead,
             RaidResultOutcome::ActiveQuit})
    {
        ProfileState profile = makeNewAlphaProfile(
            outcome == RaidResultOutcome::PlayerDead
                ? "outpost-restoration-death"
                : "outpost-restoration-quit",
            content);
        ASSERT_TRUE(executeEstablishRegionalOutpost(
            profile, content, EstablishRegionalOutpostCommand{outpostId},
            CommandContext{profile.revision, "failed-restore-establish"})
                        .succeeded);
        ASSERT_TRUE(executeRegionalOutpostStaffing(
            profile, content,
            RegionalOutpostStaffingCommand{outpostId, true},
            CommandContext{profile.revision, "failed-restore-staff"})
                        .succeeded);
        RegionalOutpostState &outpost =
            profile.regionalOperations.outposts.at(outpostId);
        outpost.shortcutOperationsSinceRestoration = 3U;
        outpost.disrupted = true;
        ASSERT_TRUE(executeDeploy(
            profile,
            content,
            DeployCommand{
                "failed-restoration-raid",
                "failed-restoration-settlement",
                83002U,
                MapDefinitionId{"map.raid.riverside"},
                {},
                std::nullopt,
                outpostId},
            CommandContext{profile.revision, "deploy:failed-restoration"})
                        .succeeded);
        profile.pendingRaid->outpostRestoration->objectiveSecured = true;
        ASSERT_TRUE(settlePendingRaid(
            profile,
            content,
            "failed-restoration-settlement",
            outcome).succeeded);
        const RegionalOutpostState &stillDisrupted =
            profile.regionalOperations.outposts.at(outpostId);
        EXPECT_TRUE(stillDisrupted.disrupted);
        EXPECT_EQ(
            stillDisrupted.shortcutOperationsSinceRestoration,
            3U);
    }

    ProfileState rollback = makeNewAlphaProfile(
        "outpost-restoration-rollback", content);
    ASSERT_TRUE(executeEstablishRegionalOutpost(
        rollback, content, EstablishRegionalOutpostCommand{outpostId},
        CommandContext{rollback.revision, "rollback-restore-establish"})
                    .succeeded);
    ASSERT_TRUE(executeRegionalOutpostStaffing(
        rollback, content, RegionalOutpostStaffingCommand{outpostId, true},
        CommandContext{rollback.revision, "rollback-restore-staff"})
                    .succeeded);
    RegionalOutpostState &rollbackOutpost =
        rollback.regionalOperations.outposts.at(outpostId);
    rollbackOutpost.shortcutOperationsSinceRestoration = 3U;
    rollbackOutpost.disrupted = true;
    const RegionalOperationsState startingRegional =
        rollback.regionalOperations;
    ASSERT_TRUE(executeDeploy(
        rollback,
        content,
        DeployCommand{
            "rollback-restoration-raid",
            "rollback-restoration-settlement",
            83003U,
            MapDefinitionId{"map.raid.riverside"},
            {},
            std::nullopt,
            outpostId},
        CommandContext{rollback.revision, "deploy:rollback-restoration"})
                    .succeeded);
    ASSERT_TRUE(rollbackPendingRaidToBase(rollback, content).succeeded);
    EXPECT_EQ(rollback.regionalOperations, startingRegional);
}

TEST(RaidLifecycleTest,
     BaseSiteClearanceOnlyUnlocksAfterObjectiveButEarlyExtractionIsValid)
{
    const ContentRegistry &content = publishedContentRegistry();
    ProfileState profile = makeNewAlphaProfile(
        "base-site-clearance-success", content);
    const RegionalBaseSiteDefinitionId siteId{
        "regional_base_site.ashworks_logistics_yard"};
    const RegionalOutpostDefinitionId outpostId{
        "regional_outpost.ashworks_logistics_yard"};

    const DeployReceipt deployed = executeDeploy(
        profile,
        content,
        DeployCommand{
            "base-site-clearance-raid",
            "base-site-clearance-settlement",
            84001U,
            MapDefinitionId{"map.raid.industrial"},
            {},
            std::nullopt,
            std::nullopt,
            siteId},
        CommandContext{profile.revision, "deploy:base-site-clearance"});
    ASSERT_TRUE(deployed.succeeded) << deployed.message;
    ASSERT_TRUE(profile.pendingRaid->baseSiteClearance.has_value());
    EXPECT_TRUE(profile.pendingRaid->volatileBarrels.empty());
    EXPECT_TRUE(std::none_of(profile.pendingRaid->loot.begin(), profile.pendingRaid->loot.end(),
        [](const auto &loot) { return loot.definitionId == kArmorRepairBlueprintId; }));
    EXPECT_EQ(
        profile.pendingRaid->rulesVersion,
        "procedural-playable-outdoor-layout-21");
    EXPECT_FALSE(profile.pendingRaid->baseSiteClearance->objectiveSecured);

    ProfileState earlyExtraction = profile;
    const RaidSettlementReceipt early = settlePendingRaid(
        earlyExtraction,
        content,
        "base-site-clearance-settlement",
        RaidResultOutcome::Extracted);
    ASSERT_TRUE(early.succeeded) << early.message;
    EXPECT_FALSE(earlyExtraction.pendingRaid.has_value());
    EXPECT_FALSE(
        earlyExtraction.regionalOperations.baseSites.at(siteId).unlocked);
    EXPECT_FALSE(
        earlyExtraction.regionalOperations.outposts.at(outpostId).unlocked);

    profile.pendingRaid->baseSiteClearance->objectiveSecured = true;
    const RaidSettlementReceipt settled = settlePendingRaid(
        profile,
        content,
        "base-site-clearance-settlement",
        RaidResultOutcome::Extracted);
    ASSERT_TRUE(settled.succeeded) << settled.message;
    EXPECT_TRUE(profile.regionalOperations.baseSites.at(siteId).unlocked);
    EXPECT_TRUE(profile.regionalOperations.outposts.at(outpostId).unlocked);
    EXPECT_FALSE(profile.regionalOperations.outposts.at(outpostId).established);

    const ProfileRevision settledRevision = profile.revision;
    const std::uint64_t settledFingerprint =
        profileStateFingerprint(profile);
    const RaidSettlementReceipt replay = settlePendingRaid(
        profile,
        content,
        "base-site-clearance-settlement",
        RaidResultOutcome::Extracted);
    EXPECT_TRUE(replay.succeeded);
    EXPECT_TRUE(replay.alreadyCommitted);
    EXPECT_EQ(profile.revision, settledRevision);
    EXPECT_EQ(profileStateFingerprint(profile), settledFingerprint);

    ASSERT_TRUE(executeEstablishRegionalOutpost(
        profile, content, EstablishRegionalOutpostCommand{outpostId},
        CommandContext{profile.revision, "establish:ashworks-yard"})
                    .succeeded);
    ASSERT_TRUE(executeRegionalOutpostStaffing(
        profile, content, RegionalOutpostStaffingCommand{outpostId, true},
        CommandContext{profile.revision, "staff:ashworks-yard"})
                    .succeeded);
    const RegionalRoutePlan industrial = queryRegionalRoute(
        profile, content, MapDefinitionId{"map.raid.industrial"});
    ASSERT_TRUE(industrial.reachable);
    EXPECT_TRUE(industrial.usesOnlineOutpost);
    EXPECT_EQ(industrial.travelMinutes, 75U);
    const RegionalRoutePlan frontier = queryRegionalRoute(
        profile, content, MapDefinitionId{"map.raid.frontier_exchange"});
    ASSERT_TRUE(frontier.reachable);
    EXPECT_TRUE(frontier.usesOnlineOutpost);
    EXPECT_EQ(frontier.travelMinutes, 115U);
}

TEST(RaidLifecycleTest,
     FailedOrAbnormalBaseSiteClearanceLeavesSiteAndOutpostLocked)
{
    const ContentRegistry &content = publishedContentRegistry();
    const RegionalBaseSiteDefinitionId siteId{
        "regional_base_site.ashworks_logistics_yard"};
    const RegionalOutpostDefinitionId outpostId{
        "regional_outpost.ashworks_logistics_yard"};
    for (const RaidResultOutcome outcome : {
             RaidResultOutcome::PlayerDead,
             RaidResultOutcome::ActiveQuit})
    {
        ProfileState profile = makeNewAlphaProfile(
            outcome == RaidResultOutcome::PlayerDead
                ? "base-site-clearance-death"
                : "base-site-clearance-quit",
            content);
        ASSERT_TRUE(executeDeploy(
            profile,
            content,
            DeployCommand{
                "failed-base-site-clearance-raid",
                "failed-base-site-clearance-settlement",
                84002U,
                MapDefinitionId{"map.raid.industrial"},
                {},
                std::nullopt,
                std::nullopt,
                siteId},
            CommandContext{profile.revision,
                           "deploy:failed-base-site-clearance"})
                        .succeeded);
        profile.pendingRaid->baseSiteClearance->objectiveSecured = true;
        ASSERT_TRUE(settlePendingRaid(
            profile,
            content,
            "failed-base-site-clearance-settlement",
            outcome).succeeded);
        EXPECT_FALSE(profile.regionalOperations.baseSites.at(siteId).unlocked);
        EXPECT_FALSE(profile.regionalOperations.outposts.at(outpostId).unlocked);
    }

    ProfileState rollback = makeNewAlphaProfile(
        "base-site-clearance-rollback", content);
    const RegionalOperationsState startingRegional =
        rollback.regionalOperations;
    ASSERT_TRUE(executeDeploy(
        rollback,
        content,
        DeployCommand{
            "rollback-base-site-clearance-raid",
            "rollback-base-site-clearance-settlement",
            84003U,
            MapDefinitionId{"map.raid.industrial"},
            {},
            std::nullopt,
            std::nullopt,
            siteId},
        CommandContext{rollback.revision,
                       "deploy:rollback-base-site-clearance"})
                    .succeeded);
    rollback.pendingRaid->baseSiteClearance->objectiveSecured = true;
    ASSERT_TRUE(rollbackPendingRaidToBase(rollback, content).succeeded);
    EXPECT_EQ(rollback.regionalOperations, startingRegional);
}

TEST(RaidLifecycleTest, FrontierDeployFreezesIndependentInteriorActorsAndLoot)
{
    ProfileState profile = makeNewAlphaProfile(
        "interior-snapshot", publishedContentRegistry());
    const DeployReceipt receipt = deploy(
        profile,
        88123U,
        MapDefinitionId{"map.raid.frontier_exchange"});
    ASSERT_TRUE(receipt.succeeded) << receipt.message;
    ASSERT_TRUE(profile.pendingRaid.has_value());
    const PendingRaidSnapshot &raid = *profile.pendingRaid;
    const MapDefinition &map = publishedContentRegistry().map(
        MapDefinitionId{"map.raid.frontier_exchange"});
    ASSERT_EQ(raid.interiors.size(), 2U);
    ASSERT_EQ(raid.interiors.size(), map.interiors.size());
    for (std::size_t index{}; index < map.interiors.size(); ++index)
    {
        const RaidInteriorDefinition &definition = map.interiors[index];
        const RaidInteriorSnapshot &snapshot = raid.interiors[index];
        EXPECT_EQ(snapshot.id, definition.id);
        EXPECT_FALSE(snapshot.layoutKnown);
        const RaidAnchorPlacementSnapshot *placement =
            findRaidAnchorPlacement(
                raid.spatialLayout,
                raidIndexedAnchorId("interior", index));
        ASSERT_NE(placement, nullptr);
        EXPECT_EQ(placement->kind, RaidMapAnchorKind::InteriorEntrance);
        EXPECT_EQ(placement->bounds, snapshot.exteriorEntrance);
        EXPECT_EQ(
            std::count_if(
                raid.enemies.begin(), raid.enemies.end(),
                [&](const RaidEnemySnapshot &enemy)
                { return enemy.spaceId == definition.id; }),
            static_cast<std::ptrdiff_t>(definition.enemies.size()));
        EXPECT_EQ(
            std::count_if(
                raid.loot.begin(), raid.loot.end(),
                [&](const RaidLootSnapshot &loot)
                { return loot.spaceId == definition.id; }),
            static_cast<std::ptrdiff_t>(definition.lootSlots.size()));
        EXPECT_TRUE(std::none_of(
            raid.spatialLayout.ballisticBlockers.begin(),
            raid.spatialLayout.ballisticBlockers.end(),
            [&](const ContentRect &blocker)
            {
                const ContentRect entrance = snapshot.exteriorEntrance;
                return blocker.position.x <
                        entrance.position.x + entrance.size.x &&
                    blocker.position.x + blocker.size.x > entrance.position.x &&
                    blocker.position.y <
                        entrance.position.y + entrance.size.y &&
                    blocker.position.y + blocker.size.y > entrance.position.y;
            }));
    }
}

TEST(RaidLifecycleTest,
     FrontierDeployFreezesResourcePointCapacityLootAndNamedRandomStream)
{
    const ContentRegistry &content = publishedContentRegistry();
    const MapDefinitionId mapId{"map.raid.frontier_exchange"};
    ProfileState first = makeNewAlphaProfile("resource-ecology", content);
    ProfileState repeated = makeNewAlphaProfile("resource-ecology", content);
    ASSERT_TRUE(deploy(first, 7712201U, mapId).succeeded);
    ASSERT_TRUE(deploy(repeated, 7712201U, mapId).succeeded);
    ASSERT_TRUE(first.pendingRaid.has_value());
    ASSERT_TRUE(repeated.pendingRaid.has_value());
    const PendingRaidSnapshot &raid = *first.pendingRaid;
    EXPECT_EQ(raid.rulesVersion,
              kRaidRunnerRulesVersion);
    EXPECT_EQ(raid.spatialLayout.layoutVersion, 4U);
    EXPECT_EQ(raid.spatialLayout, repeated.pendingRaid->spatialLayout);
    EXPECT_EQ(raid.loot, repeated.pendingRaid->loot);
    EXPECT_EQ(raid.encounterGroups,
              repeated.pendingRaid->encounterGroups);
    ASSERT_TRUE(raid.highRiskCrisis.has_value());
    EXPECT_EQ(raid.highRiskCrisis,
              repeated.pendingRaid->highRiskCrisis);
    const RaidHighRiskCrisisSnapshot &crisis = *raid.highRiskCrisis;
    EXPECT_FALSE(crisis.definitionId.empty());
    EXPECT_FALSE(crisis.displayName.empty());
    EXPECT_FALSE(crisis.warning.empty());
    EXPECT_FALSE(crisis.pressureSpawns.empty());
    const auto crisisPoint = std::find_if(
        raid.spatialLayout.resourcePoints.begin(),
        raid.spatialLayout.resourcePoints.end(),
        [&](const RaidResourcePointSnapshot &point)
        { return point.instanceId == crisis.resourcePointInstanceId; });
    ASSERT_NE(crisisPoint, raid.spatialLayout.resourcePoints.end());
    EXPECT_EQ(crisisPoint->districtInstanceId, crisis.districtInstanceId);
    EXPECT_EQ(crisisPoint->bounds, crisis.focusArea);
    ASSERT_FALSE(raid.encounterGroups.empty());
    std::set<RaidEncounterKind> encounterKinds;
    std::set<std::uint32_t> encounterMembers;
    for (std::size_t groupIndex{};
         groupIndex < raid.encounterGroups.size(); ++groupIndex)
    {
        const RaidEncounterGroupSnapshot &group =
            raid.encounterGroups[groupIndex];
        encounterKinds.insert(group.kind);
        EXPECT_FALSE(group.instanceId.empty());
        EXPECT_FALSE(group.patrolPoints.empty());
        const RaidAnchorPlacementSnapshot *anchor = findRaidAnchorPlacement(
            raid.spatialLayout,
            raidIndexedAnchorId("encounter", groupIndex));
        ASSERT_NE(anchor, nullptr);
        EXPECT_EQ(anchor->kind, RaidMapAnchorKind::Enemy);
        for (std::uint32_t member : group.memberEnemyIndices)
        {
            EXPECT_TRUE(encounterMembers.insert(member).second);
            ASSERT_LT(member, raid.enemies.size());
            EXPECT_EQ(raid.enemies[member].encounterGroupInstanceId,
                      group.instanceId);
        }
    }
    EXPECT_EQ(encounterKinds,
              (std::set<RaidEncounterKind>{
                  RaidEncounterKind::Patrol,
                  RaidEncounterKind::Guard,
                  RaidEncounterKind::Ambush}));
    EXPECT_GE(
        std::count_if(
            raid.enemies.begin(), raid.enemies.end(),
            [](const RaidEnemySnapshot &enemy)
            { return enemy.spaceId == outdoorRaidSpaceId(); }),
        static_cast<std::ptrdiff_t>(
            content.map(mapId).proceduralOutdoor.minimumInitialEnemies));
    EXPECT_LE(
        std::count_if(
            raid.enemies.begin(), raid.enemies.end(),
            [](const RaidEnemySnapshot &enemy)
            { return enemy.spaceId == outdoorRaidSpaceId(); }),
        static_cast<std::ptrdiff_t>(
            content.map(mapId).proceduralOutdoor.maximumInitialEnemies));

    const auto ordinaryCount = std::count_if(
        raid.spatialLayout.resourcePoints.begin(),
        raid.spatialLayout.resourcePoints.end(),
        [](const RaidResourcePointSnapshot &point)
        { return point.kind == RaidResourcePointKind::Ordinary; });
    const auto highValueCount = std::count_if(
        raid.spatialLayout.resourcePoints.begin(),
        raid.spatialLayout.resourcePoints.end(),
        [](const RaidResourcePointSnapshot &point)
        { return point.kind == RaidResourcePointKind::HighValue; });
    const auto landmarkCount = std::count_if(
        raid.spatialLayout.resourcePoints.begin(),
        raid.spatialLayout.resourcePoints.end(),
        [](const RaidResourcePointSnapshot &point)
        { return point.kind == RaidResourcePointKind::LandmarkSpecific; });
    EXPECT_GE(ordinaryCount, 9);
    EXPECT_LE(ordinaryCount, 11);
    EXPECT_GE(highValueCount, 3);
    EXPECT_LE(highValueCount, 4);
    EXPECT_EQ(landmarkCount, 3);

    std::size_t expectedRegularLoot{};
    std::set<std::string> pointIds;
    for (const RaidResourcePointSnapshot &point :
         raid.spatialLayout.resourcePoints)
    {
        EXPECT_TRUE(pointIds.insert(point.instanceId).second);
        expectedRegularLoot += point.capacity;
        const RaidAnchorPlacementSnapshot *anchor =
            findRaidAnchorPlacement(raid.spatialLayout, point.instanceId);
        ASSERT_NE(anchor, nullptr);
        EXPECT_EQ(anchor->kind, RaidMapAnchorKind::ResourcePoint);
        EXPECT_EQ(anchor->bounds, point.bounds);
    }
    std::size_t actualRegularLoot{};
    std::set<std::uint32_t> slots;
    for (const RaidLootSnapshot &loot : raid.loot)
    {
        if (loot.spaceId != outdoorRaidSpaceId() || loot.requiresHighRisk)
            continue;
        ++actualRegularLoot;
        EXPECT_FALSE(loot.resourcePointInstanceId.empty());
        EXPECT_TRUE(pointIds.contains(loot.resourcePointInstanceId));
        EXPECT_TRUE(slots.insert(loot.slotIndex).second);
    }
    EXPECT_EQ(actualRegularLoot, expectedRegularLoot);
    EXPECT_EQ(slots.size(), expectedRegularLoot);
    EXPECT_TRUE(validateProfileState(first, content).valid);

    ProfileState unknownDefinition = first;
    unknownDefinition.pendingRaid->spatialLayout.resourcePoints.front()
        .definitionId = "resource_point.frontier.unknown";
    unknownDefinition.pendingRaid->spatialLayout.layoutHash =
        raidMapLayoutHash(unknownDefinition.pendingRaid->spatialLayout);
    EXPECT_FALSE(validateProfileState(unknownDefinition, content).valid);

    ProfileState missingPoint = first;
    missingPoint.pendingRaid->spatialLayout.resourcePoints.pop_back();
    missingPoint.pendingRaid->spatialLayout.layoutHash =
        raidMapLayoutHash(missingPoint.pendingRaid->spatialLayout);
    EXPECT_FALSE(validateProfileState(missingPoint, content).valid);

    ProfileState invalidBinding = first;
    auto landmarkPoint = std::find_if(
        invalidBinding.pendingRaid->spatialLayout.resourcePoints.begin(),
        invalidBinding.pendingRaid->spatialLayout.resourcePoints.end(),
        [](const RaidResourcePointSnapshot &point)
        {
            return point.kind ==
                RaidResourcePointKind::LandmarkSpecific;
        });
    ASSERT_NE(landmarkPoint,
              invalidBinding.pendingRaid->spatialLayout.resourcePoints.end());
    landmarkPoint->districtInstanceId =
        landmarkPoint->districtInstanceId == 1U ? 2U : 1U;
    const std::string landmarkPointId = landmarkPoint->instanceId;
    auto landmarkAnchor = std::find_if(
        invalidBinding.pendingRaid->spatialLayout.anchorPlacements.begin(),
        invalidBinding.pendingRaid->spatialLayout.anchorPlacements.end(),
        [&](const RaidAnchorPlacementSnapshot &anchor)
        { return anchor.id == landmarkPointId; });
    ASSERT_NE(landmarkAnchor,
              invalidBinding.pendingRaid->spatialLayout.anchorPlacements.end());
    landmarkAnchor->districtInstanceId = landmarkPoint->districtInstanceId;
    invalidBinding.pendingRaid->spatialLayout.layoutHash =
        raidMapLayoutHash(invalidBinding.pendingRaid->spatialLayout);
    EXPECT_FALSE(validateProfileState(invalidBinding, content).valid);

    ProfileState legacyTableTamper = first;
    RaidResourcePointSnapshot &tamperedPoint =
        legacyTableTamper.pendingRaid->spatialLayout.resourcePoints.front();
    tamperedPoint.lootTableId = tamperedPoint.kind ==
            RaidResourcePointKind::Ordinary
        ? LootTableDefinitionId{"loot.raid.alpha"}
        : LootTableDefinitionId{"loot.raid.high_risk_v1"};
    legacyTableTamper.pendingRaid->spatialLayout.layoutHash =
        raidMapLayoutHash(legacyTableTamper.pendingRaid->spatialLayout);
    EXPECT_FALSE(validateProfileState(legacyTableTamper, content).valid);
}

TEST(RaidLifecycleTest,
     FrontierRulesTwentySixPendingRaidKeepsLegacyResourceLootTables)
{
    const ContentRegistry &content = publishedContentRegistry();
    const auto historicalContent = contentBeforeRunner();
    ProfileState legacy = makeNewAlphaProfile(
        "legacy-frontier-resource-tables", historicalContent);
    ASSERT_TRUE(executeDeploy(legacy, historicalContent,
        DeployCommand{"legacy-frontier-raid", "legacy-frontier-settlement", 7712202U,
            MapDefinitionId{"map.raid.frontier_exchange"}},
        {legacy.revision, "legacy-frontier-deploy"}).succeeded);
    ASSERT_TRUE(legacy.pendingRaid.has_value());
    stripCredentialExtractionForLegacySnapshot(legacy);
    stripCorpseBindingsForLegacySnapshot(legacy);
    PendingRaidSnapshot &raid = *legacy.pendingRaid;
    raid.rulesVersion = "procedural-frontier-encounter-ecology-26";
    raid.highRiskCrisis.reset();

    const RaidAnchorPlacementSnapshot *legacyAdvancedResource =
        findRaidAnchorPlacement(
            raid.spatialLayout, kRaidAnchorAdvancedResource);
    ASSERT_NE(legacyAdvancedResource, nullptr);
    const std::size_t regularSlotCount = std::accumulate(
        raid.spatialLayout.resourcePoints.begin(),
        raid.spatialLayout.resourcePoints.end(),
        std::size_t{},
        [](std::size_t total, const RaidResourcePointSnapshot &point)
        { return total + point.capacity; });
    for (RaidLootSnapshot &loot : raid.loot)
    {
        if (!loot.requiresHighRisk)
            continue;
        const std::size_t ordinal = loot.slotIndex - regularSlotCount;
        loot.position = {
            legacyAdvancedResource->bounds.position.x +
                legacyAdvancedResource->bounds.size.x *
                    static_cast<float>(ordinal + 1U) /
                    static_cast<float>(
                        content.map(MapDefinitionId{
                            "map.raid.frontier_exchange"})
                                .highRisk.advancedLootSlots.size() + 1U),
            legacyAdvancedResource->bounds.position.y +
                legacyAdvancedResource->bounds.size.y * 0.5F};
        loot.resourcePointInstanceId.clear();
        loot.resourcePointSlotIndex = 0U;
    }

    for (RaidResourcePointSnapshot &point :
         raid.spatialLayout.resourcePoints)
    {
        const bool ordinaryTable =
            point.definitionId ==
                "resource_point.frontier.maintenance_cache" ||
            point.definitionId ==
                "resource_point.frontier.roadside_salvage" ||
            point.definitionId ==
                "resource_point.frontier.service_supplies";
        point.lootTableId = ordinaryTable
            ? LootTableDefinitionId{"loot.raid.alpha"}
            : LootTableDefinitionId{"loot.raid.high_risk_v1"};
        const ItemDefinitionId replacementId = ordinaryTable
            ? ItemDefinitionId{"item.loot.cola_basic"}
            : ItemDefinitionId{"item.loot.electronics"};
        for (RaidLootSnapshot &loot : raid.loot)
        {
            if (loot.requiresHighRisk)
                continue;
            if (loot.resourcePointInstanceId != point.instanceId)
                continue;
            loot.definitionId = replacementId;
            loot.quantity = 1U;
            AssetRecord *asset = legacy.assets.findMutable(loot.assetId);
            ASSERT_NE(asset, nullptr);
            asset->definitionId = replacementId;
            asset->quantity = 1U;
            asset->orientation = ItemOrientation::Degrees0;
            asset->remainingCharges = 0U;
            asset->currentMaximumDurability = 0U;
            asset->currentDurability = 0U;
            asset->magazineRounds.clear();
            asset->chamberedRound.reset();
            asset->weaponMalfunction = WeaponMalfunctionType::None;
            asset->fireMode.reset();
        }
    }
    raid.spatialLayout.layoutHash = raidMapLayoutHash(raid.spatialLayout);

    const ProfileValidationResult validation =
        validateProfileState(legacy, content);
    EXPECT_TRUE(validation.valid) << validation.message;
}

TEST(RaidLifecycleTest, FrontierCrisisVariesBySeedAndRejectsTampering)
{
    const ContentRegistry &content = publishedContentRegistry();
    const MapDefinitionId mapId{"map.raid.frontier_exchange"};
    std::set<std::string> crisisIds;
    for (std::uint64_t seed = 7712301U; seed < 7712313U; ++seed)
    {
        ProfileState profile = makeNewAlphaProfile(
            "crisis-seed-" + std::to_string(seed), content);
        ASSERT_TRUE(deploy(profile, seed, mapId).succeeded);
        ASSERT_TRUE(profile.pendingRaid->highRiskCrisis.has_value());
        crisisIds.insert(
            profile.pendingRaid->highRiskCrisis->definitionId);
        EXPECT_TRUE(validateProfileState(profile, content).valid);
    }
    EXPECT_GE(crisisIds.size(), 2U);

    ProfileState tampered = makeNewAlphaProfile("crisis-tamper", content);
    ASSERT_TRUE(deploy(tampered, 7712399U, mapId).succeeded);
    ASSERT_TRUE(tampered.pendingRaid->highRiskCrisis.has_value());
    tampered.pendingRaid->highRiskCrisis->focusArea.position.x += 1.0F;
    EXPECT_FALSE(validateProfileState(tampered, content).valid);
}

TEST(RaidLifecycleTest,
     FrontierResourceEcologyRemainsValidAcrossOneHundredTwentyEightSeeds)
{
    const ContentRegistry &content = publishedContentRegistry();
    const MapDefinitionId mapId{"map.raid.frontier_exchange"};
    std::set<std::uint64_t> layoutHashes;
    for (std::uint64_t seed = 1U; seed <= 128U; ++seed)
    {
        ProfileState profile = makeNewAlphaProfile(
            "resource-seed-" + std::to_string(seed), content);
        const DeployReceipt receipt = deploy(profile, seed, mapId);
        ASSERT_TRUE(receipt.succeeded)
            << "seed " << seed << ": " << receipt.message;
        ASSERT_TRUE(profile.pendingRaid.has_value());
        const PendingRaidSnapshot &raid = *profile.pendingRaid;
        const ProfileValidationResult validation =
            validateProfileState(profile, content);
        ASSERT_TRUE(validation.valid)
            << "seed " << seed << ": " << validation.message;
        EXPECT_GE(raid.spatialLayout.resourcePoints.size(), 15U);
        ASSERT_NO_FATAL_FAILURE(checkOrdinaryBarrelSites(content.map(mapId), raid));
        EXPECT_LE(raid.spatialLayout.resourcePoints.size(), 18U);
        layoutHashes.insert(raid.spatialLayout.layoutHash);

        const float safeDistance = content.map(mapId).proceduralOutdoor
            .minimumEnemySpawnDistance;
        const RaidAnchorPlacementSnapshot *playerAnchor =
            findRaidAnchorPlacement(
                raid.spatialLayout,
                kRaidAnchorPlayerSpawn);
        ASSERT_NE(playerAnchor, nullptr);
        const Vec2 playerCenter{
            playerAnchor->bounds.position.x +
                playerAnchor->bounds.size.x * 0.5F,
            playerAnchor->bounds.position.y +
                playerAnchor->bounds.size.y * 0.5F};
        for (const RaidEnemySnapshot &enemy : raid.enemies)
        {
            if (enemy.spaceId != outdoorRaidSpaceId())
            {
                continue;
            }
            const Vec2 enemyCenter{
                enemy.position.x + enemy.size.x * 0.5F,
                enemy.position.y + enemy.size.y * 0.5F};
            EXPECT_TRUE(
                std::abs(enemyCenter.x - playerCenter.x) >= safeDistance ||
                std::abs(enemyCenter.y - playerCenter.y) >= safeDistance)
                << "seed " << seed;
        }

        std::set<std::string> pointIds;
        std::set<std::uint32_t> regularSlots;
        std::size_t capacity{};
        for (const RaidResourcePointSnapshot &point :
             raid.spatialLayout.resourcePoints)
        {
            EXPECT_TRUE(pointIds.insert(point.instanceId).second)
                << "seed " << seed;
            capacity += point.capacity;
        }
        for (const RaidLootSnapshot &loot : raid.loot)
        {
            if (loot.spaceId != outdoorRaidSpaceId() ||
                loot.requiresHighRisk)
                continue;
            EXPECT_TRUE(pointIds.contains(loot.resourcePointInstanceId))
                << "seed " << seed;
            EXPECT_TRUE(regularSlots.insert(loot.slotIndex).second)
                << "seed " << seed;
        }
        EXPECT_EQ(regularSlots.size(), capacity) << "seed " << seed;
    }
    EXPECT_GT(layoutHashes.size(), 96U);
}

TEST(RaidLifecycleTest,
     FrontierDeployFreezesPermanentInteriorLayoutKnowledgeWithoutConsumingIt)
{
    const RaidSpaceDefinitionId interiorId{
        "raid_space.frontier_exchange.freight_service_bay"};
    ProfileState profile = makeNewAlphaProfile(
        "interior-layout-known", publishedContentRegistry());
    profile.raidInteriorIntelligence.knownLayouts.insert(interiorId);

    ASSERT_TRUE(deploy(
        profile,
        88124U,
        MapDefinitionId{"map.raid.frontier_exchange"}).succeeded);
    ASSERT_TRUE(profile.pendingRaid.has_value());
    ASSERT_EQ(profile.pendingRaid->interiors.size(), 2U);
    EXPECT_FALSE(profile.pendingRaid->interiors.front().layoutKnown);
    EXPECT_TRUE(profile.pendingRaid->interiors[1].layoutKnown);
    EXPECT_TRUE(profile.raidInteriorIntelligence.knows(interiorId));

    ASSERT_TRUE(rollbackPendingRaidToBase(
        profile, publishedContentRegistry()).succeeded);
    EXPECT_TRUE(profile.raidInteriorIntelligence.knows(interiorId));
}

TEST(RaidLifecycleTest, SpecialLocationPlacementIsStableAndVariesByRaidSeed)
{
    const MapDefinitionId mapId{"map.raid.frontier_exchange"};
    ProfileState first = makeNewAlphaProfile(
        "special-location-repeat-a", publishedContentRegistry());
    ProfileState repeated = makeNewAlphaProfile(
        "special-location-repeat-b", publishedContentRegistry());
    ASSERT_TRUE(deploy(first, 44119U, mapId).succeeded);
    ASSERT_TRUE(deploy(repeated, 44119U, mapId).succeeded);
    ASSERT_TRUE(first.pendingRaid.has_value());
    ASSERT_TRUE(repeated.pendingRaid.has_value());
    ASSERT_EQ(first.pendingRaid->interiors.size(), 2U);
    ASSERT_EQ(repeated.pendingRaid->interiors.size(), 2U);
    EXPECT_EQ(first.pendingRaid->interiors, repeated.pendingRaid->interiors);

    std::array<std::set<std::pair<int, int>>, 2> selectedPositions;
    const auto initial = makeNewAlphaProfile(
        "special-location-variety", publishedContentRegistry());
    for (std::uint64_t seed = 1U; seed <= 48U; ++seed)
    {
        ProfileState candidate = initial;
        ASSERT_TRUE(deploy(candidate, seed, mapId).succeeded);
        ASSERT_TRUE(candidate.pendingRaid.has_value());
        ASSERT_EQ(candidate.pendingRaid->interiors.size(), 2U);
        for (std::size_t index{}; index < 2U; ++index)
        {
            const Vec2 position = candidate.pendingRaid->interiors[index]
                                      .exteriorEntrance.position;
            selectedPositions[index].emplace(
                static_cast<int>(position.x),
                static_cast<int>(position.y));
        }
    }
    EXPECT_GT(selectedPositions[0].size(), 1U);
    EXPECT_GT(selectedPositions[1].size(), 1U);
}

TEST(RaidLifecycleTest, DeployConsumesOnlySelectedMapIntelligence)
{
    ProfileState profile = makeNewAlphaProfile(
        "intelligence-deploy", publishedContentRegistry());
    const MapDefinitionId selectedMap{"map.raid.riverside"};
    const MapDefinitionId otherMap{"map.v0.test"};
    auto &selectedCounts = profile.raidIntelligence.counts[selectedMap];
    selectedCounts[raidIntelligenceCategoryIndex(
        RaidIntelligenceCategory::Transport)] = 2U;
    selectedCounts[raidIntelligenceCategoryIndex(
        RaidIntelligenceCategory::Enemy)] = 1U;
    profile.raidIntelligence.counts[otherMap][raidIntelligenceCategoryIndex(
        RaidIntelligenceCategory::Transport)] = 3U;
    RaidIntelligenceLoadout loadout;
    loadout.set(RaidIntelligenceCategory::Transport, true);
    loadout.set(RaidIntelligenceCategory::Enemy, true);

    const DeployReceipt receipt = executeDeploy(
        profile,
        publishedContentRegistry(),
        DeployCommand{"raid-with-intelligence", "settle-with-intelligence",
                      77331U, selectedMap, loadout},
        {profile.revision, "deploy-with-intelligence"});

    ASSERT_TRUE(receipt.succeeded) << receipt.message;
    ASSERT_TRUE(profile.pendingRaid.has_value());
    EXPECT_EQ(profile.pendingRaid->intelligence, loadout);
    EXPECT_EQ(profile.raidIntelligence.count(
        selectedMap, RaidIntelligenceCategory::Transport), 1U);
    EXPECT_EQ(profile.raidIntelligence.count(
        selectedMap, RaidIntelligenceCategory::Enemy), 0U);
    EXPECT_EQ(profile.raidIntelligence.count(
        otherMap, RaidIntelligenceCategory::Transport), 3U);
    EXPECT_EQ(profile.pendingRaid->travel.startingRaidIntelligence.count(
        selectedMap, RaidIntelligenceCategory::Transport), 2U);
}

TEST(RaidLifecycleTest, MissingSelectedIntelligenceRejectsWithoutMutation)
{
    ProfileState profile = makeNewAlphaProfile(
        "intelligence-missing", publishedContentRegistry());
    RaidIntelligenceLoadout loadout;
    loadout.set(RaidIntelligenceCategory::Resource, true);
    const std::uint64_t fingerprint = profileStateFingerprint(profile);

    const DeployReceipt receipt = executeDeploy(
        profile,
        publishedContentRegistry(),
        DeployCommand{"raid-missing-intelligence",
                      "settle-missing-intelligence", 77332U,
                      MapDefinitionId{"map.v0.test"}, loadout},
        {profile.revision, "deploy-missing-intelligence"});

    EXPECT_FALSE(receipt.succeeded);
    EXPECT_EQ(receipt.error, RaidLifecycleError::InsufficientIntelligence);
    EXPECT_EQ(profileStateFingerprint(profile), fingerprint);
}

TEST(RaidLifecycleTest, AbnormalRollbackRestoresConsumedIntelligence)
{
    ProfileState profile = makeNewAlphaProfile(
        "intelligence-rollback", publishedContentRegistry());
    const MapDefinitionId mapId{"map.v0.test"};
    profile.raidIntelligence.counts[mapId][raidIntelligenceCategoryIndex(
        RaidIntelligenceCategory::Resource)] = 1U;
    const RaidIntelligenceArchiveState starting = profile.raidIntelligence;
    RaidIntelligenceLoadout loadout;
    loadout.set(RaidIntelligenceCategory::Resource, true);
    ASSERT_TRUE(executeDeploy(
        profile,
        publishedContentRegistry(),
        DeployCommand{"raid-intelligence-rollback",
                      "settle-intelligence-rollback", 77333U, mapId, loadout},
        {profile.revision, "deploy-intelligence-rollback"}).succeeded);
    EXPECT_EQ(profile.raidIntelligence.count(
        mapId, RaidIntelligenceCategory::Resource), 0U);

    const RaidRollbackReceipt receipt = rollbackPendingRaidToBase(
        profile, publishedContentRegistry());

    ASSERT_TRUE(receipt.succeeded) << receipt.message;
    EXPECT_EQ(profile.raidIntelligence, starting);
    EXPECT_FALSE(profile.pendingRaid.has_value());
}

TEST(RaidLifecycleTest, OutboundCompletionRollsBackConstructionButNotResidents)
{
    ProfileState profile = makeNewAlphaProfile(
        "travel-construction-rollback",
        publishedContentRegistry());
    const WorldClockState startingClock = profile.worldClock;
    profile.baseConstruction.activeProject =
        ActiveBaseConstructionProject{
            BaseConstructionProjectDefinitionId{
                "base_construction.dormitory.level_2"},
            4U,
            3U,
            startingClock.elapsedWorldMinutes - 330U,
            startingClock.elapsedWorldMinutes + 30U};

    const DeployReceipt receipt = deploy(profile);
    ASSERT_TRUE(receipt.succeeded) << receipt.message;
    EXPECT_EQ(profile.baseConstruction.dormitoryLevel, 2U);
    EXPECT_FALSE(profile.baseConstruction.activeProject.has_value());
    EXPECT_EQ(profile.basePopulation.bedCapacity, 14U);
    // Models a rescue fact that must survive a later Raid rollback.
    ++profile.basePopulation.ordinaryResidents;
    ++profile.basePopulation.professionResidents[baseProfessionIndex(
        BaseResidentProfession::General)];

    ASSERT_TRUE(rollbackPendingRaidToBase(
        profile,
        publishedContentRegistry()).succeeded);
    EXPECT_EQ(profile.worldClock, startingClock);
    EXPECT_EQ(profile.baseConstruction.dormitoryLevel, 1U);
    ASSERT_TRUE(profile.baseConstruction.activeProject.has_value());
    EXPECT_EQ(
        profile.baseConstruction.activeProject->completionWorldMinute,
        startingClock.elapsedWorldMinutes + 30U);
    EXPECT_EQ(profile.basePopulation.bedCapacity, 10U);
    EXPECT_EQ(profile.basePopulation.ordinaryResidents, 9U);
}

TEST(RaidLifecycleTest, ManufacturingDefersAcrossRaidAndSettlesOrRollsBackSafely)
{
    ProfileState profile = makeNewAlphaProfile(
        "raid-manufacturing-boundary",
        publishedContentRegistry());
    for (const ItemDefinitionId &definitionId : {
             ItemDefinitionId{"item.loot.scrap_parts"},
             ItemDefinitionId{"item.loot.electronics"}})
    {
        const ItemDefinition &definition =
            publishedContentRegistry().item(definitionId);
        const auto origin = findFirstProfileFit(
            profile,
            publishedContentRegistry(),
            ProfileContainerId::stash(),
            definition,
            ItemOrientation::Degrees0);
        ASSERT_TRUE(origin.has_value());
        profile.assets.create(
            definition,
            StoredAssetLocation{ProfileContainerId::stash(), *origin});
    }
    const BaseManufacturingReceipt started = executeStartBaseManufacturing(
        profile,
        publishedContentRegistry(),
        StartBaseManufacturingCommand{
            BaseManufacturingRecipeDefinitionId{
                "base_manufacturing.weapon_maintenance_kit"}},
        CommandContext{profile.revision, "raid-start-manufacturing"});
    ASSERT_TRUE(started.succeeded) << started.message;
    static_cast<void>(advanceWorldClock(profile.worldClock, 330U));
    const WorldClockState preRaidClock = profile.worldClock;

    ASSERT_TRUE(deploy(profile).succeeded);
    ASSERT_TRUE(profile.pendingRaid.has_value());
    EXPECT_TRUE(profile.baseManufacturing.activeOrder.has_value());
    EXPECT_FALSE(profile.baseManufacturing.activeOrder->outputReady);

    ProfileState rollback = profile;
    ASSERT_TRUE(rollbackPendingRaidToBase(
        rollback, publishedContentRegistry()).succeeded);
    EXPECT_EQ(rollback.worldClock, preRaidClock);
    ASSERT_TRUE(rollback.baseManufacturing.activeOrder.has_value());
    EXPECT_FALSE(rollback.baseManufacturing.activeOrder->outputReady);

    const RaidSettlementReceipt settled = settlePendingRaid(
        profile,
        publishedContentRegistry(),
        profile.pendingRaid->settlementId,
        RaidResultOutcome::Extracted);
    ASSERT_TRUE(settled.succeeded) << settled.message;
    EXPECT_FALSE(profile.baseManufacturing.activeOrder.has_value());
    const AssetRecord *output = profile.assets.find(*started.outputAssetId);
    ASSERT_NE(output, nullptr);
    EXPECT_TRUE(std::holds_alternative<StoredAssetLocation>(output->location));
}

TEST(RaidLifecycleTest, CommittedMapRescueIsNotOfferedAgain)
{
    ProfileState profile = makeNewAlphaProfile(
        "rescue-not-repeated", publishedContentRegistry());
    profile.committedRescues.insert(
        RescueDefinitionId{"rescue.ordinary.greyline_depot"});

    ASSERT_TRUE(deploy(profile).succeeded);
    ASSERT_TRUE(profile.pendingRaid.has_value());
    EXPECT_FALSE(profile.pendingRaid->rescue.has_value());
}

TEST(RaidLifecycleTest, SecuredRescueSurvivesFailedRaidSettlementExactlyOnce)
{
    ProfileState profile = makeNewAlphaProfile(
        "rescue-failed-raid", publishedContentRegistry());
    ASSERT_TRUE(deploy(profile).succeeded);
    ASSERT_TRUE(profile.pendingRaid.has_value());
    ASSERT_TRUE(profile.pendingRaid->rescue.has_value());
    const RaidRescueSnapshot rescue = *profile.pendingRaid->rescue;
    profile.pendingRaid->rescue->secured = true;
    const OrdinarySurvivorAdmissionReceipt admitted =
        executeOrdinarySurvivorAdmission(
            profile,
            publishedContentRegistry(),
            OrdinarySurvivorAdmissionCommand{
                rescue.definitionId,
                rescue.ordinaryResidentCount},
            CommandContext{profile.revision, "rescue-before-death"});
    ASSERT_TRUE(admitted.succeeded) << admitted.message;
    EXPECT_EQ(profile.basePopulation.ordinaryResidents, 9U);

    const RaidSettlementReceipt settlement = settlePendingRaid(
        profile,
        publishedContentRegistry(),
        "settlement-alpha-test",
        RaidResultOutcome::PlayerDead);

    ASSERT_TRUE(settlement.succeeded) << settlement.message;
    EXPECT_EQ(profile.basePopulation.ordinaryResidents, 9U);
    ASSERT_TRUE(profile.lastRaidResult.has_value());
    EXPECT_EQ(profile.lastRaidResult->rescuedOrdinaryResidents, 1U);
    EXPECT_TRUE(profile.committedRescues.contains(rescue.definitionId));
}

TEST(RaidLifecycleTest, AshworksSettlementReportsAndKeepsInjuredResident)
{
    ProfileState profile = makeNewAlphaProfile(
        "rescue-injured-settlement", publishedContentRegistry());
    ASSERT_TRUE(deploy(
        profile,
        77231U,
        MapDefinitionId{"map.raid.industrial"}).succeeded);
    ASSERT_TRUE(profile.pendingRaid.has_value());
    ASSERT_TRUE(profile.pendingRaid->rescue.has_value());
    const RaidRescueSnapshot rescue = *profile.pendingRaid->rescue;
    ASSERT_EQ(rescue.injuredResidentCount, 1U);
    profile.pendingRaid->rescue->secured = true;
    ASSERT_TRUE(executeOrdinarySurvivorAdmission(
        profile,
        publishedContentRegistry(),
        OrdinarySurvivorAdmissionCommand{
            rescue.definitionId,
            rescue.ordinaryResidentCount,
            rescue.injuredResidentCount},
        CommandContext{profile.revision, "secure-injured-resident"})
                    .succeeded);

    const RaidSettlementReceipt settlement = settlePendingRaid(
        profile,
        publishedContentRegistry(),
        profile.pendingRaid->settlementId,
        RaidResultOutcome::Extracted);

    ASSERT_TRUE(settlement.succeeded) << settlement.message;
    EXPECT_EQ(profile.basePopulation.injuredResidents, 1U);
    ASSERT_TRUE(profile.lastRaidResult.has_value());
    EXPECT_EQ(profile.lastRaidResult->rescuedOrdinaryResidents, 1U);
    EXPECT_EQ(profile.lastRaidResult->rescuedInjuredResidents, 1U);
}

TEST(RaidLifecycleTest, SettlementUsesNormalOrFailureTravelExactlyOnce)
{
    for (const auto [outcome, expectedTravel] :
         {std::pair{RaidResultOutcome::Extracted, 45U},
          std::pair{RaidResultOutcome::ActiveQuit, 45U},
          std::pair{RaidResultOutcome::PlayerDead, 90U}})
    {
        ProfileState profile = makeNewAlphaProfile(
            "travel-settlement-" + std::to_string(expectedTravel) + "-" +
                std::to_string(static_cast<int>(outcome)),
            publishedContentRegistry());
        const std::uint64_t startingMinute =
            profile.worldClock.elapsedWorldMinutes;
        ASSERT_TRUE(deploy(profile).succeeded);

        const RaidSettlementReceipt settled = settlePendingRaid(
            profile,
            publishedContentRegistry(),
            "settlement-alpha-test",
            outcome);

        ASSERT_TRUE(settled.succeeded) << settled.message;
        ASSERT_TRUE(profile.lastRaidResult.has_value());
        EXPECT_EQ(profile.lastRaidResult->travelMinutesApplied,
                  expectedTravel);
        EXPECT_EQ(profile.worldClock.elapsedWorldMinutes,
                  startingMinute + 45U + expectedTravel);
        const std::uint64_t fingerprint = profileStateFingerprint(profile);
        const RaidSettlementReceipt repeated = settlePendingRaid(
            profile,
            publishedContentRegistry(),
            "settlement-alpha-test",
            outcome);
        EXPECT_TRUE(repeated.succeeded);
        EXPECT_TRUE(repeated.alreadyCommitted);
        EXPECT_EQ(profileStateFingerprint(profile), fingerprint);
    }
}

TEST(RaidLifecycleTest, AbnormalExitMustRollbackWithoutMutation)
{
    ProfileState profile = makeNewAlphaProfile(
        "travel-abnormal-rollback", publishedContentRegistry());
    ASSERT_TRUE(deploy(profile).succeeded);
    const std::uint64_t fingerprint = profileStateFingerprint(profile);

    const RaidSettlementReceipt rejected = settlePendingRaid(
        profile,
        publishedContentRegistry(),
        "settlement-alpha-test",
        RaidResultOutcome::AbnormalQuit);

    EXPECT_FALSE(rejected.succeeded);
    EXPECT_EQ(rejected.error, RaidLifecycleError::InvalidCommand);
    EXPECT_EQ(profileStateFingerprint(profile), fingerprint);
    ASSERT_TRUE(rollbackPendingRaidToBase(
        profile, publishedContentRegistry()).succeeded);
    EXPECT_EQ(profile.worldClock, WorldClockState{});
}

TEST(RaidLifecycleTest, RollbackRestoresPriorityAcrossCycleBoundary)
{
    ProfileState profile = makeNewAlphaProfile(
        "priority-cycle-rollback", publishedContentRegistry());
    profile.worldClock.elapsedWorldMinutes = 7630U;
    static_cast<void>(synchronizeBaseDailySystemsThrough(
        profile, publishedContentRegistry()));
    const BasePriorityState startingPriority = profile.basePriority;

    ASSERT_TRUE(deploy(
        profile,
        77231,
        MapDefinitionId{"map.raid.riverside"}).succeeded);
    EXPECT_EQ(profile.basePriority.cycleIndex, 1U);
    EXPECT_NE(profile.basePriority, startingPriority);

    ASSERT_TRUE(rollbackPendingRaidToBase(
        profile, publishedContentRegistry()).succeeded);
    EXPECT_EQ(profile.worldClock.elapsedWorldMinutes, 7630U);
    EXPECT_EQ(profile.basePriority, startingPriority);
}

TEST(RaidLifecycleTest, TravelAcrossMidnightResolvesDailyNeedOnce)
{
    ProfileState profile = makeNewAlphaProfile(
        "travel-midnight", publishedContentRegistry());
    profile.worldClock.elapsedWorldMinutes = 23U * 60U + 30U;
    profile.basePopulation = BasePopulationState{12, 10};

    ASSERT_TRUE(deploy(profile).succeeded);

    EXPECT_EQ(profile.worldClock.elapsedWorldMinutes,
              kWorldMinutesPerDay + 15U);
    EXPECT_EQ(profile.baseResources.resolvedDemandCycleCount, 1U);
    EXPECT_EQ(profile.baseResources.pool,
              (BaseResourceBundle{28, 34, 35, 36}));
    ASSERT_TRUE(settlePendingRaid(
        profile,
        publishedContentRegistry(),
        "settlement-alpha-test",
        RaidResultOutcome::Extracted).succeeded);
    EXPECT_EQ(profile.baseResources.resolvedDemandCycleCount, 1U);
    EXPECT_EQ(profile.baseResources.pool,
              (BaseResourceBundle{28, 34, 35, 36}));
}

TEST(RaidLifecycleTest, EveryPublishedRaidMapCreatesItsOwnDeterministicSnapshot)
{
    for (const MapDefinition &map : publishedContentRegistry().maps())
    {
        ProfileState first = makeNewAlphaProfile(
            "multi-map-first", publishedContentRegistry());
        ProfileState second = first;
        second.profileId = "multi-map-second";
        second.baseCommunityEvent = {};
        static_cast<void>(synchronizeBaseCommunityEventThrough(
            second,
            publishedContentRegistry()));

        ASSERT_TRUE(deploy(first, 77231, map.id).succeeded) << map.id.value();
        ASSERT_TRUE(deploy(second, 77231, map.id).succeeded) << map.id.value();
        ASSERT_TRUE(first.pendingRaid.has_value());
        ASSERT_TRUE(second.pendingRaid.has_value());
        EXPECT_EQ(first.pendingRaid->mapDefinitionId, map.id);
        EXPECT_EQ(first.pendingRaid->spawnExtractionPairId,
                  second.pendingRaid->spawnExtractionPairId);
        EXPECT_EQ(first.pendingRaid->enemyDeploymentId,
                  second.pendingRaid->enemyDeploymentId);
        EXPECT_EQ(first.pendingRaid->spatialLayout,
                  second.pendingRaid->spatialLayout);
        EXPECT_NE(first.pendingRaid->spatialLayout.layoutHash, 0U);
        ASSERT_EQ(first.pendingRaid->loot.size(), second.pendingRaid->loot.size());
        for (std::size_t index{}; index < first.pendingRaid->loot.size(); ++index)
        {
            EXPECT_EQ(first.pendingRaid->loot[index].assetId,
                      second.pendingRaid->loot[index].assetId);
            EXPECT_EQ(first.pendingRaid->loot[index].slotIndex,
                      second.pendingRaid->loot[index].slotIndex);
            EXPECT_FLOAT_EQ(first.pendingRaid->loot[index].position.x,
                            second.pendingRaid->loot[index].position.x);
            EXPECT_FLOAT_EQ(first.pendingRaid->loot[index].position.y,
                            second.pendingRaid->loot[index].position.y);
        }
    }
}

TEST(RaidLifecycleTest, ProceduralMapFreezesGeneratedCoverIntoSnapshot)
{
    ProfileState first = makeNewAlphaProfile(
        "procedural-map-first", publishedContentRegistry());
    ProfileState second = makeNewAlphaProfile(
        "procedural-map-second", publishedContentRegistry());
    const MapDefinitionId mapId{"map.raid.frontier_exchange"};

    ASSERT_TRUE(deploy(first, 817233U, mapId).succeeded);
    ASSERT_TRUE(deploy(second, 991827U, mapId).succeeded);
    ASSERT_TRUE(first.pendingRaid.has_value());
    ASSERT_TRUE(second.pendingRaid.has_value());
    EXPECT_FALSE(first.pendingRaid->spatialLayout.usedFallback);
    EXPECT_FALSE(second.pendingRaid->spatialLayout.usedFallback);
    EXPECT_NE(first.pendingRaid->spatialLayout.layoutHash,
              second.pendingRaid->spatialLayout.layoutHash);
    EXPECT_NE(first.pendingRaid->spatialLayout.ballisticBlockers,
              second.pendingRaid->spatialLayout.ballisticBlockers);
    EXPECT_TRUE(validateProfileState(
        first, publishedContentRegistry()).valid);
}

TEST(RaidLifecycleTest, UnknownRaidMapRejectsWithoutChangingProfile)
{
    ProfileState profile = makeNewAlphaProfile(
        "unknown-map", publishedContentRegistry());
    const std::uint64_t before = profileStateFingerprint(profile);

    const DeployReceipt receipt = deploy(
        profile, 77232, MapDefinitionId{"map.raid.unknown"});

    EXPECT_FALSE(receipt.succeeded);
    EXPECT_EQ(receipt.error, RaidLifecycleError::InvalidCommand);
    EXPECT_EQ(profileStateFingerprint(profile), before);
}

TEST(RaidLifecycleTest, OutboundClockOverflowRejectsWithoutChangingProfile)
{
    ProfileState profile = makeNewAlphaProfile(
        "travel-overflow", publishedContentRegistry());
    profile.worldClock.elapsedWorldMinutes =
        std::numeric_limits<std::uint64_t>::max() - 44U;
    profile.baseResources.resolvedDemandCycleCount =
        projectWorldClock(profile.worldClock).completedDays;
    const std::uint64_t fingerprint = profileStateFingerprint(profile);

    const DeployReceipt receipt = deploy(profile);

    EXPECT_FALSE(receipt.succeeded);
    EXPECT_EQ(receipt.error, RaidLifecycleError::RevisionOverflow);
    EXPECT_EQ(profileStateFingerprint(profile), fingerprint);
}
}

TEST(RaidLifecycleTest, DeployCreatesDeterministicFiniteSnapshot)
{
    ProfileState first = makeNewAlphaProfile(
        "raid-lifecycle-first",
        publishedContentRegistry());
    ProfileState second = first;
    second.profileId = "raid-lifecycle-second";
    equipAlphaLoadout(first);
    equipAlphaLoadout(second);

    ASSERT_TRUE(deploy(first).succeeded);
    ASSERT_TRUE(deploy(second).succeeded);
    ASSERT_TRUE(first.pendingRaid.has_value());
    ASSERT_TRUE(second.pendingRaid.has_value());
    EXPECT_EQ(first.pendingRaid->spawnExtractionPairId,
              second.pendingRaid->spawnExtractionPairId);
    EXPECT_EQ(first.pendingRaid->enemyDeploymentId,
              second.pendingRaid->enemyDeploymentId);
    EXPECT_EQ(first.pendingRaid->loot.size(), second.pendingRaid->loot.size());
    const auto regularLootCount = [](const PendingRaidSnapshot &raid)
    {
        return static_cast<std::size_t>(
            std::count_if(raid.loot.begin(),
                          raid.loot.end(),
                          [](const RaidLootSnapshot &loot)
                          { return !loot.requiresHighRisk; }));
    };
    EXPECT_GE(regularLootCount(*first.pendingRaid), 6U);
    EXPECT_LE(regularLootCount(*first.pendingRaid), 9U);
    EXPECT_EQ(first.pendingRaid->loot.size() -
                  regularLootCount(*first.pendingRaid),
              2U);
    EXPECT_GE(first.pendingRaid->enemies.size(), 4U);
    EXPECT_LE(first.pendingRaid->enemies.size(), 6U);
    EXPECT_TRUE(validateProfileState(first, publishedContentRegistry()).valid);
}

TEST(RaidLifecycleTest, DeploySnapshotTracksAllThreeWeaponRoots)
{
    ProfileState profile = makeNewAlphaProfile(
        "raid-lifecycle-multi-weapon",
        publishedContentRegistry());
    equipAlphaLoadout(profile);
    const ItemDefinition &rifleDefinition = publishedContentRegistry().item(
        alpha_content::rifle);
    const auto origin = findFirstProfileFit(
        profile,
        publishedContentRegistry(),
        ProfileContainerId::stash(),
        rifleDefinition,
        ItemOrientation::Degrees0,
        std::nullopt);
    ASSERT_TRUE(origin.has_value());
    const AssetInstanceId secondRifle = profile.assets.create(
        rifleDefinition,
        StoredAssetLocation{ProfileContainerId::stash(), *origin});
    ASSERT_TRUE(executeInventory(
        profile,
        publishedContentRegistry(),
        InventoryEquipCommand{
            secondRifle, EquipmentSlotKind::SecondaryWeapon},
        CommandContext{profile.revision, "equip-second-rifle"}).succeeded);
    const AssetInstanceId primary = *equippedAsset(
        profile, EquipmentSlotKind::PrimaryWeapon);
    const AssetInstanceId sidearm = *equippedAsset(
        profile, EquipmentSlotKind::Sidearm);

    ASSERT_TRUE(deploy(profile, 77125).succeeded);
    ASSERT_TRUE(profile.pendingRaid.has_value());
    const auto &roots = profile.pendingRaid->carriedRootAssetIds;
    EXPECT_NE(std::find(roots.begin(), roots.end(), primary), roots.end());
    EXPECT_NE(std::find(roots.begin(), roots.end(), secondRifle), roots.end());
    EXPECT_NE(std::find(roots.begin(), roots.end(), sidearm), roots.end());

    ASSERT_TRUE(rollbackPendingRaidToBase(
        profile, publishedContentRegistry()).succeeded);
    EXPECT_EQ(
        equippedAsset(profile, EquipmentSlotKind::PrimaryWeapon), primary);
    EXPECT_EQ(
        equippedAsset(profile, EquipmentSlotKind::SecondaryWeapon),
        secondRifle);
    EXPECT_EQ(equippedAsset(profile, EquipmentSlotKind::Sidearm), sidearm);
}

TEST(RaidLifecycleTest, DeployedRootMayMoveWithinCarriedOwnershipTree)
{
    ProfileState profile = makeNewAlphaProfile(
        "raid-lifecycle-carried-move",
        publishedContentRegistry());
    equipAlphaLoadout(profile);
    const AssetInstanceId rifle = *equippedAsset(
        profile, EquipmentSlotKind::PrimaryWeapon);
    const AssetInstanceId backpack = *equippedAsset(
        profile, EquipmentSlotKind::Backpack);
    ASSERT_TRUE(deploy(profile, 77126).succeeded);

    const ItemDefinition &rifleDefinition =
        publishedContentRegistry().item(alpha_content::rifle);
    const ProfileContainerId backpackGrid =
        ProfileContainerId::compartment(backpack, 0);
    const auto fit = findFirstProfileFit(
        profile,
        publishedContentRegistry(),
        backpackGrid,
        rifleDefinition,
        ItemOrientation::Degrees0,
        rifle);
    ASSERT_TRUE(fit.has_value());

    const InventoryReceipt moved = executeInventory(
        profile,
        publishedContentRegistry(),
        InventoryMoveCommand{
            rifle,
            0,
            StoredAssetLocation{backpackGrid, *fit},
            ItemOrientation::Degrees0},
        CommandContext{profile.revision, "raid-store-equipped-rifle"});
    ASSERT_TRUE(moved.succeeded) << moved.message;
    EXPECT_TRUE(assetIsCarried(profile, rifle));
    EXPECT_TRUE(validateProfileState(
        profile, publishedContentRegistry()).valid);

    const InventoryReceipt reequipped = executeInventory(
        profile,
        publishedContentRegistry(),
        InventoryEquipCommand{
            rifle, EquipmentSlotKind::SecondaryWeapon},
        CommandContext{profile.revision, "raid-reequip-rifle"});
    ASSERT_TRUE(reequipped.succeeded) << reequipped.message;
    EXPECT_EQ(
        equippedAsset(profile, EquipmentSlotKind::SecondaryWeapon),
        rifle);
}

TEST(RaidLifecycleTest, ExtractionRetainsCarriedAndPickedAssetsExactlyOnce)
{
    ProfileState profile = makeNewAlphaProfile(
        "raid-lifecycle-success",
        publishedContentRegistry());
    equipAlphaLoadout(profile);
    ASSERT_TRUE(deploy(profile).succeeded);
    ASSERT_TRUE(profile.pendingRaid.has_value());
    const AssetInstanceId loot = profile.pendingRaid->loot.front().assetId;
    ASSERT_TRUE(pickupObservedRaidLoot(
        profile,
        publishedContentRegistry(),
        loot,
        CommandContext{profile.revision, "pickup-first-loot"}).succeeded);
    ASSERT_TRUE(assetIsCarried(profile, loot));
    const AssetLocation locationBeforeSettlement =
        profile.assets.find(loot)->location;
    std::map<AssetInstanceId, AssetLocation> carriedLocations;
    for (const auto &[id, asset] : profile.assets.records())
    {
        if (assetIsCarried(profile, id))
        {
            carriedLocations.emplace(id, asset.location);
        }
    }
    profile.medicalStatus = MedicalStatusState{
        BleedingSeverity::Heavy, 0, 400, 0, 18000};

    const RaidSettlementReceipt settled = settlePendingRaid(
        profile,
        publishedContentRegistry(),
        "settlement-alpha-test",
        RaidResultOutcome::Extracted);
    ASSERT_TRUE(settled.succeeded) << settled.message;
    EXPECT_FALSE(profile.pendingRaid.has_value());
    EXPECT_NE(profile.assets.find(loot), nullptr);
    EXPECT_EQ(
        profile.assets.find(loot)->location,
        locationBeforeSettlement);
    EXPECT_TRUE(assetIsCarried(profile, loot));
    for (const auto &[id, expectedLocation] : carriedLocations)
    {
        ASSERT_NE(profile.assets.find(id), nullptr);
        EXPECT_EQ(profile.assets.find(id)->location, expectedLocation);
    }
    EXPECT_TRUE(assetsInContainer(
        profile, ProfileContainerId::baseIntake()).empty());
    EXPECT_EQ(
        profile.baseResources.pool,
        (BaseResourceBundle{40, 40, 40, 40}));
    EXPECT_EQ(profile.baseResources.resolvedDemandCycleCount, 0U);
    EXPECT_EQ(profile.medicalStatus.bleeding, BleedingSeverity::Heavy);
    const std::uint64_t fingerprint = profileStateFingerprint(profile);

    const RaidSettlementReceipt repeated = settlePendingRaid(
        profile,
        publishedContentRegistry(),
        "settlement-alpha-test",
        RaidResultOutcome::Extracted);
    EXPECT_TRUE(repeated.succeeded);
    EXPECT_TRUE(repeated.alreadyCommitted);
    EXPECT_EQ(profileStateFingerprint(profile), fingerprint);
}

TEST(RaidLifecycleTest, PickupMayMergeAwayHistoricalSnapshotAsset)
{
    ProfileState profile = makeNewAlphaProfile(
        "raid-lifecycle-merge-loot",
        publishedContentRegistry());
    equipAlphaLoadout(profile);
    const AssetInstanceId backpack = *equippedAsset(
        profile,
        EquipmentSlotKind::Backpack);
    const AssetInstanceId ammunition =
        firstAsset(profile, alpha_content::ammunition);
    profile.assets.findMutable(ammunition)->quantity = 55;
    ASSERT_TRUE(executeInventory(
        profile,
        publishedContentRegistry(),
        InventoryMoveCommand{
            ammunition,
            0,
            StoredAssetLocation{
                ProfileContainerId::compartment(backpack, 0),
                GridPosition{0, 0}},
            ItemOrientation::Degrees0},
        CommandContext{profile.revision, "store-ammunition"}).succeeded);
    ASSERT_TRUE(deploy(profile, 8821).succeeded);

    const AssetInstanceId loot = profile.pendingRaid->loot.front().assetId;
    AssetRecord *lootAsset = profile.assets.findMutable(loot);
    ASSERT_NE(lootAsset, nullptr);
    lootAsset->definitionId = alpha_content::ammunition;
    lootAsset->quantity = 5;
    lootAsset->reliefBatchId.reset();
    profile.pendingRaid->loot.front().definitionId =
        alpha_content::ammunition;
    profile.pendingRaid->loot.front().quantity = 5;
    ASSERT_TRUE(validateProfileState(
        profile,
        publishedContentRegistry()).valid);

    const InventoryReceipt pickedUp = pickupObservedRaidLoot(
        profile,
        publishedContentRegistry(),
        loot,
        CommandContext{profile.revision, "merge-picked-ammunition"});

    ASSERT_TRUE(pickedUp.succeeded) << pickedUp.message;
    EXPECT_EQ(profile.assets.find(ammunition)->quantity, 60U);
    EXPECT_EQ(profile.assets.find(loot), nullptr);
    EXPECT_TRUE(validateProfileState(
        profile,
        publishedContentRegistry()).valid);

    const RaidSettlementReceipt settled = settlePendingRaid(
        profile,
        publishedContentRegistry(),
        "settlement-alpha-test",
        RaidResultOutcome::Extracted);
    ASSERT_TRUE(settled.succeeded) << settled.message;
    EXPECT_EQ(profile.assets.find(ammunition)->quantity, 60U);
    EXPECT_EQ(
        std::get<StoredAssetLocation>(
            profile.assets.find(ammunition)->location).container,
        ProfileContainerId::compartment(backpack, 0));
    EXPECT_TRUE(assetsInContainer(
        profile, ProfileContainerId::baseIntake()).empty());
}

TEST(RaidLifecycleTest, RejectedPickupRestoresFrozenLootMarker)
{
    ProfileState profile = makeNewAlphaProfile(
        "raid-lifecycle-rejected-pickup",
        publishedContentRegistry());
    equipAlphaLoadout(profile);
    ASSERT_TRUE(deploy(profile, 8822).succeeded);
    ASSERT_TRUE(profile.pendingRaid.has_value());
    const AssetInstanceId loot = profile.pendingRaid->loot.front().assetId;
    const std::uint64_t before = profileStateFingerprint(profile);

    const InventoryReceipt rejected = pickupObservedRaidLoot(
        profile,
        publishedContentRegistry(),
        loot,
        CommandContext{profile.revision + 1U, "stale-pickup"});

    EXPECT_FALSE(rejected.succeeded);
    EXPECT_EQ(rejected.error, DomainErrorCode::StaleRevision);
    EXPECT_EQ(profileStateFingerprint(profile), before);
    EXPECT_FALSE(profile.pendingRaid->loot.front().collected);
    EXPECT_TRUE(validateProfileState(
        profile, publishedContentRegistry()).valid);
}

TEST(RaidLifecycleTest, DeathTransfersCarriedAssetsToLostRecordAndResetsHealth)
{
    ProfileState profile = makeNewAlphaProfile(
        "raid-lifecycle-failure",
        publishedContentRegistry());
    equipAlphaLoadout(profile);
    profile.currentHealth = 25;
    profile.medicalStatus = MedicalStatusState{
        BleedingSeverity::Light, 22000, 700, 0, 16000};
    ASSERT_TRUE(deploy(profile, 4471).succeeded);

    const RaidSettlementReceipt settled = settlePendingRaid(
        profile,
        publishedContentRegistry(),
        "settlement-alpha-test",
        RaidResultOutcome::PlayerDead);
    ASSERT_TRUE(settled.succeeded) << settled.message;
    EXPECT_FALSE(profile.pendingRaid.has_value());
    EXPECT_EQ(profile.currentHealth, 100);
    EXPECT_EQ(profile.medicalStatus, MedicalStatusState{});
    EXPECT_FALSE(equippedAsset(
        profile,
        EquipmentSlotKind::PrimaryWeapon).has_value());
    EXPECT_FALSE(equippedAsset(
        profile,
        EquipmentSlotKind::Sidearm).has_value());
    EXPECT_FALSE(equippedAsset(
        profile,
        EquipmentSlotKind::ChestRig).has_value());
    EXPECT_FALSE(equippedAsset(
        profile,
        EquipmentSlotKind::Backpack).has_value());
    EXPECT_FALSE(equippedAsset(
        profile,
        EquipmentSlotKind::Helmet).has_value());
    EXPECT_FALSE(equippedAsset(
        profile,
        EquipmentSlotKind::BodyArmor).has_value());
    ASSERT_EQ(profile.lostRaidRecords.size(), 1U);
    ASSERT_TRUE(profile.lastRaidResult.has_value());
    ASSERT_TRUE(profile.lastRaidResult->lostRaidRecordId.has_value());
    EXPECT_EQ(
        *profile.lastRaidResult->lostRaidRecordId,
        "settlement-alpha-test");
    for (const auto &[id, asset] : profile.assets.records())
    {
        static_cast<void>(id);
        EXPECT_FALSE(std::holds_alternative<RaidGroundAssetLocation>(asset.location));
    }
}

TEST(RaidLifecycleTest, OutboundGeneratorCompletionRollsBackWithoutDuplicateThreat)
{
    const auto &content = publishedContentRegistry();
    ProfileState profile = makeNewAlphaProfile("raid-generator-rollback", content);
    profile.baseConstruction.materialUnits = 6U;
    const auto start = executeStartBaseConstruction(profile, content, {kBaseGeneratorProjectId},
        {profile.revision, "generator-before-deployment"});
    ASSERT_TRUE(start.succeeded) << start.message;
    const auto startingProject = profile.baseConstruction.activeProject;
    static_cast<void>(advanceWorldClock(profile.worldClock, 479U));
    const auto startClock = profile.worldClock;
    const auto startThreat = profile.baseSiege.siteThreatUnits;

    const MapDefinitionId hospital{"map.raid.hospital_district"};
    const auto outbound = executeDeploy(profile, content,
        {"generator-raid-a", "generator-settlement-a", 9001U, hospital},
        {profile.revision, "generator-deploy-a"});
    ASSERT_TRUE(outbound.succeeded) << outbound.message;
    ASSERT_TRUE(profile.pendingRaid);
    EXPECT_EQ(profile.baseConstruction.facilities.at(kBaseGeneratorFacilityId),
              BaseConstructionState::FacilityPlacement::Reserve);
    EXPECT_EQ(profile.baseSiege.siteThreatUnits, startThreat + 2U);
    EXPECT_FALSE(profile.baseConstruction.activeProject);
    EXPECT_FALSE(profile.pendingRaid->travel.startingBaseConstruction.facilities.contains(kBaseGeneratorFacilityId));

    const auto rollback = rollbackPendingRaidToBase(profile, content);
    ASSERT_TRUE(rollback.succeeded) << rollback.message;
    EXPECT_EQ(profile.worldClock, startClock);
    EXPECT_EQ(profile.baseSiege.siteThreatUnits, startThreat);
    EXPECT_EQ(profile.baseConstruction.activeProject, startingProject);
    EXPECT_FALSE(baseFacilityOwned(profile, kBaseGeneratorFacilityId));
    for (const auto &[site, placements] : profile.baseFacilityLayout.placements)
    {
        static_cast<void>(site);
        EXPECT_FALSE(placements.contains(kBaseGeneratorFacilityId));
    }

    const auto retried = executeDeploy(profile, content,
        {"generator-raid-b", "generator-settlement-b", 9001U, hospital},
        {profile.revision, "generator-deploy-b"});
    ASSERT_TRUE(retried.succeeded) << retried.message;
    EXPECT_EQ(profile.baseConstruction.facilities.at(kBaseGeneratorFacilityId),
              BaseConstructionState::FacilityPlacement::Reserve);
    EXPECT_EQ(profile.baseSiege.siteThreatUnits, startThreat + 2U);
}

TEST(RaidLifecycleTest, LegacyPendingRaidRollbackKeepsEntryLoadout)
{
    ProfileState profile = makeNewAlphaProfile(
        "raid-lifecycle-rollback",
        publishedContentRegistry());
    equipAlphaLoadout(profile);
    const auto rifle = equippedAsset(
        profile, EquipmentSlotKind::PrimaryWeapon);
    ASSERT_TRUE(rifle.has_value());
    profile.currentHealth = 70;
    profile.medicalStatus = MedicalStatusState{
        BleedingSeverity::Light, 31000, 900, 0, 17000};
    const MedicalStatusState entryMedical = profile.medicalStatus;
    ASSERT_TRUE(deploy(profile, 4481).succeeded);
    ASSERT_TRUE(profile.pendingRaid.has_value());
    const std::vector<RaidLootSnapshot> generatedLoot =
        profile.pendingRaid->loot;

    const RaidRollbackReceipt rolledBack = rollbackPendingRaidToBase(
        profile,
        publishedContentRegistry());

    ASSERT_TRUE(rolledBack.succeeded) << rolledBack.message;
    EXPECT_FALSE(profile.pendingRaid.has_value());
    EXPECT_EQ(profile.currentHealth, 70);
    EXPECT_EQ(profile.medicalStatus, entryMedical);
    EXPECT_EQ(equippedAsset(
        profile, EquipmentSlotKind::PrimaryWeapon), rifle);
    EXPECT_FALSE(profile.lastRaidResult.has_value());
    for (const RaidLootSnapshot &loot : generatedLoot)
    {
        EXPECT_EQ(profile.assets.find(loot.assetId), nullptr);
    }
    EXPECT_TRUE(validateProfileState(
        profile, publishedContentRegistry()).valid);
}

TEST(RaidLifecycleTest, LegacyUnassignedReturnsDoNotBlockDeploy)
{
    ProfileState profile = makeNewAlphaProfile(
        "raid-lifecycle-allocation-gate",
        publishedContentRegistry());
    const ItemDefinition &definition = publishedContentRegistry().item(
        alpha_content::lootCola);
    static_cast<void>(profile.assets.create(
        definition,
        StoredAssetLocation{
            ProfileContainerId::baseIntake(), GridPosition{0, 0}},
        1));
    const DeployReceipt receipt = deploy(profile, 9901);

    ASSERT_TRUE(receipt.succeeded) << receipt.message;
    EXPECT_TRUE(profile.pendingRaid.has_value());
    EXPECT_EQ(
        assetsInContainer(
            profile, ProfileContainerId::baseIntake()).size(),
        1U);
}

TEST(RaidLifecycleTest, ArmorBlueprintOnlyReplacesFirstSelectedResourceRoll)
{
    const auto content = contentBeforeThrownIllumination();
    const auto previous = contentBeforeArmorReadiness();
    const auto &map = content.map(kArmorRepairBlueprintMapId);
    for (const auto seed : {1U, 3U, 6U, 10U, 17U, 24U, 33U, 128U})
    {
        SCOPED_TRACE(seed);
        auto old = makeNewAlphaProfile("armor-blueprint-seed", previous);
        auto current = makeNewAlphaProfile("armor-blueprint-seed", content);
        const DeployCommand command{"armor-blueprint-raid", "armor-blueprint-return", seed, map.id};
        const auto oldResult = executeDeploy(old, previous, command, {old.revision, "armor-old-deploy"});
        const auto result = executeDeploy(current, content, command, {current.revision, "armor-deploy"});
        ASSERT_TRUE(oldResult.succeeded) << oldResult.message;
        ASSERT_TRUE(result.succeeded) << result.message;
        const auto &oldRaid = *old.pendingRaid;
        const auto &raid = *current.pendingRaid;
        EXPECT_TRUE(validateProfileState(old, content).valid);
        EXPECT_EQ(raid.spatialLayout, oldRaid.spatialLayout);
        EXPECT_EQ(raid.enemies, oldRaid.enemies);
        EXPECT_EQ(current.assets.nextAssetId(), old.assets.nextAssetId());
        auto expected = oldRaid.loot;
        const auto source = std::find_if(expected.begin(), expected.end(), [&](const auto &loot) {
            return loot.slotIndex < map.raidLootSlots.size() &&
                map.raidLootSlots[loot.slotIndex].route == "resource";
        });
        ASSERT_NE(source, expected.end());
        source->definitionId = kArmorRepairBlueprintId;
        source->quantity = 1U;
        EXPECT_EQ(raid.loot, expected);
    }
}

TEST(RaidLifecycleTest, ArmorBlueprintUsesOrdinaryRollsWhenRecoverableResearchingOrUnlocked)
{
    const auto content = contentBeforeThrownIllumination();
    const auto previous = contentBeforeArmorReadiness();
    const auto &blueprint = content.item(kArmorRepairBlueprintId);
    auto control = makeNewAlphaProfile("armor-blueprint-availability", previous);
    const DeployCommand command{
        "armor-blueprint-raid", "armor-blueprint-return", 371U, kArmorRepairBlueprintMapId};
    const auto controlResult = executeDeploy(
        control, previous, command, {control.revision, "armor-control-deploy"});
    ASSERT_TRUE(controlResult.succeeded) << controlResult.message;

    for (const auto state : {"stash", "carried", "ground", "crate", "researching", "unlocked"})
    {
        SCOPED_TRACE(state);
        auto profile = makeNewAlphaProfile("armor-blueprint-availability", content);
        const std::string_view mode{state};
        const auto site = profile.regionalOperations.technologyCore.baseSiteDefinitionId;
        const auto addStoredBlueprint = [&](ProfileContainerId container) {
            const auto fit = findFirstProfileFit(
                profile, content, container, blueprint, ItemOrientation::Degrees0);
            EXPECT_TRUE(fit);
            if (fit)
                profile.assets.create(blueprint, StoredAssetLocation{container, *fit});
        };

        if (mode == "stash" || mode == "researching")
            addStoredBlueprint(ProfileContainerId::stash());
        if (mode == "researching")
        {
            profile.baseConstruction.workshopLevel = 2U;
            const auto started = executeStartBaseManufacturing(
                profile, content, {kArmorRepairResearchId}, {profile.revision, "armor-research"});
            ASSERT_TRUE(started.succeeded) << started.message;
        }
        if (mode == "carried")
        {
            const auto bag = profile.assets.create(
                content.item(alpha_content::backpack), EquippedAssetLocation{EquipmentSlotKind::Backpack});
            addStoredBlueprint(ProfileContainerId::compartment(bag, 0));
        }
        if (mode == "ground")
            profile.assets.create(blueprint, BaseGroundAssetLocation{site, {1000.0F, 1000.0F}});
        if (mode == "crate")
        {
            const auto crate = profile.assets.create(
                content.item(ItemDefinitionId{"item.container.base_storage_crate"}),
                BaseGroundAssetLocation{site, {1000.0F, 1000.0F}});
            addStoredBlueprint(ProfileContainerId::compartment(crate, 0));
        }
        if (mode == "unlocked")
            profile.baseManufacturing.armorRepairRecipeUnlocked = true;

        const auto result = executeDeploy(
            profile, content, command, {profile.revision, "armor-availability-deploy"});
        ASSERT_TRUE(result.succeeded) << result.message;
        const auto &loot = profile.pendingRaid->loot;
        ASSERT_EQ(loot.size(), control.pendingRaid->loot.size());
        for (std::size_t index = 0; index < loot.size(); ++index)
        {
            auto expected = control.pendingRaid->loot[index];
            expected.assetId = loot[index].assetId;
            EXPECT_EQ(loot[index], expected);
        }
    }
}

TEST(RaidLifecycleTest, ArmorBlueprintCanBeFoundAgainAfterDeath)
{
    const auto &content = publishedContentRegistry();
    auto profile = makeNewAlphaProfile("armor-blueprint-loss", content);
    equipAlphaLoadout(profile);
    const auto first = deploy(profile, 161U, kArmorRepairBlueprintMapId);
    ASSERT_TRUE(first.succeeded) << first.message;
    const auto &loot = profile.pendingRaid->loot;
    const auto drop = std::find_if(loot.begin(), loot.end(),
        [](const auto &entry) { return entry.definitionId == kArmorRepairBlueprintId; });
    ASSERT_NE(drop, loot.end());
    const auto lostId = drop->assetId;
    const auto picked = pickupObservedRaidLoot(
        profile, content, lostId, {profile.revision, "armor-pickup"});
    ASSERT_TRUE(picked.succeeded) << picked.message;
    const auto dead = settlePendingRaid(
        profile, content, "settlement-alpha-test", RaidResultOutcome::PlayerDead);
    ASSERT_TRUE(dead.succeeded) << dead.message;
    ASSERT_TRUE(profile.lastRaidResult->lostRaidRecordId);
    ASSERT_NE(profile.assets.find(lostId), nullptr);
    EXPECT_FALSE(assetIsBaseAccessible(profile, lostId));

    auto recovery = profile;
    const auto recoveryResult = executeDeploy(recovery, content,
        {"armor-recovery", "armor-recovery-return", 161U, kArmorRepairBlueprintMapId, {},
            profile.lastRaidResult->lostRaidRecordId},
        {recovery.revision, "armor-self-recovery"});
    ASSERT_TRUE(recoveryResult.succeeded) << recoveryResult.message;
    EXPECT_TRUE(std::none_of(recovery.pendingRaid->loot.begin(), recovery.pendingRaid->loot.end(),
        [](const auto &entry) { return entry.definitionId == kArmorRepairBlueprintId; }));

    const auto next = executeDeploy(profile, content,
        {"armor-next-raid", "armor-next-return", 161U, kArmorRepairBlueprintMapId},
        {profile.revision, "armor-next-deploy"});
    ASSERT_TRUE(next.succeeded) << next.message;
    const auto &nextLoot = profile.pendingRaid->loot;
    const auto replacement = std::find_if(nextLoot.begin(), nextLoot.end(),
        [](const auto &entry) { return entry.definitionId == kArmorRepairBlueprintId; });
    ASSERT_NE(replacement, nextLoot.end());
    EXPECT_NE(replacement->assetId, lostId);
}

TEST(RaidLifecycleTest, ArmorBlueprintIsExcludedFromCatalogGrantsAndTrade)
{
    const auto &content = publishedContentRegistry();
    auto profile = makeNewPublishedProfile("armor-blueprint-catalog", content);
    ASSERT_TRUE(grantDeveloperWarehouseCatalog(profile, content).succeeded);
    EXPECT_EQ(firstAsset(profile, kArmorRepairBlueprintId), 0U);
    auto fresh = makeNewAlphaProfile("armor-blueprint-trade", content);
    const auto &blueprint = content.item(kArmorRepairBlueprintId);
    const auto stash = ProfileContainerId::stash();
    const auto fit = findFirstProfileFit(fresh, content, stash, blueprint, ItemOrientation::Degrees0);
    ASSERT_TRUE(fit);
    const auto asset = fresh.assets.create(blueprint, StoredAssetLocation{stash, *fit});
    const auto fingerprint = profileStateFingerprint(fresh);
    EXPECT_FALSE(executeEconomy(fresh, content, PurchaseCommand{kArmorRepairBlueprintId},
        {fresh.revision, "armor-buy-blueprint"}).succeeded);
    EXPECT_FALSE(executeEconomy(fresh, content, RecycleCommand{asset},
        {fresh.revision, "armor-recycle-blueprint"}).succeeded);
    EXPECT_EQ(profileStateFingerprint(fresh), fingerprint);
}

namespace
{
class RaidFireSupportTest : public testing::Test
{
protected:
    const ContentRegistry &content = publishedContentRegistry();
    ProfileState profile = makeNewAlphaProfile("fire-support-contract", content);
    const ItemDefinitionId magazineId{"item.magazine.5_45x39_30"};
    const std::size_t combat = baseProfessionIndex(BaseResidentProfession::Combat);
    AssetInstanceId rifle{};
    AssetInstanceId spare{};
    AssetInstanceId ammunition{};
    AssetInstanceId pack{};
    StoredAssetLocation rifleOrigin{ProfileContainerId::stash(), {}};
    StoredAssetLocation spareOrigin{ProfileContainerId::stash(), {}};

    AssetInstanceId addStash(const ItemDefinitionId &id, unsigned count = 1U)
    {
        const auto &definition = content.item(id);
        const auto fits = findFirstProfileFit(profile, content, ProfileContainerId::stash(),
            definition, ItemOrientation::Degrees0);
        EXPECT_TRUE(fits);
        if (!fits)
            return 0U;
        return profile.assets.create(definition, StoredAssetLocation{ProfileContainerId::stash(), *fits}, count);
    }

    void SetUp() override
    {
        ++profile.basePopulation.ordinaryResidents;
        ++profile.basePopulation.professionResidents[combat];
        profile.committedRescues.insert(kRaidFireSupportReplacementRescueId);
        rifle = addStash(kRaidFireSupportRifleId);
        spare = addStash(magazineId);
        ammunition = addStash(kRaidFireSupportAmmunitionId, 42U);
        ASSERT_TRUE(rifle && spare && ammunition);
        rifleOrigin = std::get<StoredAssetLocation>(profile.assets.find(rifle)->location);
        spareOrigin = std::get<StoredAssetLocation>(profile.assets.find(spare)->location);
        profile.assets.findMutable(spare)->magazineRounds.assign(5U, {kRaidFireSupportAmmunitionId, std::nullopt});
        pack = profile.assets.create(content.item(ItemDefinitionId{"item.container.backpack_expedition"}),
            EquippedAssetLocation{EquipmentSlotKind::Backpack});
        ASSERT_TRUE(validateProfileState(profile, content).valid);
    }

    DeployReceipt deploySupport(ProfileState &candidate, const MapDefinitionId &map = kRaidFireSupportMapId) const
    {
        DeployCommand command{"support-raid", "support-settlement", 8847U, map};
        command.fireSupport = RaidFireSupportLoadout{rifle, spare};
        return executeDeploy(candidate, content, command, {candidate.revision, "support-deploy"});
    }

    RaidSceneContainerAccess expose()
    {
        const auto &raid = *profile.pendingRaid;
        const auto id = raid.fireSupport->containerAssetId;
        const auto space = outdoorRaidSpaceId();
        const Vec2 position = raid.playerSpawn;
        EXPECT_TRUE(revealRaidFireSupportCorpseInSimulation(profile, content, space, position));
        RaidSceneContainerAccess access{id, space, position};
        access.observation = observeAssetContractPoint(profile, space, position);
        access.currentObservation = access.observation->key();
        return access;
    }
};
}

TEST_F(RaidFireSupportTest, TreatingACompanionConsumesOneCarriedChargeAndPreservesThePlayersOwnHealth)
{
    const auto carried = ProfileContainerId::compartment(pack, 0U);
    const auto addCarried = [&](const ItemDefinitionId &id) {
        const auto &item = content.item(id);
        const auto fit = findFirstProfileFit(profile, content, carried, item, ItemOrientation::Degrees0);
        EXPECT_TRUE(fit);
        return fit ? profile.assets.create(item, StoredAssetLocation{carried, *fit}) : AssetInstanceId{};
    };
    const auto kit = addCarried(alpha_content::medkit);
    const auto bandage = addCarried(alpha_content::bandage);
    const auto stashKit = addStash(alpha_content::medkit);
    ASSERT_TRUE(kit && bandage && stashKit);
    const auto deployed = deploySupport(profile);
    ASSERT_TRUE(deployed.succeeded) << deployed.message;
    const auto charges = profile.assets.find(kit)->remainingCharges;
    const auto ownHealth = profile.currentHealth;
    const auto status = profile.medicalStatus;
    const auto loans = *profile.pendingRaid->fireSupport;
    const auto before = profileStateFingerprint(profile);
    const auto access = MedicalAccess::CarriedOnly;
    const TeammateMedicalTarget wounded{93, 100};
    EXPECT_FALSE(queryMedicalUse(profile, content, kit, access).canCommit);
    EXPECT_TRUE(queryMedicalUse(profile, content, kit, access, wounded).canCommit);
    EXPECT_FALSE(queryMedicalUse(profile, content, stashKit, access, wounded).canCommit);
    EXPECT_FALSE(queryMedicalUse(profile, content, bandage, access, wounded).canCommit);
    for (const auto target : {TeammateMedicalTarget{0, 100}, TeammateMedicalTarget{100, 100}})
        EXPECT_FALSE(executeMedicalUse(profile, content, kit, access,
            {profile.revision, "invalid-patient"}, target).succeeded);
    EXPECT_EQ(profileStateFingerprint(profile), before);
    const CommandContext command{profile.revision, "treat-wounded-teammate"};
    const auto result = executeMedicalUse(profile, content, kit, access, command, wounded);
    ASSERT_TRUE(result.succeeded && !result.idempotent) << result.message;
    EXPECT_EQ(result.healedAmount, 7);
    EXPECT_EQ(profile.currentHealth, ownHealth);
    EXPECT_EQ(profile.medicalStatus, status);
    EXPECT_EQ(profile.pendingRaid->fireSupport, loans);
    EXPECT_EQ(profile.assets.find(kit)->remainingCharges, charges - 1U);
    const auto after = profileStateFingerprint(profile);
    const auto replay = executeMedicalUse(profile, content, kit, access, command, wounded);
    EXPECT_TRUE(replay.succeeded && replay.idempotent);
    EXPECT_EQ(replay.healedAmount, 0);
    EXPECT_EQ(profileStateFingerprint(profile), after);
    static_cast<void>(expose());
    EXPECT_FALSE(executeMedicalUse(profile, content, kit, access,
        {profile.revision, "fallen-teammate"}, wounded).succeeded);
    EXPECT_EQ(profile.assets.find(kit)->remainingCharges, charges - 1U);
}

TEST_F(RaidFireSupportTest, MedicalConsolidationCannotDrawFromActivePartyLoans)
{
    const auto source = addStash(alpha_content::medkit);
    const auto target = addStash(alpha_content::medkit);
    ASSERT_TRUE(source && target);
    profile.assets.findMutable(source)->remainingCharges = 1;
    profile.assets.findMutable(target)->remainingCharges = 1;
    ASSERT_TRUE(queryMedicalConsolidation(profile, content, source, target).canCommit);
    ASSERT_TRUE(deploySupport(profile).succeeded);
    const auto loans = profile.pendingRaid->fireSupport;
    ASSERT_TRUE(loans && loans->spareMagazine);
    ASSERT_EQ(loans->rifle.assetId, rifle);
    ASSERT_EQ(loans->spareMagazine->assetId, spare);
    const auto before = profileStateFingerprint(profile);
    EXPECT_TRUE(medicalConsolidationCandidates(profile, content).empty());
    for (const auto item : {source, rifle, spare})
    {
        const auto *asset = profile.assets.find(item);
        ASSERT_NE(asset, nullptr);
        EXPECT_FALSE(executeMedicalConsolidation(profile, content, {item, target, asset->remainingCharges, 1U},
            {profile.revision, "reject-active-support-consolidation"}).succeeded);
    }
    EXPECT_EQ(profile.pendingRaid->fireSupport, loans);
    EXPECT_EQ(profileStateFingerprint(profile), before);
}

TEST_F(RaidFireSupportTest, QualificationAndAtomicDeploymentKeepLoansAndPreparationSeparate)
{
    const RaidFireSupportLoadout loadout{rifle, spare};
    auto plan = queryRaidFireSupportLoadout(profile, content, kRaidFireSupportMapId, loadout);
    EXPECT_EQ(plan.availableCombatResidents, 1U);
    const auto prepared = std::find_if(plan.spareMagazines.begin(), plan.spareMagazines.end(),
        [this](const auto &option) { return option.assetId == spare; });
    ASSERT_NE(prepared, plan.spareMagazines.end());
    EXPECT_EQ(prepared->roundCount, 5U);
    const auto balance = plan.preparationRoundCount;
    auto wrongMap = profile;
    const auto initial = profileStateFingerprint(wrongMap);
    EXPECT_FALSE(deploySupport(wrongMap, kFieldIntelligenceSourceMapId).succeeded);
    EXPECT_EQ(profileStateFingerprint(wrongMap), initial);

    auto wounded = profile;
    ++wounded.basePopulation.injuredResidents;
    ++wounded.basePopulation.injuredByProfession[combat];
    EXPECT_EQ(queryRaidFireSupportLoadout(wounded, content, kRaidFireSupportMapId).failure,
        RaidFireSupportLoadoutFailure::NoAvailableCombatResident);
    auto chambered = profile;
    chambered.assets.findMutable(rifle)->chamberedRound = MagazineRoundRecord{kRaidFireSupportAmmunitionId};
    EXPECT_EQ(queryRaidFireSupportLoadout(chambered, content, kRaidFireSupportMapId, loadout).failure,
        RaidFireSupportLoadoutFailure::InvalidRifle);
    auto mixed = profile;
    mixed.assets.findMutable(spare)->magazineRounds.front().definitionId = kExpanding545AmmunitionId;
    EXPECT_EQ(queryRaidFireSupportLoadout(mixed, content, kRaidFireSupportMapId, loadout).failure,
        RaidFireSupportLoadoutFailure::InvalidSpareMagazine);

    const auto receipt = deploySupport(profile);
    ASSERT_TRUE(receipt.succeeded) << receipt.message;
    ASSERT_TRUE(profile.pendingRaid->fireSupport);
    EXPECT_EQ(profile.pendingRaid->fireSupport->rifle.assetId, rifle);
    EXPECT_EQ(profile.pendingRaid->fireSupport->rifle.returnOrigin, rifleOrigin.origin);
    EXPECT_EQ(profile.pendingRaid->fireSupport->spareMagazine->assetId, spare);
    EXPECT_EQ(profile.assets.find(spare)->magazineRounds.size(), 5U);
    plan = queryRaidFireSupportLoadout(profile, content, kRaidFireSupportMapId);
    EXPECT_EQ(plan.availableCombatResidents, 0U);
    EXPECT_EQ(plan.preparationRoundCount, balance - kRaidFireSupportPreparationRoundCount);
    const auto frozen = profileStateFingerprint(profile);
    EXPECT_TRUE(deploySupport(profile).alreadyCommitted);
    EXPECT_EQ(profileStateFingerprint(profile), frozen);

    const InventoryMoveCommand occupy{ammunition, 0U, {ProfileContainerId::stash(), rifleOrigin.origin}};
    EXPECT_FALSE(queryInventory(profile, content, occupy).canCommit);
    EXPECT_FALSE(executeInventory(profile, content, occupy, {profile.revision, "use-reserved-cell"}).succeeded);
    EXPECT_EQ(profileStateFingerprint(profile), frozen);
}

TEST_F(RaidFireSupportTest, EachPublishedInteriorOwnsItsCasualtyAndRecoversTheOriginalUnclaimedLoan)
{
    for (const auto &map : {kHospitalFloorplanMapId, kRaidFireSupportReplacementMapId})
    {
        SCOPED_TRACE(map.value());
        const auto &rooms = content.map(map).interiors;
        ASSERT_FALSE(rooms.empty());
        for (const auto &room : rooms)
        {
            SCOPED_TRACE(room.id.value());
            auto run = profile;
            const auto deploy = deploySupport(run, map);
            ASSERT_TRUE(deploy.succeeded) << deploy.message;
            const auto container = run.pendingRaid->fireSupport->containerAssetId;
            const Vec2 point = room.interiorSpawn;
            const auto original = profileStateFingerprint(run);
            EXPECT_FALSE(revealRaidFireSupportCorpseInSimulation(run, content,
                RaidSpaceDefinitionId{"raid_space.unpublished"}, point));
            EXPECT_FALSE(revealRaidFireSupportCorpseInSimulation(run, content,
                room.id, {room.worldSize.x + 1, point.y}));
            EXPECT_EQ(profileStateFingerprint(run), original);
            ASSERT_TRUE(revealRaidFireSupportCorpseInSimulation(run, content, room.id, point));
            const auto revision = run.revision;
            EXPECT_TRUE(revealRaidFireSupportCorpseInSimulation(run, content, room.id, point));
            EXPECT_FALSE(revealRaidFireSupportCorpseInSimulation(run, content, outdoorRaidSpaceId(), point));
            EXPECT_EQ(run.revision, revision);
            const auto &corpse = std::get<RaidCorpseContainerAssetLocation>(run.assets.find(container)->location);
            EXPECT_EQ(corpse.spaceId, room.id);
            ASSERT_TRUE(corpse.deathPosition);
            EXPECT_FLOAT_EQ(corpse.deathPosition->x, point.x);
            EXPECT_FLOAT_EQ(corpse.deathPosition->y, point.y);
            RaidSceneContainerAccess access{container, outdoorRaidSpaceId(), point};
            access.observation = observeAssetContractPoint(run, access.spaceId, point);
            access.currentObservation = access.observation->key();
            EXPECT_FALSE(raidSceneContainerAccessible(run, access));
            access.spaceId = room.id;
            access.observation = observeAssetContractPoint(run, room.id, point);
            access.currentObservation = access.observation->key();
            ASSERT_TRUE(raidSceneContainerAccessible(run, access));
            const auto take = executeInventory(run, content, InventoryEquipCommand{rifle, EquipmentSlotKind::SecondaryWeapon},
                {run.revision, "interior-claim"}, &access);
            ASSERT_TRUE(take.succeeded) << take.message;
            const auto settled = settlePendingRaid(run, content, "support-settlement", RaidResultOutcome::Extracted);
            ASSERT_TRUE(settled.succeeded) << settled.message;
            EXPECT_TRUE(assetIsCarried(run, rifle));
            const auto loss = lostRaidRecordForAsset(run, spare);
            ASSERT_TRUE(loss);
            EXPECT_EQ(run.lostRaidRecords.at(*loss).mapDefinitionId, map);

            DeployCommand recover{"interior-recovery", "interior-return", 8214U, map};
            recover.selfRecoveryRecordId = *loss;
            recover.fireSupport = RaidFireSupportLoadout{rifle, spare};
            const auto before = profileStateFingerprint(run);
            const auto refused = executeDeploy(run, content, recover, {run.revision, "no-double-duty"});
            EXPECT_FALSE(refused.succeeded);
            EXPECT_EQ(refused.message, "FIRE SUPPORT REQUIRES AN ELIGIBLE ORDINARY RAID");
            EXPECT_EQ(profileStateFingerprint(run), before);
            recover.fireSupport.reset();
            const auto departed = executeDeploy(run, content, recover, {run.revision, "recover-unclaimed-loan"});
            ASSERT_TRUE(departed.succeeded) << departed.message;
            const auto opened = openObservedRaidSelfRecovery(run, content, {run.revision, "open-recovery"});
            ASSERT_TRUE(opened.succeeded) << opened.message;
            EXPECT_TRUE(std::holds_alternative<RaidGroundAssetLocation>(run.assets.find(spare)->location));
            EXPECT_EQ(run.assets.find(spare)->magazineRounds, profile.assets.find(spare)->magazineRounds);
            EXPECT_FALSE(lostRaidRecordForAsset(run, spare));
        }
    }
}

TEST_F(RaidFireSupportTest, SurvivingTeammateReturnsUnclaimedLoansForEveryFormalOutcome)
{
    for (const auto outcome : {RaidResultOutcome::Extracted, RaidResultOutcome::PlayerDead, RaidResultOutcome::ActiveQuit})
    {
        auto candidate = profile;
        const auto deployed = deploySupport(candidate);
        ASSERT_TRUE(deployed.succeeded) << deployed.message;
        const auto settled = settlePendingRaid(candidate, content, "support-settlement", outcome);
        ASSERT_TRUE(settled.succeeded) << settled.message;
        EXPECT_EQ(candidate.lastRaidResult->outcome, outcome);
        ASSERT_TRUE(candidate.lastRaidResult->fireSupport);
        EXPECT_EQ(*candidate.lastRaidResult->fireSupport, (RaidFireSupportResult{false, 2U, std::nullopt}));
        EXPECT_EQ(candidate.assets.find(rifle)->location, AssetLocation{rifleOrigin});
        EXPECT_EQ(candidate.assets.find(spare)->location, AssetLocation{spareOrigin});
        EXPECT_EQ(candidate.assets.find(spare)->magazineRounds, profile.assets.find(spare)->magazineRounds);
        EXPECT_EQ(candidate.basePopulation.professionResidents[combat], profile.basePopulation.professionResidents[combat]);
        EXPECT_FALSE(candidate.fireSupportReplacement);
        const auto fingerprint = profileStateFingerprint(candidate);
        EXPECT_TRUE(settlePendingRaid(candidate, content, "support-settlement", outcome).alreadyCommitted);
        EXPECT_EQ(profileStateFingerprint(candidate), fingerprint);
    }

    auto claimed = profile;
    const auto deployed = deploySupport(claimed);
    ASSERT_TRUE(deployed.succeeded) << deployed.message;
    ASSERT_TRUE(takeRaidFireSupportMagazine(claimed, content, {claimed.revision, "claimed-before-death"}).succeeded);
    const auto failed = settlePendingRaid(claimed, content, "support-settlement", RaidResultOutcome::PlayerDead);
    ASSERT_TRUE(failed.succeeded) << failed.message;
    EXPECT_EQ(claimed.lastRaidResult->fireSupport->returnedLoanCount, 1U);
    EXPECT_EQ(claimed.assets.find(rifle)->location, AssetLocation{rifleOrigin});
    EXPECT_EQ(lostRaidRecordForAsset(claimed, spare), claimed.lastRaidResult->lostRaidRecordId);
}

TEST_F(RaidFireSupportTest, ResupplyKeepsTheOriginalMagazineAndAbnormalExitRestoresAllLoanState)
{
    auto full = profile;
    const auto packSpace = ProfileContainerId::compartment(pack, 0U);
    const auto size = profileContainerSize(full, content, packSpace);
    for (int y = 0; y < size.height; ++y)
        for (int x = 0; x < size.width; ++x)
            static_cast<void>(full.assets.create(content.item(kRaidFireSupportAmmunitionId),
                StoredAssetLocation{packSpace, {x, y}}));
    const auto loaded = deploySupport(full);
    ASSERT_TRUE(loaded.succeeded) << loaded.message;
    const auto untouched = profileStateFingerprint(full);
    EXPECT_EQ(takeRaidFireSupportMagazine(full, content, {full.revision, "support-full"}).error, DomainErrorCode::Capacity);
    EXPECT_EQ(profileStateFingerprint(full), untouched);

    const auto original = profile;
    const auto deployed = deploySupport(profile);
    ASSERT_TRUE(deployed.succeeded) << deployed.message;
    const auto receipt = takeRaidFireSupportMagazine(profile, content, {profile.revision, "take-support-magazine"});
    ASSERT_TRUE(receipt.succeeded) << receipt.message;
    EXPECT_TRUE(assetIsCarried(profile, spare));
    EXPECT_EQ(profile.assets.find(spare)->magazineRounds, original.assets.find(spare)->magazineRounds);
    EXPECT_TRUE(takeRaidFireSupportMagazine(profile, content, {profile.revision, "take-support-magazine"}).alreadyCommitted);
    EXPECT_FALSE(takeRaidFireSupportMagazine(profile, content, {profile.revision, "take-again"}).succeeded);
    ASSERT_TRUE(rollbackPendingRaidToBase(profile, content).succeeded);
    EXPECT_EQ(profile.assets.nextAssetId(), original.assets.nextAssetId());
    EXPECT_EQ(profile.assets.find(ammunition)->quantity, original.assets.find(ammunition)->quantity);
    EXPECT_EQ(profile.assets.find(rifle)->location, AssetLocation{rifleOrigin});
    EXPECT_EQ(profile.assets.find(spare)->location, AssetLocation{spareOrigin});
    EXPECT_EQ(profile.assets.find(spare)->magazineRounds, original.assets.find(spare)->magazineRounds);
    EXPECT_EQ(profile.basePopulation.professionResidents[combat], original.basePopulation.professionResidents[combat]);
}

TEST_F(RaidFireSupportTest, CasualtyCannotExchangeCargoAndHasIndependentLossAfterExtraction)
{
    const auto ownRifle = profile.assets.create(content.item(kRaidFireSupportRifleId),
        EquippedAssetLocation{EquipmentSlotKind::PrimaryWeapon});
    const auto carried = profile.assets.create(content.item(kRaidFireSupportAmmunitionId),
        StoredAssetLocation{ProfileContainerId::compartment(pack, 0U), {0, 0}});
    const auto deployed = deploySupport(profile);
    ASSERT_TRUE(deployed.succeeded) << deployed.message;
    const auto access = expose();
    const auto fingerprint = profileStateFingerprint(profile);
    EXPECT_FALSE(executeInventory(profile, content, InventoryEquipCommand{rifle, EquipmentSlotKind::PrimaryWeapon},
        {profile.revision, "corpse-swap-slot"}, &access).succeeded);
    EXPECT_FALSE(executeInventory(profile, content, InventoryMoveCommand{spare, 0U, {ProfileContainerId::compartment(pack, 0U), {0, 0}}},
        {profile.revision, "corpse-swap-move"}, &access).succeeded);
    EXPECT_FALSE(executeInventory(profile, content, InventoryMoveCommand{carried, 0U, {ProfileContainerId::compartment(access.containerAssetId, 0U), {6, 1}}},
        {profile.revision, "corpse-dump"}, &access).succeeded);
    EXPECT_EQ(profileStateFingerprint(profile), fingerprint);
    const auto claimed = executeInventory(profile, content, InventoryEquipCommand{rifle, EquipmentSlotKind::SecondaryWeapon},
        {profile.revision, "corpse-take"}, &access);
    ASSERT_TRUE(claimed.succeeded) << claimed.message;

    const auto settled = settlePendingRaid(profile, content, "support-settlement", RaidResultOutcome::Extracted);
    ASSERT_TRUE(settled.succeeded) << settled.message;
    EXPECT_EQ(profile.lastRaidResult->outcome, RaidResultOutcome::Extracted);
    EXPECT_FALSE(profile.lastRaidResult->lostRaidRecordId);
    EXPECT_TRUE(profile.lastRaidResult->fireSupport->died);
    EXPECT_EQ(profile.basePopulation.professionResidents[combat], 0U);
    ASSERT_TRUE(profile.lastRaidResult->fireSupport->lostRecordId);
    const auto recordId = *profile.lastRaidResult->fireSupport->lostRecordId;
    EXPECT_EQ(recordId, raidFireSupportLostRecordId("support-settlement"));
    EXPECT_EQ(profile.lostRaidRecords.at(recordId).kind, LostRaidRecordKind::FireSupport);
    EXPECT_EQ(profile.lostRaidRecords.at(recordId).subsequentRaidSettlementCount, 0U);
    EXPECT_EQ(lostRaidRecordForAsset(profile, spare), recordId);
    EXPECT_TRUE(assetIsCarried(profile, rifle));
    EXPECT_TRUE(assetIsCarried(profile, ownRifle));

    auto selfRecovery = profile;
    DeployCommand recoveryRaid{"support-recovery-raid", "support-recovery-settlement", 8847U, kRaidFireSupportMapId};
    recoveryRaid.selfRecoveryRecordId = recordId;
    const auto dispatched = executeDeploy(selfRecovery, content, recoveryRaid, {selfRecovery.revision, "support-self-recovery"});
    ASSERT_TRUE(dispatched.succeeded) << dispatched.message;
    const auto opened = openObservedRaidSelfRecovery(selfRecovery, content, {selfRecovery.revision, "open-support-recovery"});
    ASSERT_TRUE(opened.succeeded) << opened.message;
    EXPECT_FALSE(lostRaidRecordForAsset(selfRecovery, spare));
    EXPECT_TRUE(std::holds_alternative<RaidGroundAssetLocation>(selfRecovery.assets.find(spare)->location));
    EXPECT_EQ(selfRecovery.assets.find(spare)->magazineRounds, profile.assets.find(spare)->magazineRounds);

    const auto recover = executeStartRecoveryTask(profile, content, recordId, {profile.revision, "support-paid-recovery"});
    ASSERT_TRUE(recover.succeeded) << recover.message;
    EXPECT_FALSE(profile.lastRaidResult->fireSupport->lostRecordId);
    EXPECT_EQ(recoveryTaskForAsset(profile, spare), recover.taskId);
}

TEST_F(RaidFireSupportTest, BothLossRecordsCoexistAndReplacementUnlocksExactlyAt72Hours)
{
    const auto ownRifle = profile.assets.create(content.item(kRaidFireSupportRifleId),
        EquippedAssetLocation{EquipmentSlotKind::PrimaryWeapon});
    const auto deployed = deploySupport(profile);
    ASSERT_TRUE(deployed.succeeded) << deployed.message;
    static_cast<void>(expose());
    const auto settled = settlePendingRaid(profile, content, "support-settlement", RaidResultOutcome::PlayerDead);
    ASSERT_TRUE(settled.succeeded) << settled.message;
    ASSERT_TRUE(profile.lastRaidResult->fireSupport->lostRecordId);
    EXPECT_EQ(lostRaidRecordForAsset(profile, ownRifle), profile.lastRaidResult->lostRaidRecordId);
    EXPECT_EQ(lostRaidRecordForAsset(profile, rifle), profile.lastRaidResult->fireSupport->lostRecordId);
    EXPECT_EQ(lostRaidRecordForAsset(profile, spare), profile.lastRaidResult->fireSupport->lostRecordId);
    ASSERT_TRUE(profile.fireSupportReplacement);
    const auto ticket = *profile.fireSupportReplacement;
    EXPECT_EQ(ticket.readyWorldMinute, profile.worldClock.elapsedWorldMinutes + kRaidFireSupportReplacementDelayMinutes);

    profile.worldClock.elapsedWorldMinutes = ticket.readyWorldMinute - 1U;
    EXPECT_FALSE(readyRaidFireSupportReplacement(profile, content, kRaidFireSupportReplacementMapId));
    profile.worldClock.elapsedWorldMinutes = ticket.readyWorldMinute;
    EXPECT_EQ(readyRaidFireSupportReplacement(profile, content, kRaidFireSupportReplacementMapId), ticket.deathSettlementId);
    auto recovery = profile;
    const auto frontier = executeDeploy(profile, content,
        {"replacement-raid", "replacement-settlement", 8847U, kRaidFireSupportReplacementMapId},
        {profile.revision, "replacement-deploy"});
    ASSERT_TRUE(frontier.succeeded) << frontier.message;
    EXPECT_EQ(profile.pendingRaid->fireSupportReplacementSource, ticket.deathSettlementId);
    const auto transactionId = raidFireSupportReplacementTransactionId(ticket.deathSettlementId);
    for (auto *snapshot : {&profile, &recovery})
    {
        const auto admission = executeRaidFireSupportReplacementAdmission(*snapshot, content,
            ticket.deathSettlementId, {snapshot->revision, transactionId});
        ASSERT_TRUE(admission.succeeded) << admission.message;
        EXPECT_EQ(snapshot->basePopulation.professionResidents[combat], 1U);
        EXPECT_FALSE(snapshot->fireSupportReplacement);
        EXPECT_TRUE(executeRaidFireSupportReplacementAdmission(*snapshot, content,
            ticket.deathSettlementId, {snapshot->revision, transactionId}).alreadyCommitted);
    }
    EXPECT_TRUE(profile.pendingRaid->rescue->secured);
    EXPECT_FALSE(recovery.pendingRaid);
}
