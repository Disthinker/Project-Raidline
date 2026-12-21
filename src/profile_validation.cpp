#include "gun_presets.h"
#include "profile_validation.h"
#include "base_corpse_domain.h"
#include "base_construction_domain.h"
#include "base_defense_ownership.h"
#include "base_facility_layout_domain.h"
#include "base_fortification_domain.h"
#include "base_morale_domain.h"
#include "base_population_domain.h"
#include "base_resident_medical_domain.h"
#include "base_resource_domain.h"
#include "base_wish_expedition.h"
#include "base_workforce_domain.h"
#include "home_founding_domain.h"
#include "inventory_domain.h"
#include "raid_fire_support_domain.h"
#include "raid_squad_domain.h"
#include "regional_operations_domain.h"
#include "tactical_device_domain.h"
#include "weapon_ammo_domain.h"
#include "weapon_component_domain.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

namespace profile_validation
{
bool validBasePriorityState(
    const BasePriorityState &state,
    std::uint64_t elapsedWorldMinutes,
    const ContentRegistry &content) noexcept
{
    try
    {
        const auto &definitions = content.basePriorities();
        const std::uint64_t cycleMinutes =
            content.basePriorityCycleMinutes();
        if (state.wishes.empty() || definitions.empty() ||
            cycleMinutes == 0U)
        {
            return false;
        }
        const std::uint64_t expectedCycle =
            elapsedWorldMinutes <= kInitialWorldMinute
                ? 0U
                : (elapsedWorldMinutes - kInitialWorldMinute) /
                      cycleMinutes;
        if (state.cycleIndex != expectedCycle ||
            state.frozenPopulation > kMaximumOrdinaryResidents ||
            state.wishes.size() > 3U)
        {
            return false;
        }
        std::set<BasePriorityDefinitionId> unique;
        if (state.focus && !isBaseWishActive(state, *state.focus))
            return false;
        for (const BasePriorityWishState &wish : state.wishes)
        {
            if (!wish.definitionId.valid() ||
                !unique.insert(wish.definitionId).second ||
                content.basePriority(wish.definitionId).id != wish.definitionId)
            {
                return false;
            }
        }
        if (state.migratedLegacyCycle)
        {
            return state.wishes.size() == 1U;
        }
        const std::vector<BasePriorityDefinitionId> expected =
            selectBasePriorityDefinitions(
                expectedCycle,
                state.frozenPopulation,
                content);
        return state.wishes.size() == expected.size();
    }
    catch (...)
    {
        return false;
    }
}

bool validPowerJobBonus(std::uint32_t bonus, std::uint64_t start, std::uint64_t finish,
                        std::uint64_t current) noexcept
{
    return start <= current && start < finish && bonus <= current - start &&
        bonus <= (finish - start) / 2U + (finish - start) % 2U;
}

bool validResidentTreatmentCost(
    const ActiveResidentTreatment &treatment, const ContentRegistry &content)
{
    if (treatment.usesMedicalReserve)
        return supportsHospitalMedicalReserveContent(content.contentVersion()) &&
            treatment.consumedContribution == 0U;
    return treatment.consumedContribution >= content.residentMedical().requiredContribution;
}

bool validEmergencyPower(
    const BaseEmergencyPowerState &power, const BaseConstructionState &construction,
    std::uint64_t minute, std::optional<BaseServiceJobId> workshop,
    std::optional<BaseServiceJobId> medical)
{
    const auto generator = construction.facilities.find(kBaseGeneratorFacilityId);
    if (generator == construction.facilities.end() || power.remainingMinutes == 0 ||
        power.remainingMinutes > 180U || power.advancedThroughWorldMinute > minute ||
        (power.target != BaseEmergencyPowerTarget::Workshop &&
         power.target != BaseEmergencyPowerTarget::ResidentMedical))
        return false;
    if (!power.activeJobId) return true;
    const bool isWorkshop = power.target == BaseEmergencyPowerTarget::Workshop;
    static const BaseFacilityDefinitionId workshopId{"base_facility.workshop"};
    static const BaseFacilityDefinitionId medicalId{"base_facility.medical"};
    const auto targetFacility = construction.facilities.find(isWorkshop ? workshopId : medicalId);
    return generator->second == BaseConstructionState::FacilityPlacement::Installed &&
        targetFacility != construction.facilities.end() &&
        targetFacility->second == BaseConstructionState::FacilityPlacement::Installed &&
        power.activeJobId == (isWorkshop ? workshop : medical);
}

bool validBaseMoraleSnapshot(
    const BaseMoraleState &morale,
    const BaseCommunityEventState &event,
    std::string_view profileId,
    const WorldClockState &worldClock,
    const ContentRegistry &content) noexcept
{
    try
    {
        const WorldClockProjection clock = projectWorldClock(worldClock);
        const bool validTier =
            morale.tier == BaseMoraleTier::Low ||
            morale.tier == BaseMoraleTier::Stable ||
            morale.tier == BaseMoraleTier::High;
        const bool validTrend =
            morale.trend == BaseMoraleTrend::Falling ||
            morale.trend == BaseMoraleTrend::Steady ||
            morale.trend == BaseMoraleTrend::Rising;
        const BaseResourceBundle &shortfall =
            morale.lastLedger.resourceShortfall;
        const std::uint64_t expectedCycle =
            clock.completedDays / content.baseMorale().eventCycleDays;
        return validTier && validTrend &&
            morale.resolvedDayCount <= clock.completedDays &&
            morale.supportedRecoveryDays <
                content.baseMorale().recoveryDaysFromLow &&
            (morale.tier == BaseMoraleTier::Low ||
             morale.consecutiveLowDays == 0U) &&
            morale.lastLedger.dayIndex <= morale.resolvedDayCount &&
            morale.lastLedger.bedShortfall <= kMaximumOrdinaryResidents &&
            morale.lastLedger.netScore >= -9 &&
            morale.lastLedger.netScore <= 9 &&
            shortfall.food <= kMaximumBaseResource &&
            shortfall.hygiene <= kMaximumBaseResource &&
            shortfall.morale <= kMaximumBaseResource &&
            shortfall.security <= kMaximumBaseResource &&
            event.definitionId.valid() &&
            event.cycleIndex == expectedCycle &&
            event.definitionId == selectBaseCommunityEvent(
                profileId,
                expectedCycle,
                content);
    }
    catch (...)
    {
        return false;
    }
}

bool validIntelligenceArchive(const ContentRegistry &content,
                              const RaidIntelligenceArchiveState &archive) noexcept
{
    for (const auto &[mapId, counts] : archive.counts)
    {
        try
        {
            static_cast<void>(content.map(mapId));
        }
        catch (...)
        {
            return false;
        }
        bool ownsAnyIntelligence = false;
        for (std::uint32_t count : counts)
        {
            if (count > kRaidIntelligenceArchiveLimit)
            {
                return false;
            }
            ownsAnyIntelligence = ownsAnyIntelligence || count > 0U;
        }
        if (!ownsAnyIntelligence)
        {
            return false;
        }
    }
    return true;
}

bool validLostRecordMetadata(const ProfileState &profile, const ContentRegistry &content,
                             const LostRaidRecord &record)
{
    bool mapPublished{};
    try
    {
        static_cast<void>(content.map(record.mapDefinitionId));
        mapPublished = true;
    }
    catch (...)
    {
    }
    const bool playerFailure = record.outcome == RaidResultOutcome::PlayerDead ||
        record.outcome == RaidResultOutcome::ActiveQuit;
    bool validKind = record.kind == LostRaidRecordKind::Player && playerFailure &&
        record.settlementId == record.recordId;
    if (record.kind != LostRaidRecordKind::Player && isRaidFireSupportMap(record.mapDefinitionId) &&
        supportsRaidFireSupportContent(content.contentVersion()) && (playerFailure || record.outcome == RaidResultOutcome::Extracted)) {
        for (const auto role : {RaidSquadRole::Fire, RaidSquadRole::Support, RaidSquadRole::Sniper})
            if (record.kind == raidSquadLossKind(role))
                validKind = record.recordId == raidSquadSourceId(record.settlementId,role);
    }
    return !record.recordId.empty() && !record.raidId.empty() &&
        !record.difficulty.empty() && mapPublished && validKind &&
        profile.committedSettlements.contains(record.settlementId) &&
        record.subsequentRaidSettlementCount <= kLostRaidRecordRetainedSettlementCount;
}

namespace
{
bool knownExtractionPermission(const ContentRegistry &content, const RaidExtractionPermissionDefinitionId &id)
{
    return std::any_of(content.maps().begin(), content.maps().end(),
        [&](const MapDefinition &map)
        { return map.credentialExtraction && map.credentialExtraction->permissionId == id; });
}

ProfileValidationResult validateHeader(
    const ProfileState &profile, const ContentRegistry &content)
{
    if (profile.rationPolicy != BaseRationPolicy::Standard && profile.rationPolicy != BaseRationPolicy::Conserve)
        return {false, "invalid base ration policy"};
    if (!supportsBaseRationPolicyContent(content.contentVersion()) &&
        (profile.rationPolicy != BaseRationPolicy::Standard || profile.baseMorale.lastLedger.rationPolicyLimited ||
         (profile.pendingRaid && profile.pendingRaid->travel.startingBaseMorale.lastLedger.rationPolicyLimited)))
        return {false, "base ration policy requires compatible content"};
    if (profile.chestRigLayoutVersion > 1)
        return {false, "unsupported chest rig layout version"};
    if (profile.stashLayoutVersion > 1)
        return {false, "unsupported warehouse layout version"};

    for (const auto &id : profile.raidExtractionPermissions)
        if (!knownExtractionPermission(content, id))
            return {false, "Raid extraction permission is unknown"};
    if (const auto squad = validateRaidSquad(profile, content); !squad.valid) return squad;
    if (const auto presets = validateGunPresets(profile, content); !presets.valid) return presets;
    if (const auto components = validateWeaponComponents(profile, content); !components.valid)
        return components;
    if (const auto devices = validateTacticalDevices(profile, content); !devices.valid) return devices;
    if (const auto magazines = validateRaidMagazineLocations(profile, content); !magazines.valid) return magazines;
    if (const auto recovery = validateBaseMagazineRecovery(profile,content); !recovery.valid) return recovery;
    if (const auto corpses=validateBaseCorpseRecords(profile,content); !corpses.valid) return corpses;
    if(profile.basePlayerEffects)
        if(const auto effects=validateBasePlayerEffectsRecovery(*profile.basePlayerEffects,profile,content);!effects.valid)return effects;

    if (profile.profileId.empty() || profile.revision == 0 ||
        profile.nextBaseServiceJobId == 0 ||
        profile.assets.nextAssetId() == 0 ||
        profile.currentHealth < 0 || profile.currentHealth > playerHealthLimit(profile) ||
        (profile.currentHealth == 0 && !profile.pendingRaid.has_value() && !profile.activeBaseDefense))
    {
        return {false, "profile header is invalid"};
    }
    if (!validMedicalStatus(profile.medicalStatus) ||
        (profile.medicalStatus.legFractured && !supportsRaidFractureContent(content.contentVersion())))
    {
        return {false, "profile medical status is invalid"};
    }

    if (!validIntelligenceArchive(content, profile.raidIntelligence))
    {
        return {false, "Raid intelligence archive is invalid"};
    }
    for (const RaidSpaceDefinitionId &interiorId :
         profile.raidInteriorIntelligence.knownLayouts)
    {
        try
        {
            static_cast<void>(content.raidInterior(interiorId));
        }
        catch (...)
        {
            return {false, "Raid interior intelligence archive is invalid"};
        }
    }
    return {true, {}};
}

ProfileValidationResult validateRegionAndDefense(
    const ProfileState &profile, const ContentRegistry &content,
    BaseProfessionCounts &regionalStaffByProfession)
{
    try
    {
        if (content.regionNode(
                profile.regionalOperations.activeBaseNodeId).kind !=
            RegionNodeKind::Base)
        {
            return {false, "regional active Base node is invalid"};
        }
    }
    catch (...)
    {
        return {false, "regional active Base node is unknown"};
    }
    if (profile.regionalOperations.baseSites.size() !=
        content.regionalOperations().baseSites.size())
    {
        return {false, "regional Base site state set is incomplete"};
    }
    bool activeBaseSiteUnlocked{};
    const RegionalBaseSiteDefinition *activeBaseSite{};
    for (const RegionalBaseSiteDefinition &definition :
         content.regionalOperations().baseSites)
    {
        const auto found = profile.regionalOperations.baseSites.find(
            definition.id);
        if (found == profile.regionalOperations.baseSites.end())
        {
            return {false, "regional Base site state is missing"};
        }
        if (found->second.uniqueFeatureRepaired &&
            !found->second.unlocked &&
            !definition.uniqueFeatureInitiallyRepaired)
        {
            return {false,
                    "locked regional Base site has a repaired feature"};
        }
        if (definition.nodeId ==
            profile.regionalOperations.activeBaseNodeId)
        {
            activeBaseSiteUnlocked = found->second.unlocked;
            activeBaseSite = &definition;
        }
        if (definition.outpostDefinitionId.has_value())
        {
            const auto outpost = profile.regionalOperations.outposts.find(
                *definition.outpostDefinitionId);
            if (outpost == profile.regionalOperations.outposts.end() ||
                outpost->second.unlocked != found->second.unlocked)
            {
                return {false,
                        "regional Base site and outpost unlock state differ"};
            }
        }
    }
    if (!activeBaseSiteUnlocked)
    {
        return {false, "regional active Base site is locked"};
    }
    if (!validHomeFoundingState(profile))
        return {false, "Home founding state is invalid"};
    if (!townMealReservationIntact(profile,profile))
        return {false, "交粮前请保留应急口粮，不能丢下口粮或装有它的背包"};
    if (activeBaseSite == nullptr ||
        profile.regionalOperations.technologyCore.instanceId !=
            "technology_core.primary" ||
        (profile.homeFounding.established &&
         profile.regionalOperations.technologyCore.baseSiteDefinitionId !=
            activeBaseSite->id))
    {
        return {false, "technology core and active Base site disagree"};
    }
    std::uint32_t establishedOutposts{};

    if (profile.regionalOperations.outposts.size() !=
        content.regionalOperations().outposts.size())
    {
        return {false, "regional outpost state set is incomplete"};
    }
    for (const RegionalOutpostDefinition &definition :
         content.regionalOperations().outposts)
    {
        const auto found = profile.regionalOperations.outposts.find(
            definition.id);
        if (found == profile.regionalOperations.outposts.end())
        {
            return {false, "regional outpost state is missing"};
        }
        const RegionalOutpostState &state = found->second;
        std::uint32_t assigned{};
        for (std::size_t index{}; index < state.assignedStaff.size(); ++index)
        {
            assigned += state.assignedStaff[index];
            regionalStaffByProfession[index] += state.assignedStaff[index];
        }
        establishedOutposts += state.established ? 1U : 0U;
        if ((state.established && !state.unlocked) ||
            (state.disrupted && !state.established) ||
            assigned > definition.requiredStaff ||
            (!state.established && assigned != 0U) ||
            state.shortcutOperationsSinceRestoration >
                definition.safeShortcutOperations ||
            (!state.established &&
             state.shortcutOperationsSinceRestoration != 0U) ||
            (state.disrupted &&
             state.shortcutOperationsSinceRestoration !=
                 definition.safeShortcutOperations))
        {
            return {false, "regional outpost state is invalid"};
        }
        if (activeBaseSite->outpostDefinitionId ==
                std::optional<RegionalOutpostDefinitionId>{definition.id} &&
            (state.established || assigned != 0U))
        {
            return {false, "active Base cannot also operate as an outpost"};
        }
    }
    if (establishedOutposts >
        content.regionalOperations().maximumEstablishedOutposts)
    {
        return {false, "regional outpost capacity is exceeded"};
    }
    const BaseSiegeState &siege = profile.baseSiege;
    if (const auto result = validateBaseFortifications(profile, content); !result.valid)
        return result;
    if (const auto result = validateDefenseWarning(profile, content); !result.valid)
        return result;
    if (siege.raidThreatUnits > kBaseSiegeThreatThreshold ||
        siege.populationThreatUnits > kBaseSiegeThreatThreshold ||
        siege.siteThreatUnits > kBaseSiegeThreatThreshold ||
        static_cast<std::uint64_t>(siege.raidThreatUnits) +
                siege.populationThreatUnits + siege.siteThreatUnits >
            kBaseSiegeThreatThreshold ||
        siege.resolvedDayCount >
            projectWorldClock(profile.worldClock).completedDays ||
        siege.warningRemainingSeconds > kBaseSiegeWarningSeconds ||
        (!siege.warningActive && siege.warningRemainingSeconds != 0U) ||
        (siege.warningActive &&
         totalBaseThreat(siege) < kBaseSiegeThreatThreshold) ||
        (siege.lastOutcome == BaseSiegeOutcome::None &&
         (siege.lastSecuritySpent != 0U ||
          siege.lastPopulationLost != 0U)) ||
        siege.lastPopulationLost > 1U || siege.lastResolvedSequence > siege.siegeSequence)
    {
        return {false, "Base siege state is invalid"};
    }
    if (profile.activeBaseDefense)
    {
        const auto &defense = *profile.activeBaseDefense;
        std::string message;
        const auto plot=profile.homeFounding.plots.find(activeBaseSite->id);
        const std::string expectedPlot=plot==profile.homeFounding.plots.end()?"":plot->second;
        if ((profile.baseDefenseWarning && defense.rulesVersion != kFortifiedBaseDefenseRulesVersion) ||
            (defense.rulesVersion == kFortifiedBaseDefenseRulesVersion &&
             (!profile.baseDefenseWarning || !profile.baseDefenseWarning->layout ||
              !matchesDefenseWarning(defense, *profile.baseDefenseWarning->layout))) ||
            profile.pendingRaid || profile.homePerimeter.activeOuting || siege.warningActive ||
            defense.eventId != baseSiegeEventId(profile) ||
            defense.siegeSequence != siege.siegeSequence ||
            defense.siegeSequence <= siege.lastResolvedSequence ||
            defense.siteDefinitionId != activeBaseSite->id.value() || defense.plotId != expectedPlot ||
            !validateBaseDefenseSnapshot(defense,message) ||
            !validateDefenseFortificationOwnership(profile, content, defense).valid)
            return {false, "Base defense checkpoint is invalid: " + message};
    }
    return {true, {}};
}

ProfileValidationResult validateSuppliesAndWorkforce(
    const ProfileState &profile, const ContentRegistry &content,
    const BaseProfessionCounts &regionalStaffByProfession,
    BaseWorkforceProjection &workforce)
{
    const BaseResourceBundle &resources = profile.baseResources.pool;
    const BaseResourceBundle &shortfall =
        profile.baseResources.lastShortfall;
    if (resources.food > kMaximumBaseResource ||
        resources.hygiene > kMaximumBaseResource ||
        resources.morale > kMaximumBaseResource ||
        resources.security > kMaximumBaseResource ||
        shortfall.food > kMaximumBaseResource ||
        shortfall.hygiene > kMaximumBaseResource ||
        shortfall.morale > kMaximumBaseResource ||
        shortfall.security > kMaximumBaseResource)
    {
        return {false, "Base resource state is invalid"};
    }
    for (const auto &[definitionId, category] :
         profile.baseSupplyPolicy.assignments)
    {
        const ItemDefinition *definition{};
        try
        {
            definition = &content.item(definitionId);
        }
        catch (...)
        {
            return {false, "Base supply policy item is unknown"};
        }
        if (!definition->baseContribution.has_value())
        {
            return {false, "Base supply policy item has no contribution"};
        }
        const BaseResourceBundle &value = *definition->baseContribution;
        const bool valid =
            (category == BaseSupplyCategory::Food && value.food > 0U) ||
            (category == BaseSupplyCategory::Medical &&
             value.hygiene > 0U) ||
            (category == BaseSupplyCategory::Recreation &&
             value.morale > 0U) ||
            (category == BaseSupplyCategory::Security &&
             value.security > 0U);
        if (!valid)
        {
            return {false, "Base supply policy category is invalid"};
        }
    }
    const WorldClockProjection clock = projectWorldClock(profile.worldClock);
    if (profile.baseResources.resolvedDemandCycleCount > clock.completedDays)
    {
        return {false, "Base demand cycle is ahead of the world clock"};
    }
    if (!validBaseMoraleSnapshot(
            profile.baseMorale,
            profile.baseCommunityEvent,
            profile.profileId,
            profile.worldClock,
            content))
    {
        return {false, "Base morale state is invalid"};
    }
    std::uint64_t professionResidents{};
    std::uint64_t injuredByProfession{};
    for (std::size_t index = 0; index < kBaseResidentProfessionCount; ++index)
    {
        professionResidents +=
            profile.basePopulation.professionResidents[index];
        injuredByProfession +=
            profile.basePopulation.injuredByProfession[index];
        if (profile.basePopulation.injuredByProfession[index] >
            profile.basePopulation.professionResidents[index])
        {
            return {false, "Base profession injury state is invalid"};
        }
    }
    if (profile.basePopulation.ordinaryResidents >
            kMaximumOrdinaryResidents ||
        profile.basePopulation.bedCapacity > kMaximumBedCapacity ||
        profile.basePopulation.injuredResidents >
            profile.basePopulation.ordinaryResidents ||
        professionResidents != profile.basePopulation.ordinaryResidents ||
        injuredByProfession != profile.basePopulation.injuredResidents)
    {
        return {false, "Base population state is invalid"};
    }
    workforce = projectBaseWorkforce(profile);
    BaseProfessionCounts assignedByProfession{};
    for (const auto &worker : {
             profile.baseWorkforce.workshopWorker,
             profile.baseWorkforce.medicalWorker})
    {
        if (worker.has_value() &&
            baseProfessionIndex(*worker) < assignedByProfession.size())
        {
            ++assignedByProfession[baseProfessionIndex(*worker)];
        }
    }
    for (std::size_t index{}; index < assignedByProfession.size(); ++index)
    {
        assignedByProfession[index] += regionalStaffByProfession[index];
    }
    if (profile.activeEngineeringTraining)
        ++assignedByProfession[baseProfessionIndex(BaseResidentProfession::General)];
    if (profile.pendingRaid && profile.pendingRaid->fireSupport)
        ++assignedByProfession[baseProfessionIndex(BaseResidentProfession::Combat)];
    if (profile.pendingRaid)
        assignedByProfession[baseProfessionIndex(BaseResidentProfession::Combat)] +=
            static_cast<std::uint32_t>(profile.pendingRaid->squadMembers.size());
    bool professionAssignmentsValid = true;
    for (std::size_t index = 0; index < assignedByProfession.size(); ++index)
    {
        const std::uint32_t healthy =
            profile.basePopulation.professionResidents[index] -
            profile.basePopulation.injuredByProfession[index];
        professionAssignmentsValid = professionAssignmentsValid &&
            assignedByProfession[index] <= healthy;
    }
    if (workforce.assignedResidents > workforce.healthyResidents ||
        !professionAssignmentsValid ||
        (profile.baseWorkforce.workshopWorker.has_value() &&
         !baseFacilityAcceptsProfession(
             BaseFacilityStaffingKind::Workshop,
             *profile.baseWorkforce.workshopWorker)) ||
        (profile.baseWorkforce.medicalWorker.has_value() &&
         !baseFacilityAcceptsProfession(
             BaseFacilityStaffingKind::Medical,
             *profile.baseWorkforce.medicalWorker)))
    {
        return {false, "Base workforce assignment state is invalid"};
    }
    return {true, {}};
}

ProfileValidationResult validateFacilityLayout(
    const ProfileState &profile, const ContentRegistry &content)
{
    if (profile.baseConstruction.materialUnits >
        content.maximumBaseConstructionMaterials())
    {
        return {false, "Base construction material state is invalid"};
    }
    for (const auto &[definitionId, placement] :
         profile.baseConstruction.facilities)
    {
        try
        {
            static_cast<void>(content.baseFacility(definitionId));
        }
        catch (...)
        {
            return {false, "Base facility ownership is invalid"};
        }
        if (placement != BaseConstructionState::FacilityPlacement::Installed &&
            placement != BaseConstructionState::FacilityPlacement::Reserve)
        {
            return {false, "Base facility placement is invalid"};
        }
        const auto reserveStarted = profile.baseConstruction
            .facilityReserveStartedWorldMinutes.find(definitionId);
        if ((placement ==
                 BaseConstructionState::FacilityPlacement::Reserve) !=
                (reserveStarted != profile.baseConstruction
                    .facilityReserveStartedWorldMinutes.end()) ||
            (reserveStarted != profile.baseConstruction
                    .facilityReserveStartedWorldMinutes.end() &&
             reserveStarted->second >
                 profile.worldClock.elapsedWorldMinutes))
        {
            return {false, "Base facility reserve timing is invalid"};
        }
    }
    for (const auto &[definitionId, reserveStarted] :
         profile.baseConstruction.facilityReserveStartedWorldMinutes)
    {
        static_cast<void>(reserveStarted);
        if (!profile.baseConstruction.facilities.contains(definitionId))
        {
            return {false, "Base facility reserve owner is missing"};
        }
    }
    if (profile.baseFacilityLayout.placements.size() !=
        content.regionalOperations().baseSites.size())
    {
        return {false, "Base facility site layout is incomplete"};
    }
    for (const auto &[siteDefinitionId, placements] :
         profile.baseFacilityLayout.placements)
    {
        try
        {
            static_cast<void>(content.regionalBaseSite(siteDefinitionId));
        }
        catch (...)
        {
            return {false, "Base facility site layout is invalid"};
        }
        std::size_t expectedSpatialFacilities{};
        for (const auto &[definitionId, placement] :
             profile.baseConstruction.facilities)
        {
            static_cast<void>(placement);
            if (isSpatialBaseFacility(definitionId))
            {
                ++expectedSpatialFacilities;
                if (!placements.contains(definitionId))
                {
                    return {false,
                            "Base facility spatial layout is incomplete"};
                }
            }
        }
        if (placements.size() != expectedSpatialFacilities)
        {
            return {false, "Base facility spatial layout is invalid"};
        }
        for (const auto &[definitionId, normalizedCenter] : placements)
        {
            if (!isSpatialBaseFacility(definitionId) ||
                !std::isfinite(normalizedCenter.x) ||
                !std::isfinite(normalizedCenter.y) ||
                normalizedCenter.x <= 0.0F || normalizedCenter.x >= 1.0F ||
                normalizedCenter.y <= 0.0F || normalizedCenter.y >= 1.0F)
            {
                return {false, "Base facility spatial position is invalid"};
            }
        }
    }
    const auto ownsFacility = [&](std::string_view value)
    {
        return profile.baseConstruction.facilities.contains(
            BaseFacilityDefinitionId{std::string{value}});
    };
    if ((profile.homeFounding.established && !ownsFacility("base_facility.warehouse")) ||
        (profile.baseConstruction.dormitoryLevel > 0U) !=
            ownsFacility("base_facility.dormitory") ||
        (profile.baseConstruction.kitchenWaterLevel > 0U) !=
            ownsFacility("base_facility.kitchen_water") ||
        (profile.baseConstruction.workshopLevel > 0U) !=
            ownsFacility("base_facility.workshop") ||
        (profile.baseConstruction.medicalLevel > 0U) !=
            ownsFacility("base_facility.medical"))
    {
        return {false, "Base facility ownership and levels disagree"};
    }
    if (profile.homeFounding.established && (!publishedBaseFacilityLevel(
            profile.baseConstruction,
            BaseFacilityUpgradeTarget::Dormitory,
            content) ||
        !publishedBaseFacilityLevel(
            profile.baseConstruction,
            BaseFacilityUpgradeTarget::KitchenWater,
            content) ||
        !publishedBaseFacilityLevel(
            profile.baseConstruction,
            BaseFacilityUpgradeTarget::Workshop,
            content) ||
        !publishedBaseFacilityLevel(
            profile.baseConstruction,
            BaseFacilityUpgradeTarget::Medical,
            content)))
    {
        return {false, "Base facility level is invalid"};
    }
    return {true, {}};
}

ProfileValidationResult validateServiceJobs(
    const ProfileState &profile, const ContentRegistry &content,
    const BaseWorkforceProjection &workforce)
{
    if (profile.baseConstruction.activeProject.has_value())
    {
        const ActiveBaseConstructionProject &active =
            *profile.baseConstruction.activeProject;
        const BaseConstructionProjectDefinition *definition{};
        try
        {
            definition = &content.baseConstructionProject(
                active.definitionId);
        }
        catch (...)
        {
            return {false, "Base construction project is unknown"};
        }
        const std::uint32_t maximum =
            content.maximumBaseConstructionMaterials();
        std::uint64_t projectProgressWorldMinute =
            profile.worldClock.elapsedWorldMinutes;
        if (const std::optional<std::uint64_t> reserveStarted =
                baseFacilityReserveStartedWorldMinute(
                    profile,
                    baseFacilityDefinitionId(definition->target));
            reserveStarted.has_value())
        {
            projectProgressWorldMinute = *reserveStarted;
        }
        if (baseFacilityLevel(profile.baseConstruction, definition->target) !=
                definition->requiredLevel ||
            active.lockedMaterialUnits != definition->materialCost ||
            active.committedWorkers != definition->workerCount ||
            active.committedWorkers >
                profile.basePopulation.ordinaryResidents -
                    profile.basePopulation.injuredResidents ||
            active.startedWorldMinute >= active.completionWorldMinute ||
            active.completionWorldMinute - active.startedWorldMinute !=
                definition->durationMinutes ||
            active.completionWorldMinute <= projectProgressWorldMinute ||
            active.lockedMaterialUnits > maximum ||
            profile.baseConstruction.materialUnits >
                maximum - active.lockedMaterialUnits)
        {
            return {false, "Base construction project state is invalid"};
        }
    }
    const std::uint32_t constructionWorkers =
        profile.baseConstruction.activeProject.has_value()
        ? profile.baseConstruction.activeProject->committedWorkers
        : 0U;
    if (constructionWorkers >
            workforce.healthyResidents - workforce.assignedResidents)
    {
        return {false, "Base worker commitments are invalid"};
    }
    if (profile.baseManufacturing.activeOrder.has_value() &&
        !profile.baseManufacturing.activeOrder->outputReady &&
        (!profile.baseWorkforce.workshopWorker.has_value() ||
         profile.baseManufacturing.activeOrder->workerProfession !=
             *profile.baseWorkforce.workshopWorker))
    {
        return {false, "Base manufacturing worker state is invalid"};
    }
    if (profile.emergencyPower)
    {
        const auto &order = profile.baseManufacturing.activeOrder;
        const auto &treatment = profile.residentMedical.activeTreatment;
        const auto workshop = order && !order->outputReady && order->recipeDefinitionId != kArmorRepairResearchId
            ? std::optional{order->jobId} : std::nullopt;
        const auto medical = treatment ? std::optional{treatment->jobId} : std::nullopt;
        if (!supportsEmergencyPowerContent(content.contentVersion()) ||
            !validEmergencyPower(*profile.emergencyPower, profile.baseConstruction,
                                 profile.worldClock.elapsedWorldMinutes, workshop, medical))
            return {false, "Base emergency power state is invalid"};
    }
    if (profile.residentMedicalReservePolicy != ResidentMedicalReservePolicy{})
    {
        auto priority = profile.residentMedicalReservePolicy.professionPriority;
        auto expected = ResidentMedicalReservePolicy{}.professionPriority;
        std::sort(priority.begin(), priority.end());
        std::sort(expected.begin(), expected.end());
        if (!supportsHospitalMedicalReserveContent(content.contentVersion()) ||
            !profile.homeFounding.established || priority != expected)
            return {false, "Resident medical reserve policy is invalid"};
    }
    if (profile.residentMedical.activeTreatment.has_value())
    {
        const ActiveResidentTreatment &treatment =
            *profile.residentMedical.activeTreatment;
        const ResidentMedicalDefinition &definition = content.residentMedical();
        const auto treatmentMinute = (treatment.usesMedicalReserve || treatment.emergencyPowerBonusMinutes)
            ? baseFacilityReserveStartedWorldMinute(profile, BaseFacilityDefinitionId{"base_facility.medical"})
                  .value_or(profile.worldClock.elapsedWorldMinutes)
            : profile.worldClock.elapsedWorldMinutes;
        if (treatment.jobId == 0U ||
            treatment.jobId >= profile.nextBaseServiceJobId ||
            treatment.startedWorldMinute >= treatment.completionWorldMinute ||
            treatment.startedWorldMinute >
                profile.worldClock.elapsedWorldMinutes ||
            !validPowerJobBonus(treatment.emergencyPowerBonusMinutes, treatment.startedWorldMinute,
                               treatment.completionWorldMinute, treatmentMinute) ||
            treatment.completionWorldMinute - treatment.emergencyPowerBonusMinutes <=
                treatmentMinute ||
            treatment.completionWorldMinute - treatment.startedWorldMinute !=
                applyBaseFacilityTaskDuration(
                    definition.durationMinutes,
                    BaseFacilityStaffingKind::Medical,
                    treatment.workerProfession,
                    profile.baseConstruction.medicalLevel,
                    content.baseWorkforce()) ||
            !validResidentTreatmentCost(treatment, content) ||
            profile.basePopulation.injuredResidents == 0U ||
            baseProfessionIndex(treatment.patientProfession) >=
                kBaseResidentProfessionCount ||
            profile.basePopulation.injuredByProfession[
                baseProfessionIndex(treatment.patientProfession)] == 0U ||
            !profile.baseWorkforce.medicalWorker.has_value() ||
            treatment.workerProfession !=
                *profile.baseWorkforce.medicalWorker ||
            !baseFacilityAcceptsProfession(
                BaseFacilityStaffingKind::Medical,
                treatment.workerProfession))
        {
            return {false, "resident treatment state is invalid"};
        }
    }
    std::set<BaseServiceJobId> activeBaseServiceJobIds;
    const auto claimBaseServiceJob = [&activeBaseServiceJobIds](
        BaseServiceJobId jobId)
    {
        return jobId == 0U ||
            !activeBaseServiceJobIds.insert(jobId).second;
    };
    if ((profile.residentMedical.activeTreatment.has_value() &&
         claimBaseServiceJob(
             profile.residentMedical.activeTreatment->jobId)) ||
        (profile.gunsmithMaintenanceJob.has_value() &&
         claimBaseServiceJob(profile.gunsmithMaintenanceJob->jobId)) ||
        (profile.baseManufacturing.activeOrder.has_value() &&
         claimBaseServiceJob(
             profile.baseManufacturing.activeOrder->jobId)) ||
        (profile.activeEngineeringTraining &&
         claimBaseServiceJob(profile.activeEngineeringTraining->jobId)))
    {
        return {false, "Base service job identity is duplicated"};
    }
    return {true, {}};
}

ProfileValidationResult validateRescueAndRecovery(
    const ProfileState &profile, const ContentRegistry &content)
{
    if ((profile.nightRendezvousUnlocked || profile.activeEngineeringTraining) &&
        !supportsRaidNightRendezvousContent(content.contentVersion()))
        return {false, "night rendezvous and engineering training require compatible content"};
    if (profile.committedRescues.contains(kRaidNightRendezvousRescueId) &&
        !profile.nightRendezvousUnlocked)
        return {false, "night rendezvous receipt requires an unlocked profile"};
    for (const RescueDefinitionId &rescue : profile.committedRescues)
    {
        const bool published = std::any_of(
            content.maps().begin(),
            content.maps().end(),
            [&rescue](const MapDefinition &map)
            {
                return (map.rescue && map.rescue->id == rescue) ||
                    (map.nightRendezvous && map.nightRendezvous->id == rescue);
            });
        if (!rescue.valid() || !published)
        {
            return {false, "committed rescue ID is invalid or unknown"};
        }
    }
    if (const auto &replacement = profile.fireSupportReplacement)
    {
        if (!supportsRaidFireSupportContent(content.contentVersion()) ||
            replacement->deathSettlementId.empty() ||
            replacement->readyWorldMinute < kRaidFireSupportReplacementDelayMinutes ||
            !profile.committedSettlements.contains(replacement->deathSettlementId) ||
            profile.committedTransactions.contains(
                raidFireSupportReplacementTransactionId(replacement->deathSettlementId)))
            return {false, "fire-support replacement is invalid"};
    }

    for (const auto &[recordId, record] : profile.lostRaidRecords)
    {
        if (record.recordId != recordId ||
            !validLostRecordMetadata(profile, content, record))
        {
            return {false, "lost Raid record is invalid"};
        }
    }
    if (profile.nextRecoveryTaskId == 0U)
    {
        return {false, "recovery task high-water mark is invalid"};
    }
    if (profile.recoveryTask.has_value())
    {
        const RecoveryTask &task = *profile.recoveryTask;
        if (task.taskId == 0U || task.taskId >= profile.nextRecoveryTaskId ||
            !validLostRecordMetadata(profile, content, task.sourceRecord) ||
            profile.lostRaidRecords.contains(task.sourceRecord.recordId) ||
            task.paidCurrency == 0U ||
            task.completionWorldMinute <= task.startedWorldMinute ||
            task.startedWorldMinute > profile.worldClock.elapsedWorldMinutes ||
            task.readyForCollection !=
                (profile.worldClock.elapsedWorldMinutes >=
                 task.completionWorldMinute))
        {
            return {false, "recovery task is invalid"};
        }
    }
    if (profile.homeFounding.established && !validBasePriorityState(
            profile.basePriority,
            profile.worldClock.elapsedWorldMinutes,
            content))
    {
        return {false, "Base priority state is invalid"};
    }
    if (profile.homeFounding.established && !profile.basePriority.migratedLegacyCycle)
    {
        const std::vector<BasePriorityDefinitionId> expected =
            selectBasePriorityDefinitions(
                profile.basePriority.cycleIndex,
                profile.basePriority.frozenPopulation,
                content);
        if (expected.size() != profile.basePriority.wishes.size() ||
            !std::equal(
                expected.begin(), expected.end(),
                profile.basePriority.wishes.begin(),
                [](const BasePriorityDefinitionId &left,
                   const BasePriorityWishState &right) {
                    return left == right.definitionId;
                }))
        {
            return {false, "Base priority selection is invalid"};
        }
    }
    return {true, {}};
}

ProfileValidationResult validatePerimeterAndResults(
    const ProfileState &profile, const ContentRegistry &content)
{
    std::set<AssetInstanceId> perimeterLootIds;
    for (const auto &[siteId, snapshot] : profile.homePerimeter.sites)
    {
        if (siteId != snapshot.baseSiteDefinitionId ||
            snapshot.seed == 0U || snapshot.enemies.size() > 32U ||
            snapshot.lootAssetIds.size() > 8U)
            return {false, "Home perimeter snapshot is invalid"};
        std::set<std::uint32_t> enemyIds;
        for (const HomePerimeterEnemySnapshot &enemy : snapshot.enemies)
        {
            if (enemy.localId == 0U ||
                !enemyIds.insert(enemy.localId).second ||
                !std::isfinite(enemy.spawnPosition.x) ||
                !std::isfinite(enemy.spawnPosition.y) ||
                !std::isfinite(enemy.position.x) ||
                !std::isfinite(enemy.position.y) ||
                !std::isfinite(enemy.size.x) ||
                !std::isfinite(enemy.size.y) ||
                enemy.size.x <= 0.0F || enemy.size.y <= 0.0F ||
                enemy.maximumHealth <= 0 || enemy.maximumHealth > 1000 ||
                enemy.health < 0 || enemy.health > enemy.maximumHealth)
                return {false, "Home perimeter enemy is invalid"};
        }
        for (const AssetInstanceId assetId : snapshot.lootAssetIds)
        {
            const AssetRecord *asset = profile.assets.find(assetId);
            const auto *ground = asset == nullptr
                ? nullptr
                : std::get_if<BaseGroundAssetLocation>(&asset->location);
            if (!perimeterLootIds.insert(assetId).second ||
                (ground != nullptr &&
                 ground->baseSiteDefinitionId != siteId))
                return {false, "Home perimeter Loot ownership is invalid"};
        }
    }
    for (const std::string &resultId :
         profile.homePerimeter.committedResults)
        if (resultId.empty())
            return {false, "Home perimeter result ID is invalid"};
    if (profile.homePerimeter.activeOuting.has_value())
    {
        const HomePerimeterOutingState &outing =
            *profile.homePerimeter.activeOuting;
        const auto site = profile.homePerimeter.sites.find(
            outing.baseSiteDefinitionId);
        if (outing.outingId.empty() || site == profile.homePerimeter.sites.end() ||
            site->second.cycleIndex != outing.cycleIndex ||
            profile.pendingRaid.has_value())
            return {false, "Home perimeter outing is invalid"};
    }

    if (profile.lastRaidResult.has_value() &&
        (profile.lastRaidResult->settlementId.empty() ||
         profile.lastRaidResult->baseThreatReducedUnits >
             kBaseSiegeThreatThreshold ||
         profile.lastRaidResult->rescuedOrdinaryResidents > 16U ||
         profile.lastRaidResult->rescuedInjuredResidents >
             profile.lastRaidResult->rescuedOrdinaryResidents ||
         (profile.lastRaidResult->lostRaidRecordId.has_value() &&
          (!profile.lostRaidRecords.contains(
               *profile.lastRaidResult->lostRaidRecordId) ||
           (profile.lastRaidResult->outcome != RaidResultOutcome::PlayerDead &&
            profile.lastRaidResult->outcome != RaidResultOutcome::ActiveQuit)))))
    {
        return {false, "last Raid result is invalid"};
    }
    if (profile.lastRaidResult)
    {
        if (const auto &support = profile.lastRaidResult->fireSupport)
        {
            if (!supportsRaidFireSupportContent(content.contentVersion()) ||
                !profile.committedSettlements.contains(profile.lastRaidResult->settlementId) ||
                profile.lastRaidResult->outcome == RaidResultOutcome::AbnormalQuit ||
                support->returnedLoanCount > 3U ||
                (support->died && support->returnedLoanCount != 0U) ||
                (!support->died && (support->returnedLoanCount == 0U || support->lostRecordId)))
                return {false, "last Raid fire-support result is invalid"};
            if (support->lostRecordId)
            {
                const auto loss = profile.lostRaidRecords.find(*support->lostRecordId);
                if (loss == profile.lostRaidRecords.end() || loss->second.kind != LostRaidRecordKind::FireSupport ||
                    loss->second.settlementId != profile.lastRaidResult->settlementId ||
                    loss->second.outcome != profile.lastRaidResult->outcome)
                    return {false, "last Raid fire-support loss is invalid"};
            }
        }
        if (profile.lastRaidResult->fuelExtractionPaid &&
            (profile.lastRaidResult->outcome != RaidResultOutcome::Extracted ||
             !profile.committedSettlements.contains(profile.lastRaidResult->settlementId)))
            return {false, "last Raid fuel extraction payment is invalid"};
        std::set<RaidExtractionPermissionDefinitionId> resultPermissions;
        for (const auto &id : profile.lastRaidResult->unlockedExtractionPermissions)
            if (profile.lastRaidResult->outcome != RaidResultOutcome::Extracted ||
                !knownExtractionPermission(content, id) || !profile.raidExtractionPermissions.contains(id) ||
                !resultPermissions.insert(id).second)
                return {false, "last Raid extraction permission summary is invalid"};
    }
    if (profile.pendingRaid && profile.pendingRaid->wishFocus.has_value() !=
            profile.pendingRaid->travel.startingBasePriority.focus.has_value())
        return {false, "Raid wish focus is missing its starting state"};
    if (profile.pendingRaid && profile.pendingRaid->wishFocus)
    {
        const auto &raid = *profile.pendingRaid;
        if (!validBaseWishSnapshot(*raid.wishFocus, content) ||
            raid.travel.startingBasePriority.focus !=
                std::optional<BaseWishInstanceId>{raid.wishFocus->wish})
            return {false, "Raid wish focus is invalid"};
    }
    if (profile.lastRaidResult && profile.lastRaidResult->wishReturn)
    {
        const auto &result = *profile.lastRaidResult;
        const auto &summary = *result.wishReturn;
        if (!validBaseWishSnapshot(summary.focus, content) ||
            summary.focus.wish.cycleIndex > profile.basePriority.cycleIndex ||
            summary.itemCount > 1000000000ULL || summary.contribution > 1000000000000ULL ||
            ((summary.itemCount == 0U) != (summary.contribution == 0U)) ||
            (result.outcome != RaidResultOutcome::Extracted &&
             (summary.itemCount != 0U || summary.contribution != 0U)))
            return {false, "Raid wish return summary is invalid"};
    }
    return {true, {}};
}
}
} // namespace profile_validation

ProfileValidationResult validateProfileState(
    const ProfileState &profile,
    const ContentRegistry &content)
{
    using namespace profile_validation;
    // Stop at the same first failure on load, migration and mutation.
    BaseProfessionCounts staff{};
    BaseWorkforceProjection workforce;
    std::set<AssetInstanceId> groundAssetIds;
    if (const auto result = validateHeader(profile, content); !result.valid)
        return result;
    if (const auto result = validateRegionAndDefense(profile, content, staff); !result.valid)
        return result;
    if (const auto result = validateSuppliesAndWorkforce(profile, content, staff, workforce); !result.valid)
        return result;
    if (const auto result = validateFacilityLayout(profile, content); !result.valid)
        return result;
    if (const auto result = validateServiceJobs(profile, content, workforce); !result.valid)
        return result;
    if (const auto result = validateRescueAndRecovery(profile, content); !result.valid)
        return result;
    if (const auto result = validateAssets(profile, content, groundAssetIds); !result.valid)
        return result;
    if (profile.pendingRaid.has_value())
    {
        const auto result = PendingRaidChecks{profile, content, groundAssetIds}.validate();
        if (!result.valid)
            return result;
    }
    else if (!groundAssetIds.empty())
    {
        return {false, "Raid ground asset exists without pending Raid"};
    }
    return validatePerimeterAndResults(profile, content);
}
