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
#include "home_town_supply.h"
#include "player_effects_serialization.h"
#include "raid_corpse_search.h"
#include "raid_lifecycle.h"
#include "raid_squad_save.h"
#include "regional_operations_domain.h"

#include <algorithm>
#include <limits>
#include <set>
#include <stdexcept>
#include <utility>
#include <nlohmann/json.hpp>

namespace
{
using Json = nlohmann::json;
using raidline::save::EnvelopeFeatures;

Json emergencyPowerValue(const BaseEmergencyPowerState &power)
{
    return {{"target", power.target == BaseEmergencyPowerTarget::Workshop ? "workshop" : "resident_medical"},
            {"remaining_minutes", power.remainingMinutes},
            {"active_job_id", power.activeJobId ? Json(*power.activeJobId) : Json(nullptr)},
            {"advanced_through_world_minute", power.advancedThroughWorldMinute}};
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

std::string_view reloadRoleName(RaidReloadMagazineRole role)
{
    switch (role)
    {
    case RaidReloadMagazineRole::NewMagazine: return "new_magazine";
    case RaidReloadMagazineRole::OldMagazine: return "old_magazine";
    }
    throw std::invalid_argument{"invalid reload magazine role"};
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

Json optionalProfessionValue(
    const std::optional<BaseResidentProfession> &profession)
{
    return profession.has_value()
        ? Json(baseResidentProfessionValue(*profession))
        : Json(nullptr);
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

Json baseCommunityEventValue(const BaseCommunityEventState &state)
{
    return {
        {"definition_id", state.definitionId.value()},
        {"cycle_index", state.cycleIndex}};
}

Json wishInstanceValue(const BaseWishInstanceId &id)
{
    return {{"cycle_index", id.cycleIndex}, {"definition_id", id.definitionId.value()}};
}

Json wishSnapshotValue(const BaseWishExpeditionSnapshot &focus)
{
    return {{"wish", wishInstanceValue(focus.wish)},
        {"category", static_cast<unsigned>(focus.category)},
        {"required", focus.requiredContribution}, {"version", focus.assessmentVersion}};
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

Json vectorValue(Vec2 value)
{
    return {{"x", value.x}, {"y", value.y}};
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

Json fireSupportLoanValue(const RaidFireSupportLoan &loan)
{
    return {{"asset_id", loan.assetId},
        {"return_origin", {{"x", loan.returnOrigin.x}, {"y", loan.returnOrigin.y}}},
        {"original_orientation", orientationName(loan.originalOrientation)}};
}

void writeBaseServices(Json &payload, const ProfileState &profile, std::uint32_t schemaVersion,
                        const EnvelopeFeatures &features)
{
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
        if (features.armor)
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
}

void writeHomeRegion(Json &payload, const ProfileState &profile, std::uint32_t schemaVersion)
{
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
            auto &town=payload["home_founding"]["town"];
            const auto &s=t.supply;
            const auto &needs=t.survival;
            town["emergency_meal_issued"]=t.emergencyMealIssued;
            town["survival_version"]=2;
            town["survival"]={{"satiety",needs.satiety},{"water",needs.water},
                              {"stamina",needs.stamina},{"delay",needs.recoveryDelay},
                              {"winded",needs.winded},{"stamina_limit",needs.staminaLimit},
                              {"health_limit",needs.effectiveHealthLimit},
                              {"deprivation_seconds",needs.deprivationSeconds}};
            town["supply_version"]=4;
            auto &supply=town["supply"];
            supply={{"radio_contact",s.radioContact},{"door_open",s.doorOpen},{"door_broken",s.doorBroken},
                    {"door_damage",s.doorDamage},{"attempts",s.attempts}};
            auto &slots=supply["containers"];
            for (std::size_t i=0; i<kTownSupplyKeys.size(); ++i) {
                if (kTownSupplyKeys[i].empty()) continue;
                slots[std::string{kTownSupplyKeys[i]}]={{"opened",s.opened[i]},
                    {"known",s.known[i]},{"remaining",s.remaining[i]}};
                auto &grid=slots[std::string{kTownSupplyKeys[i]}]["deposits"];
                grid=Json::array();
                for(const auto &p:s.deposits[i])
                    grid.push_back({{"id",p.item},{"x",p.x},{"y",p.y},{"count",p.quantity}});
            }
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
}

void writeRaidLayout(Json &payload, const PendingRaidSnapshot &raid, std::uint32_t schemaVersion)
{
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
}

void writeRaidTravel(Json &payload, const PendingRaidSnapshot &raid, std::uint32_t schemaVersion)
{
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
}

void writeRaidObjectives(Json &payload, const PendingRaidSnapshot &raid, std::uint32_t schemaVersion)
{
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

void writePendingRaid(Json &payload, const ProfileState &profile, std::uint32_t schemaVersion,
                        const EnvelopeFeatures &features)
{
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
            if (!features.fuel && entry.definitionId == kRaidFuelCanId)
                throw std::invalid_argument("frozen fuel Loot requires schema 63 and compatible content");
            if (!features.armor && entry.definitionId == kArmorRepairBlueprintId)
                throw std::invalid_argument("frozen armor repair blueprint requires schema 64 and compatible content");
            if (!features.illumination && entry.definitionId == kThrownIlluminationItemId)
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
        if (raid.pickBox)
            payload["pending_raid"]["office_lockbox"] = {
                {"container_asset_id", raid.pickBox->containerAssetId},
                {"unlocked", raid.pickBox->unlocked}, {"attempts", raid.pickBox->attempts}};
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
                            features.freight, features.fuel, features.armor, features.illumination, false)}} : Json(nullptr);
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
        writeRaidLayout(payload, raid, schemaVersion);
        writeRaidTravel(payload, raid, schemaVersion);
        writeRaidObjectives(payload, raid, schemaVersion);
    }
    else
    {
        payload["pending_raid"] = nullptr;
    }
}

void writeRaidResult(Json &payload, const ProfileState &profile, std::uint32_t schemaVersion,
                        const EnvelopeFeatures &features)
{
    if (profile.lastRaidResult.has_value())
    {
        Json returned = Json::array();
        for (const ItemDefinitionId &id :
             profile.lastRaidResult->returnedItemDefinitionIds)
        {
            if (!features.fuel && id == kRaidFuelCanId)
                throw std::invalid_argument("returned fuel requires schema 63 and compatible content");
            if (!features.armor && id == kArmorRepairBlueprintId)
                throw std::invalid_argument("returned armor repair blueprint requires schema 64 and compatible content");
            if (!features.illumination && id == kThrownIlluminationItemId)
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
}

Json profilePayload(const ProfileState &profile, std::uint32_t schemaVersion,
                    const EnvelopeFeatures &features)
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
    Json assets = assetRegistryValue(profile.assets, schemaVersion, features.freight,
        features.fuel, features.armor, features.illumination, features.backpack);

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
    if (!profile.knownGunComponents.empty() || !profile.gunPresets.empty()) {
        Json known = Json::array(), presets = Json::array();
        for (const auto &id : profile.knownGunComponents) known.push_back(id.value());
        for (const auto &[key, preset] : profile.gunPresets) {
            Json parts = Json::array();
            for (const auto &part : preset.parts) parts.push_back(part.value());
            presets.push_back({{"weapon",preset.weapon.value()}, {"name",key.second},
                               {"fire_mode",fireModeName(preset.mode)}, {"parts",std::move(parts)}});
        }
        payload["gun_presets_v1"] = {{"known",std::move(known)}, {"presets",std::move(presets)}};
    }
    if (!profile.supplyTargets.empty()) {
        auto &targets = payload["supply_targets"];
        for (const auto &[id, count] : profile.supplyTargets) targets[id.value()] = count;
    }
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
    writeBaseServices(payload, profile, schemaVersion, features);
    writeHomeRegion(payload, profile, schemaVersion);
    writePendingRaid(payload, profile, schemaVersion, features);
    writeRaidResult(payload, profile, schemaVersion, features);
    raidline::save60::writePlayerState(payload, profile, schemaVersion, features.illumination);
    return payload;
}
} // namespace

std::string serializeProfileEnvelope(const ProfileState &profile, std::string_view contentVersion)
{
    return serializeProfileEnvelope(profile, contentVersion, raidline::save::writeSchema(profile, contentVersion));
}

std::string serializeProfileEnvelope(
    const ProfileState &profile,
    std::string_view contentVersion,
    std::uint32_t schemaVersion)
{
    const raidline::save::EnvelopeFeatures features{schemaVersion, contentVersion};
    if (profile.pendingRaid && profile.pendingRaid->rulesVersion == kRaidRunnerRulesVersion &&
        !runnerCompatibleContent(contentVersion))
        throw std::invalid_argument{"runner Raid requires compatible content 73 or later"};
    if (profile.pendingRaid && profile.pendingRaid->hospitalNightVisionLoot &&
        !hospitalNightCompatibleContent(contentVersion))
        throw std::invalid_argument{"hospital night vision Loot requires compatible content 77 or later"};
    if (profile.baseManufacturing.activeOrder && profile.baseManufacturing.activeOrder->expediteMinutesSaved &&
        (schemaVersion < 75 || !supportsWorkshopExpediteContent(contentVersion)))
        throw std::invalid_argument{"expedited workshop order requires schema 75 and compatible content"};
    if (profile.pendingRaid && (profile.pendingRaid->freightKeyLootSlotId || profile.pendingRaid->sealedFreightCrate) &&
        !features.freight)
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
    if (profile.pendingRaid && profile.pendingRaid->fuelExtractionLootAssetId && !features.fuel)
        throw std::invalid_argument{"fuel extraction requires schema 63 and compatible content"};
    if (profile.lastRaidResult && profile.lastRaidResult->fuelExtractionPaid &&
        (!features.fuel || profile.lastRaidResult->outcome != RaidResultOutcome::Extracted))
        throw std::invalid_argument{"fuel payment requires an extracted result in schema 63 and compatible content"};
    if (profile.pendingRaid && profile.pendingRaid->backpackRecoveryEnabled && !features.backpack)
        throw std::invalid_argument{"Raid backpack recovery requires schema 66 and compatible backpack recovery content"};
    if ((schemaVersion < 66 || !supportsFreightBreachContent(contentVersion)) &&
        ((profile.pendingRaid && profile.pendingRaid->freightBreachEnabled) ||
         (profile.baseManufacturing.activeOrder &&
          profile.baseManufacturing.activeOrder->recipeDefinitionId == kFreightBreachRecipeId)))
        throw std::invalid_argument{"freight breach requires schema 66 and compatible content"};
    if ((schemaVersion >= 75 && !features.scavenger) ||
        (!features.scavenger && profile.pendingRaid && !profile.pendingRaid->armedScavengers.empty()))
        throw std::invalid_argument("armed scavengers require schema 75 and compatible content");
    if (profile.pendingRaid && isHospitalHybridLayoutVersion(profile.pendingRaid->spatialLayout.layoutVersion) &&
        (schemaVersion < 75 || !supportsHospitalHybridOutdoorContent(contentVersion)))
        throw std::invalid_argument("hybrid hospital geometry requires schema 75 and compatible content");
    if ((schemaVersion == 74 && !features.fireSupport) ||
        (!features.fireSupport && (profile.fireSupportReplacement ||
            (profile.pendingRaid && (profile.pendingRaid->fireSupport || profile.pendingRaid->fireSupportReplacementSource)) ||
            (profile.lastRaidResult && profile.lastRaidResult->fireSupport))))
        throw std::invalid_argument("fire support requires schema 74 and content 92");
    if ((schemaVersion == 73 && !features.rendezvous) ||
        (!features.rendezvous && (profile.nightRendezvousUnlocked ||
            profile.activeEngineeringTraining ||
            profile.committedRescues.contains(kRaidNightRendezvousRescueId) ||
            (profile.pendingRaid && profile.pendingRaid->nightRendezvous))))
        throw std::invalid_argument("night rendezvous and training require schema 73 and content 91");
    if ((schemaVersion == 72 && !features.fracture) ||
        (!features.fracture && (profile.medicalStatus.legFractured ||
            (profile.pendingRaid && profile.pendingRaid->startingMedicalStatus.legFractured) ||
            (profile.basePlayerEffects && profile.basePlayerEffects->medical &&
                profile.basePlayerEffects->medical->effect == MedicalUseEffect::StabilizeFracture) ||
            (profile.baseManufacturing.activeOrder &&
                profile.baseManufacturing.activeOrder->recipeDefinitionId == kRaidFieldSplintRecipeId))))
        throw std::invalid_argument("fracture state requires schema 72 and content 90");
    if ((schemaVersion == 71 && !features.pursuit) ||
        (profile.pendingRaid && profile.pendingRaid->selfRecovery &&
            profile.pendingRaid->selfRecovery->pursuit && !features.pursuit))
        throw std::invalid_argument{"lost weapon pursuit requires schema 71 and content 89"};
    if ((schemaVersion == 70 && !features.blockade) ||
        (profile.pendingRaid && profile.pendingRaid->highRiskCrisis &&
         profile.pendingRaid->highRiskCrisis->roadBlockade && !features.blockade))
        throw std::invalid_argument{"road blockade requires compatible schema 70 or 71"};
    if ((schemaVersion == 69 && !features.fieldTrade) ||
        (profile.pendingRaid && profile.pendingRaid->fieldIntelligenceTrade && !features.fieldTrade))
        throw std::invalid_argument{"field intelligence trade requires compatible schema 69 or later"};
    if ((schemaVersion == 67 && !features.power) ||
        (raidline::save::requiresEmergencyPowerContract(profile) && !features.power))
        throw std::invalid_argument{"base emergency power requires schema 67 and compatible content"};
    if ((schemaVersion == 68 && !features.reserve) ||
        (raidline::save::requiresMedicalReserveContract(profile) && !features.reserve))
        throw std::invalid_argument{"hospital medical reserve requires schema 68 and compatible content"};
    if (!features.illumination && profile.baseManufacturing.activeOrder &&
        profile.baseManufacturing.activeOrder->recipeDefinitionId == kThrownIlluminationRecipeId)
        throw std::invalid_argument{"field flare manufacturing requires schema 65 and content 81"};
    if (!features.armor &&
        (profile.baseManufacturing.armorRepairRecipeUnlocked ||
         (profile.baseManufacturing.activeOrder &&
          (profile.baseManufacturing.activeOrder->recipeDefinitionId == kArmorRepairResearchId ||
           profile.baseManufacturing.activeOrder->recipeDefinitionId == kArmorRepairRecipeId))))
        throw std::invalid_argument{"armor repair research requires schema 64 and compatible content"};
    if (!raidline::save::supportedSchema(schemaVersion))
    {
        throw std::invalid_argument{"unsupported save schema version"};
    }
    if ((schemaVersion < 75 || !supportsHospitalHybridOutdoorContent(contentVersion)) &&
        raidline::save::containsRaidTacticalSupplies(profile))
        throw std::invalid_argument{"tactical supplies require current hospital outdoor content"};
    if ((raidline::save::usesRationPolicy(profile) && (schemaVersion < 75 || !supportsBaseRationPolicyContent(contentVersion))) ||
        (profile.rationPolicy != BaseRationPolicy::Standard && profile.rationPolicy != BaseRationPolicy::Conserve))
        throw std::invalid_argument{"base ration policy requires current hospital outdoor content"};
    if ((schemaVersion == 76 && !supportsHospitalHybridOutdoorContent(contentVersion)) ||
        (schemaVersion < 76 && hasRaidSquadSaveData(profile)))
        throw std::invalid_argument{"specialist squad requires schema 76 and current content"};
    const auto legacy = schemaVersion < 56 ? std::optional<ProfileState>{legacyChestRigSnapshot(profile)} : std::nullopt;
    Json payload = profilePayload(legacy ? *legacy : profile, schemaVersion, features);
    if (profile.pendingRaid && contentVersion == kGunsmithFirstBatchContentVersion && schemaVersion >= 75)
        payload["pending_raid"]["first_batch_item_sources"] = profile.pendingRaid->firstBatchItemSources;
    if (schemaVersion == 76) payload["specialist_squad"] = writeRaidSquadSave(profile);
    const std::string payloadText = payload.dump();
    Json envelope{
        {"schema_version", schemaVersion},
        {"profile_id", profile.profileId},
        {"revision", profile.revision},
        {"content_version", contentVersion},
        {"payload_checksum", raidline::save::checksum(payloadText)},
        {"payload", std::move(payload)}};
    return envelope.dump(2);
}
