#include "gun_presets.h"
#include "save_repository.h"
#include "save_envelope_contract.h"

#include "alpha_content_ids.h"
#include "base_defense_serialization.h"
#include "base_facility_layout_domain.h"
#include "base_fortification_serialization.h"
#include "base_morale_domain.h"
#include "base_resource_domain.h"
#include "base_siege_domain.h"
#include "chest_rig_layout_migration.h"
#include "combat_runtime_checkpoint_json.h"
#include "home_town_rooms.h"
#include "home_town_progress.h"
#include "home_town_spatial.h"
#include "home_town_supply.h"
#include "player_effects_serialization.h"
#include "raid_corpse_search.h"
#include "raid_lifecycle.h"
#include "raid_squad_save.h"
#include "regional_operations_domain.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <stdexcept>
#include <utility>
#include <nlohmann/json.hpp>

namespace
{
using Json = nlohmann::json;
using raidline::save::EnvelopeFeatures;

AssetInstanceId parseNonzeroAssetId(const Json &value)
{
    if (!value.is_number_unsigned() || value.get<AssetInstanceId>() == 0U)
        throw std::invalid_argument{"asset ID must be a nonzero uint64 integer"};
    return value.get<AssetInstanceId>();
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

WeaponFireMode parseFireMode(const Json &value)
{
    const auto name = value.get<std::string>();
    if (name == "semi_automatic") return WeaponFireMode::SemiAutomatic;
    if (name == "three_round_burst") return WeaponFireMode::ThreeRoundBurst;
    if (name == "automatic") return WeaponFireMode::Automatic;
    throw std::invalid_argument{"unknown weapon fire mode"};
}

RaidReloadMagazineRole parseReloadRole(const Json &value)
{
    const auto role = value.get<std::string>();
    if (role == "new_magazine") return RaidReloadMagazineRole::NewMagazine;
    if (role == "old_magazine") return RaidReloadMagazineRole::OldMagazine;
    throw std::invalid_argument{"unknown reload magazine role"};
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

std::optional<ItemOrientation> parseOrientation(std::string_view value)
{
    if (value == "0") return ItemOrientation::Degrees0;
    if (value == "90") return ItemOrientation::Degrees90;
    if (value == "180") return ItemOrientation::Degrees180;
    if (value == "270") return ItemOrientation::Degrees270;
    return std::nullopt;
}

std::optional<WeaponMalfunctionType> parseMalfunction(
    std::string_view value)
{
    if (value == "none") return WeaponMalfunctionType::None;
    if (value == "stovepipe") return WeaponMalfunctionType::Stovepipe;
    return std::nullopt;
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

std::optional<TutorialProgress> parseTutorial(std::string_view value)
{
    if (value == "find_storage") return TutorialProgress::FindStorage;
    if (value == "prepare_loadout") return TutorialProgress::PrepareLoadout;
    if (value == "find_raid_gate") return TutorialProgress::FindRaidGate;
    if (value == "complete") return TutorialProgress::Complete;
    return std::nullopt;
}

std::optional<RaidResultOutcome> parseRaidOutcome(std::string_view value)
{
    if (value == "extracted") return RaidResultOutcome::Extracted;
    if (value == "player_dead") return RaidResultOutcome::PlayerDead;
    if (value == "active_quit") return RaidResultOutcome::ActiveQuit;
    if (value == "abnormal_quit") return RaidResultOutcome::AbnormalQuit;
    return std::nullopt;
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

std::optional<BaseResidentProfession> parseBaseResidentProfession(
    std::string_view value)
{
    if (value == "general") return BaseResidentProfession::General;
    if (value == "medical") return BaseResidentProfession::Medical;
    if (value == "engineering") return BaseResidentProfession::Engineering;
    if (value == "combat") return BaseResidentProfession::Combat;
    return std::nullopt;
}

BaseProfessionCounts parseBaseProfessionCounts(const Json &value)
{
    return {
        value.at("general").get<std::uint32_t>(),
        value.at("medical").get<std::uint32_t>(),
        value.at("engineering").get<std::uint32_t>(),
        value.at("combat").get<std::uint32_t>()};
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

BaseSiegeOutcome parseBaseSiegeOutcome(std::string_view value)
{
    if (value == "none") return BaseSiegeOutcome::None;
    if (value == "defended") return BaseSiegeOutcome::Defended;
    if (value == "soft_failure") return BaseSiegeOutcome::SoftFailure;
    throw std::runtime_error{"Base siege outcome is invalid"};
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

std::optional<BaseMoraleTier> parseBaseMoraleTier(std::string_view value)
{
    if (value == "low") return BaseMoraleTier::Low;
    if (value == "stable") return BaseMoraleTier::Stable;
    if (value == "high") return BaseMoraleTier::High;
    return std::nullopt;
}

std::optional<BaseMoraleTrend> parseBaseMoraleTrend(std::string_view value)
{
    if (value == "falling") return BaseMoraleTrend::Falling;
    if (value == "steady") return BaseMoraleTrend::Steady;
    if (value == "rising") return BaseMoraleTrend::Rising;
    return std::nullopt;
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

BaseCommunityEventState parseBaseCommunityEvent(const Json &value)
{
    return {
        BaseCommunityEventDefinitionId{
            value.at("definition_id").get<std::string>()},
        value.at("cycle_index").get<std::uint64_t>()};
}

BaseWishInstanceId parseWishInstance(const Json &value)
{
    return {value.at("cycle_index").get<std::uint64_t>(),
        BasePriorityDefinitionId{value.at("definition_id").get<std::string>()}};
}

BaseWishExpeditionSnapshot parseWishSnapshot(const Json &value)
{
    const auto category = value.at("category").get<unsigned>();
    if (category > static_cast<unsigned>(BaseSupplyCategory::Security))
        throw std::invalid_argument{"invalid wish contribution category"};
    return {parseWishInstance(value.at("wish")), static_cast<BaseSupplyCategory>(category),
        value.at("required").get<std::uint32_t>(), value.at("version").get<std::string>()};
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

Vec2 parseVector(const Json &value)
{
    return {value.at("x").get<float>(), value.at("y").get<float>()};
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

LostRaidRecordKind parseLostRecordKind(const Json &value, std::uint32_t schemaVersion)
{
    if (!value.contains("kind")) return LostRaidRecordKind::Player;
    if (schemaVersion >= 76 && value.at("kind") == "squad_support") return LostRaidRecordKind::SpecialistSupport;
    if (schemaVersion >= 76 && value.at("kind") == "squad_sniper") return LostRaidRecordKind::SpecialistSniper;
    if (schemaVersion < 74 || value.at("kind") != "fire_support")
        throw std::invalid_argument("invalid fire-support loss kind");
    return LostRaidRecordKind::FireSupport;
}

RaidFireSupportLoan parseFireSupportLoan(const Json &value)
{
    const auto orientation = parseOrientation(value.at("original_orientation").get<std::string>());
    if (!orientation) throw std::invalid_argument("invalid fire-support loan orientation");
    const auto &origin = value.at("return_origin");
    return {value.at("asset_id").get<AssetInstanceId>(),
        {origin.at("x").get<int>(), origin.at("y").get<int>()}, *orientation};
}

// The references live for one decoded envelope. Parse into a local profile,
// then validate and migrate it before returning any state to the caller.
void readTownSupply(const Json &town, HomeTownSupply &supply)
{
    const auto number=[](const Json &v, std::uint32_t maximum) {
        if (!v.is_number_unsigned() || v.get<std::uint64_t>()>maximum)
            throw std::invalid_argument{"town supply integer outside contract"};
        return v.get<std::uint32_t>();
    };
    const auto version=number(town.at("supply_version"),4);
    if (version==0)
        throw std::invalid_argument{"unsupported town supply version"};
    const auto &value=town.at("supply");
    if (value.contains("radio_contact")!=(version==4))
        throw std::invalid_argument{"missing or unexpected town radio contact"};
    if (version==4) supply.radioContact=value.at("radio_contact").get<bool>();
    supply.doorOpen=value.at("door_open").get<bool>();
    supply.doorBroken=value.at("door_broken").get<bool>();
    supply.doorDamage=static_cast<int>(number(value.at("door_damage"),kTownSupplyDoorHealth));
    supply.attempts=number(value.at("attempts"),std::numeric_limits<std::uint32_t>::max());
    const auto &slots=value.at("containers");
    const std::size_t end=version==1 ? 6U : version<4 ? kTownPoliceNote : kTownSupplyKeys.size();
    if (!slots.is_object() || slots.size()!=(version==1 ? end : end-1))
        throw std::invalid_argument{"invalid town supply containers"};
    for (std::size_t i=0; i<end; ++i) {
        if (kTownSupplyKeys[i].empty()) continue;
        const auto &slot=slots.at(std::string{kTownSupplyKeys[i]});
        supply.opened[i]=slot.at("opened").get<bool>();
        supply.known[i]=slot.at("known").get<bool>();
        supply.remaining[i]=static_cast<int>(number(slot.at("remaining"),i==kTownPoliceAmmo ? kTownPoliceRounds : 1));
        if(slot.contains("deposits")!=(version>=3)) throw std::invalid_argument{"missing or unexpected town grid"};
        if(version>=3) {
            const auto &grid=slot.at("deposits");
            if(!grid.is_array() || grid.size()>48) throw std::invalid_argument{"invalid town grid"};
            for(const auto &p:grid)
                supply.deposits[i].push_back({p.at("id").get<std::string>(),
                    static_cast<int>(number(p.at("x"),7)),static_cast<int>(number(p.at("y"),5)),
                    static_cast<std::uint32_t>(number(p.at("count"),std::numeric_limits<std::uint32_t>::max()))});
        }
    }
    if (!validTownSupply(supply)) throw std::invalid_argument{"inconsistent town supply state"};
}

// Only saves predating this store have neither supply field. Never repair an
// invalid position in a current save: the repository must try its backup.
void migrateTownSupply(ProfileState &profile)
{
    auto &town=profile.homeFounding.town;
    if (town.depletedRooms.erase("food")) {
        // The original cache awarded two meals and one bottle. All three
        // have already left the building, even if subsequently consumed.
        for (std::size_t i=0; i<3; ++i) {
            town.supply.opened[i]=town.supply.known[i]=true;
            town.supply.remaining[i]=0;
        }
    } else if (town.returnedFood) {
        throw std::invalid_argument{"legacy food delivery without the original cache"};
    }
    const auto toHall=[](Vec2 point) {
        if (!std::isfinite(point.x) || !std::isfinite(point.y) ||
            point.x<0 || point.y<0 || point.x>720 || point.y>540)
            throw std::invalid_argument{"invalid legacy food store position"};
        return townSupplySafePosition(point,false);
    };
    if (town.roomId=="food" && town.hasPlayerPosition) {
        town.playerPosition=toHall(town.playerPosition);
        if (auto &body=profile.basePlayerEffects; body && body->scope.activity==WeaponActionActivity::BaseDaily &&
            body->scope.baseSiteDefinitionId==kFoundingRegion) {
            if (body->worldSize.x!=720 || body->worldSize.y!=540)
                throw std::invalid_argument{"unexpected legacy food store size"};
            const Vec2 center=toHall({body->playerPosition.x+kHomePlayerSize.x*.5F,
                                      body->playerPosition.y+kHomePlayerSize.y*.5F});
            body->worldSize=findHomeTownRoom("food")->size;
            body->playerPosition={center.x-kHomePlayerSize.x*.5F,center.y-kHomePlayerSize.y*.5F};
        }
    }
    if (const auto it=town.roomEnemies.find("food"); it!=town.roomEnemies.end()) {
        if (it->second.size()>24) throw std::invalid_argument{"too many food store enemies"};
        for (auto &enemy:it->second) enemy.position=toHall(enemy.position);
    }
    for (const auto &[id,asset]:profile.assets.records()) {
        const auto *ground=std::get_if<BaseGroundAssetLocation>(&asset.location);
        if (ground && ground->townRoomId=="food")
            std::get<BaseGroundAssetLocation>(profile.assets.findMutable(id)->location).position=toHall(ground->position);
    }
}

// Only map positions in the three replaced rooms of pre-v2 saves. Keep all
// existing asset identities, room history and defeated enemy states.
void migrateTownInteriors(ProfileState &p)
{
    auto &t=p.homeFounding.town;
    const auto convert=[](std::string_view old,Vec2 point) {
        const Vec2 extent=old=="house" ? Vec2{640,500} :
                          old=="clothes" ? Vec2{720,560} : Vec2{1120,800};
        if (!(point.x>=0 && point.y>=0 && point.x<=extent.x && point.y<=extent.y))
            throw std::invalid_argument{"invalid legacy room coordinates"};
        return survivalSafeCenter(old=="supermarket"?"tools":old,point);
    };
    for (const auto id:{"house","clothes","supermarket"}) {
        const std::string_view old=id;
        const std::string name=old=="supermarket"?"tools":id;
        if (t.depletedRooms.erase(id)) {
            const auto index=old=="house"?7:old=="clothes"?10:9;
            t.supply.opened[index]=t.supply.known[index]=true;
            t.supply.remaining[index]=0;
        }
        if (t.roomId==old) {
            t.roomId=name;
            if (t.hasPlayerPosition) t.playerPosition=convert(old,t.playerPosition);
            if (auto &body=p.basePlayerEffects; body && body->scope.activity==WeaponActionActivity::BaseDaily &&
                body->scope.baseSiteDefinitionId==kFoundingRegion) {
                const auto c=convert(old,{body->playerPosition.x+20,body->playerPosition.y+26});
                body->worldSize=findHomeTownRoom(name)->size;
                body->playerPosition={c.x-20,c.y-26};
            }
        }
        if (auto states=t.roomEnemies.extract(id); !states.empty()) {
            states.key()=name;
            for (auto &enemy:states.mapped()) {
                const auto c=convert(old,enemy.position);
                enemy.position=old=="supermarket" ? Vec2{300,186} : Vec2{c.x-20,c.y-25};
            }
            if (!t.roomEnemies.insert(std::move(states)).inserted)
                throw std::invalid_argument{"conflicting room histories"};
        }
        for (const auto &[assetId,asset]:p.assets.records()) {
            const auto *g=std::get_if<BaseGroundAssetLocation>(&asset.location);
            if (g && g->townRoomId==old) {
                auto &at=std::get<BaseGroundAssetLocation>(p.assets.findMutable(assetId)->location);
                at.position=convert(old,g->position);
                at.townRoomId=name;
            }
        }
    }
    if (t.openedDoors.erase("supermarket/front")) t.openedDoors.emplace("tools/front");
}

// Pre-v4 saves had one atomic police-room cache. Its depletion survives
// subsequent sale or loss and never implies that the new radio call happened.
void migratePoliceStation(ProfileState &profile)
{
    auto &town=profile.homeFounding.town;
    if (town.depletedRooms.contains("police")) {
        for (int i=kTownPoliceGun;i<=kTownPoliceAmmo;++i) {
            town.supply.opened[i]=town.supply.known[i]=true;
            town.supply.remaining[i]=0;
        }
    }
    const bool police=town.roomId=="police";
    if (police || town.roomId.empty()) {
        const auto restorePlayer=[police](Vec2 center) {
            if (!police) return restorePoliceExterior(center);
            if (!legacyPoliceArrival(center))
                throw std::invalid_argument{"invalid legacy police station position"};
            return validHomeTownArrival("police",center,kHomePlayerSize,{}) ? center :
                survivalSafeCenter("police",center);
        };
        if (town.hasPlayerPosition) town.playerPosition=restorePlayer(town.playerPosition);
        if (auto &body=profile.basePlayerEffects; body &&
            body->scope.activity==WeaponActionActivity::BaseDaily &&
            body->scope.baseSiteDefinitionId==kFoundingRegion) {
            constexpr Vec2 half{kHomePlayerSize.x*.5F,kHomePlayerSize.y*.5F};
            const Vec2 center{body->playerPosition.x+half.x,body->playerPosition.y+half.y};
            const auto safe=restorePlayer(center);
            if (safe.x!=center.x || safe.y!=center.y)
                body->playerPosition={safe.x-half.x,safe.y-half.y};
        }
    }
    for (auto &[id,roster]:town.roomEnemies) {
        if (id!="police" && id!="street") continue;
        const Vec2 half=id=="police" ? Vec2{20,25} : Vec2{23,26};
        for (auto &enemy:roster) {
            if (enemy.health<=0) continue;
            const auto p=enemy.position;
            if (id=="police" && !(p.x>=0 && p.y>=0 && p.x<=1280 && p.y<=860))
                throw std::invalid_argument{"invalid legacy police station enemy"};
            const Vec2 center{p.x+half.x,p.y+half.y};
            const auto safe=id=="police" ? survivalSafeCenter(id,center) : restorePoliceExterior(center,half.x);
            if (safe.x!=center.x || safe.y!=center.y)
                enemy.position={safe.x-half.x,safe.y-half.y};
        }
    }
    for (const auto &[id,asset]:profile.assets.records()) {
        const auto *ground=std::get_if<BaseGroundAssetLocation>(&asset.location);
        if (!ground || ground->baseSiteDefinitionId!=kFoundingRegion) continue;
        const auto p=ground->position;
        if (ground->townRoomId=="police") {
            if (!(p.x>=0 && p.y>=0 && p.x<=1280 && p.y<=860))
                throw std::invalid_argument{"invalid legacy police station drop"};
            std::get<BaseGroundAssetLocation>(profile.assets.findMutable(id)->location).position=
                survivalSafeCenter("police",p);
        } else if (ground->townRoomId.empty()) {
            std::get<BaseGroundAssetLocation>(profile.assets.findMutable(id)->location).position=
                restorePoliceExterior(p);
        }
    }
}

struct ProfileReader
{
    const Json &envelope;
    const Json &payload;
    const ContentRegistry &content;
    const std::string &contentVersion;
    std::uint32_t schemaVersion;
    const EnvelopeFeatures &features;

    void readHeader(ProfileState &) const;
    void readBaseServices(ProfileState &) const;
    void readHomeRegion(ProfileState &) const;
    void readPendingRaid(ProfileState &) const;
    void readRaidLayout(PendingRaidSnapshot &, const Json &) const;
    void readRaidTravel(PendingRaidSnapshot &, const Json &, const ProfileState &) const;
    void readRaidObjectives(PendingRaidSnapshot &, const Json &) const;
    void readRaidResult(ProfileState &) const;
};

void ProfileReader::readHeader(ProfileState &profile) const
{
    if (payload.contains("emergency_power"))
    {
        if (!features.power) throw std::invalid_argument{"emergency power requires schema 67"};
        profile.emergencyPower = parseEmergencyPower(payload.at("emergency_power"));
    }
    if (payload.contains("resident_medical_reserve_policy"))
    {
        const auto &policy = payload.at("resident_medical_reserve_policy");
        const auto &automatic = policy.at("automatic_admission");
        const auto &priority = policy.at("profession_priority");
        auto &destination = profile.residentMedicalReservePolicy;
        if (!features.reserve || !automatic.is_boolean() || !priority.is_array() ||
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
            throw std::invalid_argument{"Raid extraction permissions must be an array"};
        for (const Json &id : permissions)
            if (!profile.raidExtractionPermissions.emplace(id.get<std::string>()).second)
                throw std::invalid_argument{"Raid extraction permission is duplicated"};
    }
    else if (payload.contains("raid_extraction_permissions"))
        throw std::invalid_argument{"Raid credentials require schema 57"};
    if (schemaVersion >= 56 && !payload.at("chest_rig_layout_version").is_number_unsigned())
        throw std::invalid_argument{"chest rig layout marker is invalid"};
    profile.chestRigLayoutVersion = schemaVersion >= 56
        ? payload.at("chest_rig_layout_version").get<std::uint32_t>() : 0U;
    if (schemaVersion >= 56 && profile.chestRigLayoutVersion != 1)
        throw std::invalid_argument{"unsupported chest rig layout version"};
    if (schemaVersion >= 55 && !payload.at("stash_layout_version").is_number_unsigned())
        throw std::invalid_argument{"warehouse layout marker is invalid"};
    profile.stashLayoutVersion = schemaVersion >= 55
        ? payload.at("stash_layout_version").get<std::uint32_t>() : 0U;
    if (schemaVersion >= 45)
    {
        const auto &founding = payload.at("home_founding");
        profile.homeFounding.established = founding.at("established").get<bool>();
        profile.homeFounding.hintsDismissed = founding.at("hints_dismissed").get<bool>();
        profile.homeFounding.layoutVersion = founding.at("layout_version").get<std::uint32_t>();
        if (profile.homeFounding.layoutVersion!=kFixedHomeTownLayout && founding.contains("town"))
            throw std::invalid_argument{"unexpected town state in legacy layout"};
        if (profile.homeFounding.layoutVersion==kFixedHomeTownLayout) {
            const auto &v=founding.at("town");
            auto &t=profile.homeFounding.town;
            t.roomId=v.at("room").get<std::string>(); t.hasPlayerPosition=v.at("has_position").get<bool>();
            t.playerPosition={v.at("player_x").get<float>(),v.at("player_y").get<float>()};
            t.openedDoors=v.at("opened_doors").get<std::set<std::string>>();
            t.depletedRooms=v.at("depleted").get<std::set<std::string>>();
            t.returnedFood=v.at("returned_food").get<bool>(); t.deviceRepaired=v.at("device_repaired").get<bool>();
            t.emergencyMealIssued=v.value("emergency_meal_issued",false);
            t.freightRoomRestored=v.value("freight_room_restored",false);
            // Earlier town saves lack both keys. Never repair partial or invalid state by refilling.
            if (v.contains("survival_version") || v.contains("survival")) {
                const auto &version=v.at("survival_version");
                if (!version.is_number_unsigned() || (version!=1 && version!=2))
                    throw std::invalid_argument{"unsupported survival version"};
                const auto &n=v.at("survival");
                t.survival={n.at("satiety").get<double>(),n.at("water").get<double>(),
                            n.at("stamina").get<double>(),n.at("delay").get<double>(),
                            n.at("winded").get<bool>()};
                if (version==2) {
                    const auto &limit=n.at("health_limit");
                    if (!limit.is_number_unsigned() || limit.get<std::uint64_t>()>kTownFullHealth)
                        throw std::invalid_argument{"invalid survival health limit"};
                    t.survival.effectiveHealthLimit=limit.get<int>();
                    t.survival.staminaLimit=n.at("stamina_limit").get<double>();
                    t.survival.deprivationSeconds=n.at("deprivation_seconds").get<double>();
                } else if (n.contains("health_limit") || n.contains("stamina_limit") || n.contains("deprivation_seconds")) {
                    throw std::invalid_argument{"survival fields require version 2"};
                }
                if (!validPlayerSurvival(t.survival))
                    throw std::invalid_argument{"invalid survival values"};
            }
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
    if (payload.contains("gun_presets_v1")) {
        const auto &data = payload.at("gun_presets_v1");
        const auto &known = data.at("known");
        const auto &presets = data.at("presets");
        if (!known.is_array() || !presets.is_array() || known.size() > content.items().size() ||
            presets.size() > content.items().size()*kGunPresetNames.size())
            throw std::invalid_argument{"invalid gunsmith catalogue"};
        for (const auto &part : known)
            if (!profile.knownGunComponents.emplace(part.get<std::string>()).second)
                throw std::invalid_argument{"duplicate known component"};
        for (const auto &entry : presets) {
            GunPreset preset{ItemDefinitionId{entry.at("weapon").get<std::string>()},
                             parseFireMode(entry.at("fire_mode")), {}};
            const auto &parts = entry.at("parts");
            if (!parts.is_array() || parts.size() > static_cast<std::size_t>(WeaponComponentSlot::Count))
                throw std::invalid_argument{"invalid component count"};
            for (const auto &part : parts)
                if (!preset.parts.emplace(part.get<std::string>()).second)
                    throw std::invalid_argument{"duplicate preset component"};
            const auto key = std::pair{preset.weapon, entry.at("name").get<std::string>()};
            if (!profile.gunPresets.emplace(key,std::move(preset)).second)
                throw std::invalid_argument{"duplicate gun preset"};
        }
    }
    if (payload.contains("supply_targets")) {
        const auto &targets = payload.at("supply_targets");
        if (!targets.is_object() || targets.size() > content.items().size())
            throw std::invalid_argument{"invalid supply target list"};
        for (const auto &[key, value] : targets.items()) {
            if (!value.is_number_integer() || value <= 0 || value > 9999)
                throw std::invalid_argument{"invalid supply target"};
            const ItemDefinitionId id{key};
            (void)content.item(id);
            profile.supplyTargets.emplace(id,value.get<std::uint32_t>());
        }
    }
    const auto tutorial = parseTutorial(
        payload.at("tutorial").get<std::string>());
    if (!tutorial.has_value() ||
        envelope.at("profile_id").get<std::string>() != profile.profileId ||
        envelope.at("revision").get<ProfileRevision>() != profile.revision)
    {
        throw std::invalid_argument{"save header does not match payload"};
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
            throw std::invalid_argument{"bleeding severity is invalid"};
        }
        if (!features.fracture && medical.contains("leg_fractured"))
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
            features.fracture && medical.at("leg_fractured").get<bool>()};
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
}

void ProfileReader::readBaseServices(ProfileState &profile) const
{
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
                throw std::invalid_argument{"Base facility site layout is duplicated"};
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
                    throw std::invalid_argument{"Base facility spatial layout is duplicated"};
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
                throw std::invalid_argument{"Base supply policy is invalid"};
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
                if (!features.reserve || !usesReserve.is_boolean())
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
        if (features.armor)
        {
            profile.baseManufacturing.armorRepairRecipeUnlocked =
                manufacturing.at("armor_repair_recipe_unlocked").get<bool>();
        }
        else if (manufacturing.contains("armor_repair_recipe_unlocked"))
        {
            throw std::invalid_argument{"armor repair unlock requires schema 64 and compatible content"};
        }
        if (!manufacturing.at("active_order").is_null())
        {
            const Json &order = manufacturing.at("active_order");
            BaseManufacturingOrder active;
            active.jobId = order.at("job_id").get<BaseServiceJobId>();
            active.recipeDefinitionId =
                BaseManufacturingRecipeDefinitionId{
                    order.at("recipe_definition_id").get<std::string>()};
            if (!features.armor &&
                (active.recipeDefinitionId == kArmorRepairResearchId ||
                 active.recipeDefinitionId == kArmorRepairRecipeId))
            {
                throw std::invalid_argument{"armor repair workshop order requires schema 64 and compatible content"};
            }
            if (!features.fracture && active.recipeDefinitionId == kRaidFieldSplintRecipeId)
                throw std::invalid_argument("field splint workshop order requires schema 72 and content 90");
            if (!features.illumination && active.recipeDefinitionId == kThrownIlluminationRecipeId)
            {
                throw std::invalid_argument{"field flare manufacturing requires schema 65 and content 81"};
            }
            if ((schemaVersion < 66 || !supportsFreightBreachContent(contentVersion)) &&
                active.recipeDefinitionId == kFreightBreachRecipeId)
                throw std::invalid_argument{"freight breach order requires schema 66 and compatible content"};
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
        throw std::invalid_argument{"melee checkpoint requires schema 54"};
}

void ProfileReader::readHomeRegion(ProfileState &profile) const
{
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
                throw std::invalid_argument{"Home perimeter site is duplicated"};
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
                throw std::invalid_argument{"Home perimeter result history is invalid"};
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
                throw std::invalid_argument{"Raid intelligence archive is duplicated"};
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
                throw std::invalid_argument{"Raid interior intelligence is duplicated"};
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
            throw std::invalid_argument{"transaction history is invalid"};
        }
    }

    if (schemaVersion >= 2)
    {
        for (const Json &settlement : payload.at("committed_settlements"))
        {
            const std::string value = settlement.get<std::string>();
            if (value.empty() || !profile.committedSettlements.insert(value).second)
            {
                throw std::invalid_argument{"settlement history is invalid"};
            }
        }
    }
    if (features.fireSupport)
    {
        const auto &replacement = payload.at("fire_support_replacement");
        if (!replacement.is_null())
            profile.fireSupportReplacement = RaidFireSupportReplacement{
                replacement.at("death_settlement_id").get<std::string>(),
                replacement.at("ready_world_minute").get<std::uint64_t>()};
    }
    else if (payload.contains("fire_support_replacement"))
        throw std::invalid_argument("fire-support replacement requires schema 74");
    if (features.rendezvous)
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
            if (id == kRaidNightRendezvousRescueId && !features.rendezvous)
                throw std::invalid_argument("night rendezvous receipt requires schema 73 and content 91");
            if (!profile.committedRescues.insert(std::move(id)).second)
            {
                throw std::invalid_argument{"rescue history is invalid"};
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
                throw std::invalid_argument{"lost Raid record outcome is invalid"};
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
                throw std::invalid_argument{"lost Raid record is duplicated"};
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
                throw std::invalid_argument{"recovery task outcome is invalid"};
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
                    throw std::invalid_argument{"recovery result contains duplicate assets"};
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

    const auto assetLoad = parseAssetRegistry(profile.assets, payload.at("assets"), schemaVersion,
        features.freight, features.fuel, features.armor, features.illumination, features.backpack, content);
    if (assetLoad.status == SaveLoadStatus::Failed) throw std::invalid_argument{assetLoad.message};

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
}

void ProfileReader::readPendingRaid(ProfileState &profile) const
{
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
            throw std::invalid_argument{"Raid credential snapshot requires schema 57"};
        raid.raidId = value.at("raid_id").get<std::string>();
        raid.settlementId = value.at("settlement_id").get<std::string>();
        raid.rulesVersion = value.at("rules_version").get<std::string>();
        if (value.contains("backpack_recovery_enabled"))
        {
            const auto &enabled = value.at("backpack_recovery_enabled");
            if (!features.backpack || !enabled.is_boolean())
                throw std::invalid_argument{"Raid backpack recovery requires a boolean in schema 66 and compatible backpack recovery content"};
            raid.backpackRecoveryEnabled = enabled.get<bool>();
        }
        if (value.contains("freight_breach_enabled"))
        {
            const auto &enabled = value.at("freight_breach_enabled");
            if (schemaVersion < 66 || !supportsFreightBreachContent(contentVersion) ||
                !enabled.is_boolean())
                throw std::invalid_argument{"freight breach requires a boolean in schema 66 and compatible content"};
            raid.freightBreachEnabled = enabled.get<bool>();
        }
        if (value.contains("hospital_medical_reserve_enabled"))
        {
            const auto &enabled = value.at("hospital_medical_reserve_enabled");
            if (!features.reserve || !enabled.is_boolean())
                throw std::invalid_argument{"hospital medical reserve snapshot requires schema 68"};
            raid.hospitalMedicalReserveEnabled = enabled.get<bool>();
        }
        if (value.contains("field_intelligence_trade"))
        {
            if (!features.fieldTrade)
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
                throw std::invalid_argument{"hospital night vision Loot requires schema 61 and compatible content"};
            raid.hospitalNightVisionLoot = value.at("hospital_night_vision_loot").get<bool>();
        }
        if (value.contains("office_lockbox"))
        {
            const auto &box = value.at("office_lockbox");
            const auto &attempts = box.at("attempts");
            if (!features.freight || contentVersion != kGunsmithFirstBatchContentVersion ||
                !attempts.is_number_unsigned() || attempts.get<std::uint64_t>() > std::numeric_limits<std::uint32_t>::max())
                throw std::invalid_argument{"invalid office lockbox"};
            raid.pickBox = RaidPickBoxSnapshot{parseNonzeroAssetId(box.at("container_asset_id")),
                box.at("unlocked").get<bool>(), attempts.get<std::uint32_t>()};
        }
        if (value.contains("freight_key_loot_slot_id") || value.contains("sealed_freight_crate"))
        {
            if (!features.freight)
                throw std::invalid_argument{"freight Loot requires schema 62 and compatible content"};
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
            if (!features.fuel)
                throw std::invalid_argument{"fuel extraction requires schema 63 and compatible content"};
            raid.fuelExtractionLootAssetId = parseNonzeroAssetId(value.at("fuel_extraction_loot_asset_id"));
        }
        if (raid.rulesVersion == kRaidRunnerRulesVersion &&
            (schemaVersion < 58 || !runnerCompatibleContent(contentVersion)))
            throw std::invalid_argument{"runner Raid requires schema 58+ and compatible content 73 or later"};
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
                throw std::invalid_argument{"legacy schema contains a corpse source"};
            if (enemy.contains("torso_armor")) {
                if (schemaVersion < 50) throw std::invalid_argument("legacy enemy cannot contain armor");
                const auto &armor = enemy.at("torso_armor");
                raid.enemies.back().torsoArmor = EnemyArmorState{armor.at(0).get<int>(), armor.at(1).get<std::uint32_t>(), armor.at(2).get<std::uint32_t>()};
            }
            if (schemaVersion >= 58 && raid.rulesVersion == kRaidRunnerRulesVersion &&
                (!enemy.contains("variant") || enemy.at("variant").is_null()))
                throw std::invalid_argument{"runner Raid is missing a frozen enemy variant"};
            if (enemy.contains("variant") && !enemy.at("variant").is_null())
            {
                if (schemaVersion < 58)
                    throw std::invalid_argument{"legacy Raid cannot acquire enemy variants"};
                const auto variant = parseEnemyVariantSnapshotJson(enemy.at("variant"));
                if (variant.kind == EnemyVariantKind::LowLunge)
                {
                    if (!features.fracture)
                        throw std::invalid_argument("hospital low-lunge enemy requires schema 72 and content 90");
                }
                else if (raid.rulesVersion != kRaidRunnerRulesVersion)
                    throw std::invalid_argument{"legacy Raid cannot acquire enemy variants"};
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
                    throw std::invalid_argument{"Raid encounter kind is invalid"};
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
            if (!features.fracture && definitionId == kRaidFieldSplintId)
                throw std::invalid_argument("frozen field splint requires schema 72 and content 90");
            if (!features.fuel && definitionId == kRaidFuelCanId)
                throw std::invalid_argument{"frozen fuel Loot requires schema 63 and compatible content"};
            if (!features.armor && definitionId == kArmorRepairBlueprintId)
                throw std::invalid_argument{"frozen armor repair blueprint requires schema 64 and compatible content"};
            if (!features.illumination && definitionId == kThrownIlluminationItemId)
                throw std::invalid_argument{"frozen field flare requires schema 65 and content 81"};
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
                    features.freight, features.fuel, features.armor, features.illumination, false, content);
                if (loaded.status == SaveLoadStatus::Failed) throw std::invalid_argument{loaded.message};
            }
        }
        if (schemaVersion >= 52)
            for (std::size_t i{}; i < raid.loot.size(); ++i)
                raid.loot[i].corpseContainerAssetId = value.at("loot")[i].at("corpse_container_asset_id").get<AssetInstanceId>();
        else
            for (const auto &loot : value.at("loot"))
                if (loot.contains("corpse_container_asset_id") && loot.at("corpse_container_asset_id").get<AssetInstanceId>())
                    throw std::invalid_argument{"legacy schema contains a corpse origin"};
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
                throw std::invalid_argument{"starting bleeding severity is invalid"};
            }
            if (!features.fracture && medical.contains("leg_fractured"))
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
                features.fracture && medical.at("leg_fractured").get<bool>()};
        }
        readRaidLayout(raid, value);
        readRaidTravel(raid, value, profile);
        readRaidObjectives(raid, value);
        profile.pendingRaid = std::move(raid);
    }
}

void ProfileReader::readRaidLayout(PendingRaidSnapshot &raid, const Json &value) const
{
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
            if (!features.blockade)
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
                    throw std::invalid_argument{"Invalid road network"};
                for (const auto &row : network)
                {
                    if (!row.is_array() || row.size() != 5 ||
                        !std::all_of(row.begin(), row.end(), [](const Json &v) {
                            return v.is_number_unsigned() && v.get<std::uint64_t>() <= 400;
                        }))
                        throw std::invalid_argument{"Invalid road segment"};
                    RaidRoadSegment s{row[0].get<int>(),
                                      row[1].get<int>(),
                                      row[2].get<int>(),
                                      row[3].get<int>(),
                                      {}};
                    const int k = row[4].get<int>();
                    if (k > 2 || s.y2 > 225 || s.x2 < s.x1 || s.y2 < s.y1 ||
                        ((s.x1 == s.x2) == (s.y1 == s.y2)))
                        throw std::invalid_argument{"Invalid road geometry"};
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
                    throw std::invalid_argument{"Raid road kind is invalid"};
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
                throw std::invalid_argument{"Raid layout fallback reason is invalid"};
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
                    throw std::invalid_argument{"Raid district kind is invalid"};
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
                    throw std::invalid_argument{"Raid terrain kind is invalid"};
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
                    throw std::invalid_argument{"Raid outdoor prop is invalid"};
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
                    throw std::invalid_argument{"Raid anchor kind is invalid"};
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
                        throw std::invalid_argument{"Raid resource point kind is invalid"};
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
        throw std::invalid_argument{"incompatible hybrid hospital layout version"};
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
}

void ProfileReader::readRaidTravel(PendingRaidSnapshot &raid, const Json &value,
                                  const ProfileState &profile) const
{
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
            if (!features.power) throw std::invalid_argument{"emergency power requires schema 67"};
            raid.travel.startingEmergencyPower = parseEmergencyPower(travel.at("starting_emergency_power"));
        }
        if (travel.contains("starting_manufacturing_power_bonus_minutes"))
        {
            if (!features.power) throw std::invalid_argument{"emergency power requires schema 67"};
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
                    throw std::invalid_argument{"starting Raid intelligence is duplicated"};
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
                        if (!features.reserve || !usesReserve.is_boolean())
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
            throw std::invalid_argument{"legacy regional route snapshot is invalid"};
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
}

void ProfileReader::readRaidObjectives(PendingRaidSnapshot &raid, const Json &value) const
{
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
    if (features.scavenger)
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
    if (features.fireSupport)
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
    if (features.rendezvous)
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
                throw std::invalid_argument{"night rendezvous cannot use a hospital escort"};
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
            throw std::invalid_argument{"pending rescue subject kind is invalid"};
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
                throw std::invalid_argument{"pending rescue profession is invalid"};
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
                throw std::invalid_argument{"unsupported hospital survivor escort snapshot"};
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
            throw std::invalid_argument{"self-recovery outcome is invalid"};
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
                throw std::invalid_argument{"self-recovery source slot is invalid"};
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
            if (!features.pursuit)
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
}

void ProfileReader::readRaidResult(ProfileState &profile) const
{
    if (schemaVersion >= 2 && !payload.at("last_raid_result").is_null())
    {
        const Json &value = payload.at("last_raid_result");
        const auto outcome = parseRaidOutcome(
            value.at("outcome").get<std::string>());
        if (!outcome.has_value())
        {
            throw std::invalid_argument{"Raid result outcome is invalid"};
        }
        LastRaidResult result;
        if (features.fireSupport)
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
                throw std::invalid_argument{"Raid result permissions must be an array"};
            for (const Json &id : permissions)
                result.unlockedExtractionPermissions.emplace_back(id.get<std::string>());
        }
        else if (value.contains("unlocked_extraction_permissions"))
            throw std::invalid_argument{"Raid result permissions require schema 57"};
        result.settlementId =
            value.at("settlement_id").get<std::string>();
        result.outcome = *outcome;
        if (value.contains("fuel_extraction_paid"))
        {
            if (!features.fuel)
                throw std::invalid_argument{"fuel payment requires schema 63 and compatible content"};
            result.fuelExtractionPaid = value.at("fuel_extraction_paid").get<bool>();
            if (result.fuelExtractionPaid && *outcome != RaidResultOutcome::Extracted)
                throw std::invalid_argument{"fuel payment requires an extracted result"};
        }
        for (const Json &id :
             value.at("returned_item_definition_ids"))
        {
            ItemDefinitionId definitionId{id.get<std::string>()};
            if (!features.fuel && definitionId == kRaidFuelCanId)
                throw std::invalid_argument{"returned fuel requires schema 63 and compatible content"};
            if (!features.armor && definitionId == kArmorRepairBlueprintId)
                throw std::invalid_argument{"returned armor repair blueprint requires schema 64 and compatible content"};
            if (!features.illumination && definitionId == kThrownIlluminationItemId)
                throw std::invalid_argument{"returned field flare requires schema 65 and content 81"};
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
}

SaveLoadResult deserializeParsedProfileEnvelope(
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
        if (!raidline::save::acceptsContent(schemaVersion, contentVersion, content))
        {
            return {SaveLoadStatus::Failed, std::nullopt, "unsupported save envelope"};
        }
        const Json &payload = envelope.at("payload");
        if ((schemaVersion == 76 && !supportsHospitalHybridOutdoorContent(contentVersion)) ||
            (schemaVersion == 76) != payload.contains("specialist_squad"))
            throw std::invalid_argument{"invalid specialist squad envelope"};
        if (!payload.is_object() ||
            raidline::save::checksum(payload.dump()) !=
                envelope.at("payload_checksum").get<std::string>())
        {
            return {SaveLoadStatus::Failed, std::nullopt, "save checksum mismatch"};
        }

        const EnvelopeFeatures features{schemaVersion, contentVersion};
        if (schemaVersion >= 75 && !features.scavenger)
            return {SaveLoadStatus::Failed, std::nullopt, "unsupported armed scavenger content"};
        if (schemaVersion == 74 && !features.fireSupport)
            return {SaveLoadStatus::Failed, std::nullopt, "unsupported fire-support content"};
        if (schemaVersion == 73 && !features.rendezvous)
            return {SaveLoadStatus::Failed, std::nullopt, "unsupported night rendezvous and training content"};
        if (schemaVersion == 72 && !features.fracture)
            return {SaveLoadStatus::Failed, std::nullopt, "unsupported fracture content"};
        if (schemaVersion == 71 && !features.pursuit)
            return {SaveLoadStatus::Failed, std::nullopt, "unsupported lost weapon pursuit content"};
        if (schemaVersion == 70 && !features.blockade)
            return {SaveLoadStatus::Failed, std::nullopt, "unsupported road blockade content"};
        if (schemaVersion == 69 && !features.fieldTrade)
            return {SaveLoadStatus::Failed, std::nullopt, "unsupported field intelligence trade content"};
        if (schemaVersion == 68 && !features.reserve)
            return {SaveLoadStatus::Failed, std::nullopt, "unsupported hospital medical reserve content"};
        if (schemaVersion == 67 && !features.power)
            return {SaveLoadStatus::Failed, std::nullopt, "unsupported emergency power content"};
        ProfileState profile;
        const ProfileReader reader{envelope, payload, content, contentVersion, schemaVersion, features};
        reader.readHeader(profile);
        reader.readBaseServices(profile);
        reader.readHomeRegion(profile);
        reader.readPendingRaid(profile);
        reader.readRaidResult(profile);
        if (schemaVersion == 76) readRaidSquadSave(payload.at("specialist_squad"), profile);
        raidline::save60::parsePlayerState(payload, profile, schemaVersion, features.illumination);
        if (profile.homeFounding.layoutVersion==kFixedHomeTownLayout) {
            const auto &town=payload.at("home_founding").at("town");
            if (town.contains("supply_version") || town.contains("supply"))
                readTownSupply(town,profile.homeFounding.town.supply);
            else
                migrateTownSupply(profile);
            if (town.value("supply_version",0)<2) migrateTownInteriors(profile);
            if (town.value("supply_version",0)<4) migratePoliceStation(profile);
            auto &state=profile.homeFounding.town;
            if (const auto *room=findHomeTownRoom(state.roomId); room && furnishedTownRoom(state.roomId)) {
                const auto restore=[&](Vec2 c){
                    if(room->id=="food")c=restoreTownIslandStop(c,state.supply.doorOpen);
                    return restoreTownCounterStop(*room,c);
                };
                if (state.hasPlayerPosition)
                    state.playerPosition=restore(state.playerPosition);
                if (auto &body=profile.basePlayerEffects; body &&
                    body->scope.activity==WeaponActionActivity::BaseDaily &&
                    body->scope.baseSiteDefinitionId==kFoundingRegion) {
                    constexpr Vec2 half{kHomePlayerSize.x*.5F,kHomePlayerSize.y*.5F};
                    const Vec2 at{body->playerPosition.x+half.x,body->playerPosition.y+half.y};
                    const auto safe=restore(at);
                    if (safe.x!=at.x || safe.y!=at.y)
                        body->playerPosition={safe.x-half.x,safe.y-half.y};
                }
            }
        }
        if (!features.fracture && profile.basePlayerEffects && profile.basePlayerEffects->medical &&
            profile.basePlayerEffects->medical->effect == MedicalUseEffect::StabilizeFracture)
            throw std::invalid_argument("Base splint recovery requires schema 72 and content 90");
        if (!features.power && raidline::save::requiresEmergencyPowerContract(profile))
            return {SaveLoadStatus::Failed, std::nullopt, "base emergency power requires schema 67 and compatible content"};
        if (!features.reserve && raidline::save::requiresMedicalReserveContract(profile))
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
            raidline::save::containsRaidTacticalSupplies(profile))
            return {SaveLoadStatus::Failed, std::nullopt, "tactical supplies require current hospital outdoor content"};
        if (raidline::save::usesRationPolicy(profile) && (schemaVersion < 75 || !supportsBaseRationPolicyContent(contentVersion)))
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
} // namespace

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
