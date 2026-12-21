#include "game_session.h"
#include "game_session_event.h"
#include "gun_ammo.h"

#include "base_world.h"
#include "raid_fire_support_runtime.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <utility>
#include <variant>

bool GameSession::startAlphaReload(
    AssetInstanceId weaponAssetId,
    AssetInstanceId magazineAssetId)
{
    return beginAlphaReload(weaponAssetId, magazineAssetId, RaidReloadSource::ExplicitStored);
}

std::optional<WeaponFireMode> GameSession::weaponFireMode(
    AssetInstanceId weaponAssetId) const noexcept
{
    return queryWeaponFireMode(profile_, publishedContentRegistry(), weaponAssetId);
}

bool GameSession::beginAlphaReload(
    AssetInstanceId weaponAssetId, AssetInstanceId magazineAssetId,
    RaidReloadSource source)
{
    const auto context = playerGameplayContext();
    if(profileUiCommitPending())return false;
    if(inventoryPersistencePending()){requestInventoryPersistenceBarrier();persistenceMessage_="INVENTORY SAVE PENDING";return false;}
    if (!context.available || context.dead || context.controlled || playerThrowFlightActive() ||
        raidActionState_.active().has_value() ||
        activeAlphaWeapon() != std::optional<AssetInstanceId>{weaponAssetId})
    {
        return false;
    }
    RaidReloadBinding binding{profile_.pendingRaid ? profile_.pendingRaid->raidId : std::string{},
        context.spaceId, weaponAssetId, nextRaidTransaction("reload-action"), magazineAssetId,
        installedMagazine(profile_, weaponAssetId)};
    if (!profile_.pendingRaid) binding.activity = context.activity;
    const auto plan = queryRaidReload(profile_, publishedContentRegistry(),
        RaidReloadRequest{binding, RaidReloadKind::Normal, source, context.stashAccessible});
    const float handlingMultiplier =
        hasPain(profile_.medicalStatus) &&
                !painIsSuppressed(profile_.medicalStatus)
            ? 0.9F
            : 1.0F;
    const bool started = plan.canCommit && raidActionState_.start(
        ReloadRaidAction{
            weaponAssetId,
            magazineAssetId,
            0.0F,
            2.0F / handlingMultiplier, plan, handlingMultiplier, 0});
    if (started)
    {
        presentationEvents_.push_back(
            GameSessionPresentationEvent::ReloadStarted);
    }
    return started;
}

bool GameSession::startAlphaChamber(AssetInstanceId weaponAssetId)
{
    const auto context=playerGameplayContext();
    if (!context.available || context.dead || context.controlled || playerThrowFlightActive() || profileUiCommitPending() || inventoryPersistencePending() || raidActionState_.active() ||
        activeAlphaWeapon() != std::optional<AssetInstanceId>{weaponAssetId}) return false;
    const auto plan = queryWeaponAmmo(profile_, publishedContentRegistry(),
        ChamberWeaponCommand{weaponAssetId});
    if (!plan.canCommit) return false;
    const float efficiency = hasPain(profile_.medicalStatus) &&
        !painIsSuppressed(profile_.medicalStatus) ? 0.9F : 1.0F;
    const auto &use = publishedContentRegistry().item(
        profile_.assets.find(weaponAssetId)->definitionId).weaponUse;
    const float seconds = use && use->manualCycle ? use->shotIntervalSeconds : 0.5F;
    return raidActionState_.start(ChamberRaidAction{weaponAssetId, 0, seconds / efficiency});
}

bool GameSession::upgradeAlphaReloadEmergency(AssetInstanceId expectedWeaponId)
{
    auto *active = raidActionState_.activeMutable();
    auto *reload = active ? std::get_if<ReloadRaidAction>(active) : nullptr;
    if (!reload || reload->weaponAssetId != expectedWeaponId ||
        reload->plan.kind != RaidReloadKind::Normal ||
        !reload->plan.binding.oldMagazineAssetId ||
        installedMagazine(profile_, expectedWeaponId) !=
            reload->plan.binding.oldMagazineAssetId) return false;
    reload->plan.kind = RaidReloadKind::Emergency;
    reload->plan.oldReturn.reset();
    reload->durationSeconds = 1.2F / reload->handlingMultiplier;
    return true;
}

RaidDroppedMagazineLocation GameSession::raidMagazineDrop() const
{
    const Vec2 p = world_->player().position();
    const float half = world_->player().size() * 0.5F;
    return {profile_.pendingRaid->raidId, world_->activeRaidSpaceId(),
        {p.x + half, p.y + half}};
}

RaidReloadWorldAccess GameSession::raidReloadAccess(const RaidObservationKey &key) const
{
    const auto context=playerGameplayContext();
    RaidReloadWorldAccess access{context.spaceId, context.playerCenter,
        alphaRaidActive_ ? &world_->raidObservation() : basePlayerWorld_ ? &basePlayerWorld_->observation() : nullptr, &key};
    if (!profile_.pendingRaid) access.activity=context.activity;
    access.worldSize=context.worldSize;access.stashAccessible=context.stashAccessible;
    return access;
}

void GameSession::recordRaidReloadReceipt(const RaidReloadReceipt &receipt)
{
    if (!receipt.succeeded || receipt.alreadyCommitted) return;
    if (receipt.magazineRemoved)
        presentationEvents_.push_back(GameSessionPresentationEvent::WeaponMagazineRemoved);
    if (receipt.magazineInserted)
        presentationEvents_.push_back(GameSessionPresentationEvent::WeaponMagazineInserted);
    if (receipt.chamberedRound)
        presentationEvents_.push_back(GameSessionPresentationEvent::WeaponChambered);
    for (auto id : receipt.droppedMagazineAssetIds)
        if (std::find(droppedRaidMagazineIds_.begin(), droppedRaidMagazineIds_.end(), id) ==
            droppedRaidMagazineIds_.end()) droppedRaidMagazineIds_.push_back(id);
}

bool GameSession::cancelActiveRaidAction()
{
    const auto *active = raidActionState_.activeMutable();
    const auto *reload = active ? std::get_if<ReloadRaidAction>(active) : nullptr;
    if (reload && reload->nextStage != 0U && !reload->plan.binding.actionId.empty())
    {
        const auto context=playerGameplayContext();
        if (!context.available) return false;
        const auto key = alphaRaidActive_ ? world_->raidObservationKey() : basePlayerWorld_->observationKey();
        RaidReloadCancelCommand command{reload->plan.binding, reload->plan.newSource};
        if (profile_.pendingRaid) command.newFallbackDrop=command.oldFallbackDrop=raidMagazineDrop();
        else {
            const AssetLocation drop=developerRange_ ? AssetLocation{TrainingDroppedMagazineLocation{context.activity.activityId,context.playerCenter}}
                : AssetLocation{BaseGroundAssetLocation{context.activity.baseSiteDefinitionId,context.playerCenter,profile_.homeFounding.town.roomId}};
            command.newWorldFallbackDrop=command.oldWorldFallbackDrop=drop;
        }
        const auto receipt = executeRaidReloadCancel(profile_, publishedContentRegistry(), command,
            {profile_.revision, reload->plan.binding.actionId + "/cancel"}, raidReloadAccess(key));
        if (!receipt.succeeded)
        {
            persistenceMessage_ = receipt.message;
            return false;
        }
        recordRaidReloadReceipt(receipt);
    }
    raidActionState_.cancel();
    return true;
}

bool GameSession::advanceRaidWeaponAction(float deltaTime, bool interrupted)
{
    auto *active = raidActionState_.activeMutable();
    if (!active) return true;
    if (interrupted) return cancelActiveRaidAction();
    auto *reload = std::get_if<ReloadRaidAction>(active);
    if (!reload) return true;
    if(inventoryPersistencePending()){requestInventoryPersistenceBarrier();return true;}
    if (!std::isfinite(deltaTime) || deltaTime <= 0) return true;
    reload->elapsedSeconds = std::min(reload->durationSeconds,
        reload->elapsedSeconds + deltaTime);
    constexpr std::array<float, 5> normal{0.2F, 0.6F, 1.2F, 1.6F, 2.0F};
    constexpr std::array<float, 5> emergency{0.2F, 0.35F, 0.8F, 0.8F, 1.2F};
    while (reload->nextStage < normal.size())
    {
        const auto index = reload->nextStage;
        const bool urgent = reload->plan.kind == RaidReloadKind::Emergency;
        const float deadline = (urgent ? emergency[index] : normal[index]) /
            reload->handlingMultiplier;
        if (reload->elapsedSeconds + 0.000001F < deadline) break;
        const auto stage = static_cast<RaidReloadStage>(index);
        if ((stage == RaidReloadStage::RemoveOld && !reload->plan.binding.oldMagazineAssetId) ||
            (stage == RaidReloadStage::StowOld && (urgent || !reload->plan.binding.oldMagazineAssetId)))
        {
            ++reload->nextStage;
            continue;
        }
        const auto context=playerGameplayContext();
        const auto key = alphaRaidActive_ ? world_->raidObservationKey() : basePlayerWorld_->observationKey();
        RaidReloadStageCommand command{reload->plan.binding, stage, reload->plan.kind,
            reload->plan.source, reload->plan.newSource, reload->plan.oldReturn, std::nullopt};
        if (stage == RaidReloadStage::RemoveOld && urgent) {
            if (profile_.pendingRaid) command.drop=raidMagazineDrop();
            else command.worldDrop=developerRange_ ? AssetLocation{TrainingDroppedMagazineLocation{context.activity.activityId,context.playerCenter}}
                : AssetLocation{BaseGroundAssetLocation{context.activity.baseSiteDefinitionId,context.playerCenter,profile_.homeFounding.town.roomId}};
        }
        const auto receipt = executeRaidReloadStage(profile_, publishedContentRegistry(), command,
            {profile_.revision, reload->plan.binding.actionId + "/" + std::to_string(index)},
            raidReloadAccess(key));
        if (!receipt.succeeded)
        {
            persistenceMessage_ = receipt.message;
            return cancelActiveRaidAction();
        }
        recordRaidReloadReceipt(receipt);
        ++reload->nextStage;
    }
    if (reload->nextStage == normal.size())
    {
        raidActionState_.cancel();
        presentationEvents_.push_back(GameSessionPresentationEvent::ReloadCompleted);
    }
    return true;
}

std::vector<AssetInstanceId> GameSession::droppedRaidMagazineIds() const
{
    std::vector<AssetInstanceId> result;
    if (!world_ || (!profile_.pendingRaid && !developerRange_)) return result;
    for (auto id : droppedRaidMagazineIds_)
        if (const auto *asset = profile_.assets.find(id)) {
            if (const auto *drop=std::get_if<RaidDroppedMagazineLocation>(&asset->location);
                drop && profile_.pendingRaid && drop->raidId==profile_.pendingRaid->raidId && drop->spaceId==world_->activeRaidSpaceId())result.push_back(id);
            else if(const auto *drop=std::get_if<TrainingDroppedMagazineLocation>(&asset->location);
                drop && developerRange_ && drop->sessionId==profile_.profileId)result.push_back(id);
        }
    return result;
}

void GameSession::prepareWeaponTrigger(GameplayInput &simulation, const GameplayInput &input,
    std::optional<AssetInstanceId> weapon, bool available)
{
    const auto mode = weapon ? weaponFireMode(*weapon) : std::nullopt;
    unsigned count{};
    if (weapon && mode)
        if (const auto *asset = profile_.assets.find(*weapon))
            count = publishedContentRegistry().item(asset->definitionId).weaponUse->burstShotCount;
    const auto intent = weaponTriggerGate_.prepare(weapon.value_or(0),
        mode.value_or(WeaponFireMode::SemiAutomatic), count,
        input.firePressed || input.firePhysicallyPressed, input.fireJustPressed, available && mode.has_value());
    simulation.firePressed = intent.pressed;
    simulation.fireJustPressed = intent.justPressed;
}

bool GameSession::startAlphaLoadMagazine(
    AssetInstanceId ammunitionAssetId,
    AssetInstanceId magazineAssetId,
    std::uint32_t quantity)
{
    if (playerThrowFlightActive() || profileUiCommitPending() || inventoryPersistencePending()) return false;
    const AssetRecord *ammunition = profile_.assets.find(ammunitionAssetId);
    const AssetRecord *magazine = profile_.assets.find(magazineAssetId);
    if (!playerGameplayContext().available || playerGameplayContext().dead || playerGameplayContext().controlled || raidActionState_.active().has_value() ||
        ammunition == nullptr || magazine == nullptr ||
        !assetIsCarried(profile_, ammunitionAssetId) ||
        !assetIsCarried(profile_, magazineAssetId))
    {
        return false;
    }
    const WeaponAmmoPlan plan = queryWeaponAmmo(
        profile_,
        publishedContentRegistry(),
        LoadMagazineCommand{
            magazineAssetId,
            ammunitionAssetId,
            quantity});
    if (!plan.canCommit)
    {
        return false;
    }
    try
    {
        const auto &definition = publishedContentRegistry().item(magazine->definitionId);
        const std::uint32_t available = feedRoom(definition, *magazine);
        const std::uint32_t requested = quantity == 0
            ? std::min(available, ammunition->quantity)
            : quantity;
        const float duration = fixedFeedCapacity(definition) ? 0.5F : std::clamp(
            static_cast<float>(requested) * 0.2F,
            0.5F,
            6.0F);
        const float handlingMultiplier =
            hasPain(profile_.medicalStatus) &&
                    !painIsSuppressed(profile_.medicalStatus)
                ? 0.9F
                : 1.0F;
        return raidActionState_.start(
            LoadMagazineRaidAction{
                magazineAssetId,
                ammunitionAssetId,
                quantity,
                0.0F,
                duration / handlingMultiplier});
    }
    catch (...)
    {
        return false;
    }
}

bool GameSession::startAlphaHeal(AssetInstanceId medkitAssetId)
{
    if (playerThrowFlightActive() || profileUiCommitPending() || inventoryPersistencePending()) return false;
    const AssetRecord *asset = profile_.assets.find(medkitAssetId);
    if (asset == nullptr)
    {
        return false;
    }
    try
    {
        const ItemDefinition &definition =
            publishedContentRegistry().item(asset->definitionId);
        return definition.medicalUse.has_value() &&
               definition.medicalUse->effect ==
                   MedicalItemEffect::RestoreHealth &&
               startAlphaMedical(medkitAssetId);
    }
    catch (...)
    {
        return false;
    }
}

bool GameSession::startAlphaMedical(AssetInstanceId medicalAssetId)
{
    if (playerThrowFlightActive() || profileUiCommitPending() || inventoryPersistencePending()) return false;
    if (!playerGameplayContext().available || playerGameplayContext().dead || playerGameplayContext().controlled || raidActionState_.active().has_value())
    {
        return false;
    }
    const MedicalUsePlan plan = queryMedicalUse(
        profile_,
        publishedContentRegistry(),
        medicalAssetId,
        MedicalAccess::CarriedOnly);
    const AssetRecord *asset = profile_.assets.find(medicalAssetId);
    if (!plan.canCommit || asset == nullptr)
    {
        return false;
    }
    const ItemDefinition &definition = publishedContentRegistry().item(
        asset->definitionId);
    const bool started = plan.canCommit && raidActionState_.start(MedicalRaidAction{
        medicalAssetId,
        plan.effect,
        plan.slowMovement,
        false,
        0,
        plan.effect == MedicalUseEffect::RestoreHealth
            ? static_cast<int>(definition.medicalUse->effectMagnitude)
            : 0,
        0.0F,
        static_cast<float>(plan.durationMs) / 1000.0F});
    if (started)
    {
        presentationEvents_.push_back(
            GameSessionPresentationEvent::MedicalStarted);
    }
    return started;
}

std::vector<AssetInstanceId> GameSession::fireSupportTreatmentKits() const
{
    std::vector<AssetInstanceId> kits;
    if (!alphaRaidActive_ || !profile_.pendingRaid || !profile_.pendingRaid->fireSupport)
        return kits;
    const auto &content = publishedContentRegistry();
    for (const auto &[id, asset] : profile_.assets.records())
    {
        if (asset.remainingCharges == 0)
            continue;
        const auto &use = content.item(asset.definitionId).medicalUse;
        if (use && use->effect == MedicalItemEffect::RestoreHealth && assetIsCarried(profile_, id))
            kits.push_back(id);
    }
    std::sort(kits.begin(), kits.end());
    return kits;
}

MedicalUsePlan GameSession::queryActiveFireSupportTreatment(AssetInstanceId id) const
{
    const auto blocked = [&](const char *reason) {
        return MedicalUsePlan{false, DomainErrorCode::IllegalDestination, reason, profile_.revision};
    };
    if (!alphaRaidActive_ || developerRange_ || state_ != GameSessionState::InRaid ||
        !world_ || !world_->raidSession().isActive() || !profile_.pendingRaid || !profile_.pendingRaid->fireSupport)
        return blocked("teammate treatment is only available in a Raid");
    const int health = world_->fireSupportHealth().value_or(0);
    if (health <= 0)
        return blocked("teammate is down");
    if (health >= kFireSupportMaxHealth)
        return blocked("teammate is at full health");
    if (world_->player().isDead() || world_->player().isControlled() || world_->fireSupportTreatmentBlocked())
        return blocked("treatment is blocked by control");
    if (!world_->canInteractWithFireSupport())
        return blocked("move closer with clear sight to the teammate");
    if (profileUiCommitPending() || inventoryPersistencePending())
        return blocked("a profile save is pending");
    auto result = queryMedicalUse(profile_, publishedContentRegistry(), id, MedicalAccess::CarriedOnly,
        TeammateMedicalTarget{health, kFireSupportMaxHealth});
    if (!result.canCommit)
        result.message = "carry a medical kit with healing charges";
    return result;
}

MedicalUsePlan GameSession::queryFireSupportTreatment(AssetInstanceId id) const
{
    if (raidActionState_.active() || playerThrowFlightActive() || (world_ && world_->melee().blocksActions()))
        return {false, DomainErrorCode::IllegalDestination, "another action is in progress", profile_.revision};
    return queryActiveFireSupportTreatment(id);
}

bool GameSession::startFireSupportTreatment(AssetInstanceId id)
{
    const auto plan = queryFireSupportTreatment(id);
    if (!plan.canCommit)
        return false;
    MedicalRaidAction action;
    action.medicalAssetId = id;
    action.effect = plan.effect;
    action.slowMovement = plan.slowMovement;
    action.durationSeconds = static_cast<float>(plan.durationMs) / 1000.0F;
    action.fireSupportSpace = world_->activeRaidSpaceId();
    if (!raidActionState_.start(std::move(action)))
        return false;
    presentationEvents_.push_back(GameSessionPresentationEvent::MedicalStarted);
    return true;
}

bool GameSession::startAlphaWeaponMaintenance(
    AssetInstanceId kitAssetId,
    AssetInstanceId weaponAssetId)
{
    if (playerThrowFlightActive() || profileUiCommitPending() || inventoryPersistencePending()) return false;
    if (!playerGameplayContext().available || playerGameplayContext().dead || playerGameplayContext().controlled || raidActionState_.active().has_value())
    {
        return false;
    }
    const WeaponMaintenancePlan plan = queryWeaponMaintenance(
        profile_,
        publishedContentRegistry(),
        WeaponMaintenanceCommand{
            kitAssetId,
            weaponAssetId,
            MaintenanceAccess::CarriedOnly,
            MaintenanceLocation::Raid});
    return plan.canCommit && raidActionState_.start(
        WeaponMaintenanceRaidAction{
            kitAssetId,
            weaponAssetId,
            0.0F,
            static_cast<float>(plan.actionDurationMs) / 1000.0F});
}

bool GameSession::startAlphaArmorMaintenance(
    AssetInstanceId kitAssetId,
    AssetInstanceId armorAssetId)
{
    if (playerThrowFlightActive() || profileUiCommitPending() || inventoryPersistencePending()) return false;
    if (!playerGameplayContext().available || playerGameplayContext().dead || playerGameplayContext().controlled || raidActionState_.active().has_value())
    {
        return false;
    }
    const ArmorMaintenancePlan plan = queryArmorMaintenance(
        profile_,
        publishedContentRegistry(),
        ArmorMaintenanceCommand{
            kitAssetId,
            armorAssetId,
            MaintenanceAccess::CarriedOnly,
            MaintenanceLocation::Raid});
    return plan.canCommit && raidActionState_.start(
        ArmorMaintenanceRaidAction{
            kitAssetId,
            armorAssetId,
            0.0F,
            static_cast<float>(plan.actionDurationMs) / 1000.0F});
}

bool GameSession::startAlphaWeaponSwitch(EquipmentSlotKind targetSlot)
{
    if (playerThrowFlightActive() || profileUiCommitPending() || inventoryPersistencePending()) return false;
    if (!playerGameplayContext().available || playerGameplayContext().dead || playerGameplayContext().controlled || raidActionState_.active().has_value() ||
        !isWeaponEquipmentSlot(targetSlot) ||
        targetSlot == activeWeaponSlot_)
    {
        return false;
    }
    const auto target = equippedAsset(profile_, targetSlot);
    const AssetRecord *asset = target.has_value()
        ? profile_.assets.find(*target)
        : nullptr;
    if (asset == nullptr)
    {
        return false;
    }
    try
    {
        const ItemDefinition &definition =
            publishedContentRegistry().item(asset->definitionId);
        if (!definition.weaponUse.has_value())
        {
            return false;
        }
        const float handlingMultiplier =
            hasPain(profile_.medicalStatus) &&
                    !painIsSuppressed(profile_.medicalStatus)
                ? 0.9F
                : 1.0F;
        return raidActionState_.start(WeaponSwitchRaidAction{
            activeWeaponSlot_,
            targetSlot,
            0.0F,
            deriveWeaponHandling(effectiveWeaponUse(profile_, publishedContentRegistry(), asset->instanceId))
                    .switchDurationSeconds /
                handlingMultiplier});
    }
    catch (...)
    {
        return false;
    }
}

const std::vector<WeaponLightBinding> &GameSession::activeWeaponPowerDevices() const
{
    const auto weapon = activeAlphaWeapon().value_or(0);
    if (weaponLightBindingRevision_ != profile_.revision || powerWeaponId_ != weapon) {
        powerDevices_ = findWeaponPowerDevices(profile_, publishedContentRegistry(), weapon);
        powerWeaponId_ = weapon;
        weaponLightBindingRevision_ = profile_.revision;
    }
    return powerDevices_;
}

WeaponLightProjection GameSession::activeWeaponLight() const
{
    const bool switching = raidActionState_.active() && std::holds_alternative<WeaponSwitchRaidAction>(*raidActionState_.active());
    const bool allowed = playerGameplayContext().available && !playerGameplayContext().dead && !switching;
    WeaponLightProjection result;
    for (const auto &binding : activeWeaponPowerDevices()) {
        if (binding.laser) continue;
        const auto light = queryWeaponLight(profile_, publishedContentRegistry(), binding, allowed);
        if (light.output) return light;
        if (!result.binding.deviceAssetId) result = light;
    }
    return result;
}

bool GameSession::nightVisionAvailable() const noexcept
{
    return alphaRaidActive_ && !developerRange_ && state_ == GameSessionState::InRaid &&
        world_ && world_->raidSession().isActive() && world_->nightVisionSupported() &&
        !world_->player().isDead();
}

NightVisionBinding GameSession::equippedNightVision() const
{
    if (nightVisionBindingRevision_ != profile_.revision)
    {
        const auto helmet = equippedAsset(profile_, EquipmentSlotKind::Helmet).value_or(0);
        nightVisionBinding_ = findNightVision(profile_, publishedContentRegistry(), helmet);
        nightVisionBindingRevision_ = profile_.revision;
    }
    return nightVisionBinding_;
}

NightVisionProjection GameSession::activeNightVision() const
{
    if (!nightVisionAvailable()) return {};
    const auto binding = equippedNightVision();
    if (!binding.deviceAssetId) return {};
    return queryNightVision(profile_, publishedContentRegistry(), binding,
        world_->isDarkForNightVision());
}

void GameSession::synchronizeNightVision(float seconds)
{
    if (!nightVisionAvailable()) return;
    const auto binding = equippedNightVision();
    const auto &content = publishedContentRegistry();
    if (binding.deviceAssetId && seconds > 0 &&
        world_->isDarkForNightVision())
        advanceNightVision(profile_, content, binding, true, seconds);

    // Retain the supplied power state through the movement update, so a portal
    // can immediately choose the new room's light without another fan build.
    const auto powered = binding.deviceAssetId
        ? queryNightVision(profile_, content, binding, true) : NightVisionProjection{};
    if (powered.output)
        world_->setNightVision({powered.vision.outdoorAngleDegrees, powered.vision.outdoorDistance},
                               {powered.vision.indoorAngleDegrees, powered.vision.indoorDistance});
    else
        world_->setNightVision({}, {});
}

void GameSession::synchronizeWeaponLight(float seconds)
{
    if (!playerGameplayContext().available) return;
    const bool switching = raidActionState_.active() && std::holds_alternative<WeaponSwitchRaidAction>(*raidActionState_.active());
    const bool allowed = playerGameplayContext().available && !playerGameplayContext().dead && !switching;
    for (const auto &binding : activeWeaponPowerDevices())
        advanceWeaponLight(profile_, publishedContentRegistry(), binding, allowed, seconds);
    const auto projection = activeWeaponLight();
    const auto setLight = [&](auto &consumer) { consumer.setWeaponLight(projection.output ? projection.binding.deviceAssetId : 0,
                           projection.output ? projection.binding.batteryAssetId : 0,
                           projection.output ? projection.light.angleDegrees : 0,
                           projection.output ? projection.light.maximumDistance : 0,
                           projection.output ? projection.light.backgroundRadius : 0); };
    if(alphaRaidActive_) setLight(*world_); else if(basePlayerWorld_) setLight(*basePlayerWorld_);
}

InventoryReceipt GameSession::toggleWeaponLight()
{
    const auto &devices = activeWeaponPowerDevices();
    if (!playerGameplayContext().available || devices.empty())
        return {false, false, DomainErrorCode::IllegalDestination, "NO ACTIVE WEAPON LIGHT", profile_.revision};
    auto candidate = profile_;
    auto receipt = switchWeaponPowerDevices(candidate, publishedContentRegistry(), powerWeaponId_,
                                      {candidate.revision, nextRaidTransaction("weapon-light")});
    if (receipt.succeeded && !commitProfileCandidate(std::move(candidate), false))
        return {false, false, DomainErrorCode::InvalidProfile, persistenceMessage_, profile_.revision};
    synchronizeWeaponLight();
    if (receipt.succeeded) persistenceMessage_ = profile_.assets.find(activeWeaponPowerDevices().front().deviceAssetId)->deviceState->switchOn ? "WEAPON LIGHT INTENT ON" : "WEAPON LIGHT OFF";
    return receipt;
}

InventoryReceipt GameSession::toggleNightVision()
{
    const auto binding = nightVisionAvailable() ? equippedNightVision() : NightVisionBinding{};
    if (!binding.deviceAssetId)
        return {false, false, DomainErrorCode::IllegalDestination, "NO EQUIPPED NIGHT VISION", profile_.revision};

    auto candidate = profile_;
    auto receipt = executeDeviceSwitch(candidate, publishedContentRegistry(), binding.deviceAssetId,
                                      {candidate.revision, nextRaidTransaction("night-vision")});
    if (receipt.succeeded && !commitProfileCandidate(std::move(candidate), false))
        return {false, false, DomainErrorCode::InvalidProfile, persistenceMessage_, profile_.revision};
    if (receipt.succeeded)
    {
        synchronizeNightVision();
        persistenceMessage_ = activeNightVision().switchOn ? "NIGHT VISION ON" : "NIGHT VISION OFF";
    }
    return receipt;
}

InventoryReceipt GameSession::selectTacticalDevice(TacticalDeviceKind kind)
{
    const bool open = tacticalDeviceWheelOpen_;
    cancelWeaponLightInput();
    if (!open || !nightVisionAvailable() || profileUiCommitPending())
        return {false, false, DomainErrorCode::IllegalDestination, "TACTICAL DEVICE SELECTION UNAVAILABLE", profile_.revision};

    auto receipt = kind == TacticalDeviceKind::NightVision ? toggleNightVision() : toggleWeaponLight();
    if (receipt.succeeded) selectedTacticalDevice_ = kind;
    return receipt;
}

InventoryReceipt GameSession::changeDeviceBattery(DeviceBatteryCommand command, std::string transactionId)
{
    if(profileUiCommitPending())return {false,false,DomainErrorCode::IllegalDestination,"PROFILE SAVE PENDING",profile_.revision};
    const auto context=playerGameplayContext();
    if ((alphaRaidActive_ && !context.available) || (!context.available && (profile_.pendingRaid || profile_.activeBaseDefense)))
        return {false, false, DomainErrorCode::IllegalDestination, "BATTERY CHANGE UNAVAILABLE", profile_.revision};
    const bool raid=context.available && context.activity.activity==WeaponActionActivity::Raid;
    DeviceBatteryAccess access{raid};
    if(context.available) {
        access.activity=context.activity;
        access.stashAccessible=context.activity.activity==WeaponActionActivity::BaseDaily && context.stashAccessible;
    }
    if (raid && profile_.pendingRaid)
    {
        const auto p = world_->player().position(); const auto half = world_->player().size() * 0.5F;
        access.overflow = RaidDroppedBatteryLocation{profile_.pendingRaid->raidId, world_->activeRaidSpaceId(), {p.x+half,p.y+half}};
    }
    auto candidate = profile_;
    auto receipt = executeDeviceBatteryChange(candidate, publishedContentRegistry(), command, access,
                                             {candidate.revision, std::move(transactionId)});
    if (!receipt.succeeded) { persistenceMessage_=receipt.message; return receipt; }
    if (!commitProfileCandidate(std::move(candidate), !context.available))
        return {false, false, DomainErrorCode::InvalidProfile, persistenceMessage_, profile_.revision};
    if(context.available)worldClockDirty_=true;
    synchronizeWeaponLight();
    synchronizeNightVision();
    return receipt;
}

bool GameSession::observeAlphaWeaponClearMotion(Vec2 delta)
{
    if(profileUiCommitPending())return false;
    const bool inBase = !alphaRaidActive_ &&
        !profile_.pendingRaid.has_value() &&
        state_ == GameSessionState::BetweenRaids;
    if ((!alphaRaidActive_ && !inBase) ||
        (alphaRaidActive_ && raidActionState_.active().has_value()))
    {
        weaponClearGesture_.reset();
        return false;
    }
    const auto weapon = activeAlphaWeapon();
    const AssetRecord *record = weapon.has_value()
        ? profile_.assets.find(*weapon)
        : nullptr;
    const auto &devices = activeWeaponPowerDevices();
    const bool lampFault = playerGameplayContext().available && std::any_of(devices.begin(),devices.end(),[&](const auto &d) {
        const auto light = queryWeaponLight(profile_, publishedContentRegistry(), d, true);
        return light.switchOn && light.interrupted && light.remainingMs;
    });
    const bool weaponFault = record && record->weaponMalfunction != WeaponMalfunctionType::None;
    if (!weaponFault && !lampFault) { weaponClearGesture_.reset(); return false; }
    const float elapsedSeconds = alphaRaidActive_
        ? raidElapsedSeconds_ : baseCombatElapsedSeconds_;
    if (!weaponClearGesture_.observe(delta, elapsedSeconds))
    {
        return false;
    }
    ProfileState candidate = profile_;
    bool lampRestored = false;
    if (lampFault) for (const auto &binding : devices)
        lampRestored |= restoreWeaponLight(candidate, publishedContentRegistry(), binding);
    bool gunRestored = false;
    if (weaponFault)
        gunRestored = executeWeaponAmmo(candidate, publishedContentRegistry(), ClearWeaponMalfunctionCommand{*weapon},
            {candidate.revision, nextRaidTransaction("clear-malfunction")}).succeeded;
    if (lampRestored && !gunRestored)
    {
        if (candidate.revision == std::numeric_limits<ProfileRevision>::max()) return false;
        ++candidate.revision;
    }
    weaponClearGesture_.reset();
    const bool cleared = (lampRestored || gunRestored) && commitProfileCandidate(std::move(candidate), false);
    if (cleared) synchronizeWeaponLight();
    if (cleared)
    {
        if (inBase)
        {
            worldClockDirty_ = true;
        }
        presentationEvents_.push_back(
            GameSessionPresentationEvent::MalfunctionCleared);
    }
    return cleared;
}

bool GameSession::startAlphaUnloadMagazine(
    AssetInstanceId magazineAssetId)
{
    if (playerThrowFlightActive() || profileUiCommitPending() || inventoryPersistencePending()) return false;
    if (!playerGameplayContext().available || playerGameplayContext().dead || playerGameplayContext().controlled || raidActionState_.active().has_value())
    {
        return false;
    }
    const auto destination = selectRaidMagazineUnloadDestination(
        profile_,
        publishedContentRegistry(),
        magazineAssetId);
    const float handlingMultiplier =
        hasPain(profile_.medicalStatus) &&
                !painIsSuppressed(profile_.medicalStatus)
            ? 0.9F
            : 1.0F;
    return destination.has_value() && raidActionState_.start(
        UnloadMagazineRaidAction{
            magazineAssetId,
            *destination,
            0.0F,
            3.0F / handlingMultiplier});
}

WeaponUseDefinition GameSession::equippedWeaponUse(AssetInstanceId weapon) const
{
    auto use = effectiveWeaponUse(profile_, publishedContentRegistry(), weapon);
    if (const auto index = developerWeaponOverrideIndex(weapon)) {
        const auto optic = use.optic;
        use = developerWeaponOverrides_[*index].weaponUse;
        use.optic = optic;
    }
    return use;
}

void GameSession::synchronizeActiveAlphaWeapon()
{
    std::optional<AssetInstanceId> active = activeAlphaWeapon();
    if (!active.has_value())
    {
        for (EquipmentSlotKind slot : {
                 EquipmentSlotKind::PrimaryWeapon,
                 EquipmentSlotKind::SecondaryWeapon,
                 EquipmentSlotKind::Sidearm})
        {
            if (const auto candidate = equippedAsset(profile_, slot))
            {
                activeWeaponSlot_ = slot;
                active = candidate;
                break;
            }
        }
    }
    if (configuredWeaponAssetId_ == active)
    {
        if (!active) world_->clearWeaponOptic();
        return;
    }
    configuredWeaponAssetId_ = active;
    weaponClearGesture_.reset();
    world_->clearWeaponOptic();
    if (!active.has_value())
    {
        return;
    }
    const AssetRecord *asset = profile_.assets.find(*active);
    if (asset == nullptr)
    {
        configuredWeaponAssetId_.reset();
        return;
    }
    try
    {
        const ItemDefinition &definition =
            publishedContentRegistry().item(asset->definitionId);
        if (definition.weaponUse.has_value())
        {
            const auto use = equippedWeaponUse(*active);
            if (const auto index = developerWeaponOverrideIndex(*active))
                world_->configureWeaponFire(use, effectiveDeveloperHandling(developerWeaponOverrides_[*index]), false);
            else
                world_->configureWeaponFire(use);
        }
    }
    catch (...)
    {
        configuredWeaponAssetId_.reset();
    }
}

void GameSession::synchronizeActiveBaseWeapon(BaseWorld &baseWorld)
{
    std::optional<AssetInstanceId> active = activeAlphaWeapon();
    if (!active.has_value())
    {
        for (EquipmentSlotKind slot : {
                 EquipmentSlotKind::PrimaryWeapon,
                 EquipmentSlotKind::SecondaryWeapon,
                 EquipmentSlotKind::Sidearm})
        {
            if (const auto candidate = equippedAsset(profile_, slot))
            {
                activeWeaponSlot_ = slot;
                active = candidate;
                break;
            }
        }
    }
    if (configuredBaseWeaponAssetId_ == active)
    {
        if (!active) baseWorld.clearWeaponOptic();
        return;
    }
    configuredBaseWeaponAssetId_ = active;
    weaponClearGesture_.reset();
    baseWorld.clearWeaponOptic();
    if (!active.has_value())
    {
        return;
    }
    const AssetRecord *asset = profile_.assets.find(*active);
    if (asset == nullptr)
    {
        configuredBaseWeaponAssetId_.reset();
        return;
    }
    try
    {
        const ItemDefinition &definition =
            publishedContentRegistry().item(asset->definitionId);
        if (!definition.weaponUse.has_value())
        {
            configuredBaseWeaponAssetId_.reset();
            return;
        }
        const auto use = equippedWeaponUse(*active);
        if (const auto index = developerWeaponOverrideIndex(*active))
            baseWorld.configureWeaponFire(use, effectiveDeveloperHandling(developerWeaponOverrides_[*index]), false);
        else
            baseWorld.configureWeaponFire(use);
    }
    catch (...)
    {
        configuredBaseWeaponAssetId_.reset();
    }
}
