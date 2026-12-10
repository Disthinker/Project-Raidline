#include "save_repository.h"
#include "raid_squad_save.h"
#include "player_effects_serialization.h"
#include "chest_rig_layout_migration.h"
#include "alpha_content_ids.h"
#include "base_fortification_serialization.h"
#include "base_defense_serialization.h"
#include "combat_runtime_checkpoint_json.h"
#include "raid_corpse_search.h"
#include "raid_lifecycle.h"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <limits>
#include <set>
#include <sstream>
#include <stdexcept>

#include <nlohmann/json.hpp>

#include "base_resource_domain.h"
#include "base_facility_layout_domain.h"
#include "base_morale_domain.h"
#include "base_siege_domain.h"
#include "regional_operations_domain.h"

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#endif

namespace
{
using Json = nlohmann::json;

AssetInstanceId parseNonzeroAssetId(const Json &value)
{
    if (!value.is_number_unsigned() || value.get<AssetInstanceId>() == 0U)
        throw std::invalid_argument{"asset ID must be a nonzero uint64 integer"};
    return value.get<AssetInstanceId>();
}

Json emergencyPowerValue(const BaseEmergencyPowerState &power)
{
    return {{"target", power.target == BaseEmergencyPowerTarget::Workshop ? "workshop" : "resident_medical"},
            {"remaining_minutes", power.remainingMinutes},
            {"active_job_id", power.activeJobId ? Json(*power.activeJobId) : Json(nullptr)},
            {"advanced_through_world_minute", power.advancedThroughWorldMinute}};
}

template<class Integer>
Integer powerInteger(const Json &value)
{
    if (!value.is_number_unsigned() || value.get<std::uint64_t>() > std::numeric_limits<Integer>::max())
        throw std::invalid_argument{"invalid emergency power integer"};
    return value.get<Integer>();
}

BaseEmergencyPowerState parseEmergencyPower(const Json &value)
{
    BaseEmergencyPowerState power;
    const auto target = value.at("target").get<std::string>();
    if (target == "workshop") power.target = BaseEmergencyPowerTarget::Workshop;
    else if (target == "resident_medical") power.target = BaseEmergencyPowerTarget::ResidentMedical;
    else throw std::invalid_argument{"invalid emergency power target"};
    power.remainingMinutes = powerInteger<std::uint32_t>(value.at("remaining_minutes"));
    if (!value.at("active_job_id").is_null())
        power.activeJobId = parseNonzeroAssetId(value.at("active_job_id"));
    power.advancedThroughWorldMinute = powerInteger<std::uint64_t>(value.at("advanced_through_world_minute"));
    return power;
}

bool hasGeneratorConstruction(const BaseConstructionState &construction)
{
    return construction.facilities.contains(kBaseGeneratorFacilityId) ||
        (construction.activeProject && construction.activeProject->definitionId == kBaseGeneratorProjectId);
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

std::string_view fireModeName(WeaponFireMode mode)
{
    switch (mode)
    {
    case WeaponFireMode::SemiAutomatic: return "semi_automatic";
    case WeaponFireMode::ThreeRoundBurst: return "three_round_burst";
    case WeaponFireMode::Automatic: return "automatic";
    }
    throw std::invalid_argument{"invalid weapon fire mode"};
}

WeaponFireMode parseFireMode(const Json &value)
{
    const auto name = value.get<std::string>();
    if (name == "semi_automatic") return WeaponFireMode::SemiAutomatic;
    if (name == "three_round_burst") return WeaponFireMode::ThreeRoundBurst;
    if (name == "automatic") return WeaponFireMode::Automatic;
    throw std::invalid_argument{"unknown weapon fire mode"};
}

std::string_view reloadRoleName(RaidReloadMagazineRole role)
{
    switch (role)
    {
    case RaidReloadMagazineRole::NewMagazine: return "new_magazine";
    case RaidReloadMagazineRole::OldMagazine: return "old_magazine";
    }
    throw std::invalid_argument{"invalid reload magazine role"};
}

RaidReloadMagazineRole parseReloadRole(const Json &value)
{
    const auto role = value.get<std::string>();
    if (role == "new_magazine") return RaidReloadMagazineRole::NewMagazine;
    if (role == "old_magazine") return RaidReloadMagazineRole::OldMagazine;
    throw std::invalid_argument{"unknown reload magazine role"};
}

Json baseDefenseValueForSchema(const BaseDefenseSnapshot &snapshot, std::uint32_t schemaVersion)
{
    if (std::any_of(snapshot.enemies.begin(), snapshot.enemies.end(),
            [](const auto &enemy) { return enemy.variant && enemy.variant->kind == EnemyVariantKind::LowLunge; }))
        throw std::invalid_argument("hospital low-lunge enemy is not valid in Base defense");
    if (schemaVersion < 58 && std::any_of(snapshot.enemies.begin(), snapshot.enemies.end(),
            [](const auto &enemy) { return enemy.variant.has_value() || enemy.visiblePursuitMove; }))
        throw std::invalid_argument("enemy variant checkpoint requires schema 58");
    Json value = baseDefenseSnapshotJson(snapshot);
    if (schemaVersion < 58)
        for (auto &enemy : value.at("enemies"))
        {
            enemy.erase("variant");
            enemy.erase("visible_pursuit_move");
        }
    return value;
}

BaseDefenseSnapshot parseBaseDefenseForSchema(const Json &value, std::uint32_t schemaVersion)
{
    if (schemaVersion < 58)
        for (const auto &enemy : value.at("enemies"))
            if ((enemy.contains("variant") && !enemy.at("variant").is_null()) ||
                (enemy.contains("visible_pursuit_move") &&
                 (!enemy.at("visible_pursuit_move").is_boolean() ||
                  enemy.at("visible_pursuit_move").get<bool>())))
                throw std::invalid_argument("enemy variant checkpoint requires schema 58");
    auto snapshot = parseBaseDefenseSnapshotJson(value);
    if (std::any_of(snapshot.enemies.begin(), snapshot.enemies.end(),
            [](const auto &enemy) {
                return isRunnerEnemyVariant(enemy.variant) ||
                    (enemy.variant && enemy.variant->kind == EnemyVariantKind::LowLunge);
            }))
        throw std::invalid_argument("Raid enemy variant is not valid in Base defense");
    return snapshot;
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

std::string orientationName(ItemOrientation orientation)
{
    switch (orientation)
    {
    case ItemOrientation::Degrees0:
        return "0";
    case ItemOrientation::Degrees90:
        return "90";
    case ItemOrientation::Degrees180:
        return "180";
    case ItemOrientation::Degrees270:
        return "270";
    }
    return "invalid";
}

std::optional<ItemOrientation> parseOrientation(std::string_view value)
{
    if (value == "0") return ItemOrientation::Degrees0;
    if (value == "90") return ItemOrientation::Degrees90;
    if (value == "180") return ItemOrientation::Degrees180;
    if (value == "270") return ItemOrientation::Degrees270;
    return std::nullopt;
}

std::string malfunctionName(WeaponMalfunctionType malfunction)
{
    switch (malfunction)
    {
    case WeaponMalfunctionType::None:
        return "none";
    case WeaponMalfunctionType::Stovepipe:
        return "stovepipe";
    }
    return "invalid";
}

std::optional<WeaponMalfunctionType> parseMalfunction(
    std::string_view value)
{
    if (value == "none") return WeaponMalfunctionType::None;
    if (value == "stovepipe") return WeaponMalfunctionType::Stovepipe;
    return std::nullopt;
}

std::string slotName(EquipmentSlotKind slot)
{
    switch (slot)
    {
    case EquipmentSlotKind::PrimaryWeapon:
        return "primary_weapon";
    case EquipmentSlotKind::SecondaryWeapon:
        return "secondary_weapon";
    case EquipmentSlotKind::Sidearm:
        return "sidearm";
    case EquipmentSlotKind::ChestRig:
        return "chest_rig";
    case EquipmentSlotKind::Backpack:
        return "backpack";
    case EquipmentSlotKind::Helmet:
        return "helmet";
    case EquipmentSlotKind::BodyArmor:
        return "body_armor";
    case EquipmentSlotKind::QuickMelee:
        return "quick_melee";
    }
    return "invalid";
}

std::optional<EquipmentSlotKind> parseSlot(std::string_view value)
{
    if (value == "primary_weapon") return EquipmentSlotKind::PrimaryWeapon;
    if (value == "secondary_weapon") return EquipmentSlotKind::SecondaryWeapon;
    if (value == "sidearm") return EquipmentSlotKind::Sidearm;
    if (value == "chest_rig") return EquipmentSlotKind::ChestRig;
    if (value == "backpack") return EquipmentSlotKind::Backpack;
    if (value == "helmet") return EquipmentSlotKind::Helmet;
    if (value == "body_armor") return EquipmentSlotKind::BodyArmor;
    if (value == "quick_melee") return EquipmentSlotKind::QuickMelee;
    return std::nullopt;
}

std::string tutorialName(TutorialProgress progress)
{
    switch (progress)
    {
    case TutorialProgress::FindStorage:
        return "find_storage";
    case TutorialProgress::PrepareLoadout:
        return "prepare_loadout";
    case TutorialProgress::FindRaidGate:
        return "find_raid_gate";
    case TutorialProgress::Complete:
        return "complete";
    }
    return "invalid";
}

std::optional<TutorialProgress> parseTutorial(std::string_view value)
{
    if (value == "find_storage") return TutorialProgress::FindStorage;
    if (value == "prepare_loadout") return TutorialProgress::PrepareLoadout;
    if (value == "find_raid_gate") return TutorialProgress::FindRaidGate;
    if (value == "complete") return TutorialProgress::Complete;
    return std::nullopt;
}

std::string raidOutcomeName(RaidResultOutcome outcome)
{
    switch (outcome)
    {
    case RaidResultOutcome::Extracted:
        return "extracted";
    case RaidResultOutcome::PlayerDead:
        return "player_dead";
    case RaidResultOutcome::ActiveQuit:
        return "active_quit";
    case RaidResultOutcome::AbnormalQuit:
        return "abnormal_quit";
    }
    return "invalid";
}

std::optional<RaidResultOutcome> parseRaidOutcome(std::string_view value)
{
    if (value == "extracted") return RaidResultOutcome::Extracted;
    if (value == "player_dead") return RaidResultOutcome::PlayerDead;
    if (value == "active_quit") return RaidResultOutcome::ActiveQuit;
    if (value == "abnormal_quit") return RaidResultOutcome::AbnormalQuit;
    return std::nullopt;
}

std::string baseSupplyCategoryName(BaseSupplyCategory category)
{
    switch (category)
    {
    case BaseSupplyCategory::Food:
        return "food";
    case BaseSupplyCategory::Medical:
        return "medical";
    case BaseSupplyCategory::Recreation:
        return "recreation";
    case BaseSupplyCategory::Security:
        return "security";
    }
    return "invalid";
}

std::optional<BaseSupplyCategory> parseBaseSupplyCategory(
    std::string_view value)
{
    if (value == "food") return BaseSupplyCategory::Food;
    if (value == "medical") return BaseSupplyCategory::Medical;
    if (value == "recreation") return BaseSupplyCategory::Recreation;
    if (value == "security") return BaseSupplyCategory::Security;
    return std::nullopt;
}

std::string baseResidentProfessionValue(BaseResidentProfession profession)
{
    switch (profession)
    {
    case BaseResidentProfession::General:
        return "general";
    case BaseResidentProfession::Medical:
        return "medical";
    case BaseResidentProfession::Engineering:
        return "engineering";
    case BaseResidentProfession::Combat:
        return "combat";
    }
    return "invalid";
}

std::optional<BaseResidentProfession> parseBaseResidentProfession(
    std::string_view value)
{
    if (value == "general") return BaseResidentProfession::General;
    if (value == "medical") return BaseResidentProfession::Medical;
    if (value == "engineering") return BaseResidentProfession::Engineering;
    if (value == "combat") return BaseResidentProfession::Combat;
    return std::nullopt;
}

Json baseProfessionCountsValue(const BaseProfessionCounts &counts)
{
    return {
        {"general", counts[static_cast<std::size_t>(
            BaseResidentProfession::General)]},
        {"medical", counts[static_cast<std::size_t>(
            BaseResidentProfession::Medical)]},
        {"engineering", counts[static_cast<std::size_t>(
            BaseResidentProfession::Engineering)]},
        {"combat", counts[static_cast<std::size_t>(
            BaseResidentProfession::Combat)]}};
}

BaseProfessionCounts parseBaseProfessionCounts(const Json &value)
{
    return {
        value.at("general").get<std::uint32_t>(),
        value.at("medical").get<std::uint32_t>(),
        value.at("engineering").get<std::uint32_t>(),
        value.at("combat").get<std::uint32_t>()};
}

Json regionalOperationsValue(
    const RegionalOperationsState &state,
    bool includeShortcutThreat,
    bool includeBaseSites,
    bool includeTechnologyCore,
    bool includeUniqueFeatureState)
{
    Json outposts = Json::array();
    for (const auto &[outpostId, outpost] : state.outposts)
    {
        if (!includeShortcutThreat &&
            outpost.shortcutOperationsSinceRestoration != 0U)
        {
            throw std::invalid_argument{
                "legacy schema cannot represent regional outpost threat"};
        }
        Json entry{
            {"definition_id", outpostId.value()},
            {"unlocked", outpost.unlocked},
            {"established", outpost.established},
            {"disrupted", outpost.disrupted},
            {"assigned_staff",
             baseProfessionCountsValue(outpost.assignedStaff)}};
        if (includeShortcutThreat)
        {
            entry["shortcut_operations_since_restoration"] =
                outpost.shortcutOperationsSinceRestoration;
        }
        outposts.push_back(std::move(entry));
    }
    Json value{
        {"active_base_node_id", state.activeBaseNodeId.value()},
        {"outposts", std::move(outposts)}};
    if (includeBaseSites)
    {
        Json baseSites = Json::array();
        for (const auto &[siteId, site] : state.baseSites)
        {
            Json entry{
                {"definition_id", siteId.value()},
                {"unlocked", site.unlocked}};
            if (includeUniqueFeatureState)
            {
                entry["unique_feature_repaired"] =
                    site.uniqueFeatureRepaired;
            }
            baseSites.push_back(std::move(entry));
        }
        value["base_sites"] = std::move(baseSites);
    }
    if (includeTechnologyCore)
    {
        value["technology_core"] = {
            {"instance_id", state.technologyCore.instanceId},
            {"base_site_definition_id",
             state.technologyCore.baseSiteDefinitionId.value()}};
    }
    return value;
}

const RegionalBaseSiteDefinition &baseSiteAtNode(
    const ContentRegistry &content,
    const RegionNodeDefinitionId &nodeId)
{
    const auto &sites = content.regionalOperations().baseSites;
    const auto found = std::find_if(
        sites.begin(), sites.end(),
        [&](const RegionalBaseSiteDefinition &site)
        {
            return site.nodeId == nodeId;
        });
    if (found == sites.end())
    {
        throw std::runtime_error{"active Base node has no Base site"};
    }
    return *found;
}

void initializeLegacyFacilityOwnership(
    BaseConstructionState &state,
    const ContentRegistry &content,
    std::uint64_t currentWorldMinute)
{
    state.kitchenWaterLevel = 0U;
    state.facilities.clear();
    state.facilityReserveStartedWorldMinutes.clear();
    for (const BaseFacilityDefinition &facility : content.baseFacilities())
    {
        if (facility.initiallyOwned)
        {
            state.facilities.emplace(
                facility.id,
                facility.initiallyInstalled
                    ? BaseConstructionState::FacilityPlacement::Installed
                    : BaseConstructionState::FacilityPlacement::Reserve);
            if (!facility.initiallyInstalled)
            {
                state.facilityReserveStartedWorldMinutes.emplace(
                    facility.id, currentWorldMinute);
            }
        }
    }
}

std::string_view facilityPlacementName(
    BaseConstructionState::FacilityPlacement placement)
{
    switch (placement)
    {
    case BaseConstructionState::FacilityPlacement::Installed:
        return "installed";
    case BaseConstructionState::FacilityPlacement::Reserve:
        return "reserve";
    }
    throw std::invalid_argument{"unknown Base facility placement"};
}

BaseConstructionState::FacilityPlacement parseFacilityPlacement(
    std::string_view value)
{
    if (value == "installed")
    {
        return BaseConstructionState::FacilityPlacement::Installed;
    }
    if (value == "reserve")
    {
        return BaseConstructionState::FacilityPlacement::Reserve;
    }
    throw std::runtime_error{"Base facility placement is invalid"};
}

void appendFacilityState(Json &value, const BaseConstructionState &state)
{
    value["kitchen_water_level"] = state.kitchenWaterLevel;
    Json facilities = Json::array();
    for (const auto &[definitionId, placement] : state.facilities)
    {
        Json entry{
            {"definition_id", definitionId.value()},
            {"placement", facilityPlacementName(placement)}};
        if (placement == BaseConstructionState::FacilityPlacement::Reserve)
        {
            entry["reserve_started_world_minute"] =
                state.facilityReserveStartedWorldMinutes.at(definitionId);
        }
        facilities.push_back(std::move(entry));
    }
    value["facilities"] = std::move(facilities);
}

void parseFacilityState(
    const Json &value,
    BaseConstructionState &state,
    const ContentRegistry &content)
{
    state.kitchenWaterLevel = value.at("kitchen_water_level")
        .get<std::uint32_t>();
    state.facilities.clear();
    state.facilityReserveStartedWorldMinutes.clear();
    std::set<BaseFacilityDefinitionId> parsed;
    for (const Json &entry : value.at("facilities"))
    {
        const BaseFacilityDefinitionId definitionId{
            entry.at("definition_id").get<std::string>()};
        static_cast<void>(content.baseFacility(definitionId));
        if (!parsed.insert(definitionId).second)
        {
            throw std::runtime_error{"Base facility state is duplicated"};
        }
        const BaseConstructionState::FacilityPlacement placement =
            parseFacilityPlacement(
                entry.at("placement").get<std::string>());
        state.facilities.emplace(definitionId, placement);
        if (placement == BaseConstructionState::FacilityPlacement::Reserve)
        {
            state.facilityReserveStartedWorldMinutes.emplace(
                definitionId,
                entry.at("reserve_started_world_minute")
                    .get<std::uint64_t>());
        }
        else if (entry.contains("reserve_started_world_minute"))
        {
            throw std::runtime_error{
                "installed Base facility has reserve timing"};
        }
    }
}

RegionalOperationsState defaultRegionalOperations(
    const ContentRegistry &content)
{
    RegionalOperationsState state;
    state.activeBaseNodeId =
        content.regionalOperations().initialBaseNodeId;
    const RegionalBaseSiteDefinition &activeSite =
        baseSiteAtNode(content, state.activeBaseNodeId);
    state.technologyCore = {
        "technology_core.primary",
        activeSite.id};
    for (const RegionalBaseSiteDefinition &definition :
         content.regionalOperations().baseSites)
    {
        state.baseSites.emplace(
            definition.id,
            RegionalBaseSiteState{
                definition.initiallyUnlocked,
                definition.uniqueFeatureInitiallyRepaired});
    }
    for (const RegionalOutpostDefinition &definition :
         content.regionalOperations().outposts)
    {
        state.outposts.emplace(
            definition.id,
            RegionalOutpostState{definition.initiallyUnlocked});
    }
    return state;
}

RegionalOperationsState parseRegionalOperations(
    const Json &value,
    const ContentRegistry &content,
    std::uint32_t schemaVersion)
{
    RegionalOperationsState state;
    state.activeBaseNodeId = RegionNodeDefinitionId{
        value.at("active_base_node_id").get<std::string>()};
    for (const RegionalBaseSiteDefinition &definition :
         content.regionalOperations().baseSites)
    {
        state.baseSites.emplace(
            definition.id,
            RegionalBaseSiteState{
                definition.initiallyUnlocked,
                definition.uniqueFeatureInitiallyRepaired});
    }
    if (schemaVersion >= 29)
    {
        std::set<RegionalBaseSiteDefinitionId> parsed;
        for (const Json &entry : value.at("base_sites"))
        {
            const RegionalBaseSiteDefinitionId definitionId{
                entry.at("definition_id").get<std::string>()};
            static_cast<void>(content.regionalBaseSite(definitionId));
            if (!parsed.insert(definitionId).second)
            {
                throw std::runtime_error{
                    "regional Base site state is duplicated"};
            }
            state.baseSites.at(definitionId).unlocked =
                entry.at("unlocked").get<bool>();
            if (schemaVersion >= 31)
            {
                state.baseSites.at(definitionId).uniqueFeatureRepaired =
                    entry.at("unique_feature_repaired").get<bool>();
            }
        }
        if (parsed.size() != content.regionalOperations().baseSites.size())
        {
            throw std::runtime_error{
                "regional Base site state is incomplete"};
        }
    }
    for (const Json &entry : value.at("outposts"))
    {
        const RegionalOutpostDefinitionId definitionId{
            entry.at("definition_id").get<std::string>()};
        RegionalOutpostState outpost{
            entry.at("unlocked").get<bool>(),
            entry.at("established").get<bool>(),
            entry.at("disrupted").get<bool>(),
            parseBaseProfessionCounts(entry.at("assigned_staff")),
            schemaVersion >= 28
                ? entry.at("shortcut_operations_since_restoration")
                      .get<std::uint32_t>()
                : 0U};
        if (!state.outposts.emplace(definitionId, outpost).second)
        {
            throw std::runtime_error{
                "regional outpost state is duplicated"};
        }
    }
    if (schemaVersion < 29)
    {
        for (const RegionalOutpostDefinition &definition :
             content.regionalOperations().outposts)
        {
            state.outposts.try_emplace(
                definition.id,
                RegionalOutpostState{definition.initiallyUnlocked});
        }
    }
    const RegionalBaseSiteDefinition &activeSite =
        baseSiteAtNode(content, state.activeBaseNodeId);
    if (schemaVersion >= 30)
    {
        const Json &core = value.at("technology_core");
        const auto coreSite = core.at("base_site_definition_id").get<std::string>();
        state.technologyCore = {
            core.at("instance_id").get<std::string>(),
            schemaVersion >= 45 && coreSite.empty()
                ? RegionalBaseSiteDefinitionId{} : RegionalBaseSiteDefinitionId{coreSite}};
    }
    else
    {
        state.technologyCore = {
            "technology_core.primary",
            activeSite.id};
    }
    static_cast<void>(content.regionNode(state.activeBaseNodeId));
    for (const auto &[definitionId, outpost] : state.outposts)
    {
        static_cast<void>(outpost);
        static_cast<void>(content.regionalOutpost(definitionId));
    }
    return state;
}

std::string_view baseSiegeOutcomeValue(BaseSiegeOutcome outcome)
{
    switch (outcome)
    {
    case BaseSiegeOutcome::None: return "none";
    case BaseSiegeOutcome::Defended: return "defended";
    case BaseSiegeOutcome::SoftFailure: return "soft_failure";
    }
    throw std::invalid_argument{"unknown Base siege outcome"};
}

BaseSiegeOutcome parseBaseSiegeOutcome(std::string_view value)
{
    if (value == "none") return BaseSiegeOutcome::None;
    if (value == "defended") return BaseSiegeOutcome::Defended;
    if (value == "soft_failure") return BaseSiegeOutcome::SoftFailure;
    throw std::runtime_error{"Base siege outcome is invalid"};
}

Json baseSiegeValue(const BaseSiegeState &state, std::uint32_t schemaVersion)
{
    Json result{
        {"raid_threat_units", state.raidThreatUnits},
        {"population_threat_units", state.populationThreatUnits},
        {"site_threat_units", state.siteThreatUnits},
        {"resolved_day_count", state.resolvedDayCount},
        {"safe_until_world_minute", state.safeUntilWorldMinute},
        {"warning_active", state.warningActive},
        {"warning_remaining_seconds", state.warningRemainingSeconds},
        {"siege_sequence", state.siegeSequence},
        {"auto_defense_preset_saved", state.autoDefensePresetSaved},
        {"last_outcome", baseSiegeOutcomeValue(state.lastOutcome)},
        {"last_security_spent", state.lastSecuritySpent},
        {"last_population_lost", state.lastPopulationLost}};
    if (schemaVersion >= 46) result["last_resolved_sequence"]=state.lastResolvedSequence;
    return result;
}

BaseSiegeState defaultBaseSiege(const WorldClockState &clock)
{
    BaseSiegeState state;
    static_cast<void>(clock);
    state.resolvedDayCount = 0U;
    state.safeUntilWorldMinute =
        kInitialWorldMinute + 3U * kWorldMinutesPerDay;
    return state;
}

BaseSiegeState parseBaseSiege(const Json &value, std::uint32_t schemaVersion)
{
    return {
        value.at("raid_threat_units").get<std::uint32_t>(),
        value.at("population_threat_units").get<std::uint32_t>(),
        value.at("site_threat_units").get<std::uint32_t>(),
        value.at("resolved_day_count").get<std::uint64_t>(),
        value.at("safe_until_world_minute").get<std::uint64_t>(),
        value.at("warning_active").get<bool>(),
        value.at("warning_remaining_seconds").get<std::uint32_t>(),
        value.at("siege_sequence").get<std::uint64_t>(),
        value.at("auto_defense_preset_saved").get<bool>(),
        parseBaseSiegeOutcome(
            value.at("last_outcome").get<std::string>()),
        value.at("last_security_spent").get<std::uint32_t>(),
        value.at("last_population_lost").get<std::uint32_t>(),
        schemaVersion >= 46 ? value.at("last_resolved_sequence").get<std::uint64_t>() : 0U};
}

Json optionalProfessionValue(
    const std::optional<BaseResidentProfession> &profession)
{
    return profession.has_value()
        ? Json(baseResidentProfessionValue(*profession))
        : Json(nullptr);
}

std::optional<BaseResidentProfession> parseOptionalProfession(
    const Json &value)
{
    if (value.is_null())
    {
        return std::nullopt;
    }
    const auto profession = parseBaseResidentProfession(
        value.get<std::string>());
    if (!profession.has_value())
    {
        throw std::runtime_error{"Base resident profession is invalid"};
    }
    return profession;
}

BaseResidentProfession parseRequiredProfession(const Json &value)
{
    const auto profession = parseOptionalProfession(value);
    if (!profession.has_value())
    {
        throw std::runtime_error{"Base resident profession is required"};
    }
    return *profession;
}

std::string baseMoraleTierValue(BaseMoraleTier tier)
{
    switch (tier)
    {
    case BaseMoraleTier::Low:
        return "low";
    case BaseMoraleTier::Stable:
        return "stable";
    case BaseMoraleTier::High:
        return "high";
    }
    return "invalid";
}

std::optional<BaseMoraleTier> parseBaseMoraleTier(std::string_view value)
{
    if (value == "low") return BaseMoraleTier::Low;
    if (value == "stable") return BaseMoraleTier::Stable;
    if (value == "high") return BaseMoraleTier::High;
    return std::nullopt;
}

std::string baseMoraleTrendValue(BaseMoraleTrend trend)
{
    switch (trend)
    {
    case BaseMoraleTrend::Falling:
        return "falling";
    case BaseMoraleTrend::Steady:
        return "steady";
    case BaseMoraleTrend::Rising:
        return "rising";
    }
    return "invalid";
}

std::optional<BaseMoraleTrend> parseBaseMoraleTrend(std::string_view value)
{
    if (value == "falling") return BaseMoraleTrend::Falling;
    if (value == "steady") return BaseMoraleTrend::Steady;
    if (value == "rising") return BaseMoraleTrend::Rising;
    return std::nullopt;
}

Json baseMoraleValue(const BaseMoraleState &state)
{
    Json value{
        {"tier", baseMoraleTierValue(state.tier)},
        {"trend", baseMoraleTrendValue(state.trend)},
        {"resolved_day_count", state.resolvedDayCount},
        {"consecutive_low_days", state.consecutiveLowDays},
        {"supported_recovery_days", state.supportedRecoveryDays},
        {"pending_fulfilled_wish_count",
         state.pendingFulfilledWishCount},
        {"pending_missed_wish_count", state.pendingMissedWishCount},
        {"pending_positive_event_count", state.pendingPositiveEventCount},
        {"pending_negative_event_count", state.pendingNegativeEventCount},
        {"last_ledger", {
            {"day_index", state.lastLedger.dayIndex},
            {"shortfall_food", state.lastLedger.resourceShortfall.food},
            {"shortfall_hygiene",
             state.lastLedger.resourceShortfall.hygiene},
            {"shortfall_operations",
             state.lastLedger.resourceShortfall.morale},
            {"shortfall_security",
             state.lastLedger.resourceShortfall.security},
            {"bed_shortfall", state.lastLedger.bedShortfall},
            {"fulfilled_wish_count",
             state.lastLedger.fulfilledWishCount},
            {"missed_wish_count", state.lastLedger.missedWishCount},
            {"positive_event_count",
             state.lastLedger.positiveEventCount},
            {"negative_event_count",
             state.lastLedger.negativeEventCount},
            {"net_score", state.lastLedger.netScore}}}};
    if (state.lastLedger.rationPolicyLimited) value["last_ledger"]["ration_policy_limited"] = true;
    return value;
}

BaseMoraleState parseBaseMorale(const Json &value)
{
    const auto tier = parseBaseMoraleTier(
        value.at("tier").get<std::string>());
    const auto trend = parseBaseMoraleTrend(
        value.at("trend").get<std::string>());
    if (!tier.has_value() || !trend.has_value())
    {
        throw std::runtime_error{"Base morale enum is invalid"};
    }
    const Json &ledger = value.at("last_ledger");
    return BaseMoraleState{
        *tier,
        *trend,
        value.at("resolved_day_count").get<std::uint64_t>(),
        value.at("consecutive_low_days").get<std::uint64_t>(),
        value.at("supported_recovery_days").get<std::uint32_t>(),
        value.at("pending_fulfilled_wish_count").get<std::uint64_t>(),
        value.at("pending_missed_wish_count").get<std::uint64_t>(),
        value.at("pending_positive_event_count").get<std::uint64_t>(),
        value.at("pending_negative_event_count").get<std::uint64_t>(),
        BaseMoraleDailyLedger{
            ledger.at("day_index").get<std::uint64_t>(),
            BaseResourceBundle{
                ledger.at("shortfall_food").get<std::uint32_t>(),
                ledger.at("shortfall_hygiene").get<std::uint32_t>(),
                ledger.at("shortfall_operations").get<std::uint32_t>(),
                ledger.at("shortfall_security").get<std::uint32_t>()},
            ledger.at("bed_shortfall").get<std::uint32_t>(),
            ledger.at("fulfilled_wish_count").get<std::uint64_t>(),
            ledger.at("missed_wish_count").get<std::uint64_t>(),
            ledger.at("positive_event_count").get<std::uint64_t>(),
            ledger.at("negative_event_count").get<std::uint64_t>(),
            ledger.at("net_score").get<std::int32_t>(), ledger.value("ration_policy_limited", false)}};
}

Json baseCommunityEventValue(const BaseCommunityEventState &state)
{
    return {
        {"definition_id", state.definitionId.value()},
        {"cycle_index", state.cycleIndex}};
}

BaseCommunityEventState parseBaseCommunityEvent(const Json &value)
{
    return {
        BaseCommunityEventDefinitionId{
            value.at("definition_id").get<std::string>()},
        value.at("cycle_index").get<std::uint64_t>()};
}

Json wishInstanceValue(const BaseWishInstanceId &id)
{
    return {{"cycle_index", id.cycleIndex}, {"definition_id", id.definitionId.value()}};
}

BaseWishInstanceId parseWishInstance(const Json &value)
{
    return {value.at("cycle_index").get<std::uint64_t>(),
        BasePriorityDefinitionId{value.at("definition_id").get<std::string>()}};
}

Json wishSnapshotValue(const BaseWishExpeditionSnapshot &focus)
{
    return {{"wish", wishInstanceValue(focus.wish)},
        {"category", static_cast<unsigned>(focus.category)},
        {"required", focus.requiredContribution}, {"version", focus.assessmentVersion}};
}

BaseWishExpeditionSnapshot parseWishSnapshot(const Json &value)
{
    const auto category = value.at("category").get<unsigned>();
    if (category > static_cast<unsigned>(BaseSupplyCategory::Security))
        throw std::invalid_argument{"invalid wish contribution category"};
    return {parseWishInstance(value.at("wish")), static_cast<BaseSupplyCategory>(category),
        value.at("required").get<std::uint32_t>(), value.at("version").get<std::string>()};
}

Json basePriorityValue(const BasePriorityState &state, std::uint32_t schemaVersion)
{
    Json wishes = Json::array();
    for (const BasePriorityWishState &wish : state.wishes)
    {
        wishes.push_back({
            {"definition_id", wish.definitionId.value()},
            {"fulfilled", wish.fulfilled}});
    }
    Json result = {
        {"cycle_index", state.cycleIndex},
        {"frozen_population", state.frozenPopulation},
        {"wishes", std::move(wishes)},
        {"missed_cycle_count", state.missedCycleCount},
        {"migrated_legacy_cycle", state.migratedLegacyCycle}};
    if (schemaVersion >= 44)
        result["focus"] = state.focus ? wishInstanceValue(*state.focus) : Json(nullptr);
    return result;
}

BasePriorityState parseBasePriority(const Json &value, std::uint32_t schemaVersion)
{
    BasePriorityState state;
    state.cycleIndex = value.at("cycle_index").get<std::uint64_t>();
    state.frozenPopulation =
        value.at("frozen_population").get<std::uint32_t>();
    state.missedCycleCount =
        value.at("missed_cycle_count").get<std::uint64_t>();
    state.migratedLegacyCycle =
        value.at("migrated_legacy_cycle").get<bool>();
    if (schemaVersion >= 44 && !value.at("focus").is_null())
        state.focus = parseWishInstance(value.at("focus"));
    for (const Json &wish : value.at("wishes"))
    {
        state.wishes.push_back({
            BasePriorityDefinitionId{
                wish.at("definition_id").get<std::string>()},
            wish.at("fulfilled").get<bool>()});
    }
    return state;
}

Json legacyBasePriorityValue(const BasePriorityState &state)
{
    const BasePriorityWishState wish = state.wishes.empty()
        ? BasePriorityWishState{}
        : state.wishes.front();
    return {
        {"definition_id", wish.definitionId.value()},
        {"cycle_index", state.cycleIndex},
        {"fulfilled", wish.fulfilled},
        {"missed_cycle_count", state.missedCycleCount}};
}

BasePriorityState parseLegacyBasePriority(
    const Json &value,
    std::uint32_t frozenPopulation)
{
    return BasePriorityState{
        value.at("cycle_index").get<std::uint64_t>(),
        frozenPopulation,
        {{BasePriorityDefinitionId{
              value.at("definition_id").get<std::string>()},
          value.at("fulfilled").get<bool>()}},
        value.at("missed_cycle_count").get<std::uint64_t>(),
        true};
}

void reconcileLegacyBasePriority(
    BasePriorityState &state,
    const ContentRegistry &content)
{
    if (!state.migratedLegacyCycle || state.wishes.size() != 1U)
    {
        return;
    }
    const std::vector<BasePriorityDefinitionId> selected =
        selectBasePriorityDefinitions(
            state.cycleIndex,
            state.frozenPopulation,
            content);
    if (selected.size() == 1U &&
        selected.front() == state.wishes.front().definitionId)
    {
        // The legacy snapshot already represents the complete one-wish tier.
        // Keep its cycle and completion bit without treating it as a rerolled
        // compatibility exception.
        state.migratedLegacyCycle = false;
    }
}

Json vectorValue(Vec2 value)
{
    return {{"x", value.x}, {"y", value.y}};
}

Vec2 parseVector(const Json &value)
{
    return {value.at("x").get<float>(), value.at("y").get<float>()};
}

Json roundValue(const MagazineRoundRecord &round)
{
    Json value{{"definition_id", round.definitionId.value()}};
    if (round.reliefBatchId.has_value())
    {
        value["relief_batch_id"] = *round.reliefBatchId;
    }
    return value;
}

MagazineRoundRecord parseRound(const Json &value)
{
    MagazineRoundRecord round{
        ItemDefinitionId{value.at("definition_id").get<std::string>()},
        std::nullopt};
    if (value.contains("relief_batch_id"))
    {
        round.reliefBatchId = value.at("relief_batch_id").get<std::string>();
        if (round.reliefBatchId->empty())
        {
            throw std::runtime_error{"round relief batch ID is empty"};
        }
    }
    return round;
}

Json assetRegistryValue(const AssetRegistry &registry, std::uint32_t schemaVersion,
    bool freightContract, bool fuelContract, bool armorContract,
    bool illuminationContract, bool backpackContract)
{
    Json assets = Json::array();
    for (const auto &[id, asset] : registry.records())
    {
        static_cast<void>(id);
        if (schemaVersion < 72 && asset.definitionId == kRaidFieldSplintId)
            throw std::invalid_argument("field splint requires schema 72 and content 90");
        if (schemaVersion < 54 && (asset.definitionId == alpha_content::utilityKnife ||
            (std::holds_alternative<EquippedAssetLocation>(asset.location) &&
             std::get<EquippedAssetLocation>(asset.location).slot == EquipmentSlotKind::QuickMelee)))
            throw std::invalid_argument("melee equipment requires schema 54");
        Json location;
        if (const auto *stored =
                std::get_if<StoredAssetLocation>(&asset.location))
        {
            location = {
                {"type", "stored"},
                {"origin", {{"x", stored->origin.x}, {"y", stored->origin.y}}}};
            if (stored->container.kind == ProfileContainerKind::Stash)
            {
                location["container"] = {{"type", "stash"}};
            }
            else if (stored->container.kind ==
                     ProfileContainerKind::BaseIntake)
            {
                if (schemaVersion < 7)
                {
                    throw std::invalid_argument{
                        "legacy schema cannot represent Base intake"};
                }
                location["container"] = {{"type", "base_intake"}};
            }
            else if (stored->container.kind == ProfileContainerKind::LegacyOverflow)
            {
                if (schemaVersion < 55)
                    throw std::invalid_argument{"legacy migration overflow requires schema 55"};
                location["container"] = {{"type", "legacy_overflow"}};
            }
            else if (stored->container.kind == ProfileContainerKind::MedicalReserve)
            {
                if (schemaVersion < 68 || stored->container != ProfileContainerId::medicalReserve())
                    throw std::invalid_argument{"medical reserve requires its root identity in schema 68"};
                location["container"] = {{"type", "medical_reserve"}};
            }
            else
            {
                location["container"] = {
                    {"type", "asset_compartment"},
                    {"owner_asset_id", stored->container.ownerAssetId},
                    {"compartment", stored->container.compartmentIndex}};
            }
        }
        else if (const auto *equipped =
                     std::get_if<EquippedAssetLocation>(&asset.location))
        {
            location = {
                {"type", "equipped"},
                {"slot", slotName(equipped->slot)}};
        }
        else if (const auto *installed =
                     std::get_if<InstalledMagazineLocation>(&asset.location))
        {
            if (schemaVersion == 1)
            {
                throw std::invalid_argument{
                    "schema v1 cannot represent installed magazines"};
            }
            location = {
                {"type", "installed_magazine"},
                {"weapon_asset_id", installed->weaponAssetId}};
        }
        else if (const auto *held = std::get_if<BaseReloadHeldMagazineLocation>(&asset.location))
        {
            if (schemaVersion < 60)
                throw std::invalid_argument{"Base held magazines require schema 60"};
            location = {{"type", "base_reload_held_magazine"},
                {"activity", raidline::save60::scope(held->activity)},
                {"weapon_asset_id", held->weaponAssetId}, {"action_id", held->actionId},
                {"role", reloadRoleName(held->role)}};
        }
        else if (std::holds_alternative<TrainingHeldMagazineLocation>(asset.location) ||
                 std::holds_alternative<TrainingDroppedMagazineLocation>(asset.location))
            throw std::invalid_argument{"isolated Training assets cannot be saved"};
        else if (const auto *held = std::get_if<RaidReloadHeldMagazineLocation>(&asset.location))
        {
            if (schemaVersion < 59)
                throw std::invalid_argument{"reload held magazines require schema 59"};
            location = {{"type", "raid_reload_held_magazine"},
                {"raid_id", held->raidId}, {"space_id", held->spaceId.value()},
                {"weapon_asset_id", held->weaponAssetId}, {"action_id", held->actionId},
                {"role", reloadRoleName(held->role)}};
        }
        else if (const auto *drop = std::get_if<RaidDroppedMagazineLocation>(&asset.location))
        {
            if (schemaVersion < 59)
                throw std::invalid_argument{"dropped magazines require schema 59"};
            location = {{"type", "raid_dropped_magazine"},
                {"raid_id", drop->raidId}, {"space_id", drop->spaceId.value()},
                {"position", {{"x", drop->position.x}, {"y", drop->position.y}}}};
        }
        else if (const auto *drop = std::get_if<RaidDroppedBackpackLocation>(&asset.location))
        {
            if (!backpackContract)
                throw std::invalid_argument{"dropped backpacks require schema 66 and compatible backpack recovery content"};
            location = {{"type", "raid_dropped_backpack"}, {"raid_id", drop->raidId},
                {"space_id", drop->spaceId.value()}, {"position", vectorValue(drop->position)}};
        }
        else if (const auto *retained = std::get_if<RetainedRaidMagazineLocation>(&asset.location))
        {
            if (schemaVersion < 59)
                throw std::invalid_argument{"retained magazines require schema 59"};
            location = {{"type", "retained_raid_magazine"},
                {"weapon_asset_id", retained->weaponAssetId},
                {"role", reloadRoleName(retained->role)}};
        }
        else if (const auto *drop = std::get_if<RaidDroppedBatteryLocation>(&asset.location))
        {
            if (schemaVersion < 53) throw std::invalid_argument("dropped batteries require schema 53");
            location = {{"type", "raid_dropped_battery"}, {"raid_id", drop->raidId}, {"space_id", drop->spaceId.value()},
                        {"x", drop->position.x}, {"y", drop->position.y}};
        }
        else if (const auto *battery = std::get_if<InstalledDeviceBatteryLocation>(&asset.location))
        {
            if (schemaVersion < 53) throw std::invalid_argument("device batteries require schema 53");
            location = {{"type", "installed_device_battery"}, {"device_asset_id", battery->deviceAssetId}};
        }
        else if (const auto *mount = std::get_if<InstalledHelmetDeviceLocation>(&asset.location))
        {
            if (schemaVersion < 61) throw std::invalid_argument("helmet devices require schema 61");
            location = {{"type", "installed_helmet_device"}, {"helmet_asset_id", mount->helmetAssetId}};
        }
        else if (const auto *component = std::get_if<InstalledWeaponComponentLocation>(&asset.location))
        {
            if (schemaVersion < 49) throw std::invalid_argument("weapon components require schema 49");
            location = {{"type", "installed_weapon_component"}, {"weapon_asset_id", component->weaponAssetId}};
        }
        else if (const auto *ground =
                     std::get_if<RaidGroundAssetLocation>(&asset.location))
        {
            if (schemaVersion == 1)
            {
                throw std::invalid_argument{
                    "schema v1 cannot represent Raid ground assets"};
            }
            location = {
                {"type", "raid_ground"},
                {"raid_id", ground->raidId},
                {"loot_slot_index", ground->lootSlotIndex}};
        }
        else if (const auto *corpse = std::get_if<RaidCorpseContainerAssetLocation>(&asset.location))
        {
            if (schemaVersion < 52) throw std::invalid_argument("Raid corpses require schema 52");
            location = {{"type", "raid_corpse_container"}, {"raid_id", corpse->raidId},
                {"space_id", corpse->spaceId.value()}, {"source_enemy_id", corpse->sourceEnemyId},
                {"death_position", corpse->deathPosition ? vectorValue(*corpse->deathPosition) : Json(nullptr)}};
            if (corpse->sourceKind == RaidCorpseSourceKind::FireSupport)
            {
                if (schemaVersion < 74) throw std::invalid_argument("fire-support corpse requires schema 74");
                location["source_kind"] = "fire_support";
            }
            else if (corpse->sourceKind == RaidCorpseSourceKind::ArmedScavenger)
            {
                if (schemaVersion < 75) throw std::invalid_argument("armed scavenger corpse requires schema 75");
                location["source_kind"] = "armed_scavenger";
            }
        }
        else if (const auto *scene = std::get_if<RaidSceneContainerAssetLocation>(&asset.location))
        {
            if (schemaVersion < 51) throw std::invalid_argument("Raid scene containers require schema 51");
            location = {{"type", "raid_scene_container"}, {"raid_id", scene->raidId},
                {"space_id", scene->spaceId.value()}, {"position", vectorValue(scene->position)}};
        }
        else if (const auto *ground =
                     std::get_if<BaseGroundAssetLocation>(&asset.location))
        {
            if (schemaVersion < 39)
            {
                throw std::invalid_argument{
                    "legacy schema cannot represent Base ground assets"};
            }
            location = {
                {"type", "base_ground"},
                {"base_site_definition_id",
                 ground->baseSiteDefinitionId.value()},
                {"position", {
                    {"x", ground->position.x},
                    {"y", ground->position.y}}}};
            if (!ground->townRoomId.empty()) location["town_room"]=ground->townRoomId;
        }
        else if (const auto *service =
                     std::get_if<BaseServiceAssetLocation>(&asset.location))
        {
            if (schemaVersion < 10)
            {
                throw std::invalid_argument{
                    "legacy schema cannot represent Base service assets"};
            }
            location = {
                {"type", "base_service"},
                {"job_id", service->jobId}};
        }
        else if (const auto *lost =
                     std::get_if<LostRaidAssetLocation>(&asset.location))
        {
            if (schemaVersion < 24)
            {
                throw std::invalid_argument{
                    "legacy schema cannot represent lost Raid assets"};
            }
            location = {
                {"type", "lost_raid"},
                {"record_id", lost->recordId},
                {"source_slot", slotName(lost->sourceSlot)}};
        }
        else
        {
            if (schemaVersion < 25)
            {
                throw std::invalid_argument{
                    "legacy schema cannot represent recovery task assets"};
            }
            const auto &task =
                std::get<RecoveryTaskAssetLocation>(asset.location);
            location = {
                {"type", "recovery_task"},
                {"task_id", task.taskId},
                {"source_slot", slotName(task.sourceSlot)}};
        }

        if (schemaVersion < 53 && asset.definitionId == ItemDefinitionId{"item.battery.universal"})
            throw std::invalid_argument("battery item requires schema 53");
        if (schemaVersion < 61 && asset.definitionId == kHospitalNightVisionId)
            throw std::invalid_argument("night vision item requires schema 61");
        if (!freightContract && asset.definitionId == kFreightCrateKeyId)
            throw std::invalid_argument("freight key requires schema 62 and compatible content");
        if (!fuelContract && asset.definitionId == kRaidFuelCanId)
            throw std::invalid_argument("fuel can requires schema 63 and compatible content");
        if (!armorContract && asset.definitionId == kArmorRepairBlueprintId)
            throw std::invalid_argument("armor repair blueprint requires schema 64 and compatible content");
        if (!illuminationContract && asset.definitionId == kThrownIlluminationItemId)
            throw std::invalid_argument("field flare requires schema 65 and content 81");
        Json value{
            {"instance_id", asset.instanceId},
            {"definition_id", asset.definitionId.value()},
            {"quantity", asset.quantity},
            {"orientation", orientationName(asset.orientation)},
            {"remaining_charges", asset.remainingCharges},
            {"location", std::move(location)}};
        if (schemaVersion >= 59)
        {
            value["fire_mode"] = asset.fireMode
                ? Json(std::string{fireModeName(*asset.fireMode)}) : Json(nullptr);
        }
        else if (asset.fireMode)
        {
            // The explicit legacy writer may represent only the old default.
            // A chosen mode must never disappear in a schema downgrade.
            const auto &definition = publishedContentRegistry().item(asset.definitionId);
            if (!definition.weaponUse ||
                *asset.fireMode != definition.weaponUse->defaultFireMode)
                throw std::invalid_argument{"selected fire mode requires schema 59"};
        }
        if (asset.reliefBatchId.has_value())
        {
            value["relief_batch_id"] = *asset.reliefBatchId;
        }
        if (schemaVersion >= 2)
        {
            value["magazine_rounds"] = Json::array();
            for (const MagazineRoundRecord &round : asset.magazineRounds)
            {
                value["magazine_rounds"].push_back(roundValue(round));
            }
            value["chambered_round"] = asset.chamberedRound.has_value()
                ? roundValue(*asset.chamberedRound)
                : Json(nullptr);
        }
        if (schemaVersion >= 3)
        {
            value["current_maximum_durability"] =
                asset.currentMaximumDurability;
            value["current_durability"] = asset.currentDurability;
        }
        if (schemaVersion >= 5)
        {
            value["weapon_malfunction"] =
                malfunctionName(asset.weaponMalfunction);
        }
        if (asset.deviceState)
        {
            if (schemaVersion < 53) throw std::invalid_argument("electronic device state requires schema 53");
            const auto &s = *asset.deviceState;
            value["device_state"] = {{"switch_on", s.switchOn}, {"interrupted", s.interrupted},
                {"low_output_ms", s.lowOutputElapsedMs}, {"flicker_remaining_ms", s.flickerRemainingMs}, {"remainder_ms", s.outputRemainderMs}};
        }
        assets.push_back(std::move(value));
    }

    return assets;
}

SaveLoadResult parseAssetRegistry(AssetRegistry &registry, const Json &values,
    std::uint32_t schemaVersion, bool freightContract, bool fuelContract,
    bool armorContract, bool illuminationContract, bool backpackContract,
    const ContentRegistry &content)
{
        for (const Json &value : values)
        {
            AssetRecord asset;
            asset.instanceId = value.at("instance_id").get<AssetInstanceId>();
            asset.definitionId = ItemDefinitionId{
                value.at("definition_id").get<std::string>()};
            const auto &definition = content.item(asset.definitionId);
            if (schemaVersion < 72 && asset.definitionId == kRaidFieldSplintId)
                throw std::invalid_argument("field splint requires schema 72 and content 90");
            if (schemaVersion >= 59)
            {
                const auto &mode = value.at("fire_mode");
                if (definition.weaponUse)
                {
                    if (mode.is_null())
                        throw std::invalid_argument{"weapon is missing its fire mode"};
                    asset.fireMode = parseFireMode(mode);
                    const auto &allowed = definition.weaponUse->supportedFireModes;
                    if (std::find(allowed.begin(), allowed.end(), *asset.fireMode) == allowed.end())
                        throw std::invalid_argument{"weapon does not support its fire mode"};
                }
                else if (!mode.is_null())
                    throw std::invalid_argument{"non-weapon has a fire mode"};
            }
            else
            {
                if (value.contains("fire_mode"))
                    throw std::invalid_argument{"legacy asset contains a weapon fire mode"};
                if (definition.weaponUse)
                    asset.fireMode = definition.weaponUse->defaultFireMode;
            }
            if (schemaVersion < 54 && content.item(asset.definitionId).meleeUse)
                return {SaveLoadStatus::Failed, std::nullopt, "melee equipment requires schema 54"};
            if (schemaVersion < 61 && definition.nightVision)
                return {SaveLoadStatus::Failed, std::nullopt, "night vision equipment requires schema 61"};
            if (!freightContract && asset.definitionId == kFreightCrateKeyId)
                return {SaveLoadStatus::Failed, std::nullopt, "freight key requires schema 62 and compatible content"};
            if (!fuelContract && asset.definitionId == kRaidFuelCanId)
                return {SaveLoadStatus::Failed, std::nullopt, "fuel can requires schema 63 and compatible content"};
            if (!armorContract && asset.definitionId == kArmorRepairBlueprintId)
                return {SaveLoadStatus::Failed, std::nullopt, "armor repair blueprint requires schema 64 and compatible content"};
            if (!illuminationContract && asset.definitionId == kThrownIlluminationItemId)
                return {SaveLoadStatus::Failed, std::nullopt, "field flare requires schema 65 and content 81"};
            if (schemaVersion < 53 && (content.item(asset.definitionId).battery || content.item(asset.definitionId).weaponLight || value.contains("device_state")))
                return {SaveLoadStatus::Failed, std::nullopt, "electronic state requires schema 53"};
            asset.quantity = value.at("quantity").get<std::uint32_t>();
            if (schemaVersion >= 53 && value.contains("device_state"))
            {
                const auto &s = value.at("device_state");
                asset.deviceState = TacticalDeviceState{s.at("switch_on").get<bool>(), s.at("interrupted").get<bool>(),
                    s.at("low_output_ms").get<std::uint32_t>(), s.at("flicker_remaining_ms").get<std::uint32_t>(), s.at("remainder_ms").get<double>()};
            }
            const auto orientation = parseOrientation(
                value.at("orientation").get<std::string>());
            if (!orientation.has_value())
            {
                return {SaveLoadStatus::Failed, std::nullopt, "asset orientation is invalid"};
            }
            asset.orientation = *orientation;
            asset.remainingCharges =
                value.at("remaining_charges").get<std::uint32_t>();
            if (schemaVersion >= 3)
            {
                asset.currentMaximumDurability = value.at(
                    "current_maximum_durability").get<std::uint32_t>();
                asset.currentDurability = value.at(
                    "current_durability").get<std::uint32_t>();
            }
            else
            {
                const ItemDefinition &definition =
                    content.item(asset.definitionId);
                if (definition.armorProtection.has_value())
                {
                    asset.currentMaximumDurability =
                        definition.armorProtection->maximumDurability;
                    asset.currentDurability = asset.currentMaximumDurability;
                }
            }
            const ItemDefinition &assetDefinition =
                content.item(asset.definitionId);
            if (schemaVersion < 5 &&
                assetDefinition.weaponCondition.has_value())
            {
                asset.currentMaximumDurability =
                    assetDefinition.weaponCondition->maximumDurabilityCenti;
                asset.currentDurability = asset.currentMaximumDurability;
                asset.weaponMalfunction = WeaponMalfunctionType::None;
            }
            else if (schemaVersion >= 5)
            {
                const auto malfunction = parseMalfunction(
                    value.at("weapon_malfunction").get<std::string>());
                if (!malfunction.has_value())
                {
                    return {SaveLoadStatus::Failed, std::nullopt,
                            "weapon malfunction is invalid"};
                }
                asset.weaponMalfunction = *malfunction;
            }
            if (schemaVersion < 6 &&
                assetDefinition.weaponCondition.has_value() &&
                asset.currentMaximumDurability == 0)
            {
                // Schema v5 could contain legacy weapon instances that only
                // became durable production weapons in content v4 (the
                // pistol). Give those instances the new definition baseline
                // without overwriting condition already persisted by v5.
                asset.currentMaximumDurability =
                    assetDefinition.weaponCondition->maximumDurabilityCenti;
                asset.currentDurability = asset.currentMaximumDurability;
                asset.weaponMalfunction = WeaponMalfunctionType::None;
            }
            if (value.contains("relief_batch_id"))
            {
                asset.reliefBatchId =
                    value.at("relief_batch_id").get<std::string>();
                if (asset.reliefBatchId->empty())
                {
                    return {SaveLoadStatus::Failed, std::nullopt, "relief batch ID is empty"};
                }
            }
            if (schemaVersion >= 2)
            {
                for (const Json &round : value.at("magazine_rounds"))
                {
                    asset.magazineRounds.push_back(parseRound(round));
                }
                if (!value.at("chambered_round").is_null())
                {
                    asset.chamberedRound =
                        parseRound(value.at("chambered_round"));
                }
            }

            const Json &location = value.at("location");
            const std::string locationType =
                location.at("type").get<std::string>();
            if (locationType == "equipped")
            {
                const auto slot = parseSlot(
                    location.at("slot").get<std::string>());
                if (!slot.has_value())
                {
                    return {SaveLoadStatus::Failed, std::nullopt, "equipment slot is invalid"};
                }
                asset.location = EquippedAssetLocation{*slot};
            }
            else if (locationType == "stored")
            {
                const Json &container = location.at("container");
                ProfileContainerId containerId;
                const std::string containerType =
                    container.at("type").get<std::string>();
                if (containerType == "stash")
                {
                    containerId = ProfileContainerId::stash();
                }
                else if (schemaVersion >= 7 &&
                         containerType == "base_intake")
                {
                    containerId = ProfileContainerId::baseIntake();
                }
                else if (schemaVersion >= 55 && containerType == "legacy_overflow")
                {
                    containerId = ProfileContainerId::legacyOverflow();
                }
                else if (schemaVersion >= 68 && containerType == "medical_reserve")
                {
                    if (container.size() != 1U)
                        return {SaveLoadStatus::Failed, std::nullopt, "medical reserve root is invalid"};
                    containerId = ProfileContainerId::medicalReserve();
                }
                else if (containerType == "asset_compartment")
                {
                    containerId = ProfileContainerId::compartment(
                        container.at("owner_asset_id").get<AssetInstanceId>(),
                        container.at("compartment").get<std::uint32_t>());
                }
                else
                {
                    return {SaveLoadStatus::Failed, std::nullopt, "container type is invalid"};
                }
                const Json &origin = location.at("origin");
                asset.location = StoredAssetLocation{
                    containerId,
                    GridPosition{
                        origin.at("x").get<int>(),
                        origin.at("y").get<int>()}};
            }
            else if (schemaVersion >= 2 &&
                     locationType == "installed_magazine")
            {
                asset.location = InstalledMagazineLocation{
                    location.at("weapon_asset_id").get<AssetInstanceId>()};
            }
            else if (schemaVersion >= 60 && locationType == "base_reload_held_magazine")
                asset.location = BaseReloadHeldMagazineLocation{
                    raidline::save60::parseScope(location.at("activity")),
                    raidline::save60::integer(location.at("weapon_asset_id"), true),
                    raidline::save60::text(location.at("action_id")),
                    parseReloadRole(location.at("role"))};
            else if (schemaVersion >= 59 && locationType == "raid_reload_held_magazine")
                asset.location = RaidReloadHeldMagazineLocation{
                    location.at("raid_id").get<std::string>(),
                    RaidSpaceDefinitionId{location.at("space_id").get<std::string>()},
                    parseNonzeroAssetId(location.at("weapon_asset_id")),
                    location.at("action_id").get<std::string>(),
                    parseReloadRole(location.at("role"))};
            else if (schemaVersion >= 59 && locationType == "raid_dropped_magazine")
                asset.location = RaidDroppedMagazineLocation{
                    location.at("raid_id").get<std::string>(),
                    RaidSpaceDefinitionId{location.at("space_id").get<std::string>()},
                    parseVector(location.at("position"))};
            else if (locationType == "raid_dropped_backpack")
            {
                if (!backpackContract)
                    return {SaveLoadStatus::Failed, std::nullopt, "dropped backpacks require schema 66 and compatible backpack recovery content"};
                asset.location = RaidDroppedBackpackLocation{
                    raidline::save60::text(location.at("raid_id")),
                    RaidSpaceDefinitionId{raidline::save60::text(location.at("space_id"))},
                    raidline::save60::parsePoint(location.at("position"))};
            }
            else if (schemaVersion >= 59 && locationType == "retained_raid_magazine")
                asset.location = RetainedRaidMagazineLocation{
                    parseNonzeroAssetId(location.at("weapon_asset_id")),
                    parseReloadRole(location.at("role"))};
            else if (schemaVersion >= 53 && locationType == "raid_dropped_battery")
                asset.location = RaidDroppedBatteryLocation{location.at("raid_id").get<std::string>(),
                    RaidSpaceDefinitionId{location.at("space_id").get<std::string>()}, {location.at("x").get<float>(), location.at("y").get<float>()}};
            else if (schemaVersion >= 53 && locationType == "installed_device_battery")
                asset.location = InstalledDeviceBatteryLocation{location.at("device_asset_id").get<AssetInstanceId>()};
            else if (schemaVersion >= 61 && locationType == "installed_helmet_device")
                asset.location = InstalledHelmetDeviceLocation{parseNonzeroAssetId(location.at("helmet_asset_id"))};
            else if (schemaVersion >= 49 && locationType == "installed_weapon_component")
            {
                asset.location = InstalledWeaponComponentLocation{location.at("weapon_asset_id").get<AssetInstanceId>()};
            }
            else if (schemaVersion >= 2 && locationType == "raid_ground")
            {
                asset.location = RaidGroundAssetLocation{
                    location.at("raid_id").get<std::string>(),
                    location.at("loot_slot_index").get<std::uint32_t>()};
            }
            else if (schemaVersion >= 52 && locationType == "raid_corpse_container")
            {
                RaidCorpseContainerAssetLocation corpse{location.at("raid_id").get<std::string>(),
                    RaidSpaceDefinitionId{location.at("space_id").get<std::string>()}, location.at("source_enemy_id").get<std::string>(), std::nullopt};
                if (!location.at("death_position").is_null()) corpse.deathPosition = parseVector(location.at("death_position"));
                if (location.contains("source_kind"))
                {
                    if (schemaVersion >= 74 && location.at("source_kind") == "fire_support")
                        corpse.sourceKind = RaidCorpseSourceKind::FireSupport;
                    else if (schemaVersion >= 75 && location.at("source_kind") == "armed_scavenger")
                        corpse.sourceKind = RaidCorpseSourceKind::ArmedScavenger;
                    else
                        throw std::invalid_argument("invalid raid corpse source kind");
                }
                asset.location = std::move(corpse);
            }
            else if (schemaVersion >= 51 && locationType == "raid_scene_container")
            {
                asset.location = RaidSceneContainerAssetLocation{
                    location.at("raid_id").get<std::string>(),
                    RaidSpaceDefinitionId{location.at("space_id").get<std::string>()},
                    parseVector(location.at("position"))};
            }
            else if (schemaVersion >= 39 && locationType == "base_ground")
            {
                const Json &position = location.at("position");
                asset.location = BaseGroundAssetLocation{
                    RegionalBaseSiteDefinitionId{
                        location.at("base_site_definition_id")
                            .get<std::string>()},
                    Vec2{
                        position.at("x").get<float>(),
                        position.at("y").get<float>()}, location.value("town_room", std::string{})};
            }
            else if (schemaVersion >= 10 && locationType == "base_service")
            {
                asset.location = BaseServiceAssetLocation{
                    location.at("job_id").get<BaseServiceJobId>()};
            }
            else if (schemaVersion >= 24 && locationType == "lost_raid")
            {
                const auto slot = parseSlot(
                    location.at("source_slot").get<std::string>());
                if (!slot.has_value())
                {
                    return {SaveLoadStatus::Failed, std::nullopt,
                            "lost Raid source slot is invalid"};
                }
                asset.location = LostRaidAssetLocation{
                    location.at("record_id").get<std::string>(),
                    *slot};
            }
            else if (schemaVersion >= 25 &&
                     locationType == "recovery_task")
            {
                const auto slot = parseSlot(
                    location.at("source_slot").get<std::string>());
                if (!slot.has_value())
                {
                    return {SaveLoadStatus::Failed, std::nullopt,
                            "recovery task source slot is invalid"};
                }
                asset.location = RecoveryTaskAssetLocation{
                    location.at("task_id").get<RecoveryTaskId>(),
                    *slot};
            }
            else
            {
                return {SaveLoadStatus::Failed, std::nullopt, "asset location type is invalid"};
            }

            if (!registry.insertLoaded(std::move(asset)))
            {
                return {SaveLoadStatus::Failed, std::nullopt, "asset ID is duplicated"};
            }
        }

    return {SaveLoadStatus::LoadedPrimary, std::nullopt, {}};
}

void writeLostRecordKind(Json &value, const LostRaidRecord &record, std::uint32_t schemaVersion)
{
    if (record.kind == LostRaidRecordKind::SpecialistSupport || record.kind == LostRaidRecordKind::SpecialistSniper)
    {
        if (schemaVersion < 76) throw std::invalid_argument{"specialist loss requires schema 76"};
        value["kind"] = record.kind == LostRaidRecordKind::SpecialistSupport ? "squad_support" : "squad_sniper";
    }
    else if (record.kind == LostRaidRecordKind::FireSupport)
    {
        if (schemaVersion < 74) throw std::invalid_argument("fire-support loss requires schema 74");
        value["kind"] = "fire_support";
    }
}

LostRaidRecordKind parseLostRecordKind(const Json &value, std::uint32_t schemaVersion)
{
    if (!value.contains("kind")) return LostRaidRecordKind::Player;
    if (schemaVersion >= 76 && value.at("kind") == "squad_support") return LostRaidRecordKind::SpecialistSupport;
    if (schemaVersion >= 76 && value.at("kind") == "squad_sniper") return LostRaidRecordKind::SpecialistSniper;
    if (schemaVersion < 74 || value.at("kind") != "fire_support")
        throw std::invalid_argument("invalid fire-support loss kind");
    return LostRaidRecordKind::FireSupport;
}

Json fireSupportLoanValue(const RaidFireSupportLoan &loan)
{
    return {{"asset_id", loan.assetId},
        {"return_origin", {{"x", loan.returnOrigin.x}, {"y", loan.returnOrigin.y}}},
        {"original_orientation", orientationName(loan.originalOrientation)}};
}

RaidFireSupportLoan parseFireSupportLoan(const Json &value)
{
    const auto orientation = parseOrientation(value.at("original_orientation").get<std::string>());
    if (!orientation) throw std::invalid_argument("invalid fire-support loan orientation");
    const auto &origin = value.at("return_origin");
    return {value.at("asset_id").get<AssetInstanceId>(),
        {origin.at("x").get<int>(), origin.at("y").get<int>()}, *orientation};
}

Json profilePayload(const ProfileState &profile, std::uint32_t schemaVersion,
    bool freightContract, bool fuelContract, bool armorContract,
    bool illuminationContract, bool backpackContract)
{
    if (schemaVersion < 58 && profile.pendingRaid &&
        (profile.pendingRaid->rulesVersion == kRaidRunnerRulesVersion ||
         std::any_of(profile.pendingRaid->enemies.begin(), profile.pendingRaid->enemies.end(),
             [](const auto &enemy) { return enemy.variant.has_value(); })))
        throw std::invalid_argument{"Raid enemy variants require schema 58"};
    if (schemaVersion < 57 &&
        (!profile.raidExtractionPermissions.empty() ||
         (profile.pendingRaid && profile.pendingRaid->credentialExtraction) ||
         (profile.lastRaidResult && !profile.lastRaidResult->unlockedExtractionPermissions.empty())))
        throw std::invalid_argument{"Raid credentials require schema 57"};
    if (schemaVersion < 55 && profile.stashLayoutVersion != 0)
        throw std::invalid_argument{"independent Stash pages require schema 55"};
    Json assets = assetRegistryValue(profile.assets, schemaVersion, freightContract,
        fuelContract, armorContract, illuminationContract, backpackContract);

    Json transactions = Json::array();
    for (const std::string &transaction : profile.committedTransactions)
    {
        transactions.push_back(transaction);
    }

    Json payload{
        {"profile_id", profile.profileId},
        {"revision", profile.revision},
        {"currency", profile.currency},
        {"tutorial", tutorialName(profile.tutorial)},
        {"next_asset_id", profile.assets.nextAssetId()},
        {"committed_transactions", std::move(transactions)},
        {"assets", std::move(assets)}};
    if (schemaVersion >= 55)
        payload["stash_layout_version"] = profile.stashLayoutVersion;
    if (schemaVersion >= 56)
        payload["chest_rig_layout_version"] = profile.chestRigLayoutVersion;
    if (schemaVersion >= 57)
    {
        payload["raid_extraction_permissions"] = Json::array();
        for (const auto &id : profile.raidExtractionPermissions)
            payload["raid_extraction_permissions"].push_back(id.value());
    }
    if (schemaVersion == 1)
    {
        return payload;
    }

    payload["current_health"] = profile.currentHealth;
    if (schemaVersion >= 4)
    {
        payload["medical_status"] = {
            {"bleeding", static_cast<std::uint32_t>(
                profile.medicalStatus.bleeding)},
            {"light_bleeding_remaining_ms",
                profile.medicalStatus.lightBleedingRemainingMs},
            {"bleeding_damage_remaining_ms",
                profile.medicalStatus.bleedingDamageRemainingMs},
            {"painkiller_remaining_ms",
                profile.medicalStatus.painkillerRemainingMs},
            {"pain_scream_remaining_ms",
                profile.medicalStatus.painScreamRemainingMs}};
        if (schemaVersion >= 72)
            payload["medical_status"]["leg_fractured"] = profile.medicalStatus.legFractured;
    }
    if (schemaVersion >= 7)
    {
        payload["base_resources"] = {
            {"food", profile.baseResources.pool.food},
            {"hygiene", profile.baseResources.pool.hygiene},
            {"morale", profile.baseResources.pool.morale},
            {"security", profile.baseResources.pool.security},
            {"shortfall_food", profile.baseResources.lastShortfall.food},
            {"shortfall_hygiene", profile.baseResources.lastShortfall.hygiene},
            {"shortfall_morale", profile.baseResources.lastShortfall.morale},
            {"shortfall_security", profile.baseResources.lastShortfall.security}};
        if (schemaVersion >= 8)
        {
            payload["base_resources"]["resolved_demand_cycle_count"] =
                profile.baseResources.resolvedDemandCycleCount;
        }
        else
        {
            payload["base_resources"]["resolved_raid_count"] =
                profile.baseResources.resolvedDemandCycleCount;
        }
    }
    if (schemaVersion >= 8)
    {
        payload["world_clock"] = {
            {"elapsed_world_minutes",
             profile.worldClock.elapsedWorldMinutes}};
    }
    if (schemaVersion >= 11)
    {
        payload["base_priority"] = schemaVersion >= 43
            ? basePriorityValue(profile.basePriority, schemaVersion)
            : legacyBasePriorityValue(profile.basePriority);
    }
    if (schemaVersion >= 12)
    {
        payload["base_population"] = {
            {"ordinary_residents",
             profile.basePopulation.ordinaryResidents},
            {"bed_capacity", profile.basePopulation.bedCapacity}};
        if (profile.rationPolicy == BaseRationPolicy::Conserve)
            payload["base_population"]["ration_policy"] = "conserve";
        if (schemaVersion >= 16)
        {
            payload["base_population"]["injured_residents"] =
                profile.basePopulation.injuredResidents;
        }
        if (schemaVersion >= 19)
        {
            payload["base_population"]["profession_residents"] =
                baseProfessionCountsValue(
                    profile.basePopulation.professionResidents);
            payload["base_population"]["injured_by_profession"] =
                baseProfessionCountsValue(
                    profile.basePopulation.injuredByProfession);
        }
    }
    if (schemaVersion >= 14)
    {
        payload["base_construction"] = {
            {"material_units", profile.baseConstruction.materialUnits},
            {"dormitory_level", profile.baseConstruction.dormitoryLevel}};
        if (schemaVersion >= 19)
        {
            payload["base_construction"]["workshop_level"] =
                profile.baseConstruction.workshopLevel;
            payload["base_construction"]["medical_level"] =
                profile.baseConstruction.medicalLevel;
        }
        if (schemaVersion >= 30)
        {
            appendFacilityState(
                payload["base_construction"],
                profile.baseConstruction);
        }
        if (profile.baseConstruction.activeProject.has_value())
        {
            const ActiveBaseConstructionProject &project =
                *profile.baseConstruction.activeProject;
            payload["base_construction"]["active_project"] = {
                {"definition_id", project.definitionId.value()},
                {"locked_material_units", project.lockedMaterialUnits},
                {"committed_workers", project.committedWorkers},
                {"started_world_minute", project.startedWorldMinute},
                {"completion_world_minute", project.completionWorldMinute}};
        }
        else
        {
            payload["base_construction"]["active_project"] = nullptr;
        }
    }
    if (schemaVersion >= 40)
    {
        Json sites = Json::array();
        for (const auto &[siteDefinitionId, placements] :
             profile.baseFacilityLayout.placements)
        {
            Json facilities = Json::array();
            for (const auto &[facilityDefinitionId, normalizedCenter] :
                 placements)
            {
                facilities.push_back({
                    {"definition_id", facilityDefinitionId.value()},
                    {"normalized_x", normalizedCenter.x},
                    {"normalized_y", normalizedCenter.y}});
            }
            sites.push_back({
                {"site_definition_id", siteDefinitionId.value()},
                {"facilities", std::move(facilities)}});
        }
        payload["base_facility_layout"] = {
            {"sites", std::move(sites)}};
    }
    if (schemaVersion >= 15)
    {
        Json assignments = Json::array();
        for (const auto &[definitionId, category] :
             profile.baseSupplyPolicy.assignments)
        {
            assignments.push_back({
                {"item_definition_id", definitionId.value()},
                {"category", baseSupplyCategoryName(category)}});
        }
        payload["base_supply_policy"] = {
            {"assignments", std::move(assignments)}};
    }
    if (schemaVersion >= 16)
    {
        if (profile.residentMedical.activeTreatment.has_value())
        {
            const ActiveResidentTreatment &treatment =
                *profile.residentMedical.activeTreatment;
            payload["resident_medical"] = {
                {"active_treatment", {
                    {"job_id", treatment.jobId},
                    {"started_world_minute", treatment.startedWorldMinute},
                    {"completion_world_minute",
                     treatment.completionWorldMinute},
                     {"consumed_contribution",
                      treatment.consumedContribution}}}};
            if (schemaVersion >= 19)
            {
                Json &value = payload["resident_medical"]["active_treatment"];
                value["patient_profession"] =
                    baseResidentProfessionValue(treatment.patientProfession);
                value["worker_profession"] =
                    baseResidentProfessionValue(treatment.workerProfession);
            }
            if (treatment.emergencyPowerBonusMinutes)
                payload["resident_medical"]["active_treatment"]["emergency_power_bonus_minutes"] =
                    treatment.emergencyPowerBonusMinutes;
            if (treatment.usesMedicalReserve)
                payload["resident_medical"]["active_treatment"]["uses_medical_reserve"] = true;
        }
        else
        {
            payload["resident_medical"] = {
                {"active_treatment", nullptr}};
        }
    }
    if (profile.residentMedicalReservePolicy != ResidentMedicalReservePolicy{})
    {
        Json priority = Json::array();
        for (const auto profession : profile.residentMedicalReservePolicy.professionPriority)
            priority.push_back(baseResidentProfessionValue(profession));
        payload["resident_medical_reserve_policy"] = {
            {"automatic_admission", profile.residentMedicalReservePolicy.automaticAdmission},
            {"profession_priority", std::move(priority)}};
    }
    if (schemaVersion >= 17)
    {
        if (profile.baseManufacturing.activeOrder.has_value())
        {
            const BaseManufacturingOrder &order =
                *profile.baseManufacturing.activeOrder;
            payload["base_manufacturing"] = {
                {"active_order", {
                    {"job_id", order.jobId},
                    {"recipe_definition_id",
                     order.recipeDefinitionId.value()},
                     {"committed_workers", order.committedWorkers},
                    {"started_world_minute", order.startedWorldMinute},
                    {"completion_world_minute", order.completionWorldMinute},
                    {"input_asset_ids", order.inputAssetIds},
                    {"output_asset_id", order.outputAssetId},
                     {"output_ready", order.outputReady}}}};
            if (schemaVersion >= 19)
            {
                payload["base_manufacturing"]["active_order"]
                    ["worker_profession"] =
                        baseResidentProfessionValue(order.workerProfession);
            }
            if (order.emergencyPowerBonusMinutes)
                payload["base_manufacturing"]["active_order"]["emergency_power_bonus_minutes"] =
                    order.emergencyPowerBonusMinutes;
            if (order.expediteMinutesSaved)
                payload["base_manufacturing"]["active_order"]["expedite_minutes_saved"] = order.expediteMinutesSaved;
        }
        else
        {
            payload["base_manufacturing"] = {{"active_order", nullptr}};
        }
        if (armorContract)
        {
            payload["base_manufacturing"]["armor_repair_recipe_unlocked"] =
                profile.baseManufacturing.armorRepairRecipeUnlocked;
        }
    }
    if (schemaVersion >= 74)
    {
        payload["fire_support_replacement"] = nullptr;
        if (profile.fireSupportReplacement)
            payload["fire_support_replacement"] = {
                {"death_settlement_id", profile.fireSupportReplacement->deathSettlementId},
                {"ready_world_minute", profile.fireSupportReplacement->readyWorldMinute}};
    }
    if (schemaVersion >= 73)
    {
        payload["night_rendezvous_unlocked"] = profile.nightRendezvousUnlocked;
        payload["active_engineering_training"] = nullptr;
        if (profile.activeEngineeringTraining)
        {
            const auto &training = *profile.activeEngineeringTraining;
            payload["active_engineering_training"] = {
                {"job_id", training.jobId},
                {"remaining_minutes", training.remainingMinutes},
                {"updated_through_world_minute", training.updatedThroughWorldMinute},
                {"input_asset_ids", training.inputAssetIds}};
        }
    }
    if (profile.emergencyPower)
        payload["emergency_power"] = emergencyPowerValue(*profile.emergencyPower);
    if (schemaVersion >= 18)
    {
        payload["base_morale"] = baseMoraleValue(profile.baseMorale);
        payload["base_community_event"] = baseCommunityEventValue(
            profile.baseCommunityEvent);
    }
    if (schemaVersion >= 19)
    {
        payload["base_workforce"] = {
            {"workshop_worker", optionalProfessionValue(
                profile.baseWorkforce.workshopWorker)},
            {"medical_worker", optionalProfessionValue(
                profile.baseWorkforce.medicalWorker)}};
    }
    if (schemaVersion >= 20)
    {
        payload["raid_intelligence_archive"] = Json::array();
        for (const auto &[mapId, counts] : profile.raidIntelligence.counts)
        {
            payload["raid_intelligence_archive"].push_back({
                {"map_definition_id", mapId.value()},
                {"transport", counts[raidIntelligenceCategoryIndex(
                    RaidIntelligenceCategory::Transport)]},
                {"resource", counts[raidIntelligenceCategoryIndex(
                    RaidIntelligenceCategory::Resource)]},
                {"enemy", counts[raidIntelligenceCategoryIndex(
                    RaidIntelligenceCategory::Enemy)]}});
        }
    }
    if (schemaVersion >= 23)
    {
        payload["raid_interior_intelligence"] = Json::array();
        for (const RaidSpaceDefinitionId &interiorId :
             profile.raidInteriorIntelligence.knownLayouts)
        {
            payload["raid_interior_intelligence"].push_back(
                interiorId.value());
        }
    }
    if (schemaVersion >= 24)
    {
        payload["lost_raid_records"] = Json::array();
        for (const auto &[recordId, record] : profile.lostRaidRecords)
        {
            static_cast<void>(recordId);
            payload["lost_raid_records"].push_back({
                {"record_id", record.recordId},
                {"raid_id", record.raidId},
                {"settlement_id", record.settlementId},
                {"map_definition_id", record.mapDefinitionId.value()},
                {"difficulty", record.difficulty},
                {"outcome", raidOutcomeName(record.outcome)},
                {"created_world_minute", record.createdWorldMinute},
                {"subsequent_raid_settlement_count",
                 record.subsequentRaidSettlementCount}});
            writeLostRecordKind(payload["lost_raid_records"].back(), record, schemaVersion);
        }
    }
    if (schemaVersion >= 27)
    {
        payload["regional_operations"] =
            regionalOperationsValue(
                profile.regionalOperations,
                schemaVersion >= 28,
                schemaVersion >= 29,
                schemaVersion >= 30,
                schemaVersion >= 31);
    }
    else
    {
        bool hasUnrepresentableRegionalState =
            profile.regionalOperations.activeBaseNodeId !=
                RegionNodeDefinitionId{
                    "region_node.base.greyline_yard"};
        for (const auto &[outpostId, outpost] :
             profile.regionalOperations.outposts)
        {
            static_cast<void>(outpostId);
            hasUnrepresentableRegionalState =
                hasUnrepresentableRegionalState || outpost.established ||
                outpost.disrupted ||
                std::any_of(
                    outpost.assignedStaff.begin(),
                    outpost.assignedStaff.end(),
                    [](std::uint32_t count) { return count != 0U; });
        }
        if (hasUnrepresentableRegionalState)
        {
            throw std::invalid_argument{
                "legacy schema cannot represent regional operations"};
        }
    }
    if (schemaVersion >= 32)
    {
        payload["base_siege"] = baseSiegeValue(profile.baseSiege, schemaVersion);
    }
    if (schemaVersion >= 47)
        payload["base_fortifications"] = baseFortificationsJson(profile.baseFortifications);
    else if (!profile.baseFortifications.instances.empty() || profile.baseFortifications.nextInstanceId != 1)
        throw std::invalid_argument("Fortification ownership cannot be written to a legacy schema");
    if (schemaVersion >= 48)
        payload["base_defense_warning"] = profile.baseDefenseWarning
            ? Json{{"event_id", profile.baseDefenseWarning->eventId},
                   {"layout", profile.baseDefenseWarning->layout
                       ? baseDefenseValueForSchema(*profile.baseDefenseWarning->layout, schemaVersion) : Json(nullptr)}}
            : Json(nullptr);
    else if (profile.baseDefenseWarning || (profile.activeBaseDefense &&
             profile.activeBaseDefense->rulesVersion != kBaseDefenseRulesVersion))
        throw std::invalid_argument("Frozen defense warning requires schema 48");
    if(schemaVersion<54 && profile.activeBaseDefense && profile.activeBaseDefense->meleeRecoverySeconds>0)
        throw std::invalid_argument("melee checkpoint requires schema 54");
    if (schemaVersion >= 46)
        payload["active_base_defense"] = profile.activeBaseDefense
            ? baseDefenseValueForSchema(*profile.activeBaseDefense, schemaVersion) : Json(nullptr);
    else if (profile.activeBaseDefense)
        throw std::runtime_error("Active Base defense cannot be written to an older schema");
    if (schemaVersion >= 45)
    {
        Json plots = Json::array();
        for (const auto &[region, plot] : profile.homeFounding.plots)
            plots.push_back({{"region", region.value()}, {"plot", plot}});
        payload["home_founding"] = {{"established", profile.homeFounding.established},
            {"hints_dismissed", profile.homeFounding.hintsDismissed}, {"plots", plots},
            {"layout_version", profile.homeFounding.layoutVersion}};
        if (profile.homeFounding.layoutVersion==kFixedHomeTownLayout) {
            const auto &t=profile.homeFounding.town;
            Json rosters=Json::object();
            for (const auto &[room,enemies]:t.roomEnemies) {
                auto &records=rosters[room]=Json::array();
                for (const auto &enemy:enemies)
                    records.push_back({{"id",enemy.localId},{"x",enemy.position.x},{"y",enemy.position.y},{"hp",enemy.health}});
            }
            payload["home_founding"]["town"]={{"room",t.roomId},{"has_position",t.hasPlayerPosition},
                {"player_x",t.playerPosition.x},{"player_y",t.playerPosition.y},{"opened_doors",t.openedDoors},
                {"room_enemies",std::move(rosters)},{"depleted",t.depletedRooms},{"returned_food",t.returnedFood},
                {"freight_room_restored",t.freightRoomRestored},{"device_repaired",t.deviceRepaired},{"device_x",t.devicePosition.x},{"device_y",t.devicePosition.y},
                {"clearance_seconds",t.clearanceSeconds}};
        }
    }
    else if (profile.homeFounding != HomeFoundingState{})
        throw std::invalid_argument{"legacy schema cannot represent Home founding"};
    if (schemaVersion >= 42)
    {
        Json sites = Json::array();
        for (const auto &[siteId, snapshot] : profile.homePerimeter.sites)
        {
            Json enemies = Json::array();
            for (const HomePerimeterEnemySnapshot &enemy : snapshot.enemies)
            {
                enemies.push_back({
                    {"local_id", enemy.localId},
                    {"spawn_x", enemy.spawnPosition.x},
                    {"spawn_y", enemy.spawnPosition.y},
                    {"position_x", enemy.position.x},
                    {"position_y", enemy.position.y},
                    {"size_x", enemy.size.x},
                    {"size_y", enemy.size.y},
                    {"maximum_health", enemy.maximumHealth},
                    {"health", enemy.health}});
            }
            sites.push_back({
                {"site_definition_id", siteId.value()},
                {"cycle_index", snapshot.cycleIndex},
                {"seed", snapshot.seed},
                {"enemies", std::move(enemies)},
                {"loot_asset_ids", snapshot.lootAssetIds}});
        }
        Json committedResults = Json::array();
        for (const std::string &resultId :
             profile.homePerimeter.committedResults)
            committedResults.push_back(resultId);
        Json active = nullptr;
        if (profile.homePerimeter.activeOuting.has_value())
        {
            active = {
                {"outing_id", profile.homePerimeter.activeOuting->outingId},
                {"site_definition_id",
                 profile.homePerimeter.activeOuting->baseSiteDefinitionId.value()},
                {"cycle_index",
                 profile.homePerimeter.activeOuting->cycleIndex}};
        }
        payload["home_perimeter"] = {
            {"sites", std::move(sites)},
            {"active_outing", std::move(active)},
            {"committed_results", std::move(committedResults)}};
    }
    else if (!profile.homePerimeter.sites.empty() ||
             profile.homePerimeter.activeOuting.has_value() ||
             !profile.homePerimeter.committedResults.empty())
    {
        throw std::invalid_argument{
            "legacy schema cannot represent Home perimeter state"};
    }
    if (schemaVersion >= 25)
    {
        payload["next_recovery_task_id"] = profile.nextRecoveryTaskId;
        if (profile.recoveryTask.has_value())
        {
            const RecoveryTask &task = *profile.recoveryTask;
            payload["recovery_task"] = {
                {"task_id", task.taskId},
                {"record_id", task.sourceRecord.recordId},
                {"raid_id", task.sourceRecord.raidId},
                {"settlement_id", task.sourceRecord.settlementId},
                {"map_definition_id",
                 task.sourceRecord.mapDefinitionId.value()},
                {"difficulty", task.sourceRecord.difficulty},
                {"outcome", raidOutcomeName(task.sourceRecord.outcome)},
                {"created_world_minute",
                 task.sourceRecord.createdWorldMinute},
                {"subsequent_raid_settlement_count",
                 task.sourceRecord.subsequentRaidSettlementCount},
                {"paid_currency", task.paidCurrency},
                {"started_world_minute", task.startedWorldMinute},
                {"completion_world_minute", task.completionWorldMinute},
                {"ready_for_collection", task.readyForCollection},
                {"recovered_asset_ids", task.recoveredAssetIds}};
            writeLostRecordKind(payload["recovery_task"], task.sourceRecord, schemaVersion);
        }
        else
        {
            payload["recovery_task"] = nullptr;
        }
    }
    if (schemaVersion >= 10)
    {
        payload["next_base_service_job_id"] =
            profile.nextBaseServiceJobId;
        if (profile.gunsmithMaintenanceJob.has_value())
        {
            const GunsmithMaintenanceJob &job =
                *profile.gunsmithMaintenanceJob;
            payload["gunsmith_maintenance_job"] = {
                {"job_id", job.jobId},
                {"weapon_asset_id", job.weaponAssetId},
                {"return_origin", {
                    {"x", job.returnOrigin.x},
                    {"y", job.returnOrigin.y}}},
                {"started_world_minute", job.startedWorldMinute},
                {"completion_world_minute", job.completionWorldMinute},
                {"paid_currency", job.paidCurrency},
                {"target_factory_durability_centi",
                 job.targetFactoryDurabilityCenti}};
        }
        else
        {
            payload["gunsmith_maintenance_job"] = nullptr;
        }
    }
    payload["committed_settlements"] = Json::array();
    for (const std::string &settlement : profile.committedSettlements)
    {
        payload["committed_settlements"].push_back(settlement);
    }
    if (schemaVersion >= 13)
    {
        payload["committed_rescues"] = Json::array();
        for (const RescueDefinitionId &rescue : profile.committedRescues)
        {
            payload["committed_rescues"].push_back(rescue.value());
        }
    }

    if (profile.pendingRaid.has_value())
    {
        const PendingRaidSnapshot &raid = *profile.pendingRaid;
        if (schemaVersion < 26 && raid.selfRecovery.has_value())
        {
            throw std::invalid_argument{
                "legacy schema cannot represent Raid self-recovery"};
        }
        if (schemaVersion < 28 && raid.outpostRestoration.has_value())
        {
            throw std::invalid_argument{
                "legacy schema cannot represent outpost restoration"};
        }
        if (schemaVersion < 29 && raid.baseSiteClearance.has_value())
        {
            throw std::invalid_argument{
                "legacy schema cannot represent Base site clearance"};
        }
        if (schemaVersion < 33 && raid.basePerimeterSweep.has_value())
        {
            throw std::invalid_argument{
                "legacy schema cannot represent Base perimeter sweep"};
        }
        if (schemaVersion < 38 && raid.highRiskCrisis.has_value())
        {
            throw std::invalid_argument{
                "legacy schema cannot represent a frozen high-risk crisis"};
        }
        Json enemies = Json::array();
        if (schemaVersion < 37 && !raid.encounterGroups.empty())
        {
            throw std::invalid_argument{
                "legacy schema cannot represent Raid encounter groups"};
        }
        for (const RaidEnemySnapshot &enemy : raid.enemies)
        {
            if (schemaVersion < 72 && isLowLungeEnemyVariant(enemy.variant))
                throw std::invalid_argument("hospital low-lunge enemy requires schema 72 and content 90");
            Json enemyValue{
                {"position", vectorValue(enemy.position)},
                {"size", vectorValue(enemy.size)},
                {"maximum_health", enemy.maximumHealth}};
            if (schemaVersion >= 22)
            {
                enemyValue["space_id"] = enemy.spaceId.value();
            }
            if (schemaVersion >= 37)
            {
                enemyValue["encounter_group_instance_id"] =
                    enemy.encounterGroupInstanceId;
            }
            if (schemaVersion >= 52) enemyValue["source_enemy_id"] = enemy.sourceEnemyId;
            else if (!enemy.sourceEnemyId.empty()) throw std::invalid_argument("corpse enemy source requires schema 52");
            if (enemy.torsoArmor) {
                if (schemaVersion < 50) throw std::invalid_argument("enemy armor requires schema 50");
                enemyValue["torso_armor"] = {enemy.torsoArmor->protectionRequirement, enemy.torsoArmor->durability, enemy.torsoArmor->durabilityLossBasisPoints};
            }
            if (schemaVersion >= 58)
            {
                if (raid.rulesVersion == kRaidRunnerRulesVersion && !enemy.variant)
                    throw std::invalid_argument("runner Raid is missing a frozen enemy variant");
                if (raid.rulesVersion != kRaidRunnerRulesVersion && enemy.variant &&
                    !isLowLungeEnemyVariant(enemy.variant))
                    throw std::invalid_argument("legacy Raid cannot acquire enemy variants");
                enemyValue["variant"] = enemy.variant ? enemyVariantSnapshotJson(*enemy.variant) : Json(nullptr);
            }
            enemies.push_back(std::move(enemyValue));
        }
        Json encounterGroups = Json::array();
        if (schemaVersion >= 37)
        {
            for (const RaidEncounterGroupSnapshot &group :
                 raid.encounterGroups)
            {
                Json patrolPoints = Json::array();
                for (Vec2 point : group.patrolPoints)
                    patrolPoints.push_back(vectorValue(point));
                encounterGroups.push_back({
                    {"instance_id", group.instanceId},
                    {"definition_id", group.definitionId},
                    {"kind", static_cast<std::uint32_t>(group.kind)},
                    {"space_id", group.spaceId.value()},
                    {"home_position", vectorValue(group.homePosition)},
                    {"patrol_points", std::move(patrolPoints)},
                    {"member_enemy_indices", group.memberEnemyIndices},
                    {"activation_distance", group.activationDistance}});
            }
        }
        Json loot = Json::array();
        for (const RaidLootSnapshot &entry : raid.loot)
        {
            if (schemaVersion < 72 && entry.definitionId == kRaidFieldSplintId)
                throw std::invalid_argument("frozen field splint requires schema 72 and content 90");
            if (!fuelContract && entry.definitionId == kRaidFuelCanId)
                throw std::invalid_argument("frozen fuel Loot requires schema 63 and compatible content");
            if (!armorContract && entry.definitionId == kArmorRepairBlueprintId)
                throw std::invalid_argument("frozen armor repair blueprint requires schema 64 and compatible content");
            if (!illuminationContract && entry.definitionId == kThrownIlluminationItemId)
                throw std::invalid_argument("frozen field flare requires schema 65 and content 81");
            Json lootEntry{
                {"asset_id", entry.assetId},
                {"slot_index", entry.slotIndex},
                {"position", vectorValue(entry.position)},
                {"requires_high_risk", entry.requiresHighRisk}};
            if (schemaVersion >= 7)
            {
                lootEntry["definition_id"] = entry.definitionId.value();
                lootEntry["quantity"] = entry.quantity;
                lootEntry["collected"] = entry.collected;
            }
            if (schemaVersion >= 22)
            {
                lootEntry["space_id"] = entry.spaceId.value();
            }
            if (schemaVersion >= 36)
            {
                lootEntry["resource_point_instance_id"] =
                    entry.resourcePointInstanceId;
                lootEntry["resource_point_slot_index"] =
                    entry.resourcePointSlotIndex;
            }
            if (schemaVersion >= 52) lootEntry["corpse_container_asset_id"] = entry.corpseContainerAssetId;
            else if (entry.corpseContainerAssetId) throw std::invalid_argument("corpse Loot origin requires schema 52");
            if (schemaVersion >= 51) lootEntry["scene_container_asset_id"] = entry.sceneContainerAssetId;
            else if (entry.sceneContainerAssetId) throw std::invalid_argument("scene Loot origin requires schema 51");
            loot.push_back(std::move(lootEntry));
        }
        payload["pending_raid"] = {
            {"raid_id", raid.raidId},
            {"settlement_id", raid.settlementId},
            {"rules_version", raid.rulesVersion},
            {"map_definition_id", raid.mapDefinitionId.value()},
            {"seed", raid.seed},
            {"spawn_extraction_pair_id", raid.spawnExtractionPairId},
            {"enemy_deployment_id", raid.enemyDeploymentId.value()},
            {"player_spawn", vectorValue(raid.playerSpawn)},
            {"extraction_point", {
                {"position", vectorValue(raid.extractionPoint.position)},
                {"size", vectorValue(raid.extractionPoint.size)}}},
            {"enemies", std::move(enemies)},
            {"encounter_groups", std::move(encounterGroups)},
            {"loot", std::move(loot)},
            {"carried_root_asset_ids", raid.carriedRootAssetIds},
            {"starting_health", raid.startingHealth}};
        if (raid.backpackRecoveryEnabled)
            payload["pending_raid"]["backpack_recovery_enabled"] = true;
        if (raid.freightBreachEnabled)
            payload["pending_raid"]["freight_breach_enabled"] = true;
        if (raid.hospitalMedicalReserveEnabled)
            payload["pending_raid"]["hospital_medical_reserve_enabled"] = true;
        if (raid.fieldClueCache)
        {
            auto &cache = payload["pending_raid"]["field_clue_cache"];
            cache["reward_asset_id"] = raid.fieldClueCache->rewardAssetId;
            if (raid.fieldClueCache->decodedDocumentId)
                cache["decoded_document_id"] = *raid.fieldClueCache->decodedDocumentId;
        }
        if (raid.fieldIntelligenceTrade)
        {
            const auto &trade = *raid.fieldIntelligenceTrade;
            payload["pending_raid"]["field_intelligence_trade"] = {
                {"position", vectorValue(trade.position)},
                {"extra_category", trade.extraCategory == RaidIntelligenceCategory::Resource ? "resource" : "enemy"},
                {"balance", trade.balance},
                {"file_sold", trade.fileSold},
                {"frontier_transport_purchased", trade.frontierTransportPurchased},
                {"transport_purchased", trade.transportPurchased},
                {"extra_purchased", trade.extraPurchased}};
            if (trade.hasBarteredOffer())
                payload["pending_raid"]["field_intelligence_trade"]["bartered"] = trade.bartered;
        }
        if (raid.hospitalNightVisionLoot)
        {
            if (schemaVersion < 61)
                throw std::invalid_argument("hospital night vision Loot requires schema 61");
            payload["pending_raid"]["hospital_night_vision_loot"] = true;
        }
        if (raid.freightKeyLootSlotId)
            payload["pending_raid"]["freight_key_loot_slot_id"] = *raid.freightKeyLootSlotId;
        if (raid.sealedFreightCrate)
            payload["pending_raid"]["sealed_freight_crate"] = {
                {"container_asset_id", raid.sealedFreightCrate->containerAssetId},
                {"unlocked", raid.sealedFreightCrate->unlocked}};
        if (raid.fuelExtractionLootAssetId)
            payload["pending_raid"]["fuel_extraction_loot_asset_id"] = *raid.fuelExtractionLootAssetId;
        if (schemaVersion >= 57)
        {
            Json credential = nullptr;
            if (raid.credentialExtraction)
            {
                const auto &snapshot = *raid.credentialExtraction;
                const auto &definition = snapshot.definition;
                credential = {
                    {"rules_version", snapshot.rulesVersion},
                    {"unlocked_at_deploy", snapshot.unlockedAtDeploy},
                    {"investigation_completed", snapshot.investigationCompleted},
                    {"permission_id", definition.permissionId.value()},
                    {"investigation_point_id", definition.investigationPointId},
                    {"investigation_space_id", definition.investigationSpaceId.value()},
                    {"investigation_point", vectorValue(definition.investigationPoint)},
                    {"investigation_radius", definition.investigationRadius},
                    {"investigation_duration_seconds", definition.investigationDurationSeconds},
                    {"extraction_point", {{"position", vectorValue(definition.extractionPoint.position)},
                                           {"size", vectorValue(definition.extractionPoint.size)}}},
                    {"extraction_duration_seconds", definition.extractionDurationSeconds}};
            }
            payload["pending_raid"]["credential_extraction"] = std::move(credential);
        }
        if (raid.startingAssets && schemaVersion < 51) throw std::invalid_argument("scene rollback requires schema 51");
        if (schemaVersion >= 51)
            payload["pending_raid"]["starting_assets"] = raid.startingAssets
                ? Json{{"next_asset_id", raid.startingAssets->nextAssetId()},
                       {"assets", assetRegistryValue(*raid.startingAssets, schemaVersion,
                            freightContract, fuelContract, armorContract, illuminationContract, false)}} : Json(nullptr);
        if (schemaVersion >= 4)
        {
            payload["pending_raid"]["starting_medical_status"] = {
                {"bleeding", static_cast<std::uint32_t>(
                    raid.startingMedicalStatus.bleeding)},
                {"light_bleeding_remaining_ms",
                    raid.startingMedicalStatus.lightBleedingRemainingMs},
                {"bleeding_damage_remaining_ms",
                    raid.startingMedicalStatus.bleedingDamageRemainingMs},
                {"painkiller_remaining_ms",
                    raid.startingMedicalStatus.painkillerRemainingMs},
                {"pain_scream_remaining_ms",
                    raid.startingMedicalStatus.painScreamRemainingMs}};
            if (schemaVersion >= 72)
                payload["pending_raid"]["starting_medical_status"]["leg_fractured"] =
                    raid.startingMedicalStatus.legFractured;
        }
        if (schemaVersion >= 20)
        {
            payload["pending_raid"]["intelligence"] = {
                {"transport", raid.intelligence.has(
                    RaidIntelligenceCategory::Transport)},
                {"resource", raid.intelligence.has(
                    RaidIntelligenceCategory::Resource)},
                {"enemy", raid.intelligence.has(
                    RaidIntelligenceCategory::Enemy)}};
        }
        if (schemaVersion >= 21)
        {
            Json blockers = Json::array();
            for (const ContentRect &blocker :
                 raid.spatialLayout.ballisticBlockers)
            {
                blockers.push_back({
                    {"position", vectorValue(blocker.position)},
                    {"size", vectorValue(blocker.size)}});
            }
            payload["pending_raid"]["spatial_layout"] = {
                {"ballistic_blockers", std::move(blockers)},
                {"generation_attempt",
                 raid.spatialLayout.generationAttempt},
                {"layout_hash", raid.spatialLayout.layoutHash},
                {"used_fallback", raid.spatialLayout.usedFallback}};
            if (schemaVersion >= 34)
            {
                if (raid.outdoorSurfacesV1)
                    payload["pending_raid"]["spatial_layout"]["outdoor_surface_art"] = 1;
                if (!raid.spatialLayout.roadNetwork.empty())
                {
                    Json segments = Json::array();
                    for (const auto &s : raid.spatialLayout.roadNetwork)
                        segments.push_back({s.x1, s.y1, s.x2, s.y2, static_cast<unsigned>(s.kind)});
                    payload["pending_raid"]["spatial_layout"]["road_network_v1"] =
                        std::move(segments);
                }
                Json roads = Json::array();
                for (const RaidOutdoorRoadCell &cell :
                     raid.spatialLayout.roadCells)
                {
                    roads.push_back({
                        {"column", cell.column},
                        {"row", cell.row},
                        {"kind", static_cast<std::uint32_t>(cell.kind)}});
                }
                payload["pending_raid"]["spatial_layout"]
                    ["layout_version"] = raid.spatialLayout.layoutVersion;
                payload["pending_raid"]["spatial_layout"]
                    ["road_cells"] = std::move(roads);
                payload["pending_raid"]["spatial_layout"]
                    ["fallback_reason"] = static_cast<std::uint32_t>(
                        raid.spatialLayout.fallbackReason);
            }
            if (schemaVersion >= 35)
            {
                Json districts = Json::array();
                for (const RaidDistrictSnapshot &district :
                     raid.spatialLayout.districts)
                {
                    Json cells = Json::array();
                    for (const RaidGridSpan &cell : district.cells)
                    {
                        cells.push_back({
                            {"row", cell.row},
                            {"first_column", cell.firstColumn},
                            {"length", cell.length}});
                    }
                    districts.push_back({
                        {"instance_id", district.instanceId},
                        {"definition_id", district.definitionId},
                        {"display_name", district.displayName},
                        {"kind", static_cast<std::uint32_t>(district.kind)},
                        {"cells", std::move(cells)},
                        {"label_position", vectorValue(
                            district.labelPosition)}});
                }
                Json terrain = Json::array();
                for (const RaidTerrainSpan &span :
                     raid.spatialLayout.terrainSpans)
                {
                    terrain.push_back({
                        {"row", span.row},
                        {"first_column", span.firstColumn},
                        {"length", span.length},
                        {"kind", static_cast<std::uint32_t>(span.kind)}});
                }
                Json props = Json::array();
                for (const RaidOutdoorPropSnapshot &prop :
                     raid.spatialLayout.props)
                {
                    props.push_back({
                        {"instance_id", prop.instanceId},
                        {"kind", static_cast<std::uint32_t>(prop.kind)},
                        {"state", static_cast<std::uint32_t>(prop.state)},
                        {"bounds", {
                            {"position", vectorValue(prop.bounds.position)},
                            {"size", vectorValue(prop.bounds.size)}}},
                        {"quarter_turns", prop.quarterTurns},
                        {"collidable", prop.collidable}});
                }
                Json anchors = Json::array();
                for (const RaidAnchorPlacementSnapshot &anchor :
                     raid.spatialLayout.anchorPlacements)
                {
                    anchors.push_back({
                        {"id", anchor.id},
                        {"kind", static_cast<std::uint32_t>(anchor.kind)},
                        {"bounds", {
                            {"position", vectorValue(anchor.bounds.position)},
                            {"size", vectorValue(anchor.bounds.size)}}},
                        {"district_instance_id",
                         anchor.districtInstanceId}});
                }
                Json landmarks = Json::array();
                for (const RaidLandmarkPlacementSnapshot &landmark :
                     raid.spatialLayout.landmarks)
                {
                    Json structures = Json::array();
                    for (ContentRect structure : landmark.structures)
                    {
                        structures.push_back({
                            {"position", vectorValue(structure.position)},
                            {"size", vectorValue(structure.size)}});
                    }
                    Json sockets = Json::array();
                    for (Vec2 socket : landmark.roadSockets)
                        sockets.push_back(vectorValue(socket));
                    landmarks.push_back({
                        {"definition_id", landmark.definitionId},
                        {"display_name", landmark.displayName},
                        {"bounds", {
                            {"position", vectorValue(landmark.bounds.position)},
                            {"size", vectorValue(landmark.bounds.size)}}},
                        {"district_instance_id",
                         landmark.districtInstanceId},
                        {"structures", std::move(structures)},
                        {"road_sockets", std::move(sockets)}});
                }
                Json &layout = payload["pending_raid"]["spatial_layout"];
                layout["districts"] = std::move(districts);
                layout["terrain_spans"] = std::move(terrain);
                layout["props"] = std::move(props);
                layout["anchor_placements"] = std::move(anchors);
                layout["landmarks"] = std::move(landmarks);
                if (schemaVersion >= 36)
                {
                    Json resourcePoints = Json::array();
                    for (const RaidResourcePointSnapshot &resourcePoint :
                         raid.spatialLayout.resourcePoints)
                    {
                        resourcePoints.push_back({
                            {"instance_id", resourcePoint.instanceId},
                            {"definition_id", resourcePoint.definitionId},
                            {"display_name", resourcePoint.displayName},
                            {"kind", static_cast<std::uint32_t>(
                                resourcePoint.kind)},
                            {"loot_table_id",
                             resourcePoint.lootTableId.value()},
                            {"risk_tier", resourcePoint.riskTier},
                            {"capacity", resourcePoint.capacity},
                            {"bounds", {
                                {"position", vectorValue(
                                    resourcePoint.bounds.position)},
                                {"size", vectorValue(
                                    resourcePoint.bounds.size)}}},
                            {"district_instance_id",
                             resourcePoint.districtInstanceId},
                            {"landmark_definition_id",
                             resourcePoint.landmarkDefinitionId}});
                    }
                    layout["resource_points"] = std::move(resourcePoints);
                }
            }
        }
        if (schemaVersion >= 38)
        {
            if (raid.highRiskCrisis.has_value())
            {
                const RaidHighRiskCrisisSnapshot &crisis =
                    *raid.highRiskCrisis;
                Json pressureSpawns = Json::array();
                for (const RaidHighRiskPressureSpawnSnapshot &spawn :
                     crisis.pressureSpawns)
                {
                    pressureSpawns.push_back({
                        {"anchor_id", spawn.anchorId},
                        {"position", vectorValue(spawn.position)},
                        {"size", vectorValue(spawn.size)},
                        {"maximum_health", spawn.maximumHealth}});
                }
                payload["pending_raid"]["high_risk_crisis"] = {
                    {"definition_id", crisis.definitionId},
                    {"display_name", crisis.displayName},
                    {"warning", crisis.warning},
                    {"district_instance_id", crisis.districtInstanceId},
                    {"resource_point_instance_id",
                     crisis.resourcePointInstanceId},
                    {"focus_area", {
                        {"position", vectorValue(crisis.focusArea.position)},
                        {"size", vectorValue(crisis.focusArea.size)}}},
                    {"initial_wave_delay_seconds",
                     crisis.initialWaveDelaySeconds},
                    {"wave_interval_seconds", crisis.waveIntervalSeconds},
                    {"wave_size", crisis.waveSize},
                    {"active_enemy_cap", crisis.activeEnemyCap},
                    {"advanced_loot_table_id",
                     crisis.advancedLootTableId.value()},
                    {"pressure_spawns", std::move(pressureSpawns)}};
                if (const auto &blockade = crisis.roadBlockade)
                {
                    payload["pending_raid"]["high_risk_crisis"]["road_blockade"] = {
                        {"bounds", {
                            {"position", vectorValue(blockade->bounds.position)},
                            {"size", vectorValue(blockade->bounds.size)}}},
                        {"route_entry", vectorValue(blockade->routeEntry)},
                        {"route_exit", vectorValue(blockade->routeExit)},
                        {"detour_corners", Json::array({vectorValue(blockade->detourCorners[0]),
                                                       vectorValue(blockade->detourCorners[1])})},
                        {"detour_extra_distance", blockade->detourExtraDistance}};
                }
            }
            else
            {
                payload["pending_raid"]["high_risk_crisis"] = nullptr;
            }
        }
        if (schemaVersion >= 22)
        {
            Json interiors = Json::array();
            for (const RaidInteriorSnapshot &interior : raid.interiors)
            {
                Json blockers = Json::array();
                for (const ContentRect &blocker : interior.ballisticBlockers)
                {
                    blockers.push_back({
                        {"position", vectorValue(blocker.position)},
                        {"size", vectorValue(blocker.size)}});
                }
                Json interiorValue{
                    {"id", interior.id.value()},
                    {"display_name", interior.displayName},
                    {"world_size", vectorValue(interior.worldSize)},
                    {"exterior_entrance", {
                        {"position", vectorValue(
                            interior.exteriorEntrance.position)},
                        {"size", vectorValue(interior.exteriorEntrance.size)}}},
                    {"exterior_return", vectorValue(interior.exteriorReturn)},
                    {"interior_spawn", vectorValue(interior.interiorSpawn)},
                    {"interior_exit", {
                        {"position", vectorValue(interior.interiorExit.position)},
                        {"size", vectorValue(interior.interiorExit.size)}}},
                    {"ballistic_blockers", std::move(blockers)}};
                if (schemaVersion >= 23)
                {
                    interiorValue["layout_known"] = interior.layoutKnown;
                }
                interiors.push_back(std::move(interiorValue));
            }
            payload["pending_raid"]["interiors"] = std::move(interiors);
        }
        if (schemaVersion >= 9)
        {
            payload["pending_raid"]["travel"] = {
                {"outbound_minutes", raid.travel.outboundMinutes},
                {"return_minutes", raid.travel.returnMinutes},
                {"failure_regroup_minutes",
                 raid.travel.failureRegroupMinutes},
                {"starting_world_clock", {
                    {"elapsed_world_minutes",
                     raid.travel.startingWorldClock.elapsedWorldMinutes}}},
                {"starting_base_resources", {
                    {"food", raid.travel.startingBaseResources.pool.food},
                    {"hygiene",
                     raid.travel.startingBaseResources.pool.hygiene},
                    {"morale",
                     raid.travel.startingBaseResources.pool.morale},
                    {"security",
                     raid.travel.startingBaseResources.pool.security},
                    {"shortfall_food",
                     raid.travel.startingBaseResources.lastShortfall.food},
                    {"shortfall_hygiene",
                     raid.travel.startingBaseResources.lastShortfall.hygiene},
                    {"shortfall_morale",
                     raid.travel.startingBaseResources.lastShortfall.morale},
                    {"shortfall_security",
                     raid.travel.startingBaseResources.lastShortfall.security},
                    {"resolved_demand_cycle_count",
                     raid.travel.startingBaseResources
                         .resolvedDemandCycleCount}}}};
            if (schemaVersion >= 11)
            {
                payload["pending_raid"]["travel"]
                    ["starting_base_priority"] = schemaVersion >= 43
                        ? basePriorityValue(
                              raid.travel.startingBasePriority, schemaVersion)
                        : legacyBasePriorityValue(
                              raid.travel.startingBasePriority);
            }
            if (schemaVersion >= 18)
            {
                payload["pending_raid"]["travel"]["starting_base_morale"] =
                    baseMoraleValue(raid.travel.startingBaseMorale);
                payload["pending_raid"]["travel"]
                    ["starting_base_community_event"] =
                        baseCommunityEventValue(
                            raid.travel.startingBaseCommunityEvent);
            }
            if (schemaVersion >= 20)
            {
                Json startingArchive = Json::array();
                for (const auto &[mapId, counts] :
                     raid.travel.startingRaidIntelligence.counts)
                {
                    startingArchive.push_back({
                        {"map_definition_id", mapId.value()},
                        {"transport", counts[raidIntelligenceCategoryIndex(
                            RaidIntelligenceCategory::Transport)]},
                        {"resource", counts[raidIntelligenceCategoryIndex(
                            RaidIntelligenceCategory::Resource)]},
                        {"enemy", counts[raidIntelligenceCategoryIndex(
                            RaidIntelligenceCategory::Enemy)]}});
                }
                payload["pending_raid"]["travel"]
                    ["starting_raid_intelligence_archive"] =
                        std::move(startingArchive);
            }
            if (schemaVersion >= 14)
            {
                Json startingConstruction{
                    {"material_units",
                     raid.travel.startingBaseConstruction.materialUnits},
                    {"dormitory_level",
                     raid.travel.startingBaseConstruction.dormitoryLevel}};
                if (schemaVersion >= 19)
                {
                    startingConstruction["workshop_level"] =
                        raid.travel.startingBaseConstruction.workshopLevel;
                    startingConstruction["medical_level"] =
                        raid.travel.startingBaseConstruction.medicalLevel;
                }
                if (schemaVersion >= 30)
                {
                    appendFacilityState(
                        startingConstruction,
                        raid.travel.startingBaseConstruction);
                }
                if (raid.travel.startingBaseConstruction.activeProject
                        .has_value())
                {
                    const ActiveBaseConstructionProject &project =
                        *raid.travel.startingBaseConstruction.activeProject;
                    startingConstruction["active_project"] = {
                        {"definition_id", project.definitionId.value()},
                        {"locked_material_units",
                         project.lockedMaterialUnits},
                        {"committed_workers", project.committedWorkers},
                        {"started_world_minute",
                         project.startedWorldMinute},
                        {"completion_world_minute",
                         project.completionWorldMinute}};
                }
                else
                {
                    startingConstruction["active_project"] = nullptr;
                }
                payload["pending_raid"]["travel"]
                    ["starting_base_construction"] =
                        std::move(startingConstruction);
                payload["pending_raid"]["travel"]
                    ["starting_bed_capacity"] =
                        raid.travel.startingBedCapacity;
                if (schemaVersion >= 19)
                {
                    payload["pending_raid"]["travel"]
                        ["starting_base_workforce"] = {
                            {"workshop_worker", optionalProfessionValue(
                                raid.travel.startingBaseWorkforce
                                    .workshopWorker)},
                            {"medical_worker", optionalProfessionValue(
                                raid.travel.startingBaseWorkforce
                                    .medicalWorker)}};
                }
                if (schemaVersion >= 16)
                {
                    payload["pending_raid"]["travel"]
                        ["starting_injured_residents"] =
                            raid.travel.startingInjuredResidents;
                    if (schemaVersion >= 19)
                    {
                        payload["pending_raid"]["travel"]
                            ["starting_injured_by_profession"] =
                                baseProfessionCountsValue(
                                    raid.travel.startingInjuredByProfession);
                    }
                    if (raid.travel.startingResidentMedical.activeTreatment
                            .has_value())
                    {
                        const ActiveResidentTreatment &treatment =
                            *raid.travel.startingResidentMedical
                                 .activeTreatment;
                        payload["pending_raid"]["travel"]
                            ["starting_resident_treatment"] = {
                                {"job_id", treatment.jobId},
                                {"started_world_minute",
                                 treatment.startedWorldMinute},
                                {"completion_world_minute",
                                 treatment.completionWorldMinute},
                                 {"consumed_contribution",
                                  treatment.consumedContribution}};
                        if (schemaVersion >= 19)
                        {
                            Json &value = payload["pending_raid"]["travel"]
                                ["starting_resident_treatment"];
                            value["patient_profession"] =
                                baseResidentProfessionValue(
                                    treatment.patientProfession);
                            value["worker_profession"] =
                                baseResidentProfessionValue(
                                    treatment.workerProfession);
                        }
                        if (treatment.emergencyPowerBonusMinutes)
                            payload["pending_raid"]["travel"]["starting_resident_treatment"]
                                ["emergency_power_bonus_minutes"] = treatment.emergencyPowerBonusMinutes;
                        if (treatment.usesMedicalReserve)
                            payload["pending_raid"]["travel"]["starting_resident_treatment"]
                                ["uses_medical_reserve"] = true;
                    }
                    else
                    {
                        payload["pending_raid"]["travel"]
                            ["starting_resident_treatment"] = nullptr;
                    }
                }
            }
        }
        if (raid.travel.startingEmergencyPower)
            payload["pending_raid"]["travel"]["starting_emergency_power"] =
                emergencyPowerValue(*raid.travel.startingEmergencyPower);
        if (raid.travel.startingManufacturingPowerBonusMinutes)
            payload["pending_raid"]["travel"]["starting_manufacturing_power_bonus_minutes"] =
                raid.travel.startingManufacturingPowerBonusMinutes;
        if (schemaVersion >= 75)
        {
            if (!raid.volatileBarrels.empty())
            {
                auto &barrels = payload["pending_raid"]["volatile_barrels"] = Json::array();
                for (const auto &barrel : raid.volatileBarrels)
                    barrels.push_back({{"id", barrel.id}, {"center", vectorValue(barrel.center)}});
            }
            auto &entries = payload["pending_raid"]["armed_scavengers"] = Json::array();
            for (const auto &scavenger : raid.armedScavengers)
            {
                Json entry{{"source_enemy_id", scavenger.sourceEnemyId},
                    {"corpse_asset_id", scavenger.corpseAssetId}, {"pistol_asset_id", scavenger.pistolAssetId},
                    {"first_magazine_id", scavenger.firstMagazineId}, {"second_magazine_id", scavenger.secondMagazineId}};
                if (scavenger.retreatPoint) entry["retreat_point"] = vectorValue(*scavenger.retreatPoint);
                if (scavenger.escaped) entry["escaped"] = true;
                entries.push_back(std::move(entry));
            }
        }
        if (schemaVersion >= 74)
        {
            auto &pending = payload["pending_raid"];
            pending["fire_support_replacement_source"] = raid.fireSupportReplacementSource
                ? Json(*raid.fireSupportReplacementSource) : Json(nullptr);
            pending["fire_support"] = nullptr;
            if (raid.fireSupport)
            {
                const auto &support = *raid.fireSupport;
                pending["fire_support"] = {{"container_asset_id", support.containerAssetId},
                    {"rifle", fireSupportLoanValue(support.rifle)},
                    {"spare_magazine", support.spareMagazine
                        ? fireSupportLoanValue(*support.spareMagazine) : Json(nullptr)}};
            }
        }
        if (schemaVersion >= 73)
        {
            payload["pending_raid"]["night_rendezvous"] = nullptr;
            if (raid.nightRendezvous)
            {
                const auto &rescue = *raid.nightRendezvous;
                payload["pending_raid"]["night_rendezvous"] = {
                    {"definition_id", rescue.definitionId.value()},
                    {"transfer_point", {
                        {"position", vectorValue(rescue.transferPoint.position)},
                        {"size", vectorValue(rescue.transferPoint.size)}}},
                    {"interaction_duration_seconds", rescue.interactionDurationSeconds},
                    {"ordinary_resident_count", rescue.ordinaryResidentCount},
                    {"injured_resident_count", rescue.injuredResidentCount},
                    {"profession", baseResidentProfessionValue(rescue.profession)},
                    {"secured", rescue.secured}};
            }
        }
        if (schemaVersion >= 13)
        {
            if (raid.rescue.has_value())
            {
                payload["pending_raid"]["rescue"] = {
                    {"definition_id", raid.rescue->definitionId.value()},
                    {"subject_kind", "ordinary_residents"},
                    {"transfer_point", {
                        {"position", vectorValue(
                            raid.rescue->transferPoint.position)},
                        {"size", vectorValue(
                            raid.rescue->transferPoint.size)}}},
                    {"interaction_duration_seconds",
                     raid.rescue->interactionDurationSeconds},
                    {"ordinary_resident_count",
                     raid.rescue->ordinaryResidentCount},
                    {"secured", raid.rescue->secured}};
                if (raid.rescue->escortStart)
                    payload["pending_raid"]["rescue"]["escort_start"] = vectorValue(*raid.rescue->escortStart);
                if (schemaVersion >= 16)
                {
                    payload["pending_raid"]["rescue"]
                        ["injured_resident_count"] =
                            raid.rescue->injuredResidentCount;
                }
                if (schemaVersion >= 19)
                {
                    payload["pending_raid"]["rescue"]["profession"] =
                        baseResidentProfessionValue(
                            raid.rescue->profession);
                }
            }
            else
            {
                payload["pending_raid"]["rescue"] = nullptr;
            }
            if (schemaVersion >= 27 ||
                raid.rulesVersion == "regional-base-perimeter-sweep-20" ||
                raid.rulesVersion == "procedural-playable-outdoor-layout-21" ||
                raid.rulesVersion == "procedural-frontier-district-layout-22" ||
                raid.rulesVersion ==
                    "procedural-frontier-resource-ecology-23" ||
                raid.rulesVersion ==
                    "procedural-frontier-resource-ecology-24")
            {
                Json routes = Json::array();
                for (const RegionRouteDefinitionId &routeId :
                     raid.travel.routeIds)
                {
                    routes.push_back(routeId.value());
                }
                payload["pending_raid"]["travel"]["route_ids"] =
                    std::move(routes);
                payload["pending_raid"]["travel"]
                    ["starting_regional_operations"] =
                        regionalOperationsValue(
                            raid.travel.startingRegionalOperations,
                            schemaVersion >= 28,
                            schemaVersion >= 29,
                            schemaVersion >= 30,
                            schemaVersion >= 31);
                if (schemaVersion >= 32)
                {
                    payload["pending_raid"]["travel"]
                        ["starting_base_siege"] =
                            baseSiegeValue(raid.travel.startingBaseSiege, schemaVersion);
                }
            }
        }
        if (schemaVersion >= 26)
        {
            if (raid.selfRecovery.has_value())
            {
                const RaidSelfRecoverySnapshot &recovery =
                    *raid.selfRecovery;
                Json roots = Json::array();
                for (const RaidSelfRecoveryRootSnapshot &root :
                     recovery.roots)
                {
                    roots.push_back({
                        {"asset_id", root.assetId},
                        {"source_slot", slotName(root.sourceSlot)},
                        {"loot_slot_index", root.lootSlotIndex},
                        {"position", vectorValue(root.position)}});
                }
                payload["pending_raid"]["self_recovery"] = {
                    {"source_record", {
                        {"record_id", recovery.sourceRecord.recordId},
                        {"raid_id", recovery.sourceRecord.raidId},
                        {"settlement_id",
                         recovery.sourceRecord.settlementId},
                        {"map_definition_id",
                         recovery.sourceRecord.mapDefinitionId.value()},
                        {"difficulty", recovery.sourceRecord.difficulty},
                        {"outcome", raidOutcomeName(
                            recovery.sourceRecord.outcome)},
                        {"created_world_minute",
                         recovery.sourceRecord.createdWorldMinute},
                        {"subsequent_raid_settlement_count",
                         recovery.sourceRecord
                             .subsequentRaidSettlementCount}}},
                    {"cache_position", vectorValue(recovery.cachePosition)},
                    {"interaction_duration_seconds",
                     recovery.interactionDurationSeconds},
                    {"opened", recovery.opened},
                    {"roots", std::move(roots)}};
                writeLostRecordKind(payload["pending_raid"]["self_recovery"]["source_record"],
                    recovery.sourceRecord, schemaVersion);
                if (recovery.pursuit)
                {
                    const auto &pursuit = *recovery.pursuit;
                    payload["pending_raid"]["self_recovery"]["pursuit"] = {
                        {"carrier_spawn", vectorValue(pursuit.carrierSpawn)},
                        {"patrol_points", Json::array({
                            vectorValue(pursuit.patrolPoints[0]),
                            vectorValue(pursuit.patrolPoints[1])})},
                        {"search_area", {
                            {"position", vectorValue(pursuit.searchArea.position)},
                            {"size", vectorValue(pursuit.searchArea.size)}}},
                        {"fallback_search_position", vectorValue(pursuit.fallbackSearchPosition)},
                        {"corpse_asset_id", pursuit.corpseAssetId},
                        {"death_position", pursuit.deathPosition ? vectorValue(*pursuit.deathPosition) : Json(nullptr)},
                        {"claimed", pursuit.claimed}};
                }
            }
            else
            {
                payload["pending_raid"]["self_recovery"] = nullptr;
            }
        }
        if (schemaVersion >= 28)
        {
            if (raid.outpostRestoration.has_value())
            {
                payload["pending_raid"]["outpost_restoration"] = {
                    {"outpost_definition_id",
                     raid.outpostRestoration->outpostDefinitionId.value()},
                    {"objective_secured",
                     raid.outpostRestoration->objectiveSecured}};
            }
            else
            {
                payload["pending_raid"]["outpost_restoration"] = nullptr;
            }
        }
        if (schemaVersion >= 29)
        {
            if (raid.baseSiteClearance.has_value())
            {
                payload["pending_raid"]["base_site_clearance"] = {
                    {"base_site_definition_id",
                     raid.baseSiteClearance->baseSiteDefinitionId.value()},
                    {"objective_secured",
                     raid.baseSiteClearance->objectiveSecured}};
            }
            else
            {
                payload["pending_raid"]["base_site_clearance"] = nullptr;
            }
        }
        if (schemaVersion >= 33)
        {
            if (raid.basePerimeterSweep.has_value())
            {
                payload["pending_raid"]["base_perimeter_sweep"] = {
                    {"base_site_definition_id",
                     raid.basePerimeterSweep->baseSiteDefinitionId.value()},
                    {"threat_reduction_units",
                     raid.basePerimeterSweep->threatReductionUnits},
                    {"objective_secured",
                     raid.basePerimeterSweep->objectiveSecured}};
            }
            else
            {
                payload["pending_raid"]["base_perimeter_sweep"] = nullptr;
            }
        }
    }
    else
    {
        payload["pending_raid"] = nullptr;
    }

    if (profile.lastRaidResult.has_value())
    {
        Json returned = Json::array();
        for (const ItemDefinitionId &id :
             profile.lastRaidResult->returnedItemDefinitionIds)
        {
            if (!fuelContract && id == kRaidFuelCanId)
                throw std::invalid_argument("returned fuel requires schema 63 and compatible content");
            if (!armorContract && id == kArmorRepairBlueprintId)
                throw std::invalid_argument("returned armor repair blueprint requires schema 64 and compatible content");
            if (!illuminationContract && id == kThrownIlluminationItemId)
                throw std::invalid_argument("returned field flare requires schema 65 and content 81");
            returned.push_back(id.value());
        }
        payload["last_raid_result"] = {
            {"settlement_id", profile.lastRaidResult->settlementId},
            {"outcome", raidOutcomeName(profile.lastRaidResult->outcome)},
            {"returned_item_definition_ids", std::move(returned)},
            {"currency_delta", profile.lastRaidResult->currencyDelta}};
        if (profile.lastRaidResult->fuelExtractionPaid)
            payload["last_raid_result"]["fuel_extraction_paid"] = true;
        if (schemaVersion >= 57)
        {
            payload["last_raid_result"]["unlocked_extraction_permissions"] = Json::array();
            for (const auto &id : profile.lastRaidResult->unlockedExtractionPermissions)
                payload["last_raid_result"]["unlocked_extraction_permissions"].push_back(id.value());
        }
        if (schemaVersion >= 9)
        {
            payload["last_raid_result"]["travel_minutes_applied"] =
                profile.lastRaidResult->travelMinutesApplied;
        }
        if (schemaVersion >= 13)
        {
            payload["last_raid_result"]["rescued_ordinary_residents"] =
                profile.lastRaidResult->rescuedOrdinaryResidents;
        }
        if (schemaVersion >= 16)
        {
            payload["last_raid_result"]["rescued_injured_residents"] =
                profile.lastRaidResult->rescuedInjuredResidents;
        }
        if (schemaVersion >= 24)
        {
            payload["last_raid_result"]["lost_raid_record_id"] =
                profile.lastRaidResult->lostRaidRecordId.has_value()
                    ? Json(*profile.lastRaidResult->lostRaidRecordId)
                    : Json(nullptr);
        }
        if (schemaVersion >= 33)
        {
            payload["last_raid_result"]["base_threat_reduced_units"] =
                profile.lastRaidResult->baseThreatReducedUnits;
        }
        if (schemaVersion >= 74)
        {
            auto &result = payload["last_raid_result"];
            result["fire_support"] = nullptr;
            if (const auto &support = profile.lastRaidResult->fireSupport)
                result["fire_support"] = {{"died", support->died},
                    {"returned_loan_count", support->returnedLoanCount},
                    {"lost_record_id", support->lostRecordId ? Json(*support->lostRecordId) : Json(nullptr)}};
        }
    }
    else
    {
        payload["last_raid_result"] = nullptr;
    }
    if (schemaVersion >= 44)
    {
        if (profile.pendingRaid)
            payload["pending_raid"]["wish_focus"] = profile.pendingRaid->wishFocus
                ? wishSnapshotValue(*profile.pendingRaid->wishFocus) : Json(nullptr);
        if (profile.lastRaidResult)
        {
            Json summary = nullptr;
            if (profile.lastRaidResult->wishReturn)
            {
                const auto &value = *profile.lastRaidResult->wishReturn;
                summary = {{"focus", wishSnapshotValue(value.focus)}, {"items", value.itemCount},
                    {"contribution", value.contribution}, {"expired", value.expired}};
            }
            payload["last_raid_result"]["wish_return"] = std::move(summary);
        }
    }
    raidline::save60::writePlayerState(payload, profile, schemaVersion, illuminationContract);
    return payload;
}

std::optional<std::string> readText(const std::filesystem::path &path)
{
    std::ifstream stream(path, std::ios::binary);
    if (!stream)
    {
        return std::nullopt;
    }
    std::ostringstream buffer;
    buffer << stream.rdbuf();
    if (!stream.good() && !stream.eof())
    {
        return std::nullopt;
    }
    return buffer.str();
}

bool writeText(const std::filesystem::path &path, std::string_view text)
{
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    if (!stream)
    {
        return false;
    }
    stream.write(text.data(), static_cast<std::streamsize>(text.size()));
    stream.flush();
    return stream.good();
}

bool atomicReplace(
    const std::filesystem::path &temporary,
    const std::filesystem::path &destination)
{
#ifdef _WIN32
    return MoveFileExW(
               temporary.c_str(),
               destination.c_str(),
               MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE;
#else
    std::error_code error;
    std::filesystem::rename(temporary, destination, error);
    return !error;
#endif
}

bool isValidEnvelope(
    const std::filesystem::path &path,
    const ContentRegistry &content)
{
    const auto text = readText(path);
    return text.has_value() &&
           deserializeProfileEnvelope(*text, content).profile.has_value();
}
}

std::string serializeProfileEnvelope(const ProfileState &profile, std::string_view contentVersion)
{
    return serializeProfileEnvelope(profile, contentVersion,
        hasRaidSquadSaveData(profile) ? 76U :
        supportsRiversideArmedScavengersContent(contentVersion) ? 75U :
        supportsRaidFireSupportContent(contentVersion) ? 74U :
        supportsRaidNightRendezvousContent(contentVersion) ? 73U :
        supportsRaidFractureContent(contentVersion) ? 72U :
        contentVersion == kRaidLostWeaponPursuitContentVersion ? 71U :
        contentVersion == kFrontierHighRiskBlockadeContentVersion ? 70U :
        contentVersion == kFieldIntelligenceTradeContentVersion ? 69U :
        supportsHospitalMedicalReserveContent(contentVersion) ? 68U :
        supportsEmergencyPowerContent(contentVersion) ? 67U : 66U);
}

std::string serializeProfileEnvelope(
    const ProfileState &profile,
    std::string_view contentVersion,
    std::uint32_t schemaVersion)
{
    if (profile.pendingRaid && profile.pendingRaid->rulesVersion == kRaidRunnerRulesVersion &&
        !runnerCompatibleContent(contentVersion))
        throw std::invalid_argument{"runner Raid requires compatible content 73 or later"};
    if (profile.pendingRaid && profile.pendingRaid->hospitalNightVisionLoot &&
        !hospitalNightCompatibleContent(contentVersion))
        throw std::invalid_argument{"hospital night vision Loot requires compatible content 77 or later"};
    const bool freightContract = schemaVersion >= 62 && crossMapFreightCompatibleContent(contentVersion);
    if (profile.baseManufacturing.activeOrder && profile.baseManufacturing.activeOrder->expediteMinutesSaved &&
        (schemaVersion < 75 || !supportsWorkshopExpediteContent(contentVersion)))
        throw std::invalid_argument{"expedited workshop order requires schema 75 and compatible content"};
    if (profile.pendingRaid && (profile.pendingRaid->freightKeyLootSlotId || profile.pendingRaid->sealedFreightCrate) &&
        !freightContract)
        throw std::invalid_argument{"freight Loot requires schema 62 and compatible content"};
    if (profile.pendingRaid && (schemaVersion < 75 || !supportsRaidScavengerRetreatContent(contentVersion)) &&
        std::any_of(profile.pendingRaid->armedScavengers.begin(), profile.pendingRaid->armedScavengers.end(),
            [](const auto &actor) { return actor.retreatPoint.has_value() || actor.escaped; }))
        throw std::invalid_argument{"scavenger retreat requires current hospital outdoor content"};
    if (profile.pendingRaid && profile.pendingRaid->fieldClueCache &&
        (schemaVersion < 75 || !supportsFieldClueCacheContent(contentVersion)))
        throw std::invalid_argument{"field clue cache requires current hospital outdoor content"};
    if (profile.pendingRaid && !profile.pendingRaid->volatileBarrels.empty() &&
        (schemaVersion < 75 || !supportsRaidVolatileBarrelsContent(contentVersion)))
        throw std::invalid_argument{"volatile barrels require current hospital outdoor content"};
    if (profile.pendingRaid && profile.pendingRaid->rescue && profile.pendingRaid->rescue->escortStart &&
        (schemaVersion < 75 || !supportsHospitalHybridOutdoorContent(contentVersion)))
        throw std::invalid_argument{"hospital survivor escort requires schema 75 and compatible content"};
    if (profile.pendingRaid && profile.pendingRaid->fieldIntelligenceTrade &&
        profile.pendingRaid->fieldIntelligenceTrade->hasBarteredOffer() &&
        (schemaVersion < 75 || !supportsFieldBarterContent(contentVersion)))
        throw std::invalid_argument{"field barter requires current Raid content and schema"};
    const bool fuelContract = schemaVersion >= 63 && supportsFuelExtractionContent(contentVersion);
    if (profile.pendingRaid && profile.pendingRaid->fuelExtractionLootAssetId && !fuelContract)
        throw std::invalid_argument{"fuel extraction requires schema 63 and compatible content"};
    if (profile.lastRaidResult && profile.lastRaidResult->fuelExtractionPaid &&
        (!fuelContract || profile.lastRaidResult->outcome != RaidResultOutcome::Extracted))
        throw std::invalid_argument{"fuel payment requires an extracted result in schema 63 and compatible content"};
    const bool armorContract =
        schemaVersion >= 64 && supportsArmorReadinessContent(contentVersion);
    const bool illuminationContract =
        schemaVersion >= 65 && supportsThrownIlluminationContent(contentVersion);
    const bool backpackContract =
        schemaVersion >= 66 && supportsRaidBackpackRecoveryContent(contentVersion);
    if (profile.pendingRaid && profile.pendingRaid->backpackRecoveryEnabled && !backpackContract)
        throw std::invalid_argument{"Raid backpack recovery requires schema 66 and compatible backpack recovery content"};
    if ((schemaVersion < 66 || !supportsFreightBreachContent(contentVersion)) &&
        ((profile.pendingRaid && profile.pendingRaid->freightBreachEnabled) ||
         (profile.baseManufacturing.activeOrder &&
          profile.baseManufacturing.activeOrder->recipeDefinitionId == kFreightBreachRecipeId)))
        throw std::invalid_argument{"freight breach requires schema 66 and compatible content"};
    const bool scavengerContract = schemaVersion >= 75 && supportsRiversideArmedScavengersContent(contentVersion);
    if ((schemaVersion >= 75 && !scavengerContract) ||
        (!scavengerContract && profile.pendingRaid && !profile.pendingRaid->armedScavengers.empty()))
        throw std::invalid_argument("armed scavengers require schema 75 and compatible content");
    if (profile.pendingRaid && isHospitalHybridLayoutVersion(profile.pendingRaid->spatialLayout.layoutVersion) &&
        (schemaVersion < 75 || !supportsHospitalHybridOutdoorContent(contentVersion)))
        throw std::invalid_argument("hybrid hospital geometry requires schema 75 and compatible content");
    const bool fireSupportContract = scavengerContract ||
        (schemaVersion == 74 && contentVersion == kRaidFireSupportContentVersion);
    if ((schemaVersion == 74 && !fireSupportContract) ||
        (!fireSupportContract && (profile.fireSupportReplacement ||
            (profile.pendingRaid && (profile.pendingRaid->fireSupport || profile.pendingRaid->fireSupportReplacementSource)) ||
            (profile.lastRaidResult && profile.lastRaidResult->fireSupport))))
        throw std::invalid_argument("fire support requires schema 74 and content 92");
    const bool rendezvousContract = fireSupportContract ||
        (schemaVersion == 73 && contentVersion == kRaidNightRendezvousContentVersion);
    if ((schemaVersion == 73 && !rendezvousContract) ||
        (!rendezvousContract && (profile.nightRendezvousUnlocked ||
            profile.activeEngineeringTraining ||
            profile.committedRescues.contains(kRaidNightRendezvousRescueId) ||
            (profile.pendingRaid && profile.pendingRaid->nightRendezvous))))
        throw std::invalid_argument("night rendezvous and training require schema 73 and content 91");
    const bool fractureContract = rendezvousContract ||
        (schemaVersion == 72 && contentVersion == kRaidFractureContentVersion);
    if ((schemaVersion == 72 && !fractureContract) ||
        (!fractureContract && (profile.medicalStatus.legFractured ||
            (profile.pendingRaid && profile.pendingRaid->startingMedicalStatus.legFractured) ||
            (profile.basePlayerEffects && profile.basePlayerEffects->medical &&
                profile.basePlayerEffects->medical->effect == MedicalUseEffect::StabilizeFracture) ||
            (profile.baseManufacturing.activeOrder &&
                profile.baseManufacturing.activeOrder->recipeDefinitionId == kRaidFieldSplintRecipeId))))
        throw std::invalid_argument("fracture state requires schema 72 and content 90");
    const bool pursuitContract = fractureContract ||
        (schemaVersion == 71 && contentVersion == kRaidLostWeaponPursuitContentVersion);
    if ((schemaVersion == 71 && !pursuitContract) ||
        (profile.pendingRaid && profile.pendingRaid->selfRecovery &&
            profile.pendingRaid->selfRecovery->pursuit && !pursuitContract))
        throw std::invalid_argument{"lost weapon pursuit requires schema 71 and content 89"};
    const bool blockadeContract = pursuitContract ||
        (schemaVersion == 70 && contentVersion == kFrontierHighRiskBlockadeContentVersion);
    if ((schemaVersion == 70 && !blockadeContract) ||
        (profile.pendingRaid && profile.pendingRaid->highRiskCrisis &&
         profile.pendingRaid->highRiskCrisis->roadBlockade && !blockadeContract))
        throw std::invalid_argument{"road blockade requires compatible schema 70 or 71"};
    const bool fieldTradeContract = blockadeContract ||
        (schemaVersion == 69 && contentVersion == kFieldIntelligenceTradeContentVersion);
    if ((schemaVersion == 69 && !fieldTradeContract) ||
        (profile.pendingRaid && profile.pendingRaid->fieldIntelligenceTrade && !fieldTradeContract))
        throw std::invalid_argument{"field intelligence trade requires compatible schema 69 or later"};
    const bool reserveContract = fieldTradeContract ||
        (schemaVersion == 68 && supportsHospitalMedicalReserveContent(contentVersion));
    const bool powerContract = schemaVersion == 67 && supportsEmergencyPowerContent(contentVersion);
    if ((schemaVersion == 67 && !powerContract) ||
        (requiresEmergencyPowerContract(profile) && !powerContract && !reserveContract))
        throw std::invalid_argument{"base emergency power requires schema 67 and compatible content"};
    if ((schemaVersion == 68 && !reserveContract) ||
        (requiresMedicalReserveContract(profile) && !reserveContract))
        throw std::invalid_argument{"hospital medical reserve requires schema 68 and compatible content"};
    if (!illuminationContract && profile.baseManufacturing.activeOrder &&
        profile.baseManufacturing.activeOrder->recipeDefinitionId == kThrownIlluminationRecipeId)
        throw std::invalid_argument{"field flare manufacturing requires schema 65 and content 81"};
    if (!armorContract &&
        (profile.baseManufacturing.armorRepairRecipeUnlocked ||
         (profile.baseManufacturing.activeOrder &&
          (profile.baseManufacturing.activeOrder->recipeDefinitionId == kArmorRepairResearchId ||
           profile.baseManufacturing.activeOrder->recipeDefinitionId == kArmorRepairRecipeId))))
        throw std::invalid_argument{"armor repair research requires schema 64 and compatible content"};
    if (schemaVersion != 1 && schemaVersion != 2 &&
        schemaVersion != 3 && schemaVersion != 4 && schemaVersion != 5 &&
        schemaVersion != 6 && schemaVersion != 7 && schemaVersion != 8 &&
        schemaVersion != 9 && schemaVersion != 10 &&
        schemaVersion != 11 && schemaVersion != 12 &&
        schemaVersion != 13 && schemaVersion != 14 && schemaVersion != 15 &&
        schemaVersion != 16 && schemaVersion != 17 && schemaVersion != 18 &&
        schemaVersion != 19 && schemaVersion != 20 && schemaVersion != 21 &&
        schemaVersion != 22 && schemaVersion != 23 && schemaVersion != 24 &&
        schemaVersion != 25 && schemaVersion != 26 &&
        schemaVersion != 27 && schemaVersion != 28 &&
        schemaVersion != 29 && schemaVersion != 30 && schemaVersion != 31 &&
        schemaVersion != 32 && schemaVersion != 33 && schemaVersion != 34 &&
        schemaVersion != 35 && schemaVersion != 36 && schemaVersion != 37 &&
        schemaVersion != 38 && schemaVersion != 39 && schemaVersion != 40 &&
        schemaVersion != 41 && schemaVersion != 42 && schemaVersion != 43 && schemaVersion != 44 && schemaVersion != 45 && schemaVersion != 46 && schemaVersion != 47 && schemaVersion != 48 && schemaVersion != 49 && schemaVersion != 50 && schemaVersion != 51 && schemaVersion != 52 && schemaVersion != 53 && schemaVersion != 54 && schemaVersion != 55 && schemaVersion != 56 && schemaVersion != 57 && schemaVersion != 58 && schemaVersion != 59 && schemaVersion != 60 && schemaVersion != 61 && schemaVersion != 62 && schemaVersion != 63 && schemaVersion != 64 && schemaVersion != 65 && schemaVersion != 66 && schemaVersion != 67 && schemaVersion != 68 && schemaVersion != 69 &&
        schemaVersion != 70 && schemaVersion != 71 && schemaVersion != 72 && schemaVersion != 73 && schemaVersion != 74 && schemaVersion != 75 && schemaVersion != 76)
    {
        throw std::invalid_argument{"unsupported save schema version"};
    }
    if ((schemaVersion < 75 || !supportsHospitalHybridOutdoorContent(contentVersion)) &&
        containsRaidTacticalSupplies(profile))
        throw std::invalid_argument{"tactical supplies require current hospital outdoor content"};
    if ((usesRationPolicy(profile) && (schemaVersion < 75 || !supportsBaseRationPolicyContent(contentVersion))) ||
        (profile.rationPolicy != BaseRationPolicy::Standard && profile.rationPolicy != BaseRationPolicy::Conserve))
        throw std::invalid_argument{"base ration policy requires current hospital outdoor content"};
    if ((schemaVersion == 76 && !supportsHospitalHybridOutdoorContent(contentVersion)) ||
        (schemaVersion < 76 && hasRaidSquadSaveData(profile)))
        throw std::invalid_argument{"specialist squad requires schema 76 and current content"};
    const auto legacy = schemaVersion < 56 ? std::optional<ProfileState>{legacyChestRigSnapshot(profile)} : std::nullopt;
    Json payload = profilePayload(legacy ? *legacy : profile, schemaVersion, freightContract,
        fuelContract, armorContract, illuminationContract, backpackContract);
    if (profile.pendingRaid && contentVersion == kGunsmithFirstBatchContentVersion && schemaVersion >= 75)
        payload["pending_raid"]["first_batch_item_sources"] = profile.pendingRaid->firstBatchItemSources;
    if (schemaVersion == 76) payload["specialist_squad"] = writeRaidSquadSave(profile);
    const std::string payloadText = payload.dump();
    Json envelope{
        {"schema_version", schemaVersion},
        {"profile_id", profile.profileId},
        {"revision", profile.revision},
        {"content_version", contentVersion},
        {"payload_checksum", checksum(payloadText)},
        {"payload", std::move(payload)}};
    return envelope.dump(2);
}

static SaveLoadResult deserializeParsedProfileEnvelope(
    const Json &envelope,
    const ContentRegistry &content)
{
    try
    {
        if (!envelope.is_object() || !envelope.at("schema_version").is_number_unsigned() ||
            envelope.at("schema_version").get<std::uint64_t>() > std::numeric_limits<std::uint32_t>::max() ||
            !envelope.at("content_version").is_string())
        {
            return {SaveLoadStatus::Failed, std::nullopt, "unsupported save envelope"};
        }
        const std::uint32_t schemaVersion =
            envelope.at("schema_version").get<std::uint32_t>();
        const std::string contentVersion =
            envelope.at("content_version").get<std::string>();
        const bool legacyContent =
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
        if ((schemaVersion != 1 && schemaVersion != 2 &&
             schemaVersion != 3 && schemaVersion != 4 &&
             schemaVersion != 5 && schemaVersion != 6 &&
             schemaVersion != 7 && schemaVersion != 8 &&
             schemaVersion != 9 && schemaVersion != 10 &&
             schemaVersion != 11 && schemaVersion != 12 &&
             schemaVersion != 13 && schemaVersion != 14 &&
             schemaVersion != 15 && schemaVersion != 16 &&
             schemaVersion != 17 && schemaVersion != 18 &&
             schemaVersion != 19 && schemaVersion != 20 &&
             schemaVersion != 21 && schemaVersion != 22 &&
             schemaVersion != 23 && schemaVersion != 24 &&
             schemaVersion != 25 && schemaVersion != 26 &&
             schemaVersion != 27 && schemaVersion != 28 &&
             schemaVersion != 29 && schemaVersion != 30 &&
              schemaVersion != 31 && schemaVersion != 32 &&
              schemaVersion != 33 && schemaVersion != 34 &&
              schemaVersion != 35 && schemaVersion != 36 &&
              schemaVersion != 37 && schemaVersion != 38 &&
              schemaVersion != 39 && schemaVersion != 40 &&
              schemaVersion != 41 && schemaVersion != 42 &&
               schemaVersion != 43 && schemaVersion != 44 && schemaVersion != 45 && schemaVersion != 46 && schemaVersion != 47 && schemaVersion != 48 && schemaVersion != 49 && schemaVersion != 50 && schemaVersion != 51 && schemaVersion != 52 && schemaVersion != 53 && schemaVersion != 54 && schemaVersion != 55 && schemaVersion != 56 && schemaVersion != 57 && schemaVersion != 58 && schemaVersion != 59 && schemaVersion != 60 && schemaVersion != 61 && schemaVersion != 62 && schemaVersion != 63 && schemaVersion != 64 && schemaVersion != 65 && schemaVersion != 66 && schemaVersion != 67 && schemaVersion != 68 && schemaVersion != 69 &&
               schemaVersion != 70 && schemaVersion != 71 && schemaVersion != 72 && schemaVersion != 73 && schemaVersion != 74 && schemaVersion != 75 && schemaVersion != 76) ||
            (contentVersion != content.contentVersion() && !legacyContent))
        {
            return {SaveLoadStatus::Failed, std::nullopt, "unsupported save envelope"};
        }
        const Json &payload = envelope.at("payload");
        if ((schemaVersion == 76 && !supportsHospitalHybridOutdoorContent(contentVersion)) ||
            (schemaVersion == 76) != payload.contains("specialist_squad"))
            throw std::invalid_argument{"invalid specialist squad envelope"};
        if (!payload.is_object() ||
            checksum(payload.dump()) !=
                envelope.at("payload_checksum").get<std::string>())
        {
            return {SaveLoadStatus::Failed, std::nullopt, "save checksum mismatch"};
        }

        const bool armorContract =
            schemaVersion >= 64 && supportsArmorReadinessContent(contentVersion);
        const bool illuminationContract =
            schemaVersion >= 65 && supportsThrownIlluminationContent(contentVersion);
        const bool backpackContract =
            schemaVersion >= 66 && supportsRaidBackpackRecoveryContent(contentVersion);
        const bool scavengerContract = schemaVersion >= 75 && supportsRiversideArmedScavengersContent(contentVersion);
        if (schemaVersion >= 75 && !scavengerContract)
            return {SaveLoadStatus::Failed, std::nullopt, "unsupported armed scavenger content"};
        const bool fireSupportContract = scavengerContract ||
            (schemaVersion == 74 && contentVersion == kRaidFireSupportContentVersion);
        if (schemaVersion == 74 && !fireSupportContract)
            return {SaveLoadStatus::Failed, std::nullopt, "unsupported fire-support content"};
        const bool rendezvousContract = fireSupportContract ||
            (schemaVersion == 73 && contentVersion == kRaidNightRendezvousContentVersion);
        if (schemaVersion == 73 && !rendezvousContract)
            return {SaveLoadStatus::Failed, std::nullopt, "unsupported night rendezvous and training content"};
        const bool fractureContract = rendezvousContract ||
            (schemaVersion == 72 && contentVersion == kRaidFractureContentVersion);
        if (schemaVersion == 72 && !fractureContract)
            return {SaveLoadStatus::Failed, std::nullopt, "unsupported fracture content"};
        const bool pursuitContract = fractureContract ||
            (schemaVersion == 71 && contentVersion == kRaidLostWeaponPursuitContentVersion);
        if (schemaVersion == 71 && !pursuitContract)
            return {SaveLoadStatus::Failed, std::nullopt, "unsupported lost weapon pursuit content"};
        const bool blockadeContract = pursuitContract ||
            (schemaVersion == 70 && contentVersion == kFrontierHighRiskBlockadeContentVersion);
        if (schemaVersion == 70 && !blockadeContract)
            return {SaveLoadStatus::Failed, std::nullopt, "unsupported road blockade content"};
        const bool fieldTradeContract = blockadeContract ||
            (schemaVersion == 69 && contentVersion == kFieldIntelligenceTradeContentVersion);
        if (schemaVersion == 69 && !fieldTradeContract)
            return {SaveLoadStatus::Failed, std::nullopt, "unsupported field intelligence trade content"};
        const bool reserveContract = fieldTradeContract ||
            (schemaVersion == 68 && supportsHospitalMedicalReserveContent(contentVersion));
        if (schemaVersion == 68 && !reserveContract)
            return {SaveLoadStatus::Failed, std::nullopt, "unsupported hospital medical reserve content"};
        const bool powerContract = reserveContract ||
            (schemaVersion == 67 && supportsEmergencyPowerContent(contentVersion));
        if (schemaVersion == 67 && !powerContract)
            return {SaveLoadStatus::Failed, std::nullopt, "unsupported emergency power content"};
        ProfileState profile;
        if (payload.contains("emergency_power"))
        {
            if (!powerContract) throw std::invalid_argument{"emergency power requires schema 67"};
            profile.emergencyPower = parseEmergencyPower(payload.at("emergency_power"));
        }
        if (payload.contains("resident_medical_reserve_policy"))
        {
            const auto &policy = payload.at("resident_medical_reserve_policy");
            const auto &automatic = policy.at("automatic_admission");
            const auto &priority = policy.at("profession_priority");
            auto &destination = profile.residentMedicalReservePolicy;
            if (!reserveContract || !automatic.is_boolean() || !priority.is_array() ||
                priority.size() != destination.professionPriority.size())
                throw std::invalid_argument{"resident medical reserve policy is invalid"};
            destination.automaticAdmission = automatic.get<bool>();
            for (std::size_t index = 0; index < destination.professionPriority.size(); ++index)
                destination.professionPriority[index] = parseRequiredProfession(priority.at(index));
        }
        if (schemaVersion >= 57)
        {
            const Json &permissions = payload.at("raid_extraction_permissions");
            if (!permissions.is_array())
                return {SaveLoadStatus::Failed, std::nullopt, "Raid extraction permissions must be an array"};
            for (const Json &id : permissions)
                if (!profile.raidExtractionPermissions.emplace(id.get<std::string>()).second)
                    return {SaveLoadStatus::Failed, std::nullopt, "Raid extraction permission is duplicated"};
        }
        else if (payload.contains("raid_extraction_permissions"))
            return {SaveLoadStatus::Failed, std::nullopt, "Raid credentials require schema 57"};
        if (schemaVersion >= 56 && !payload.at("chest_rig_layout_version").is_number_unsigned())
            return {SaveLoadStatus::Failed, std::nullopt, "chest rig layout marker is invalid"};
        profile.chestRigLayoutVersion = schemaVersion >= 56
            ? payload.at("chest_rig_layout_version").get<std::uint32_t>() : 0U;
        if (schemaVersion >= 56 && profile.chestRigLayoutVersion != 1)
            return {SaveLoadStatus::Failed, std::nullopt, "unsupported chest rig layout version"};
        if (schemaVersion >= 55 && !payload.at("stash_layout_version").is_number_unsigned())
            return {SaveLoadStatus::Failed, std::nullopt, "warehouse layout marker is invalid"};
        profile.stashLayoutVersion = schemaVersion >= 55
            ? payload.at("stash_layout_version").get<std::uint32_t>() : 0U;
        if (schemaVersion >= 45)
        {
            const auto &founding = payload.at("home_founding");
            profile.homeFounding.established = founding.at("established").get<bool>();
            profile.homeFounding.hintsDismissed = founding.at("hints_dismissed").get<bool>();
            profile.homeFounding.layoutVersion = founding.at("layout_version").get<std::uint32_t>();
            if (founding.contains("town")) {
                if (profile.homeFounding.layoutVersion!=kFixedHomeTownLayout)
                    throw std::invalid_argument{"unexpected town state in legacy layout"};
                const auto &v=founding.at("town");
                auto &t=profile.homeFounding.town;
                t.roomId=v.at("room").get<std::string>(); t.hasPlayerPosition=v.at("has_position").get<bool>();
                t.playerPosition={v.at("player_x").get<float>(),v.at("player_y").get<float>()};
                t.openedDoors=v.at("opened_doors").get<std::set<std::string>>();
                t.depletedRooms=v.at("depleted").get<std::set<std::string>>();
                t.returnedFood=v.at("returned_food").get<bool>(); t.deviceRepaired=v.at("device_repaired").get<bool>();
                t.freightRoomRestored=v.value("freight_room_restored",false);
                t.devicePosition={v.at("device_x").get<float>(),v.at("device_y").get<float>()};
                t.clearanceSeconds=v.at("clearance_seconds").get<float>();
                for (const auto &[room,records]:v.at("room_enemies").items()) {
                    auto &enemies=t.roomEnemies[room];
                    for (const auto &record:records)
                        enemies.push_back({record.at("id").get<std::uint32_t>(),
                            {record.at("x").get<float>(),record.at("y").get<float>()},record.at("hp").get<int>()});
                }
            }
            for (const auto &plot : founding.at("plots"))
                if (!profile.homeFounding.plots.emplace(
                    RegionalBaseSiteDefinitionId{plot.at("region").get<std::string>()},
                    plot.at("plot").get<std::string>()).second)
                    throw std::invalid_argument{"duplicate Home founding region"};
        }
        profile.profileId = payload.at("profile_id").get<std::string>();
        profile.revision = payload.at("revision").get<ProfileRevision>();
        profile.currency = payload.at("currency").get<std::uint32_t>();
        const auto tutorial = parseTutorial(
            payload.at("tutorial").get<std::string>());
        if (!tutorial.has_value() ||
            envelope.at("profile_id").get<std::string>() != profile.profileId ||
            envelope.at("revision").get<ProfileRevision>() != profile.revision)
        {
            return {SaveLoadStatus::Failed, std::nullopt, "save header does not match payload"};
        }
        profile.tutorial = *tutorial;
        profile.currentHealth = schemaVersion >= 2
            ? payload.at("current_health").get<int>()
            : 100;
        if (schemaVersion >= 4)
        {
            const Json &medical = payload.at("medical_status");
            const std::uint32_t bleeding =
                medical.at("bleeding").get<std::uint32_t>();
            if (bleeding > static_cast<std::uint32_t>(
                    BleedingSeverity::Heavy))
            {
                return {SaveLoadStatus::Failed, std::nullopt,
                        "bleeding severity is invalid"};
            }
            if (!fractureContract && medical.contains("leg_fractured"))
                throw std::invalid_argument("legacy save contains a fracture field");
            profile.medicalStatus = MedicalStatusState{
                static_cast<BleedingSeverity>(bleeding),
                medical.at("light_bleeding_remaining_ms")
                    .get<std::uint32_t>(),
                medical.at("bleeding_damage_remaining_ms")
                    .get<std::uint32_t>(),
                medical.at("painkiller_remaining_ms")
                    .get<std::uint32_t>(),
                medical.at("pain_scream_remaining_ms")
                    .get<std::uint32_t>(),
                fractureContract && medical.at("leg_fractured").get<bool>()};
        }
        if (schemaVersion >= 8)
        {
            profile.worldClock.elapsedWorldMinutes =
                payload.at("world_clock")
                    .at("elapsed_world_minutes")
                    .get<std::uint64_t>();
        }
        if (schemaVersion >= 10)
        {
            profile.nextBaseServiceJobId = payload.at(
                "next_base_service_job_id").get<BaseServiceJobId>();
        }
        if (schemaVersion >= 7)
        {
            const Json &resources = payload.at("base_resources");
            profile.baseResources = BaseResourceState{
                BaseResourceBundle{
                    resources.at("food").get<std::uint32_t>(),
                    resources.at("hygiene").get<std::uint32_t>(),
                    resources.at("morale").get<std::uint32_t>(),
                    resources.at("security").get<std::uint32_t>()},
                BaseResourceBundle{
                    resources.at("shortfall_food").get<std::uint32_t>(),
                    resources.at("shortfall_hygiene").get<std::uint32_t>(),
                    resources.at("shortfall_morale").get<std::uint32_t>(),
                    resources.at("shortfall_security").get<std::uint32_t>()},
                schemaVersion >= 8
                    ? resources.at("resolved_demand_cycle_count")
                          .get<std::uint64_t>()
                    : 0U};
        }
        if (schemaVersion >= 11)
        {
            const Json &priority = payload.at("base_priority");
            profile.basePriority = schemaVersion >= 43
                ? parseBasePriority(priority, schemaVersion)
                : parseLegacyBasePriority(
                      priority,
                      profile.basePopulation.ordinaryResidents);
        }
        else
        {
            static_cast<void>(synchronizeBasePriorityThrough(
                profile,
                content));
        }
        if (schemaVersion >= 12)
        {
            const Json &population = payload.at("base_population");
            if (population.contains("ration_policy"))
            {
                const auto policy = population.at("ration_policy").get<std::string>();
                if (schemaVersion < 75 || !supportsBaseRationPolicyContent(contentVersion) ||
                    (policy != "standard" && policy != "conserve")) throw std::invalid_argument{"invalid base ration policy"};
                profile.rationPolicy = policy == "conserve" ? BaseRationPolicy::Conserve : BaseRationPolicy::Standard;
            }
            profile.basePopulation.ordinaryResidents = population.at(
                "ordinary_residents").get<std::uint32_t>();
            profile.basePopulation.bedCapacity = population.at(
                "bed_capacity").get<std::uint32_t>();
            profile.basePopulation.injuredResidents = schemaVersion >= 16
                ? population.at("injured_residents").get<std::uint32_t>()
                : 0U;
            if (schemaVersion >= 19)
            {
                profile.basePopulation.professionResidents =
                    parseBaseProfessionCounts(
                        population.at("profession_residents"));
                profile.basePopulation.injuredByProfession =
                    parseBaseProfessionCounts(
                        population.at("injured_by_profession"));
            }
            else
            {
                const std::uint32_t specialists =
                    std::min(profile.basePopulation.ordinaryResidents, 2U);
                profile.basePopulation.professionResidents = {
                    profile.basePopulation.ordinaryResidents - specialists,
                    specialists >= 1U ? 1U : 0U,
                    specialists >= 2U ? 1U : 0U,
                    0U};
                profile.basePopulation.injuredByProfession = {
                    profile.basePopulation.injuredResidents, 0U, 0U, 0U};
            }
        }
        if (schemaVersion >= 11 && schemaVersion < 43)
        {
            profile.basePriority.frozenPopulation =
                profile.basePopulation.ordinaryResidents;
            reconcileLegacyBasePriority(
                profile.basePriority,
                content);
        }
        if (schemaVersion >= 14)
        {
            const Json &construction = payload.at("base_construction");
            profile.baseConstruction.materialUnits = construction.at(
                "material_units").get<std::uint32_t>();
            profile.baseConstruction.dormitoryLevel = construction.at(
                "dormitory_level").get<std::uint32_t>();
            if (schemaVersion >= 19)
            {
                profile.baseConstruction.workshopLevel = construction.at(
                    "workshop_level").get<std::uint32_t>();
                profile.baseConstruction.medicalLevel = construction.at(
                    "medical_level").get<std::uint32_t>();
            }
            if (schemaVersion >= 30)
            {
                parseFacilityState(
                    construction,
                    profile.baseConstruction,
                    content);
            }
            else
            {
                initializeLegacyFacilityOwnership(
                    profile.baseConstruction,
                    content,
                    profile.worldClock.elapsedWorldMinutes);
            }
            if (!construction.at("active_project").is_null())
            {
                const Json &project = construction.at("active_project");
                profile.baseConstruction.activeProject =
                    ActiveBaseConstructionProject{
                        BaseConstructionProjectDefinitionId{
                            project.at("definition_id")
                                .get<std::string>()},
                        project.at("locked_material_units")
                            .get<std::uint32_t>(),
                        project.at("committed_workers")
                            .get<std::uint32_t>(),
                        project.at("started_world_minute")
                            .get<std::uint64_t>(),
                        project.at("completion_world_minute")
                            .get<std::uint64_t>()};
            }
        }
        else
        {
            initializeLegacyFacilityOwnership(
                profile.baseConstruction,
                content,
                profile.worldClock.elapsedWorldMinutes);
        }
        profile.baseFacilityLayout.placements.clear();
        if (schemaVersion >= 40)
        {
            const Json &layout = payload.at("base_facility_layout");
            for (const Json &site : layout.at("sites"))
            {
                const RegionalBaseSiteDefinitionId siteDefinitionId{
                    site.at("site_definition_id").get<std::string>()};
                auto [siteIt, inserted] =
                    profile.baseFacilityLayout.placements.emplace(
                        siteDefinitionId,
                        std::map<BaseFacilityDefinitionId, Vec2>{});
                if (!inserted)
                {
                    return {SaveLoadStatus::Failed, std::nullopt,
                            "Base facility site layout is duplicated"};
                }
                for (const Json &facility : site.at("facilities"))
                {
                    const BaseFacilityDefinitionId definitionId{
                        facility.at("definition_id").get<std::string>()};
                    if (!siteIt->second.emplace(
                            definitionId,
                            Vec2{
                                facility.at("normalized_x").get<float>(),
                                facility.at("normalized_y").get<float>()})
                            .second)
                    {
                        return {SaveLoadStatus::Failed, std::nullopt,
                                "Base facility spatial layout is duplicated"};
                    }
                }
            }
            if (schemaVersion == 40)
            {
                initializeBaseFacilityLayouts(profile, content);
            }
        }
        else
        {
            initializeBaseFacilityLayouts(profile, content);
        }
        if (schemaVersion >= 15)
        {
            const Json &policy = payload.at("base_supply_policy");
            for (const Json &assignment : policy.at("assignments"))
            {
                const ItemDefinitionId definitionId{
                    assignment.at("item_definition_id")
                        .get<std::string>()};
                const auto category = parseBaseSupplyCategory(
                    assignment.at("category").get<std::string>());
                if (!category.has_value() ||
                    !profile.baseSupplyPolicy.assignments.emplace(
                        definitionId, *category).second)
                {
                    return {SaveLoadStatus::Failed, std::nullopt,
                            "Base supply policy is invalid"};
                }
            }
        }
        if (schemaVersion >= 16)
        {
            const Json &residentMedical = payload.at("resident_medical");
            if (!residentMedical.at("active_treatment").is_null())
            {
                const Json &treatment =
                    residentMedical.at("active_treatment");
                ActiveResidentTreatment active;
                active.jobId = treatment.at("job_id").get<BaseServiceJobId>();
                active.startedWorldMinute = treatment.at(
                    "started_world_minute").get<std::uint64_t>();
                active.completionWorldMinute = treatment.at(
                    "completion_world_minute").get<std::uint64_t>();
                active.consumedContribution = treatment.at(
                    "consumed_contribution").get<std::uint32_t>();
                if (treatment.contains("emergency_power_bonus_minutes"))
                    active.emergencyPowerBonusMinutes = powerInteger<std::uint32_t>(
                        treatment.at("emergency_power_bonus_minutes"));
                if (treatment.contains("uses_medical_reserve"))
                {
                    const auto &usesReserve = treatment.at("uses_medical_reserve");
                    if (!reserveContract || !usesReserve.is_boolean())
                        throw std::invalid_argument{"resident treatment reserve cost requires schema 68"};
                    active.usesMedicalReserve = usesReserve.get<bool>();
                }
                if (schemaVersion >= 19)
                {
                    active.patientProfession = parseRequiredProfession(
                        treatment.at("patient_profession"));
                    active.workerProfession = parseRequiredProfession(
                        treatment.at("worker_profession"));
                }
                else
                {
                    active.patientProfession = BaseResidentProfession::General;
                    active.workerProfession = BaseResidentProfession::Medical;
                }
                profile.residentMedical.activeTreatment = active;
            }
        }
        if (schemaVersion >= 17)
        {
            const Json &manufacturing = payload.at("base_manufacturing");
            if (armorContract)
            {
                profile.baseManufacturing.armorRepairRecipeUnlocked =
                    manufacturing.at("armor_repair_recipe_unlocked").get<bool>();
            }
            else if (manufacturing.contains("armor_repair_recipe_unlocked"))
            {
                return {SaveLoadStatus::Failed, std::nullopt,
                        "armor repair unlock requires schema 64 and compatible content"};
            }
            if (!manufacturing.at("active_order").is_null())
            {
                const Json &order = manufacturing.at("active_order");
                BaseManufacturingOrder active;
                active.jobId = order.at("job_id").get<BaseServiceJobId>();
                active.recipeDefinitionId =
                    BaseManufacturingRecipeDefinitionId{
                        order.at("recipe_definition_id").get<std::string>()};
                if (!armorContract &&
                    (active.recipeDefinitionId == kArmorRepairResearchId ||
                     active.recipeDefinitionId == kArmorRepairRecipeId))
                {
                    return {SaveLoadStatus::Failed, std::nullopt,
                            "armor repair workshop order requires schema 64 and compatible content"};
                }
                if (!fractureContract && active.recipeDefinitionId == kRaidFieldSplintRecipeId)
                    throw std::invalid_argument("field splint workshop order requires schema 72 and content 90");
                if (!illuminationContract && active.recipeDefinitionId == kThrownIlluminationRecipeId)
                {
                    return {SaveLoadStatus::Failed, std::nullopt,
                            "field flare manufacturing requires schema 65 and content 81"};
                }
                if ((schemaVersion < 66 || !supportsFreightBreachContent(contentVersion)) &&
                    active.recipeDefinitionId == kFreightBreachRecipeId)
                    return {SaveLoadStatus::Failed, std::nullopt,
                        "freight breach order requires schema 66 and compatible content"};
                active.committedWorkers = order.at(
                    "committed_workers").get<std::uint32_t>();
                active.workerProfession = schemaVersion >= 19
                    ? parseRequiredProfession(order.at("worker_profession"))
                    : BaseResidentProfession::Engineering;
                active.startedWorldMinute = order.at(
                    "started_world_minute").get<std::uint64_t>();
                active.completionWorldMinute = order.at(
                    "completion_world_minute").get<std::uint64_t>();
                active.inputAssetIds = order.at(
                    "input_asset_ids").get<std::vector<AssetInstanceId>>();
                active.outputAssetId = order.at(
                    "output_asset_id").get<AssetInstanceId>();
                active.outputReady = order.at("output_ready").get<bool>();
                if (order.contains("expedite_minutes_saved"))
                {
                    if (schemaVersion < 75 || !supportsWorkshopExpediteContent(contentVersion))
                        throw std::invalid_argument{"expedited workshop order requires schema 75 and compatible content"};
                    const auto &saved = order.at("expedite_minutes_saved");
                    if (!saved.is_number_unsigned() || saved.get<std::uint64_t>() == 0 ||
                        saved.get<std::uint64_t>() > std::numeric_limits<std::uint32_t>::max())
                        throw std::invalid_argument{"invalid workshop expedite saving"};
                    active.expediteMinutesSaved = saved.get<std::uint32_t>();
                }
                if (order.contains("emergency_power_bonus_minutes"))
                    active.emergencyPowerBonusMinutes = powerInteger<std::uint32_t>(
                        order.at("emergency_power_bonus_minutes"));
                profile.baseManufacturing.activeOrder = std::move(active);
            }
        }
        if (schemaVersion >= 18)
        {
            profile.baseMorale = parseBaseMorale(
                payload.at("base_morale"));
            profile.baseCommunityEvent = parseBaseCommunityEvent(
                payload.at("base_community_event"));
        }
        else
        {
            profile.baseMorale = BaseMoraleState{};
            profile.baseMorale.resolvedDayCount =
                projectWorldClock(profile.worldClock).completedDays;
            static_cast<void>(synchronizeBaseCommunityEventThrough(
                profile,
                content));
        }
        if (schemaVersion >= 19)
        {
            const Json &workforce = payload.at("base_workforce");
            profile.baseWorkforce.workshopWorker = parseOptionalProfession(
                workforce.at("workshop_worker"));
            profile.baseWorkforce.medicalWorker = parseOptionalProfession(
                workforce.at("medical_worker"));
        }
        else
        {
            profile.baseWorkforce.workshopWorker =
                profile.baseManufacturing.activeOrder.has_value()
                ? std::optional<BaseResidentProfession>{
                      BaseResidentProfession::Engineering}
                : std::optional<BaseResidentProfession>{
                      BaseResidentProfession::Engineering};
            profile.baseWorkforce.medicalWorker =
                profile.residentMedical.activeTreatment.has_value()
                ? std::optional<BaseResidentProfession>{
                      BaseResidentProfession::Medical}
                    : std::optional<BaseResidentProfession>{
                          BaseResidentProfession::Medical};
        }
        profile.regionalOperations = schemaVersion >= 27
            ? parseRegionalOperations(
                  payload.at("regional_operations"), content, schemaVersion)
            : defaultRegionalOperations(content);
        profile.baseSiege = schemaVersion >= 32
            ? parseBaseSiege(payload.at("base_siege"), schemaVersion)
            : defaultBaseSiege(profile.worldClock);
        if (schemaVersion >= 47)
            profile.baseFortifications = parseBaseFortificationsJson(payload.at("base_fortifications"));
        if (schemaVersion >= 48 && !payload.at("base_defense_warning").is_null())
        {
            const auto &warning = payload.at("base_defense_warning");
            profile.baseDefenseWarning = BaseDefenseWarningSnapshot{
                warning.at("event_id").get<std::string>(), {}};
            if (!warning.at("layout").is_null())
                profile.baseDefenseWarning->layout = parseBaseDefenseForSchema(warning.at("layout"), schemaVersion);
        }
        if (schemaVersion >= 46 && !payload.at("active_base_defense").is_null())
            profile.activeBaseDefense = parseBaseDefenseForSchema(payload.at("active_base_defense"), schemaVersion);
        if(schemaVersion<54 && ((profile.activeBaseDefense && profile.activeBaseDefense->meleeRecoverySeconds>0) ||
            (profile.baseDefenseWarning && profile.baseDefenseWarning->layout && profile.baseDefenseWarning->layout->meleeRecoverySeconds>0)))
            return {SaveLoadStatus::Failed,std::nullopt,"melee checkpoint requires schema 54"};
        if (schemaVersion < 33)
        {
            normalizeBaseThreatCapacity(profile.baseSiege);
        }
        if (schemaVersion >= 42)
        {
            const Json &perimeter = payload.at("home_perimeter");
            for (const Json &site : perimeter.at("sites"))
            {
                HomePerimeterSiteSnapshot snapshot;
                snapshot.baseSiteDefinitionId =
                    RegionalBaseSiteDefinitionId{
                        site.at("site_definition_id").get<std::string>()};
                snapshot.cycleIndex =
                    site.at("cycle_index").get<std::uint64_t>();
                snapshot.seed = site.at("seed").get<std::uint64_t>();
                snapshot.lootAssetIds =
                    site.at("loot_asset_ids")
                        .get<std::vector<AssetInstanceId>>();
                for (const Json &enemy : site.at("enemies"))
                {
                    snapshot.enemies.push_back(
                        HomePerimeterEnemySnapshot{
                            enemy.at("local_id").get<std::uint32_t>(),
                            {enemy.at("spawn_x").get<float>(),
                             enemy.at("spawn_y").get<float>()},
                            {enemy.at("position_x").get<float>(),
                             enemy.at("position_y").get<float>()},
                            {enemy.at("size_x").get<float>(),
                             enemy.at("size_y").get<float>()},
                            enemy.at("maximum_health").get<int>(),
                            enemy.at("health").get<int>()});
                }
                if (!profile.homePerimeter.sites.emplace(
                        snapshot.baseSiteDefinitionId,
                        std::move(snapshot)).second)
                {
                    return {SaveLoadStatus::Failed, std::nullopt,
                            "Home perimeter site is duplicated"};
                }
            }
            if (!perimeter.at("active_outing").is_null())
            {
                const Json &active = perimeter.at("active_outing");
                profile.homePerimeter.activeOuting =
                    HomePerimeterOutingState{
                        active.at("outing_id").get<std::string>(),
                        RegionalBaseSiteDefinitionId{
                            active.at("site_definition_id")
                                .get<std::string>()},
                        active.at("cycle_index").get<std::uint64_t>()};
            }
            for (const Json &result : perimeter.at("committed_results"))
            {
                const std::string resultId = result.get<std::string>();
                if (resultId.empty() ||
                    !profile.homePerimeter.committedResults
                         .insert(resultId).second)
                {
                    return {SaveLoadStatus::Failed, std::nullopt,
                            "Home perimeter result history is invalid"};
                }
            }
        }
        if (schemaVersion >= 20)
        {
            for (const Json &entry :
                 payload.at("raid_intelligence_archive"))
            {
                const MapDefinitionId mapId{
                    entry.at("map_definition_id").get<std::string>()};
                std::array<std::uint32_t, kRaidIntelligenceCategoryCount>
                    counts{
                        entry.at("transport").get<std::uint32_t>(),
                        entry.at("resource").get<std::uint32_t>(),
                        entry.at("enemy").get<std::uint32_t>()};
                if (!profile.raidIntelligence.counts.emplace(
                        mapId, counts).second)
                {
                    return {SaveLoadStatus::Failed, std::nullopt,
                            "Raid intelligence archive is duplicated"};
                }
            }
        }
        if (schemaVersion >= 23)
        {
            for (const Json &entry :
                 payload.at("raid_interior_intelligence"))
            {
                const RaidSpaceDefinitionId interiorId{
                    entry.get<std::string>()};
                if (!profile.raidInteriorIntelligence.knownLayouts
                         .insert(interiorId).second)
                {
                    return {SaveLoadStatus::Failed, std::nullopt,
                            "Raid interior intelligence is duplicated"};
                }
            }
        }
        profile.assets.setNextAssetIdForLoad(
            payload.at("next_asset_id").get<AssetInstanceId>());

        for (const Json &transaction : payload.at("committed_transactions"))
        {
            const std::string value = transaction.get<std::string>();
            if (value.empty() || !profile.committedTransactions.insert(value).second)
            {
                return {SaveLoadStatus::Failed, std::nullopt, "transaction history is invalid"};
            }
        }

        if (schemaVersion >= 2)
        {
            for (const Json &settlement : payload.at("committed_settlements"))
            {
                const std::string value = settlement.get<std::string>();
                if (value.empty() || !profile.committedSettlements.insert(value).second)
                {
                    return {SaveLoadStatus::Failed, std::nullopt,
                            "settlement history is invalid"};
                }
            }
        }
        if (fireSupportContract)
        {
            const auto &replacement = payload.at("fire_support_replacement");
            if (!replacement.is_null())
                profile.fireSupportReplacement = RaidFireSupportReplacement{
                    replacement.at("death_settlement_id").get<std::string>(),
                    replacement.at("ready_world_minute").get<std::uint64_t>()};
        }
        else if (payload.contains("fire_support_replacement"))
            throw std::invalid_argument("fire-support replacement requires schema 74");
        if (rendezvousContract)
        {
            profile.nightRendezvousUnlocked =
                payload.at("night_rendezvous_unlocked").get<bool>();
            const auto &training = payload.at("active_engineering_training");
            if (!training.is_null())
            {
                profile.activeEngineeringTraining = BaseEngineeringTrainingOrder{
                    training.at("job_id").get<BaseServiceJobId>(),
                    training.at("remaining_minutes").get<std::uint32_t>(),
                    training.at("updated_through_world_minute").get<std::uint64_t>(),
                    training.at("input_asset_ids").get<std::vector<AssetInstanceId>>()};
            }
        }
        else if (payload.contains("night_rendezvous_unlocked") ||
                 payload.contains("active_engineering_training"))
        {
            throw std::invalid_argument("night rendezvous and training require schema 73 and content 91");
        }
        else if (supportsRaidNightRendezvousContent(content.contentVersion()))
        {
            profile.nightRendezvousUnlocked = !profile.committedSettlements.empty();
        }
        if (schemaVersion >= 13)
        {
            for (const Json &rescue : payload.at("committed_rescues"))
            {
                RescueDefinitionId id{rescue.get<std::string>()};
                if (id == kRaidNightRendezvousRescueId && !rendezvousContract)
                    throw std::invalid_argument("night rendezvous receipt requires schema 73 and content 91");
                if (!profile.committedRescues.insert(std::move(id)).second)
                {
                    return {SaveLoadStatus::Failed, std::nullopt,
                            "rescue history is invalid"};
                }
            }
        }
        if (schemaVersion >= 24)
        {
            for (const Json &value : payload.at("lost_raid_records"))
            {
                const auto outcome = parseRaidOutcome(
                    value.at("outcome").get<std::string>());
                if (!outcome.has_value())
                {
                    return {SaveLoadStatus::Failed, std::nullopt,
                            "lost Raid record outcome is invalid"};
                }
                LostRaidRecord record{
                    value.at("record_id").get<std::string>(),
                    value.at("raid_id").get<std::string>(),
                    value.at("settlement_id").get<std::string>(),
                    MapDefinitionId{value.at("map_definition_id")
                        .get<std::string>()},
                    value.at("difficulty").get<std::string>(),
                    *outcome,
                    value.at("created_world_minute").get<std::uint64_t>(),
                    value.at("subsequent_raid_settlement_count")
                        .get<std::uint32_t>()};
                record.kind = parseLostRecordKind(value, schemaVersion);
                if (!profile.lostRaidRecords.emplace(
                        record.recordId, record).second)
                {
                    return {SaveLoadStatus::Failed, std::nullopt,
                            "lost Raid record is duplicated"};
                }
            }
        }
        if (schemaVersion >= 25)
        {
            profile.nextRecoveryTaskId =
                payload.at("next_recovery_task_id")
                    .get<RecoveryTaskId>();
            if (!payload.at("recovery_task").is_null())
            {
                const Json &value = payload.at("recovery_task");
                const auto outcome = parseRaidOutcome(
                    value.at("outcome").get<std::string>());
                if (!outcome.has_value())
                {
                    return {SaveLoadStatus::Failed, std::nullopt,
                            "recovery task outcome is invalid"};
                }
                RecoveryTask task;
                task.taskId = value.at("task_id").get<RecoveryTaskId>();
                task.sourceRecord = LostRaidRecord{
                    value.at("record_id").get<std::string>(),
                    value.at("raid_id").get<std::string>(),
                    value.at("settlement_id").get<std::string>(),
                    MapDefinitionId{value.at("map_definition_id")
                        .get<std::string>()},
                    value.at("difficulty").get<std::string>(),
                    *outcome,
                    value.at("created_world_minute").get<std::uint64_t>(),
                    value.at("subsequent_raid_settlement_count")
                        .get<std::uint32_t>()};
                task.sourceRecord.kind = parseLostRecordKind(value, schemaVersion);
                task.paidCurrency =
                    value.at("paid_currency").get<std::uint32_t>();
                task.startedWorldMinute =
                    value.at("started_world_minute").get<std::uint64_t>();
                task.completionWorldMinute =
                    value.at("completion_world_minute").get<std::uint64_t>();
                task.readyForCollection =
                    value.at("ready_for_collection").get<bool>();
                for (const Json &assetId :
                     value.at("recovered_asset_ids"))
                {
                    if (!task.recoveredAssetIds.insert(
                            assetId.get<AssetInstanceId>()).second)
                    {
                        return {SaveLoadStatus::Failed, std::nullopt,
                                "recovery result contains duplicate assets"};
                    }
                }
                profile.recoveryTask = std::move(task);
            }
        }
        if (schemaVersion < 19)
        {
            const auto moveResidentsToProfession =
                [&profile](BaseResidentProfession profession,
                           std::uint32_t ordinaryCount,
                           std::uint32_t injuredCount)
            {
                if (profession == BaseResidentProfession::General)
                {
                    return;
                }
                const std::size_t general = static_cast<std::size_t>(
                    BaseResidentProfession::General);
                const std::size_t target = static_cast<std::size_t>(profession);
                const std::uint32_t movedResidents = std::min(
                    ordinaryCount,
                    profile.basePopulation.professionResidents[general]);
                profile.basePopulation.professionResidents[general] -=
                    movedResidents;
                profile.basePopulation.professionResidents[target] +=
                    movedResidents;
                const std::uint32_t movedInjured = std::min({
                    injuredCount,
                    profile.basePopulation.injuredByProfession[general],
                    movedResidents});
                profile.basePopulation.injuredByProfession[general] -=
                    movedInjured;
                profile.basePopulation.injuredByProfession[target] +=
                    movedInjured;
            };
            for (const MapDefinition &map : content.maps())
            {
                if (map.rescue.has_value() &&
                    profile.committedRescues.contains(map.rescue->id))
                {
                    moveResidentsToProfession(
                        map.rescue->profession,
                        map.rescue->ordinaryResidentCount,
                        map.rescue->injuredResidentCount);
                }
            }
            const auto ensureHealthyProfession =
                [&profile](BaseResidentProfession profession)
            {
                const std::size_t general = static_cast<std::size_t>(
                    BaseResidentProfession::General);
                const std::size_t target = static_cast<std::size_t>(profession);
                if (profile.basePopulation.professionResidents[target] >
                        profile.basePopulation.injuredByProfession[target] ||
                    profile.basePopulation.professionResidents[general] <=
                        profile.basePopulation.injuredByProfession[general])
                {
                    return;
                }
                --profile.basePopulation.professionResidents[general];
                ++profile.basePopulation.professionResidents[target];
            };
            if (profile.baseManufacturing.activeOrder.has_value())
            {
                ensureHealthyProfession(BaseResidentProfession::Engineering);
            }
            if (profile.residentMedical.activeTreatment.has_value())
            {
                ensureHealthyProfession(BaseResidentProfession::Medical);
                for (BaseResidentProfession profession : {
                         BaseResidentProfession::Medical,
                         BaseResidentProfession::Engineering,
                         BaseResidentProfession::Combat,
                         BaseResidentProfession::General})
                {
                    if (profile.basePopulation.injuredByProfession[
                            static_cast<std::size_t>(profession)] > 0U)
                    {
                        profile.residentMedical.activeTreatment
                            ->patientProfession = profession;
                        break;
                    }
                }
            }
        }

        const bool freightContract = schemaVersion >= 62 && crossMapFreightCompatibleContent(contentVersion);
        const bool fuelContract = schemaVersion >= 63 && supportsFuelExtractionContent(contentVersion);
        const auto assetLoad = parseAssetRegistry(profile.assets, payload.at("assets"), schemaVersion,
            freightContract, fuelContract, armorContract, illuminationContract, backpackContract, content);
        if (assetLoad.status == SaveLoadStatus::Failed) return assetLoad;

        if (schemaVersion >= 10 &&
            !payload.at("gunsmith_maintenance_job").is_null())
        {
            const Json &job = payload.at("gunsmith_maintenance_job");
            const Json &origin = job.at("return_origin");
            profile.gunsmithMaintenanceJob = GunsmithMaintenanceJob{
                job.at("job_id").get<BaseServiceJobId>(),
                job.at("weapon_asset_id").get<AssetInstanceId>(),
                GridPosition{
                    origin.at("x").get<int>(),
                    origin.at("y").get<int>()},
                job.at("started_world_minute").get<std::uint64_t>(),
                job.at("completion_world_minute").get<std::uint64_t>(),
                job.at("paid_currency").get<std::uint32_t>(),
                job.at("target_factory_durability_centi")
                    .get<std::uint32_t>()};
        }

        if (schemaVersion >= 2 && !payload.at("pending_raid").is_null())
        {
            const Json &value = payload.at("pending_raid");
            PendingRaidSnapshot raid;
            if (contentVersion == kGunsmithFirstBatchContentVersion && schemaVersion >= 75)
                raid.firstBatchItemSources = value.at("first_batch_item_sources").get<bool>();
            else if (value.contains("first_batch_item_sources"))
                throw std::invalid_argument{"unsupported Raid item sources"};
            if (schemaVersion >= 57 && !value.at("credential_extraction").is_null())
            {
                const Json &credential = value.at("credential_extraction");
                RaidCredentialExtractionSnapshot snapshot;
                snapshot.rulesVersion = credential.at("rules_version").get<std::string>();
                snapshot.unlockedAtDeploy = credential.at("unlocked_at_deploy").get<bool>();
                snapshot.investigationCompleted = credential.at("investigation_completed").get<bool>();
                snapshot.definition = RaidCredentialExtractionDefinition{
                    RaidExtractionPermissionDefinitionId{credential.at("permission_id").get<std::string>()},
                    credential.at("investigation_point_id").get<std::string>(),
                    RaidSpaceDefinitionId{credential.at("investigation_space_id").get<std::string>()},
                    parseVector(credential.at("investigation_point")),
                    credential.at("investigation_radius").get<float>(),
                    credential.at("investigation_duration_seconds").get<float>(),
                    ContentRect{parseVector(credential.at("extraction_point").at("position")),
                                parseVector(credential.at("extraction_point").at("size"))},
                    credential.at("extraction_duration_seconds").get<float>()};
                raid.credentialExtraction = std::move(snapshot);
            }
            else if (schemaVersion < 57 && value.contains("credential_extraction"))
                return {SaveLoadStatus::Failed, std::nullopt, "Raid credential snapshot requires schema 57"};
            raid.raidId = value.at("raid_id").get<std::string>();
            raid.settlementId = value.at("settlement_id").get<std::string>();
            raid.rulesVersion = value.at("rules_version").get<std::string>();
            if (value.contains("backpack_recovery_enabled"))
            {
                const auto &enabled = value.at("backpack_recovery_enabled");
                if (!backpackContract || !enabled.is_boolean())
                    return {SaveLoadStatus::Failed, std::nullopt,
                        "Raid backpack recovery requires a boolean in schema 66 and compatible backpack recovery content"};
                raid.backpackRecoveryEnabled = enabled.get<bool>();
            }
            if (value.contains("freight_breach_enabled"))
            {
                const auto &enabled = value.at("freight_breach_enabled");
                if (schemaVersion < 66 || !supportsFreightBreachContent(contentVersion) ||
                    !enabled.is_boolean())
                    return {SaveLoadStatus::Failed, std::nullopt,
                        "freight breach requires a boolean in schema 66 and compatible content"};
                raid.freightBreachEnabled = enabled.get<bool>();
            }
            if (value.contains("hospital_medical_reserve_enabled"))
            {
                const auto &enabled = value.at("hospital_medical_reserve_enabled");
                if (!reserveContract || !enabled.is_boolean())
                    throw std::invalid_argument{"hospital medical reserve snapshot requires schema 68"};
                raid.hospitalMedicalReserveEnabled = enabled.get<bool>();
            }
            if (value.contains("field_intelligence_trade"))
            {
                if (!fieldTradeContract)
                    throw std::invalid_argument{"field intelligence trade snapshot requires compatible schema 69 or later"};
                const auto &trade = value.at("field_intelligence_trade");
                const auto category = trade.at("extra_category").get<std::string>();
                const auto &balance = trade.at("balance");
                if ((category != "resource" && category != "enemy") ||
                    !balance.is_number_unsigned() || balance.get<std::uint64_t>() > kFieldIntelligenceSalePrice)
                    throw std::invalid_argument{"invalid field intelligence trade snapshot"};
                raid.fieldIntelligenceTrade = RaidFieldIntelligenceTrade{
                    parseVector(trade.at("position")),
                    category == "resource" ? RaidIntelligenceCategory::Resource : RaidIntelligenceCategory::Enemy,
                    balance.get<std::uint32_t>(),
                    trade.at("file_sold").get<bool>(),
                    trade.at("frontier_transport_purchased").get<bool>(),
                    trade.at("transport_purchased").get<bool>(),
                    trade.at("extra_purchased").get<bool>()};
                if (trade.contains("bartered"))
                {
                    const auto &claimed = trade.at("bartered");
                    if (schemaVersion < 75 || !supportsFieldBarterContent(contentVersion) ||
                        !claimed.is_array() || claimed.size() != 2U ||
                        !claimed.at(0).is_boolean() || !claimed.at(1).is_boolean())
                        throw std::invalid_argument{"invalid field barter snapshot"};
                    raid.fieldIntelligenceTrade->bartered = claimed.get<std::array<bool, 2>>();
                }
            }
            if (value.contains("hospital_night_vision_loot"))
            {
                if (schemaVersion < 61 || !hospitalNightCompatibleContent(contentVersion))
                    return {SaveLoadStatus::Failed, std::nullopt, "hospital night vision Loot requires schema 61 and compatible content"};
                raid.hospitalNightVisionLoot = value.at("hospital_night_vision_loot").get<bool>();
            }
            if (value.contains("freight_key_loot_slot_id") || value.contains("sealed_freight_crate"))
            {
                if (!freightContract)
                    return {SaveLoadStatus::Failed, std::nullopt, "freight Loot requires schema 62 and compatible content"};
                if (value.contains("freight_key_loot_slot_id"))
                    raid.freightKeyLootSlotId = value.at("freight_key_loot_slot_id").get<std::string>();
                if (value.contains("sealed_freight_crate"))
                {
                    const auto &sealed = value.at("sealed_freight_crate");
                    raid.sealedFreightCrate = RaidSealedFreightCrateSnapshot{
                        parseNonzeroAssetId(sealed.at("container_asset_id")), sealed.at("unlocked").get<bool>()};
                }
            }
            if (value.contains("fuel_extraction_loot_asset_id"))
            {
                if (!fuelContract)
                    return {SaveLoadStatus::Failed, std::nullopt, "fuel extraction requires schema 63 and compatible content"};
                raid.fuelExtractionLootAssetId = parseNonzeroAssetId(value.at("fuel_extraction_loot_asset_id"));
            }
            if (raid.rulesVersion == kRaidRunnerRulesVersion &&
                (schemaVersion < 58 || !runnerCompatibleContent(contentVersion)))
                return {SaveLoadStatus::Failed, std::nullopt, "runner Raid requires schema 58+ and compatible content 73 or later"};
            raid.mapDefinitionId = MapDefinitionId{
                value.at("map_definition_id").get<std::string>()};
            raid.seed = value.at("seed").get<std::uint64_t>();
            raid.spawnExtractionPairId =
                value.at("spawn_extraction_pair_id").get<std::string>();
            raid.enemyDeploymentId = EnemyDeploymentDefinitionId{
                value.at("enemy_deployment_id").get<std::string>()};
            raid.playerSpawn = parseVector(value.at("player_spawn"));
            raid.extractionPoint = ContentRect{
                parseVector(value.at("extraction_point").at("position")),
                parseVector(value.at("extraction_point").at("size"))};
            for (const Json &enemy : value.at("enemies"))
            {
                raid.enemies.push_back(RaidEnemySnapshot{
                    parseVector(enemy.at("position")),
                    parseVector(enemy.at("size")),
                    enemy.at("maximum_health").get<int>(),
                    schemaVersion >= 22
                        ? RaidSpaceDefinitionId{
                              enemy.at("space_id").get<std::string>()}
                        : outdoorRaidSpaceId(),
                    schemaVersion >= 37
                        ? enemy.at("encounter_group_instance_id")
                              .get<std::string>()
                        : std::string{}});
                if (schemaVersion >= 52) raid.enemies.back().sourceEnemyId = enemy.at("source_enemy_id").get<std::string>();
                else if (enemy.contains("source_enemy_id") && !enemy.at("source_enemy_id").get<std::string>().empty())
                    return {SaveLoadStatus::Failed, std::nullopt, "legacy schema contains a corpse source"};
                if (enemy.contains("torso_armor")) {
                    if (schemaVersion < 50) throw std::invalid_argument("legacy enemy cannot contain armor");
                    const auto &armor = enemy.at("torso_armor");
                    raid.enemies.back().torsoArmor = EnemyArmorState{armor.at(0).get<int>(), armor.at(1).get<std::uint32_t>(), armor.at(2).get<std::uint32_t>()};
                }
                if (schemaVersion >= 58 && raid.rulesVersion == kRaidRunnerRulesVersion &&
                    (!enemy.contains("variant") || enemy.at("variant").is_null()))
                    return {SaveLoadStatus::Failed, std::nullopt, "runner Raid is missing a frozen enemy variant"};
                if (enemy.contains("variant") && !enemy.at("variant").is_null())
                {
                    if (schemaVersion < 58)
                        return {SaveLoadStatus::Failed, std::nullopt, "legacy Raid cannot acquire enemy variants"};
                    const auto variant = parseEnemyVariantSnapshotJson(enemy.at("variant"));
                    if (variant.kind == EnemyVariantKind::LowLunge)
                    {
                        if (!fractureContract)
                            throw std::invalid_argument("hospital low-lunge enemy requires schema 72 and content 90");
                    }
                    else if (raid.rulesVersion != kRaidRunnerRulesVersion)
                        return {SaveLoadStatus::Failed, std::nullopt, "legacy Raid cannot acquire enemy variants"};
                    raid.enemies.back().variant = variant;
                }
            }
            if (schemaVersion >= 37)
            {
                for (const Json &entry : value.at("encounter_groups"))
                {
                    RaidEncounterGroupSnapshot group;
                    group.instanceId =
                        entry.at("instance_id").get<std::string>();
                    group.definitionId =
                        entry.at("definition_id").get<std::string>();
                    const std::uint32_t kind =
                        entry.at("kind").get<std::uint32_t>();
                    if (kind > static_cast<std::uint32_t>(
                                   RaidEncounterKind::Ambush))
                    {
                        return {SaveLoadStatus::Failed, std::nullopt,
                                "Raid encounter kind is invalid"};
                    }
                    group.kind = static_cast<RaidEncounterKind>(kind);
                    group.spaceId = RaidSpaceDefinitionId{
                        entry.at("space_id").get<std::string>()};
                    group.homePosition =
                        parseVector(entry.at("home_position"));
                    for (const Json &point : entry.at("patrol_points"))
                        group.patrolPoints.push_back(parseVector(point));
                    group.memberEnemyIndices =
                        entry.at("member_enemy_indices")
                            .get<std::vector<std::uint32_t>>();
                    group.activationDistance =
                        entry.at("activation_distance").get<float>();
                    raid.encounterGroups.push_back(std::move(group));
                }
            }
            for (const Json &entry : value.at("loot"))
            {
                const AssetInstanceId assetId =
                    entry.at("asset_id").get<AssetInstanceId>();
                const AssetRecord *legacyAsset = profile.assets.find(assetId);
                const ItemDefinitionId definitionId = schemaVersion >= 7
                    ? ItemDefinitionId{entry.at("definition_id").get<std::string>()}
                    : (legacyAsset != nullptr ? legacyAsset->definitionId : ItemDefinitionId{});
                if (!fractureContract && definitionId == kRaidFieldSplintId)
                    throw std::invalid_argument("frozen field splint requires schema 72 and content 90");
                if (!fuelContract && definitionId == kRaidFuelCanId)
                    return {SaveLoadStatus::Failed, std::nullopt, "frozen fuel Loot requires schema 63 and compatible content"};
                if (!armorContract && definitionId == kArmorRepairBlueprintId)
                    return {SaveLoadStatus::Failed, std::nullopt, "frozen armor repair blueprint requires schema 64 and compatible content"};
                if (!illuminationContract && definitionId == kThrownIlluminationItemId)
                    return {SaveLoadStatus::Failed, std::nullopt, "frozen field flare requires schema 65 and content 81"};
                raid.loot.push_back(RaidLootSnapshot{
                    assetId,
                    definitionId,
                    schemaVersion >= 7
                        ? entry.at("quantity").get<std::uint32_t>()
                        : (legacyAsset != nullptr ? legacyAsset->quantity : 0U),
                    entry.at("slot_index").get<std::uint32_t>(),
                    parseVector(entry.at("position")),
                    entry.value("requires_high_risk", false),
                    schemaVersion >= 7
                        ? entry.at("collected").get<bool>()
                        : (legacyAsset != nullptr &&
                           assetIsCarried(profile, assetId)),
                    schemaVersion >= 22
                        ? RaidSpaceDefinitionId{
                              entry.at("space_id").get<std::string>()}
                        : outdoorRaidSpaceId(),
                    schemaVersion >= 36
                        ? entry.at("resource_point_instance_id")
                              .get<std::string>()
                        : std::string{},
                    schemaVersion >= 36
                        ? entry.at("resource_point_slot_index")
                              .get<std::uint32_t>()
                        : 0U});
            }
            if (schemaVersion >= 51)
            {
                for (std::size_t i{}; i < raid.loot.size(); ++i)
                    raid.loot[i].sceneContainerAssetId = value.at("loot")[i].at("scene_container_asset_id").get<AssetInstanceId>();
                if (!value.at("starting_assets").is_null())
                {
                    raid.startingAssets.emplace();
                    const auto &baseline = value.at("starting_assets");
                    raid.startingAssets->setNextAssetIdForLoad(baseline.at("next_asset_id").get<AssetInstanceId>());
                    const auto loaded = parseAssetRegistry(*raid.startingAssets, baseline.at("assets"), schemaVersion,
                        freightContract, fuelContract, armorContract, illuminationContract, false, content);
                    if (loaded.status == SaveLoadStatus::Failed) return loaded;
                }
            }
            if (schemaVersion >= 52)
                for (std::size_t i{}; i < raid.loot.size(); ++i)
                    raid.loot[i].corpseContainerAssetId = value.at("loot")[i].at("corpse_container_asset_id").get<AssetInstanceId>();
            else
                for (const auto &loot : value.at("loot"))
                    if (loot.contains("corpse_container_asset_id") && loot.at("corpse_container_asset_id").get<AssetInstanceId>())
                        return {SaveLoadStatus::Failed, std::nullopt, "legacy schema contains a corpse origin"};
            raid.carriedRootAssetIds =
                value.at("carried_root_asset_ids")
                    .get<std::vector<AssetInstanceId>>();
            raid.startingHealth = value.at("starting_health").get<int>();
            if (schemaVersion >= 4)
            {
                const Json &medical = value.at("starting_medical_status");
                const std::uint32_t bleeding =
                    medical.at("bleeding").get<std::uint32_t>();
                if (bleeding > static_cast<std::uint32_t>(
                        BleedingSeverity::Heavy))
                {
                    return {SaveLoadStatus::Failed, std::nullopt,
                            "starting bleeding severity is invalid"};
                }
                if (!fractureContract && medical.contains("leg_fractured"))
                    throw std::invalid_argument("legacy Raid contains a starting fracture field");
                raid.startingMedicalStatus = MedicalStatusState{
                    static_cast<BleedingSeverity>(bleeding),
                    medical.at("light_bleeding_remaining_ms")
                        .get<std::uint32_t>(),
                    medical.at("bleeding_damage_remaining_ms")
                        .get<std::uint32_t>(),
                    medical.at("painkiller_remaining_ms")
                        .get<std::uint32_t>(),
                    medical.at("pain_scream_remaining_ms")
                        .get<std::uint32_t>(),
                    fractureContract && medical.at("leg_fractured").get<bool>()};
            }
            if (schemaVersion >= 20)
            {
                const Json &intelligence = value.at("intelligence");
                raid.intelligence.set(
                    RaidIntelligenceCategory::Transport,
                    intelligence.at("transport").get<bool>());
                raid.intelligence.set(
                    RaidIntelligenceCategory::Resource,
                    intelligence.at("resource").get<bool>());
                raid.intelligence.set(
                    RaidIntelligenceCategory::Enemy,
                    intelligence.at("enemy").get<bool>());
            }
            if (schemaVersion >= 38 &&
                !value.at("high_risk_crisis").is_null())
            {
                const Json &crisisValue = value.at("high_risk_crisis");
                RaidHighRiskCrisisSnapshot crisis;
                crisis.definitionId =
                    crisisValue.at("definition_id").get<std::string>();
                crisis.displayName =
                    crisisValue.at("display_name").get<std::string>();
                crisis.warning =
                    crisisValue.at("warning").get<std::string>();
                crisis.districtInstanceId =
                    crisisValue.at("district_instance_id")
                        .get<std::uint16_t>();
                crisis.resourcePointInstanceId =
                    crisisValue.at("resource_point_instance_id")
                        .get<std::string>();
                crisis.focusArea = ContentRect{
                    parseVector(crisisValue.at("focus_area").at("position")),
                    parseVector(crisisValue.at("focus_area").at("size"))};
                crisis.initialWaveDelaySeconds =
                    crisisValue.at("initial_wave_delay_seconds").get<float>();
                crisis.waveIntervalSeconds =
                    crisisValue.at("wave_interval_seconds").get<float>();
                crisis.waveSize =
                    crisisValue.at("wave_size").get<std::uint32_t>();
                crisis.activeEnemyCap =
                    crisisValue.at("active_enemy_cap").get<std::uint32_t>();
                crisis.advancedLootTableId = LootTableDefinitionId{
                    crisisValue.at("advanced_loot_table_id")
                        .get<std::string>()};
                for (const Json &spawn :
                     crisisValue.at("pressure_spawns"))
                {
                    crisis.pressureSpawns.push_back({
                        spawn.at("anchor_id").get<std::string>(),
                        parseVector(spawn.at("position")),
                        parseVector(spawn.at("size")),
                        spawn.at("maximum_health").get<int>()});
                }
                if (crisisValue.contains("road_blockade"))
                {
                    if (!blockadeContract)
                        throw std::invalid_argument{"road blockade requires compatible schema 70 or 71"};
                    const auto &blockade = crisisValue.at("road_blockade");
                    const auto &bounds = blockade.at("bounds");
                    const auto &corners = blockade.at("detour_corners");
                    if (!corners.is_array() || corners.size() != 2U)
                        throw std::invalid_argument{"road blockade requires two detour corners"};
                    crisis.roadBlockade = RaidRoadBlockadeSnapshot{
                        {parseVector(bounds.at("position")), parseVector(bounds.at("size"))},
                        parseVector(blockade.at("route_entry")),
                        parseVector(blockade.at("route_exit")),
                        blockade.at("detour_extra_distance").get<float>(),
                        {parseVector(corners.at(0)), parseVector(corners.at(1))}};
                }
                raid.highRiskCrisis = std::move(crisis);
            }
            if (schemaVersion >= 21)
            {
                const Json &layout = value.at("spatial_layout");
                for (const Json &blocker :
                     layout.at("ballistic_blockers"))
                {
                    raid.spatialLayout.ballisticBlockers.push_back(
                        ContentRect{
                            parseVector(blocker.at("position")),
                            parseVector(blocker.at("size"))});
                }
                raid.spatialLayout.generationAttempt =
                    layout.at("generation_attempt").get<std::uint32_t>();
                raid.spatialLayout.layoutHash =
                    layout.at("layout_hash").get<std::uint64_t>();
                raid.spatialLayout.usedFallback =
                    layout.at("used_fallback").get<bool>();
                if (schemaVersion >= 34)
                {
                    raid.spatialLayout.layoutVersion =
                        layout.at("layout_version").get<std::uint32_t>();
                    const auto artVersion = layout.find("outdoor_surface_art");
                    raid.outdoorSurfacesV1 = artVersion != layout.end() &&
                        artVersion->is_number_integer() && *artVersion == 1;
                    if (layout.contains("road_network_v1"))
                    {
                        const auto &network = layout.at("road_network_v1");
                        if (!network.is_array() || network.empty() || network.size() > 8192)
                            return {SaveLoadStatus::Failed, std::nullopt, "Invalid road network"};
                        for (const auto &row : network)
                        {
                            if (!row.is_array() || row.size() != 5 ||
                                !std::all_of(row.begin(), row.end(), [](const Json &v) {
                                    return v.is_number_unsigned() && v.get<std::uint64_t>() <= 400;
                                }))
                                return {SaveLoadStatus::Failed, std::nullopt,
                                        "Invalid road segment"};
                            RaidRoadSegment s{row[0].get<int>(),
                                              row[1].get<int>(),
                                              row[2].get<int>(),
                                              row[3].get<int>(),
                                              {}};
                            const int k = row[4].get<int>();
                            if (k > 2 || s.y2 > 225 || s.x2 < s.x1 || s.y2 < s.y1 ||
                                ((s.x1 == s.x2) == (s.y1 == s.y2)))
                                return {SaveLoadStatus::Failed, std::nullopt,
                                        "Invalid road geometry"};
                            s.kind = static_cast<RaidOutdoorRoadKind>(k);
                            raid.spatialLayout.roadNetwork.push_back(s);
                        }
                    }
                    for (const Json &road : layout.at("road_cells"))
                    {
                        const std::uint32_t kind =
                            road.at("kind").get<std::uint32_t>();
                        if (kind > static_cast<std::uint32_t>(
                                RaidOutdoorRoadKind::Primary))
                        {
                            return {SaveLoadStatus::Failed, std::nullopt,
                                    "Raid road kind is invalid"};
                        }
                        raid.spatialLayout.roadCells.push_back({
                            road.at("column").get<std::uint16_t>(),
                            road.at("row").get<std::uint16_t>(),
                            static_cast<RaidOutdoorRoadKind>(kind)});
                    }
                    const std::uint32_t fallbackReason =
                        layout.at("fallback_reason").get<std::uint32_t>();
                    if (fallbackReason > static_cast<std::uint32_t>(
                            RaidMapFallbackReason::AttemptsExhausted))
                    {
                        return {SaveLoadStatus::Failed, std::nullopt,
                                "Raid layout fallback reason is invalid"};
                    }
                    raid.spatialLayout.fallbackReason =
                        static_cast<RaidMapFallbackReason>(fallbackReason);
                }
                if (schemaVersion >= 35)
                {
                    for (const Json &district : layout.at("districts"))
                    {
                        const std::uint32_t kind =
                            district.at("kind").get<std::uint32_t>();
                        if (kind > static_cast<std::uint32_t>(
                                RaidDistrictKind::RoadsideService))
                        {
                            return {SaveLoadStatus::Failed, std::nullopt,
                                    "Raid district kind is invalid"};
                        }
                        RaidDistrictSnapshot snapshot;
                        snapshot.instanceId = district.at("instance_id")
                            .get<std::uint16_t>();
                        snapshot.definitionId = district.at("definition_id")
                            .get<std::string>();
                        snapshot.displayName = district.at("display_name")
                            .get<std::string>();
                        snapshot.kind = static_cast<RaidDistrictKind>(kind);
                        snapshot.labelPosition = parseVector(
                            district.at("label_position"));
                        for (const Json &cell : district.at("cells"))
                        {
                            snapshot.cells.push_back({
                                cell.at("row").get<std::uint16_t>(),
                                cell.at("first_column")
                                    .get<std::uint16_t>(),
                                cell.at("length").get<std::uint16_t>()});
                        }
                        raid.spatialLayout.districts.push_back(
                            std::move(snapshot));
                    }
                    for (const Json &span : layout.at("terrain_spans"))
                    {
                        const std::uint32_t kind =
                            span.at("kind").get<std::uint32_t>();
                        if (kind > static_cast<std::uint32_t>(
                                RaidTerrainKind::Puddle))
                        {
                            return {SaveLoadStatus::Failed, std::nullopt,
                                    "Raid terrain kind is invalid"};
                        }
                        raid.spatialLayout.terrainSpans.push_back({
                            span.at("row").get<std::uint16_t>(),
                            span.at("first_column").get<std::uint16_t>(),
                            span.at("length").get<std::uint16_t>(),
                            static_cast<RaidTerrainKind>(kind)});
                    }
                    for (const Json &prop : layout.at("props"))
                    {
                        const std::uint32_t kind =
                            prop.at("kind").get<std::uint32_t>();
                        const std::uint32_t state =
                            prop.at("state").get<std::uint32_t>();
                        if (kind > static_cast<std::uint32_t>(
                                RaidOutdoorPropKind::Debris) ||
                            state > static_cast<std::uint32_t>(
                                RaidOutdoorPropState::Abandoned))
                        {
                            return {SaveLoadStatus::Failed, std::nullopt,
                                    "Raid outdoor prop is invalid"};
                        }
                        const Json &bounds = prop.at("bounds");
                        raid.spatialLayout.props.push_back({
                            prop.at("instance_id").get<std::uint32_t>(),
                            static_cast<RaidOutdoorPropKind>(kind),
                            static_cast<RaidOutdoorPropState>(state),
                            {parseVector(bounds.at("position")),
                             parseVector(bounds.at("size"))},
                            prop.at("quarter_turns").get<std::uint8_t>(),
                            prop.at("collidable").get<bool>()});
                    }
                    for (const Json &anchor :
                         layout.at("anchor_placements"))
                    {
                        const std::uint32_t kind =
                            anchor.at("kind").get<std::uint32_t>();
                        if (kind > static_cast<std::uint32_t>(
                                schemaVersion >= 57
                                    ? RaidMapAnchorKind::CredentialExtraction
                                    : schemaVersion >= 36
                                    ? RaidMapAnchorKind::ResourcePoint
                                    : RaidMapAnchorKind::InteriorEntrance))
                        {
                            return {SaveLoadStatus::Failed, std::nullopt,
                                    "Raid anchor kind is invalid"};
                        }
                        const Json &bounds = anchor.at("bounds");
                        raid.spatialLayout.anchorPlacements.push_back({
                            anchor.at("id").get<std::string>(),
                            static_cast<RaidMapAnchorKind>(kind),
                            {parseVector(bounds.at("position")),
                             parseVector(bounds.at("size"))},
                            anchor.at("district_instance_id")
                                .get<std::uint16_t>()});
                    }
                    for (const Json &landmark : layout.at("landmarks"))
                    {
                        RaidLandmarkPlacementSnapshot snapshot;
                        snapshot.definitionId = landmark.at("definition_id")
                            .get<std::string>();
                        snapshot.displayName = landmark.at("display_name")
                            .get<std::string>();
                        snapshot.bounds = {
                            parseVector(landmark.at("bounds").at("position")),
                            parseVector(landmark.at("bounds").at("size"))};
                        snapshot.districtInstanceId =
                            landmark.at("district_instance_id")
                                .get<std::uint16_t>();
                        for (const Json &structure :
                             landmark.at("structures"))
                        {
                            snapshot.structures.push_back({
                                parseVector(structure.at("position")),
                                parseVector(structure.at("size"))});
                        }
                        for (const Json &socket :
                             landmark.at("road_sockets"))
                            snapshot.roadSockets.push_back(parseVector(socket));
                        raid.spatialLayout.landmarks.push_back(
                            std::move(snapshot));
                    }
                    if (schemaVersion >= 36)
                    {
                        for (const Json &resourcePoint :
                             layout.at("resource_points"))
                        {
                            const std::uint32_t kind = resourcePoint.at("kind")
                                .get<std::uint32_t>();
                            if (kind > static_cast<std::uint32_t>(
                                    RaidResourcePointKind::LandmarkSpecific))
                            {
                                return {SaveLoadStatus::Failed, std::nullopt,
                                        "Raid resource point kind is invalid"};
                            }
                            const Json &bounds = resourcePoint.at("bounds");
                            raid.spatialLayout.resourcePoints.push_back({
                                resourcePoint.at("instance_id")
                                    .get<std::string>(),
                                resourcePoint.at("definition_id")
                                    .get<std::string>(),
                                resourcePoint.at("display_name")
                                    .get<std::string>(),
                                static_cast<RaidResourcePointKind>(kind),
                                LootTableDefinitionId{resourcePoint.at(
                                    "loot_table_id").get<std::string>()},
                                resourcePoint.at("risk_tier")
                                    .get<std::uint32_t>(),
                                resourcePoint.at("capacity")
                                    .get<std::uint32_t>(),
                                {parseVector(bounds.at("position")),
                                 parseVector(bounds.at("size"))},
                                resourcePoint.at("district_instance_id")
                                    .get<std::uint16_t>(),
                                resourcePoint.at("landmark_definition_id")
                                    .get<std::string>()});
                        }
                    }
                }
            }
            else
            {
                MapDefinition legacyMap = content.map(raid.mapDefinitionId);
                if (legacyMap.id == kHospitalFloorplanMapId &&
                    isHospitalHybridLayoutVersion(legacyMap.proceduralOutdoor.layoutVersion))
                    legacyMap.proceduralOutdoor.layoutVersion = kHospitalLegacyOutdoorLayoutVersion;
                raid.spatialLayout = generateRaidMapLayout(
                    legacyMap,
                    raid.seed,
                    RaidMapGenerationAnchors{
                        raid.playerSpawn,
                        raid.extractionPoint,
                        {},
                        {}});
            }
            if (isHospitalHybridLayoutVersion(raid.spatialLayout.layoutVersion) &&
                (schemaVersion < 75 || !supportsHospitalHybridOutdoorContent(contentVersion)))
                return {SaveLoadStatus::Failed, std::nullopt, "incompatible hybrid hospital layout version"};
            if (schemaVersion >= 22)
            {
                for (const Json &interior : value.at("interiors"))
                {
                    RaidInteriorSnapshot snapshot;
                    snapshot.id = RaidSpaceDefinitionId{
                        interior.at("id").get<std::string>()};
                    snapshot.displayName =
                        interior.at("display_name").get<std::string>();
                    snapshot.layoutKnown = schemaVersion >= 23
                        ? interior.at("layout_known").get<bool>()
                        : false;
                    snapshot.worldSize =
                        parseVector(interior.at("world_size"));
                    snapshot.exteriorEntrance = ContentRect{
                        parseVector(interior.at("exterior_entrance")
                                        .at("position")),
                        parseVector(interior.at("exterior_entrance")
                                        .at("size"))};
                    snapshot.exteriorReturn =
                        parseVector(interior.at("exterior_return"));
                    snapshot.interiorSpawn =
                        parseVector(interior.at("interior_spawn"));
                    snapshot.interiorExit = ContentRect{
                        parseVector(interior.at("interior_exit")
                                        .at("position")),
                        parseVector(interior.at("interior_exit")
                                        .at("size"))};
                    for (const Json &blocker :
                         interior.at("ballistic_blockers"))
                    {
                        snapshot.ballisticBlockers.push_back(ContentRect{
                            parseVector(blocker.at("position")),
                            parseVector(blocker.at("size"))});
                    }
                    raid.interiors.push_back(std::move(snapshot));
                }
            }
            if (schemaVersion >= 9)
            {
                const Json &travel = value.at("travel");
                const Json &startingResources =
                    travel.at("starting_base_resources");
                raid.travel = RaidTravelSnapshot{
                    travel.at("outbound_minutes").get<std::uint32_t>(),
                    travel.at("return_minutes").get<std::uint32_t>(),
                    travel.at("failure_regroup_minutes")
                        .get<std::uint32_t>(),
                    WorldClockState{
                        travel.at("starting_world_clock")
                            .at("elapsed_world_minutes")
                            .get<std::uint64_t>()},
                    BaseResourceState{
                        BaseResourceBundle{
                            startingResources.at("food")
                                .get<std::uint32_t>(),
                            startingResources.at("hygiene")
                                .get<std::uint32_t>(),
                            startingResources.at("morale")
                                .get<std::uint32_t>(),
                            startingResources.at("security")
                                .get<std::uint32_t>()},
                        BaseResourceBundle{
                            startingResources.at("shortfall_food")
                                .get<std::uint32_t>(),
                            startingResources.at("shortfall_hygiene")
                                .get<std::uint32_t>(),
                            startingResources.at("shortfall_morale")
                                .get<std::uint32_t>(),
                            startingResources.at("shortfall_security")
                                .get<std::uint32_t>()},
                        startingResources.at(
                            "resolved_demand_cycle_count")
                            .get<std::uint64_t>()},
                    schemaVersion >= 11
                        ? (schemaVersion >= 43
                            ? parseBasePriority(
                                  travel.at("starting_base_priority"), schemaVersion)
                            : parseLegacyBasePriority(
                                  travel.at("starting_base_priority"),
                                  profile.basePopulation.ordinaryResidents))
                        : BasePriorityState{}};
                if (travel.contains("starting_emergency_power"))
                {
                    if (!powerContract) throw std::invalid_argument{"emergency power requires schema 67"};
                    raid.travel.startingEmergencyPower = parseEmergencyPower(travel.at("starting_emergency_power"));
                }
                if (travel.contains("starting_manufacturing_power_bonus_minutes"))
                {
                    if (!powerContract) throw std::invalid_argument{"emergency power requires schema 67"};
                    raid.travel.startingManufacturingPowerBonusMinutes = powerInteger<std::uint32_t>(
                        travel.at("starting_manufacturing_power_bonus_minutes"));
                }
                if (schemaVersion >= 11 && schemaVersion < 43)
                {
                    reconcileLegacyBasePriority(
                        raid.travel.startingBasePriority,
                        content);
                }
                if (schemaVersion < 11)
                {
                    ProfileState startingState = profile;
                    startingState.worldClock =
                        raid.travel.startingWorldClock;
                    startingState.basePriority = BasePriorityState{};
                    static_cast<void>(synchronizeBasePriorityThrough(
                        startingState,
                        content));
                    raid.travel.startingBasePriority =
                        startingState.basePriority;
                }
                if (schemaVersion >= 18)
                {
                    raid.travel.startingBaseMorale = parseBaseMorale(
                        travel.at("starting_base_morale"));
                    raid.travel.startingBaseCommunityEvent =
                        parseBaseCommunityEvent(
                            travel.at("starting_base_community_event"));
                }
                else
                {
                    raid.travel.startingBaseMorale = BaseMoraleState{};
                    raid.travel.startingBaseMorale.resolvedDayCount =
                        projectWorldClock(
                            raid.travel.startingWorldClock).completedDays;
                    ProfileState startingState;
                    startingState.profileId = profile.profileId;
                    startingState.worldClock =
                        raid.travel.startingWorldClock;
                    static_cast<void>(synchronizeBaseCommunityEventThrough(
                        startingState,
                        content));
                    raid.travel.startingBaseCommunityEvent =
                        startingState.baseCommunityEvent;
                }
                if (schemaVersion >= 20)
                {
                    for (const Json &entry : travel.at(
                             "starting_raid_intelligence_archive"))
                    {
                        const MapDefinitionId mapId{
                            entry.at("map_definition_id")
                                .get<std::string>()};
                        std::array<std::uint32_t,
                                   kRaidIntelligenceCategoryCount> counts{
                            entry.at("transport").get<std::uint32_t>(),
                            entry.at("resource").get<std::uint32_t>(),
                            entry.at("enemy").get<std::uint32_t>()};
                        if (!raid.travel.startingRaidIntelligence.counts
                                 .emplace(mapId, counts).second)
                        {
                            return {SaveLoadStatus::Failed, std::nullopt,
                                    "starting Raid intelligence is duplicated"};
                        }
                    }
                }
                else
                {
                    raid.travel.startingRaidIntelligence =
                        profile.raidIntelligence;
                }
                if (travel.contains("route_ids") &&
                    travel.contains("starting_regional_operations"))
                {
                    for (const Json &route : travel.at("route_ids"))
                    {
                        raid.travel.routeIds.emplace_back(
                            route.get<std::string>());
                    }
                    raid.travel.startingRegionalOperations =
                        parseRegionalOperations(
                            travel.at("starting_regional_operations"),
                            content,
                            schemaVersion);
                }
                else
                {
                    raid.travel.startingRegionalOperations =
                        profile.regionalOperations;
                }
                raid.travel.startingBaseSiege = schemaVersion >= 32
                    ? parseBaseSiege(travel.at("starting_base_siege"), schemaVersion)
                    : defaultBaseSiege(raid.travel.startingWorldClock);
                if (schemaVersion < 33)
                {
                    normalizeBaseThreatCapacity(
                        raid.travel.startingBaseSiege);
                }
                if (schemaVersion >= 14)
                {
                    const Json &construction = travel.at(
                        "starting_base_construction");
                    raid.travel.startingBaseConstruction.materialUnits =
                        construction.at("material_units")
                            .get<std::uint32_t>();
                    raid.travel.startingBaseConstruction.dormitoryLevel =
                        construction.at("dormitory_level")
                            .get<std::uint32_t>();
                    if (schemaVersion >= 19)
                    {
                        raid.travel.startingBaseConstruction.workshopLevel =
                            construction.at("workshop_level")
                                .get<std::uint32_t>();
                        raid.travel.startingBaseConstruction.medicalLevel =
                            construction.at("medical_level")
                                .get<std::uint32_t>();
                        const Json &workforce = travel.at(
                            "starting_base_workforce");
                        raid.travel.startingBaseWorkforce.workshopWorker =
                            parseOptionalProfession(
                                workforce.at("workshop_worker"));
                        raid.travel.startingBaseWorkforce.medicalWorker =
                            parseOptionalProfession(
                                workforce.at("medical_worker"));
                    }
                    else
                    {
                        raid.travel.startingBaseWorkforce =
                            profile.baseWorkforce;
                    }
                    if (schemaVersion >= 30)
                    {
                        parseFacilityState(
                            construction,
                            raid.travel.startingBaseConstruction,
                            content);
                    }
                    else
                    {
                        initializeLegacyFacilityOwnership(
                            raid.travel.startingBaseConstruction,
                            content,
                            raid.travel.startingWorldClock
                                .elapsedWorldMinutes);
                    }
                    if (!construction.at("active_project").is_null())
                    {
                        const Json &project = construction.at(
                            "active_project");
                        raid.travel.startingBaseConstruction.activeProject =
                            ActiveBaseConstructionProject{
                                BaseConstructionProjectDefinitionId{
                                    project.at("definition_id")
                                        .get<std::string>()},
                                project.at("locked_material_units")
                                    .get<std::uint32_t>(),
                                project.at("committed_workers")
                                    .get<std::uint32_t>(),
                                project.at("started_world_minute")
                                    .get<std::uint64_t>(),
                                project.at("completion_world_minute")
                                    .get<std::uint64_t>()};
                    }
                    raid.travel.startingBedCapacity = travel.at(
                        "starting_bed_capacity").get<std::uint32_t>();
                    if (schemaVersion >= 16)
                    {
                        raid.travel.startingInjuredResidents = travel.at(
                            "starting_injured_residents")
                                .get<std::uint32_t>();
                        raid.travel.startingInjuredByProfession =
                            schemaVersion >= 19
                            ? parseBaseProfessionCounts(travel.at(
                                  "starting_injured_by_profession"))
                            : profile.basePopulation.injuredByProfession;
                        if (!travel.at("starting_resident_treatment").is_null())
                        {
                            const Json &treatment = travel.at(
                                "starting_resident_treatment");
                            ActiveResidentTreatment active;
                            active.jobId = treatment.at("job_id")
                                .get<BaseServiceJobId>();
                            active.startedWorldMinute = treatment.at(
                                "started_world_minute").get<std::uint64_t>();
                            active.completionWorldMinute = treatment.at(
                                "completion_world_minute").get<std::uint64_t>();
                            active.consumedContribution = treatment.at(
                                "consumed_contribution").get<std::uint32_t>();
                            if (treatment.contains("emergency_power_bonus_minutes"))
                                active.emergencyPowerBonusMinutes = powerInteger<std::uint32_t>(
                                    treatment.at("emergency_power_bonus_minutes"));
                            if (treatment.contains("uses_medical_reserve"))
                            {
                                const auto &usesReserve = treatment.at("uses_medical_reserve");
                                if (!reserveContract || !usesReserve.is_boolean())
                                    throw std::invalid_argument{"starting treatment reserve cost requires schema 68"};
                                active.usesMedicalReserve = usesReserve.get<bool>();
                            }
                            if (schemaVersion >= 19)
                            {
                                active.patientProfession =
                                    parseRequiredProfession(treatment.at(
                                        "patient_profession"));
                                active.workerProfession =
                                    parseRequiredProfession(treatment.at(
                                        "worker_profession"));
                            }
                            else if (profile.residentMedical.activeTreatment
                                         .has_value())
                            {
                                active.patientProfession = profile
                                    .residentMedical.activeTreatment
                                    ->patientProfession;
                                active.workerProfession = profile
                                    .residentMedical.activeTreatment
                                    ->workerProfession;
                            }
                            raid.travel.startingResidentMedical
                                .activeTreatment = active;
                        }
                    }
                }
                else
                {
                    raid.travel.startingBaseConstruction =
                        profile.baseConstruction;
                    raid.travel.startingBaseWorkforce = profile.baseWorkforce;
                    raid.travel.startingBedCapacity =
                        profile.basePopulation.bedCapacity;
                    raid.travel.startingInjuredResidents = 0U;
                    raid.travel.startingInjuredByProfession = {};
                    raid.travel.startingResidentMedical = {};
                }
            }
            else
            {
                raid.travel.startingWorldClock = profile.worldClock;
                raid.travel.startingBaseResources = profile.baseResources;
                raid.travel.startingBasePriority = profile.basePriority;
                raid.travel.startingBaseConstruction =
                    profile.baseConstruction;
                raid.travel.startingBaseWorkforce = profile.baseWorkforce;
                raid.travel.startingBedCapacity =
                    profile.basePopulation.bedCapacity;
                raid.travel.startingInjuredResidents = 0U;
                raid.travel.startingInjuredByProfession = {};
                raid.travel.startingResidentMedical = {};
                raid.travel.startingRaidIntelligence =
                    profile.raidIntelligence;
                raid.travel.startingRegionalOperations =
                    profile.regionalOperations;
            }
            if (schemaVersion < 27 &&
                (raid.rulesVersion == "regional-route-network-17" ||
                 raid.rulesVersion ==
                     "regional-outpost-restoration-18" ||
                 raid.rulesVersion ==
                     "regional-base-site-clearance-19"))
            {
                ProfileState startingRouteProfile = profile;
                startingRouteProfile.regionalOperations =
                    raid.travel.startingRegionalOperations;
                const RegionalRoutePlan route = queryRegionalRoute(
                    startingRouteProfile,
                    content,
                    raid.mapDefinitionId);
                if (!route.reachable ||
                    route.travelMinutes != raid.travel.outboundMinutes ||
                    route.travelMinutes != raid.travel.returnMinutes ||
                    route.travelMinutes >
                        std::numeric_limits<std::uint32_t>::max() / 2U ||
                    route.travelMinutes * 2U !=
                        raid.travel.failureRegroupMinutes)
                {
                    return {SaveLoadStatus::Failed, std::nullopt,
                            "legacy regional route snapshot is invalid"};
                }
                raid.travel.routeIds = route.routeIds;
            }
            if (!raid.travel.startingBaseCommunityEvent.definitionId.valid())
            {
                raid.travel.startingBaseMorale = BaseMoraleState{};
                raid.travel.startingBaseMorale.resolvedDayCount =
                    projectWorldClock(
                        raid.travel.startingWorldClock).completedDays;
                ProfileState startingState;
                startingState.profileId = profile.profileId;
                startingState.worldClock = raid.travel.startingWorldClock;
                static_cast<void>(synchronizeBaseCommunityEventThrough(
                    startingState,
                    content));
                raid.travel.startingBaseCommunityEvent =
                    startingState.baseCommunityEvent;
            }
            if (value.contains("field_clue_cache"))
            {
                if (schemaVersion < 75 || !supportsFieldClueCacheContent(contentVersion))
                    throw std::invalid_argument{"field clue cache is unavailable in this content"};
                const auto &record = value.at("field_clue_cache");
                RaidFieldCacheSnapshot cache{parseNonzeroAssetId(record.at("reward_asset_id")), {}};
                if (record.contains("decoded_document_id"))
                    cache.decodedDocumentId = parseNonzeroAssetId(record.at("decoded_document_id"));
                raid.fieldClueCache = cache;
            }
            if (value.contains("volatile_barrels"))
            {
                const auto &entries = value.at("volatile_barrels");
                if (schemaVersion < 75 || !supportsRaidVolatileBarrelsContent(contentVersion) ||
                    !entries.is_array() || entries.size() != 2)
                    throw std::invalid_argument{"invalid frozen volatile barrel list"};
                for (const auto &entry : entries)
                    raid.volatileBarrels.push_back({powerInteger<std::uint32_t>(entry.at("id")),
                        parseVector(entry.at("center"))});
            }
            if (scavengerContract)
            {
                const auto &entries = value.at("armed_scavengers");
                if (!entries.is_array() || entries.size() > 2U)
                    throw std::invalid_argument("invalid armed scavenger roster");
                for (const auto &entry : entries)
                {
                    for (const char *id : {"corpse_asset_id", "pistol_asset_id", "first_magazine_id", "second_magazine_id"})
                        if (!entry.at(id).is_number_unsigned())
                            throw std::invalid_argument("invalid armed scavenger asset ID");
                    raid.armedScavengers.push_back({entry.at("source_enemy_id").get<std::string>(),
                        entry.at("corpse_asset_id").get<AssetInstanceId>(), entry.at("pistol_asset_id").get<AssetInstanceId>(),
                        entry.at("first_magazine_id").get<AssetInstanceId>(), entry.at("second_magazine_id").get<AssetInstanceId>()});
                    if (entry.contains("retreat_point") || entry.contains("escaped"))
                    {
                        if (!supportsRaidScavengerRetreatContent(contentVersion) || !entry.contains("retreat_point"))
                            throw std::invalid_argument{"invalid saved scavenger retreat"};
                        auto &actor = raid.armedScavengers.back();
                        actor.retreatPoint = parseVector(entry.at("retreat_point"));
                        actor.escaped = entry.value("escaped", false);
                    }
                }
            }
            else if (value.contains("armed_scavengers"))
                throw std::invalid_argument("armed scavengers require schema 75");
            if (fireSupportContract)
            {
                const auto &source = value.at("fire_support_replacement_source");
                if (!source.is_null()) raid.fireSupportReplacementSource = source.get<std::string>();
                const auto &support = value.at("fire_support");
                if (!support.is_null())
                {
                    const auto &spare = support.at("spare_magazine");
                    raid.fireSupport = RaidFireSupportSnapshot{
                        support.at("container_asset_id").get<AssetInstanceId>(),
                        parseFireSupportLoan(support.at("rifle")),
                        spare.is_null() ? std::nullopt : std::optional{parseFireSupportLoan(spare)}};
                }
            }
            else if (value.contains("fire_support") || value.contains("fire_support_replacement_source"))
                throw std::invalid_argument("pending fire support requires schema 74");
            if (rendezvousContract)
            {
                const auto &rescue = value.at("night_rendezvous");
                if (!rescue.is_null())
                {
                    const auto profession = parseBaseResidentProfession(
                        rescue.at("profession").get<std::string>());
                    if (!profession)
                        throw std::invalid_argument("night rendezvous profession is invalid");
                    const auto &point = rescue.at("transfer_point");
                    if (rescue.contains("escort_start"))
                        return {SaveLoadStatus::Failed, std::nullopt, "night rendezvous cannot use a hospital escort"};
                    raid.nightRendezvous = RaidRescueSnapshot{
                        RescueDefinitionId{rescue.at("definition_id").get<std::string>()},
                        RaidRescueSubjectKind::OrdinaryResidents,
                        ContentRect{parseVector(point.at("position")), parseVector(point.at("size"))},
                        rescue.at("interaction_duration_seconds").get<float>(),
                        rescue.at("ordinary_resident_count").get<std::uint32_t>(),
                        rescue.at("injured_resident_count").get<std::uint32_t>(),
                        *profession,
                        rescue.at("secured").get<bool>()};
                }
            }
            else if (value.contains("night_rendezvous"))
            {
                throw std::invalid_argument("night rendezvous requires schema 73 and content 91");
            }
            if (schemaVersion >= 13 && !value.at("rescue").is_null())
            {
                const Json &rescue = value.at("rescue");
                if (rescue.at("subject_kind").get<std::string>() !=
                    "ordinary_residents")
                {
                    return {SaveLoadStatus::Failed, std::nullopt,
                            "pending rescue subject kind is invalid"};
                }
                const RescueDefinitionId rescueId{
                    rescue.at("definition_id").get<std::string>()};
                BaseResidentProfession rescueProfession =
                    BaseResidentProfession::General;
                if (schemaVersion >= 19)
                {
                    const auto parsed = parseBaseResidentProfession(
                        rescue.at("profession").get<std::string>());
                    if (!parsed.has_value())
                    {
                        return {SaveLoadStatus::Failed, std::nullopt,
                                "pending rescue profession is invalid"};
                    }
                    rescueProfession = *parsed;
                }
                else
                {
                    for (const MapDefinition &map : content.maps())
                    {
                        if (map.rescue.has_value() &&
                            map.rescue->id == rescueId)
                        {
                            rescueProfession = map.rescue->profession;
                            break;
                        }
                    }
                }
                raid.rescue = RaidRescueSnapshot{
                    rescueId,
                    RaidRescueSubjectKind::OrdinaryResidents,
                    ContentRect{
                        parseVector(rescue.at("transfer_point").at("position")),
                        parseVector(rescue.at("transfer_point").at("size"))},
                    rescue.at("interaction_duration_seconds").get<float>(),
                    rescue.at("ordinary_resident_count").get<std::uint32_t>(),
                    schemaVersion >= 16
                         ? rescue.at("injured_resident_count")
                               .get<std::uint32_t>()
                         : 0U,
                    rescueProfession,
                    rescue.at("secured").get<bool>()};
                if (rescue.contains("escort_start"))
                {
                    if (schemaVersion < 75 || !supportsHospitalHybridOutdoorContent(contentVersion))
                        return {SaveLoadStatus::Failed, std::nullopt, "unsupported hospital survivor escort snapshot"};
                    raid.rescue->escortStart = parseVector(rescue.at("escort_start"));
                }
            }
            if (schemaVersion >= 26 &&
                !value.at("self_recovery").is_null())
            {
                const Json &self = value.at("self_recovery");
                const Json &source = self.at("source_record");
                const auto outcome = parseRaidOutcome(
                    source.at("outcome").get<std::string>());
                if (!outcome.has_value())
                {
                    return {SaveLoadStatus::Failed, std::nullopt,
                            "self-recovery outcome is invalid"};
                }
                RaidSelfRecoverySnapshot recovery;
                recovery.sourceRecord = LostRaidRecord{
                    source.at("record_id").get<std::string>(),
                    source.at("raid_id").get<std::string>(),
                    source.at("settlement_id").get<std::string>(),
                    MapDefinitionId{source.at("map_definition_id")
                        .get<std::string>()},
                    source.at("difficulty").get<std::string>(),
                    *outcome,
                    source.at("created_world_minute").get<std::uint64_t>(),
                    source.at("subsequent_raid_settlement_count")
                        .get<std::uint32_t>()};
                recovery.sourceRecord.kind = parseLostRecordKind(source, schemaVersion);
                recovery.cachePosition = parseVector(
                    self.at("cache_position"));
                recovery.interactionDurationSeconds = self.at(
                    "interaction_duration_seconds").get<float>();
                recovery.opened = self.at("opened").get<bool>();
                for (const Json &root : self.at("roots"))
                {
                    const auto slot = parseSlot(
                        root.at("source_slot").get<std::string>());
                    if (!slot.has_value())
                    {
                        return {SaveLoadStatus::Failed, std::nullopt,
                                "self-recovery source slot is invalid"};
                    }
                    recovery.roots.push_back(
                        RaidSelfRecoveryRootSnapshot{
                            root.at("asset_id").get<AssetInstanceId>(),
                            *slot,
                            root.at("loot_slot_index")
                                .get<std::uint32_t>(),
                            parseVector(root.at("position"))});
                }
                if (self.contains("pursuit"))
                {
                    if (!pursuitContract)
                        throw std::invalid_argument{"lost weapon pursuit requires schema 71 and content 89"};
                    const auto &pursuit = self.at("pursuit");
                    const auto &points = pursuit.at("patrol_points");
                    const auto &area = pursuit.at("search_area");
                    const auto &death = pursuit.at("death_position");
                    if (!points.is_array() || points.size() != 2U)
                        throw std::invalid_argument{"lost weapon pursuit requires two patrol points"};
                    recovery.pursuit = RaidLostWeaponPursuitSnapshot{
                        parseVector(pursuit.at("carrier_spawn")),
                        {parseVector(points.at(0)), parseVector(points.at(1))},
                        {parseVector(area.at("position")), parseVector(area.at("size"))},
                        parseVector(pursuit.at("fallback_search_position")),
                        pursuit.at("corpse_asset_id").get<AssetInstanceId>(),
                        death.is_null() ? std::nullopt : std::optional<Vec2>{parseVector(death)},
                        pursuit.at("claimed").get<bool>()};
                }
                raid.selfRecovery = std::move(recovery);
            }
            if (schemaVersion >= 28 &&
                !value.at("outpost_restoration").is_null())
            {
                const Json &restoration =
                    value.at("outpost_restoration");
                raid.outpostRestoration =
                    RegionalOutpostRestorationSnapshot{
                        RegionalOutpostDefinitionId{
                            restoration.at("outpost_definition_id")
                                .get<std::string>()},
                        restoration.at("objective_secured")
                            .get<bool>()};
            }
            if (schemaVersion >= 29 &&
                !value.at("base_site_clearance").is_null())
            {
                const Json &clearance = value.at("base_site_clearance");
                raid.baseSiteClearance =
                    RegionalBaseSiteClearanceSnapshot{
                        RegionalBaseSiteDefinitionId{
                            clearance.at("base_site_definition_id")
                                .get<std::string>()},
                        clearance.at("objective_secured").get<bool>()};
            }
            if (schemaVersion >= 33 &&
                !value.at("base_perimeter_sweep").is_null())
            {
                const Json &sweep = value.at("base_perimeter_sweep");
                raid.basePerimeterSweep = BasePerimeterSweepSnapshot{
                    RegionalBaseSiteDefinitionId{
                        sweep.at("base_site_definition_id")
                            .get<std::string>()},
                    sweep.at("threat_reduction_units")
                        .get<std::uint32_t>(),
                    sweep.at("objective_secured").get<bool>()};
            }
            profile.pendingRaid = std::move(raid);
        }

        if (schemaVersion >= 2 && !payload.at("last_raid_result").is_null())
        {
            const Json &value = payload.at("last_raid_result");
            const auto outcome = parseRaidOutcome(
                value.at("outcome").get<std::string>());
            if (!outcome.has_value())
            {
                return {SaveLoadStatus::Failed, std::nullopt,
                        "Raid result outcome is invalid"};
            }
            LastRaidResult result;
            if (fireSupportContract)
            {
                const auto &support = value.at("fire_support");
                if (!support.is_null())
                {
                    const auto &lost = support.at("lost_record_id");
                    result.fireSupport = RaidFireSupportResult{support.at("died").get<bool>(),
                        support.at("returned_loan_count").get<std::uint32_t>(),
                        lost.is_null() ? std::nullopt : std::optional{lost.get<std::string>()}};
                }
            }
            else if (value.contains("fire_support"))
                throw std::invalid_argument("fire-support result requires schema 74");
            if (schemaVersion >= 57)
            {
                const Json &permissions = value.at("unlocked_extraction_permissions");
                if (!permissions.is_array())
                    return {SaveLoadStatus::Failed, std::nullopt, "Raid result permissions must be an array"};
                for (const Json &id : permissions)
                    result.unlockedExtractionPermissions.emplace_back(id.get<std::string>());
            }
            else if (value.contains("unlocked_extraction_permissions"))
                return {SaveLoadStatus::Failed, std::nullopt, "Raid result permissions require schema 57"};
            result.settlementId =
                value.at("settlement_id").get<std::string>();
            result.outcome = *outcome;
            if (value.contains("fuel_extraction_paid"))
            {
                if (!fuelContract)
                    return {SaveLoadStatus::Failed, std::nullopt, "fuel payment requires schema 63 and compatible content"};
                result.fuelExtractionPaid = value.at("fuel_extraction_paid").get<bool>();
                if (result.fuelExtractionPaid && *outcome != RaidResultOutcome::Extracted)
                    return {SaveLoadStatus::Failed, std::nullopt, "fuel payment requires an extracted result"};
            }
            for (const Json &id :
                 value.at("returned_item_definition_ids"))
            {
                ItemDefinitionId definitionId{id.get<std::string>()};
                if (!fuelContract && definitionId == kRaidFuelCanId)
                    return {SaveLoadStatus::Failed, std::nullopt, "returned fuel requires schema 63 and compatible content"};
                if (!armorContract && definitionId == kArmorRepairBlueprintId)
                    return {SaveLoadStatus::Failed, std::nullopt, "returned armor repair blueprint requires schema 64 and compatible content"};
                if (!illuminationContract && definitionId == kThrownIlluminationItemId)
                    return {SaveLoadStatus::Failed, std::nullopt, "returned field flare requires schema 65 and content 81"};
                result.returnedItemDefinitionIds.push_back(std::move(definitionId));
            }
            result.currencyDelta = value.at("currency_delta").get<std::int64_t>();
            result.travelMinutesApplied = schemaVersion >= 9
                ? value.at("travel_minutes_applied").get<std::uint32_t>()
                : 0U;
            result.rescuedOrdinaryResidents = schemaVersion >= 13
                ? value.at("rescued_ordinary_residents")
                      .get<std::uint32_t>()
                : 0U;
            result.rescuedInjuredResidents = schemaVersion >= 16
                ? value.at("rescued_injured_residents")
                      .get<std::uint32_t>()
                : 0U;
            if (schemaVersion >= 24 &&
                !value.at("lost_raid_record_id").is_null())
            {
                result.lostRaidRecordId = value.at("lost_raid_record_id")
                    .get<std::string>();
            }
            result.baseThreatReducedUnits = schemaVersion >= 33
                ? value.at("base_threat_reduced_units")
                      .get<std::uint32_t>()
                : 0U;
            profile.lastRaidResult = std::move(result);
        }

        if (schemaVersion >= 44)
        {
            if (profile.pendingRaid && !payload.at("pending_raid").at("wish_focus").is_null())
                profile.pendingRaid->wishFocus = parseWishSnapshot(payload.at("pending_raid").at("wish_focus"));
            if (profile.lastRaidResult && !payload.at("last_raid_result").at("wish_return").is_null())
            {
                const auto &value = payload.at("last_raid_result").at("wish_return");
                profile.lastRaidResult->wishReturn = BaseWishReturnSummary{
                    parseWishSnapshot(value.at("focus")), value.at("items").get<std::uint64_t>(),
                    value.at("contribution").get<std::uint64_t>(), value.at("expired").get<bool>()};
            }
        }
        if (schemaVersion == 76) readRaidSquadSave(payload.at("specialist_squad"), profile);
        raidline::save60::parsePlayerState(payload, profile, schemaVersion, illuminationContract);
        if (!fractureContract && profile.basePlayerEffects && profile.basePlayerEffects->medical &&
            profile.basePlayerEffects->medical->effect == MedicalUseEffect::StabilizeFracture)
            throw std::invalid_argument("Base splint recovery requires schema 72 and content 90");
        if (!powerContract && requiresEmergencyPowerContract(profile))
            return {SaveLoadStatus::Failed, std::nullopt, "base emergency power requires schema 67 and compatible content"};
        if (!reserveContract && requiresMedicalReserveContract(profile))
            return {SaveLoadStatus::Failed, std::nullopt, "hospital medical reserve requires schema 68 and compatible content"};
        const ProfileValidationResult validation =
            validateProfileState(profile, content);
        if (!validation.valid)
        {
            return {SaveLoadStatus::Failed, std::nullopt, validation.message};
        }
        if (profile.pendingRaid && profile.pendingRaid->highRiskCrisis &&
            profile.pendingRaid->highRiskCrisis->roadBlockade)
        {
            const auto &raid = *profile.pendingRaid;
            const auto &crisis = *raid.highRiskCrisis;
            if (!validateFrontierRoadBlockade(content.map(raid.mapDefinitionId),
                    raid.spatialLayout, crisis.focusArea, *crisis.roadBlockade))
                return {SaveLoadStatus::Failed, std::nullopt, "invalid frozen road blockade geometry"};
        }
        if (profile.pendingRaid && profile.pendingRaid->selfRecovery && profile.pendingRaid->selfRecovery->pursuit)
        {
            const auto &raid = *profile.pendingRaid;
            if (!raidPursuitGeometryValid(content.map(raid.mapDefinitionId), raid, *raid.selfRecovery->pursuit))
                return {SaveLoadStatus::Failed, std::nullopt, "invalid frozen lost weapon pursuit geometry"};
        }
        if ((schemaVersion < 75 || !supportsHospitalHybridOutdoorContent(contentVersion)) &&
            containsRaidTacticalSupplies(profile))
            return {SaveLoadStatus::Failed, std::nullopt, "tactical supplies require current hospital outdoor content"};
        if (usesRationPolicy(profile) && (schemaVersion < 75 || !supportsBaseRationPolicyContent(contentVersion)))
            return {SaveLoadStatus::Failed, std::nullopt, "base ration policy requires current hospital outdoor content"};
        const bool migratedChestRig = profile.chestRigLayoutVersion == 0;
        const auto migration = migrateLegacyChestRigLayout(profile, content);
        if (!migration.valid) return {SaveLoadStatus::Failed, std::nullopt, migration.message};
        return {SaveLoadStatus::LoadedPrimary, std::move(profile), {}, migratedChestRig};
    }
    catch (const std::exception &error)
    {
        return {SaveLoadStatus::Failed, std::nullopt, error.what()};
    }
}

SaveLoadResult deserializeProfileEnvelope(
    std::string_view text, const ContentRegistry &content)
{
    try
    {
        const Json envelope = Json::parse(text.begin(), text.end());
        auto result = deserializeParsedProfileEnvelope(envelope, content);
        if (result.profile)
            result.sourceEnvelope = SaveEnvelopeMetadata{
                envelope.at("schema_version").get<std::uint32_t>(),
                envelope.at("content_version").get<std::string>()};
        return result;
    }
    catch (const std::exception &error)
    {
        return {SaveLoadStatus::Failed, std::nullopt, error.what()};
    }
}

void SaveRepository::rememberEnvelope(std::string_view bytes,
    std::optional<SaveEnvelopeMetadata> metadata) const
{
    for (auto &known : verifiedEnvelopes_)
        if (known && known->bytes == bytes) { known->metadata = std::move(metadata); return; }
    verifiedEnvelopes_[nextVerifiedEnvelope_++ % verifiedEnvelopes_.size()] =
        VerifiedEnvelope{std::string{bytes}, std::move(metadata)};
}

std::optional<SaveEnvelopeMetadata> SaveRepository::inspectEnvelope(
    std::string_view bytes, SaveWriteMetrics *metrics) const
{
    for (const auto &known : verifiedEnvelopes_)
        if (known && known->bytes == bytes)
        {
            if (metrics) ++metrics->cachedEnvelopeProofs;
            return known->metadata;
        }
    if (metrics) ++metrics->fullEnvelopeValidations;
    const auto loaded = deserializeProfileEnvelope(bytes, publishedContentRegistry());
    const auto metadata = loaded.profile ? loaded.sourceEnvelope : std::nullopt;
    rememberEnvelope(bytes, metadata);
    return metadata;
}

SaveRepository::SaveRepository(std::filesystem::path directory)
    : directory_{std::move(directory)},
      primaryPath_{directory_ / "profile.json"},
      backupPath_{directory_ / "profile.backup.json"},
      temporaryPath_{directory_ / "profile.tmp.json"},
      backupTemporaryPath_{directory_ / "profile.backup.tmp.json"}
{
}

bool SaveRepository::primaryExists() const
{
    std::error_code error;
    if (std::filesystem::is_regular_file(primaryPath_, error))
    {
        return true;
    }
    error.clear();
    return std::filesystem::is_regular_file(backupPath_, error);
}

SaveWriteResult SaveRepository::save(
    const ProfileState &profile,
    std::string_view contentVersion,
    SaveWriteMetrics *metrics) const
{
    using Clock = std::chrono::steady_clock;
    if (metrics) *metrics = {};
    struct FinishMetrics
    {
        SaveWriteMetrics *metrics;
        Clock::time_point startedAt{Clock::now()};
        ~FinishMetrics()
        {
            if (!metrics) return;
            metrics->totalMilliseconds = std::chrono::duration<double, std::milli>{
                Clock::now() - startedAt}.count();
            metrics->commitMilliseconds = std::max(
                0.0, metrics->totalMilliseconds - metrics->validationMilliseconds -
                         metrics->serializationMilliseconds);
        }
    } finishMetrics{metrics};
    const auto validationStartedAt = Clock::now();
    const ProfileValidationResult validation =
        validateProfileState(profile, publishedContentRegistry());
    if (metrics)
    {
        metrics->validationMilliseconds = std::chrono::duration<double, std::milli>{
            Clock::now() - validationStartedAt}.count();
    }
    if (!validation.valid)
    {
        return {false, validation.message};
    }

    std::error_code error;
    std::filesystem::create_directories(directory_, error);
    if (error)
    {
        return {false, "save directory could not be created"};
    }

    const auto serializationStartedAt = Clock::now();
    std::string text;
    try
    {
        text = serializeProfileEnvelope(profile, contentVersion);
    }
    catch (const std::exception &failure)
    {
        return {false, failure.what()};
    }
    if (metrics)
    {
        metrics->serializationMilliseconds = std::chrono::duration<double, std::milli>{
            Clock::now() - serializationStartedAt}.count();
    }
    // Validate the produced envelope once before disk I/O. An exact read-back
    // proves the disk contains these already validated bytes; no second parse.
    if (!inspectEnvelope(text, metrics))
        return {false, "candidate save failed envelope validation"};
    if (!writeText(temporaryPath_, text))
        return {false, "temporary save could not be written"};
    const auto readBack = readText(temporaryPath_);
    if (!readBack || *readBack != text)
    {
        std::filesystem::remove(temporaryPath_, error);
        return {false, "temporary save failed read-back validation"};
    }
    const auto primaryBytes = readText(primaryPath_);
    const auto backupBytes = readText(backupPath_);
    const auto primaryMetadata = primaryBytes ? inspectEnvelope(*primaryBytes, metrics) : std::nullopt;
    const auto backupMetadata = backupBytes ? inspectEnvelope(*backupBytes, metrics) : std::nullopt;
    const bool validPrimary = primaryMetadata.has_value();
    const bool validBackup = backupMetadata.has_value();
    const auto sourceMetadata = [&](const std::filesystem::path &path)
        -> const std::optional<SaveEnvelopeMetadata> &
    { return path == primaryPath_ ? primaryMetadata : backupMetadata; };
    const auto usesWeaponHandling = [](std::string_view version)
    {
        return version == kWeaponHandlingContentVersion || opticsCompatibleContent(version);
    };
    if (hospitalNightCompatibleContent(contentVersion))
    {
        const bool backpack = supportsRaidBackpackRecoveryContent(contentVersion);
        const bool illumination = supportsThrownIlluminationContent(contentVersion);
        const bool armor = supportsArmorReadinessContent(contentVersion);
        const bool fuel = supportsFuelExtractionContent(contentVersion);
        const bool freight = crossMapFreightCompatibleContent(contentVersion);
        const bool reserve = supportsHospitalMedicalReserveContent(contentVersion);
        const bool power = supportsEmergencyPowerContent(contentVersion);
        const bool blockade = contentVersion == kFrontierHighRiskBlockadeContentVersion;
        const bool pursuit = contentVersion == kRaidLostWeaponPursuitContentVersion;
        const bool fracture = supportsRaidFractureContent(contentVersion);
        const bool fieldTrade = supportsFieldIntelligenceTradeContent(contentVersion);
        const bool rendezvous = supportsRaidNightRendezvousContent(contentVersion);
        const bool fireSupport = supportsRaidFireSupportContent(contentVersion);
        const bool scavengers = supportsRiversideArmedScavengersContent(contentVersion);
        const auto schema = hasRaidSquadSaveData(profile) ? 76U : scavengers ? 75U : fireSupport ? 74U : rendezvous ? 73U : fracture ? 72U : pursuit ? 71U : blockade ? 70U : fieldTrade ? 69U : reserve ? 68U : power ? 67U : backpack ? 66U
            : illumination ? 65U : armor ? 64U : fuel ? 63U : freight ? 62U : 61U;
        const auto isLegacy = [&](const std::optional<SaveEnvelopeMetadata> &source) {
            return source && (source->schemaVersion < schema || source->contentVersion != contentVersion);
        };
        const bool archivePrimary = isLegacy(primaryMetadata);
        if (archivePrimary || isLegacy(backupMetadata))
        {
            // The former primary can remain in the rolling backup after upgrade.
            const std::string_view marker =
                contentVersion == kGunsmithFirstBatchContentVersion ? "gunsmith-first-batch-v1" :
                schema == 76 ? "specialist-squad-expedition-v1" :
                contentVersion == kHospitalHybridOutdoorContentVersion ? "proc-map-hospital-outdoor-v1" :
                scavengers ? "raid-riverside-armed-scavengers-v1" :
                fireSupport ? "raid-single-fire-support-v1" :
                rendezvous ? "raid-night-rendezvous-and-engineering-training-v1"
                : fracture ? "raid-fracture-and-field-stabilization-v1"
                : pursuit ? "raid-lost-weapon-pursuit-v1"
                : blockade ? "frontier-high-risk-blockade-and-salvage-v1"
                : fieldTrade ? "raid-field-intelligence-trade-v1"
                : reserve ? "hospital-rescue-and-medical-reserve-v1"
                : power ? "base-emergency-power-and-fuel-logistics-v1"
                : contentVersion == kFreightBreachContentVersion ? "raid-freight-breach-route-v1"
                : supportsHospitalFloorplanRoutesContent(contentVersion) ? "raid-hospital-floorplan-routes-v1"
                : backpack ? "raid-load-and-pack-recovery-v1"
                : illumination ? "raid-thrown-illumination-v1"
                : armor ? "base-research-armor-readiness-v1"
                : fuel ? "raid-fuel-extraction-loop-v1"
                : freight ? "raid-cross-map-freight-access-v1" : "raid-hospital-night-operations-v1";
            const auto preserved = preserveLayoutMigrationSources(
                validPrimary ? SaveLoadStatus::LoadedPrimary : SaveLoadStatus::RecoveredBackup,
                marker,
                validPrimary && !archivePrimary);
            if (!preserved.succeeded)
            {
                std::filesystem::remove(temporaryPath_, error);
                return {false, preserved.message};
            }
        }
    }
    const auto isPreAmmoLoopContentSource = [&](const std::filesystem::path &path, bool valid)
    {
        const auto &source = sourceMetadata(path);
        return valid && contentVersion == kAmmoLoopContentVersion &&
            source && source->contentVersion != kAmmoLoopContentVersion;
    };
    if (isPreAmmoLoopContentSource(primaryPath_, validPrimary) ||
        isPreAmmoLoopContentSource(backupPath_, validBackup))
    {
        // Keep both exact source files before the new round/recipe can be
        // written over either rolling slot. The save envelope stays schema 60.
        const auto preserved = preserveLayoutMigrationSources(
            validPrimary ? SaveLoadStatus::LoadedPrimary : SaveLoadStatus::RecoveredBackup,
            "raid-5-45-ammo-loop-v1");
        if (!preserved.succeeded)
        {
            std::filesystem::remove(temporaryPath_, error);
            return {false, preserved.message};
        }
    }
    const auto isPreOpticsContentSource = [&](const std::filesystem::path &path, bool valid)
    {
        const auto &source = sourceMetadata(path);
        return valid && opticsCompatibleContent(contentVersion) &&
            source && !opticsCompatibleContent(source->contentVersion);
    };
    if (isPreOpticsContentSource(primaryPath_, validPrimary) ||
        isPreOpticsContentSource(backupPath_, validBackup))
    {
        // Installed optics reuse the existing component location. Preserve both
        // actual input slots before writing the new content version.
        const auto preserved = preserveLayoutMigrationSources(
            validPrimary ? SaveLoadStatus::LoadedPrimary : SaveLoadStatus::RecoveredBackup,
            "raid-optics-loot-gunsmith-v1");
        if (!preserved.succeeded)
        {
            std::filesystem::remove(temporaryPath_, error);
            return {false, preserved.message};
        }
    }
    const auto isPrePlayerSystemsSource = [&](const std::filesystem::path &path, bool valid)
    {
        if (!valid || !usesWeaponHandling(contentVersion)) return false;
        const auto &source = sourceMetadata(path);
        return source && (source->schemaVersion < 60U || !usesWeaponHandling(source->contentVersion));
    };
    if (isPrePlayerSystemsSource(primaryPath_, validPrimary) ||
        isPrePlayerSystemsSource(backupPath_, validBackup))
    {
        const auto preserved = preserveLayoutMigrationSources(
            validPrimary ? SaveLoadStatus::LoadedPrimary : SaveLoadStatus::RecoveredBackup,
            "player-systems-feedback-v3");
        if (!preserved.succeeded)
        {
            std::filesystem::remove(temporaryPath_, error);
            return {false, preserved.message};
        }
    }
    const auto isPreWeaponHandlingSource = [&](const std::filesystem::path &path, bool valid)
    {
        if (!valid || !usesWeaponHandling(contentVersion)) return false;
        const auto &source = sourceMetadata(path);
        return source && (source->schemaVersion < 59U || !usesWeaponHandling(source->contentVersion));
    };
    if (isPreWeaponHandlingSource(primaryPath_, validPrimary) ||
        isPreWeaponHandlingSource(backupPath_, validBackup))
    {
        // Archive both actual sources before backup rotation or pending-Raid
        // mirroring. Later play must never overwrite the immutable upgrade copy.
        const auto preserved = preserveLayoutMigrationSources(
            validPrimary ? SaveLoadStatus::LoadedPrimary : SaveLoadStatus::RecoveredBackup,
            "raid-weapon-handling-stage-v1");
        if (!preserved.succeeded)
        {
            std::filesystem::remove(temporaryPath_, error);
            return {false, preserved.message};
        }
    }
    const auto isPreRunnerSource = [&](const std::filesystem::path &path, bool valid)
    {
        if (!valid || !runnerCompatibleContent(contentVersion)) return false;
        const auto &source = sourceMetadata(path);
        return source && (source->schemaVersion < 58U || !runnerCompatibleContent(source->contentVersion));
    };
    if (isPreRunnerSource(primaryPath_, validPrimary) || isPreRunnerSource(backupPath_, validBackup))
    {
        // Preserve both actual source files, including a corrupt primary when
        // recovering the old backup, before either rolling slot is replaced.
        const auto preserved = preserveLayoutMigrationSources(
            validPrimary ? SaveLoadStatus::LoadedPrimary : SaveLoadStatus::RecoveredBackup,
            "raid-runner-infected-v1");
        if (!preserved.succeeded)
        {
            std::filesystem::remove(temporaryPath_, error);
            return {false, preserved.message};
        }
    }
    const auto isLegacySource = [&](const std::filesystem::path &path, bool valid)
    {
        const auto &source = sourceMetadata(path);
        return valid && source && source->schemaVersion < 57U;
    };
    if (isLegacySource(primaryPath_, validPrimary) || isLegacySource(backupPath_, validBackup))
    {
        // The rolling backup is replaced by later saves and by pending-Raid
        // mirroring. Keep immutable, byte-exact upgrade sources first so a
        // schema-57 write never consumes the only pre-upgrade recovery copy.
        const auto preserved = preserveLayoutMigrationSources(
            validPrimary ? SaveLoadStatus::LoadedPrimary : SaveLoadStatus::RecoveredBackup,
            "credential-extraction-v1");
        if (!preserved.succeeded)
        {
            std::filesystem::remove(temporaryPath_, error);
            return {false, preserved.message};
        }
    }
    const auto isPreFieldMedicalContentSource = [&](const std::filesystem::path &path, bool valid)
    {
        if (!valid || (contentVersion != "base-field-medical-supplies-content-70" &&
                       contentVersion != "weapon-suppressor-acoustics-content-71" &&
                       contentVersion != "raid-fragmentation-grenade-content-72" &&
                       contentVersion != "raid-runner-infected-content-73" &&
                       !usesWeaponHandling(contentVersion)))
            return false;
        const auto &source = sourceMetadata(path);
        if (!source) return false;
        {
            const auto &sourceContent = source->contentVersion;
            return sourceContent != contentVersion && sourceContent != "base-field-medical-supplies-content-70" &&
                sourceContent != "weapon-suppressor-acoustics-content-71" &&
                sourceContent != "raid-fragmentation-grenade-content-72" &&
                sourceContent != "raid-runner-infected-content-73" &&
                !usesWeaponHandling(sourceContent);
        }
    };
    if (isPreFieldMedicalContentSource(primaryPath_, validPrimary) ||
        isPreFieldMedicalContentSource(backupPath_, validBackup))
    {
        // This content upgrade deliberately keeps schema 57. Its old definitions
        // still need byte-exact rollback sources before either rolling file is
        // replaced, including recovery from an invalid primary. Once both valid
        // sources use content 70, ordinary saves no longer create archives.
        const auto preserved = preserveLayoutMigrationSources(
            validPrimary ? SaveLoadStatus::LoadedPrimary : SaveLoadStatus::RecoveredBackup,
            "field-medical-supplies-v1");
        if (!preserved.succeeded)
        {
            std::filesystem::remove(temporaryPath_, error);
            return {false, preserved.message};
        }
    }
    const auto isPreSuppressorContentSource = [&](const std::filesystem::path &path, bool valid)
    {
        if (!valid || (contentVersion != "weapon-suppressor-acoustics-content-71" &&
                       contentVersion != "raid-fragmentation-grenade-content-72" &&
                       contentVersion != "raid-runner-infected-content-73" &&
                       !usesWeaponHandling(contentVersion)))
            return false;
        const auto &source = sourceMetadata(path);
        if (!source) return false;
        {
            const auto &sourceContent = source->contentVersion;
            return sourceContent != contentVersion && sourceContent != "weapon-suppressor-acoustics-content-71" &&
                sourceContent != "raid-fragmentation-grenade-content-72" &&
                sourceContent != "raid-runner-infected-content-73" &&
                !usesWeaponHandling(sourceContent);
        }
    };
    if (isPreSuppressorContentSource(primaryPath_, validPrimary) ||
        isPreSuppressorContentSource(backupPath_, validBackup))
    {
        // Muzzle compatibility is static content, not a new save schema. Keep
        // immutable old definitions' sources before ordinary backup rotation
        // or pending-Raid mirroring can replace either recovery source.
        const auto preserved = preserveLayoutMigrationSources(
            validPrimary ? SaveLoadStatus::LoadedPrimary : SaveLoadStatus::RecoveredBackup,
            "weapon-suppressor-acoustics-v1");
        if (!preserved.succeeded)
        {
            std::filesystem::remove(temporaryPath_, error);
            return {false, preserved.message};
        }
    }
    const auto isPreGrenadeContentSource = [&](const std::filesystem::path &path, bool valid)
    {
        if (!valid || (contentVersion != "raid-fragmentation-grenade-content-72" &&
                       contentVersion != "raid-runner-infected-content-73" &&
                       !usesWeaponHandling(contentVersion)))
            return false;
        const auto &source = sourceMetadata(path);
        if (!source) return false;
        {
            const auto &sourceContent = source->contentVersion;
            return sourceContent != contentVersion && sourceContent != "raid-fragmentation-grenade-content-72" &&
                sourceContent != "raid-runner-infected-content-73" &&
                !usesWeaponHandling(sourceContent);
        }
    };
    if (isPreGrenadeContentSource(primaryPath_, validPrimary) ||
        isPreGrenadeContentSource(backupPath_, validBackup))
    {
        // Grenades add static content and ordinary stack instances, not a new
        // save schema. Preserve the actual old source bytes before rotation or
        // a pending-Raid mirror can consume either recovery source.
        const auto preserved = preserveLayoutMigrationSources(
            validPrimary ? SaveLoadStatus::LoadedPrimary : SaveLoadStatus::RecoveredBackup,
            "raid-fragmentation-grenade-v1");
        if (!preserved.succeeded)
        {
            std::filesystem::remove(temporaryPath_, error);
            return {false, preserved.message};
        }
    }
    const bool mirrorPendingRaid = profile.pendingRaid.has_value();
    bool installCandidateBackup = false;
    if (mirrorPendingRaid)
    {
        error.clear();
        std::filesystem::copy_file(
            temporaryPath_,
            backupTemporaryPath_,
            std::filesystem::copy_options::overwrite_existing,
            error);
        if (error || readText(backupTemporaryPath_) != std::optional<std::string>{text})
        {
            std::filesystem::remove(temporaryPath_, error);
            std::filesystem::remove(backupTemporaryPath_, error);
            return {false, "pending Raid recovery backup could not be prepared"};
        }
        installCandidateBackup = true;
    }
    else if (validPrimary)
    {
        std::filesystem::copy_file(
            primaryPath_,
            backupTemporaryPath_,
            std::filesystem::copy_options::overwrite_existing,
            error);
        if (error || readText(backupTemporaryPath_) != std::optional<std::string>{*primaryBytes})
        {
            std::filesystem::remove(temporaryPath_, error);
            std::filesystem::remove(backupTemporaryPath_, error);
            return {false, "safe backup could not be updated"};
        }
        if (!atomicReplace(backupTemporaryPath_, backupPath_))
        {
            std::filesystem::remove(temporaryPath_, error);
            std::filesystem::remove(backupTemporaryPath_, error);
            return {false, "safe backup could not be atomically replaced"};
        }
    }
    else if (!validBackup)
    {
        error.clear();
        std::filesystem::copy_file(
            temporaryPath_,
            backupTemporaryPath_,
            std::filesystem::copy_options::overwrite_existing,
            error);
        if (error || readText(backupTemporaryPath_) != std::optional<std::string>{text})
        {
            std::filesystem::remove(temporaryPath_, error);
            std::filesystem::remove(backupTemporaryPath_, error);
            return {false, "initial safe backup could not be created"};
        }
        installCandidateBackup = true;
    }

    if (!atomicReplace(temporaryPath_, primaryPath_))
    {
        std::filesystem::remove(temporaryPath_, error);
        std::filesystem::remove(backupTemporaryPath_, error);
        return {false, "primary save could not be atomically replaced"};
    }
    if (installCandidateBackup &&
        !atomicReplace(backupTemporaryPath_, backupPath_))
    {
        std::filesystem::remove(backupTemporaryPath_, error);
        return {true, "primary save committed; recovery backup could not be installed"};
    }
    return {true, {}};
}

SaveWriteResult SaveRepository::preserveStashMigrationSources(SaveLoadStatus status) const
{ return preserveLayoutMigrationSources(status, "stash-pages-v1"); }
SaveWriteResult SaveRepository::preserveChestRigMigrationSources(SaveLoadStatus status) const
{ return preserveLayoutMigrationSources(status, "chest-rig-v2"); }
SaveWriteResult SaveRepository::preserveLayoutMigrationSources(
    SaveLoadStatus loadedFrom, std::string_view marker, bool onlyBackup) const
{
    if (loadedFrom != SaveLoadStatus::LoadedPrimary &&
        loadedFrom != SaveLoadStatus::RecoveredBackup)
        return {false, "migration has no loaded legacy source"};

    const std::string primaryStem = "profile.pre-" + std::string{marker} + ".";
    const auto preserve = [&](const std::filesystem::path &source, std::string_view stem) -> SaveWriteResult
    {
        const auto bytes = readText(source);
        if (!bytes) return {false, "legacy migration source could not be read"};
        const std::string suffix = checksum(*bytes) + ".json";
        const auto snapshot = directory_ / (std::string{stem} + suffix);
        std::error_code error;
        if (onlyBackup && std::filesystem::exists(directory_ / (primaryStem + suffix), error))
        {
            const auto existing = readText(directory_ / (primaryStem + suffix));
            return existing && *existing == *bytes
                ? SaveWriteResult{true, {}}
                : SaveWriteResult{false, "immutable migration backup differs from source"};
        }
        if (error) return {false, "migration backup could not be inspected"};
        if (std::filesystem::exists(snapshot, error))
        {
            const auto existing = readText(snapshot);
            return existing && *existing == *bytes
                ? SaveWriteResult{true, {}}
                : SaveWriteResult{false, "immutable migration backup differs from source"};
        }
        if (error) return {false, "migration backup could not be inspected"};
        // No overwrite option: even a name collision/race must not replace a backup.
        if (!std::filesystem::copy_file(source, snapshot,
                std::filesystem::copy_options::none, error) || error)
            return {false, "legacy migration backup could not be created"};
        const auto copied = readText(snapshot);
        if (!copied || *copied != *bytes)
            return {false, "legacy migration backup failed byte validation"};
        return {true, {}};
    };

    std::error_code error;
    if (!onlyBackup)
    {
        if (std::filesystem::exists(primaryPath_, error))
        {
            const auto preserved = preserve(primaryPath_, primaryStem);
            if (!preserved.succeeded) return preserved;
        }
        else if (error || loadedFrom == SaveLoadStatus::LoadedPrimary)
            return {false, "primary migration source could not be inspected"};
    }
    error.clear();
    if (std::filesystem::exists(backupPath_, error))
        return preserve(backupPath_, "profile.backup.pre-" + std::string{marker} + ".");
    if (error || loadedFrom == SaveLoadStatus::RecoveredBackup)
        return {false, "recovery migration source could not be inspected"};
    return {true, {}};
}

SaveLoadResult SaveRepository::load(const ContentRegistry &content) const
{
    const auto primaryText = readText(primaryPath_);
    if (primaryText.has_value())
    {
        SaveLoadResult result = deserializeProfileEnvelope(*primaryText, content);
        if (result.profile.has_value())
        {
            result.status = SaveLoadStatus::LoadedPrimary;
            if (&content == &publishedContentRegistry()) rememberEnvelope(*primaryText, result.sourceEnvelope);
            return result;
        }
    }

    const auto backupText = readText(backupPath_);
    if (backupText.has_value())
    {
        SaveLoadResult result = deserializeProfileEnvelope(*backupText, content);
        if (result.profile.has_value())
        {
            result.status = SaveLoadStatus::RecoveredBackup;
            if (&content == &publishedContentRegistry()) rememberEnvelope(*backupText, result.sourceEnvelope);
            result.message = "primary save was invalid; recovered safe backup";
            return result;
        }
    }

    if (!primaryText.has_value() && !backupText.has_value())
    {
        return {SaveLoadStatus::NotFound, std::nullopt, {}};
    }
    return {SaveLoadStatus::Failed, std::nullopt, "no valid primary or backup save"};
}

const std::filesystem::path &SaveRepository::primaryPath() const noexcept
{
    return primaryPath_;
}

const std::filesystem::path &SaveRepository::backupPath() const noexcept
{
    return backupPath_;
}
