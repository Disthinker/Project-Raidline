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
BaseResidentProfession parseResidentProfession(
    const Json &parent,
    std::string_view field)
{
    const std::string value = requiredString(parent, field);
    if (value == "general")
        return BaseResidentProfession::General;
    if (value == "medical")
        return BaseResidentProfession::Medical;
    if (value == "engineering")
        return BaseResidentProfession::Engineering;
    if (value == "combat")
        return BaseResidentProfession::Combat;
    fail(std::string{field} + " is not a supported resident profession");
}

RaidDistrictKind parseRaidDistrictKind(
    const Json &parent,
    std::string_view field)
{
    const std::string value = requiredString(parent, field);
    if (value == "industrial")
        return RaidDistrictKind::Industrial;
    if (value == "logistics")
        return RaidDistrictKind::Logistics;
    if (value == "highway")
        return RaidDistrictKind::Highway;
    if (value == "open_ground")
        return RaidDistrictKind::OpenGround;
    if (value == "greenbelt")
        return RaidDistrictKind::Greenbelt;
    if (value == "roadside_service")
        return RaidDistrictKind::RoadsideService;
    fail(std::string{field} + " is not a supported Raid district kind");
}

RaidResourcePointKind parseRaidResourcePointKind(
    const Json &parent,
    std::string_view field)
{
    const std::string value = requiredString(parent, field);
    if (value == "ordinary")
        return RaidResourcePointKind::Ordinary;
    if (value == "high_value")
        return RaidResourcePointKind::HighValue;
    if (value == "landmark_specific")
        return RaidResourcePointKind::LandmarkSpecific;
    fail(std::string{field} + " is not a supported Raid resource point kind");
}

RaidEncounterKind parseRaidEncounterKind(
    const Json &parent,
    std::string_view field)
{
    const std::string value = requiredString(parent, field);
    if (value == "patrol")
        return RaidEncounterKind::Patrol;
    if (value == "guard")
        return RaidEncounterKind::Guard;
    if (value == "ambush")
        return RaidEncounterKind::Ambush;
    fail(std::string{field} + " is not a supported Raid encounter kind");
}

ContentGridSize parseGridSize(
    const Json &parent,
    std::string_view field)
{
    const Json &object = requiredObject(parent, field);
    return ContentGridSize{
        requiredPositiveInt(object, "width"),
        requiredPositiveInt(object, "height")};
}

ContentRect parseRect(
    const Json &parent,
    std::string_view field)
{
    const Json &object = requiredObject(parent, field);
    const Vec2 position = parseVec2(object, "position");
    const Vec2 size = parseVec2(object, "size");
    if (size.x <= 0.0F || size.y <= 0.0F)
    {
        fail(std::string{field} + " size must be positive");
    }
    return ContentRect{position, size};
}

bool pointInside(
    Vec2 point,
    const ContentRect &bounds) noexcept
{
    return point.x >= bounds.position.x &&
           point.y >= bounds.position.y &&
           point.x <= bounds.position.x + bounds.size.x &&
           point.y <= bounds.position.y + bounds.size.y;
}

bool rectInside(
    const ContentRect &inner,
    const ContentRect &outer) noexcept
{
    return inner.position.x >= outer.position.x &&
           inner.position.y >= outer.position.y &&
           inner.position.x + inner.size.x <=
               outer.position.x + outer.size.x &&
           inner.position.y + inner.size.y <=
               outer.position.y + outer.size.y;
}

bool rectsOverlap(
    const ContentRect &first,
    const ContentRect &second) noexcept
{
    return first.position.x < second.position.x + second.size.x &&
           first.position.x + first.size.x > second.position.x &&
           first.position.y < second.position.y + second.size.y &&
           first.position.y + first.size.y > second.position.y;
}
}

void ContentRegistry::Reader::readMaps()
{
    raidSpaceDefinitionIds.insert(outdoorRaidSpaceId());
    for (const Json &mapValue :
         requiredArray(root, "maps"))
    {
        if (!mapValue.is_object())
        {
            fail("map definition must be an object");
        }

        MapDefinition definition;
        definition.id = MapDefinitionId{
            requiredString(mapValue, "id")};
        if (!hasPrefix(definition.id.value(), "map."))
        {
            fail("map definition ID must use the map namespace");
        }

        definition.displayName =
            requiredString(mapValue, "display_name");
        definition.routeProfile =
            requiredString(mapValue, "route_profile");
        if (definition.displayName.empty() ||
            definition.routeProfile.empty())
        {
            fail("map display metadata must not be empty");
        }
        readOutdoorGeneration(mapValue, definition);
        readMapLayout(mapValue, definition);
        readRescues(mapValue, definition);
        readHighRiskArea(mapValue, definition);
        readSpawnPairs(mapValue, definition);
        readInteriors(mapValue, definition);
        validateMapBounds(definition);
        validateSpawnPairs(definition);
        readMapAccess(mapValue, definition);
        const std::size_t index = registry.maps_.size();
        if (!registry.mapIndex_
                 .emplace(definition.id, index)
                 .second)
        {
            fail("duplicate map definition ID");
        }
        registry.maps_.push_back(std::move(definition));
    }
}

void ContentRegistry::Reader::readOutdoorGeneration(const Json &mapValue, MapDefinition &definition)
{
    if (mapValue.contains("procedural_outdoor"))
    {
        const Json &procedural =
            requiredObject(mapValue, "procedural_outdoor");
        auto &value = definition.proceduralOutdoor;
        value.enabled = true;
        value.roadNetworkV1 = procedural.value("road_network_v1", false);
        value.layoutVersion =
            requiredPositiveUint(procedural, "layout_version");
        value.columns = requiredPositiveUint(procedural, "columns");
        value.rows = requiredPositiveUint(procedural, "rows");
        value.districtColumns =
            requiredPositiveUint(procedural, "district_columns");
        value.districtRows =
            requiredPositiveUint(procedural, "district_rows");
        value.chunkSizeCells =
            requiredPositiveUint(procedural, "chunk_size_cells");
        value.minimumBranchRoads = requiredPositiveUint(
            procedural, "minimum_branch_roads");
        value.maximumBranchRoads = requiredPositiveUint(
            procedural, "maximum_branch_roads");
        value.minimumBlockers =
            requiredPositiveUint(procedural, "minimum_blockers");
        value.maximumBlockers =
            requiredPositiveUint(procedural, "maximum_blockers");
        value.minimumDecorativeProps = requiredPositiveUint(
            procedural, "minimum_decorative_props");
        value.maximumDecorativeProps = requiredPositiveUint(
            procedural, "maximum_decorative_props");
        value.minimumRoadObstacles = requiredPositiveUint(
            procedural, "minimum_road_obstacles");
        value.maximumRoadObstacles = requiredPositiveUint(
            procedural, "maximum_road_obstacles");
        value.minimumPuddlePatches = requiredPositiveUint(
            procedural, "minimum_puddle_patches");
        value.maximumPuddlePatches = requiredPositiveUint(
            procedural, "maximum_puddle_patches");
        value.minimumInitialEnemies = optionalUint(
            procedural, "minimum_initial_enemies");
        value.maximumInitialEnemies = optionalUint(
            procedural, "maximum_initial_enemies");
        value.minimumEnemySpawnDistance = requiredFiniteFloat(
            procedural, "minimum_enemy_spawn_distance", true);
        value.maximumAttempts =
            requiredPositiveUint(procedural, "maximum_attempts");
        value.anchorClearanceCells =
            optionalUint(procedural, "anchor_clearance_cells");
        std::set<std::string> districtIds;
        std::uint32_t districtInstances{};
        for (const Json &district :
             requiredArray(procedural, "district_archetypes"))
        {
            RaidDistrictArchetypeDefinition archetype;
            archetype.id = requiredString(district, "id");
            archetype.displayName =
                requiredString(district, "display_name");
            archetype.kind = parseRaidDistrictKind(district, "kind");
            archetype.instanceCount =
                requiredPositiveUint(district, "instance_count");
            if (!districtIds.insert(archetype.id).second ||
                archetype.instanceCount > 4U)
            {
                fail("procedural district archetype is invalid");
            }
            districtInstances += archetype.instanceCount;
            value.districtArchetypes.push_back(std::move(archetype));
        }
        std::set<std::string> landmarkIds;
        if (procedural.contains("anchor_district_kinds"))
        {
            const auto &constraints = requiredObject(procedural, "anchor_district_kinds");
            const std::set<std::string> allowedRoles{
                "player_spawn", "normal_extraction", "emergency_extraction",
                "conditional_extraction", "high_risk_control", "advanced_resource", "rescue"};
            for (const auto &[role, kinds] : constraints.items())
            {
                if (!allowedRoles.contains(role) || !kinds.is_array() || kinds.empty())
                    fail("invalid thematic anchor district constraint");
                auto &allowed = value.anchorDistrictKinds[role];
                for (const auto &kind : kinds)
                {
                    const auto parsed = parseRaidDistrictKind(Json{{"kind", kind}}, "kind");
                    if (std::find(allowed.begin(), allowed.end(), parsed) != allowed.end() ||
                        std::none_of(value.districtArchetypes.begin(), value.districtArchetypes.end(),
                            [&](const auto &district) { return district.kind == parsed; }))
                        fail("thematic anchor refers to a missing or duplicate district kind");
                    allowed.push_back(parsed);
                }
            }
        }
        for (const Json &landmark :
             requiredArray(procedural, "landmark_templates"))
        {
            RaidLandmarkTemplateDefinition landmarkDefinition;
            landmarkDefinition.id = requiredString(landmark, "id");
            landmarkDefinition.displayName =
                requiredString(landmark, "display_name");
            landmarkDefinition.districtKind =
                parseRaidDistrictKind(landmark, "district_kind");
            landmarkDefinition.footprintCells =
                parseVec2(landmark, "footprint_cells");
            if (!landmarkIds.insert(landmarkDefinition.id).second ||
                landmarkDefinition.footprintCells.x < 4.0F ||
                landmarkDefinition.footprintCells.y < 4.0F ||
                landmarkDefinition.footprintCells.x > 24.0F ||
                landmarkDefinition.footprintCells.y > 24.0F)
            {
                fail("procedural landmark template is invalid");
            }
            if (landmark.contains("structures"))
            {
                const auto &structures = requiredArray(landmark, "structures");
                if (structures.empty() || structures.size() > 16U)
                    fail("landmark structures must contain 1 to 16 footprints");
                for (const Json &structure : structures)
                {
                    const ContentRect rect = parseRect(structure, "bounds");
                    // Keep an exterior margin and a southern approach to
                    // the existing road sockets. Bounds are normalized.
                    if (rect.position.x < 0.04F || rect.position.y < 0.04F ||
                        rect.position.x + rect.size.x > 0.96F ||
                        rect.position.y + rect.size.y > 0.90F)
                        fail("landmark structure is outside the reserved interior");
                    for (const auto &other : landmarkDefinition.structures)
                        if (rect.position.x < other.position.x + other.size.x &&
                            rect.position.x + rect.size.x > other.position.x &&
                            rect.position.y < other.position.y + other.size.y &&
                            rect.position.y + rect.size.y > other.position.y)
                            fail("landmark structures overlap");
                    landmarkDefinition.structures.push_back(rect);
                }
            }
            value.landmarkTemplates.push_back(
                std::move(landmarkDefinition));
        }
        std::set<std::string> resourcePointIds;
        if (procedural.contains("resource_point_archetypes"))
        {
            for (const Json &resourcePoint : requiredArray(
                     procedural, "resource_point_archetypes"))
            {
                RaidResourcePointArchetypeDefinition archetype;
                archetype.id = requiredString(resourcePoint, "id");
                archetype.displayName =
                    requiredString(resourcePoint, "display_name");
                archetype.kind = parseRaidResourcePointKind(
                    resourcePoint, "kind");
                archetype.lootTableId = LootTableDefinitionId{
                    requiredString(resourcePoint, "loot_table")};
                archetype.minimumInstances = requiredPositiveUint(
                    resourcePoint, "minimum_instances");
                archetype.maximumInstances = requiredPositiveUint(
                    resourcePoint, "maximum_instances");
                archetype.capacity = requiredPositiveUint(
                    resourcePoint, "capacity");
                archetype.riskTier = requiredPositiveUint(
                    resourcePoint, "risk_tier");
                archetype.footprintCells = parseVec2(
                    resourcePoint, "footprint_cells");
                if (resourcePoint.contains("allowed_district_kinds"))
                {
                    for (const Json &kind : requiredArray(
                             resourcePoint,
                             "allowed_district_kinds"))
                    {
                        const RaidDistrictKind parsed =
                            parseRaidDistrictKind(
                                Json{{"kind", kind}}, "kind");
                        if (std::find(
                                archetype.allowedDistrictKinds.begin(),
                                archetype.allowedDistrictKinds.end(),
                                parsed) !=
                            archetype.allowedDistrictKinds.end())
                        {
                            fail("resource point district kind is duplicated");
                        }
                        archetype.allowedDistrictKinds.push_back(parsed);
                    }
                }
                archetype.landmarkDefinitionId = optionalString(
                    resourcePoint, "landmark_definition_id")
                    .value_or("");
                const bool landmarkSpecific = archetype.kind ==
                    RaidResourcePointKind::LandmarkSpecific;
                const bool knownLandmark =
                    archetype.landmarkDefinitionId.empty() ||
                    landmarkIds.contains(archetype.landmarkDefinitionId);
                if (!resourcePointIds.insert(archetype.id).second ||
                    archetype.displayName.empty() ||
                    !registry.lootTableIndex_.contains(
                        archetype.lootTableId) ||
                    archetype.minimumInstances >
                        archetype.maximumInstances ||
                    archetype.maximumInstances > 12U ||
                    archetype.capacity > 4U ||
                    archetype.riskTier > 3U ||
                    archetype.footprintCells.x < 2.0F ||
                    archetype.footprintCells.y < 2.0F ||
                    archetype.footprintCells.x > 8.0F ||
                    archetype.footprintCells.y > 8.0F ||
                    !knownLandmark ||
                    (landmarkSpecific !=
                     !archetype.landmarkDefinitionId.empty()) ||
                    (landmarkSpecific &&
                     !archetype.allowedDistrictKinds.empty()) ||
                    (!landmarkSpecific &&
                     archetype.allowedDistrictKinds.empty()))
                {
                    fail("procedural resource point archetype is invalid");
                }
                value.resourcePointArchetypes.push_back(
                    std::move(archetype));
            }
        }
        std::set<std::string> encounterIds;
        if (procedural.contains("encounter_archetypes"))
        {
            for (const Json &encounter : requiredArray(
                     procedural, "encounter_archetypes"))
            {
                RaidEncounterArchetypeDefinition archetype;
                archetype.id = requiredString(encounter, "id");
                archetype.kind = parseRaidEncounterKind(
                    encounter, "kind");
                archetype.minimumGroups = requiredPositiveUint(
                    encounter, "minimum_groups");
                archetype.maximumGroups = requiredPositiveUint(
                    encounter, "maximum_groups");
                archetype.minimumMembers = requiredPositiveUint(
                    encounter, "minimum_members");
                archetype.maximumMembers = requiredPositiveUint(
                    encounter, "maximum_members");
                archetype.activationDistance = requiredFiniteFloat(
                    encounter, "activation_distance", true);
                archetype.patrolRadius = requiredFiniteFloat(
                    encounter, "patrol_radius", true);
                for (const Json &kind : requiredArray(
                         encounter, "allowed_district_kinds"))
                {
                    const RaidDistrictKind parsed =
                        parseRaidDistrictKind(
                            Json{{"kind", kind}}, "kind");
                    if (std::find(
                            archetype.allowedDistrictKinds.begin(),
                            archetype.allowedDistrictKinds.end(),
                            parsed) !=
                        archetype.allowedDistrictKinds.end())
                    {
                        fail("encounter district kind is duplicated");
                    }
                    archetype.allowedDistrictKinds.push_back(parsed);
                }
                if (!encounterIds.insert(archetype.id).second ||
                    archetype.allowedDistrictKinds.empty() ||
                    archetype.minimumGroups > archetype.maximumGroups ||
                    archetype.maximumGroups > 8U ||
                    archetype.minimumMembers > archetype.maximumMembers ||
                    archetype.minimumMembers < 2U ||
                    archetype.maximumMembers > 8U ||
                    !std::isfinite(archetype.activationDistance) ||
                    archetype.activationDistance < 100.0F ||
                    archetype.activationDistance > 800.0F ||
                    !std::isfinite(archetype.patrolRadius) ||
                    archetype.patrolRadius < 80.0F ||
                    archetype.patrolRadius > 800.0F)
                {
                    fail("procedural encounter archetype is invalid");
                }
                if (const auto id = optionalString(encounter, "armored_member_definition"))
                {
                    const auto found = registry.enemyCombatDefinitions_.find(EnemyCombatDefinitionId{*id});
                    if (found == registry.enemyCombatDefinitions_.end() || !found->second.torsoArmor ||
                        archetype.kind != RaidEncounterKind::Guard ||
                        found->second.maximumHealth != registry.enemyCombatDefinitions_.at(ordinaryInfectedDefinitionId()).maximumHealth)
                        fail("invalid armored guard definition");
                    archetype.armoredMemberDefinition = found->first;
                }
                if (const auto id = optionalString(encounter, "runner_member_definition"))
                {
                    const auto found = registry.enemyCombatDefinitions_.find(EnemyCombatDefinitionId{*id});
                    if (definition.id != MapDefinitionId{"map.raid.frontier_exchange"} ||
                        archetype.id != "encounter.frontier.route_ambush" ||
                        archetype.kind != RaidEncounterKind::Ambush || archetype.armoredMemberDefinition ||
                        archetype.minimumGroups != 2U || archetype.maximumGroups != 3U ||
                        archetype.minimumMembers != 3U || archetype.maximumMembers != 5U ||
                        found == registry.enemyCombatDefinitions_.end() ||
                        found->first != EnemyCombatDefinitionId{"enemy.infected.runner"} ||
                        found->second.maximumHealth != 8 || found->second.torsoArmor ||
                        found->second.movement != std::optional{runnerEnemyVariantSnapshot().movement})
                        fail("invalid runner ambush member definition");
                    archetype.runnerMemberDefinition = found->first;
                }
                value.encounterArchetypes.push_back(
                    std::move(archetype));
            }
        }
        if (runnerCompatibleContent(registry.contentVersion_) &&
            definition.id == MapDefinitionId{"map.raid.frontier_exchange"} &&
            std::none_of(value.encounterArchetypes.begin(), value.encounterArchetypes.end(),
                [](const auto &group) { return group.runnerMemberDefinition.has_value(); }))
            fail("Frontier runner encounter is required by content 73");
        if (!value.encounterArchetypes.empty())
        {
            std::uint64_t requiredPopulation{}, maximumCapacity{};
            for (const auto &archetype : value.encounterArchetypes)
            {
                requiredPopulation += static_cast<std::uint64_t>(archetype.maximumGroups) * archetype.minimumMembers;
                maximumCapacity += static_cast<std::uint64_t>(archetype.maximumGroups) * archetype.maximumMembers;
            }
            if (requiredPopulation > value.minimumInitialEnemies ||
                maximumCapacity < value.maximumInitialEnemies)
                fail("encounter groups cannot support every configured enemy population");
        }
        if (isHospitalHybridLayoutVersion(value.layoutVersion))
        {
            // The authored street fronts and landmark footprints use this hospital grid.
            const std::set<std::string> requiredDistricts{
                "district.hospital.campus", "district.hospital.parking", "district.hospital.access",
                "district.hospital.shops", "district.hospital.residential", "district.hospital.park",
                "district.hospital.service_yard", "district.hospital.waste_ground"};
            const std::set<std::string> requiredLandmarks{
                "landmark.hospital.main_building", "landmark.hospital.service_clinic",
                "landmark.hospital.transport_depot"};
            if (definition.id != kHospitalFloorplanMapId || value.columns != 160U || value.rows != 90U ||
                value.districtColumns != 40U || value.districtRows != 18U ||
                districtIds != requiredDistricts || districtInstances != requiredDistricts.size() ||
                landmarkIds != requiredLandmarks)
                fail("hybrid hospital grid, districts or landmarks do not match the authored plan");
        }
        const std::uint64_t cells =
            static_cast<std::uint64_t>(value.columns) * value.rows;
        if ((value.layoutVersion != 3U &&
             value.layoutVersion != 4U &&
             !isHospitalHybridLayoutVersion(value.layoutVersion)) ||
            value.columns < 8U || value.columns > 512U ||
            value.rows < 6U || value.rows > 288U ||
            value.districtColumns < 4U ||
            value.districtRows < 3U ||
            value.columns % value.districtColumns != 0U ||
            value.rows % value.districtRows != 0U ||
            value.chunkSizeCells < 4U ||
            value.chunkSizeCells > 32U ||
            value.columns % value.chunkSizeCells != 0U ||
            value.minimumBranchRoads > value.maximumBranchRoads ||
            value.maximumBranchRoads > 16U ||
            value.minimumBlockers > value.maximumBlockers ||
            value.maximumBlockers > cells / 2U ||
            value.minimumDecorativeProps >
                value.maximumDecorativeProps ||
            value.maximumDecorativeProps > cells ||
            value.minimumRoadObstacles >
                value.maximumRoadObstacles ||
            value.maximumRoadObstacles > cells / 4U ||
            value.minimumPuddlePatches >
                value.maximumPuddlePatches ||
            value.maximumPuddlePatches > cells / 4U ||
            value.minimumInitialEnemies >
                value.maximumInitialEnemies ||
            value.maximumInitialEnemies > 128U ||
            ((value.minimumInitialEnemies == 0U) !=
             (value.maximumInitialEnemies == 0U)) ||
            value.maximumAttempts > 32U ||
            value.anchorClearanceCells > 4U ||
            (!isHospitalHybridLayoutVersion(value.layoutVersion) &&
             (districtInstances != 8U || value.landmarkTemplates.size() != 3U)) ||
            (value.layoutVersion >= 4U &&
             (value.resourcePointArchetypes.empty() ||
              value.minimumInitialEnemies == 0U ||
              value.minimumEnemySpawnDistance < 800.0F ||
              value.minimumEnemySpawnDistance > 4000.0F)) ||
            (value.layoutVersion >= 4U &&
             value.encounterArchetypes.empty()) ||
            (value.layoutVersion < 4U &&
             (!value.resourcePointArchetypes.empty() ||
              !value.encounterArchetypes.empty())))
        {
            fail("procedural outdoor map settings are invalid");
        }
    }
}

void ContentRegistry::Reader::readMapLayout(const Json &mapValue, MapDefinition &definition)
{
    const Json &operationBriefing =
        requiredObject(mapValue, "operation_briefing");
    definition.operationBriefing.difficulty =
        requiredString(operationBriefing, "difficulty");
    definition.operationBriefing.warning =
        requiredString(operationBriefing, "warning");
    definition.operationBriefing.prices = {
        requiredPositiveUint(operationBriefing, "transport_price"),
        requiredPositiveUint(operationBriefing, "resource_price"),
        requiredPositiveUint(operationBriefing, "enemy_price")};
    if (definition.operationBriefing.difficulty.empty() ||
        definition.operationBriefing.warning.empty())
    {
        fail("map operation briefing metadata must not be empty");
    }

    const Json &travel = requiredObject(mapValue, "travel");
    definition.travel = RaidTravelDefinition{
        requiredPositiveUint(travel, "outbound_minutes"),
        requiredPositiveUint(travel, "return_minutes"),
        requiredPositiveUint(travel, "failure_regroup_minutes")};
    constexpr std::uint32_t maximumTravelMinutes =
        7U * 24U * 60U;
    if (definition.travel.outboundMinutes > maximumTravelMinutes ||
        definition.travel.returnMinutes > maximumTravelMinutes ||
        definition.travel.failureRegroupMinutes >
            maximumTravelMinutes ||
        definition.travel.failureRegroupMinutes <
            definition.travel.returnMinutes)
    {
        fail("map travel definition is invalid");
    }

    const Json &recovery = requiredObject(mapValue, "recovery");
    definition.recovery = RaidRecoveryDefinition{
        requiredPositiveUint(recovery, "service_fee"),
        requiredPositiveUint(recovery, "duration_minutes")};
    if (definition.recovery.serviceFee > 1000000U ||
        definition.recovery.durationMinutes >
            30U * 24U * 60U)
    {
        fail("map recovery definition is invalid");
    }

    definition.backgroundTexturePath =
        requiredString(mapValue, "background_texture");
    const Json &backgroundTint =
        requiredObject(mapValue, "background_tint");
    if (!backgroundTint.contains("red") ||
        !backgroundTint.contains("green") ||
        !backgroundTint.contains("blue"))
    {
        fail("map background tint requires red, green, and blue");
    }
    const std::uint32_t red = optionalUint(backgroundTint, "red");
    const std::uint32_t green = optionalUint(backgroundTint, "green");
    const std::uint32_t blue = optionalUint(backgroundTint, "blue");
    if (red > 255U || green > 255U || blue > 255U)
    {
        fail("map background tint channel exceeds 255");
    }
    definition.backgroundTint = ContentColor{
        static_cast<std::uint8_t>(red),
        static_cast<std::uint8_t>(green),
        static_cast<std::uint8_t>(blue)};
    requirePublishedResource(
        resources,
        definition.backgroundTexturePath,
        definition.id.value());
    definition.worldSize = parseVec2(mapValue, "world_size");
    if (definition.worldSize.x <= 0.0F ||
        definition.worldSize.y <= 0.0F)
    {
        fail("map world size must be positive");
    }

    definition.walkableBounds =
        parseRect(mapValue, "walkable_bounds");
    definition.playerSpawn =
        parseVec2(mapValue, "player_spawn");
    definition.defaultInventorySize =
        parseGridSize(mapValue, "default_inventory");

    if (mapValue.contains("ballistic_blockers"))
    {
        std::set<std::string> blockerIds;
        for (const Json &blockerValue :
             requiredArray(mapValue, "ballistic_blockers"))
        {
            BallisticBlockerDefinition blocker{
                requiredString(blockerValue, "id"),
                parseRect(blockerValue, "bounds")};
            if (blocker.id.empty() ||
                !blockerIds.insert(blocker.id).second)
            {
                fail("map ballistic blocker IDs must be unique");
            }
            definition.ballisticBlockers.push_back(
                std::move(blocker));
        }
    }

    for (const Json &groundValue :
         requiredArray(mapValue, "ground_items"))
    {
        const ItemDefinitionId itemId{
            requiredString(groundValue, "item")};
        const auto itemIndex = registry.itemIndex_.find(itemId);
        if (itemIndex == registry.itemIndex_.end())
        {
            fail("map ground item references an unknown item");
        }

        GroundItemDefinition groundItem{
            itemId,
            parseVec2(groundValue, "position"),
            requiredPositiveUint(groundValue, "quantity")};
        if (groundItem.quantity >
            registry.items_[itemIndex->second].maxStackSize)
        {
            fail("map ground item exceeds its stack limit");
        }
        definition.groundItems.push_back(
            std::move(groundItem));
    }

    const Json &cabinet =
        requiredObject(mapValue, "storage_cabinet");
    definition.storageCabinet = StorageCabinetDefinition{
        parseRect(cabinet, "bounds"),
        requiredFiniteFloat(
            cabinet,
            "interaction_range",
            true),
        parseGridSize(cabinet, "inventory")};
    definition.extractionPoint =
        parseRect(mapValue, "extraction_point");

    const Json &raidRules =
        requiredObject(mapValue, "raid_rules");
    definition.raidRules = RaidRuleDefinition{
        requiredFiniteFloat(
            raidRules,
            "duration_seconds",
            true),
        requiredFiniteFloat(
            raidRules,
            "extraction_duration_seconds",
            true)};
}

void ContentRegistry::Reader::readRescues(const Json &mapValue, MapDefinition &definition)
{
    const auto parseRescue = [&](std::string_view key)
    {
        const Json &rescue = requiredObject(mapValue, key);
        const std::string subjectKind =
            requiredString(rescue, "subject_kind");
        if (subjectKind != "ordinary_residents")
        {
            fail("map rescue subject kind is not supported");
        }
        RaidRescueDefinition rescueDefinition{
            RescueDefinitionId{requiredString(rescue, "id")},
            RaidRescueSubjectKind::OrdinaryResidents,
            parseRect(rescue, "transfer_point"),
            requiredFiniteFloat(
                rescue, "interaction_duration_seconds", true),
            requiredPositiveUint(rescue, "ordinary_resident_count"),
            optionalUint(rescue, "injured_resident_count"),
            parseResidentProfession(rescue, "profession")};
        if (!hasPrefix(rescueDefinition.id.value(), "rescue.") ||
            !rescueDefinitionIds.insert(rescueDefinition.id).second ||
            rescueDefinition.interactionDurationSeconds > 30.0F ||
            rescueDefinition.ordinaryResidentCount > 16U ||
            rescueDefinition.injuredResidentCount >
                rescueDefinition.ordinaryResidentCount)
        {
            fail("map rescue definition is invalid or duplicated");
        }
        return rescueDefinition;
    };
    if (mapValue.contains("rescue") &&
        (definition.id != kHospitalFloorplanMapId ||
         supportsHospitalMedicalReserveContent(registry.contentVersion())))
    {
        definition.rescue = parseRescue("rescue");
    }
    if (mapValue.contains("night_rendezvous") &&
        supportsRaidNightRendezvousContent(registry.contentVersion()))
    {
        RaidRescueDefinition rendezvous = parseRescue("night_rendezvous");
        constexpr float diameter = kRaidNightRendezvousCoverRadius * 2.0F;
        if (definition.id != kRaidNightRendezvousMapId ||
            rendezvous.id != kRaidNightRendezvousRescueId ||
            rendezvous.transferPoint.size.x != diameter ||
            rendezvous.transferPoint.size.y != diameter ||
            rendezvous.interactionDurationSeconds != kRaidNightRendezvousDurationSeconds ||
            rendezvous.ordinaryResidentCount != 1U ||
            rendezvous.injuredResidentCount != 0U ||
            rendezvous.profession != BaseResidentProfession::Engineering)
        {
            fail("night rendezvous definition is invalid");
        }
        definition.nightRendezvous = std::move(rendezvous);
    }
}

void ContentRegistry::Reader::readHighRiskArea(const Json &mapValue, MapDefinition &definition)
{
    if (mapValue.contains("high_risk"))
    {
        const Json &highRisk =
            requiredObject(mapValue, "high_risk");
        definition.highRisk.enabled = true;
        definition.highRisk.regularPhaseDurationSeconds =
            requiredFiniteFloat(
                highRisk,
                "regular_phase_duration_seconds",
                true);
        definition.highRisk.emergencyExtractionPoint =
            parseRect(highRisk, "emergency_extraction_point");
        definition.highRisk.emergencyExtractionDurationSeconds =
            requiredFiniteFloat(
                highRisk,
                "emergency_extraction_duration_seconds",
                true);
        definition.highRisk.conditionalExtractionPoint =
            parseRect(highRisk, "conditional_extraction_point");
        definition.highRisk.conditionalExtractionDurationSeconds =
            requiredFiniteFloat(
                highRisk,
                "conditional_extraction_duration_seconds",
                true);
        definition.highRisk
            .conditionalExtractionMaximumWeightGrams =
            requiredPositiveUint(
                highRisk,
                "conditional_extraction_maximum_weight_grams");
        definition.highRisk.initialWaveDelaySeconds =
            requiredFiniteFloat(
                highRisk,
                "initial_wave_delay_seconds",
                true);
        definition.highRisk.waveIntervalSeconds =
            requiredFiniteFloat(
                highRisk,
                "wave_interval_seconds",
                true);
        definition.highRisk.waveSize =
            requiredPositiveUint(highRisk, "wave_size");
        definition.highRisk.activeEnemyCap =
            requiredPositiveUint(highRisk, "active_enemy_cap");
        for (const Json &spawnValue :
             requiredArray(highRisk, "pressure_spawns"))
        {
            const Vec2 size = parseVec2(spawnValue, "size");
            if (size.x <= 0.0F || size.y <= 0.0F)
            {
                fail("high-risk pressure spawn size must be positive");
            }
            definition.highRisk.pressureSpawns.push_back(
                EnemySpawnDefinition{
                    parseVec2(spawnValue, "position"),
                    size,
                    enemyMaximumHealth(spawnValue)});
        }
        definition.highRisk.activationControlPoint =
            parseRect(highRisk, "activation_control_point");
        definition.highRisk.activationDurationSeconds =
            requiredFiniteFloat(
                highRisk, "activation_duration_seconds", true);
        definition.highRisk.advancedResourceArea =
            parseRect(highRisk, "advanced_resource_area");
        definition.highRisk.advancedLootTableId = LootTableDefinitionId{
            requiredString(highRisk, "advanced_loot_table")};
        if (!registry.lootTableIndex_.contains(
                definition.highRisk.advancedLootTableId))
        {
            fail("high-risk configuration references an unknown Loot "
                 "table");
        }
        for (const Json &slotValue :
             requiredArray(highRisk, "advanced_loot_slots"))
        {
            definition.highRisk.advancedLootSlots.push_back(
                RaidLootSlotDefinition{
                    requiredString(slotValue, "id"),
                    "high_risk",
                    parseVec2(slotValue, "position")});
        }
        if (highRisk.contains("crises"))
        {
            std::set<std::string> crisisIds;
            for (const Json &crisisValue :
                 requiredArray(highRisk, "crises"))
            {
                HighRiskCrisisDefinition crisis;
                crisis.id = requiredString(crisisValue, "id");
                crisis.displayName =
                    requiredString(crisisValue, "display_name");
                crisis.warning =
                    requiredString(crisisValue, "warning");
                std::set<RaidDistrictKind> districtKinds;
                for (const Json &kindValue : requiredArray(
                         crisisValue, "allowed_district_kinds"))
                {
                    if (!kindValue.is_string())
                        fail("high-risk crisis district kind must be a string");
                    const Json kindObject{{"kind", kindValue}};
                    const RaidDistrictKind kind =
                        parseRaidDistrictKind(kindObject, "kind");
                    if (!districtKinds.insert(kind).second)
                        fail("high-risk crisis district kind is duplicated");
                    crisis.allowedDistrictKinds.push_back(kind);
                }
                crisis.initialWaveDelaySeconds = requiredFiniteFloat(
                    crisisValue, "initial_wave_delay_seconds", true);
                crisis.waveIntervalSeconds = requiredFiniteFloat(
                    crisisValue, "wave_interval_seconds", true);
                crisis.waveSize =
                    requiredPositiveUint(crisisValue, "wave_size");
                crisis.activeEnemyCap = requiredPositiveUint(
                    crisisValue, "active_enemy_cap");
                crisis.pressureSpawnCount = requiredPositiveUint(
                    crisisValue, "pressure_spawn_count");
                crisis.advancedLootTableId = LootTableDefinitionId{
                    requiredString(crisisValue, "advanced_loot_table")};
                if (!crisisIds.insert(crisis.id).second ||
                    !hasPrefix(crisis.id, "crisis.") ||
                    crisis.displayName.empty() || crisis.warning.empty() ||
                    crisis.allowedDistrictKinds.empty() ||
                    crisis.waveSize > crisis.activeEnemyCap ||
                    crisis.pressureSpawnCount >
                        definition.highRisk.pressureSpawns.size() ||
                    !registry.lootTableIndex_.contains(
                        crisis.advancedLootTableId))
                {
                    fail("high-risk crisis definition is invalid");
                }
                definition.highRisk.crises.push_back(
                    std::move(crisis));
            }
        }
    }
}

void ContentRegistry::Reader::readSpawnPairs(const Json &mapValue, MapDefinition &definition)
{
    definition.storageLootTableId = LootTableDefinitionId{
        requiredString(mapValue, "storage_loot_table")};
    definition.enemyDeploymentId =
        EnemyDeploymentDefinitionId{
            requiredString(mapValue, "enemy_deployment")};
    if (!registry.lootTableIndex_.contains(
            definition.storageLootTableId) ||
        !registry.enemyDeploymentIndex_.contains(
            definition.enemyDeploymentId))
    {
        fail("map references an unknown loot table or deployment");
    }

    if (mapValue.contains("spawn_extraction_pairs"))
    {
        for (const Json &pairValue :
             requiredArray(mapValue, "spawn_extraction_pairs"))
        {
            SpawnExtractionPairDefinition pair;
            pair.id = requiredString(pairValue, "id");
            pair.playerSpawn = parseVec2(pairValue, "player_spawn");
            pair.extractionPoint =
                parseRect(pairValue, "extraction_point");
            definition.spawnExtractionPairs.push_back(
                std::move(pair));
        }
        for (const Json &deploymentValue :
             requiredArray(mapValue, "raid_enemy_deployments"))
        {
            EnemyDeploymentDefinitionId id{
                deploymentValue.get<std::string>()};
            if (!registry.enemyDeploymentIndex_.contains(id))
            {
                fail("Alpha map references an unknown deployment");
            }
            definition.raidEnemyDeploymentIds.push_back(
                std::move(id));
        }
        for (const Json &slotValue :
             requiredArray(mapValue, "raid_loot_slots"))
        {
            definition.raidLootSlots.push_back(
                RaidLootSlotDefinition{
                    requiredString(slotValue, "id"),
                    requiredString(slotValue, "route"),
                    parseVec2(slotValue, "position")});
        }
        definition.raidLootTableId = LootTableDefinitionId{
            requiredString(mapValue, "raid_loot_table")};
        if (!registry.lootTableIndex_.contains(
                definition.raidLootTableId))
        {
            fail("Alpha map references an unknown Raid Loot table");
        }
    }
}

void ContentRegistry::Reader::readInteriors(const Json &mapValue, MapDefinition &definition)
{
    if (mapValue.contains("interiors"))
    {
        for (const Json &interiorValue :
             requiredArray(mapValue, "interiors"))
        {
            RaidInteriorDefinition interior;
            interior.id = RaidSpaceDefinitionId{
                requiredString(interiorValue, "id")};
            if (!hasPrefix(interior.id.value(), "raid_space.") ||
                !raidSpaceDefinitionIds.insert(interior.id).second)
            {
                fail("Raid interior space ID is invalid or duplicate");
            }
            interior.displayName =
                requiredString(interiorValue, "display_name");
            if (interiorValue.contains("landmark_definition_id"))
            {
                interior.landmarkDefinitionId = requiredString(interiorValue, "landmark_definition_id");
                const auto &landmarks = definition.proceduralOutdoor.landmarkTemplates;
                if (std::none_of(landmarks.begin(), landmarks.end(), [&](const auto &landmark)
                    { return landmark.id == interior.landmarkDefinitionId; }))
                    fail("Raid interior refers to an unknown exterior landmark");
            }
            interior.intelligencePrice = requiredPositiveUint(
                interiorValue, "intelligence_price");
            interior.worldSize =
                parseVec2(interiorValue, "world_size");
            if (interiorValue.contains("room_labels"))
            {
                const auto &labels = requiredArray(interiorValue, "room_labels");
                if (labels.size() > 16U) fail("too many Raid room labels");
                std::set<std::string> ids;
                for (const auto &value : labels)
                {
                    RaidRoomLabelDefinition label{
                        requiredString(value, "id"),
                        requiredString(value, "display_name"),
                        parseRect(value, "bounds")};
                    const auto &b = label.bounds;
                    if (label.id.empty() || label.displayName.empty() ||
                        !ids.insert(label.id).second || b.position.x < 0 || b.position.y < 0 ||
                        b.position.x + b.size.x > interior.worldSize.x ||
                        b.position.y + b.size.y > interior.worldSize.y)
                        fail("invalid Raid room label");
                    interior.roomLabels.push_back(std::move(label));
                }
            }
            std::set<std::string> exteriorPlacementIds;
            for (const Json &placementValue :
                 requiredArray(
                     interiorValue, "exterior_placements"))
            {
                RaidExteriorPlacementDefinition placement{
                    requiredString(placementValue, "id"),
                    parseRect(placementValue, "entrance"),
                    parseVec2(placementValue, "return_point")};
                if (placement.id.empty() ||
                    !exteriorPlacementIds.insert(placement.id).second)
                {
                    fail("Raid exterior placement IDs must be unique");
                }
                interior.exteriorPlacements.push_back(
                    std::move(placement));
            }
            if (interior.exteriorPlacements.size() < 2U ||
                interior.exteriorPlacements.size() > 8U)
            {
                fail("Raid interior exterior placement count is invalid");
            }
            interior.exteriorEntrance =
                interior.exteriorPlacements.front().entrance;
            interior.exteriorReturn =
                interior.exteriorPlacements.front().returnPoint;
            interior.interiorSpawn =
                parseVec2(interiorValue, "interior_spawn");
            interior.interiorExit =
                parseRect(interiorValue, "interior_exit");
            std::set<std::string> blockerIds;
            for (const Json &blockerValue :
                 requiredArray(interiorValue, "ballistic_blockers"))
            {
                BallisticBlockerDefinition blocker{
                    requiredString(blockerValue, "id"),
                    parseRect(blockerValue, "bounds")};
                if (!blockerIds.insert(blocker.id).second)
                {
                    fail("Raid interior blocker IDs must be unique");
                }
                interior.ballisticBlockers.push_back(
                    std::move(blocker));
            }
            for (const Json &enemyValue :
                 requiredArray(interiorValue, "enemies"))
            {
                const Vec2 size = parseVec2(enemyValue, "size");
                interior.enemies.push_back(
                    EnemySpawnDefinition{
                        parseVec2(enemyValue, "position"),
                        size,
                        enemyMaximumHealth(enemyValue)});
            }
            interior.lootTableId = LootTableDefinitionId{
                requiredString(interiorValue, "loot_table")};
            if (!registry.lootTableIndex_.contains(
                    interior.lootTableId))
            {
                fail("Raid interior references an unknown Loot table");
            }
            std::set<std::string> slotIds;
            for (const Json &slotValue :
                 requiredArray(interiorValue, "loot_slots"))
            {
                RaidLootSlotDefinition slot{
                    requiredString(slotValue, "id"),
                    "interior",
                    parseVec2(slotValue, "position")};
                if (!slotIds.insert(slot.id).second)
                {
                    fail("Raid interior Loot slot IDs must be unique");
                }
                interior.lootSlots.push_back(std::move(slot));
            }
            if (interior.worldSize.x <= 0.0F ||
                interior.worldSize.y <= 0.0F ||
                interior.enemies.empty() ||
                interior.enemies.size() > 6U ||
                interior.lootSlots.empty() ||
                interior.lootSlots.size() > 6U)
            {
                fail("Raid interior content counts are invalid");
            }
            definition.interiors.push_back(std::move(interior));
        }
        if (definition.interiors.size() > 4U)
        {
            fail("Raid map has too many interior instances");
        }
        if (definition.proceduralOutdoor.layoutVersion == kHospitalLandmarkInteriorLayoutVersion)
        {
            const auto &spaces = definition.interiors;
            if (spaces.size() != 2U || spaces[0].id != kHospitalFloorplanSpaceId ||
                spaces[0].landmarkDefinitionId != "landmark.hospital.main_building" ||
                spaces[1].id != kHospitalDepotSpaceId ||
                spaces[1].landmarkDefinitionId != "landmark.hospital.transport_depot" ||
                spaces[1].lootSlots.size() != 2U || spaces[1].enemies.size() != 1U)
                fail("Hospital landmark interiors require a main building and service depot");
        }
    }
}

void ContentRegistry::Reader::validateMapBounds(const MapDefinition &definition) const
{
    const ContentRect worldBounds{
        Vec2{},
        definition.worldSize};
    if (!rectInside(
            definition.walkableBounds,
            worldBounds) ||
        !pointInside(
            definition.playerSpawn,
            definition.walkableBounds) ||
        !rectInside(
            definition.storageCabinet.bounds,
            definition.walkableBounds) ||
        !rectInside(
            definition.extractionPoint,
            definition.walkableBounds) ||
        (definition.rescue.has_value() &&
         !rectInside(
             definition.rescue->transferPoint,
             definition.walkableBounds)))
    {
        fail("map anchors are outside the connected walkable bounds");
    }

    for (const GroundItemDefinition &groundItem :
         definition.groundItems)
    {
        if (!pointInside(
                groundItem.position,
                definition.walkableBounds))
        {
            fail("map ground item is outside walkable bounds");
        }
    }

    for (const BallisticBlockerDefinition &blocker :
         definition.ballisticBlockers)
    {
        if (!rectInside(blocker.bounds, definition.walkableBounds))
        {
            fail("map ballistic blocker is outside walkable bounds");
        }
        if (definition.rescue.has_value() &&
            rectsOverlap(
                definition.rescue->transferPoint,
                blocker.bounds))
        {
            fail("map rescue overlaps a ballistic blocker");
        }
    }

    for (const RaidInteriorDefinition &interior :
         definition.interiors)
    {
        const ContentRect interiorBounds{Vec2{}, interior.worldSize};
        if (!pointInside(interior.interiorSpawn, interiorBounds) ||
            !rectInside(interior.interiorExit, interiorBounds))
        {
            fail("Raid interior portal geometry is outside its space");
        }
        for (const RaidExteriorPlacementDefinition &placement :
             interior.exteriorPlacements)
        {
            if (!rectInside(
                    placement.entrance,
                    definition.walkableBounds) ||
                !pointInside(
                    placement.returnPoint,
                    definition.walkableBounds))
            {
                fail("Raid exterior placement is outside walkable bounds");
            }
            if (rectsOverlap(
                    placement.entrance,
                    definition.extractionPoint) ||
                (definition.rescue.has_value() &&
                 rectsOverlap(
                     placement.entrance,
                     definition.rescue->transferPoint)) ||
                rectsOverlap(
                    placement.entrance,
                    definition.highRisk.emergencyExtractionPoint) ||
                rectsOverlap(
                    placement.entrance,
                    definition.highRisk.conditionalExtractionPoint) ||
                rectsOverlap(
                    placement.entrance,
                    definition.highRisk.activationControlPoint) ||
                rectsOverlap(
                    placement.entrance,
                    definition.highRisk.advancedResourceArea) ||
                std::any_of(
                    definition.ballisticBlockers.begin(),
                    definition.ballisticBlockers.end(),
                    [&](const BallisticBlockerDefinition &blocker)
                    {
                        return rectsOverlap(
                            placement.entrance, blocker.bounds) ||
                            pointInside(
                                placement.returnPoint, blocker.bounds);
                    }))
            {
                fail("Raid exterior placement overlaps a fixed anchor");
            }
        }
        for (std::size_t left{};
             left < interior.exteriorPlacements.size(); ++left)
        {
            for (std::size_t right = left + 1U;
                 right < interior.exteriorPlacements.size(); ++right)
            {
                if (rectsOverlap(
                        interior.exteriorPlacements[left].entrance,
                        interior.exteriorPlacements[right].entrance))
                {
                    fail("Raid exterior placements overlap each other");
                }
            }
        }
        for (const BallisticBlockerDefinition &blocker :
             interior.ballisticBlockers)
        {
            if (!rectInside(blocker.bounds, interiorBounds) ||
                rectsOverlap(blocker.bounds, interior.interiorExit))
            {
                fail("Raid interior blocker geometry is invalid");
            }
        }
        for (const EnemySpawnDefinition &enemy : interior.enemies)
        {
            const ContentRect enemyBounds{enemy.position, enemy.size};
            if (enemy.size.x <= 0.0F || enemy.size.y <= 0.0F ||
                !rectInside(enemyBounds, interiorBounds) ||
                rectsOverlap(enemyBounds, interior.interiorExit) ||
                std::any_of(
                    interior.ballisticBlockers.begin(),
                    interior.ballisticBlockers.end(),
                    [&](const BallisticBlockerDefinition &blocker)
                    { return rectsOverlap(enemyBounds, blocker.bounds); }))
            {
                fail("Raid interior enemy geometry is invalid");
            }
        }
        for (const RaidLootSlotDefinition &slot : interior.lootSlots)
        {
            if (!pointInside(slot.position, interiorBounds) ||
                std::any_of(
                    interior.ballisticBlockers.begin(),
                    interior.ballisticBlockers.end(),
                    [&](const BallisticBlockerDefinition &blocker)
                    { return pointInside(slot.position, blocker.bounds); }))
            {
                fail("Raid interior Loot slot is outside its space");
            }
        }
    }
    for (std::size_t left{}; left < definition.interiors.size(); ++left)
    {
        for (std::size_t right = left + 1U;
             right < definition.interiors.size(); ++right)
        {
            const bool overlapsAnotherInterior = std::any_of(
                definition.interiors[left].exteriorPlacements.begin(),
                definition.interiors[left].exteriorPlacements.end(),
                [&](const RaidExteriorPlacementDefinition &leftPlacement)
                {
                    return std::any_of(
                        definition.interiors[right]
                            .exteriorPlacements.begin(),
                        definition.interiors[right]
                            .exteriorPlacements.end(),
                        [&](const RaidExteriorPlacementDefinition &
                                rightPlacement)
                        {
                            return rectsOverlap(
                                leftPlacement.entrance,
                                rightPlacement.entrance);
                        });
                });
            if (overlapsAnotherInterior)
            {
                fail("Raid interior exterior portals overlap");
            }
        }
    }
}

void ContentRegistry::Reader::validateSpawnPairs(const MapDefinition &definition) const
{
    if (!definition.spawnExtractionPairs.empty())
    {
        if (definition.spawnExtractionPairs.size() != 3 ||
            definition.raidEnemyDeploymentIds.size() != 3 ||
            definition.raidLootSlots.size() < 9 ||
            definition.raidLootSlots.size() > 12 ||
            !definition.highRisk.enabled)
        {
            fail("Raid map configuration counts are invalid");
        }
        if (!rectInside(
                definition.highRisk.emergencyExtractionPoint,
                definition.walkableBounds) ||
            !rectInside(
                definition.highRisk.conditionalExtractionPoint,
                definition.walkableBounds) ||
            !rectInside(definition.highRisk.activationControlPoint,
                        definition.walkableBounds) ||
            !rectInside(definition.highRisk.advancedResourceArea,
                        definition.walkableBounds) ||
            definition.highRisk.waveSize >
                definition.highRisk.activeEnemyCap ||
            definition.highRisk.pressureSpawns.size() < 3U ||
            definition.highRisk.pressureSpawns.size() > 8U ||
            definition.highRisk.advancedLootSlots.empty() ||
            definition.highRisk.advancedLootSlots.size() > 4U ||
            definition.highRisk
                    .conditionalExtractionMaximumWeightGrams >
                250000U)
        {
            fail("Raid high-risk configuration is invalid");
        }
        if (definition.proceduralOutdoor.enabled &&
            !definition.highRisk.crises.empty())
        {
            std::set<RaidDistrictKind> publishedDistrictKinds;
            for (const RaidDistrictArchetypeDefinition &district :
                 definition.proceduralOutdoor.districtArchetypes)
            {
                publishedDistrictKinds.insert(district.kind);
            }
            for (const HighRiskCrisisDefinition &crisis :
                 definition.highRisk.crises)
            {
                if (crisis.activeEnemyCap <
                        definition.proceduralOutdoor
                            .maximumInitialEnemies ||
                    std::none_of(
                        crisis.allowedDistrictKinds.begin(),
                        crisis.allowedDistrictKinds.end(),
                        [&](RaidDistrictKind kind)
                        { return publishedDistrictKinds.contains(kind); }))
                {
                    fail("high-risk crisis cannot be used by this map");
                }
            }
        }
        for (const BallisticBlockerDefinition &blocker :
             definition.ballisticBlockers)
        {
            if (rectsOverlap(
                    definition.highRisk.emergencyExtractionPoint,
                    blocker.bounds))
            {
                fail("high-risk extraction overlaps a ballistic "
                     "blocker");
            }
            if (rectsOverlap(
                    definition.highRisk.conditionalExtractionPoint,
                    blocker.bounds))
            {
                fail("conditional extraction overlaps a ballistic "
                     "blocker");
            }
            if (rectsOverlap(definition.highRisk.activationControlPoint,
                             blocker.bounds))
            {
                fail("high-risk control point overlaps a ballistic "
                     "blocker");
            }
        }
        if (rectsOverlap(
                definition.highRisk.emergencyExtractionPoint,
                definition.highRisk.conditionalExtractionPoint) ||
            rectsOverlap(
                definition.highRisk.conditionalExtractionPoint,
                definition.highRisk.activationControlPoint) ||
            rectsOverlap(
                definition.highRisk.conditionalExtractionPoint,
                definition.highRisk.advancedResourceArea) ||
            rectsOverlap(
                definition.highRisk.emergencyExtractionPoint,
                definition.highRisk.activationControlPoint) ||
            rectsOverlap(
                definition.highRisk.emergencyExtractionPoint,
                definition.highRisk.advancedResourceArea) ||
            rectsOverlap(
                definition.highRisk.activationControlPoint,
                definition.highRisk.advancedResourceArea))
        {
            fail("high-risk interaction regions overlap");
        }
        if (definition.rescue.has_value() &&
            (rectsOverlap(
                 definition.rescue->transferPoint,
                 definition.highRisk.emergencyExtractionPoint) ||
             rectsOverlap(
                 definition.rescue->transferPoint,
                 definition.highRisk.conditionalExtractionPoint) ||
             rectsOverlap(
                 definition.rescue->transferPoint,
                 definition.highRisk.activationControlPoint) ||
             rectsOverlap(
                 definition.rescue->transferPoint,
                 definition.highRisk.advancedResourceArea)))
        {
            fail("map rescue overlaps another interaction region");
        }
        for (const EnemySpawnDefinition &spawn :
             definition.highRisk.pressureSpawns)
        {
            const ContentRect spawnBounds{spawn.position, spawn.size};
            if (!rectInside(spawnBounds, definition.walkableBounds))
            {
                fail("high-risk pressure spawn is outside map bounds");
            }
            for (const BallisticBlockerDefinition &blocker :
                 definition.ballisticBlockers)
            {
                if (rectsOverlap(spawnBounds, blocker.bounds))
                {
                    fail("high-risk pressure spawn overlaps a "
                         "ballistic blocker");
                }
            }
        }
        std::set<std::string> advancedSlotIds;
        for (const RaidLootSlotDefinition &slot :
             definition.highRisk.advancedLootSlots)
        {
            if (slot.id.empty() ||
                !advancedSlotIds.insert(slot.id).second ||
                !pointInside(slot.position,
                             definition.highRisk.advancedResourceArea))
            {
                fail("high-risk advanced Loot slot is invalid");
            }
        }
        std::set<std::string> pairIds;
        for (const SpawnExtractionPairDefinition &pair :
             definition.spawnExtractionPairs)
        {
            if (pair.id.empty() || !pairIds.insert(pair.id).second ||
                !pointInside(pair.playerSpawn, definition.walkableBounds) ||
                !rectInside(pair.extractionPoint, definition.walkableBounds))
            {
                fail("Raid spawn/extraction pair is invalid");
            }
            if (rectsOverlap(
                    pair.extractionPoint,
                    definition.highRisk.emergencyExtractionPoint) ||
                rectsOverlap(
                    pair.extractionPoint,
                    definition.highRisk.conditionalExtractionPoint) ||
                rectsOverlap(
                    pair.extractionPoint,
                    definition.highRisk.activationControlPoint) ||
                rectsOverlap(
                    pair.extractionPoint,
                    definition.highRisk.advancedResourceArea) ||
                (definition.rescue.has_value() &&
                 rectsOverlap(
                     pair.extractionPoint,
                     definition.rescue->transferPoint)))
            {
                fail("Raid extraction overlaps another interaction "
                     "region");
            }
        }
        std::set<std::string> routes;
        std::set<std::string> slotIds;
        for (const RaidLootSlotDefinition &slot :
             definition.raidLootSlots)
        {
            routes.insert(slot.route);
            if (slot.id.empty() || !slotIds.insert(slot.id).second ||
                !pointInside(slot.position, definition.walkableBounds))
            {
                fail("Raid Loot slot is invalid");
            }
        }
        if (!routes.contains("central") ||
            !routes.contains("perimeter") ||
            !routes.contains("resource"))
        {
            fail("Raid Loot slots do not cover every route");
        }
        for (const EnemyDeploymentDefinitionId &id :
             definition.raidEnemyDeploymentIds)
        {
            const auto &alphaDeployment =
                registry.enemyDeployment(id);
            if (alphaDeployment.enemies.size() < 4 ||
                alphaDeployment.enemies.size() > 6 ||
                alphaDeployment.enemies.size() >
                    definition.highRisk.activeEnemyCap)
            {
                fail("Raid enemy deployment count is invalid");
            }
            for (const EnemySpawnDefinition &enemy :
                 alphaDeployment.enemies)
            {
                const ContentRect enemyBounds{
                    enemy.position,
                    enemy.size};
                if (!rectInside(
                        enemyBounds,
                        definition.walkableBounds))
                {
                    fail("Raid enemy deployment is outside map bounds");
                }
                for (const BallisticBlockerDefinition &blocker :
                     definition.ballisticBlockers)
                {
                    if (rectsOverlap(enemyBounds, blocker.bounds))
                    {
                        fail("Raid enemy deployment overlaps a "
                             "ballistic blocker");
                    }
                }
            }
        }
        if (definition.proceduralOutdoor.enabled &&
            definition.proceduralOutdoor.layoutVersion >= 4U &&
            definition.proceduralOutdoor.maximumInitialEnemies >
                definition.highRisk.activeEnemyCap)
        {
            fail("procedural initial enemy population exceeds high-risk active cap");
        }
    }

    const EnemyDeploymentDefinition &deployment =
        registry.enemyDeployment(
            definition.enemyDeploymentId);
    for (const EnemySpawnDefinition &enemy : deployment.enemies)
    {
        const ContentRect enemyBounds{enemy.position, enemy.size};
        if (!rectInside(
                enemyBounds,
                definition.walkableBounds))
        {
            fail("map enemy deployment is outside walkable bounds");
        }
        for (const BallisticBlockerDefinition &blocker :
             definition.ballisticBlockers)
        {
            if (rectsOverlap(enemyBounds, blocker.bounds))
            {
                fail("map enemy deployment overlaps a ballistic "
                     "blocker");
            }
        }
    }
}

void ContentRegistry::Reader::readMapAccess(const Json &mapValue, MapDefinition &definition)
{
    if (mapValue.contains("credential_extraction"))
    {
        const Json &value = requiredObject(mapValue, "credential_extraction");
        RaidCredentialExtractionDefinition credential{
            RaidExtractionPermissionDefinitionId{requiredString(value, "permission_id")},
            requiredString(value, "investigation_point_id"),
            RaidSpaceDefinitionId{requiredString(value, "investigation_space_id")},
            parseVec2(value, "investigation_point"),
            requiredFiniteFloat(value, "investigation_radius", true),
            requiredFiniteFloat(value, "investigation_duration_seconds", true),
            parseRect(value, "extraction_point"),
            requiredFiniteFloat(value, "extraction_duration_seconds", true)};
        const auto interior = std::find_if(
            definition.interiors.begin(), definition.interiors.end(),
            [&](const RaidInteriorDefinition &candidate)
            { return candidate.id == credential.investigationSpaceId; });
        if (!hasPrefix(credential.permissionId.value(), "raid_permission.") ||
            !hasPrefix(credential.investigationPointId, "investigation.") ||
            !extractionPermissionIds.insert(credential.permissionId).second ||
            !investigationPointIds.insert(credential.investigationPointId).second ||
            interior == definition.interiors.end() || !definition.highRisk.enabled ||
            credential.investigationRadius > 160.0F ||
            credential.investigationDurationSeconds > 30.0F ||
            credential.extractionDurationSeconds > 30.0F ||
            !rectInside(credential.extractionPoint, definition.walkableBounds))
            fail("map credential extraction definition is invalid or duplicated");
        const ContentRect interiorBounds{Vec2{}, interior->worldSize};
        const ContentRect pointBounds{
            Vec2{credential.investigationPoint.x - 12.0F,
                 credential.investigationPoint.y - 12.0F},
            Vec2{24.0F, 24.0F}};
        if (!rectInside(pointBounds, interiorBounds) ||
            rectsOverlap(pointBounds, interior->interiorExit) ||
            std::any_of(interior->ballisticBlockers.begin(), interior->ballisticBlockers.end(),
                [&](const auto &blocker) { return rectsOverlap(pointBounds, blocker.bounds); }) ||
            std::any_of(interior->lootSlots.begin(), interior->lootSlots.end(),
                [&](const auto &slot)
                { const Vec2 delta{slot.position.x - credential.investigationPoint.x,
                                   slot.position.y - credential.investigationPoint.y};
                  return delta.x * delta.x + delta.y * delta.y < 96.0F * 96.0F; }))
            fail("credential investigation point overlaps an existing interior interaction");
        definition.credentialExtraction = std::move(credential);
    }

    if (supportsFieldIntelligenceTradeContent(registry.contentVersion()) &&
        (definition.id == kFieldIntelligenceSourceMapId ||
         mapValue.contains("field_intelligence_trade_positions")))
    {
        const auto &positions = requiredArray(mapValue, "field_intelligence_trade_positions");
        if (definition.id != kFieldIntelligenceSourceMapId ||
            positions.size() != 2U || definition.proceduralOutdoor.enabled ||
            std::none_of(definition.raidLootSlots.begin(), definition.raidLootSlots.end(),
                [](const auto &slot) { return slot.route == "resource"; }))
            fail("field intelligence trade requires two positions and Riverside resource Loot");

        constexpr float interactionRadius = 72.0F;
        for (const auto &value : positions)
        {
            const auto position = parseVec2(value, "position");
            const ContentRect stand{
                {position.x - 12.0F, position.y - 12.0F}, {24.0F, 24.0F}};
            const ContentRect interaction{
                {position.x - interactionRadius, position.y - interactionRadius},
                {2.0F * interactionRadius, 2.0F * interactionRadius}};
            if (!rectInside(stand, definition.walkableBounds) ||
                pointInside(definition.playerSpawn, interaction) ||
                rectsOverlap(interaction, definition.storageCabinet.bounds) ||
                rectsOverlap(interaction, definition.extractionPoint) ||
                (definition.rescue && rectsOverlap(interaction, definition.rescue->transferPoint)) ||
                (definition.highRisk.enabled &&
                 (rectsOverlap(interaction, definition.highRisk.emergencyExtractionPoint) ||
                  rectsOverlap(interaction, definition.highRisk.conditionalExtractionPoint) ||
                  rectsOverlap(interaction, definition.highRisk.activationControlPoint) ||
                  rectsOverlap(interaction, definition.highRisk.advancedResourceArea))) ||
                std::any_of(definition.ballisticBlockers.begin(), definition.ballisticBlockers.end(),
                    [&](const auto &blocker) { return rectsOverlap(stand, blocker.bounds); }) ||
                std::any_of(definition.spawnExtractionPairs.begin(), definition.spawnExtractionPairs.end(),
                    [&](const auto &pair) { return pointInside(pair.playerSpawn, interaction) ||
                        rectsOverlap(interaction, pair.extractionPoint); }) ||
                std::any_of(definition.fieldIntelligenceTradePositions.begin(),
                    definition.fieldIntelligenceTradePositions.end(),
                    [&](Vec2 other) { return pointInside(other, interaction); }))
                fail("field intelligence trade position overlaps an existing interaction");
            definition.fieldIntelligenceTradePositions.push_back(position);
        }
    }
}
