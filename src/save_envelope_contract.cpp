#include "save_envelope_contract.h"
#include "save_repository.h"
#include "raid_squad_save.h"

#include <algorithm>

namespace raidline::save
{
namespace
{
// Migration tracks the content's introduction schema, even when new writes
// already use a later minimum schema for the same content.
std::uint32_t contentSchema(const ProfileState &profile, std::string_view version)
{
    if (hasRaidSquadSaveData(profile)) return 76;
    if (supportsRiversideArmedScavengersContent(version)) return 75;
    if (supportsRaidFireSupportContent(version)) return 74;
    if (supportsRaidNightRendezvousContent(version)) return 73;
    if (supportsRaidFractureContent(version)) return 72;
    if (version == kRaidLostWeaponPursuitContentVersion) return 71;
    if (version == kFrontierHighRiskBlockadeContentVersion) return 70;
    if (version == kFieldIntelligenceTradeContentVersion) return 69;
    if (supportsHospitalMedicalReserveContent(version)) return 68;
    if (supportsEmergencyPowerContent(version)) return 67;
    if (supportsRaidBackpackRecoveryContent(version)) return 66;
    if (supportsThrownIlluminationContent(version)) return 65;
    if (supportsArmorReadinessContent(version)) return 64;
    if (supportsFuelExtractionContent(version)) return 63;
    if (crossMapFreightCompatibleContent(version)) return 62;
    return 61;
}

std::string_view migrationMarker(std::uint32_t schema, std::string_view version)
{
    if (version == kGunsmithFirstBatchContentVersion) return "gunsmith-first-batch-v1";
    if (schema == 76) return "specialist-squad-expedition-v1";
    if (version == kHospitalHybridOutdoorContentVersion) return "proc-map-hospital-outdoor-v1";
    switch (schema)
    {
    case 75: return "raid-riverside-armed-scavengers-v1";
    case 74: return "raid-single-fire-support-v1";
    case 73: return "raid-night-rendezvous-and-engineering-training-v1";
    case 72: return "raid-fracture-and-field-stabilization-v1";
    case 71: return "raid-lost-weapon-pursuit-v1";
    case 70: return "frontier-high-risk-blockade-and-salvage-v1";
    case 69: return "raid-field-intelligence-trade-v1";
    case 68: return "hospital-rescue-and-medical-reserve-v1";
    case 67: return "base-emergency-power-and-fuel-logistics-v1";
    case 66:
        if (version == kFreightBreachContentVersion) return "raid-freight-breach-route-v1";
        if (supportsHospitalFloorplanRoutesContent(version)) return "raid-hospital-floorplan-routes-v1";
        return "raid-load-and-pack-recovery-v1";
    case 65: return "raid-thrown-illumination-v1";
    case 64: return "base-research-armor-readiness-v1";
    case 63: return "raid-fuel-extraction-loop-v1";
    case 62: return "raid-cross-map-freight-access-v1";
    default: return "raid-hospital-night-operations-v1";
    }
}

bool usesWeaponHandling(std::string_view version)
{
    return version == kWeaponHandlingContentVersion || opticsCompatibleContent(version);
}

// These content-only upgrades share schema 57. A later tier already contains
// the earlier definitions, even if the two raw version strings differ.
int legacyContentTier(std::string_view version)
{
    if (version == "base-field-medical-supplies-content-70") return 1;
    if (version == "weapon-suppressor-acoustics-content-71") return 2;
    if (version == "raid-fragmentation-grenade-content-72") return 3;
    if (runnerCompatibleContent(version)) return 4;
    return 0;
}

bool hasGeneratorConstruction(const BaseConstructionState &construction)
{
    return construction.facilities.contains(kBaseGeneratorFacilityId) ||
        (construction.activeProject && construction.activeProject->definitionId == kBaseGeneratorProjectId);
}
} // namespace

std::uint32_t writeSchema(const ProfileState &profile, std::string_view contentVersion)
{
    return std::max<std::uint32_t>(66, contentSchema(profile, contentVersion));
}

EnvelopeFeatures::EnvelopeFeatures(std::uint32_t schema, std::string_view version) noexcept
    : freight(schema >= 62 && crossMapFreightCompatibleContent(version)),
      fuel(schema >= 63 && supportsFuelExtractionContent(version)),
      armor(schema >= 64 && supportsArmorReadinessContent(version)),
      illumination(schema >= 65 && supportsThrownIlluminationContent(version)),
      backpack(schema >= 66 && supportsRaidBackpackRecoveryContent(version)),
      scavenger(schema >= 75 && supportsRiversideArmedScavengersContent(version)),
      fireSupport(scavenger || (schema == 74 && version == kRaidFireSupportContentVersion)),
      rendezvous(fireSupport || (schema == 73 && version == kRaidNightRendezvousContentVersion)),
      fracture(rendezvous || (schema == 72 && version == kRaidFractureContentVersion)),
      pursuit(fracture || (schema == 71 && version == kRaidLostWeaponPursuitContentVersion)),
      blockade(pursuit || (schema == 70 && version == kFrontierHighRiskBlockadeContentVersion)),
      fieldTrade(blockade || (schema == 69 && version == kFieldIntelligenceTradeContentVersion)),
      reserve(fieldTrade || (schema == 68 && supportsHospitalMedicalReserveContent(version))),
      power(reserve || (schema == 67 && supportsEmergencyPowerContent(version)))
{
}

bool usesRationPolicy(const ProfileState &profile)
{
    return profile.rationPolicy != BaseRationPolicy::Standard || profile.baseMorale.lastLedger.rationPolicyLimited ||
        (profile.pendingRaid && profile.pendingRaid->travel.startingBaseMorale.lastLedger.rationPolicyLimited);
}

bool containsRaidTacticalSupplies(const ProfileState &profile)
{
    if (profile.baseManufacturing.activeOrder &&
        (profile.baseManufacturing.activeOrder->recipeDefinitionId == kRaidFireBottleRecipeId ||
         profile.baseManufacturing.activeOrder->recipeDefinitionId == kRaidAlarmRecipeId)) return true;
    const auto tactical = [](const ItemDefinitionId &item) {
        return item == kRaidSmokeItemId || item == kRaidFireBottleItemId || item == kRaidAlarmItemId;
    };
    const auto containsItems = [&](const AssetRegistry &assets) {
        const auto &records = assets.records();
        return std::any_of(records.begin(), records.end(), [&](const auto &entry) {
            return tactical(entry.second.definitionId);
        });
    };
    if (containsItems(profile.assets)) return true;
    if (profile.pendingRaid)
    {
        const auto &raid = *profile.pendingRaid;
        if ((raid.startingAssets && containsItems(*raid.startingAssets)) ||
            std::any_of(raid.loot.begin(), raid.loot.end(), [&](const auto &slot) {
                return tactical(slot.definitionId);
            })) return true;
    }
    if (!profile.lastRaidResult) return false;
    const auto &returned = profile.lastRaidResult->returnedItemDefinitionIds;
    return std::any_of(returned.begin(), returned.end(), tactical);
}

bool requiresEmergencyPowerContract(const ProfileState &profile)
{
    const auto &treatment = profile.residentMedical.activeTreatment;
    const auto &order = profile.baseManufacturing.activeOrder;
    if (profile.emergencyPower || hasGeneratorConstruction(profile.baseConstruction) ||
        (treatment && treatment->emergencyPowerBonusMinutes) || (order && order->emergencyPowerBonusMinutes))
        return true;
    if (std::any_of(profile.baseFacilityLayout.placements.begin(), profile.baseFacilityLayout.placements.end(),
        [](const auto &site) { return site.second.contains(kBaseGeneratorFacilityId); }))
        return true;
    if (!profile.pendingRaid) return false;
    const auto &travel = profile.pendingRaid->travel;
    const auto &startingTreatment = travel.startingResidentMedical.activeTreatment;
    return travel.startingEmergencyPower || travel.startingManufacturingPowerBonusMinutes ||
        hasGeneratorConstruction(travel.startingBaseConstruction) ||
        (startingTreatment && startingTreatment->emergencyPowerBonusMinutes);
}

bool requiresMedicalReserveContract(const ProfileState &profile)
{
    const auto &treatment = profile.residentMedical.activeTreatment;
    if (profile.residentMedicalReservePolicy != ResidentMedicalReservePolicy{} ||
        (treatment && treatment->usesMedicalReserve) ||
        profile.committedRescues.contains(kHospitalMedicalRescueId) ||
        std::any_of(profile.assets.records().begin(), profile.assets.records().end(),
            [](const auto &entry) { return isMedicalReserveAsset(entry.second); }))
        return true;
    if (!profile.pendingRaid) return false;
    const auto &startingTreatment = profile.pendingRaid->travel.startingResidentMedical.activeTreatment;
    return profile.pendingRaid->hospitalMedicalReserveEnabled ||
        (startingTreatment && startingTreatment->usesMedicalReserve);
}

std::string checksum(std::string_view text)
{
    std::uint64_t hash = 1469598103934665603ULL;
    for (const unsigned char byte : text)
    {
        hash ^= byte;
        hash *= 1099511628211ULL;
    }

    constexpr char digits[] = "0123456789abcdef";
    std::string result(16, '0');
    for (int index = 15; index >= 0; --index)
    {
        result[static_cast<std::size_t>(index)] = digits[hash & 0xfU];
        hash >>= 4U;
    }
    return result;
}

bool acceptsContent(std::uint32_t schemaVersion, std::string_view contentVersion,
                    const ContentRegistry &content)
{
    if (!supportedSchema(schemaVersion)) return false;
    if (contentVersion == content.contentVersion()) return true;
    return
        (schemaVersion == 1 &&
         contentVersion == "core-alpha-content-1") ||
        (schemaVersion <= 2 &&
         contentVersion == "core-alpha-content-2") ||
        (schemaVersion == 3 &&
         contentVersion == "survival-loadout-content-1") ||
        (schemaVersion == 4 &&
         contentVersion == "survival-loadout-content-2") ||
        (schemaVersion == 5 &&
         contentVersion == "survival-loadout-content-3") ||
        (schemaVersion == 6 &&
         (contentVersion == "survival-loadout-content-4" ||
           contentVersion == "survival-loadout-content-5" ||
           contentVersion == "combat-aim-content-6" ||
           contentVersion == "combat-input-content-7" ||
           contentVersion == "combat-ballistics-content-8" ||
           contentVersion == "raid-fixed-maps-content-9" ||
           contentVersion == "raid-pressure-content-10" ||
           contentVersion == "raid-control-resource-content-11" ||
           contentVersion == "raid-conditional-extraction-content-12")) ||
        ((schemaVersion == 7 || schemaVersion == 8) &&
         contentVersion == "base-resource-pressure-content-13") ||
        (schemaVersion == 9 &&
         contentVersion == "raid-travel-time-content-14") ||
        (schemaVersion == 10 &&
         contentVersion == "base-gunsmith-service-content-15") ||
        (schemaVersion == 11 &&
         (contentVersion == "base-periodic-wishes-content-16" ||
          contentVersion == "base-operational-readiness-content-17" ||
          contentVersion == "base-instant-gunsmith-content-18" ||
          contentVersion == "base-paid-medical-content-19")) ||
        (schemaVersion == 12 &&
         contentVersion == "base-residents-beds-sleep-content-20") ||
        (schemaVersion == 13 &&
         contentVersion ==
             "raid-ordinary-survivor-rescue-content-21") ||
        (schemaVersion == 14 &&
         contentVersion == "base-dormitory-expansion-content-22") ||
        (schemaVersion == 15 &&
         contentVersion == "base-supply-policy-content-23") ||
        (schemaVersion == 16 &&
         contentVersion == "base-resident-medical-content-24") ||
        (schemaVersion == 17 &&
         contentVersion == "base-basic-manufacturing-content-25") ||
        (schemaVersion == 18 &&
         (contentVersion == "base-morale-events-content-26" ||
          contentVersion == "base-workforce-facilities-content-27")) ||
        (schemaVersion == 19 &&
         contentVersion == "base-workforce-facilities-content-27") ||
        (schemaVersion == 20 &&
         contentVersion == "regional-map-intelligence-content-28") ||
        (schemaVersion == 21 &&
         contentVersion == "procedural-outdoor-layout-content-29") ||
        (schemaVersion == 22 &&
         (contentVersion == "raid-interior-spaces-content-30" ||
          contentVersion ==
              "raid-special-location-placement-content-31")) ||
        (schemaVersion == 23 &&
         (contentVersion == "raid-building-intelligence-content-32" ||
          contentVersion ==
              "raid-second-representative-location-content-33")) ||
        (schemaVersion == 24 &&
         contentVersion == "regional-loss-record-content-34") ||
        (schemaVersion == 25 &&
         contentVersion == "regional-recovery-task-content-35") ||
        (schemaVersion == 26 &&
         contentVersion == "regional-recovery-task-content-35") ||
        (schemaVersion == 27 &&
         contentVersion == "regional-route-outpost-content-36") ||
        (schemaVersion == 28 &&
         contentVersion == "regional-outpost-disruption-content-37") ||
        (schemaVersion == 29 &&
         contentVersion == "regional-base-site-clearance-content-38") ||
        (schemaVersion == 30 &&
         contentVersion == "regional-main-base-migration-content-39") ||
        (schemaVersion == 31 &&
         contentVersion == "regional-base-site-feature-content-40") ||
        (schemaVersion == 32 &&
         contentVersion == "regional-base-threat-content-41") ||
        (schemaVersion == 33 &&
         contentVersion == "regional-base-perimeter-sweep-content-42") ||
        (schemaVersion == 34 &&
         contentVersion ==
             "procedural-playable-outdoor-layout-content-43") ||
        (schemaVersion == 35 &&
         contentVersion ==
             "procedural-frontier-district-layout-content-44") ||
        (schemaVersion == 36 &&
         contentVersion ==
             "procedural-frontier-resource-ecology-content-45") ||
        (schemaVersion == 36 &&
         contentVersion ==
             "procedural-frontier-resource-ecology-hardening-content-46") ||
        (schemaVersion == 37 &&
         contentVersion ==
             "procedural-frontier-encounter-ecology-content-47") ||
        (schemaVersion == 37 &&
         contentVersion ==
             "procedural-frontier-encounter-ecology-hardening-content-48") ||
        (schemaVersion == 37 &&
         contentVersion ==
             "procedural-frontier-consumer-integration-content-49") ||
        (schemaVersion == 37 &&
         contentVersion ==
             "procedural-frontier-loot-identity-content-50") ||
        (schemaVersion >= 38 &&
         contentVersion ==
             "procedural-frontier-high-risk-crisis-content-51") ||
        (schemaVersion >= 38 &&
         contentVersion ==
             "content-beta-weapon-caliber-content-52") ||
        (schemaVersion >= 38 &&
         contentVersion ==
             "content-beta-warehouse-catalog-content-53") ||
        (schemaVersion >= 38 &&
         contentVersion ==
             "content-beta-loadout-gear-content-54") ||
        (schemaVersion >= 38 &&
         contentVersion ==
             "content-beta-loot-economy-content-55") ||
        (schemaVersion >= 38 &&
         contentVersion ==
             "content-beta-loadout-readiness-content-56") ||
        (schemaVersion >= 38 &&
         contentVersion ==
             "home-region-onboarding-content-57") ||
        (schemaVersion >= 39 &&
         contentVersion ==
             "home-region-placeable-storage-content-58") ||
        (schemaVersion >= 43 &&
         contentVersion == "base-wishes-resource-tradeoff-content-59") ||
        (schemaVersion >= 46 && contentVersion == "enemy-combat-contract-content-60") ||
        (schemaVersion >= 47 && contentVersion == "base-fortification-foundation-content-61") ||
        (schemaVersion >= 48 && contentVersion == "hospital-raid-theme-content-62") ||
        (schemaVersion >= 49 && contentVersion == "weapon-components-content-63") ||
        (schemaVersion >= 50 && contentVersion == "raid-armored-infected-content-64") ||
        (schemaVersion >= 53 && contentVersion == "weapon-flashlight-battery-content-65") ||
        (schemaVersion >= 54 && contentVersion == "quick-melee-self-defense-content-66") ||
        (schemaVersion >= 54 && contentVersion == "raid-noise-decoy-content-67") ||
        (schemaVersion >= 56 && contentVersion == "ui-unified-chest-rig-content-68") ||
        (schemaVersion >= 57 && contentVersion == "raid-credential-extraction-content-69") ||
        (schemaVersion >= 57 && contentVersion == "base-field-medical-supplies-content-70") ||
        (schemaVersion >= 57 && contentVersion == "weapon-suppressor-acoustics-content-71") ||
        (schemaVersion >= 57 && contentVersion == "raid-fragmentation-grenade-content-72") ||
        (schemaVersion >= 58 && contentVersion == "raid-runner-infected-content-73") ||
        (schemaVersion >= 59 && contentVersion == kWeaponHandlingContentVersion) ||
        (schemaVersion >= 59 && contentVersion == kOpticsContentVersion) ||
        (schemaVersion >= 60 && contentVersion == kAmmoLoopContentVersion) ||
        (schemaVersion >= 61 && contentVersion == kHospitalNightOperationsContentVersion) ||
        (schemaVersion >= 62 && contentVersion == kCrossMapFreightContentVersion) ||
        (schemaVersion >= 63 && contentVersion == kFuelExtractionContentVersion) ||
        (schemaVersion >= 64 && contentVersion == kArmorReadinessContentVersion) ||
        (schemaVersion >= 65 && contentVersion == kThrownIlluminationContentVersion) ||
        (schemaVersion >= 66 && contentVersion == kRaidBackpackRecoveryContentVersion) ||
        (schemaVersion >= 66 && contentVersion == kHospitalFloorplanRoutesContentVersion) ||
        (schemaVersion >= 66 && contentVersion == kFreightBreachContentVersion) ||
        (schemaVersion >= 67 && contentVersion == kEmergencyPowerContentVersion) ||
        (schemaVersion == 68 && contentVersion == kHospitalMedicalReserveContentVersion) ||
        (schemaVersion == 69 && contentVersion == kFieldIntelligenceTradeContentVersion) ||
        (schemaVersion == 70 && contentVersion == kFrontierHighRiskBlockadeContentVersion) ||
        (schemaVersion == 71 && contentVersion == kRaidLostWeaponPursuitContentVersion) ||
        (schemaVersion == 72 && contentVersion == kRaidFractureContentVersion) ||
        (schemaVersion == 73 && contentVersion == kRaidNightRendezvousContentVersion) ||
        (schemaVersion == 74 && contentVersion == kRaidFireSupportContentVersion) ||
        (schemaVersion == 75 && contentVersion == kRiversideArmedScavengersContentVersion &&
         supportsHospitalHybridOutdoorContent(content.contentVersion())) ||
        ((schemaVersion == 75 || schemaVersion == 76) && contentVersion == kHospitalHybridOutdoorContentVersion &&
         content.contentVersion() == kGunsmithFirstBatchContentVersion);
}

std::vector<MigrationArchive> migrationArchives(
    const ProfileState &profile, std::string_view version,
    const SaveEnvelopeMetadata *primary, const SaveEnvelopeMetadata *backup)
{
    std::vector<MigrationArchive> archives;
    const auto either = [&](auto matches) {
        return (primary && matches(*primary)) || (backup && matches(*backup));
    };
    if (hospitalNightCompatibleContent(version))
    {
        const auto schema = contentSchema(profile, version);
        const auto legacy = [&](const SaveEnvelopeMetadata &source) {
            return source.schemaVersion < schema || source.contentVersion != version;
        };
        // A former primary can remain in the rolling backup after upgrade.
        if (either(legacy))
            archives.push_back({migrationMarker(schema, version), primary && !legacy(*primary)});
    }
    if (version == kAmmoLoopContentVersion &&
        either([](const auto &source) { return source.contentVersion != kAmmoLoopContentVersion; }))
        archives.push_back({"raid-5-45-ammo-loop-v1"});
    if (opticsCompatibleContent(version) &&
        either([](const auto &source) { return !opticsCompatibleContent(source.contentVersion); }))
        archives.push_back({"raid-optics-loot-gunsmith-v1"});
    if (usesWeaponHandling(version))
    {
        const auto predatesHandling = [&](unsigned schema) {
            return either([&](const auto &source) {
                return source.schemaVersion < schema || !usesWeaponHandling(source.contentVersion);
            });
        };
        if (predatesHandling(60)) archives.push_back({"player-systems-feedback-v3"});
        if (predatesHandling(59)) archives.push_back({"raid-weapon-handling-stage-v1"});
    }
    if (runnerCompatibleContent(version) && either([](const auto &source) {
            return source.schemaVersion < 58 || !runnerCompatibleContent(source.contentVersion);
        }))
        archives.push_back({"raid-runner-infected-v1"});
    if (either([](const auto &source) { return source.schemaVersion < 57; }))
        archives.push_back({"credential-extraction-v1"});

    const int targetTier = legacyContentTier(version);
    const auto crossesTier = [&](int tier) {
        return targetTier >= tier && either([&](const auto &source) {
            return legacyContentTier(source.contentVersion) < tier;
        });
    };
    if (crossesTier(1)) archives.push_back({"field-medical-supplies-v1"});
    if (crossesTier(2)) archives.push_back({"weapon-suppressor-acoustics-v1"});
    if (crossesTier(3)) archives.push_back({"raid-fragmentation-grenade-v1"});
    return archives;
}
} // namespace raidline::save
