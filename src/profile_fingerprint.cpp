#include "profile_state.h"
#include "base_fortification_domain.h"
#include <bit>
#include <cstdint>
#include <type_traits>

namespace
{
void hashBytes(std::uint64_t &hash, std::string_view value) noexcept
{
    for (const unsigned char byte : value)
    {
        hash ^= byte;
        hash *= 1099511628211ULL;
    }
}

template <typename Integer>
void hashInteger(std::uint64_t &hash, Integer value) noexcept
{
    using Unsigned = std::make_unsigned_t<Integer>;
    Unsigned unsignedValue = static_cast<Unsigned>(value);
    for (std::size_t index = 0; index < sizeof(Integer); ++index)
    {
        hash ^= static_cast<unsigned char>(unsignedValue & 0xffU);
        hash *= 1099511628211ULL;
        unsignedValue >>= 8U;
    }
}

void hashEmergencyPower(std::uint64_t &hash, const BaseEmergencyPowerState &power) noexcept
{
    hashBytes(hash, "base-emergency-power-v1");
    hashInteger(hash, static_cast<std::uint32_t>(power.target));
    hashInteger(hash, power.remainingMinutes);
    hashInteger(hash, power.activeJobId.value_or(0U));
    hashInteger(hash, power.advancedThroughWorldMinute);
}

void hashFloat(std::uint64_t &hash, float value) noexcept
{
    hashInteger(hash, std::bit_cast<std::uint32_t>(value));
}

void hashHomeAndWishes(std::uint64_t &hash, const ProfileState &profile) noexcept
{
    hashInteger(hash, profile.stashLayoutVersion);
    hashInteger(hash, profile.chestRigLayoutVersion);
    hashInteger(hash, profile.homeFounding.established ? 1U : 0U);
    hashInteger(hash, profile.homeFounding.hintsDismissed ? 1U : 0U);
    hashInteger(hash, profile.homeFounding.layoutVersion);
    hashInteger(hash, profile.homeFounding.plots.size());
    for (const auto &[region, plot] : profile.homeFounding.plots)
    { hashBytes(hash, region.value()); hashBytes(hash, plot); }
    if (profile.homeFounding.layoutVersion==kFixedHomeTownLayout) {
        const auto &town=profile.homeFounding.town;
        hashBytes(hash,town.roomId); hashInteger(hash,town.hasPlayerPosition ? 1U : 0U);
        hashFloat(hash,town.playerPosition.x); hashFloat(hash,town.playerPosition.y);
        hashInteger(hash,town.openedDoors.size());
        for (const auto &door:town.openedDoors) hashBytes(hash,door);
        hashInteger(hash,town.roomEnemies.size());
        for (const auto &[room,enemies]:town.roomEnemies) {
            hashBytes(hash,room); hashInteger(hash,enemies.size());
            for (const auto &enemy:enemies) {
                hashInteger(hash,enemy.localId); hashFloat(hash,enemy.position.x);
                hashFloat(hash,enemy.position.y); hashInteger(hash,enemy.health);
            }
        }
        hashInteger(hash,town.depletedRooms.size());
        for (const auto &room:town.depletedRooms) hashBytes(hash,room);
        const auto &supply=town.supply;
        const auto &needs=town.survival;
        hashBytes(hash,"town-survival-v2");
        for (const auto value : {needs.satiety,needs.water,needs.stamina,needs.recoveryDelay,
                                 needs.staminaLimit,needs.deprivationSeconds})
            hashInteger(hash,std::bit_cast<std::uint64_t>(value));
        hashInteger(hash,needs.effectiveHealthLimit);
        hashInteger(hash,needs.winded ? 1U : 0U);
        hashInteger(hash,town.emergencyMealIssued ? 1U : 0U);
        hashBytes(hash,"town-supply-v4");
        hashInteger(hash,supply.radioContact ? 1U : 0U);
        hashInteger(hash,supply.doorOpen ? 1U : 0U);
        hashInteger(hash,supply.doorBroken ? 1U : 0U);
        hashInteger(hash,supply.doorDamage);
        hashInteger(hash,supply.attempts);
        for (std::size_t i=0; i<supply.remaining.size(); ++i) {
            hashInteger(hash,supply.opened[i] ? 1U : 0U);
            hashInteger(hash,supply.known[i] ? 1U : 0U);
            hashInteger(hash,supply.remaining[i]);
            for (const auto &p:supply.deposits[i]) {
                hashBytes(hash,"town-deposit"); hashBytes(hash,p.item);
                hashInteger(hash,p.x); hashInteger(hash,p.y); hashInteger(hash,p.quantity);
            }
        }
        hashInteger(hash,town.returnedFood ? 1U : 0U); hashInteger(hash,town.freightRoomRestored ? 1U : 0U);
        hashInteger(hash,town.deviceRepaired ? 1U : 0U);
        hashFloat(hash,town.devicePosition.x); hashFloat(hash,town.devicePosition.y);
        hashFloat(hash,town.clearanceSeconds);
    }
    const auto hashFocus = [&hash](const std::optional<BaseWishInstanceId> &focus) {
        hashInteger(hash, focus.has_value() ? 1U : 0U);
        if (focus) { hashInteger(hash, focus->cycleIndex); hashBytes(hash, focus->definitionId.value()); }
    };
    const auto hashWishSnapshot = [&hash, &hashFocus](const BaseWishExpeditionSnapshot &focus) {
        hashFocus(focus.wish);
        hashInteger(hash, static_cast<unsigned>(focus.category));
        hashInteger(hash, focus.requiredContribution);
        hashBytes(hash, focus.assessmentVersion);
    };
    hashFocus(profile.basePriority.focus);
    if (profile.pendingRaid)
    {
        hashFocus(profile.pendingRaid->travel.startingBasePriority.focus);
        hashInteger(hash, profile.pendingRaid->wishFocus.has_value() ? 1U : 0U);
        if (profile.pendingRaid->wishFocus) hashWishSnapshot(*profile.pendingRaid->wishFocus);
    }
    if (profile.lastRaidResult)
    {
        hashInteger(hash, profile.lastRaidResult->wishReturn.has_value() ? 1U : 0U);
        if (profile.lastRaidResult->wishReturn)
        {
            const auto &summary = *profile.lastRaidResult->wishReturn;
            hashWishSnapshot(summary.focus);
            hashInteger(hash, summary.itemCount);
            hashInteger(hash, summary.contribution);
            hashInteger(hash, summary.expired ? 1U : 0U);
        }
    }
}

void hashIdentityAndRegionalState(std::uint64_t &hash, const ProfileState &profile) noexcept
{
    hashBytes(hash, profile.profileId);
    hashInteger(hash, profile.revision);
    hashInteger(hash, profile.currency);
    if (!profile.knownGunComponents.empty() || !profile.gunPresets.empty()) {
        hashBytes(hash,"gun_presets_v1");
        hashInteger(hash,profile.knownGunComponents.size());
        for (const auto &id : profile.knownGunComponents) hashBytes(hash,id.value());
        hashInteger(hash,profile.gunPresets.size());
        for (const auto &[key, preset] : profile.gunPresets) {
            hashBytes(hash,key.first.value());
            hashBytes(hash,key.second);
            hashBytes(hash,preset.weapon.value());
            hashInteger(hash,static_cast<unsigned>(preset.mode));
            hashInteger(hash,preset.parts.size());
            for (const auto &part : preset.parts) hashBytes(hash,part.value());
        }
    }
    if (!profile.supplyTargets.empty()) {
        hashBytes(hash,"supply_targets");
        hashInteger(hash,profile.supplyTargets.size());
        for (const auto &[id, quantity] : profile.supplyTargets) {
            hashBytes(hash,id.value());
            hashInteger(hash,quantity);
        }
    }
    for (const auto &[mapId, counts] : profile.raidIntelligence.counts)
    {
        hashBytes(hash, mapId.value());
        for (std::uint32_t count : counts)
        {
            hashInteger(hash, count);
        }
    }
    for (const RaidSpaceDefinitionId &interiorId :
         profile.raidInteriorIntelligence.knownLayouts)
    {
        hashBytes(hash, interiorId.value());
    }
    hashInteger(hash, static_cast<std::uint32_t>(profile.tutorial));
    hashInteger(hash, profile.currentHealth);
    hashInteger(hash, static_cast<std::uint32_t>(
        profile.medicalStatus.bleeding));
    hashInteger(hash, profile.medicalStatus.lightBleedingRemainingMs);
    hashInteger(hash, profile.medicalStatus.bleedingDamageRemainingMs);
    hashInteger(hash, profile.medicalStatus.painkillerRemainingMs);
    hashInteger(hash, profile.medicalStatus.painScreamRemainingMs);
    if (profile.medicalStatus.legFractured) hashBytes(hash, "leg-fracture-v1");
    hashInteger(hash, profile.worldClock.elapsedWorldMinutes);
    hashInteger(hash, profile.baseResources.pool.food);
    hashInteger(hash, profile.baseResources.pool.hygiene);
    hashInteger(hash, profile.baseResources.pool.morale);
    hashInteger(hash, profile.baseResources.pool.security);
    hashInteger(hash, profile.baseResources.lastShortfall.food);
    hashInteger(hash, profile.baseResources.lastShortfall.hygiene);
    hashInteger(hash, profile.baseResources.lastShortfall.morale);
    hashInteger(hash, profile.baseResources.lastShortfall.security);
    hashInteger(hash, profile.baseResources.resolvedDemandCycleCount);
    hashInteger(hash, static_cast<std::uint32_t>(profile.baseMorale.tier));
    hashInteger(hash, static_cast<std::uint32_t>(profile.baseMorale.trend));
    hashInteger(hash, profile.baseMorale.resolvedDayCount);
    hashInteger(hash, profile.baseMorale.consecutiveLowDays);
    hashInteger(hash, profile.baseMorale.supportedRecoveryDays);
    hashInteger(hash, profile.baseMorale.pendingFulfilledWishCount);
    hashInteger(hash, profile.baseMorale.pendingMissedWishCount);
    hashInteger(hash, profile.baseMorale.pendingPositiveEventCount);
    hashInteger(hash, profile.baseMorale.pendingNegativeEventCount);
    hashInteger(hash, profile.baseMorale.lastLedger.dayIndex);
    hashInteger(hash, profile.baseMorale.lastLedger.resourceShortfall.food);
    hashInteger(hash, profile.baseMorale.lastLedger.resourceShortfall.hygiene);
    hashInteger(hash, profile.baseMorale.lastLedger.resourceShortfall.morale);
    hashInteger(hash, profile.baseMorale.lastLedger.resourceShortfall.security);
    hashInteger(hash, profile.baseMorale.lastLedger.bedShortfall);
    hashInteger(hash, profile.baseMorale.lastLedger.fulfilledWishCount);
    hashInteger(hash, profile.baseMorale.lastLedger.missedWishCount);
    hashInteger(hash, profile.baseMorale.lastLedger.positiveEventCount);
    hashInteger(hash, profile.baseMorale.lastLedger.negativeEventCount);
    hashInteger(hash, profile.baseMorale.lastLedger.netScore);
    if (profile.rationPolicy == BaseRationPolicy::Conserve) hashBytes(hash, "ration-conserve");
    if (profile.baseMorale.lastLedger.rationPolicyLimited) hashBytes(hash, "ration-cap");
    hashBytes(hash, profile.baseCommunityEvent.definitionId.value());
    hashInteger(hash, profile.baseCommunityEvent.cycleIndex);
    for (const auto &[definitionId, category] :
         profile.baseSupplyPolicy.assignments)
    {
        hashBytes(hash, definitionId.value());
        hashInteger(hash, static_cast<std::uint32_t>(category));
    }
    hashInteger(hash, profile.basePopulation.ordinaryResidents);
    hashInteger(hash, profile.basePopulation.bedCapacity);
    hashInteger(hash, profile.basePopulation.injuredResidents);
    for (std::size_t index = 0; index < kBaseResidentProfessionCount; ++index)
    {
        hashInteger(hash, profile.basePopulation.professionResidents[index]);
        hashInteger(hash, profile.basePopulation.injuredByProfession[index]);
    }
    hashInteger(hash, profile.baseWorkforce.workshopWorker.has_value() ? 1U : 0U);
    if (profile.baseWorkforce.workshopWorker.has_value())
    {
        hashInteger(hash, static_cast<std::uint32_t>(
            *profile.baseWorkforce.workshopWorker));
    }
    hashInteger(hash, profile.baseWorkforce.medicalWorker.has_value() ? 1U : 0U);
    if (profile.baseWorkforce.medicalWorker.has_value())
    {
        hashInteger(hash, static_cast<std::uint32_t>(
            *profile.baseWorkforce.medicalWorker));
    }
    hashBytes(hash, profile.regionalOperations.activeBaseNodeId.value());
    hashBytes(hash, profile.regionalOperations.technologyCore.instanceId);
    hashBytes(
        hash,
        profile.regionalOperations.technologyCore.baseSiteDefinitionId.value());
    for (const auto &[siteId, state] :
         profile.regionalOperations.baseSites)
    {
        hashBytes(hash, siteId.value());
        hashInteger(hash, state.unlocked ? 1U : 0U);
        hashInteger(hash, state.uniqueFeatureRepaired ? 1U : 0U);
    }
    for (const auto &[outpostId, state] :
         profile.regionalOperations.outposts)
    {
        hashBytes(hash, outpostId.value());
        hashInteger(hash, state.unlocked ? 1U : 0U);
        hashInteger(hash, state.established ? 1U : 0U);
        hashInteger(hash, state.disrupted ? 1U : 0U);
        for (std::uint32_t count : state.assignedStaff)
        {
            hashInteger(hash, count);
        }
        hashInteger(hash, state.shortcutOperationsSinceRestoration);
    }
}

void hashDefenseAndPerimeter(std::uint64_t &hash, const ProfileState &profile) noexcept
{
    // Empty migrated state must not perturb legacy fingerprint-seeded events.
    if (!profile.baseFortifications.instances.empty() || profile.baseFortifications.nextInstanceId != 1)
    {
        hashInteger(hash, 0x666f7274696679ULL);
        hashInteger(hash, baseFortificationFingerprint(profile.baseFortifications));
    }
    hashInteger(hash, profile.baseSiege.raidThreatUnits);
    hashInteger(hash, profile.baseSiege.populationThreatUnits);
    hashInteger(hash, profile.baseSiege.siteThreatUnits);
    hashInteger(hash, profile.baseSiege.resolvedDayCount);
    hashInteger(hash, profile.baseSiege.safeUntilWorldMinute);
    hashInteger(hash, profile.baseSiege.warningActive ? 1U : 0U);
    hashInteger(hash, profile.baseSiege.warningRemainingSeconds);
    hashInteger(hash, profile.baseSiege.siegeSequence);
    hashInteger(hash, profile.baseSiege.autoDefensePresetSaved ? 1U : 0U);
    hashInteger(hash, static_cast<std::uint32_t>(
        profile.baseSiege.lastOutcome));
    hashInteger(hash, profile.baseSiege.lastSecuritySpent);
    hashInteger(hash, profile.baseSiege.lastPopulationLost);
    hashInteger(hash, profile.baseSiege.lastResolvedSequence);
    hashInteger(hash, profile.activeBaseDefense.has_value()?1U:0U);
    if (profile.activeBaseDefense)
        hashInteger(hash,baseDefenseCheckpointHash(*profile.activeBaseDefense));
    if (profile.baseDefenseWarning)
    {
        hashInteger(hash, 0x7761726e696e6732ULL);
        hashBytes(hash, profile.baseDefenseWarning->eventId);
        hashInteger(hash, profile.baseDefenseWarning->layout.has_value() ? 1U : 0U);
        if (profile.baseDefenseWarning->layout)
            hashInteger(hash, baseDefenseCheckpointHash(*profile.baseDefenseWarning->layout));
    }
    for (const auto &[siteId, snapshot] : profile.homePerimeter.sites)
    {
        hashBytes(hash, siteId.value());
        hashInteger(hash, snapshot.cycleIndex);
        hashInteger(hash, snapshot.seed);
        for (const HomePerimeterEnemySnapshot &enemy : snapshot.enemies)
        {
            hashInteger(hash, enemy.localId);
            hashFloat(hash, enemy.spawnPosition.x);
            hashFloat(hash, enemy.spawnPosition.y);
            hashFloat(hash, enemy.position.x);
            hashFloat(hash, enemy.position.y);
            hashFloat(hash, enemy.size.x);
            hashFloat(hash, enemy.size.y);
            hashInteger(hash, enemy.maximumHealth);
            hashInteger(hash, enemy.health);
        }
        for (const AssetInstanceId assetId : snapshot.lootAssetIds)
            hashInteger(hash, assetId);
    }
    if (profile.homePerimeter.activeOuting.has_value())
    {
        hashBytes(hash, profile.homePerimeter.activeOuting->outingId);
        hashBytes(hash,
            profile.homePerimeter.activeOuting->baseSiteDefinitionId.value());
        hashInteger(hash, profile.homePerimeter.activeOuting->cycleIndex);
    }
    for (const std::string &resultId :
         profile.homePerimeter.committedResults)
        hashBytes(hash, resultId);
    hashInteger(hash, profile.baseConstruction.materialUnits);
    hashInteger(hash, profile.baseConstruction.dormitoryLevel);
}

void hashFacilitiesAndServices(std::uint64_t &hash, const ProfileState &profile) noexcept
{
    hashInteger(hash, profile.baseConstruction.kitchenWaterLevel);
    hashInteger(hash, profile.baseConstruction.workshopLevel);
    hashInteger(hash, profile.baseConstruction.medicalLevel);
    for (const auto &[definitionId, placement] :
         profile.baseConstruction.facilities)
    {
        hashBytes(hash, definitionId.value());
        hashInteger(hash, static_cast<std::uint32_t>(placement));
    }
    for (const auto &[definitionId, reserveStarted] :
         profile.baseConstruction.facilityReserveStartedWorldMinutes)
    {
        hashBytes(hash, definitionId.value());
        hashInteger(hash, reserveStarted);
    }
    for (const auto &[siteDefinitionId, placements] :
         profile.baseFacilityLayout.placements)
    {
        hashBytes(hash, siteDefinitionId.value());
        for (const auto &[definitionId, normalizedCenter] : placements)
        {
            hashBytes(hash, definitionId.value());
            hashFloat(hash, normalizedCenter.x);
            hashFloat(hash, normalizedCenter.y);
        }
    }
    if (profile.baseConstruction.activeProject.has_value())
    {
        const ActiveBaseConstructionProject &project =
            *profile.baseConstruction.activeProject;
        hashBytes(hash, project.definitionId.value());
        hashInteger(hash, project.lockedMaterialUnits);
        hashInteger(hash, project.committedWorkers);
        hashInteger(hash, project.startedWorldMinute);
        hashInteger(hash, project.completionWorldMinute);
    }
    if (profile.residentMedical.activeTreatment.has_value())
    {
        const ActiveResidentTreatment &treatment =
            *profile.residentMedical.activeTreatment;
        hashInteger(hash, treatment.jobId);
        hashInteger(hash, treatment.startedWorldMinute);
        hashInteger(hash, treatment.completionWorldMinute);
        hashInteger(hash, treatment.consumedContribution);
        if (treatment.usesMedicalReserve)
            hashBytes(hash, "resident-treatment-medical-reserve-v1");
        hashInteger(hash, static_cast<std::uint32_t>(
            treatment.patientProfession));
        hashInteger(hash, static_cast<std::uint32_t>(
            treatment.workerProfession));
        if (treatment.emergencyPowerBonusMinutes)
        {
            hashBytes(hash, "base-medical-power-bonus-v1");
            hashInteger(hash, treatment.emergencyPowerBonusMinutes);
        }
    }
    if (profile.residentMedicalReservePolicy != ResidentMedicalReservePolicy{})
    {
        hashBytes(hash, "resident-medical-reserve-policy-v1");
        hashInteger(hash, profile.residentMedicalReservePolicy.automaticAdmission ? 1U : 0U);
        for (const auto profession : profile.residentMedicalReservePolicy.professionPriority)
            hashInteger(hash, static_cast<std::uint32_t>(profession));
    }
    if (profile.emergencyPower)
        hashEmergencyPower(hash, *profile.emergencyPower);
    if (profile.baseManufacturing.armorRepairRecipeUnlocked)
    {
        hashBytes(hash, kArmorRepairRecipeId.value());
    }
    if (profile.baseManufacturing.activeOrder.has_value())
    {
        const BaseManufacturingOrder &order =
            *profile.baseManufacturing.activeOrder;
        hashInteger(hash, order.jobId);
        hashBytes(hash, order.recipeDefinitionId.value());
        hashInteger(hash, order.committedWorkers);
        hashInteger(hash, static_cast<std::uint32_t>(
            order.workerProfession));
        hashInteger(hash, order.startedWorldMinute);
        hashInteger(hash, order.completionWorldMinute);
        for (AssetInstanceId inputId : order.inputAssetIds)
        {
            hashInteger(hash, inputId);
        }
        hashInteger(hash, order.outputAssetId);
        hashInteger(hash, order.outputReady ? 1U : 0U);
        if (order.emergencyPowerBonusMinutes)
        {
            hashBytes(hash, "base-workshop-power-bonus-v1");
            hashInteger(hash, order.emergencyPowerBonusMinutes);
        }
        if (order.expediteMinutesSaved)
        {
            hashBytes(hash, "base-workshop-expedite-v1");
            hashInteger(hash, order.expediteMinutesSaved);
        }
    }
    if (profile.activeEngineeringTraining)
    {
        const auto &training = *profile.activeEngineeringTraining;
        hashBytes(hash, "base-engineering-training-v1");
        hashInteger(hash, training.jobId);
        hashInteger(hash, training.remainingMinutes);
        hashInteger(hash, training.updatedThroughWorldMinute);
        for (const AssetInstanceId id : training.inputAssetIds)
            hashInteger(hash, id);
    }
    hashInteger(hash, profile.basePriority.cycleIndex);
    hashInteger(hash, profile.basePriority.frozenPopulation);
    for (const BasePriorityWishState &wish : profile.basePriority.wishes)
    {
        hashBytes(hash, wish.definitionId.value());
        hashInteger(hash, wish.fulfilled ? 1U : 0U);
    }
    hashInteger(hash, profile.basePriority.missedCycleCount);
    hashInteger(hash, profile.basePriority.migratedLegacyCycle ? 1U : 0U);
    hashInteger(hash, profile.nextBaseServiceJobId);
    if (profile.gunsmithMaintenanceJob.has_value())
    {
        const GunsmithMaintenanceJob &job =
            *profile.gunsmithMaintenanceJob;
        hashInteger(hash, job.jobId);
        hashInteger(hash, job.weaponAssetId);
        hashInteger(hash, job.returnOrigin.x);
        hashInteger(hash, job.returnOrigin.y);
        hashInteger(hash, job.startedWorldMinute);
        hashInteger(hash, job.completionWorldMinute);
        hashInteger(hash, job.paidCurrency);
        hashInteger(hash, job.targetFactoryDurabilityCenti);
    }
}

void hashLostRecords(std::uint64_t &hash, const ProfileState &profile) noexcept
{
    for (const auto &[recordId, record] : profile.lostRaidRecords)
    {
        hashBytes(hash, recordId);
        hashBytes(hash, record.raidId);
        hashBytes(hash, record.settlementId);
        hashBytes(hash, record.mapDefinitionId.value());
        hashBytes(hash, record.difficulty);
        hashInteger(hash, static_cast<std::uint32_t>(record.outcome));
        hashInteger(hash, record.createdWorldMinute);
        hashInteger(hash, record.subsequentRaidSettlementCount);
        if (record.kind == LostRaidRecordKind::FireSupport) hashBytes(hash, "fire-support-loss-v1");
        if (record.kind == LostRaidRecordKind::SpecialistSupport || record.kind == LostRaidRecordKind::SpecialistSniper)
            hashInteger(hash, static_cast<unsigned>(record.kind));
    }
    hashInteger(hash, profile.nextRecoveryTaskId);
    if (profile.recoveryTask.has_value())
    {
        const RecoveryTask &task = *profile.recoveryTask;
        hashInteger(hash, task.taskId);
        hashBytes(hash, task.sourceRecord.recordId);
        hashBytes(hash, task.sourceRecord.raidId);
        hashBytes(hash, task.sourceRecord.settlementId);
        hashBytes(hash, task.sourceRecord.mapDefinitionId.value());
        hashBytes(hash, task.sourceRecord.difficulty);
        hashInteger(hash, static_cast<std::uint32_t>(
            task.sourceRecord.outcome));
        hashInteger(hash, task.sourceRecord.createdWorldMinute);
        hashInteger(hash,
            task.sourceRecord.subsequentRaidSettlementCount);
        if (task.sourceRecord.kind == LostRaidRecordKind::FireSupport) hashBytes(hash, "fire-support-loss-v1");
        if (task.sourceRecord.kind == LostRaidRecordKind::SpecialistSupport || task.sourceRecord.kind == LostRaidRecordKind::SpecialistSniper)
            hashInteger(hash, static_cast<unsigned>(task.sourceRecord.kind));
        hashInteger(hash, task.paidCurrency);
        hashInteger(hash, task.startedWorldMinute);
        hashInteger(hash, task.completionWorldMinute);
        hashInteger(hash, task.readyForCollection ? 1U : 0U);
        for (AssetInstanceId assetId : task.recoveredAssetIds)
        {
            hashInteger(hash, assetId);
        }
    }
}

void hashAssets(std::uint64_t &hash, const ProfileState &profile) noexcept
{
    hashInteger(hash, profile.assets.nextAssetId());
    for (const auto &[id, asset] : profile.assets.records())
    {
        hashInteger(hash, id);
        hashBytes(hash, asset.definitionId.value());
        hashInteger(hash, asset.quantity);
        hashInteger(hash, static_cast<std::uint32_t>(asset.orientation));
        hashInteger(hash, asset.remainingCharges);
        if (asset.deviceState)
        {
            // Do not add a marker to legacy assets: preserve historical fingerprints.
            hashBytes(hash, "device53");
            hashInteger(hash, asset.deviceState->switchOn ? 1U : 0U);
            hashInteger(hash, asset.deviceState->interrupted ? 1U : 0U);
            hashInteger(hash, asset.deviceState->lowOutputElapsedMs);
            hashInteger(hash, asset.deviceState->flickerRemainingMs);
            hashInteger(hash, std::bit_cast<std::uint64_t>(asset.deviceState->outputRemainderMs));
        }
        hashInteger(hash, asset.currentMaximumDurability);
        hashInteger(hash, asset.currentDurability);
        hashInteger(hash, static_cast<std::uint32_t>(asset.weaponMalfunction));
        if (asset.fireMode)
        {
            hashBytes(hash, "weapon-fire-mode-v1");
            hashInteger(hash, static_cast<std::uint32_t>(*asset.fireMode));
        }
        hashBytes(hash, asset.reliefBatchId.value_or(""));
        for (const MagazineRoundRecord &round : asset.magazineRounds)
        {
            hashBytes(hash, round.definitionId.value());
            hashBytes(hash, round.reliefBatchId.value_or(""));
        }
        hashBytes(hash, asset.chamberedRound.has_value()
            ? asset.chamberedRound->definitionId.value()
            : "");
        hashBytes(hash, asset.chamberedRound.has_value()
            ? asset.chamberedRound->reliefBatchId.value_or("")
            : "");
        if (const auto *stored =
                std::get_if<StoredAssetLocation>(&asset.location))
        {
            hashInteger(hash, 0U);
            hashInteger(hash, static_cast<std::uint32_t>(stored->container.kind));
            hashInteger(hash, stored->container.ownerAssetId);
            hashInteger(hash, stored->container.compartmentIndex);
            hashInteger(hash, stored->origin.x);
            hashInteger(hash, stored->origin.y);
        }
        else if (const auto *equipped =
                     std::get_if<EquippedAssetLocation>(&asset.location))
        {
            hashInteger(hash, 1U);
            hashInteger(hash, static_cast<std::uint32_t>(equipped->slot));
        }
        else if (const auto *installed =
                     std::get_if<InstalledMagazineLocation>(&asset.location))
        {
            hashInteger(hash, 2U);
            hashInteger(hash, installed->weaponAssetId);
        }
        else if(const auto *held=std::get_if<BaseReloadHeldMagazineLocation>(&asset.location))
        {
            hashInteger(hash,16U);hashInteger(hash,static_cast<std::uint32_t>(held->activity.activity));
            hashBytes(hash,held->activity.baseSiteDefinitionId.value());hashBytes(hash,held->activity.activityId);
            hashInteger(hash,held->weaponAssetId);hashBytes(hash,held->actionId);hashInteger(hash,static_cast<std::uint32_t>(held->role));
        }
        else if(const auto *held=std::get_if<TrainingHeldMagazineLocation>(&asset.location))
        {
            hashInteger(hash,17U);hashBytes(hash,held->sessionId);hashInteger(hash,held->weaponAssetId);
            hashBytes(hash,held->actionId);hashInteger(hash,static_cast<std::uint32_t>(held->role));
        }
        else if(const auto *drop=std::get_if<TrainingDroppedMagazineLocation>(&asset.location))
        {hashInteger(hash,18U);hashBytes(hash,drop->sessionId);hashFloat(hash,drop->position.x);hashFloat(hash,drop->position.y);}
        else if (const auto *held = std::get_if<RaidReloadHeldMagazineLocation>(&asset.location))
        {
            hashInteger(hash, 13U); hashBytes(hash, held->raidId); hashBytes(hash, held->spaceId.value());
            hashInteger(hash, held->weaponAssetId); hashBytes(hash, held->actionId);
            hashInteger(hash, static_cast<std::uint32_t>(held->role));
        }
        else if (const auto *drop = std::get_if<RaidDroppedMagazineLocation>(&asset.location))
        {
            hashInteger(hash, 14U); hashBytes(hash, drop->raidId); hashBytes(hash, drop->spaceId.value());
            hashFloat(hash, drop->position.x); hashFloat(hash, drop->position.y);
        }
        else if (const auto *retained = std::get_if<RetainedRaidMagazineLocation>(&asset.location))
        {
            hashInteger(hash, 15U); hashInteger(hash, retained->weaponAssetId);
            hashInteger(hash, static_cast<std::uint32_t>(retained->role));
        }
        else if (const auto *drop = std::get_if<RaidDroppedBackpackLocation>(&asset.location))
        {
            hashInteger(hash, 20U);
            hashBytes(hash, drop->raidId);
            hashBytes(hash, drop->spaceId.value());
            hashFloat(hash, drop->position.x);
            hashFloat(hash, drop->position.y);
        }
        else if (const auto *drop = std::get_if<RaidDroppedBatteryLocation>(&asset.location))
        {
            hashInteger(hash, 12U); hashBytes(hash, drop->raidId); hashBytes(hash, drop->spaceId.value());
            hashFloat(hash, drop->position.x); hashFloat(hash, drop->position.y);
        }
        else if (const auto *battery = std::get_if<InstalledDeviceBatteryLocation>(&asset.location))
        {
            hashInteger(hash, 11U);
            hashInteger(hash, battery->deviceAssetId);
        }
        else if (const auto *component = std::get_if<InstalledWeaponComponentLocation>(&asset.location))
        {
            hashInteger(hash, 8U);
            hashInteger(hash, component->weaponAssetId);
        }
        else if (const auto *mount = std::get_if<InstalledHelmetDeviceLocation>(&asset.location))
        {
            hashInteger(hash, 19U);
            hashInteger(hash, mount->helmetAssetId);
        }
        else if (const auto *ground =
                     std::get_if<RaidGroundAssetLocation>(&asset.location))
        {
            hashInteger(hash, 3U);
            hashBytes(hash, ground->raidId);
            hashInteger(hash, ground->lootSlotIndex);
        }
        else if (const auto *corpse = std::get_if<RaidCorpseContainerAssetLocation>(&asset.location))
        {
            hashInteger(hash, 10U);
            hashBytes(hash, corpse->raidId);
            hashBytes(hash, corpse->spaceId.value());
            hashBytes(hash, corpse->sourceEnemyId);
            if (corpse->sourceKind == RaidCorpseSourceKind::FireSupport) hashBytes(hash, "fire-support-corpse-v1");
            if (corpse->sourceKind == RaidCorpseSourceKind::ArmedScavenger) hashBytes(hash, "armed-scavenger-corpse-v1");
            hashInteger(hash, corpse->deathPosition ? 1U : 0U);
            if (corpse->deathPosition) { hashFloat(hash, corpse->deathPosition->x); hashFloat(hash, corpse->deathPosition->y); }
        }
        else if (const auto *scene = std::get_if<RaidSceneContainerAssetLocation>(&asset.location))
        {
            hashInteger(hash, 9U);
            hashBytes(hash, scene->raidId);
            hashBytes(hash, scene->spaceId.value());
            hashFloat(hash, scene->position.x);
            hashFloat(hash, scene->position.y);
        }
        else if (const auto *service =
                     std::get_if<BaseServiceAssetLocation>(&asset.location))
        {
            hashInteger(hash, 5U);
            hashInteger(hash, service->jobId);
        }
        else if (const auto *baseGround =
                     std::get_if<BaseGroundAssetLocation>(&asset.location))
        {
            hashInteger(hash, 4U);
            hashBytes(hash, baseGround->baseSiteDefinitionId.value());
            if (!baseGround->townRoomId.empty()) hashBytes(hash,baseGround->townRoomId);
            hashFloat(hash, baseGround->position.x);
            hashFloat(hash, baseGround->position.y);
        }
        else if (const auto *lost =
                     std::get_if<LostRaidAssetLocation>(&asset.location))
        {
            hashInteger(hash, 6U);
            hashBytes(hash, lost->recordId);
            hashInteger(hash, static_cast<std::uint32_t>(lost->sourceSlot));
        }
        else
        {
            const auto &task =
                std::get<RecoveryTaskAssetLocation>(asset.location);
            hashInteger(hash, 7U);
            hashInteger(hash, task.taskId);
            hashInteger(hash, static_cast<std::uint32_t>(task.sourceSlot));
        }
    }
    if(profile.basePlayerEffects)
    {hashBytes(hash,"base-player-effects-v1");hashInteger(hash,basePlayerEffectsFingerprint(*profile.basePlayerEffects));}
    if(profile.baseReloadRecovery)
    {
        const auto &r=*profile.baseReloadRecovery;
        hashBytes(hash,"base-reload-recovery-v1");hashInteger(hash,static_cast<std::uint32_t>(r.activity.activity));
        hashBytes(hash,r.activity.baseSiteDefinitionId.value());hashBytes(hash,r.activity.activityId);
        hashInteger(hash,r.weaponAssetId);hashInteger(hash,r.newMagazineAssetId);hashInteger(hash,r.oldMagazineAssetId.value_or(0));hashBytes(hash,r.actionId);
        const auto placement=[&](const StoredAssetLocation &p,ItemOrientation orientation){
            hashInteger(hash,static_cast<std::uint32_t>(p.container.kind));hashInteger(hash,p.container.ownerAssetId);
            hashInteger(hash,p.container.compartmentIndex);hashInteger(hash,p.origin.x);hashInteger(hash,p.origin.y);
            hashInteger(hash,static_cast<std::uint32_t>(orientation));};
        placement(r.newSource,r.newSourceOrientation);hashInteger(hash,r.oldReturn.has_value()?1U:0U);
        if(r.oldReturn)placement(*r.oldReturn,r.oldReturnOrientation);
        hashInteger(hash,static_cast<std::uint32_t>(r.kind));hashInteger(hash,static_cast<std::uint32_t>(r.source));
    }
    if(!profile.baseCorpses.empty())
    {
        hashBytes(hash,"base-empty-corpses-v1");
        for(const auto &c:profile.baseCorpses)
        {
            hashBytes(hash,c.corpseId);hashInteger(hash,static_cast<std::uint32_t>(c.activity.activity));
            hashBytes(hash,c.activity.baseSiteDefinitionId.value());hashBytes(hash,c.activity.activityId);
            hashInteger(hash,c.sourceEnemyId);hashInteger(hash,c.cycleIndex);
            hashFloat(hash,c.position.x);hashFloat(hash,c.position.y);hashFloat(hash,c.size.x);hashFloat(hash,c.size.y);
        }
    }
}

void hashCompletedActions(std::uint64_t &hash, const ProfileState &profile) noexcept
{
    for (const std::string &transaction : profile.committedTransactions)
    {
        hashBytes(hash, transaction);
    }
    for (const std::string &settlement : profile.committedSettlements)
    {
        hashBytes(hash, settlement);
    }
    for (const RescueDefinitionId &rescue : profile.committedRescues)
    {
        hashBytes(hash, rescue.value());
    }
    if (profile.nightRendezvousUnlocked)
        hashBytes(hash, "raid-night-rendezvous-unlocked-v1");
    if (const auto &replacement = profile.fireSupportReplacement)
    {
        hashBytes(hash, "fire-support-replacement-v1");
        hashBytes(hash, replacement->deathSettlementId);
        hashInteger(hash, replacement->readyWorldMinute);
    }
    // Empty migrated archives preserve historical fingerprint-seeded events.
    if (!profile.raidExtractionPermissions.empty())
    {
        hashBytes(hash, "raid-extraction-permissions-1");
        for (const auto &id : profile.raidExtractionPermissions) hashBytes(hash, id.value());
    }
}

void hashRaidIdentity(std::uint64_t &hash, const ProfileState &profile) noexcept
{
    const auto &raid = *profile.pendingRaid;
    if (raid.credentialExtraction)
    {
        const auto &snapshot = *raid.credentialExtraction;
        const auto &definition = snapshot.definition;
        hashBytes(hash, snapshot.rulesVersion);
        hashBytes(hash, definition.permissionId.value());
        hashBytes(hash, definition.investigationPointId);
        hashBytes(hash, definition.investigationSpaceId.value());
        hashFloat(hash, definition.investigationPoint.x);
        hashFloat(hash, definition.investigationPoint.y);
        hashFloat(hash, definition.investigationRadius);
        hashFloat(hash, definition.investigationDurationSeconds);
        hashFloat(hash, definition.extractionPoint.position.x);
        hashFloat(hash, definition.extractionPoint.position.y);
        hashFloat(hash, definition.extractionPoint.size.x);
        hashFloat(hash, definition.extractionPoint.size.y);
        hashFloat(hash, definition.extractionDurationSeconds);
        hashInteger(hash, snapshot.unlockedAtDeploy ? 1U : 0U);
        hashInteger(hash, snapshot.investigationCompleted ? 1U : 0U);
    }
    if (raid.startingAssets)
    {
        ProfileState baseline;
        baseline.stashLayoutVersion = profile.stashLayoutVersion;
        baseline.chestRigLayoutVersion = profile.chestRigLayoutVersion;
        baseline.assets = *raid.startingAssets;
        hashInteger(hash, profileStateFingerprint(baseline));
    }
    hashBytes(hash, raid.raidId);
    hashBytes(hash, raid.settlementId);
    hashBytes(hash, raid.rulesVersion);
    if (raid.firstBatchItemSources) hashBytes(hash, "gunsmith-first-batch-v1");
    if (raid.backpackRecoveryEnabled) hashBytes(hash, "raid-backpack-recovery-v1");
    if (raid.freightBreachEnabled) hashBytes(hash, "raid-freight-breach-route-v1");
    if (raid.hospitalMedicalReserveEnabled) hashBytes(hash, "hospital-medical-reserve-v1");
    if (raid.hospitalNightVisionLoot) hashBytes(hash, "hospital-night-vision-loot-v1");
    if (raid.freightKeyLootSlotId)
    {
        hashBytes(hash, "freight-key-loot-v1");
        hashBytes(hash, *raid.freightKeyLootSlotId);
    }
    if (raid.pickBox)
    {
        hashBytes(hash, "office-lockbox-v1");
        hashInteger(hash, raid.pickBox->containerAssetId);
        hashInteger(hash, raid.pickBox->unlocked ? 1U : 0U);
        hashInteger(hash, raid.pickBox->attempts);
    }
    if (raid.sealedFreightCrate)
    {
        hashBytes(hash, "sealed-freight-crate-v1");
        hashInteger(hash, raid.sealedFreightCrate->containerAssetId);
        hashInteger(hash, raid.sealedFreightCrate->unlocked ? 1U : 0U);
    }
    if (raid.fuelExtractionLootAssetId)
    {
        hashBytes(hash, "fuel-extraction-loot-v1");
        hashInteger(hash, *raid.fuelExtractionLootAssetId);
    }
    hashBytes(hash, raid.mapDefinitionId.value());
    hashInteger(hash, raid.seed);
    hashBytes(hash, raid.spawnExtractionPairId);
    hashBytes(hash, raid.enemyDeploymentId.value());
    hashFloat(hash, raid.playerSpawn.x);
    hashFloat(hash, raid.playerSpawn.y);
    hashFloat(hash, raid.extractionPoint.position.x);
    hashFloat(hash, raid.extractionPoint.position.y);
    hashFloat(hash, raid.extractionPoint.size.x);
    hashFloat(hash, raid.extractionPoint.size.y);
}

void hashRaidLayout(std::uint64_t &hash, const PendingRaidSnapshot &raid) noexcept
{
    hashInteger(hash, raid.spatialLayout.layoutVersion);
    hashInteger(hash, raid.spatialLayout.generationAttempt);
    hashInteger(hash, raid.spatialLayout.layoutHash);
    hashInteger(hash, raid.spatialLayout.usedFallback ? 1U : 0U);
    hashInteger(hash, static_cast<std::uint32_t>(
        raid.spatialLayout.fallbackReason));
    for (const RaidDistrictSnapshot &district :
         raid.spatialLayout.districts)
    {
        hashInteger(hash, district.instanceId);
        hashBytes(hash, district.definitionId);
        hashBytes(hash, district.displayName);
        hashInteger(hash, static_cast<std::uint32_t>(district.kind));
        hashFloat(hash, district.labelPosition.x);
        hashFloat(hash, district.labelPosition.y);
        for (const RaidGridSpan &span : district.cells)
        {
            hashInteger(hash, span.row);
            hashInteger(hash, span.firstColumn);
            hashInteger(hash, span.length);
        }
    }
    for (const RaidTerrainSpan &span : raid.spatialLayout.terrainSpans)
    {
        hashInteger(hash, span.row);
        hashInteger(hash, span.firstColumn);
        hashInteger(hash, span.length);
        hashInteger(hash, static_cast<std::uint32_t>(span.kind));
    }
    for (const RaidOutdoorRoadCell &road : raid.spatialLayout.roadCells)
    {
        hashInteger(hash, road.column);
        hashInteger(hash, road.row);
        hashInteger(hash, static_cast<std::uint32_t>(road.kind));
    }
    for (const ContentRect &blocker :
         raid.spatialLayout.ballisticBlockers)
    {
        hashFloat(hash, blocker.position.x);
        hashFloat(hash, blocker.position.y);
        hashFloat(hash, blocker.size.x);
        hashFloat(hash, blocker.size.y);
    }
    for (const RaidOutdoorPropSnapshot &prop : raid.spatialLayout.props)
    {
        hashInteger(hash, prop.instanceId);
        hashInteger(hash, static_cast<std::uint32_t>(prop.kind));
        hashInteger(hash, static_cast<std::uint32_t>(prop.state));
        hashFloat(hash, prop.bounds.position.x);
        hashFloat(hash, prop.bounds.position.y);
        hashFloat(hash, prop.bounds.size.x);
        hashFloat(hash, prop.bounds.size.y);
        hashInteger(hash, prop.quarterTurns);
        hashInteger(hash, prop.collidable ? 1U : 0U);
    }
    for (const RaidAnchorPlacementSnapshot &placement :
         raid.spatialLayout.anchorPlacements)
    {
        hashBytes(hash, placement.id);
        hashInteger(hash, static_cast<std::uint32_t>(placement.kind));
        hashFloat(hash, placement.bounds.position.x);
        hashFloat(hash, placement.bounds.position.y);
        hashFloat(hash, placement.bounds.size.x);
        hashFloat(hash, placement.bounds.size.y);
        hashInteger(hash, placement.districtInstanceId);
    }
    for (const RaidLandmarkPlacementSnapshot &landmark :
         raid.spatialLayout.landmarks)
    {
        hashBytes(hash, landmark.definitionId);
        hashBytes(hash, landmark.displayName);
        hashFloat(hash, landmark.bounds.position.x);
        hashFloat(hash, landmark.bounds.position.y);
        hashFloat(hash, landmark.bounds.size.x);
        hashFloat(hash, landmark.bounds.size.y);
        hashInteger(hash, landmark.districtInstanceId);
        for (const ContentRect &structure : landmark.structures)
        {
            hashFloat(hash, structure.position.x);
            hashFloat(hash, structure.position.y);
            hashFloat(hash, structure.size.x);
            hashFloat(hash, structure.size.y);
        }
        for (Vec2 socket : landmark.roadSockets)
        {
            hashFloat(hash, socket.x);
            hashFloat(hash, socket.y);
        }
    }
}

void hashRaidEncounters(std::uint64_t &hash, const PendingRaidSnapshot &raid) noexcept
{
    if (raid.fieldClueCache)
    {
        hashBytes(hash, "field-clue-cache");
        hashInteger(hash, raid.fieldClueCache->rewardAssetId);
        if (raid.fieldClueCache->decodedDocumentId) hashInteger(hash, *raid.fieldClueCache->decodedDocumentId);
    }
    for (const auto &barrel : raid.volatileBarrels)
    {
        hashInteger(hash, barrel.id);
        hashFloat(hash, barrel.center.x);
        hashFloat(hash, barrel.center.y);
    }
    for (const auto &scavenger : raid.armedScavengers)
    {
        hashBytes(hash, scavenger.sourceEnemyId);
        hashInteger(hash, scavenger.corpseAssetId);
        hashInteger(hash, scavenger.pistolAssetId);
        hashInteger(hash, scavenger.firstMagazineId);
        hashInteger(hash, scavenger.secondMagazineId);
        if (scavenger.retreatPoint)
        {
            hashBytes(hash, "scavenger-retreat");
            hashFloat(hash, scavenger.retreatPoint->x);
            hashFloat(hash, scavenger.retreatPoint->y);
            hashInteger(hash, scavenger.escaped ? 1U : 0U);
        }
    }
    for (const RaidEnemySnapshot &enemy : raid.enemies)
    {
        hashFloat(hash, enemy.position.x);
        hashFloat(hash, enemy.position.y);
        hashFloat(hash, enemy.size.x);
        hashFloat(hash, enemy.size.y);
        hashInteger(hash, enemy.maximumHealth);
        hashBytes(hash, enemy.spaceId.value());
        hashBytes(hash, enemy.encounterGroupInstanceId);
        hashBytes(hash, enemy.sourceEnemyId);
        if (enemy.torsoArmor) {
            hashBytes(hash, "torso-armor");
            hashInteger(hash, enemy.torsoArmor->protectionRequirement);
            hashInteger(hash, enemy.torsoArmor->durability);
            hashInteger(hash, enemy.torsoArmor->durabilityLossBasisPoints);
        }
        if (enemy.variant)
        {
            hashBytes(hash, "frozen-enemy-variant-v1");
            hashBytes(hash, enemyVariantDefinitionId(enemy.variant->kind));
            hashFloat(hash, enemy.variant->movement.normalMoveSpeed);
            hashInteger(hash, static_cast<std::uint32_t>(enemy.variant->movement.visiblePursuitMoveSpeed.has_value()));
            if (enemy.variant->movement.visiblePursuitMoveSpeed)
                hashFloat(hash, *enemy.variant->movement.visiblePursuitMoveSpeed);
            hashInteger(hash, enemy.variant->movement.attackProfileVersion);
        }
    }
    for (const RaidEncounterGroupSnapshot &group : raid.encounterGroups)
    {
        hashBytes(hash, group.instanceId);
        hashBytes(hash, group.definitionId);
        hashInteger(hash, static_cast<std::uint32_t>(group.kind));
        hashBytes(hash, group.spaceId.value());
        hashFloat(hash, group.homePosition.x);
        hashFloat(hash, group.homePosition.y);
        for (Vec2 point : group.patrolPoints)
        {
            hashFloat(hash, point.x);
            hashFloat(hash, point.y);
        }
        for (std::uint32_t memberIndex : group.memberEnemyIndices)
            hashInteger(hash, memberIndex);
        hashFloat(hash, group.activationDistance);
    }
    if (raid.highRiskCrisis.has_value())
    {
        const RaidHighRiskCrisisSnapshot &crisis =
            *raid.highRiskCrisis;
        hashBytes(hash, crisis.definitionId);
        hashBytes(hash, crisis.displayName);
        hashBytes(hash, crisis.warning);
        hashInteger(hash, crisis.districtInstanceId);
        hashBytes(hash, crisis.resourcePointInstanceId);
        hashFloat(hash, crisis.focusArea.position.x);
        hashFloat(hash, crisis.focusArea.position.y);
        hashFloat(hash, crisis.focusArea.size.x);
        hashFloat(hash, crisis.focusArea.size.y);
        hashFloat(hash, crisis.initialWaveDelaySeconds);
        hashFloat(hash, crisis.waveIntervalSeconds);
        hashInteger(hash, crisis.waveSize);
        hashInteger(hash, crisis.activeEnemyCap);
        hashBytes(hash, crisis.advancedLootTableId.value());
        for (const RaidHighRiskPressureSpawnSnapshot &spawn :
             crisis.pressureSpawns)
        {
            hashBytes(hash, spawn.anchorId);
            hashFloat(hash, spawn.position.x);
            hashFloat(hash, spawn.position.y);
            hashFloat(hash, spawn.size.x);
            hashFloat(hash, spawn.size.y);
            hashInteger(hash, spawn.maximumHealth);
        }
        if (const auto &blockade = crisis.roadBlockade)
        {
            hashBytes(hash, "road_blockade");
            hashFloat(hash, blockade->bounds.position.x);
            hashFloat(hash, blockade->bounds.position.y);
            hashFloat(hash, blockade->bounds.size.x);
            hashFloat(hash, blockade->bounds.size.y);
            hashFloat(hash, blockade->routeEntry.x);
            hashFloat(hash, blockade->routeEntry.y);
            hashFloat(hash, blockade->routeExit.x);
            hashFloat(hash, blockade->routeExit.y);
            hashFloat(hash, blockade->detourExtraDistance);
            for (const auto point : blockade->detourCorners)
            {
                hashFloat(hash, point.x);
                hashFloat(hash, point.y);
            }
        }
    }
}

void hashRaidLootAndRescue(std::uint64_t &hash, const PendingRaidSnapshot &raid) noexcept
{
    for (const RaidLootSnapshot &loot : raid.loot)
    {
        hashInteger(hash, loot.assetId);
        hashBytes(hash, loot.definitionId.value());
        hashInteger(hash, loot.quantity);
        hashInteger(hash, loot.slotIndex);
        hashFloat(hash, loot.position.x);
        hashFloat(hash, loot.position.y);
        hashInteger(hash, loot.requiresHighRisk ? 1U : 0U);
        hashInteger(hash, loot.collected ? 1U : 0U);
        hashBytes(hash, loot.spaceId.value());
        hashBytes(hash, loot.resourcePointInstanceId);
        hashInteger(hash, loot.resourcePointSlotIndex);
        hashInteger(hash, loot.sceneContainerAssetId);
        hashInteger(hash, loot.corpseContainerAssetId);
    }
    for (const RaidInteriorSnapshot &interior : raid.interiors)
    {
        hashBytes(hash, interior.id.value());
        hashBytes(hash, interior.displayName);
        hashInteger(hash, interior.layoutKnown ? 1U : 0U);
        hashFloat(hash, interior.worldSize.x);
        hashFloat(hash, interior.worldSize.y);
        hashFloat(hash, interior.exteriorEntrance.position.x);
        hashFloat(hash, interior.exteriorEntrance.position.y);
        hashFloat(hash, interior.exteriorEntrance.size.x);
        hashFloat(hash, interior.exteriorEntrance.size.y);
        hashFloat(hash, interior.exteriorReturn.x);
        hashFloat(hash, interior.exteriorReturn.y);
        hashFloat(hash, interior.interiorSpawn.x);
        hashFloat(hash, interior.interiorSpawn.y);
        hashFloat(hash, interior.interiorExit.position.x);
        hashFloat(hash, interior.interiorExit.position.y);
        hashFloat(hash, interior.interiorExit.size.x);
        hashFloat(hash, interior.interiorExit.size.y);
        for (const ContentRect &blocker : interior.ballisticBlockers)
        {
            hashFloat(hash, blocker.position.x);
            hashFloat(hash, blocker.position.y);
            hashFloat(hash, blocker.size.x);
            hashFloat(hash, blocker.size.y);
        }
    }
    for (AssetInstanceId root : raid.carriedRootAssetIds)
    {
        hashInteger(hash, root);
    }
    const auto hashRescue = [&](const RaidRescueSnapshot &rescue)
    {
        hashBytes(hash, rescue.definitionId.value());
        hashInteger(hash, static_cast<std::uint32_t>(rescue.subjectKind));
        hashFloat(hash, rescue.transferPoint.position.x);
        hashFloat(hash, rescue.transferPoint.position.y);
        hashFloat(hash, rescue.transferPoint.size.x);
        hashFloat(hash, rescue.transferPoint.size.y);
        hashFloat(hash, rescue.interactionDurationSeconds);
        hashInteger(hash, rescue.ordinaryResidentCount);
        hashInteger(hash, rescue.injuredResidentCount);
        hashInteger(hash, static_cast<std::uint32_t>(rescue.profession));
        hashInteger(hash, rescue.secured ? 1U : 0U);
        if (rescue.escortStart)
        {
            hashBytes(hash, "hospital-survivor-escort");
            hashFloat(hash, rescue.escortStart->x);
            hashFloat(hash, rescue.escortStart->y);
        }
    };
    if (raid.rescue)
        hashRescue(*raid.rescue);
    if (raid.fireSupportReplacementSource)
    {
        hashBytes(hash, "fire-support-replacement-rescue-v1");
        hashBytes(hash, *raid.fireSupportReplacementSource);
    }
    if (const auto &support = raid.fireSupport)
    {
        hashBytes(hash, "fire-support-loans-v1");
        hashInteger(hash, support->containerAssetId);
        const auto hashLoan = [&](const RaidFireSupportLoan &loan) {
            hashInteger(hash, loan.assetId);
            hashInteger(hash, loan.returnOrigin.x);
            hashInteger(hash, loan.returnOrigin.y);
            hashInteger(hash, static_cast<std::uint32_t>(loan.originalOrientation));
        };
        hashLoan(support->rifle);
        hashInteger(hash, support->spareMagazine ? 1U : 0U);
        if (support->spareMagazine) hashLoan(*support->spareMagazine);
    }
    if (raid.nightRendezvous)
    {
        hashBytes(hash, "raid-night-rendezvous-v1");
        hashRescue(*raid.nightRendezvous);
    }
}

void hashRaidRecoveryAndTravel(std::uint64_t &hash, const PendingRaidSnapshot &raid) noexcept
{
    if (raid.selfRecovery.has_value())
    {
        const RaidSelfRecoverySnapshot &recovery = *raid.selfRecovery;
        hashBytes(hash, recovery.sourceRecord.recordId);
        hashBytes(hash, recovery.sourceRecord.raidId);
        hashBytes(hash, recovery.sourceRecord.settlementId);
        hashBytes(hash, recovery.sourceRecord.mapDefinitionId.value());
        hashBytes(hash, recovery.sourceRecord.difficulty);
        hashInteger(hash, static_cast<std::uint32_t>(
            recovery.sourceRecord.outcome));
        hashInteger(hash, recovery.sourceRecord.createdWorldMinute);
        hashInteger(hash,
            recovery.sourceRecord.subsequentRaidSettlementCount);
        if (recovery.sourceRecord.kind == LostRaidRecordKind::FireSupport) hashBytes(hash, "fire-support-loss-v1");
        if (recovery.sourceRecord.kind == LostRaidRecordKind::SpecialistSupport || recovery.sourceRecord.kind == LostRaidRecordKind::SpecialistSniper)
            hashInteger(hash, static_cast<unsigned>(recovery.sourceRecord.kind));
        hashFloat(hash, recovery.cachePosition.x);
        hashFloat(hash, recovery.cachePosition.y);
        hashFloat(hash, recovery.interactionDurationSeconds);
        hashInteger(hash, recovery.opened ? 1U : 0U);
        for (const RaidSelfRecoveryRootSnapshot &root : recovery.roots)
        {
            hashInteger(hash, root.assetId);
            hashInteger(hash, static_cast<std::uint32_t>(root.sourceSlot));
            hashInteger(hash, root.lootSlotIndex);
            hashFloat(hash, root.position.x);
            hashFloat(hash, root.position.y);
        }
        if (recovery.pursuit)
        {
            const auto &pursuit = *recovery.pursuit;
            hashBytes(hash, "lost_weapon_pursuit");
            const auto hashPoint = [&](Vec2 point)
            {
                hashFloat(hash, point.x);
                hashFloat(hash, point.y);
            };
            hashPoint(pursuit.carrierSpawn);
            for (const Vec2 point : pursuit.patrolPoints)
                hashPoint(point);
            hashPoint(pursuit.searchArea.position);
            hashPoint(pursuit.searchArea.size);
            hashPoint(pursuit.fallbackSearchPosition);
            hashInteger(hash, pursuit.corpseAssetId);
            hashInteger(hash, pursuit.deathPosition ? 1U : 0U);
            if (pursuit.deathPosition)
                hashPoint(*pursuit.deathPosition);
            hashInteger(hash, pursuit.claimed ? 1U : 0U);
        }
    }
    if (raid.outpostRestoration.has_value())
    {
        hashBytes(
            hash,
            raid.outpostRestoration->outpostDefinitionId.value());
        hashInteger(
            hash,
            raid.outpostRestoration->objectiveSecured ? 1U : 0U);
    }
    if (raid.baseSiteClearance.has_value())
    {
        hashBytes(
            hash,
            raid.baseSiteClearance->baseSiteDefinitionId.value());
        hashInteger(
            hash,
            raid.baseSiteClearance->objectiveSecured ? 1U : 0U);
    }
    hashInteger(hash, raid.startingHealth);
    hashInteger(hash, static_cast<std::uint32_t>(
        raid.startingMedicalStatus.bleeding));
    hashInteger(hash, raid.startingMedicalStatus.lightBleedingRemainingMs);
    hashInteger(hash, raid.startingMedicalStatus.bleedingDamageRemainingMs);
    hashInteger(hash, raid.startingMedicalStatus.painkillerRemainingMs);
    hashInteger(hash, raid.startingMedicalStatus.painScreamRemainingMs);
    if (raid.startingMedicalStatus.legFractured) hashBytes(hash, "leg-fracture-v1");
    for (bool selected : raid.intelligence.selected)
    {
        hashInteger(hash, static_cast<std::uint32_t>(selected));
    }
    if (raid.fieldIntelligenceTrade)
    {
        const auto &trade = *raid.fieldIntelligenceTrade;
        hashBytes(hash, "field-intelligence-trade");
        hashFloat(hash, trade.position.x);
        hashFloat(hash, trade.position.y);
        hashInteger(hash, static_cast<std::uint32_t>(trade.extraCategory));
        hashInteger(hash, trade.balance);
        hashInteger(hash, trade.fileSold ? 1U : 0U);
        hashInteger(hash, trade.frontierTransportPurchased ? 1U : 0U);
        hashInteger(hash, trade.transportPurchased ? 1U : 0U);
        hashInteger(hash, trade.extraPurchased ? 1U : 0U);
        if (trade.hasBarteredOffer())
        {
            hashBytes(hash, "riverside-barter");
            for (const bool exchanged : trade.bartered)
                hashInteger(hash, exchanged ? 1U : 0U);
        }
    }
    hashInteger(hash, raid.travel.outboundMinutes);
    hashInteger(hash, raid.travel.returnMinutes);
    hashInteger(hash, raid.travel.failureRegroupMinutes);
    hashInteger(hash,
                raid.travel.startingWorldClock.elapsedWorldMinutes);
    for (const auto &[mapId, counts] :
         raid.travel.startingRaidIntelligence.counts)
    {
        hashBytes(hash, mapId.value());
        for (std::uint32_t count : counts)
        {
            hashInteger(hash, count);
        }
    }
    for (const RegionRouteDefinitionId &routeId :
         raid.travel.routeIds)
    {
        hashBytes(hash, routeId.value());
    }
    hashBytes(
        hash,
        raid.travel.startingRegionalOperations.activeBaseNodeId.value());
    hashBytes(
        hash,
        raid.travel.startingRegionalOperations.technologyCore.instanceId);
    hashBytes(
        hash,
        raid.travel.startingRegionalOperations.technologyCore
            .baseSiteDefinitionId.value());
    for (const auto &[siteId, state] :
         raid.travel.startingRegionalOperations.baseSites)
    {
        hashBytes(hash, siteId.value());
        hashInteger(hash, state.unlocked ? 1U : 0U);
        hashInteger(hash, state.uniqueFeatureRepaired ? 1U : 0U);
    }
    for (const auto &[outpostId, state] :
         raid.travel.startingRegionalOperations.outposts)
    {
        hashBytes(hash, outpostId.value());
        hashInteger(hash, state.unlocked ? 1U : 0U);
        hashInteger(hash, state.established ? 1U : 0U);
        hashInteger(hash, state.disrupted ? 1U : 0U);
        for (std::uint32_t count : state.assignedStaff)
        {
            hashInteger(hash, count);
        }
        hashInteger(hash, state.shortcutOperationsSinceRestoration);
    }
    if (raid.basePerimeterSweep.has_value())
    {
        hashBytes(
            hash,
            raid.basePerimeterSweep->baseSiteDefinitionId.value());
        hashInteger(
            hash,
            raid.basePerimeterSweep->threatReductionUnits);
        hashInteger(
            hash,
            raid.basePerimeterSweep->objectiveSecured ? 1U : 0U);
    }
}

void hashRaidBaseSnapshot(std::uint64_t &hash, const PendingRaidSnapshot &raid) noexcept
{
    hashInteger(hash, raid.travel.startingBaseSiege.raidThreatUnits);
    hashInteger(
        hash, raid.travel.startingBaseSiege.populationThreatUnits);
    hashInteger(hash, raid.travel.startingBaseSiege.siteThreatUnits);
    hashInteger(hash, raid.travel.startingBaseSiege.resolvedDayCount);
    hashInteger(hash, raid.travel.startingBaseSiege.safeUntilWorldMinute);
    hashInteger(
        hash, raid.travel.startingBaseSiege.warningActive ? 1U : 0U);
    hashInteger(
        hash, raid.travel.startingBaseSiege.warningRemainingSeconds);
    hashInteger(hash, raid.travel.startingBaseSiege.siegeSequence);
    hashInteger(
        hash,
        raid.travel.startingBaseSiege.autoDefensePresetSaved ? 1U : 0U);
    hashInteger(hash, static_cast<std::uint32_t>(
        raid.travel.startingBaseSiege.lastOutcome));
    hashInteger(hash, raid.travel.startingBaseSiege.lastSecuritySpent);
    hashInteger(hash, raid.travel.startingBaseSiege.lastPopulationLost);
    hashInteger(hash, raid.travel.startingBaseSiege.lastResolvedSequence);
    hashInteger(hash, raid.travel.startingBaseResources.pool.food);
    hashInteger(hash, raid.travel.startingBaseResources.pool.hygiene);
    hashInteger(hash, raid.travel.startingBaseResources.pool.morale);
    hashInteger(hash, raid.travel.startingBaseResources.pool.security);
    hashInteger(hash,
                raid.travel.startingBaseResources.lastShortfall.food);
    hashInteger(hash,
                raid.travel.startingBaseResources.lastShortfall.hygiene);
    hashInteger(hash,
                raid.travel.startingBaseResources.lastShortfall.morale);
    hashInteger(hash,
                raid.travel.startingBaseResources.lastShortfall.security);
    hashInteger(hash,
                raid.travel.startingBaseResources
                    .resolvedDemandCycleCount);
    hashInteger(hash, raid.travel.startingBasePriority.cycleIndex);
    hashInteger(hash,
                raid.travel.startingBasePriority.frozenPopulation);
    for (const BasePriorityWishState &wish :
         raid.travel.startingBasePriority.wishes)
    {
        hashBytes(hash, wish.definitionId.value());
        hashInteger(hash, wish.fulfilled ? 1U : 0U);
    }
    hashInteger(hash,
                raid.travel.startingBasePriority.missedCycleCount);
    hashInteger(hash,
                raid.travel.startingBasePriority.migratedLegacyCycle
                    ? 1U : 0U);
    hashInteger(hash, static_cast<std::uint32_t>(
        raid.travel.startingBaseMorale.tier));
    hashInteger(hash, static_cast<std::uint32_t>(
        raid.travel.startingBaseMorale.trend));
    hashInteger(hash, raid.travel.startingBaseMorale.resolvedDayCount);
    hashInteger(hash, raid.travel.startingBaseMorale.consecutiveLowDays);
    hashInteger(hash, raid.travel.startingBaseMorale.supportedRecoveryDays);
    hashInteger(hash,
                raid.travel.startingBaseMorale.pendingFulfilledWishCount);
    hashInteger(hash,
                raid.travel.startingBaseMorale.pendingMissedWishCount);
    hashInteger(hash,
                raid.travel.startingBaseMorale.pendingPositiveEventCount);
    hashInteger(hash,
                raid.travel.startingBaseMorale.pendingNegativeEventCount);
    hashInteger(hash,
                raid.travel.startingBaseMorale.lastLedger.dayIndex);
    hashInteger(hash,
                raid.travel.startingBaseMorale.lastLedger
                    .resourceShortfall.food);
    hashInteger(hash,
                raid.travel.startingBaseMorale.lastLedger
                    .resourceShortfall.hygiene);
    hashInteger(hash,
                raid.travel.startingBaseMorale.lastLedger
                    .resourceShortfall.morale);
    hashInteger(hash,
                raid.travel.startingBaseMorale.lastLedger
                    .resourceShortfall.security);
    hashInteger(hash,
                raid.travel.startingBaseMorale.lastLedger.bedShortfall);
    hashInteger(hash,
                raid.travel.startingBaseMorale.lastLedger
                    .fulfilledWishCount);
    hashInteger(hash,
                raid.travel.startingBaseMorale.lastLedger
                    .missedWishCount);
    hashInteger(hash,
                raid.travel.startingBaseMorale.lastLedger
                    .positiveEventCount);
    hashInteger(hash,
                raid.travel.startingBaseMorale.lastLedger
                    .negativeEventCount);
    hashInteger(hash,
                raid.travel.startingBaseMorale.lastLedger.netScore);
    if (raid.travel.startingBaseMorale.lastLedger.rationPolicyLimited)
        hashBytes(hash, "starting-ration-cap");
    hashBytes(hash,
              raid.travel.startingBaseCommunityEvent.definitionId.value());
    hashInteger(hash, raid.travel.startingBaseCommunityEvent.cycleIndex);
    hashInteger(hash,
                raid.travel.startingBaseConstruction.materialUnits);
    hashInteger(hash,
                raid.travel.startingBaseConstruction.dormitoryLevel);
    hashInteger(hash,
                raid.travel.startingBaseConstruction.kitchenWaterLevel);
    hashInteger(hash,
                raid.travel.startingBaseConstruction.workshopLevel);
    hashInteger(hash,
                raid.travel.startingBaseConstruction.medicalLevel);
    for (const auto &[definitionId, placement] :
         raid.travel.startingBaseConstruction.facilities)
    {
        hashBytes(hash, definitionId.value());
        hashInteger(hash, static_cast<std::uint32_t>(placement));
    }
    for (const auto &[definitionId, reserveStarted] : raid.travel
             .startingBaseConstruction
             .facilityReserveStartedWorldMinutes)
    {
        hashBytes(hash, definitionId.value());
        hashInteger(hash, reserveStarted);
    }
    hashInteger(hash,
                raid.travel.startingBaseWorkforce.workshopWorker.has_value()
                    ? 1U
                    : 0U);
    if (raid.travel.startingBaseWorkforce.workshopWorker.has_value())
    {
        hashInteger(hash, static_cast<std::uint32_t>(
            *raid.travel.startingBaseWorkforce.workshopWorker));
    }
    hashInteger(hash,
                raid.travel.startingBaseWorkforce.medicalWorker.has_value()
                    ? 1U
                    : 0U);
    if (raid.travel.startingBaseWorkforce.medicalWorker.has_value())
    {
        hashInteger(hash, static_cast<std::uint32_t>(
            *raid.travel.startingBaseWorkforce.medicalWorker));
    }
    if (raid.travel.startingBaseConstruction.activeProject.has_value())
    {
        const ActiveBaseConstructionProject &project =
            *raid.travel.startingBaseConstruction.activeProject;
        hashBytes(hash, project.definitionId.value());
        hashInteger(hash, project.lockedMaterialUnits);
        hashInteger(hash, project.committedWorkers);
        hashInteger(hash, project.startedWorldMinute);
        hashInteger(hash, project.completionWorldMinute);
    }
    hashInteger(hash, raid.travel.startingBedCapacity);
    hashInteger(hash, raid.travel.startingInjuredResidents);
    for (std::uint32_t count :
         raid.travel.startingInjuredByProfession)
    {
        hashInteger(hash, count);
    }
    if (raid.travel.startingResidentMedical.activeTreatment.has_value())
    {
        const ActiveResidentTreatment &treatment =
            *raid.travel.startingResidentMedical.activeTreatment;
        hashInteger(hash, treatment.jobId);
        hashInteger(hash, treatment.startedWorldMinute);
        hashInteger(hash, treatment.completionWorldMinute);
        hashInteger(hash, treatment.consumedContribution);
        if (treatment.usesMedicalReserve)
            hashBytes(hash, "resident-treatment-medical-reserve-v1");
        hashInteger(hash, static_cast<std::uint32_t>(
            treatment.patientProfession));
        hashInteger(hash, static_cast<std::uint32_t>(
            treatment.workerProfession));
        if (treatment.emergencyPowerBonusMinutes)
        {
            hashBytes(hash, "base-medical-power-bonus-v1");
            hashInteger(hash, treatment.emergencyPowerBonusMinutes);
        }
    }
    if (raid.travel.startingEmergencyPower)
        hashEmergencyPower(hash, *raid.travel.startingEmergencyPower);
    if (raid.travel.startingManufacturingPowerBonusMinutes)
    {
        hashBytes(hash, "base-workshop-power-bonus-v1");
        hashInteger(hash, raid.travel.startingManufacturingPowerBonusMinutes);
    }
}

void hashSettlementAndSquad(std::uint64_t &hash, const ProfileState &profile) noexcept
{
    if (profile.lastRaidResult.has_value())
    {
        if (const auto &support = profile.lastRaidResult->fireSupport)
        {
            hashBytes(hash, "fire-support-result-v1");
            hashInteger(hash, support->died ? 1U : 0U);
            hashInteger(hash, support->returnedLoanCount);
            hashBytes(hash, support->lostRecordId.value_or(""));
        }
        if (profile.lastRaidResult->fuelExtractionPaid)
            hashBytes(hash, "fuel-extraction-paid-v1");
        for (const auto &id : profile.lastRaidResult->unlockedExtractionPermissions)
            hashBytes(hash, id.value());
        hashBytes(hash, profile.lastRaidResult->settlementId);
        hashInteger(hash, static_cast<std::uint32_t>(
            profile.lastRaidResult->outcome));
        for (const ItemDefinitionId &id :
             profile.lastRaidResult->returnedItemDefinitionIds)
        {
            hashBytes(hash, id.value());
        }
        hashInteger(hash, profile.lastRaidResult->currencyDelta);
        hashInteger(hash, profile.lastRaidResult->travelMinutesApplied);
        hashInteger(hash, profile.lastRaidResult->rescuedOrdinaryResidents);
        hashInteger(hash, profile.lastRaidResult->rescuedInjuredResidents);
        hashBytes(hash,
                  profile.lastRaidResult->lostRaidRecordId.value_or(""));
        hashInteger(
            hash,
            profile.lastRaidResult->baseThreatReducedUnits);
    }
    for (const auto &[role, member] : profile.squadRoster) {
        hashBytes(hash, "squad-resident-v1");
        hashInteger(hash, static_cast<unsigned>(role));
        hashInteger(hash, static_cast<unsigned>(member.status));
        hashInteger(hash, member.replacementReadyMinute);
        hashInteger(hash, member.generation);
    }
    const auto hashPatient = [&](const BaseResidentMedicalState &medical) {
        if (medical.activeTreatment && medical.activeTreatment->squadPatient) {
            hashBytes(hash, "squad-patient-v1");
            hashInteger(hash, static_cast<unsigned>(*medical.activeTreatment->squadPatient));
        }
    };
    hashPatient(profile.residentMedical);
    if (const auto &raid = profile.pendingRaid) {
        hashPatient(raid->travel.startingResidentMedical);
        if (raid->specialistRescue) {
            hashBytes(hash, "specialist-rescue-v1");
            hashInteger(hash, static_cast<unsigned>(*raid->specialistRescue));
        }
        for (auto role : raid->squadOrder) {
            hashBytes(hash, "squad-slot-v1");
            hashInteger(hash, static_cast<unsigned>(role));
        }
        const auto hashLoan = [&](const RaidFireSupportLoan &loan) {
            hashInteger(hash, loan.assetId);
            hashInteger(hash, loan.returnOrigin.x);
            hashInteger(hash, loan.returnOrigin.y);
            hashInteger(hash, static_cast<unsigned>(loan.originalOrientation));
        };
        if (raid->fireSupportHealth != 100 || !raid->fireSupportCargo.empty()) {
            hashBytes(hash, "fire-support-field-state-v1");
            hashInteger(hash, raid->fireSupportHealth);
            hashInteger(hash, raid->fireSupportCargo.size());
            for (const auto &loan : raid->fireSupportCargo) hashLoan(loan);
        }
        for (const auto &member : raid->squadMembers) {
            hashBytes(hash, "squad-member-v1");
            hashInteger(hash, static_cast<unsigned>(member.role));
            hashInteger(hash, member.health);
            hashInteger(hash, member.containerAssetId);
            hashLoan(member.weapon);
            hashInteger(hash, member.cargo.size());
            for (const auto &loan : member.cargo) hashLoan(loan);
        }
    }
    if (profile.lastRaidResult) {
        for (const auto &[role, result] : profile.lastRaidResult->squadResults) {
            hashBytes(hash, "squad-result-v1");
            hashInteger(hash, static_cast<unsigned>(role));
            hashInteger(hash, result.died ? 1U : 0U);
            hashInteger(hash, result.returnedLoanCount);
            if (result.lostRecordId) hashBytes(hash, *result.lostRecordId);
        }
    }
}
}

std::uint64_t profileStateFingerprint(const ProfileState &profile) noexcept
{
    std::uint64_t hash = 1469598103934665603ULL;
    // This order is part of the saved profile fingerprint and seeded events.
    hashHomeAndWishes(hash, profile);
    hashIdentityAndRegionalState(hash, profile);
    hashDefenseAndPerimeter(hash, profile);
    hashFacilitiesAndServices(hash, profile);
    hashLostRecords(hash, profile);
    hashAssets(hash, profile);
    hashCompletedActions(hash, profile);
    if (profile.pendingRaid)
    {
        hashRaidIdentity(hash, profile);
        hashRaidLayout(hash, *profile.pendingRaid);
        hashRaidEncounters(hash, *profile.pendingRaid);
        hashRaidLootAndRescue(hash, *profile.pendingRaid);
        hashRaidRecoveryAndTravel(hash, *profile.pendingRaid);
        hashRaidBaseSnapshot(hash, *profile.pendingRaid);
    }
    hashSettlementAndSquad(hash, profile);
    return hash;
}
