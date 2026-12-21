#include "profile_validation.h"
#include "gun_ammo.h"
#include "base_construction_domain.h"
#include "base_engineering_training_domain.h"
#include "base_morale_domain.h"
#include "base_resident_medical_domain.h"
#include "base_workforce_domain.h"
#include "home_town_progress.h"
#include "home_town_rooms.h"
#include "inventory_domain.h"
#include "raid_corpse_search.h"
#include "raid_squad_domain.h"
#include "recovery_task_domain.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

namespace profile_validation
{
namespace
{
ProfileValidationResult validateOwnership(
    const ProfileState &profile, const ContentRegistry &content,
    std::set<AssetInstanceId> &groundAssetIds, std::set<AssetInstanceId> &serviceAssetIds)
{
    AssetInstanceId maximumId{};
    std::set<EquipmentSlotKind> occupiedSlots;
    std::set<AssetInstanceId> installedWeaponIds;

    std::set<std::pair<std::string, EquipmentSlotKind>> lostSourceSlots;
    std::set<std::string> lostRecordsWithRoots;
    std::set<EquipmentSlotKind> recoverySourceSlots;
    for (const auto &[id, asset] : profile.assets.records())
    {
        if (id == 0 || id != asset.instanceId)
        {
            return {false, "asset ID is invalid"};
        }
        maximumId = std::max(maximumId, id);

        const ItemDefinition *definition{};
        try
        {
            definition = &content.item(asset.definitionId);
        }
        catch (...)
        {
            return {false, "asset definition is unknown"};
        }
        if (bool(asset.fireMode) != bool(definition->weaponUse) ||
            (asset.fireMode && std::find(definition->weaponUse->supportedFireModes.begin(),
                definition->weaponUse->supportedFireModes.end(), *asset.fireMode) ==
                definition->weaponUse->supportedFireModes.end()))
            return {false, "weapon fire mode is missing or unsupported"};
        if (asset.quantity == 0 || asset.quantity > definition->maxStackSize ||
            !canUseItemOrientation(*definition, asset.orientation) ||
            asset.remainingCharges > definition->maximumCharges ||
            (definition->maximumCharges == 0 && asset.remainingCharges != 0))
        {
            return {false, "asset value is outside definition limits"};
        }
        if (definition->armorProtection.has_value())
        {
            if (asset.currentMaximumDurability == 0 ||
                asset.currentMaximumDurability >
                    definition->armorProtection->maximumDurability ||
                asset.currentDurability > asset.currentMaximumDurability)
            {
                return {false, "armor durability is outside definition limits"};
            }
        }
        else if (definition->meleeUse)
        {
            if (asset.currentMaximumDurability != definition->meleeUse->maximumDurabilityCenti ||
                asset.currentDurability > asset.currentMaximumDurability || asset.weaponMalfunction != WeaponMalfunctionType::None ||
                asset.chamberedRound || !asset.magazineRounds.empty())
                return {false, "melee durability or ammunition state is invalid"};
        }
        else if (definition->weaponCondition.has_value())
        {
            if (asset.currentMaximumDurability == 0 ||
                asset.currentMaximumDurability >
                    definition->weaponCondition->maximumDurabilityCenti ||
                asset.currentDurability > asset.currentMaximumDurability)
            {
                return {false, "weapon durability is outside definition limits"};
            }
        }
        else if (asset.currentMaximumDurability != 0 ||
                 asset.currentDurability != 0 ||
                 asset.weaponMalfunction != WeaponMalfunctionType::None)
        {
            return {false, "non-durable asset contains weapon state"};
        }
        if (asset.weaponMalfunction != WeaponMalfunctionType::None)
        {
            if (!definition->weaponCondition.has_value() ||
                asset.weaponMalfunction != WeaponMalfunctionType::Stovepipe)
            {
                return {false, "weapon malfunction is outside definition limits"};
            }
        }

        if (definition->category == ItemCategory::Magazine)
        {
            if (definition->magazineCapacity == 0 ||
                asset.magazineRounds.size() > definition->magazineCapacity ||
                !definition->magazineUse.has_value())
            {
                return {false, "magazine state is invalid"};
            }
            for (const MagazineRoundRecord &round : asset.magazineRounds)
            {
                if (!content.ammunitionFitsMagazine(
                        round.definitionId, definition->definitionId) ||
                    (round.reliefBatchId.has_value() &&
                     round.reliefBatchId->empty()))
                {
                    return {false, "magazine contains incompatible ammunition"};
                }
            }
        }
        else if (fixedFeedCapacity(*definition))
        {
            if (!validFixedFeed(asset, *definition, content))
                return {false, "fixed feed contains incompatible or excessive ammunition"};
        }
        else if (!asset.magazineRounds.empty())
        {
            return {false, "non-magazine asset contains rounds"};
        }

        if (asset.chamberedRound.has_value())
        {
            if (definition->category != ItemCategory::Weapon ||
                !content.ammunitionFitsWeapon(
                    asset.chamberedRound->definitionId,
                    definition->definitionId) ||
                (asset.chamberedRound->reliefBatchId.has_value() &&
                 asset.chamberedRound->reliefBatchId->empty()))
            {
                return {false, "weapon chamber state is invalid"};
            }
        }

        if (std::holds_alternative<InstalledWeaponComponentLocation>(asset.location) ||
            std::holds_alternative<InstalledHelmetDeviceLocation>(asset.location) ||
            std::holds_alternative<InstalledDeviceBatteryLocation>(asset.location))
            continue;

        if (const auto *equipped =
                std::get_if<EquippedAssetLocation>(&asset.location))
        {
            if (!itemCanEquipInSlot(*definition, equipped->slot) ||
                !occupiedSlots.insert(equipped->slot).second)
            {
                return {false, "equipment slot ownership is invalid"};
            }
            continue;
        }

        if (const auto *installed =
                std::get_if<InstalledMagazineLocation>(&asset.location))
        {
            const AssetRecord *weapon =
                profile.assets.find(installed->weaponAssetId);
            if (definition->category != ItemCategory::Magazine ||
                weapon == nullptr ||
                !installedWeaponIds.insert(installed->weaponAssetId).second)
            {
                return {false, "installed magazine ownership is invalid"};
            }
            const ItemDefinition *weaponDefinition{};
            try
            {
                weaponDefinition = &content.item(weapon->definitionId);
            }
            catch (...)
            {
                return {false, "installed magazine weapon is unknown"};
            }
            if (!content.magazineFitsWeapon(
                    definition->definitionId,
                    weaponDefinition->definitionId) ||
                !compatibleWithChamber(*weapon, definition->definitionId, content))
            {
                return {false, "installed magazine is incompatible"};
            }
            continue;
        }

        if (std::holds_alternative<RaidReloadHeldMagazineLocation>(asset.location) ||
            std::holds_alternative<RaidDroppedMagazineLocation>(asset.location) ||
            std::holds_alternative<RetainedRaidMagazineLocation>(asset.location) ||
            std::holds_alternative<BaseReloadHeldMagazineLocation>(asset.location) ||
            std::holds_alternative<TrainingHeldMagazineLocation>(asset.location) ||
            std::holds_alternative<TrainingDroppedMagazineLocation>(asset.location)) continue;
        if (const auto *backpack = std::get_if<RaidDroppedBackpackLocation>(&asset.location))
        {
            if (!profile.pendingRaid || !profile.pendingRaid->backpackRecoveryEnabled ||
                backpack->raidId != profile.pendingRaid->raidId || asset.quantity != 1U ||
                !itemCanEquipInSlot(*definition, EquipmentSlotKind::Backpack))
                return {false, "dropped Raid backpack ownership is invalid"};
            continue;
        }
        if (std::holds_alternative<RaidDroppedBatteryLocation>(asset.location)) continue; // Validated by device ownership contract.
        if (std::holds_alternative<RaidCorpseContainerAssetLocation>(asset.location)) continue; // Validated by the independent corpse contract below.
        if (const auto *scene = std::get_if<RaidSceneContainerAssetLocation>(&asset.location))
        {
            if (!profile.pendingRaid || !profile.pendingRaid->startingAssets || scene->raidId != profile.pendingRaid->raidId ||
                asset.definitionId != ItemDefinitionId{"item.container.base_storage_crate"} || asset.quantity != 1U)
                return {false, "Raid scene container ownership is invalid"};
            const auto &recovery = profile.pendingRaid->selfRecovery;
            if (recovery && recovery->pursuit && recovery->pursuit->corpseAssetId == id)
                continue; // The pursuit container is validated with its source record.
            const auto &map = content.map(profile.pendingRaid->mapDefinitionId);
            const auto interior = std::find_if(map.interiors.begin(), map.interiors.end(),
                [&](const auto &value) { return value.id == scene->spaceId; });
            if (interior == map.interiors.end() || interior->lootSlots.empty() ||
                (scene->spaceId != RaidSpaceDefinitionId{"raid_space.frontier_exchange.office"} &&
                 scene->spaceId != kFreightCrateSpaceId))
                return {false, "Raid scene container frozen placement is invalid"};
            const auto &sealed = profile.pendingRaid->sealedFreightCrate;
            const bool isSealed = sealed && sealed->containerAssetId == id;
            if (isSealed && (map.id != kFreightCrateMapId || scene->spaceId != kFreightCrateSpaceId ||
                interior->lootSlots.size() < 4U || interior->lootSlots[3].id != kFreightCrateSlotId))
                return {false, "sealed freight crate placement is invalid"};
            const auto &pickBox = profile.pendingRaid->pickBox;
            const bool isPickBox = pickBox && pickBox->containerAssetId == id;
            if (isPickBox && (isSealed || scene->spaceId != kRaidPickBoxOffice || map.id != kFreightCrateMapId ||
                !sealed || (pickBox->unlocked && !pickBox->attempts)))
                return {false, "office lockbox placement is invalid"};
            const Vec2 origin = isPickBox ? kRaidPickBoxPosition : interior->lootSlots[isSealed ? 3U : 0U].position;
            if (scene->position.x != origin.x || scene->position.y != origin.y)
                return {false, "Raid scene container frozen placement is invalid"};
            continue;
        }
        if (const auto *ground =
                std::get_if<RaidGroundAssetLocation>(&asset.location))
        {
            if (!profile.pendingRaid.has_value() || ground->raidId.empty() ||
                ground->raidId != profile.pendingRaid->raidId)
            {
                return {false, "Raid ground ownership is invalid"};
            }
            groundAssetIds.insert(id);
            continue;
        }

        if (const auto *ground =
                std::get_if<BaseGroundAssetLocation>(&asset.location))
        {
            if (ground->baseSiteDefinitionId.value().empty() ||
                (!ground->townRoomId.empty() &&
                 (profile.homeFounding.layoutVersion!=kFixedHomeTownLayout || ground->baseSiteDefinitionId!=kFoundingRegion ||
                  !homeTownRoomKnown(ground->townRoomId))) ||
                !std::isfinite(ground->position.x) ||
                !std::isfinite(ground->position.y) ||
                ground->position.x < 0.0F || ground->position.y < 0.0F)
            {
                return {false, "Base ground ownership is invalid"};
            }
            try
            {
                static_cast<void>(content.regionalBaseSite(
                    ground->baseSiteDefinitionId));
            }
            catch (...)
            {
                return {false, "Base ground site is unknown"};
            }
            const auto site = profile.regionalOperations.baseSites.find(
                ground->baseSiteDefinitionId);
            if (site == profile.regionalOperations.baseSites.end() ||
                !site->second.unlocked)
            {
                return {false, "Base ground site is not unlocked"};
            }
            continue;
        }

        if (const auto *service =
                std::get_if<BaseServiceAssetLocation>(&asset.location))
        {
            if (service->jobId == 0)
            {
                return {false, "Base service ownership is invalid"};
            }
            serviceAssetIds.insert(id);
            continue;
        }

        if (const auto *lost =
                std::get_if<LostRaidAssetLocation>(&asset.location))
        {
            const auto record = profile.lostRaidRecords.find(lost->recordId);
            if (record == profile.lostRaidRecords.end() ||
                !(record->second.kind != LostRaidRecordKind::Player
                    ? isRaidSquadLossRoot(content, record->second.kind, asset, lost->sourceSlot)
                    : itemCanEquipInSlot(*definition, lost->sourceSlot)) ||
                !lostSourceSlots.emplace(
                    lost->recordId, lost->sourceSlot).second)
            {
                return {false, "lost Raid asset ownership is invalid"};
            }
            lostRecordsWithRoots.insert(lost->recordId);
            continue;
        }

        if (const auto *task =
                std::get_if<RecoveryTaskAssetLocation>(&asset.location))
        {
            if (!profile.recoveryTask.has_value() ||
                task->taskId != profile.recoveryTask->taskId ||
                !(profile.recoveryTask->sourceRecord.kind != LostRaidRecordKind::Player
                    ? isRaidSquadLossRoot(content, profile.recoveryTask->sourceRecord.kind, asset, task->sourceSlot)
                    : itemCanEquipInSlot(*definition, task->sourceSlot)) ||
                !recoverySourceSlots.insert(task->sourceSlot).second)
            {
                return {false, "recovery task asset ownership is invalid"};
            }
            continue;
        }

        const auto &stored = std::get<StoredAssetLocation>(asset.location);
        if (isMedicalReserveAsset(asset) &&
            (!profile.homeFounding.established || asset.quantity != 1U ||
             (definition->medicalUse && asset.remainingCharges == 0U)))
            return {false, "medical reserve asset is invalid"};
        if (!placementFits(
                profile,
                content,
                stored.container,
                stored.origin,
                *definition,
                asset.orientation,
                id))
        {
            return {false, "asset placement is invalid"};
        }

        if (stored.container.kind == ProfileContainerKind::AssetCompartment)
        {
            if (stored.container.ownerAssetId == id)
            {
                return {false, "container owns itself"};
            }
            if (!definition->containerCompartments.empty())
            {
                for (const auto &[childId, child] : profile.assets.records())
                {
                    static_cast<void>(childId);
                    const auto *childStored =
                        std::get_if<StoredAssetLocation>(&child.location);
                    if (childStored != nullptr &&
                        childStored->container.kind ==
                            ProfileContainerKind::AssetCompartment &&
                        childStored->container.ownerAssetId == id)
                    {
                        return {false, "non-empty container is nested"};
                    }
                }
            }
        }
    }

    if (profile.assets.nextAssetId() <= maximumId)
    {
        return {false, "asset high-water mark moved backward"};
    }
    if (lostRecordsWithRoots.size() != profile.lostRaidRecords.size())
    {
        return {false, "lost Raid record has no owned asset root"};
    }
    if (profile.recoveryTask.has_value())
    {
        if (recoverySourceSlots.empty())
        {
            return {false, "recovery task has no owned asset root"};
        }
        std::set<AssetInstanceId> taskAssetIds;
        for (const auto &[assetId, asset] : profile.assets.records())
        {
            static_cast<void>(asset);
            const std::optional<RecoveryTaskId> owner =
                recoveryTaskForAsset(profile, assetId);
            if (owner.has_value() &&
                *owner == profile.recoveryTask->taskId)
            {
                taskAssetIds.insert(assetId);
            }
        }
        if (!std::includes(
                taskAssetIds.begin(), taskAssetIds.end(),
                profile.recoveryTask->recoveredAssetIds.begin(),
                profile.recoveryTask->recoveredAssetIds.end()))
        {
            return {false, "recovery result references an unowned asset"};
        }
    }
    else if (!recoverySourceSlots.empty())
    {
        return {false, "recovery task assets have no owner"};
    }
    return {true, {}};
}

ProfileValidationResult validateMaintenance(
    const ProfileState &profile, const ContentRegistry &content,
    const std::set<AssetInstanceId> &serviceAssetIds, std::set<AssetInstanceId> &claimedServiceAssetIds)
{
    if (profile.gunsmithMaintenanceJob.has_value())
    {
        const GunsmithMaintenanceJob &job =
            *profile.gunsmithMaintenanceJob;
        const AssetRecord *weapon = profile.assets.find(job.weaponAssetId);
        const auto *service = weapon != nullptr
            ? std::get_if<BaseServiceAssetLocation>(&weapon->location)
            : nullptr;
        const ItemDefinition *definition{};
        try
        {
            if (weapon != nullptr)
            {
                definition = &content.item(weapon->definitionId);
            }
        }
        catch (...)
        {
        }
        if (job.jobId == 0 || job.weaponAssetId == 0 ||
            job.jobId >= profile.nextBaseServiceJobId ||
            job.completionWorldMinute <= job.startedWorldMinute ||
            job.startedWorldMinute > profile.worldClock.elapsedWorldMinutes ||
            job.paidCurrency == 0 ||
            job.targetFactoryDurabilityCenti == 0 ||
            weapon == nullptr || service == nullptr ||
            service->jobId != job.jobId || definition == nullptr ||
            !definition->weaponCondition.has_value() ||
            job.targetFactoryDurabilityCenti !=
                definition->weaponCondition->maximumDurabilityCenti ||
            job.returnOrigin.x < 0 || job.returnOrigin.y < 0 ||
            !serviceAssetIds.contains(job.weaponAssetId))
        {
            return {false, "gunsmith maintenance job is invalid"};
        }
        claimedServiceAssetIds.insert(job.weaponAssetId);
    }
    return {true, {}};
}

ProfileValidationResult validateManufacturing(
    const ProfileState &profile, const ContentRegistry &content,
    std::set<AssetInstanceId> &claimedServiceAssetIds)
{
    const bool armorReadinessContent =
        supportsArmorReadinessContent(content.contentVersion());
    if (profile.baseManufacturing.armorRepairRecipeUnlocked && !armorReadinessContent)
    {
        return {false, "Armor repair unlock requires compatible content"};
    }
    if (profile.baseManufacturing.activeOrder.has_value())
    {
        const BaseManufacturingOrder &order =
            *profile.baseManufacturing.activeOrder;
        const bool research = order.recipeDefinitionId == kArmorRepairResearchId;
        const bool armorRepair = order.recipeDefinitionId == kArmorRepairRecipeId;
        if ((research || armorRepair) &&
            (!armorReadinessContent ||
             profile.baseManufacturing.armorRepairRecipeUnlocked != armorRepair ||
             order.workerProfession != BaseResidentProfession::Engineering ||
             profile.baseConstruction.workshopLevel < 2U))
        {
            return {false, "Armor repair workshop order is invalid"};
        }
        const BaseManufacturingRecipeDefinition *recipe{};
        if (!research)
        {
            try
            {
                recipe = &content.baseManufacturingRecipe(order.recipeDefinitionId);
            }
            catch (...)
            {
                return {false, "Base manufacturing recipe is unknown"};
            }
        }
        const std::uint32_t baseDuration =
            research ? kArmorRepairResearchDurationMinutes : recipe->durationMinutes;
        const std::uint32_t workerCount = research ? 1U : recipe->workerCount;
        std::map<ItemDefinitionId, std::uint32_t> remainingInputUnits;
        if (research)
        {
            remainingInputUnits.emplace(kArmorRepairBlueprintId, 1U);
        }
        else
        {
            for (const BaseManufacturingInputDefinition &input : recipe->inputs)
            {
                remainingInputUnits.emplace(input.itemDefinitionId, input.quantity);
            }
        }
        if (order.completionWorldMinute <= order.startedWorldMinute)
            return {false, "Base manufacturing duration is invalid"};
        const auto adjustedDuration = order.completionWorldMinute - order.startedWorldMinute;
        if (order.expediteMinutesSaved &&
            (research || !supportsWorkshopExpediteContent(content.contentVersion()) ||
             order.expediteMinutesSaved > adjustedDuration ||
             adjustedDuration > std::numeric_limits<std::uint64_t>::max() - order.expediteMinutesSaved))
            return {false, "Base manufacturing expedite duration is invalid"};
        const auto frozenDuration = adjustedDuration + order.expediteMinutesSaved;
        const std::optional<std::uint64_t> workshopReserveStarted =
            baseFacilityReserveStartedWorldMinute(
                profile,
                BaseFacilityDefinitionId{"base_facility.workshop"});
        bool publishedDuration = false;
        for (BaseMoraleTier tier : {
                 BaseMoraleTier::Low,
                 BaseMoraleTier::Stable,
                 BaseMoraleTier::High})
        {
            const std::uint32_t moraleDuration =
                applyBaseMoraleDurationPercent(
                    baseDuration,
                    tier,
                    content.baseMorale());
            for (std::uint32_t facilityLevel = research || armorRepair ? 2U : 1U;
                 facilityLevel <= 2U; ++facilityLevel)
            {
                const std::uint32_t staffedDuration =
                    applyBaseFacilityTaskDuration(
                        moraleDuration,
                        BaseFacilityStaffingKind::Workshop,
                        order.workerProfession,
                        facilityLevel,
                        content.baseWorkforce());
                publishedDuration = publishedDuration ||
                    frozenDuration == staffedDuration;
                for (const RegionalBaseSiteDefinition &site :
                     content.regionalOperations().baseSites)
                {
                    const std::uint64_t adjusted =
                        (static_cast<std::uint64_t>(staffedDuration) *
                             site.uniqueFeatureManufacturingDurationPercent +
                         99U) /
                        100U;
                    publishedDuration = publishedDuration ||
                        frozenDuration ==
                            std::max<std::uint64_t>(1U, adjusted);
                }
            }
        }
        const bool timingValid =
            order.startedWorldMinute < order.completionWorldMinute &&
            order.startedWorldMinute <=
                profile.worldClock.elapsedWorldMinutes &&
            (!order.emergencyPowerBonusMinutes ||
             (!research && validPowerJobBonus(order.emergencyPowerBonusMinutes, order.startedWorldMinute,
                                            order.completionWorldMinute, workshopReserveStarted.value_or(
                                                profile.worldClock.elapsedWorldMinutes)))) &&
            publishedDuration;
        const auto adjustedCompletion = order.completionWorldMinute >= order.emergencyPowerBonusMinutes
            ? order.completionWorldMinute - order.emergencyPowerBonusMinutes : 0U;
        const bool phaseValid = order.outputReady
            ? !research && order.committedWorkers == 0U &&
                order.inputAssetIds.empty() &&
                adjustedCompletion <=
                    profile.worldClock.elapsedWorldMinutes
            : order.committedWorkers == workerCount &&
                (adjustedCompletion >
                     workshopReserveStarted.value_or(
                         profile.worldClock.elapsedWorldMinutes) ||
                  profile.pendingRaid.has_value());
        if (order.jobId == 0U ||
            order.jobId >= profile.nextBaseServiceJobId ||
            !baseFacilityAcceptsProfession(
                BaseFacilityStaffingKind::Workshop,
                order.workerProfession) ||
            !timingValid || !phaseValid)
        {
            return {false, "Base manufacturing order is invalid"};
        }
        if (research)
        {
            if (order.outputAssetId != 0U)
            {
                return {false, "Armor repair research cannot reserve an output"};
            }
        }
        else
        {
            const AssetRecord *output = profile.assets.find(order.outputAssetId);
            const ItemDefinition &outputDefinition = content.item(
                recipe->outputItemDefinitionId);
            const auto *outputService = output != nullptr
                ? std::get_if<BaseServiceAssetLocation>(&output->location)
                : nullptr;
            if (outputService == nullptr ||
                outputService->jobId != order.jobId ||
                output->definitionId != recipe->outputItemDefinitionId ||
                output->quantity != recipe->outputQuantity ||
                ((outputDefinition.medicalUse.has_value() || armorRepair) &&
                 output->remainingCharges != outputDefinition.maximumCharges) ||
                !claimedServiceAssetIds.insert(order.outputAssetId).second)
            {
                return {false, "Base manufacturing output is invalid"};
            }
        }
        for (AssetInstanceId inputId : order.inputAssetIds)
        {
            const AssetRecord *input = profile.assets.find(inputId);
            const auto *inputService = input != nullptr
                ? std::get_if<BaseServiceAssetLocation>(&input->location)
                : nullptr;
            if (input == nullptr || inputService == nullptr ||
                inputService->jobId != order.jobId ||
                !claimedServiceAssetIds.insert(inputId).second)
            {
                return {false, "Base manufacturing input is invalid"};
            }
            const auto expected = remainingInputUnits.find(input->definitionId);
            if (expected == remainingInputUnits.end() || input->quantity > expected->second)
            {
                return {false, "Base manufacturing input is invalid"};
            }
            expected->second -= input->quantity;
            if (expected->second == 0U)
            {
                remainingInputUnits.erase(expected);
            }
        }
        if (!order.outputReady && !remainingInputUnits.empty())
        {
            return {false, "Base manufacturing inputs are incomplete"};
        }
    }
    return {true, {}};
}
}

ProfileValidationResult validateAssets(
    const ProfileState &profile, const ContentRegistry &content,
    std::set<AssetInstanceId> &groundAssetIds)
{
    // Body recovery is applied after the town anchor and may be a newer frame.
    const auto &town=profile.homeFounding.town;
    if (const auto &body=profile.basePlayerEffects; body && (town.roomId=="food" || town.roomId=="police") &&
        body->scope.activity==WeaponActionActivity::BaseDaily && body->scope.baseSiteDefinitionId==kFoundingRegion) {
        const Vec2 center{body->playerPosition.x+kHomePlayerSize.x*.5F,
                          body->playerPosition.y+kHomePlayerSize.y*.5F};
        if (town.roomId=="police" && !validHomeTownArrival("police",center,kHomePlayerSize,{}))
            return {false,"invalid police station body"};
        if (town.roomId=="food" && !townSupplyPositionValid(center,town.supply.doorOpen))
            return {false,"invalid food store body or stockroom access"};
    }
    std::set<AssetInstanceId> serviceAssetIds;
    std::set<AssetInstanceId> claimedServiceAssetIds;
    if (const auto result = validateOwnership(profile, content, groundAssetIds, serviceAssetIds); !result.valid)
        return result;
    if (const auto result = validateMaintenance(profile, content, serviceAssetIds, claimedServiceAssetIds); !result.valid)
        return result;
    if (const auto result = validateManufacturing(profile, content, claimedServiceAssetIds); !result.valid)
        return result;
    if (profile.activeEngineeringTraining)
    {
        const auto trainingValidation = validateBaseEngineeringTrainingOrder(profile);
        if (!trainingValidation.valid)
            return trainingValidation;
        for (const AssetInstanceId id : profile.activeEngineeringTraining->inputAssetIds)
        {
            if (!claimedServiceAssetIds.insert(id).second)
                return {false, "engineering training material is claimed by another job"};
        }
    }

    const auto corpseValidation = validateRaidCorpseBindings(profile, content);
    if (!corpseValidation.valid) return corpseValidation;

    if (claimedServiceAssetIds != serviceAssetIds)
    {
        return {false, "Base service asset exists without its typed job"};
    }
    return {true, {}};
}
} // namespace profile_validation
