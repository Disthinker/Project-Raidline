#include "content_registry_reader.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <utility>
#include <nlohmann/json.hpp>

using namespace content_json;

namespace
{
BaseSupplyCategory parseBaseSupplyCategory(
    const Json &parent,
    std::string_view field)
{
    const std::string value = requiredString(parent, field);
    if (value == "food")
        return BaseSupplyCategory::Food;
    if (value == "hygiene" || value == "medical")
        return BaseSupplyCategory::Medical;
    if (value == "morale" || value == "recreation")
        return BaseSupplyCategory::Recreation;
    if (value == "security")
        return BaseSupplyCategory::Security;
    fail(std::string{field} + " is not a supported Base supply category");
}
}

void ContentRegistry::Reader::readBaseServices()
{
    const Json &baseServices = requiredObject(root, "base_services");
    const Json &gunsmith = requiredObject(
        baseServices,
        "gunsmith_full_maintenance");
    registry.gunsmithFullMaintenance_ =
        GunsmithFullMaintenanceDefinition{
            requiredPositiveUint(gunsmith, "base_cost"),
            requiredPositiveUint(
                gunsmith,
                "current_durability_cost_per_point"),
            requiredPositiveUint(
                gunsmith,
                "maximum_durability_cost_per_point")};
    constexpr std::uint32_t maximumServiceUnitCost = 1000U;
    if (registry.gunsmithFullMaintenance_
                .currentDurabilityCostPerPoint > maximumServiceUnitCost ||
        registry.gunsmithFullMaintenance_
                .maximumDurabilityCostPerPoint > maximumServiceUnitCost)
    {
        fail("gunsmith full-maintenance definition is invalid");
    }

    const Json &playerMedical = requiredObject(
        baseServices,
        "player_medical");
    registry.playerBaseMedical_ = PlayerBaseMedicalDefinition{
        requiredPositiveUint(
            playerMedical,
            "missing_health_cost_per_point"),
        requiredPositiveUint(playerMedical, "light_bleeding_cost"),
        requiredPositiveUint(playerMedical, "heavy_bleeding_cost"),
        supportsRaidFractureContent(registry.contentVersion())
            ? requiredPositiveUint(playerMedical, "fracture_cost") : 0U};
    constexpr std::uint32_t maximumMedicalUnitCost = 10000U;
    if (registry.playerBaseMedical_.missingHealthCostPerPoint >
            maximumMedicalUnitCost ||
        registry.playerBaseMedical_.lightBleedingCost >
            maximumMedicalUnitCost ||
        registry.playerBaseMedical_.heavyBleedingCost >
            maximumMedicalUnitCost ||
        registry.playerBaseMedical_.heavyBleedingCost <
            registry.playerBaseMedical_.lightBleedingCost ||
        registry.playerBaseMedical_.fractureCost > maximumMedicalUnitCost)
    {
        fail("player Base medical definition is invalid");
    }

    const Json &residentMedical = requiredObject(
        baseServices,
        "resident_medical");
    registry.residentMedical_ = ResidentMedicalDefinition{
        requiredPositiveUint(
            residentMedical,
            "required_contribution"),
        requiredPositiveUint(
            residentMedical,
            "duration_minutes")};
    if (registry.residentMedical_.requiredContribution > 1000U ||
        registry.residentMedical_.durationMinutes > 30U * 24U * 60U)
    {
        fail("resident medical definition is invalid");
    }

    const Json &baseOperations = requiredObject(
        root,
        "base_operations");
    registry.baseOperations_ = BaseOperationsDefinition{
        requiredPositiveUint(
            baseOperations,
            "strained_below_reserve_days"),
        requiredPositiveUint(
            baseOperations,
            "supported_at_reserve_days")};
    const BaseOperationsDefinition &operations = registry.baseOperations_;
    constexpr std::uint32_t maximumReserveDays = 30U;
    if (operations.strainedBelowReserveDays <= 1U ||
        operations.strainedBelowReserveDays >=
            operations.supportedAtReserveDays ||
        operations.supportedAtReserveDays > maximumReserveDays)
    {
        fail("Base operations definition is invalid");
    }
}

void ContentRegistry::Reader::readMoraleAndWorkforce()
{
    const Json &baseMorale = requiredObject(root, "base_morale");
    const Json &manufacturingDuration = requiredObject(
        baseMorale,
        "manufacturing_duration_percent");
    registry.baseMorale_ = BaseMoraleDefinition{
        requiredPositiveUint(baseMorale, "recovery_days_from_low"),
        requiredPositiveUint(manufacturingDuration, "low"),
        requiredPositiveUint(manufacturingDuration, "stable"),
        requiredPositiveUint(manufacturingDuration, "high"),
        requiredPositiveUint(baseMorale, "event_cycle_days")};
    const BaseMoraleDefinition &morale = registry.baseMorale_;
    if (morale.recoveryDaysFromLow > 30U ||
        morale.eventCycleDays > 30U ||
        morale.lowManufacturingDurationPercent < 100U ||
        morale.lowManufacturingDurationPercent > 150U ||
        morale.stableManufacturingDurationPercent != 100U ||
        morale.highManufacturingDurationPercent < 75U ||
        morale.highManufacturingDurationPercent > 100U ||
        morale.lowManufacturingDurationPercent <
            morale.stableManufacturingDurationPercent ||
        morale.stableManufacturingDurationPercent <
            morale.highManufacturingDurationPercent)
    {
        fail("Base morale definition is invalid");
    }
    for (const Json &eventValue : requiredArray(baseMorale, "events"))
    {
        if (!eventValue.is_object())
        {
            fail("Base community event must be an object");
        }
        BaseCommunityEventDefinition definition{
            BaseCommunityEventDefinitionId{
                requiredString(eventValue, "id")},
            requiredString(eventValue, "display_name"),
            requiredString(eventValue, "description"),
            requiredSignedInt(eventValue, "morale_effect")};
        if (!hasPrefix(definition.id.value(), "base_event.") ||
            definition.moraleEffect == 0 ||
            definition.moraleEffect < -1 ||
            definition.moraleEffect > 1)
        {
            fail("Base community event definition is invalid");
        }
        const std::size_t index = registry.baseCommunityEvents_.size();
        if (!registry.baseCommunityEventIndex_
                 .emplace(definition.id, index)
                 .second)
        {
            fail("duplicate Base community event definition ID");
        }
        registry.baseCommunityEvents_.push_back(std::move(definition));
    }
    if (registry.baseCommunityEvents_.size() < 2U)
    {
        fail("at least two Base community events are required");
    }

    const Json &baseWorkforce = requiredObject(root, "base_workforce");
    registry.baseWorkforce_ = BaseWorkforceDefinition{
        requiredPositiveUint(
            baseWorkforce, "general_fallback_duration_percent"),
        requiredPositiveUint(
            baseWorkforce, "workshop_level_2_duration_percent"),
        requiredPositiveUint(
            baseWorkforce, "medical_level_2_duration_percent")};
    const BaseWorkforceDefinition &workforce = registry.baseWorkforce_;
    if (workforce.generalFallbackDurationPercent < 100U ||
        workforce.generalFallbackDurationPercent > 300U ||
        workforce.workshopLevel2DurationPercent < 50U ||
        workforce.workshopLevel2DurationPercent > 100U ||
        workforce.medicalLevel2DurationPercent < 50U ||
        workforce.medicalLevel2DurationPercent > 100U)
    {
        fail("Base workforce definition is invalid");
    }
}

void ContentRegistry::Reader::readRegionalOperations()
{
    const Json &regional = requiredObject(root, "regional_operations");
    registry.regionalOperations_.initialBaseNodeId =
        RegionNodeDefinitionId{
            requiredString(regional, "initial_base_node_id")};
    registry.regionalOperations_.maximumEstablishedOutposts =
        requiredPositiveUint(
            regional, "maximum_established_outposts");
    if (registry.regionalOperations_.maximumEstablishedOutposts > 16U)
    {
        fail("regional outpost capacity is invalid");
    }
    for (const Json &nodeValue : requiredArray(regional, "nodes"))
    {
        const std::string kindName = requiredString(nodeValue, "kind");
        RegionNodeKind kind{};
        if (kindName == "base")
        {
            kind = RegionNodeKind::Base;
        }
        else if (kindName == "raid")
        {
            kind = RegionNodeKind::Raid;
        }
        else if (kindName == "outpost")
        {
            kind = RegionNodeKind::Outpost;
        }
        else
        {
            fail("regional node kind is invalid");
        }
        const std::optional<std::string> mapId = optionalString(
            nodeValue, "map_definition_id");
        RegionNodeDefinition definition{
            RegionNodeDefinitionId{requiredString(nodeValue, "id")},
            requiredString(nodeValue, "display_name"),
            kind,
            mapId.has_value()
                ? std::optional<MapDefinitionId>{MapDefinitionId{*mapId}}
                : std::nullopt};
        if (!hasPrefix(definition.id.value(), "region_node.") ||
            definition.displayName.empty() ||
            (definition.kind == RegionNodeKind::Raid) !=
                definition.mapDefinitionId.has_value())
        {
            fail("regional node definition is invalid");
        }
        const std::size_t index =
            registry.regionalOperations_.nodes.size();
        if (!registry.regionNodeIndex_.emplace(
                definition.id, index).second)
        {
            fail("duplicate regional node definition ID");
        }
        registry.regionalOperations_.nodes.push_back(
            std::move(definition));
    }
    const auto initialBase = registry.regionNodeIndex_.find(
        registry.regionalOperations_.initialBaseNodeId);
    if (initialBase == registry.regionNodeIndex_.end() ||
        registry.regionalOperations_.nodes[initialBase->second].kind !=
            RegionNodeKind::Base)
    {
        fail("regional initial Base node is invalid");
    }
    for (const Json &outpostValue :
         requiredArray(regional, "outposts"))
    {
        RegionalOutpostDefinition definition{
            RegionalOutpostDefinitionId{
                requiredString(outpostValue, "id")},
            requiredString(outpostValue, "display_name"),
            RegionNodeDefinitionId{
                requiredString(outpostValue, "node_id")},
            requiredBool(outpostValue, "initially_unlocked"),
            requiredPositiveUint(outpostValue, "required_staff"),
            requiredPositiveUint(
                outpostValue, "safe_shortcut_operations"),
            MapDefinitionId{requiredString(
                outpostValue, "restoration_map_definition_id")}};
        const auto node = registry.regionNodeIndex_.find(
            definition.nodeId);
        if (!hasPrefix(
                definition.id.value(), "regional_outpost.") ||
            definition.displayName.empty() ||
            definition.requiredStaff > 16U ||
            definition.safeShortcutOperations > 1000U ||
            node == registry.regionNodeIndex_.end() ||
            registry.regionalOperations_.nodes[node->second].kind !=
                RegionNodeKind::Outpost)
        {
            fail("regional outpost definition is invalid");
        }
        const std::size_t index =
            registry.regionalOperations_.outposts.size();
        if (!registry.regionalOutpostIndex_.emplace(
                definition.id, index).second)
        {
            fail("duplicate regional outpost definition ID");
        }
        registry.regionalOperations_.outposts.push_back(
            std::move(definition));
    }
    if (registry.regionalOperations_.outposts.empty() ||
        registry.regionalOperations_.maximumEstablishedOutposts >
            registry.regionalOperations_.outposts.size())
    {
        fail("regional outpost definitions are incomplete");
    }
    for (const Json &siteValue :
         requiredArray(regional, "base_sites"))
    {
        const std::string tierName = requiredString(siteValue, "tier");
        RegionalBaseSiteTier tier{};
        if (tierName == "basic")
        {
            tier = RegionalBaseSiteTier::Basic;
        }
        else if (tierName == "mature")
        {
            tier = RegionalBaseSiteTier::Mature;
        }
        else if (tierName == "strategic")
        {
            tier = RegionalBaseSiteTier::Strategic;
        }
        else
        {
            fail("regional Base site tier is invalid");
        }
        const std::optional<std::string> clearanceMap = optionalString(
            siteValue, "clearance_map_definition_id");
        const std::optional<std::string> outpostId = optionalString(
            siteValue, "outpost_definition_id");
        RegionalBaseSiteDefinition definition{
            RegionalBaseSiteDefinitionId{
                requiredString(siteValue, "id")},
            requiredString(siteValue, "display_name"),
            RegionNodeDefinitionId{
                requiredString(siteValue, "node_id")},
            tier,
            requiredBool(siteValue, "initially_unlocked"),
            clearanceMap.has_value()
                ? std::optional<MapDefinitionId>{
                      MapDefinitionId{*clearanceMap}}
                : std::nullopt,
            outpostId.has_value()
                ? std::optional<RegionalOutpostDefinitionId>{
                      RegionalOutpostDefinitionId{*outpostId}}
                : std::nullopt,
            requiredString(siteValue, "advantage"),
            requiredString(siteValue, "disadvantage"),
            requiredString(siteValue, "unique_feature"),
            requiredBool(
                siteValue, "unique_feature_initially_repaired"),
            optionalUint(
                siteValue,
                "unique_feature_repair_material_units"),
            optionalUint(
                siteValue, "unique_feature_repair_minutes"),
            requiredPositiveUint(
                siteValue,
                "unique_feature_manufacturing_duration_percent"),
            requiredPositiveUint(
                siteValue,
                "daily_base_threat_units"),
            MapDefinitionId{requiredString(
                siteValue,
                "perimeter_sweep_map_definition_id")},
            requiredPositiveUint(
                siteValue,
                "perimeter_sweep_threat_reduction_units"),
            requiredPositiveUint(siteValue, "migration_minutes"),
            requiredPositiveUint(siteValue, "core_facility_slots")};
        const auto node = registry.regionNodeIndex_.find(
            definition.nodeId);
        if (!hasPrefix(
                definition.id.value(), "regional_base_site.") ||
            definition.displayName.empty() ||
            definition.advantage.empty() ||
            definition.disadvantage.empty() ||
            definition.uniqueFeature.empty() ||
            definition.uniqueFeatureRepairMaterialUnits > 100U ||
            definition.uniqueFeatureRepairMinutes >
                7U * 24U * 60U ||
            definition.uniqueFeatureManufacturingDurationPercent < 25U ||
            definition.uniqueFeatureManufacturingDurationPercent > 100U ||
            definition.dailyBaseThreatUnits > 20U ||
            definition.perimeterSweepThreatReductionUnits <= 20U ||
            definition.perimeterSweepThreatReductionUnits > 100U ||
            (!definition.uniqueFeatureInitiallyRepaired &&
             (definition.uniqueFeatureRepairMaterialUnits == 0U ||
              definition.uniqueFeatureRepairMinutes == 0U ||
              definition.uniqueFeatureManufacturingDurationPercent ==
                  100U)) ||
            definition.migrationMinutes > 7U * 24U * 60U ||
            definition.coreFacilitySlots < 4U ||
            definition.coreFacilitySlots > 16U ||
            node == registry.regionNodeIndex_.end() ||
            registry.regionalOperations_.nodes[node->second].kind !=
                RegionNodeKind::Base ||
            (!definition.initiallyUnlocked &&
             (!definition.clearanceMapDefinitionId.has_value() ||
              !definition.outpostDefinitionId.has_value())) ||
            (definition.outpostDefinitionId.has_value() &&
             !registry.regionalOutpostIndex_.contains(
                 *definition.outpostDefinitionId)))
        {
            fail("regional Base site definition is invalid");
        }
        const std::size_t index =
            registry.regionalOperations_.baseSites.size();
        if (!registry.regionalBaseSiteIndex_.emplace(
                definition.id, index).second)
        {
            fail("duplicate regional Base site definition ID");
        }
        registry.regionalOperations_.baseSites.push_back(
            std::move(definition));
    }
    const auto initialSite = std::find_if(
        registry.regionalOperations_.baseSites.begin(),
        registry.regionalOperations_.baseSites.end(),
        [&](const RegionalBaseSiteDefinition &site)
        {
            return site.nodeId ==
                registry.regionalOperations_.initialBaseNodeId;
        });
    if (initialSite == registry.regionalOperations_.baseSites.end() ||
        !initialSite->initiallyUnlocked)
    {
        fail("regional initial Base site is invalid");
    }
    std::set<std::pair<RegionNodeDefinitionId, RegionNodeDefinitionId>>
        routePairs;
    for (const Json &routeValue : requiredArray(regional, "routes"))
    {
        const std::optional<std::string> requiredOutpost =
            optionalString(routeValue, "requires_online_outpost_id");
        RegionRouteDefinition definition{
            RegionRouteDefinitionId{requiredString(routeValue, "id")},
            requiredString(routeValue, "display_name"),
            RegionNodeDefinitionId{requiredString(routeValue, "from")},
            RegionNodeDefinitionId{requiredString(routeValue, "to")},
            requiredPositiveUint(routeValue, "travel_minutes"),
            requiredOutpost.has_value()
                ? std::optional<RegionalOutpostDefinitionId>{
                      RegionalOutpostDefinitionId{*requiredOutpost}}
                : std::nullopt};
        auto pair = std::minmax(definition.from, definition.to);
        if (!hasPrefix(definition.id.value(), "region_route.") ||
            definition.displayName.empty() ||
            definition.from == definition.to ||
            definition.travelMinutes > 7U * 24U * 60U ||
            !registry.regionNodeIndex_.contains(definition.from) ||
            !registry.regionNodeIndex_.contains(definition.to) ||
            (definition.requiredOnlineOutpostId.has_value() &&
             !registry.regionalOutpostIndex_.contains(
                 *definition.requiredOnlineOutpostId)) ||
            !routePairs.emplace(pair.first, pair.second).second)
        {
            fail("regional route definition is invalid");
        }
        const std::size_t index =
            registry.regionalOperations_.routes.size();
        if (!registry.regionRouteIndex_.emplace(
                definition.id, index).second)
        {
            fail("duplicate regional route definition ID");
        }
        registry.regionalOperations_.routes.push_back(
            std::move(definition));
    }
}

void ContentRegistry::Reader::readBaseConstruction()
{
    const Json &baseConstruction = requiredObject(
        root,
        "base_construction");
    registry.maximumBaseConstructionMaterials_ = requiredPositiveUint(
        baseConstruction,
        "maximum_material_units");
    constexpr std::uint32_t maximumConstructionMaterials = 10000U;
    if (registry.maximumBaseConstructionMaterials_ >
        maximumConstructionMaterials)
    {
        fail("Base construction material capacity is invalid");
    }
    const bool hasEmergencyPower =
        supportsEmergencyPowerContent(registry.contentVersion());
    std::size_t requiredMigrationFacilities{};
    for (const Json &facilityValue :
         requiredArray(baseConstruction, "facilities"))
    {
        BaseFacilityDefinition definition{
            BaseFacilityDefinitionId{
                requiredString(facilityValue, "id")},
            requiredString(facilityValue, "display_name"),
            requiredBool(facilityValue, "required_for_migration"),
            requiredBool(facilityValue, "initially_owned"),
            requiredBool(facilityValue, "initially_installed")};
        if (definition.id == kBaseGeneratorFacilityId)
        {
            if (!hasEmergencyPower)
                continue;
            if (definition.requiredForMigration || definition.initiallyOwned)
                fail("Generator facility must start unowned and be optional for migration");
        }
        if (!hasPrefix(definition.id.value(), "base_facility.") ||
            definition.displayName.empty() ||
            (definition.initiallyInstalled && !definition.initiallyOwned))
        {
            fail("Base facility definition is invalid");
        }
        requiredMigrationFacilities += definition.requiredForMigration
            ? 1U : 0U;
        const std::size_t index = registry.baseFacilities_.size();
        if (!registry.baseFacilityIndex_.emplace(
                definition.id, index).second)
        {
            fail("duplicate Base facility definition ID");
        }
        registry.baseFacilities_.push_back(std::move(definition));
    }
    if (registry.baseFacilities_.empty() ||
        requiredMigrationFacilities != 4U ||
        (hasEmergencyPower && !registry.baseFacilityIndex_.contains(kBaseGeneratorFacilityId)))
    {
        fail("Base facility definitions are incomplete");
    }
    for (const RegionalBaseSiteDefinition &site :
         registry.regionalOperations_.baseSites)
    {
        if (site.coreFacilitySlots < requiredMigrationFacilities)
        {
            fail("regional Base site lacks migration facility slots");
        }
    }
    for (const Json &projectValue :
         requiredArray(baseConstruction, "projects"))
    {
        if (!projectValue.is_object())
        {
            fail("Base construction project must be an object");
        }
        const BaseConstructionProjectDefinitionId projectId{
            requiredString(projectValue, "id")};
        if (!hasEmergencyPower && projectId == kBaseGeneratorProjectId)
            continue;
        const std::string targetFacility = requiredString(
            projectValue, "target_facility");
        BaseFacilityUpgradeTarget target{};
        if (targetFacility == "dormitory")
        {
            target = BaseFacilityUpgradeTarget::Dormitory;
        }
        else if (targetFacility == "kitchen_water")
        {
            target = BaseFacilityUpgradeTarget::KitchenWater;
        }
        else if (targetFacility == "workshop")
        {
            target = BaseFacilityUpgradeTarget::Workshop;
        }
        else if (targetFacility == "medical")
        {
            target = BaseFacilityUpgradeTarget::Medical;
        }
        else if (targetFacility == "generator" && hasEmergencyPower)
        {
            target = BaseFacilityUpgradeTarget::Generator;
        }
        else
        {
            fail("Base construction target facility is invalid");
        }
        BaseConstructionProjectDefinition definition{
            projectId,
            requiredString(projectValue, "display_name"),
            target,
            optionalUint(projectValue, "required_level"),
            requiredPositiveUint(projectValue, "target_level"),
            requiredPositiveUint(projectValue, "material_cost"),
            requiredPositiveUint(projectValue, "worker_count"),
            requiredPositiveUint(projectValue, "duration_minutes"),
            optionalUint(projectValue, "bed_capacity_after")};
        if (!hasPrefix(definition.id.value(), "base_construction.") ||
            definition.displayName.empty() ||
            definition.targetLevel != definition.requiredLevel + 1U ||
            definition.materialCost >
                registry.maximumBaseConstructionMaterials_ ||
            definition.workerCount > 1000U ||
            definition.durationMinutes > 30U * 24U * 60U ||
            definition.bedCapacityAfter > 1000U ||
            (definition.target == BaseFacilityUpgradeTarget::Dormitory &&
             definition.bedCapacityAfter == 0U) ||
            (definition.target != BaseFacilityUpgradeTarget::Dormitory &&
             definition.bedCapacityAfter != 0U))
        {
            fail("Base construction project definition is invalid");
        }
        if ((definition.target == BaseFacilityUpgradeTarget::Generator) !=
                (definition.id == kBaseGeneratorProjectId) ||
            (definition.target == BaseFacilityUpgradeTarget::Generator &&
             (definition.requiredLevel != 0U || definition.materialCost != 6U ||
              definition.workerCount != 2U || definition.durationMinutes != 480U)))
        {
            fail("Generator construction project definition is invalid");
        }
        const std::size_t index =
            registry.baseConstructionProjects_.size();
        if (!registry.baseConstructionProjectIndex_
                 .emplace(definition.id, index)
                 .second)
        {
            fail("duplicate Base construction project definition ID");
        }
        registry.baseConstructionProjects_.push_back(
            std::move(definition));
    }
    if (registry.baseConstructionProjects_.empty())
    {
        fail("at least one Base construction project is required");
    }
    if (hasEmergencyPower &&
        !registry.baseConstructionProjectIndex_.contains(kBaseGeneratorProjectId))
    {
        fail("Generator construction project is missing");
    }
}

void ContentRegistry::Reader::readPriorities()
{
    const Json &basePriorities = requiredObject(
        root,
        "base_priorities");
    registry.basePriorityCycleMinutes_ = requiredPositiveUint(
        basePriorities,
        "cycle_minutes");
    constexpr std::uint32_t maximumPriorityCycleMinutes =
        30U * 24U * 60U;
    if (registry.basePriorityCycleMinutes_ >
        maximumPriorityCycleMinutes)
    {
        fail("Base priority cycle is outside its valid range");
    }
    for (const Json &tierValue :
         requiredArray(basePriorities, "population_tiers"))
    {
        if (!tierValue.is_object())
        {
            fail("Base priority population tier must be an object");
        }
        BasePriorityPopulationTier tier{
            optionalUint(tierValue, "minimum_population"),
            requiredPositiveUint(tierValue, "wish_count")};
        if (tier.wishCount > 3U ||
            (!registry.basePriorityPopulationTiers_.empty() &&
             tier.minimumPopulation <= registry
                 .basePriorityPopulationTiers_.back()
                 .minimumPopulation))
        {
            fail("Base priority population tiers are invalid");
        }
        registry.basePriorityPopulationTiers_.push_back(tier);
    }
    if (registry.basePriorityPopulationTiers_.empty() ||
        registry.basePriorityPopulationTiers_.front()
                .minimumPopulation != 0U)
    {
        fail("Base priority population tiers must start at zero");
    }
    for (const Json &priorityValue :
         requiredArray(basePriorities, "requests"))
    {
        if (!priorityValue.is_object())
        {
            fail("Base priority definition must be an object");
        }
        BasePriorityDefinition definition{
            BasePriorityDefinitionId{
                requiredString(priorityValue, "id")},
            requiredString(priorityValue, "display_name"),
            parseBaseSupplyCategory(priorityValue, "category"),
            requiredPositiveUint(priorityValue, "required_contribution"),
            requiredString(priorityValue, "source_hint")};
        if (!hasPrefix(definition.id.value(), "base_priority."))
        {
            fail("Base priority definition ID must use its namespace");
        }
        if (definition.requiredContribution > 100U)
        {
            fail("Base priority contribution requirement is invalid");
        }
        const std::size_t index = registry.basePriorities_.size();
        if (!registry.basePriorityIndex_
                 .emplace(definition.id, index)
                 .second)
        {
            fail("duplicate Base priority definition ID");
        }
        registry.basePriorities_.push_back(std::move(definition));
    }
    if (registry.basePriorities_.empty())
    {
        fail("at least one Base priority definition is required");
    }
    for (const BasePriorityDefinition &priority :
         registry.basePriorities_)
    {
        const bool hasContributor = std::any_of(
            registry.items_.begin(),
            registry.items_.end(),
            [&priority](const ItemDefinition &item)
            {
                if (!item.baseContribution.has_value())
                    return false;
                const BaseResourceBundle &value =
                    *item.baseContribution;
                switch (priority.category)
                {
                case BaseSupplyCategory::Food:
                    return value.food > 0U;
                case BaseSupplyCategory::Medical:
                    return value.hygiene > 0U;
                case BaseSupplyCategory::Recreation:
                    return value.morale > 0U;
                case BaseSupplyCategory::Security:
                    return value.security > 0U;
                }
                return false;
            });
        if (!hasContributor)
        {
            fail("Base priority category has no contributing item");
        }
    }
}

void ContentRegistry::Reader::readManufacturing()
{
    const Json &baseManufacturing = requiredObject(
        root,
        "base_manufacturing");
    for (const Json &recipeValue :
         requiredArray(baseManufacturing, "recipes"))
    {
        if (!recipeValue.is_object())
        {
            fail("Base manufacturing recipe must be an object");
        }
        BaseManufacturingRecipeDefinition definition;
        definition.id = BaseManufacturingRecipeDefinitionId{
            requiredString(recipeValue, "id")};
        definition.displayName = requiredString(
            recipeValue, "display_name");
        definition.workerCount = requiredPositiveUint(
            recipeValue, "worker_count");
        definition.durationMinutes = requiredPositiveUint(
            recipeValue, "duration_minutes");
        if (!hasPrefix(definition.id.value(), "base_manufacturing.") ||
            definition.id == kArmorRepairResearchId ||
            definition.displayName.empty() ||
            definition.workerCount > 1000U ||
            definition.durationMinutes > 30U * 24U * 60U)
        {
            fail("Base manufacturing recipe definition is invalid");
        }

        std::set<ItemDefinitionId> inputIds;
        for (const Json &inputValue :
             requiredArray(recipeValue, "inputs"))
        {
            if (!inputValue.is_object())
            {
                fail("Base manufacturing input must be an object");
            }
            BaseManufacturingInputDefinition input{
                ItemDefinitionId{requiredString(inputValue, "item")},
                requiredPositiveUint(inputValue, "quantity")};
            const ItemDefinition &item = registry.item(
                input.itemDefinitionId);
            const bool quantityAllowed = definition.id == kFreightBreachRecipeId
                ? (input.itemDefinitionId.value() == "item.loot.scrap_parts" && input.quantity == 2U) ||
                  (input.itemDefinitionId.value() == "item.loot.industrial_fasteners" && input.quantity == 1U)
                : input.quantity == 1U && item.maxStackSize == 1U;
            if (!inputIds.insert(input.itemDefinitionId).second ||
                !quantityAllowed ||
                !item.containerCompartments.empty())
            {
                fail("Base manufacturing input contract is invalid");
            }
            definition.inputs.push_back(std::move(input));
        }
        if (definition.inputs.empty())
        {
            fail("Base manufacturing recipe requires an input");
        }

        const Json &output = requiredObject(recipeValue, "output");
        definition.outputItemDefinitionId = ItemDefinitionId{
            requiredString(output, "item")};
        definition.outputQuantity = requiredPositiveUint(
            output, "quantity");
        const ItemDefinition &outputItem = registry.item(
            definition.outputItemDefinitionId);
        if (definition.outputQuantity > outputItem.maxStackSize)
        {
            fail("Base manufacturing output quantity is invalid");
        }

        std::uint64_t inputRecycleValue{};
        for (const BaseManufacturingInputDefinition &input :
             definition.inputs)
        {
            inputRecycleValue +=
                static_cast<std::uint64_t>(
                    registry.item(input.itemDefinitionId)
                        .marketRecyclePrice) *
                input.quantity;
        }
        const std::uint64_t outputRecycleValue =
            static_cast<std::uint64_t>(
                outputItem.marketRecyclePrice) *
            definition.outputQuantity;
        if (outputRecycleValue > inputRecycleValue)
        {
            fail("Base manufacturing recipe creates recycle value");
        }

        const std::size_t index =
            registry.baseManufacturingRecipes_.size();
        if (!registry.baseManufacturingRecipeIndex_
                 .emplace(definition.id, index)
                 .second)
        {
            fail("duplicate Base manufacturing recipe ID");
        }
        registry.baseManufacturingRecipes_.push_back(
            std::move(definition));
    }
    if (registry.baseManufacturingRecipes_.empty())
    {
        fail("at least one Base manufacturing recipe is required");
    }
}
