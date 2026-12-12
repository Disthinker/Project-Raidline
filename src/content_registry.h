#pragma once
#include "base_fortification_types.h"

#include <cstdint>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "definition_id.h"
#include "enemy_combat_definition.h"
#include "item_definition.h"
#include "raid_intelligence_types.h"
#include "vec2.h"

inline constexpr std::string_view kWeaponHandlingContentVersion{
    "raid-weapon-handling-content-74"};
inline constexpr std::string_view kOpticsContentVersion{
    "raid-optics-loot-gunsmith-content-75"};
inline constexpr std::string_view kAmmoLoopContentVersion{
    "raid-5-45-ammo-loop-content-76"};
inline constexpr std::string_view kHospitalNightOperationsContentVersion{
    "raid-hospital-night-operations-content-77"};
inline constexpr std::string_view kCrossMapFreightContentVersion{
    "raid-cross-map-freight-access-content-78"};
inline constexpr std::string_view kFuelExtractionContentVersion{
    "raid-fuel-extraction-loop-content-79"};
inline constexpr std::string_view kArmorReadinessContentVersion{
    "base-research-armor-readiness-content-80"};
inline constexpr std::string_view kThrownIlluminationContentVersion{
    "raid-thrown-illumination-content-81"};
inline constexpr std::string_view kRaidBackpackRecoveryContentVersion{
    "raid-load-and-pack-recovery-content-82"};
inline constexpr std::string_view kHospitalFloorplanRoutesContentVersion{
    "raid-hospital-floorplan-routes-content-83"};
inline constexpr std::string_view kFreightBreachContentVersion{
    "raid-freight-breach-route-content-84"};
inline constexpr std::string_view kEmergencyPowerContentVersion{
    "base-emergency-power-and-fuel-logistics-content-85"};
inline constexpr std::string_view kHospitalMedicalReserveContentVersion{
    "hospital-rescue-and-medical-reserve-content-86"};
inline constexpr std::string_view kFieldIntelligenceTradeContentVersion{
    "raid-field-intelligence-trade-content-87"};
inline constexpr std::string_view kFrontierHighRiskBlockadeContentVersion{
    "frontier-high-risk-blockade-and-salvage-content-88"};
inline constexpr std::string_view kRaidLostWeaponPursuitContentVersion{
    "raid-lost-weapon-pursuit-content-89"};
inline constexpr std::string_view kRaidFractureContentVersion{
    "raid-fracture-and-field-stabilization-content-90"};
inline constexpr std::string_view kRaidNightRendezvousContentVersion{
    "raid-night-rendezvous-and-engineering-training-content-91"};
inline const MapDefinitionId kRaidNightRendezvousMapId{"map.raid.industrial"};
inline const RescueDefinitionId kRaidNightRendezvousRescueId{
    "rescue.night_rendezvous.ashworks_yard"};
inline constexpr float kRaidNightRendezvousCoverRadius{96.0F};
inline constexpr float kRaidNightRendezvousDurationSeconds{12.0F};
inline const ItemDefinitionId kRaidFieldSplintId{"item.medical.field_splint"};
inline const BaseManufacturingRecipeDefinitionId kRaidFieldSplintRecipeId{
    "base_manufacturing.field_splint"};
inline const EnemyCombatDefinitionId kHospitalLowLungeEnemyId{"enemy.infected.low_lunge"};
inline constexpr Vec2 kHospitalLowLungeSpawnPosition{1940.0F, 850.0F};
inline const ItemDefinitionId kRaidLostWeaponPursuitCorpseId{
    "item.container.base_storage_crate"};
inline const ItemDefinitionId kBlockadeSalvageItemId{"item.loot.machine_tool_set"};
inline const ItemDefinitionId kFieldIntelligenceDocumentId{"item.loot.raw_intelligence_document"};
inline const MapDefinitionId kFieldIntelligenceSourceMapId{"map.raid.riverside"};
inline const MapDefinitionId kFieldIntelligenceTargetMapId{"map.raid.frontier_exchange"};
inline constexpr std::uint32_t kFieldIntelligenceSalePrice{72U};
inline const BaseFacilityDefinitionId kBaseGeneratorFacilityId{"base_facility.generator"};
inline const BaseConstructionProjectDefinitionId kBaseGeneratorProjectId{
    "base_construction.generator.level_1"};
inline const ItemDefinitionId kFixedRaidOpticId{"item.component.optic_4x_5_45"};
inline const ItemDefinitionId kFirstBatchFixedRaidOpticId{"item.component.lr01_scope"};
[[nodiscard]] inline const ItemDefinitionId &fixedRaidOpticId(bool firstBatch) noexcept
{
    return firstBatch ? kFirstBatchFixedRaidOpticId : kFixedRaidOpticId;
}
inline const ItemDefinitionId kExpanding545AmmunitionId{"item.ammunition.5_45x39_expanding"};
inline const ItemDefinitionId kHospitalNightVisionId{"item.device.night_vision_basic"};
inline const ItemDefinitionId kHospitalFloorplanItemId{"item.intelligence.hospital_floorplan"};
inline const MapDefinitionId kHospitalFloorplanMapId{"map.raid.hospital_district"};
inline const RaidSpaceDefinitionId kHospitalFloorplanSpaceId{"raid_space.hospital_district.main_building"};
inline const RescueDefinitionId kHospitalMedicalRescueId{"rescue.ordinary.hospital_district"};
inline const ItemDefinitionId kHospitalFirstAidStockId{"item.loot.first_aid_stock"};
inline constexpr std::string_view kHospitalRescueParkingDistrict{"district.hospital.parking"};
inline constexpr std::string_view kHospitalRescueCampusDistrict{"district.hospital.campus"};
inline const ItemDefinitionId kRaidLockpickId{"item.loot.lockpick"};
inline const ItemDefinitionId kFreightCrateKeyId{"item.loot.freight_crate_key"};
inline const ItemDefinitionId kFreightBreachWedgesId{"item.loot.freight_breach_wedges"};
inline const BaseManufacturingRecipeDefinitionId kFreightBreachRecipeId{
    "base_manufacturing.freight_breach_wedges"};
inline const ItemDefinitionId kFreightCrateSupplyId{"item.loot.precision_components"};
inline const ItemDefinitionId kRaidFuelCanId{"item.loot.extraction_fuel_can"};
inline const ItemDefinitionId kArmorRepairBlueprintId{"item.loot.armor_repair_blueprint"};
inline const BaseManufacturingRecipeDefinitionId kArmorRepairResearchId{
    "base_manufacturing.research_armor_repair"};
inline const BaseManufacturingRecipeDefinitionId kArmorRepairRecipeId{
    "base_manufacturing.armor_repair_tool"};
inline const ItemDefinitionId kThrownIlluminationItemId{"item.throwable.field_flare"};
inline const ItemDefinitionId kRaidAlarmItemId{"item.utility.proximity_alarm"};
inline const BaseManufacturingRecipeDefinitionId kRaidAlarmRecipeId{"base_manufacturing.proximity_alarm"};
inline const ItemDefinitionId kRaidFireBottleItemId{"item.throwable.fire_bottle"};
inline const BaseManufacturingRecipeDefinitionId kRaidFireBottleRecipeId{"base_manufacturing.fire_bottle"};
inline const ItemDefinitionId kRaidSmokeItemId{"item.throwable.smoke_canister"};
inline const BaseManufacturingRecipeDefinitionId kThrownIlluminationRecipeId{
    "base_manufacturing.field_flare"};
inline constexpr std::uint32_t kArmorRepairResearchDurationMinutes{360U};
inline const MapDefinitionId kArmorRepairBlueprintMapId{"map.raid.industrial"};
inline const MapDefinitionId kFreightKeySourceMapId{"map.raid.riverside"};
inline const MapDefinitionId kFreightCrateMapId{"map.raid.frontier_exchange"};
inline const RaidSpaceDefinitionId kFreightCrateSpaceId{"raid_space.frontier_exchange.freight_service_bay"};
inline constexpr std::string_view kFreightCrateSlotId{"freight_sealed_crate"};
inline constexpr std::string_view kRaidFuelLootSlotId{"freight_manifest"};

[[nodiscard]] inline bool isHospitalNightVisionLootSlot(
    const MapDefinitionId &map, const RaidSpaceDefinitionId &space, std::string_view slotId)
{
    return map.value() == "map.raid.hospital_district" &&
        space.value() == "raid_space.hospital_district.main_building" &&
        slotId == "hospital_service";
}

[[nodiscard]] inline bool isHospitalFloorplanLootSlot(
    const MapDefinitionId &map, const RaidSpaceDefinitionId &space, std::string_view slotId)
{
    return map == kHospitalFloorplanMapId && space == kHospitalFloorplanSpaceId &&
        slotId == "hospital_reception";
}

[[nodiscard]] inline bool isHospitalPharmacyLootSlot(
    const MapDefinitionId &map, const RaidSpaceDefinitionId &space, std::string_view slotId)
{
    return map == kHospitalFloorplanMapId && space == kHospitalFloorplanSpaceId &&
        slotId == "hospital_pharmacy";
}

[[nodiscard]] inline bool isHospitalFractureLootSlot(
    const MapDefinitionId &map, const RaidSpaceDefinitionId &space, std::string_view slotId)
{
    return map == kHospitalFloorplanMapId && space == kHospitalFloorplanSpaceId &&
        slotId == "hospital_emergency";
}

[[nodiscard]] inline bool isHospitalRescueDistrictInstance(
    std::string_view instanceId, std::string_view archetypeId) noexcept
{
    return instanceId.starts_with(archetypeId) &&
        instanceId.substr(archetypeId.size()) == ".1";
}

inline constexpr std::string_view kRaidFireSupportContentVersion{
    "raid-single-fire-support-content-92"};

inline constexpr std::string_view kRiversideArmedScavengersContentVersion{
    "raid-riverside-armed-scavengers-content-93"};
inline constexpr float kRaidScavengerRetreatExitRadius = 8.0F;

inline constexpr std::string_view kHospitalHybridOutdoorContentVersion{
    "proc-map-hospital-outdoor-content-94"};
inline constexpr std::string_view kGunsmithFirstBatchContentVersion{"gunsmith-first-batch-content-95"};
[[nodiscard]] inline bool supportsHospitalHybridOutdoorContent(std::string_view version) noexcept
{
    return version == kHospitalHybridOutdoorContentVersion || version == kGunsmithFirstBatchContentVersion;
}
inline constexpr std::uint32_t kHospitalLegacyOutdoorLayoutVersion = 4U;
inline constexpr std::uint32_t kHospitalHybridOutdoorLayoutVersion = 6U;
inline constexpr std::uint32_t kHospitalLandmarkInteriorLayoutVersion = 7U;
inline const RaidSpaceDefinitionId kHospitalDepotSpaceId{"raid_space.hospital_district.transport_depot"};

[[nodiscard]] constexpr bool isHospitalHybridLayoutVersion(std::uint32_t version) noexcept
{
    return version == kHospitalHybridOutdoorLayoutVersion || version == kHospitalLandmarkInteriorLayoutVersion;
}

[[nodiscard]] inline bool supportsRiversideArmedScavengersContent(std::string_view version) noexcept
{
    return version == kRiversideArmedScavengersContentVersion || supportsHospitalHybridOutdoorContent(version);
}

[[nodiscard]] inline bool supportsRaidScavengerRetreatContent(std::string_view version) noexcept
{
    return supportsHospitalHybridOutdoorContent(version);
}

[[nodiscard]] inline bool supportsFieldClueCacheContent(std::string_view version) noexcept
{
    return supportsHospitalHybridOutdoorContent(version);
}

[[nodiscard]] inline bool supportsBaseRationPolicyContent(std::string_view version) noexcept
{
    return supportsHospitalHybridOutdoorContent(version);
}

[[nodiscard]] inline bool supportsWorkshopExpediteContent(std::string_view version) noexcept
{
    return supportsHospitalHybridOutdoorContent(version);
}

[[nodiscard]] inline bool supportsRaidVolatileBarrelsContent(std::string_view version) noexcept
{
    return supportsHospitalHybridOutdoorContent(version);
}

[[nodiscard]] inline bool supportsFieldBarterContent(std::string_view version) noexcept
{
    return supportsHospitalHybridOutdoorContent(version);
}

[[nodiscard]] inline bool supportsRaidFireSupportContent(std::string_view version) noexcept
{
    return version == kRaidFireSupportContentVersion || supportsRiversideArmedScavengersContent(version);
}

[[nodiscard]] inline bool supportsRaidNightRendezvousContent(std::string_view version) noexcept
{
    return version == kRaidNightRendezvousContentVersion || supportsRaidFireSupportContent(version);
}

[[nodiscard]] inline bool supportsRaidFractureContent(std::string_view version) noexcept
{
    return version == kRaidFractureContentVersion || supportsRaidNightRendezvousContent(version);
}

[[nodiscard]] inline bool supportsLostWeaponPursuitContent(std::string_view version) noexcept
{
    return version == kRaidLostWeaponPursuitContentVersion || supportsRaidFractureContent(version);
}

[[nodiscard]] inline bool supportsFrontierHighRiskBlockadeContent(std::string_view version) noexcept
{
    return version == kFrontierHighRiskBlockadeContentVersion ||
        supportsLostWeaponPursuitContent(version);
}

[[nodiscard]] inline bool supportsFieldIntelligenceTradeContent(std::string_view version) noexcept
{
    return version == kFieldIntelligenceTradeContentVersion ||
        supportsFrontierHighRiskBlockadeContent(version);
}

[[nodiscard]] inline bool supportsHospitalMedicalReserveContent(std::string_view version) noexcept
{
    return version == kHospitalMedicalReserveContentVersion ||
        supportsFieldIntelligenceTradeContent(version);
}

[[nodiscard]] inline bool supportsEmergencyPowerContent(std::string_view version) noexcept
{
    return version == kEmergencyPowerContentVersion || supportsHospitalMedicalReserveContent(version);
}

[[nodiscard]] inline bool supportsFreightBreachContent(std::string_view version) noexcept
{
    return version == kFreightBreachContentVersion || supportsEmergencyPowerContent(version);
}

[[nodiscard]] inline bool supportsHospitalFloorplanRoutesContent(std::string_view version) noexcept
{
    return version == kHospitalFloorplanRoutesContentVersion || supportsFreightBreachContent(version);
}

[[nodiscard]] inline bool supportsRaidBackpackRecoveryContent(std::string_view version) noexcept
{
    return version == kRaidBackpackRecoveryContentVersion || supportsHospitalFloorplanRoutesContent(version);
}

[[nodiscard]] inline bool supportsThrownIlluminationContent(std::string_view version) noexcept
{
    return version == kThrownIlluminationContentVersion || supportsRaidBackpackRecoveryContent(version);
}

[[nodiscard]] inline bool supportsArmorReadinessContent(std::string_view version) noexcept
{
    return version == kArmorReadinessContentVersion || supportsThrownIlluminationContent(version);
}

[[nodiscard]] inline bool supportsFuelExtractionContent(std::string_view version) noexcept
{
    return version == kFuelExtractionContentVersion || supportsArmorReadinessContent(version);
}

[[nodiscard]] inline bool crossMapFreightCompatibleContent(std::string_view version) noexcept
{
    return version == kCrossMapFreightContentVersion || supportsFuelExtractionContent(version);
}

[[nodiscard]] inline bool hospitalNightCompatibleContent(std::string_view version) noexcept
{
    return version == kHospitalNightOperationsContentVersion || crossMapFreightCompatibleContent(version);
}

[[nodiscard]] inline bool opticsCompatibleContent(std::string_view version) noexcept
{
    return version == kOpticsContentVersion || version == kAmmoLoopContentVersion ||
        hospitalNightCompatibleContent(version);
}

[[nodiscard]] inline bool runnerCompatibleContent(std::string_view version) noexcept
{
    return version == "raid-runner-infected-content-73" ||
        version == kWeaponHandlingContentVersion || opticsCompatibleContent(version);
}

class ContentRegistryError : public std::runtime_error
{
public:
    using std::runtime_error::runtime_error;
};

struct LootContentEntry
{
    ItemDefinitionId itemDefinitionId;
    std::uint32_t weight{};
    std::uint32_t minimumQuantity{1};
    std::uint32_t maximumQuantity{1};
};

struct LootTableDefinition
{
    LootTableDefinitionId id;
    std::uint32_t rollCount{};
    std::vector<LootContentEntry> entries;
    std::vector<LootContentEntry> legacyGunsmithEntries;
    [[nodiscard]] const std::vector<LootContentEntry> &snapshotEntries(bool firstBatch) const noexcept
    {
        return !firstBatch && !legacyGunsmithEntries.empty() ? legacyGunsmithEntries : entries;
    }
};

struct EnemySpawnDefinition
{
    Vec2 position{};
    Vec2 size{};
    int maximumHealth{};
};

struct EnemyDeploymentDefinition
{
    EnemyDeploymentDefinitionId id;
    std::vector<EnemySpawnDefinition> enemies;
};

struct ContentGridSize
{
    int width{};
    int height{};
};

struct ContentColor
{
    std::uint8_t red{255};
    std::uint8_t green{255};
    std::uint8_t blue{255};
};

struct ContentRect
{
    Vec2 position{};
    Vec2 size{};

    friend bool operator==(ContentRect first, ContentRect second) noexcept
    {
        return first.position.x == second.position.x &&
            first.position.y == second.position.y &&
            first.size.x == second.size.x &&
            first.size.y == second.size.y;
    }
};

struct GroundItemDefinition
{
    ItemDefinitionId itemDefinitionId;
    Vec2 position{};
    std::uint32_t quantity{1};
};

struct StorageCabinetDefinition
{
    ContentRect bounds;
    float interactionRange{};
    ContentGridSize inventorySize;
};

struct RaidRuleDefinition
{
    float durationSeconds{};
    float extractionDurationSeconds{};
};

struct RaidLootSlotDefinition
{
    std::string id;
    std::string route;
    Vec2 position{};
};

struct CaliberDefinition
{
    CaliberDefinitionId id;
    std::string displayName;

    friend bool operator==(
        const CaliberDefinition &,
        const CaliberDefinition &) = default;
};

enum class RaidDistrictKind : std::uint8_t;

struct HighRiskCrisisDefinition
{
    std::string id;
    std::string displayName;
    std::string warning;
    std::vector<RaidDistrictKind> allowedDistrictKinds;
    float initialWaveDelaySeconds{};
    float waveIntervalSeconds{};
    std::uint32_t waveSize{};
    std::uint32_t activeEnemyCap{};
    std::uint32_t pressureSpawnCount{};
    LootTableDefinitionId advancedLootTableId;

    friend bool operator==(
        const HighRiskCrisisDefinition &,
        const HighRiskCrisisDefinition &) = default;
};

struct HighRiskRaidDefinition
{
    bool enabled{};
    float regularPhaseDurationSeconds{};
    ContentRect emergencyExtractionPoint;
    float emergencyExtractionDurationSeconds{};
    ContentRect conditionalExtractionPoint;
    float conditionalExtractionDurationSeconds{};
    std::uint64_t conditionalExtractionMaximumWeightGrams{};
    float initialWaveDelaySeconds{};
    float waveIntervalSeconds{};
    std::uint32_t waveSize{};
    std::uint32_t activeEnemyCap{};
    std::vector<EnemySpawnDefinition> pressureSpawns;
    ContentRect activationControlPoint;
    float activationDurationSeconds{};
    ContentRect advancedResourceArea;
    LootTableDefinitionId advancedLootTableId;
    std::vector<RaidLootSlotDefinition> advancedLootSlots;
    std::vector<HighRiskCrisisDefinition> crises;
};

struct SpawnExtractionPairDefinition
{
    std::string id;
    Vec2 playerSpawn{};
    ContentRect extractionPoint;
};

struct BallisticBlockerDefinition
{
    std::string id;
    ContentRect bounds;
};

struct RaidTravelDefinition
{
    std::uint32_t outboundMinutes{};
    std::uint32_t returnMinutes{};
    std::uint32_t failureRegroupMinutes{};

    friend bool operator==(
        const RaidTravelDefinition &,
        const RaidTravelDefinition &) = default;
};

struct GunsmithFullMaintenanceDefinition
{
    std::uint32_t baseCost{};
    std::uint32_t currentDurabilityCostPerPoint{};
    std::uint32_t maximumDurabilityCostPerPoint{};

    friend bool operator==(
        const GunsmithFullMaintenanceDefinition &,
        const GunsmithFullMaintenanceDefinition &) = default;
};

[[nodiscard]] const RaidSpaceDefinitionId &outdoorRaidSpaceId();

struct RaidExteriorPlacementDefinition
{
    std::string id;
    ContentRect entrance;
    Vec2 returnPoint{};

    friend bool operator==(
        const RaidExteriorPlacementDefinition &left,
        const RaidExteriorPlacementDefinition &right) noexcept
    {
        return left.id == right.id &&
            left.entrance == right.entrance &&
            left.returnPoint.x == right.returnPoint.x &&
            left.returnPoint.y == right.returnPoint.y;
    }
};

struct RaidRoomLabelDefinition
{
    std::string id;
    std::string displayName;
    ContentRect bounds;
    friend bool operator==(const RaidRoomLabelDefinition &, const RaidRoomLabelDefinition &) = default;
};

struct RaidInteriorDefinition
{
    RaidSpaceDefinitionId id;
    std::string displayName;
    std::uint32_t intelligencePrice{};
    Vec2 worldSize{};
    // The first candidate remains the legacy fixed portal for rules v12.
    ContentRect exteriorEntrance;
    Vec2 exteriorReturn{};
    std::vector<RaidExteriorPlacementDefinition> exteriorPlacements;
    Vec2 interiorSpawn{};
    ContentRect interiorExit;
    std::vector<BallisticBlockerDefinition> ballisticBlockers;
    std::vector<EnemySpawnDefinition> enemies;
    LootTableDefinitionId lootTableId;
    std::vector<RaidLootSlotDefinition> lootSlots;

    // Decorative signs only: not collision, discovery, loot or navigation.
    // Geometry changes require a new space identity, not reinterpretation of a saved room.
    std::vector<RaidRoomLabelDefinition> roomLabels;
    std::string landmarkDefinitionId;

    friend bool operator==(
        const RaidInteriorDefinition &,
        const RaidInteriorDefinition &) = default;
};

struct RaidOperationBriefingDefinition
{
    std::string difficulty;
    std::string warning;
    std::array<std::uint32_t, kRaidIntelligenceCategoryCount> prices{};

    [[nodiscard]] std::uint32_t price(
        RaidIntelligenceCategory category) const noexcept
    {
        return category == RaidIntelligenceCategory::Count
            ? 0U
            : prices[raidIntelligenceCategoryIndex(category)];
    }

    friend bool operator==(
        const RaidOperationBriefingDefinition &,
        const RaidOperationBriefingDefinition &) = default;
};

enum class RegionNodeKind
{
    Base,
    Raid,
    Outpost
};

struct RegionNodeDefinition
{
    RegionNodeDefinitionId id;
    std::string displayName;
    RegionNodeKind kind{RegionNodeKind::Raid};
    std::optional<MapDefinitionId> mapDefinitionId;

    friend bool operator==(
        const RegionNodeDefinition &,
        const RegionNodeDefinition &) = default;
};

struct RegionalOutpostDefinition
{
    RegionalOutpostDefinitionId id;
    std::string displayName;
    RegionNodeDefinitionId nodeId;
    bool initiallyUnlocked{};
    std::uint32_t requiredStaff{};
    std::uint32_t safeShortcutOperations{};
    MapDefinitionId restorationMapDefinitionId;

    friend bool operator==(
        const RegionalOutpostDefinition &,
        const RegionalOutpostDefinition &) = default;
};

enum class RegionalBaseSiteTier
{
    Basic,
    Mature,
    Strategic
};

struct RegionalBaseSiteDefinition
{
    RegionalBaseSiteDefinitionId id;
    std::string displayName;
    RegionNodeDefinitionId nodeId;
    RegionalBaseSiteTier tier{RegionalBaseSiteTier::Basic};
    bool initiallyUnlocked{};
    std::optional<MapDefinitionId> clearanceMapDefinitionId;
    std::optional<RegionalOutpostDefinitionId> outpostDefinitionId;
    std::string advantage;
    std::string disadvantage;
    std::string uniqueFeature;
    bool uniqueFeatureInitiallyRepaired{};
    std::uint32_t uniqueFeatureRepairMaterialUnits{};
    std::uint32_t uniqueFeatureRepairMinutes{};
    std::uint32_t uniqueFeatureManufacturingDurationPercent{100U};
    std::uint32_t dailyBaseThreatUnits{1U};
    MapDefinitionId perimeterSweepMapDefinitionId;
    std::uint32_t perimeterSweepThreatReductionUnits{};
    std::uint32_t migrationMinutes{};
    std::uint32_t coreFacilitySlots{};

    friend bool operator==(
        const RegionalBaseSiteDefinition &,
        const RegionalBaseSiteDefinition &) = default;
};

struct RegionRouteDefinition
{
    RegionRouteDefinitionId id;
    std::string displayName;
    RegionNodeDefinitionId from;
    RegionNodeDefinitionId to;
    std::uint32_t travelMinutes{};
    std::optional<RegionalOutpostDefinitionId> requiredOnlineOutpostId;

    friend bool operator==(
        const RegionRouteDefinition &,
        const RegionRouteDefinition &) = default;
};

struct RegionalOperationsDefinition
{
    RegionNodeDefinitionId initialBaseNodeId;
    std::uint32_t maximumEstablishedOutposts{};
    std::vector<RegionNodeDefinition> nodes;
    std::vector<RegionalBaseSiteDefinition> baseSites;
    std::vector<RegionalOutpostDefinition> outposts;
    std::vector<RegionRouteDefinition> routes;
};

struct RaidRecoveryDefinition
{
    std::uint32_t serviceFee{};
    std::uint32_t durationMinutes{};

    friend bool operator==(
        const RaidRecoveryDefinition &,
        const RaidRecoveryDefinition &) = default;
};

enum class RaidRescueSubjectKind
{
    OrdinaryResidents
};

enum class BaseResidentProfession
{
    General,
    Medical,
    Engineering,
    Combat
};

struct RaidRescueDefinition
{
    RescueDefinitionId id;
    RaidRescueSubjectKind subjectKind{RaidRescueSubjectKind::OrdinaryResidents};
    ContentRect transferPoint;
    float interactionDurationSeconds{};
    std::uint32_t ordinaryResidentCount{};
    std::uint32_t injuredResidentCount{};
    BaseResidentProfession profession{BaseResidentProfession::General};
};

struct PlayerBaseMedicalDefinition
{
    std::uint32_t missingHealthCostPerPoint{};
    std::uint32_t lightBleedingCost{};
    std::uint32_t heavyBleedingCost{};
    std::uint32_t fractureCost{};

    friend bool operator==(
        const PlayerBaseMedicalDefinition &,
        const PlayerBaseMedicalDefinition &) = default;
};

struct ResidentMedicalDefinition
{
    std::uint32_t requiredContribution{};
    std::uint32_t durationMinutes{};

    friend bool operator==(
        const ResidentMedicalDefinition &,
        const ResidentMedicalDefinition &) = default;
};

struct BaseOperationsDefinition
{
    std::uint32_t strainedBelowReserveDays{};
    std::uint32_t supportedAtReserveDays{};

    friend bool operator==(
        const BaseOperationsDefinition &,
        const BaseOperationsDefinition &) = default;
};

struct BaseMoraleDefinition
{
    std::uint32_t recoveryDaysFromLow{};
    std::uint32_t lowManufacturingDurationPercent{};
    std::uint32_t stableManufacturingDurationPercent{};
    std::uint32_t highManufacturingDurationPercent{};
    std::uint32_t eventCycleDays{};

    friend bool operator==(
        const BaseMoraleDefinition &,
        const BaseMoraleDefinition &) = default;
};

struct BaseWorkforceDefinition
{
    std::uint32_t generalFallbackDurationPercent{};
    std::uint32_t workshopLevel2DurationPercent{};
    std::uint32_t medicalLevel2DurationPercent{};

    friend bool operator==(
        const BaseWorkforceDefinition &,
        const BaseWorkforceDefinition &) = default;
};

struct BaseCommunityEventDefinition
{
    BaseCommunityEventDefinitionId id;
    std::string displayName;
    std::string description;
    std::int32_t moraleEffect{};

    friend bool operator==(
        const BaseCommunityEventDefinition &,
        const BaseCommunityEventDefinition &) = default;
};

struct BasePriorityDefinition
{
    BasePriorityDefinitionId id;
    std::string displayName;
    BaseSupplyCategory category{BaseSupplyCategory::Food};
    std::uint32_t requiredContribution{1};
    std::string sourceHint;

    friend bool operator==(
        const BasePriorityDefinition &,
        const BasePriorityDefinition &) = default;
};

struct BasePriorityPopulationTier
{
    std::uint32_t minimumPopulation{};
    std::uint32_t wishCount{1};

    friend bool operator==(
        const BasePriorityPopulationTier &,
        const BasePriorityPopulationTier &) = default;
};

enum class BaseFacilityUpgradeTarget
{
    Dormitory,
    KitchenWater,
    Workshop,
    Medical,
    Generator
};

struct BaseFacilityDefinition
{
    BaseFacilityDefinitionId id;
    std::string displayName;
    bool requiredForMigration{};
    bool initiallyOwned{};
    bool initiallyInstalled{};

    friend bool operator==(
        const BaseFacilityDefinition &,
        const BaseFacilityDefinition &) = default;
};

struct BaseConstructionProjectDefinition
{
    BaseConstructionProjectDefinitionId id;
    std::string displayName;
    BaseFacilityUpgradeTarget target{BaseFacilityUpgradeTarget::Dormitory};
    std::uint32_t requiredLevel{};
    std::uint32_t targetLevel{};
    std::uint32_t materialCost{};
    std::uint32_t workerCount{};
    std::uint32_t durationMinutes{};
    std::uint32_t bedCapacityAfter{};

    friend bool operator==(
        const BaseConstructionProjectDefinition &,
        const BaseConstructionProjectDefinition &) = default;
};

struct BaseManufacturingInputDefinition
{
    ItemDefinitionId itemDefinitionId;
    std::uint32_t quantity{1};

    friend bool operator==(
        const BaseManufacturingInputDefinition &,
        const BaseManufacturingInputDefinition &) = default;
};

struct BaseManufacturingRecipeDefinition
{
    BaseManufacturingRecipeDefinitionId id;
    std::string displayName;
    std::vector<BaseManufacturingInputDefinition> inputs;
    ItemDefinitionId outputItemDefinitionId;
    std::uint32_t outputQuantity{1};
    std::uint32_t workerCount{1};
    std::uint32_t durationMinutes{};

    friend bool operator==(
        const BaseManufacturingRecipeDefinition &,
        const BaseManufacturingRecipeDefinition &) = default;
};

enum class RaidDistrictKind : std::uint8_t
{
    Industrial,
    Logistics,
    Highway,
    OpenGround,
    Greenbelt,
    RoadsideService
};

struct RaidDistrictArchetypeDefinition
{
    std::string id;
    std::string displayName;
    RaidDistrictKind kind{RaidDistrictKind::OpenGround};
    std::uint32_t instanceCount{1};

    friend bool operator==(
        const RaidDistrictArchetypeDefinition &,
        const RaidDistrictArchetypeDefinition &) = default;
};

struct RaidLandmarkTemplateDefinition
{
    std::string id;
    std::string displayName;
    RaidDistrictKind districtKind{RaidDistrictKind::Logistics};
    Vec2 footprintCells{8.0F, 6.0F};
    // Optional authored footprints in normalized landmark-local coordinates.
    // Empty retains the legacy three-building layout, including its hash.
    std::vector<ContentRect> structures;

    friend bool operator==(
        const RaidLandmarkTemplateDefinition &left,
        const RaidLandmarkTemplateDefinition &right)
    {
        return left.id == right.id &&
            left.displayName == right.displayName &&
            left.districtKind == right.districtKind &&
            left.footprintCells.x == right.footprintCells.x &&
            left.footprintCells.y == right.footprintCells.y &&
            left.structures == right.structures;
    }
};

enum class RaidResourcePointKind : std::uint8_t
{
    Ordinary,
    HighValue,
    LandmarkSpecific
};

enum class RaidEncounterKind : std::uint8_t
{
    Patrol,
    Guard,
    Ambush
};

struct RaidEncounterArchetypeDefinition
{
    std::string id;
    RaidEncounterKind kind{RaidEncounterKind::Guard};
    std::vector<RaidDistrictKind> allowedDistrictKinds;
    std::uint32_t minimumGroups{1};
    std::uint32_t maximumGroups{1};
    std::uint32_t minimumMembers{3};
    std::uint32_t maximumMembers{5};
    float activationDistance{240.0F};
    float patrolRadius{320.0F};
    std::optional<EnemyCombatDefinitionId> armoredMemberDefinition;
    std::optional<EnemyCombatDefinitionId> runnerMemberDefinition;

    friend bool operator==(
        const RaidEncounterArchetypeDefinition &,
        const RaidEncounterArchetypeDefinition &) = default;
};

struct RaidResourcePointArchetypeDefinition
{
    std::string id;
    std::string displayName;
    RaidResourcePointKind kind{RaidResourcePointKind::Ordinary};
    LootTableDefinitionId lootTableId;
    std::vector<RaidDistrictKind> allowedDistrictKinds;
    std::string landmarkDefinitionId;
    std::uint32_t minimumInstances{1};
    std::uint32_t maximumInstances{1};
    std::uint32_t capacity{1};
    std::uint32_t riskTier{1};
    Vec2 footprintCells{3.0F, 3.0F};

    friend bool operator==(
        const RaidResourcePointArchetypeDefinition &,
        const RaidResourcePointArchetypeDefinition &) = default;
};

// Move one street supply indoors without removing a whole outdoor search point.
[[nodiscard]] inline std::uint32_t raidResourcePointCapacity(std::uint32_t layoutVersion,
    const RaidResourcePointArchetypeDefinition &archetype, std::string_view instanceId) noexcept
{
    if (layoutVersion == kHospitalLandmarkInteriorLayoutVersion &&
        instanceId == "resource_point.hospital.street_supplies:0" && archetype.capacity > 1U)
        return archetype.capacity - 1U;
    return archetype.capacity;
}

// Content owns the theme grammar while every accepted per-Raid result is
// frozen in PendingRaidSnapshot. Layout v3 uses a fine outdoor grid plus a
// coarser district grid and presentation chunks; fixed maps remain unchanged.
struct ProceduralOutdoorDefinition
{
    bool enabled{};
    std::uint32_t layoutVersion{1};
    std::uint32_t columns{16};
    std::uint32_t rows{9};
    std::uint32_t districtColumns{8};
    std::uint32_t districtRows{4};
    std::uint32_t chunkSizeCells{16};
    std::uint32_t minimumBranchRoads{2};
    std::uint32_t maximumBranchRoads{4};
    std::uint32_t minimumBlockers{18};
    std::uint32_t maximumBlockers{26};
    std::uint32_t minimumDecorativeProps{};
    std::uint32_t maximumDecorativeProps{};
    std::uint32_t minimumRoadObstacles{};
    std::uint32_t maximumRoadObstacles{};
    std::uint32_t minimumPuddlePatches{};
    std::uint32_t maximumPuddlePatches{};
    std::uint32_t minimumInitialEnemies{};
    std::uint32_t maximumInitialEnemies{};
    float minimumEnemySpawnDistance{};
    std::uint32_t maximumAttempts{8};
    std::uint32_t anchorClearanceCells{1};
    std::vector<RaidDistrictArchetypeDefinition> districtArchetypes;
    std::map<std::string, std::vector<RaidDistrictKind>> anchorDistrictKinds;
    std::vector<RaidLandmarkTemplateDefinition> landmarkTemplates;
    std::vector<RaidResourcePointArchetypeDefinition> resourcePointArchetypes;
    std::vector<RaidEncounterArchetypeDefinition> encounterArchetypes;
    bool roadNetworkV1{};

    friend bool operator==(
        const ProceduralOutdoorDefinition &,
        const ProceduralOutdoorDefinition &) = default;
};

struct RaidCredentialExtractionDefinition
{
    RaidExtractionPermissionDefinitionId permissionId;
    std::string investigationPointId;
    RaidSpaceDefinitionId investigationSpaceId;
    Vec2 investigationPoint{};
    float investigationRadius{72.0F};
    float investigationDurationSeconds{2.0F};
    ContentRect extractionPoint;
    float extractionDurationSeconds{6.0F};
};

struct MapDefinition
{
    MapDefinitionId id;
    std::string displayName;
    std::string routeProfile;
    RaidTravelDefinition travel;
    RaidRecoveryDefinition recovery;
    RaidOperationBriefingDefinition operationBriefing;
    std::string backgroundTexturePath;
    ContentColor backgroundTint;
    Vec2 worldSize{};
    ContentRect walkableBounds;
    Vec2 playerSpawn{};
    ContentGridSize defaultInventorySize;
    std::vector<BallisticBlockerDefinition> ballisticBlockers;
    std::vector<GroundItemDefinition> groundItems;
    StorageCabinetDefinition storageCabinet;
    ContentRect extractionPoint;
    RaidRuleDefinition raidRules;
    std::optional<RaidRescueDefinition> rescue;
    std::optional<RaidCredentialExtractionDefinition> credentialExtraction;
    HighRiskRaidDefinition highRisk;
    LootTableDefinitionId storageLootTableId;
    EnemyDeploymentDefinitionId enemyDeploymentId;
    std::vector<SpawnExtractionPairDefinition> spawnExtractionPairs;
    std::vector<EnemyDeploymentDefinitionId> raidEnemyDeploymentIds;
    std::vector<RaidLootSlotDefinition> raidLootSlots;
    LootTableDefinitionId raidLootTableId;
    ProceduralOutdoorDefinition proceduralOutdoor;
    std::vector<RaidInteriorDefinition> interiors;
    std::vector<Vec2> fieldIntelligenceTradePositions;
    std::optional<RaidRescueDefinition> nightRendezvous;
};

// A player-facing role target. It describes acceptable published content and
// never owns or moves Profile assets; readiness is projected separately from
// the actual equipped/carry tree.
struct LoadoutArchetypeDefinition
{
    LoadoutArchetypeDefinitionId id;
    std::string displayName;
    std::string description;
    std::vector<ItemDefinitionId> weaponDefinitionIds;
    std::vector<ItemDefinitionId> bodyArmorDefinitionIds;
    std::vector<ItemDefinitionId> chestRigDefinitionIds;
    std::vector<ItemDefinitionId> backpackDefinitionIds;
    std::uint32_t minimumCompatibleRounds{};
    MapDefinitionId recommendedMapDefinitionId;
    bool recommendsHighRisk{};

    friend bool operator==(
        const LoadoutArchetypeDefinition &,
        const LoadoutArchetypeDefinition &) = default;
};

class ContentRegistry
{
public:
    [[nodiscard]] const FortificationDefinition *findFortification(
        const FortificationDefinitionId &id) const noexcept
    {
        const auto found = fortifications_.find(id);
        return found == fortifications_.end() ? nullptr : &found->second;
    }
    [[nodiscard]]
    static ContentRegistry fromJson(
        std::string_view jsonText);

    [[nodiscard]]
    const std::string &contentVersion() const noexcept;

    [[nodiscard]]
    const std::vector<std::string> &
    publishedResources() const noexcept;

    [[nodiscard]]
    const std::vector<ItemDefinition> &items() const noexcept;

    [[nodiscard]] const std::vector<ItemDefinitionId> &
    fixedSupplyItemIds() const noexcept;

    [[nodiscard]] const std::vector<CaliberDefinition> &
    calibers() const noexcept;

    [[nodiscard]]
    const std::vector<LootTableDefinition> &
    lootTables() const noexcept;

    [[nodiscard]]
    const std::vector<EnemyDeploymentDefinition> &
    enemyDeployments() const noexcept;

    [[nodiscard]]
    const std::vector<MapDefinition> &maps() const noexcept;

    [[nodiscard]] const std::vector<LoadoutArchetypeDefinition> &
    loadoutArchetypes() const noexcept;

    [[nodiscard]] const LoadoutArchetypeDefinition &loadoutArchetype(
        const LoadoutArchetypeDefinitionId &id) const;

    [[nodiscard]]
    const GunsmithFullMaintenanceDefinition &
    gunsmithFullMaintenance() const noexcept;

    [[nodiscard]] const PlayerBaseMedicalDefinition &
    playerBaseMedical() const noexcept;

    [[nodiscard]] const ResidentMedicalDefinition &
    residentMedical() const noexcept;

    [[nodiscard]]
    const BaseOperationsDefinition &baseOperations() const noexcept;

    [[nodiscard]] const BaseMoraleDefinition &baseMorale() const noexcept;

    [[nodiscard]] const BaseWorkforceDefinition &baseWorkforce() const noexcept;

    [[nodiscard]] const RegionalOperationsDefinition &
    regionalOperations() const noexcept;

    [[nodiscard]] const RegionNodeDefinition &regionNode(
        const RegionNodeDefinitionId &id) const;

    [[nodiscard]] const RegionalOutpostDefinition &regionalOutpost(
        const RegionalOutpostDefinitionId &id) const;

    [[nodiscard]] const RegionalBaseSiteDefinition &regionalBaseSite(
        const RegionalBaseSiteDefinitionId &id) const;

    [[nodiscard]] const RegionRouteDefinition &regionRoute(
        const RegionRouteDefinitionId &id) const;

    [[nodiscard]] const std::vector<BaseCommunityEventDefinition> &
    baseCommunityEvents() const noexcept;

    [[nodiscard]] const BaseCommunityEventDefinition &baseCommunityEvent(
        const BaseCommunityEventDefinitionId &id) const;

    [[nodiscard]] std::uint32_t
    basePriorityCycleMinutes() const noexcept;

    [[nodiscard]] const std::vector<BasePriorityDefinition> &
    basePriorities() const noexcept;

    [[nodiscard]] const std::vector<BasePriorityPopulationTier> &
    basePriorityPopulationTiers() const noexcept;

    [[nodiscard]] const BasePriorityDefinition &basePriority(
        const BasePriorityDefinitionId &id) const;

    [[nodiscard]] std::uint32_t
    maximumBaseConstructionMaterials() const noexcept;

    [[nodiscard]] const std::vector<BaseFacilityDefinition> &
    baseFacilities() const noexcept;

    [[nodiscard]] const BaseFacilityDefinition &baseFacility(
        const BaseFacilityDefinitionId &id) const;

    [[nodiscard]] const std::vector<BaseConstructionProjectDefinition> &
    baseConstructionProjects() const noexcept;

    [[nodiscard]] const BaseConstructionProjectDefinition &
    baseConstructionProject(
        const BaseConstructionProjectDefinitionId &id) const;

    [[nodiscard]] const std::vector<BaseManufacturingRecipeDefinition> &
    baseManufacturingRecipes() const noexcept;

    [[nodiscard]] const BaseManufacturingRecipeDefinition &
    baseManufacturingRecipe(
        const BaseManufacturingRecipeDefinitionId &id) const;

    [[nodiscard]]
    const ItemDefinition &item(
        const ItemDefinitionId &id) const;

    [[nodiscard]] const CaliberDefinition &caliber(
        const CaliberDefinitionId &id) const;

    [[nodiscard]] bool ammunitionFitsMagazine(
        const ItemDefinitionId &ammunitionId,
        const ItemDefinitionId &magazineId) const noexcept;

    [[nodiscard]] bool magazineFitsWeapon(
        const ItemDefinitionId &magazineId,
        const ItemDefinitionId &weaponId) const noexcept;

    [[nodiscard]] bool ammunitionFitsWeapon(
        const ItemDefinitionId &ammunitionId,
        const ItemDefinitionId &weaponId) const noexcept;

    [[nodiscard]]
    const LootTableDefinition &lootTable(
        const LootTableDefinitionId &id) const;

    [[nodiscard]]
    const EnemyDeploymentDefinition &enemyDeployment(
        const EnemyDeploymentDefinitionId &id) const;

    [[nodiscard]] const EnemyCombatDefinition &enemyCombatDefinition(
        const EnemyCombatDefinitionId &id) const;

    [[nodiscard]]
    const MapDefinition &map(
        const MapDefinitionId &id) const;

    [[nodiscard]] const RaidInteriorDefinition &raidInterior(
        const RaidSpaceDefinitionId &id) const;

private:
    struct Reader;

    std::map<FortificationDefinitionId, FortificationDefinition> fortifications_;
    std::string contentVersion_;
    std::vector<std::string> publishedResources_;
    std::vector<CaliberDefinition> calibers_;
    std::vector<ItemDefinition> items_;
    std::vector<ItemDefinitionId> fixedSupplyItemIds_;
    std::vector<LootTableDefinition> lootTables_;
    std::vector<EnemyDeploymentDefinition> enemyDeployments_;
    std::map<EnemyCombatDefinitionId, EnemyCombatDefinition> enemyCombatDefinitions_;
    std::vector<MapDefinition> maps_;
    std::vector<LoadoutArchetypeDefinition> loadoutArchetypes_;
    GunsmithFullMaintenanceDefinition gunsmithFullMaintenance_;
    PlayerBaseMedicalDefinition playerBaseMedical_;
    ResidentMedicalDefinition residentMedical_;
    BaseOperationsDefinition baseOperations_;
    BaseMoraleDefinition baseMorale_;
    BaseWorkforceDefinition baseWorkforce_;
    RegionalOperationsDefinition regionalOperations_;
    std::vector<BaseCommunityEventDefinition> baseCommunityEvents_;
    std::uint32_t basePriorityCycleMinutes_{};
    std::vector<BasePriorityDefinition> basePriorities_;
    std::vector<BasePriorityPopulationTier> basePriorityPopulationTiers_;
    std::uint32_t maximumBaseConstructionMaterials_{};
    std::vector<BaseFacilityDefinition> baseFacilities_;
    std::vector<BaseConstructionProjectDefinition>
        baseConstructionProjects_;
    std::vector<BaseManufacturingRecipeDefinition>
        baseManufacturingRecipes_;

    std::map<ItemDefinitionId, std::size_t> itemIndex_;
    std::map<CaliberDefinitionId, std::size_t> caliberIndex_;
    std::map<LootTableDefinitionId, std::size_t> lootTableIndex_;
    std::map<EnemyDeploymentDefinitionId, std::size_t>
        enemyDeploymentIndex_;
    std::map<MapDefinitionId, std::size_t> mapIndex_;
    std::map<LoadoutArchetypeDefinitionId, std::size_t>
        loadoutArchetypeIndex_;
    std::map<BasePriorityDefinitionId, std::size_t> basePriorityIndex_;
    std::map<BaseCommunityEventDefinitionId, std::size_t>
        baseCommunityEventIndex_;
    std::map<BaseConstructionProjectDefinitionId, std::size_t>
        baseConstructionProjectIndex_;
    std::map<BaseFacilityDefinitionId, std::size_t> baseFacilityIndex_;
    std::map<BaseManufacturingRecipeDefinitionId, std::size_t>
        baseManufacturingRecipeIndex_;
    std::map<RegionNodeDefinitionId, std::size_t> regionNodeIndex_;
    std::map<RegionalOutpostDefinitionId, std::size_t>
        regionalOutpostIndex_;
    std::map<RegionalBaseSiteDefinitionId, std::size_t>
        regionalBaseSiteIndex_;
    std::map<RegionRouteDefinitionId, std::size_t> regionRouteIndex_;
};

[[nodiscard]]
std::string_view publishedContentJson() noexcept;

[[nodiscard]]
const ContentRegistry &publishedContentRegistry();

[[nodiscard]]
const MapDefinition &defaultV0MapDefinition();
