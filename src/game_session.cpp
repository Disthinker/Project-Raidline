#include "equipment_access.h"
#include "gun_presets.h"
#include "profile_combat_domain.h"
#include "game_session_event.h"
#include "self_recovery_domain.h"
#include "base_corpse_domain.h"
#include "game_session.h"

#include "base_world.h"
#include "raid_corpse_search.h"
#include "raid_credential_extraction.h"
#include "raid_fire_support_domain.h"
#include "raid_squad_domain.h"
#include "stable_random.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <exception>
#include <limits>
#include <memory>
#include <utility>
#include <variant>

namespace
{
    // Current Alpha weapons have no suppressor consumer. Keep this gameplay
    // stimulus separate from audio playback; a later weapon-content slice can
    // data-drive per-shot acoustic profiles without changing AI ownership.
    constexpr float kUnsuppressedGunshotNoiseRadius{900.0F};
}

GameSession::GameSession()
    : profile_{makeNewAlphaProfile(
          "in-memory-profile",
          publishedContentRegistry())},
      stash_{},
      world_{std::make_unique<GameplayWorld>()}
{
}

GameSession::GameSession(
    InventoryGridSize stashSize)
    : profile_{makeNewAlphaProfile(
          "in-memory-profile",
          publishedContentRegistry())},
      stash_{stashSize},
      world_{std::make_unique<GameplayWorld>()}
{
}

GameSession::GameSession(
    std::vector<EnemySpawn> firstRaidEnemies)
    : profile_{makeNewAlphaProfile(
          "in-memory-profile",
          publishedContentRegistry())},
      stash_{},
      world_{std::make_unique<GameplayWorld>(
          std::move(firstRaidEnemies),
          3)}
{
}

void GameSession::update(
    const GameplayInput &input,
    float deltaTime)
{
    if (profileUiCommitPending())
    {
        cancelRaidFreightUnlock();
        cancelRaidFreightBreach();
        return;
    }
    if (alphaRaidActive_ ||
        (profile_.pendingRaid.has_value() &&
         state_ == GameSessionState::SettlementBlocked))
    {
        updateAlphaRaid(input, deltaTime);
        return;
    }
    if (state_ == GameSessionState::BetweenRaids)
    {
        return;
    }

    world_->update(input, deltaTime);
    const RaidSettlementAttempt attempt =
        settlement_.settle(
            world_->raidSession().state(),
            world_->inventory(),
            stash_);

    if (attempt == RaidSettlementAttempt::Completed ||
        attempt == RaidSettlementAttempt::AlreadyCompleted)
    {
        state_ = GameSessionState::BetweenRaids;
        return;
    }

    state_ = attempt == RaidSettlementAttempt::Blocked
        ? GameSessionState::SettlementBlocked
        : GameSessionState::InRaid;
}

bool GameSession::startNextRaid() noexcept
{
    if (!canStartNextRaid() ||
        raidNumber_ ==
            std::numeric_limits<std::size_t>::max())
    {
        return false;
    }

    // 直接读取当前世界的高水位，避免调用方在本帧通过受控库存命令
    // 分配新 ID 后尚未来得及 update 时使用旧快照。
    const ItemInstanceId candidateFirstId =
        world_->nextItemInstanceId();

    std::unique_ptr<GameplayWorld> candidate;

    try
    {
        candidate =
            std::make_unique<GameplayWorld>(
                candidateFirstId);
    }
    catch (...)
    {
        return false;
    }

    world_.swap(candidate);
    settlement_ = RaidSettlement{};
    state_ = GameSessionState::InRaid;
    ++raidNumber_;
    return true;
}

GameplayWorld &GameSession::world() noexcept
{
    return *world_;
}

const GameplayWorld &GameSession::world() const noexcept
{
    return *world_;
}

Stash &GameSession::stash() noexcept
{
    return stash_;
}

const Stash &GameSession::stash() const noexcept
{
    return stash_;
}

const RaidSettlement &
GameSession::settlement() const noexcept
{
    return settlement_;
}

GameSessionState GameSession::state() const noexcept
{
    return state_;
}

bool GameSession::canStartNextRaid() const noexcept
{
    return state_ == GameSessionState::BetweenRaids &&
           settlement_.isComplete() &&
           raidNumber_ <
               std::numeric_limits<std::size_t>::max();
}

std::size_t GameSession::raidNumber() const noexcept
{
    return raidNumber_;
}

ItemInstanceId
GameSession::nextItemInstanceId() const noexcept
{
    return world_->nextItemInstanceId();
}

InventoryReceipt GameSession::executeBaseGunPreset(const GunPresetCommand &command,
                                                     const CommandContext &context)
{
    if (alphaRaidActive_ || carriedGearOnly(basePlayerWorld_) || playerActionState().active() ||
        profileUiCommitPending() || inventoryPersistencePending())
        return {false,false,DomainErrorCode::IllegalDestination,"GUNSMITH UNAVAILABLE",profile_.revision};
    auto candidate=profile_;
    auto receipt=executeGunPreset(candidate,publishedContentRegistry(),command,context);
    if (!receipt.succeeded || receipt.alreadyCommitted) return receipt;
    if (!commitProfileCandidate(std::move(candidate)))
        return {false,false,DomainErrorCode::InvalidProfile,persistenceMessage_,profile_.revision};
    if (command.destination.empty()) {
        configuredWeaponAssetId_.reset();
        configuredBaseWeaponAssetId_.reset();
        developerWeaponOverrides_.clear();
    }
    return receipt;
}

void GameSession::checkpointGunKnowledge()
{
    // The abnormal-exit snapshot must retain only discovery, never live loot.
    if (!activeRaidRecoveryProfile_ || developerRange_ ||
        activeRaidRecoveryProfile_->knownGunComponents==profile_.knownGunComponents) return;
    auto recovery=*activeRaidRecoveryProfile_;
    if (recovery.revision==std::numeric_limits<ProfileRevision>::max()) {
        persistenceMessage_="GUNSMITH KNOWLEDGE CHECKPOINT BLOCKED";
        return;
    }
    recovery.knownGunComponents.insert(profile_.knownGunComponents.begin(),profile_.knownGunComponents.end());
    ++recovery.revision;
    if (saveRepository_) {
        const auto result=saveRepository_->save(recovery,publishedContentRegistry().contentVersion());
        if (!result.succeeded) { persistenceMessage_=result.message; return; }
    }
    activeRaidRecoveryProfile_=std::move(recovery);
}

bool GameSession::deployAlpha(
    std::uint64_t seed,
    MapDefinitionId mapDefinitionId,
    RaidIntelligenceLoadout intelligence,
    std::optional<std::string> selfRecoveryRecordId,
    std::optional<RegionalOutpostDefinitionId> outpostRestorationId,
    std::optional<RegionalBaseSiteDefinitionId> baseSiteClearanceId,
    std::optional<RegionalBaseSiteDefinitionId> basePerimeterSweepId,
    const RaidDeploymentProgressCallback &progress)
{
    if(!drainBaseDailyCheckpoint())return false;
    ProfileState candidate,recoveryProfile;
    auto prepared=prepareAlphaDeployment({seed,std::move(mapDefinitionId),intelligence,std::move(selfRecoveryRecordId),
        std::move(outpostRestorationId),std::move(baseSiteClearanceId),std::move(basePerimeterSweepId)},candidate,recoveryProfile,progress);
    if(!prepared)return false;
    reportRaidDeploymentProgress(progress,.93F,RaidDeploymentProgressStage::SavingProfile);
    if(saveRepository_) {
        const auto saved=saveRepository_->save(recoveryProfile,publishedContentRegistry().contentVersion());
        if(!saved.succeeded){persistenceMessage_=saved.message;return false;}
        persistenceMessage_=saved.message;
    }
    if(!commitProfileCandidate(std::move(candidate),false))return false;
    completePreparedPlayerTransition(prepared);
    reportRaidDeploymentProgress(progress,1.0F,RaidDeploymentProgressStage::Complete);
    return true;
}

bool GameSession::outpostRestorationObjectiveSecured() const noexcept
{
    return outpostRestorationObjectiveSecured_;
}

bool GameSession::baseSiteClearanceObjectiveSecured() const noexcept
{
    return baseSiteClearanceObjectiveSecured_;
}

bool GameSession::basePerimeterSweepObjectiveSecured() const noexcept
{
    return basePerimeterSweepObjectiveSecured_;
}

RaidOperationProjection GameSession::raidOperationProjection() const noexcept
{
    const bool active = alphaRaidActive_ && profile_.pendingRaid.has_value() &&
        profile_.pendingRaid && profile_.pendingRaid->basePerimeterSweep.has_value();
    return RaidOperationProjection{
        active,
        active && basePerimeterSweepObjectiveSecured_};
}

std::optional<RaidHighRiskCrisisProjection>
GameSession::raidHighRiskCrisisProjection() const noexcept
{
    if (!alphaRaidActive_ || !profile_.pendingRaid.has_value() ||
        !profile_.pendingRaid->highRiskCrisis.has_value())
    {
        return std::nullopt;
    }
    const PendingRaidSnapshot &raid = *profile_.pendingRaid;
    const RaidHighRiskCrisisSnapshot &crisis = *raid.highRiskCrisis;
    const bool active = world_ != nullptr &&
        world_->raidSession().phase() == RaidPhase::HighRisk;
    std::array<Vec2, 8> pressureSpawnCenters{};
    const std::size_t pressureSpawnCount = std::min(
        pressureSpawnCenters.size(), crisis.pressureSpawns.size());
    for (std::size_t index{}; index < pressureSpawnCount; ++index)
    {
        const RaidHighRiskPressureSpawnSnapshot &spawn =
            crisis.pressureSpawns[index];
        pressureSpawnCenters[index] = {
            spawn.position.x + spawn.size.x * 0.5F,
            spawn.position.y + spawn.size.y * 0.5F};
    }
    return RaidHighRiskCrisisProjection{
        crisis.definitionId,
        crisis.displayName,
        crisis.warning,
        crisis.districtInstanceId,
        crisis.resourcePointInstanceId,
        crisis.focusArea,
        crisis.initialWaveDelaySeconds,
        crisis.waveIntervalSeconds,
        crisis.waveSize,
        crisis.activeEnemyCap,
        pressureSpawnCount,
        pressureSpawnCenters,
        active && world_ != nullptr
            ? world_->highRiskNextWaveSeconds()
            : crisis.initialWaveDelaySeconds,
        active || raid.intelligence.has(RaidIntelligenceCategory::Enemy),
        active};
}

bool GameSession::triggerDeveloperHighRisk() noexcept
{
    if(profileUiCommitPending())return false;
    if (!alphaRaidActive_ || world_ == nullptr ||
        !world_->raidSession().isActive())
    {
        return false;
    }
    return world_->triggerHighRiskForDeveloper();
}

bool GameSession::activeQuitAlphaRaid()
{
    if(profileUiCommitPending())return false;
    return alphaRaidActive_ && settleAlphaRaid(RaidResultOutcome::ActiveQuit);
}

bool GameSession::alphaRaidActive() const noexcept
{
    return alphaRaidActive_;
}

bool GameSession::recoveredAbandonedRaid() const noexcept
{
    return recoveredAbandonedRaid_;
}

const ProfileState &GameSession::profile() const noexcept
{
    return profile_;
}

EquipmentSlotKind GameSession::activeAlphaWeaponSlot() const noexcept
{
    return activeWeaponSlot_;
}

std::optional<AssetInstanceId> GameSession::activeAlphaWeapon() const noexcept
{
    return isWeaponEquipmentSlot(activeWeaponSlot_)
        ? equippedAsset(profile_, activeWeaponSlot_)
        : std::nullopt;
}

const RaidActionState &GameSession::raidActionState() const noexcept
{
    return raidActionState_;
}

const std::optional<CombatDamageResolution> &
GameSession::lastIncomingDamage() const noexcept
{
    return lastIncomingDamage_;
}

std::vector<GameSessionPresentationEvent>
GameSession::takePresentationEvents()
{
    std::vector<GameSessionPresentationEvent> events;
    events.swap(presentationEvents_);
    return events;
}

SaveLoadStatus GameSession::lastSaveLoadStatus() const noexcept
{
    return lastSaveLoadStatus_;
}

const std::string &GameSession::persistenceMessage() const noexcept
{
    return persistenceMessage_;
}

std::optional<OrdinarySurvivorAdmissionPlan>
GameSession::ordinarySurvivorRescuePlan() const
{
    if (!alphaRaidActive_ || !profile_.pendingRaid.has_value() ||
        !profile_.pendingRaid->rescue.has_value())
    {
        return std::nullopt;
    }
    if (const auto &role = profile_.pendingRaid->specialistRescue)
        return queryRaidSpecialistAdmission(profile_, profile_.pendingRaid->mapDefinitionId, *role);
    if (const auto &replacement = profile_.pendingRaid->fireSupportReplacementSource)
        return queryRaidFireSupportReplacementAdmission(profile_, *replacement);
    const RaidRescueSnapshot &rescue = *profile_.pendingRaid->rescue;
    return queryOrdinarySurvivorAdmission(
        profile_,
        OrdinarySurvivorAdmissionCommand{
            rescue.definitionId,
            rescue.ordinaryResidentCount,
            rescue.injuredResidentCount});
}

std::optional<OrdinarySurvivorAdmissionPlan>
GameSession::nightRendezvousAdmissionPlan() const
{
    if (!alphaRaidActive_ || !profile_.pendingRaid || !profile_.pendingRaid->nightRendezvous)
        return std::nullopt;
    const auto &rescue = *profile_.pendingRaid->nightRendezvous;
    return queryOrdinarySurvivorAdmission(profile_, {
        rescue.definitionId, rescue.ordinaryResidentCount, rescue.injuredResidentCount});
}

bool GameSession::canTakeFireSupportMagazine() const
{
    if (!alphaRaidActive_ || !world_ || profileUiCommitPending() || !profile_.pendingRaid ||
        !profile_.pendingRaid->fireSupport || world_->fireSupportHealth().value_or(0) <= 0 ||
        !world_->canInteractWithFireSupport())
        return false;
    const auto &support = *profile_.pendingRaid->fireSupport;
    const auto *spare = support.spareMagazine ? profile_.assets.find(support.spareMagazine->assetId) : nullptr;
    const auto *stored = spare ? std::get_if<StoredAssetLocation>(&spare->location) : nullptr;
    return stored && stored->container == ProfileContainerId::compartment(support.containerAssetId, 0U);
}

InventoryReceipt GameSession::takeFireSupportMagazine(std::string transactionId)
{
    if (!transactionId.empty() && profile_.committedTransactions.contains(transactionId))
        return {true, true, DomainErrorCode::None, {}, profile_.revision};
    if (!canTakeFireSupportMagazine())
        return {false, false, DomainErrorCode::IllegalDestination,
            "FIRE SUPPORT IS NOT AVAILABLE FOR RESUPPLY", profile_.revision};
    return takeRaidFireSupportMagazine(profile_, publishedContentRegistry(),
        {profile_.revision, std::move(transactionId)});
}

void GameSession::updateAlphaRaid(
    const GameplayInput &rawInput,
    float deltaTime)
{
    GameplayInput input=rawInput;
    float weaponActionDelta = deltaTime;
    lastIncomingDamage_.reset();
    if (std::isfinite(deltaTime) && deltaTime > 0.0F)
    {
        raidElapsedSeconds_ += deltaTime;
    }
    if (!developerRange_ && !profile_.pendingRaid.has_value())
    {
        freightUnlock_ = {};
        raidSearch_.reset();
        freightBreach_ = {};
        alphaRaidActive_ = false;
        outpostRestorationObjectiveSecured_ = false;
        baseSiteClearanceObjectiveSecured_ = false;
        basePerimeterSweepObjectiveSecured_ = false;
        state_ = GameSessionState::BetweenRaids;
        return;
    }
    if (!developerRange_ && alphaRaidActive_ && world_->raidSession().isActive())
    {
        advanceWorldClockFromSimulation(deltaTime, false);
    }
    synchronizeActiveAlphaWeapon();
    if (input.quitRaidJustPressed && alphaRaidActive_)
    {
        cancelRaidFreightUnlock();
        cancelRaidFreightBreach();
        if (developerRange_) state_ = GameSessionState::BetweenRaids;
        else static_cast<void>(requestActiveQuitAlphaRaid());
        return;
    }
    const RaidSessionState currentState = world_->raidSession().state();
    if (currentState == RaidSessionState::Extracted)
    {
        cancelRaidFreightUnlock();
        cancelRaidFreightBreach();
        if(developerRange_)static_cast<void>(settleAlphaRaid(RaidResultOutcome::Extracted));else static_cast<void>(requestRaidSettlement(RaidResultOutcome::Extracted));
        return;
    }
    if (currentState == RaidSessionState::PlayerDead)
    {
        cancelRaidFreightUnlock();
        cancelRaidFreightBreach();
        if(developerRange_)static_cast<void>(settleAlphaRaid(RaidResultOutcome::PlayerDead));else static_cast<void>(requestRaidSettlement(RaidResultOutcome::PlayerDead));
        return;
    }
    const auto meleeId=equippedAsset(profile_,EquipmentSlotKind::QuickMelee);
    world_->configureMelee(currentMeleeDefinition(),currentMeleeUsable(),meleeId.value_or(0));
    prepareNoiseDecoyInput(input,rawInput);
    const bool toggleLight = updatePlayerLightGesture(input, deltaTime);
    if (tacticalDeviceWheelOpen_)
    {
        // A wheel opened on this frame already owns the controls. Keep the
        // aim anchor and physical trigger latch across the modal boundary.
        GameplayInput wheelInput;
        wheelInput.aimWorldPosition = input.aimWorldPosition;
        wheelInput.aimWorldBounds = input.aimWorldBounds;
        wheelInput.aimViewport = input.aimViewport;
        wheelInput.aimMotionDelta = Vec2{};
        wheelInput.allowWeaponOptics = false;
        wheelInput.firePhysicallyPressed = input.firePhysicallyPressed || input.firePressed;
        wheelInput.freezeObservationDirection = true;
        input = std::move(wheelInput);
        cancelPlayerControlIntent();
    }
    const bool meleeSuppressesThisFrame = prepareMeleeInput(input, deltaTime, world_->melee());
    if (state_ == GameSessionState::SettlementBlocked) return;
    if (input.inventoryOpen || input.sprint || input.firePressed ||
        input.fireJustPressed || input.reloadJustPressed ||
        input.healJustPressed || input.weaponSlotJustPressed.has_value() ||
        world_->player().isControlled())
    {
        weaponClearGesture_.reset();
    }

    weaponActionDelta = preparePlayerActionInput(input, deltaTime, meleeSuppressesThisFrame);
    if (state_ == GameSessionState::SettlementBlocked) return;
    const auto weapon = activeAlphaWeapon();

    GameplayInput simulationInput = input;
    const auto *medical = raidActionState_.active()
        ? std::get_if<MedicalRaidAction>(&*raidActionState_.active()) : nullptr;
    simulationInput.treatingFireSupport = medical && medical->fireSupportSpace;
    const bool usesFuel = raidFuelExtractionEnabled();
    simulationInput.conditionalExtractionEligible =
        !usesFuel && conditionalExtractionEligible();
    simulationInput.reloadJustPressed = false;
    simulationInput.healJustPressed = false;
    simulationInput.quitRaidJustPressed = false;
    int ammunitionPenetration{};
    int unarmoredDamageBonus{};
    std::optional<ItemDefinitionId> chamberedRound;
    std::optional<WeaponHandlingParameters> weaponHandling;
    if (weapon.has_value())
    {
        const AssetRecord *weaponAsset = profile_.assets.find(*weapon);
        if (weaponAsset != nullptr)
        {
            try
            {
                const ItemDefinition &definition =
                    publishedContentRegistry().item(weaponAsset->definitionId);
                if (definition.weaponUse.has_value())
                {
                    weaponHandling = deriveWeaponHandling(
                        effectiveWeaponUse(profile_, publishedContentRegistry(), weaponAsset->instanceId));
                }
                if (weaponAsset->chamberedRound)
                    chamberedRound = weaponAsset->chamberedRound->definitionId;
                const auto &ammunitionId =
                    chamberedRound ? chamberedRound
                                   : definition.compatibleAmmunitionDefinitionId;
                if (ammunitionId.has_value())
                {
                    const ItemDefinition &ammunition =
                        publishedContentRegistry().item(*ammunitionId);
                    if (ammunition.ammunitionUse.has_value())
                    {
                        ammunitionPenetration =
                            ammunition.ammunitionUse->penetration;
                        unarmoredDamageBonus =
                            ammunition.ammunitionUse->unarmoredDamageBonus;
                    }
                }
            }
            catch (...)
            {
            }
        }
    }
    world_->configureWeaponAmmunition(ammunitionPenetration, unarmoredDamageBonus);
    prepareWeaponTrigger(simulationInput, rawInput, weapon,
        !input.inventoryOpen && !input.freezeObservationDirection && !input.throwableModal &&
        !world_->player().isControlled() &&
        !fireSuppressedUntilRelease_ && !decoyFireSuppressedUntilRelease_ &&
        !playerThrowFlightActive());
    if (input.inventoryOpen || raidActionState_.active().has_value())
    {
        if (raidActionState_.active()) weaponTriggerGate_.cancelPending();
        simulationInput.fireJustPressed = false;
        simulationInput.firePressed = false;
        sprintFireIntentPending_ = false;
        sprintFireReadyRemaining_ = 0.0F;
    }
    if (!raidWorldInteractionAvailable(input.inventoryOpen))
    {
        simulationInput.interactJustPressed = false;
        simulationInput.interactPressed = false;
    }
    // Existing scene storage and loose items retain the same F priority.
    // Only query them around the new point, outside the enemy/vision hot path.
    simulationInput.credentialInvestigationAllowed =
        raidWorldInteractionAvailable(input.inventoryOpen) &&
        (!world_->credentialInvestigationInRange() ||
         (!nearbyRaidSceneContainer() && !nearbyRaidLoot()));
    if (fireSuppressedUntilRelease_)
    {
        if (rawInput.firePressed)
        {
            simulationInput.fireJustPressed = false;
            simulationInput.firePressed = false;
        }
        else
        {
            fireSuppressedUntilRelease_ = false;
        }
    }
    if (sprintSuppressedUntilRelease_)
    {
        if (rawInput.sprint)
        {
            simulationInput.sprint = false;
        }
        else
        {
            sprintSuppressedUntilRelease_ = false;
        }
    }

    preparePlayerCombatInput(simulationInput,input,deltaTime,weaponHandling);
    gateOpticInteraction(input, simulationInput, deltaTime);
    prepareRaidFreightUnlock(rawInput, input, simulationInput);
    prepareRaidFreightBreach(rawInput, input, simulationInput);

    std::optional<FireWeaponCommand> pendingFireCommand;
    std::optional<std::string> pendingFireTransaction;
    if (weapon.has_value() &&
        !raidActionState_.active().has_value() &&
        !input.inventoryOpen &&
        (simulationInput.fireJustPressed ||
         simulationInput.firePressed))
    {
        Pcg32 faultRandom{
            (profile_.pendingRaid ? profile_.pendingRaid->seed : 1ULL) ^ 0x776561706f6e2d66ULL,
            weaponFaultSequence_ + 0x6661756c742d726fULL};
        const FireWeaponCommand fireCommand{
            *weapon,
            faultRandom.bounded(10000U),
            faultRandom.next(), developerRange_ && input.developerInfiniteAmmo ? EmptyChamberPolicy::ChamberOnTrigger
                : EmptyChamberPolicy::RequireExplicitChamber};
        const WeaponAmmoPlan fire = queryFireWeapon(
            profile_,
            publishedContentRegistry(),
            fireCommand);
        if (fire.canCommit && (fire.result == WeaponAmmoResult::Fired ||
            (developerRange_ && input.developerInfiniteAmmo && fire.result == WeaponAmmoResult::Chambered)))
        {
            if (!input.developerInfiniteAmmo)
            {
                pendingFireTransaction.emplace(nextRaidTransaction("fire"));
                if (pendingFireTransaction->empty())
                {
                    weaponTriggerGate_.cancelUntilRelease();
                    simulationInput.fireJustPressed = simulationInput.firePressed = false;
                }
                else pendingFireCommand = fireCommand;
            }
        }
        else
        {
            weaponTriggerGate_.cancelUntilRelease();
            simulationInput.fireJustPressed = false;
            simulationInput.firePressed = false;
            if (fire.result == WeaponAmmoResult::Dry)
            {
                presentationEvents_.push_back(
                    GameSessionPresentationEvent::WeaponDryFire);
            }
        }
    }
    else if (!weapon.has_value())
    {
        simulationInput.fireJustPressed = false;
        simulationInput.firePressed = false;
    }

    world_->setRaidDaylight(worldClockProjection().timeOfDay == WorldTimeOfDay::Day);
    advancePlayerLights(toggleLight, input, deltaTime);
    const bool restorationActive =
        profile_.pendingRaid && profile_.pendingRaid->outpostRestoration.has_value();
    const bool siteClearanceActive =
        profile_.pendingRaid && profile_.pendingRaid->baseSiteClearance.has_value();
    const bool perimeterSweepActive =
        profile_.pendingRaid && profile_.pendingRaid->basePerimeterSweep.has_value();
    const bool interruptibleActionPortal = input.interactJustPressed && !input.inventoryOpen &&
        raidActionState_.active() &&
        (std::holds_alternative<ReloadRaidAction>(*raidActionState_.active()) ||
         std::holds_alternative<ChamberRaidAction>(*raidActionState_.active()) ||
         simulationInput.treatingFireSupport);
    GameplayWorld::RaidFuelSelector selectFuel;
    if (usesFuel)
    {
        selectFuel = [this](std::optional<AssetInstanceId> bound) {
            if (!bound) return findCarriedRaidFuel(profile_);
            return isCarriedRaidFuel(profile_, *bound) ? bound : std::nullopt;
        };
    }
    world_->update(simulationInput, deltaTime, [this]{return processGrenadeExplosion();},
        [this] {
            if (cancelActiveRaidAction()) return true;
            state_ = GameSessionState::SettlementBlocked;
            return false;
        }, interruptibleActionPortal, selectFuel);
    for (const auto &scavenger : world_->armedScavengers())
        if (scavenger.ammunitionChangedLastUpdate)
            static_cast<void>(syncRaidArmedScavengerAmmo(profile_, publishedContentRegistry(),
                scavenger.sourceEnemyId, scavenger.shotsFired, scavenger.spareMagazineInstalled));
    if (profile_.pendingRaid && (profile_.pendingRaid->fireSupport || !profile_.pendingRaid->squadMembers.empty()))
        static_cast<void>(recordSquadCondition(profile_));
    if(!world_->raidSession().isActive())world_->commitNoiseDecoy({});
    const bool meleeFrame=world_->melee().result().attempted;
    if(meleeFrame)
    {
        applyAlphaIncomingDamage();
        if(!commitPlayerMelee(*world_,profile_.currentHealth>0 && !world_->player().isControlled()))
        {state_=GameSessionState::SettlementBlocked;return;}
    }
    if (restorationActive && !outpostRestorationObjectiveSecured_ &&
        world_->aliveInitialEnemyCount() == 0U)
    {
        outpostRestorationObjectiveSecured_ = true;
    }
    if (siteClearanceActive && !baseSiteClearanceObjectiveSecured_ &&
        world_->aliveInitialEnemyCount() == 0U)
    {
        baseSiteClearanceObjectiveSecured_ = true;
    }
    if (perimeterSweepActive && !basePerimeterSweepObjectiveSecured_ &&
        world_->aliveInitialEnemyCount() == 0U)
    {
        basePerimeterSweepObjectiveSecured_ = true;
    }
    if (world_->shotFiredLastUpdate())
    {
        if (!input.developerInfiniteAmmo && !pendingFireCommand.has_value())
        {
            std::terminate();
        }
        if (pendingFireCommand.has_value())
        {
            const WeaponAmmoReceipt committed = executeFireWeapon(
                profile_,
                publishedContentRegistry(),
                *pendingFireCommand,
                CommandContext{
                    profile_.revision,
                    *pendingFireTransaction});
            if (!committed.succeeded ||
                committed.firedAmmunitionDefinitionId != chamberedRound ||
                (committed.result != WeaponAmmoResult::Fired &&
                 committed.result !=
                     WeaponAmmoResult::FiredAndMalfunctioned))
            {
                std::terminate();
            }
        }
        weaponTriggerGate_.acceptedShot();
        world_->emitPlayerNoise(kUnsuppressedGunshotNoiseRadius *
            world_->shotAcousticsLastUpdate().noiseRadiusMultiplier);
        if (!input.developerInfiniteAmmo)
        {
            ++weaponFaultSequence_;
        }
        const AssetRecord *currentWeapon = weapon.has_value()
            ? profile_.assets.find(*weapon)
            : nullptr;
        if (currentWeapon != nullptr &&
            currentWeapon->weaponMalfunction != WeaponMalfunctionType::None)
        {
            weaponClearGesture_.reset();
            persistenceMessage_ = "weapon malfunction";
            weaponTriggerGate_.cancelUntilRelease();
        }
    }

    if(!meleeFrame)applyAlphaIncomingDamage();
    if(state_==GameSessionState::SettlementBlocked || !processGrenadeExplosion())return;
    if(developerRange_) {
        for(const auto &fact:world_->trainingCorpseDeaths()) {
            BaseCorpseRecord corpse{{},playerGameplayContext().activity,fact.id,0,fact.center,fact.size};
            const auto id=baseCorpseIdentity(corpse);
            static_cast<void>(recordBaseCorpseDeath(profile_,publishedContentRegistry(),std::move(corpse),{profile_.revision,id}));
        }
        world_->acknowledgeTrainingCorpseDeaths();
    }
    const auto corpseDeaths = world_->pendingCorpseDeaths(); // Own values across Profile commits and queue erasure.
    for (const auto &fact : corpseDeaths)
        if (world_->grenadeExplodedLastUpdate()
            ? revealRaidCorpseInSimulation(profile_, publishedContentRegistry(), fact)
            : revealRaidCorpse(profile_, publishedContentRegistry(), fact))
            world_->acknowledgeCorpseDeath(fact.sourceEnemyId);
    for (const auto &scavenger : world_->armedScavengers())
    {
        if (!scavenger.alive || !scavenger.escapeReady)
            continue;
        const auto &enemies = world_->enemies();
        const auto actor = std::find_if(enemies.begin(), enemies.end(), [&](const auto &enemy) {
            return enemy.combatTargetId() == scavenger.id && !enemy.isDead();
        });
        if (actor == enemies.end())
            continue;
        const Vec2 center{actor->position().x + actor->size().x * 0.5F, actor->position().y + actor->size().y * 0.5F};
        if (sealRaidArmedScavengerEscape(profile_, publishedContentRegistry(), scavenger.sourceEnemyId, center))
            static_cast<void>(world_->confirmArmedScavengerEscape(scavenger.sourceEnemyId));
    }
    if (profile_.pendingRaid && profile_.pendingRaid->selfRecovery)
    {
        const auto &pursuit = profile_.pendingRaid->selfRecovery->pursuit;
        if (pursuit && !pursuit->deathPosition)
            if (const auto death = world_->lostWeaponCarrierDeath())
                static_cast<void>(revealRaidLostWeaponPursuitCorpse(
                    profile_, publishedContentRegistry(), *death));
    }
    if(world_->grenade().active()) {
        const auto pos=world_->player().position();const float half=world_->player().size()/2;
        const Vec2 center{pos.x+half,pos.y+half};
        const auto at=[&](const auto &point){return point && point->contains(center);};
        if((input.interactJustPressed && world_->raidSpacePortalInteractionInRange()) ||
           (world_->inOutdoorRaidSpace() && (world_->extractionPoint().contains(center) ||
             at(world_->emergencyExtractionPoint()) || at(world_->conditionalExtractionPoint()) ||
             at(world_->credentialExtractionPoint()))))
            persistenceMessage_="LIVE GRENADE | WAIT FOR EXPLOSION";
    }
    if (lastIncomingDamage_.has_value() &&
        lastIncomingDamage_->damageApplied > 0)
    {
        world_->cancelOrdinarySurvivorRescueInteraction();
    }
    else if (world_->ordinarySurvivorRescueReady())
    {
        static_cast<void>(requestOrdinarySurvivorRescue());
        if(profileUiCommitPending())return;
    }
    if (world_->takeNightRendezvousCommitRequest() && profile_.currentHealth > 0)
    {
        static_cast<void>(requestNightRendezvous());
        if (profileUiCommitPending()) return;
    }
    advanceAlphaMedicalStatus(deltaTime);
    if (world_->squadHealth(RaidSquadRole::Support).has_value()) advanceMedicTreatment(deltaTime);

    if (const auto fact = world_->pendingCredentialInvestigation())
    {
        if (world_->player().isDead() || world_->player().isControlled() ||
            (lastIncomingDamage_ && lastIncomingDamage_->damageApplied > 0))
        {
            world_->cancelCredentialInvestigationInteraction();
        }
        else
        {
            ProfileState candidate = profile_;
            const auto recorded = recordRaidCredentialInvestigation(
                candidate, publishedContentRegistry(), *fact);
            if (!recorded.valid ||
                !commitProfileCandidate(std::move(candidate), false))
            {
                persistenceMessage_ = recorded.message;
                state_ = GameSessionState::SettlementBlocked;
                return;
            }
            world_->acknowledgeCredentialInvestigation();
        }
    }

    if (profile_.pendingRaid && profile_.pendingRaid->selfRecovery.has_value() &&
        !profile_.pendingRaid->selfRecovery->opened &&
        !profile_.pendingRaid->selfRecovery->pursuit)
    {
        const bool canContinue = selfRecoveryCacheInRange() &&
            input.interactPressed && !input.inventoryOpen &&
            !raidActionState_.active().has_value() &&
            !world_->player().isControlled();
        if (canContinue && std::isfinite(deltaTime) && deltaTime > 0.0F)
        {
            selfRecoveryInteractionSeconds_ += deltaTime;
        }
        else
        {
            selfRecoveryInteractionSeconds_ = 0.0F;
        }
        const float duration = profile_.pendingRaid->selfRecovery
            ->interactionDurationSeconds;
        if (selfRecoveryInteractionSeconds_ >= duration)
        {
            ProfileState candidate = profile_;
            const auto currentObservation = world_->raidObservationKey();
            const InventoryReceipt opened = executeOpenRaidSelfRecovery(
                candidate,
                publishedContentRegistry(),
                CommandContext{
                    profile_.revision,
                    nextRaidTransaction("self-recovery-open")},
                &world_->raidObservation(), &currentObservation);
            if (opened.succeeded)
            {
                static_cast<void>(commitProfileCandidate(
                    std::move(candidate), false));
            }
            else
            {
                persistenceMessage_ = opened.message;
            }
            selfRecoveryInteractionSeconds_ = 0.0F;
        }
    }
    else
    {
        selfRecoveryInteractionSeconds_ = 0.0F;
    }

    if (world_->raidSession().state() == RaidSessionState::PlayerDead)
    {
        cancelRaidFreightUnlock();
        cancelRaidFreightBreach();
        if(developerRange_)static_cast<void>(settleAlphaRaid(RaidResultOutcome::PlayerDead));else static_cast<void>(requestRaidSettlement(RaidResultOutcome::PlayerDead));
        return;
    }
    if (world_->player().isControlled()) weaponTriggerGate_.cancelUntilRelease();
    if (world_->raidSession().state() == RaidSessionState::Extracted)
    {
        cancelRaidFreightUnlock();
        cancelRaidFreightBreach();
        if(developerRange_)static_cast<void>(settleAlphaRaid(RaidResultOutcome::Extracted));else static_cast<void>(requestRaidSettlement(RaidResultOutcome::Extracted));
        return;
    }

    advancePlayerAction(input, deltaTime, weaponActionDelta);
    if (state_ == GameSessionState::SettlementBlocked) return;

    synchronizeWeaponLight(); // A completed switch affects observation before this frame can interact.
    synchronizeNightVision();
    advanceRaidFreightUnlock(deltaTime);
    advanceRaidFreightBreach(deltaTime);
    if (input.interactJustPressed &&
        !world_->spaceTransitionedLastUpdate() &&
        !world_->raidSession().signalCalledLastUpdate() &&
        !world_->nightRendezvousConsumedInteraction() &&
        !raidActionState_.active().has_value() &&
        !world_->highRiskControlInteractionInRange() &&
        !(simulationInput.credentialInvestigationAllowed &&
          world_->credentialInvestigationInRange()) &&
        !world_->ordinarySurvivorRescueInteractionInRange())
    {
        if (!input.inventoryOpen && fieldClueCacheInRange())
        {
            static_cast<void>(searchFieldCache());
            return;
        }
        if (const auto loot = nearbyRaidLoot())
        {
            const bool recoveringPack = std::find(droppedRaidBackpackIds_.begin(),
                droppedRaidBackpackIds_.end(), *loot) != droppedRaidBackpackIds_.end();
            if (recoveringPack &&
                (!raidWorldInteractionAvailable(input.inventoryOpen) || world_->player().isControlled()))
                return;
            const auto currentObservation = world_->raidObservationKey();
            if (tryLearnHospitalFloorplan(*loot, input.inventoryOpen, currentObservation))
                return;
            auto reloadAccess = raidReloadAccess(currentObservation);
            if (recoveringPack)
                reloadAccess.activity = playerGameplayContext().activity;
            const InventoryReceipt receipt = pickupRaidLoot(
                profile_,
                publishedContentRegistry(),
                *loot,
                CommandContext{
                    profile_.revision,
                    nextRaidTransaction("pickup")},
                &world_->raidObservation(), &currentObservation, &reloadAccess);
            if (receipt.succeeded)
            {
                checkpointGunKnowledge();
                std::erase(droppedRaidMagazineIds_, *loot);
                if (recoveringPack)
                {
                    std::erase(droppedRaidBackpackIds_, *loot);
                    persistenceMessage_ = "BACKPACK RECOVERED";
                }
                presentationEvents_.push_back(
                    GameSessionPresentationEvent::LootPickedUp);
            }
            else
            {
                persistenceMessage_ = receipt.message;
            }
        }
    }
}

bool GameSession::advanceContinuousHealing(
    MedicalRaidAction &action,
    float deltaTime)
{
    if (action.effect != MedicalUseEffect::RestoreHealth ||
        !std::isfinite(deltaTime) || deltaTime <= 0.0F)
    {
        return true;
    }
    const float nextElapsed = std::min(
        action.durationSeconds,
        action.elapsedSeconds + deltaTime);
    const int targetHealing = static_cast<int>(std::floor(
        static_cast<float>(action.maximumHealing) *
        (nextElapsed / action.durationSeconds) + 0.0001F));
    const int requested = std::min(
        std::max(0, targetHealing - action.healedAmount),
        playerHealthLimit(profile_) - profile_.currentHealth);
    if (requested <= 0)
    {
        return true;
    }

    if (!action.chargeConsumed)
    {
        ProfileState candidate = profile_;
        candidate.currentHealth = profile_.currentHealth;
        if(candidate.basePlayerEffects && candidate.basePlayerEffects->medical)
            candidate.basePlayerEffects->medical->chargeConsumed=true;
        const MedicalUseReceipt consumed = beginContinuousHealing(
            candidate,
            publishedContentRegistry(),
            action.medicalAssetId,
            MedicalAccess::CarriedOnly,
            CommandContext{
                profile_.revision,
                nextRaidTransaction("medical-heal-start")});
        if (!consumed.succeeded ||
            !commitProfileCandidate(std::move(candidate), false))
        {
            persistenceMessage_ = consumed.message.empty()
                ? "medical charge could not be committed"
                : consumed.message;
            return false;
        }
        action.chargeConsumed = true;
    }

    ProfileState candidate = profile_;
    if (candidate.revision == std::numeric_limits<ProfileRevision>::max())
    {
        persistenceMessage_ = "continuous healing revision overflow";
        return false;
    }
    candidate.currentHealth = std::min(
        playerHealthLimit(candidate),
        profile_.currentHealth + requested);
    ++candidate.revision;
    const ProfileValidationResult validation = validateProfileState(
        candidate,
        publishedContentRegistry());
    if (!validation.valid ||
        !commitProfileCandidate(std::move(candidate), false))
    {
        persistenceMessage_ = validation.message.empty()
            ? "continuous healing could not be committed"
            : validation.message;
        return false;
    }
    const int restored = !alphaRaidActive_ || world_->restorePlayerHealth(requested) ? requested : 0;
    if (restored != requested)
    {
        persistenceMessage_ = "continuous healing world sync failed";
        return false;
    }
    action.healedAmount += restored;
    return true;
}

void GameSession::advanceAlphaMedicalStatus(float deltaTime)
{
    if (!std::isfinite(deltaTime) || deltaTime <= 0.0F ||
        (profile_.medicalStatus.bleeding == BleedingSeverity::None &&
         profile_.medicalStatus.painkillerRemainingMs == 0))
    {
        return;
    }
    medicalTickAccumulatorSeconds_ = std::min(
        1.0F,
        medicalTickAccumulatorSeconds_ + deltaTime);
    while (medicalTickAccumulatorSeconds_ >= 0.1F)
    {
        medicalTickAccumulatorSeconds_ -= 0.1F;
        ProfileState candidate = profile_;
        ++medicalRandomSequence_;
        Pcg32 random{
            (candidate.pendingRaid ? candidate.pendingRaid->seed : 1ULL) ^ medicalRandomSequence_,
            0x7061696e2d736372ULL};
        const MedicalAdvanceResult advanced = advanceMedicalStatus(
            candidate.medicalStatus,
            candidate.currentHealth,
            100,
            15000U + random.bounded(10001U));
        if (developerRange_ && candidate.currentHealth == 0)
        {
            static_cast<void>(world_->damagePlayer(world_->player().health()));
            state_ = GameSessionState::BetweenRaids;
            return;
        }
        if (candidate.medicalStatus == profile_.medicalStatus &&
            candidate.currentHealth == profile_.currentHealth)
        {
            continue;
        }
        if (candidate.revision == std::numeric_limits<ProfileRevision>::max())
        {
            state_ = GameSessionState::SettlementBlocked;
            persistenceMessage_ = "medical status revision overflow";
            return;
        }
        ++candidate.revision;
        if (!commitProfileCandidate(std::move(candidate), false))
        {
            state_ = GameSessionState::SettlementBlocked;
            return;
        }
        if (advanced.healthLost > 0 && alphaRaidActive_)
        {
            static_cast<void>(world_->damagePlayer(advanced.healthLost));
        }
        if (advanced.screamed)
        {
            if(alphaRaidActive_)world_->emitPlayerNoise(300.0F);
            else if(basePlayerWorld_)basePlayerWorld_->emitNoise(playerGameplayContext().playerCenter,300.0F);
        }
    }
}

void GameSession::applyAlphaIncomingDamage()
{
    for (const PlayerDamageObservation &observation :
         world_->takePlayerDamageObservations())
    {
        if (!world_->raidSession().isActive())
        {
            break;
        }

        // A disposable range has no persisted death state. Resolve lethal damage
        // through the same domain, then leave without manufacturing a Raid result.
        if (developerRange_)
        {
            const auto plan = queryIncomingDamage(profile_, publishedContentRegistry(),
                IncomingDamageCommand{observation.baseDamage, observation.region,
                    observation.penetration, observation.armorDamage, observation.weakPoint, {}});
            if (plan.canCommit && plan.resolution.damageApplied >= profile_.currentHealth)
            {
                lastIncomingDamage_ = plan.resolution;
                static_cast<void>(world_->damagePlayer(plan.resolution.damageApplied));
                state_ = GameSessionState::BetweenRaids;
                break;
            }
        }
        const auto &content = publishedContentRegistry();
        IncomingDamageCommand command{observation.baseDamage, observation.region,
            observation.penetration, observation.armorDamage, observation.weakPoint, {}};
        if (observation.attackType == EnemyAttackType::LowLunge)
        {
            // The new encounter does not consume the existing bleeding stream.
            const auto hit = queryIncomingDamage(profile_, content, command);
            if (profile_.pendingRaid && hit.canCommit &&
                eligibleForLegFracture(profile_, hit.resolution))
            {
                Pcg32 fractureRandom{profile_.pendingRaid->seed ^ (fractureRandomSequence_ + 1),
                    0x6672616374757265ULL};
                command.fractureRoll = fractureRandom.bounded(10000U);
            }
        }
        else
        {
            const std::uint64_t woundSequence = ++woundRandomSequence_;
            Pcg32 woundRandom{
                (profile_.pendingRaid ? profile_.pendingRaid->seed : 1ULL) ^ woundSequence,
                0x776f756e642d726fULL};
            command.wound = {observation.woundSource, woundRandom.bounded(10000U),
                15000U + woundRandom.bounded(10001U)};
        }
        ProfileState candidate = profile_;
        const IncomingDamageReceipt receipt = executeIncomingDamage(
            candidate, content, command,
            CommandContext{profile_.revision, nextRaidTransaction("incoming-damage")});
        if (!receipt.succeeded ||
            !commitProfileCandidate(std::move(candidate), false))
        {
            persistenceMessage_ = receipt.message.empty()
                ? "incoming damage could not be committed"
                : receipt.message;
            state_ = GameSessionState::SettlementBlocked;
            break;
        }

        if (command.fractureRoll && !receipt.idempotent)
            ++fractureRandomSequence_;
        lastIncomingDamage_ = receipt.resolution;

        static_cast<void>(world_->damagePlayer(
            receipt.resolution.damageApplied));
    }
}

bool GameSession::recordSquadCondition(ProfileState &profile)
{
    if (!world_ || !profile.pendingRaid) return false;
    for (const auto role : {RaidSquadRole::Fire, RaidSquadRole::Support, RaidSquadRole::Sniper})
    {
        const auto health = world_->squadHealth(role);
        if (!health) continue;
        if (const auto death = world_->squadDeathPosition(role))
        {
            if (!revealRaidSquadCorpseInSimulation(profile, publishedContentRegistry(), role, world_->squadSpaceId(role), *death))
                return false;
        }
        setRaidSquadHealthInSimulation(profile, role, *health);
    }
    return true;
}

bool GameSession::prepareRaidSettlementCandidate(RaidResultOutcome outcome,ProfileState &candidate)
{
    if (!profile_.pendingRaid.has_value())
    {
        return false;
    }
    candidate = profile_;
    if ((candidate.pendingRaid->fireSupport || !candidate.pendingRaid->squadMembers.empty()) && !recordSquadCondition(candidate))
    {
        persistenceMessage_ = "FIRE SUPPORT DEATH COULD NOT BE RECORDED";
        state_ = GameSessionState::SettlementBlocked;
        return false;
    }
    // Extraction resolves held magazines in the SAME durability candidate.
    // Failed/active-quit loss goes directly through Held -> Retained in the
    // lifecycle transaction; normal cancellation would wrongly drop assets.
    if (outcome == RaidResultOutcome::Extracted)
    {
        const auto *active = raidActionState_.activeMutable();
        if (const auto *reload = active ? std::get_if<ReloadRaidAction>(active) : nullptr;
            reload && reload->nextStage != 0U)
        {
            const auto key = world_->raidObservationKey();
            const auto drop = raidMagazineDrop();
            const auto cancelled = executeRaidReloadCancel(candidate, publishedContentRegistry(),
                {reload->plan.binding, reload->plan.newSource, drop, drop},
                {candidate.revision, reload->plan.binding.actionId + "/cancel"}, raidReloadAccess(key));
            if (!cancelled.succeeded)
            {
                persistenceMessage_ = cancelled.message;
                state_ = GameSessionState::SettlementBlocked;
                return false;
            }
        }
    }
    candidate.currentHealth = std::max(1, world_->player().health());
    if (candidate.pendingRaid->outpostRestoration.has_value())
    {
        candidate.pendingRaid->outpostRestoration->objectiveSecured =
            outpostRestorationObjectiveSecured_;
    }
    if (candidate.pendingRaid->baseSiteClearance.has_value())
    {
        candidate.pendingRaid->baseSiteClearance->objectiveSecured =
            baseSiteClearanceObjectiveSecured_;
    }
    if (candidate.pendingRaid->basePerimeterSweep.has_value())
    {
        candidate.pendingRaid->basePerimeterSweep->objectiveSecured =
            basePerimeterSweepObjectiveSecured_;
    }
    std::optional<RaidFuelExtractionCompletion> fuelCompletion;
    if (outcome == RaidResultOutcome::Extracted &&
        world_->raidSession().extractionRoute() == RaidExtractionRoute::Fuel)
    {
        const auto fuel = world_->completedFuelExtractionAsset();
        if (!fuel)
        {
            persistenceMessage_ = "FUEL EXTRACTION PAYMENT UNAVAILABLE";
            state_ = GameSessionState::SettlementBlocked;
            return false;
        }
        fuelCompletion = RaidFuelExtractionCompletion{candidate.pendingRaid->raidId, *fuel};
    }
    const RaidSettlementReceipt receipt = settlePendingRaid(
        candidate,
        publishedContentRegistry(),
        candidate.pendingRaid->settlementId,
        outcome,
        fuelCompletion);
    if (!receipt.succeeded)
    {
        persistenceMessage_ = receipt.message;
        state_ = GameSessionState::SettlementBlocked;
        return false;
    }
    return true;
}

bool GameSession::settleAlphaRaid(RaidResultOutcome outcome)
{
    if(developerRange_){state_=GameSessionState::BetweenRaids;return true;}
    ProfileState candidate;if(!prepareRaidSettlementCandidate(outcome,candidate))return false;
    if(!commitProfileCandidate(std::move(candidate))){state_=GameSessionState::SettlementBlocked;return false;}
    auto prepared=std::make_shared<PreparedPlayerTransition>();prepared->kind=PreparedPlayerTransition::Kind::RaidSettlement;
    completePreparedPlayerTransition(prepared);return true;
}

RaidIntelligencePurchaseReceipt GameSession::purchaseRaidIntelligence(
    const RaidIntelligencePurchaseCommand &command,
    std::string transactionId)
{
    ProfileState candidate = profile_;
    RaidIntelligencePurchaseReceipt receipt =
        executeRaidIntelligencePurchase(
            candidate,
            publishedContentRegistry(),
            command,
            CommandContext{profile_.revision, std::move(transactionId)});
    if (!receipt.succeeded)
    {
        persistenceMessage_ = receipt.message;
        return receipt;
    }
    if (!commitProfileCandidate(std::move(candidate)))
    {
        return RaidIntelligencePurchaseReceipt{
            false,
            false,
            DomainErrorCode::InvalidProfile,
            persistenceMessage_,
            profile_.revision};
    }
    return receipt;
}

RaidInteriorIntelligencePurchaseReceipt
GameSession::purchaseRaidInteriorIntelligence(
    const RaidInteriorIntelligencePurchaseCommand &command,
    std::string transactionId)
{
    ProfileState candidate = profile_;
    RaidInteriorIntelligencePurchaseReceipt receipt =
        executeRaidInteriorIntelligencePurchase(
            candidate,
            publishedContentRegistry(),
            command,
            CommandContext{profile_.revision, std::move(transactionId)});
    if (!receipt.succeeded)
    {
        persistenceMessage_ = receipt.message;
        return receipt;
    }
    if (!commitProfileCandidate(std::move(candidate)))
    {
        return RaidInteriorIntelligencePurchaseReceipt{
            false,
            false,
            DomainErrorCode::InvalidProfile,
            persistenceMessage_,
            profile_.revision,
            0U};
    }
    return receipt;
}

bool GameSession::prepareSurvivorRescueCandidate(
    ProfileState &raidCandidate, ProfileState &recoveryCandidate, bool nightRendezvous)
{
    if (!alphaRaidActive_ || !activeRaidRecoveryProfile_ || !profile_.pendingRaid)
        return false;
    const auto &pending = *profile_.pendingRaid;
    const auto &selected = nightRendezvous ? pending.nightRendezvous : pending.rescue;
    if (!selected || selected->secured ||
        (nightRendezvous ? !world_->nightRendezvousReady() : !world_->ordinarySurvivorRescueReady()))
        return false;

    const RaidRescueSnapshot &rescue = *selected;
    const auto cancelInteraction = [&]
    {
        if (!nightRendezvous)
            world_->cancelOrdinarySurvivorRescueInteraction();
    };
    const OrdinarySurvivorAdmissionCommand command{
        rescue.definitionId,
        rescue.ordinaryResidentCount,
        rescue.injuredResidentCount};
    raidCandidate = profile_;
    recoveryCandidate = *activeRaidRecoveryProfile_;
    const auto &replacement = pending.fireSupportReplacementSource;
    const bool replacementRescue = !nightRendezvous && replacement.has_value();
    const auto admit = [&](ProfileState &candidate, std::string transactionId) {
        if (!nightRendezvous && pending.specialistRescue)
            return executeRaidSpecialistAdmission(candidate, publishedContentRegistry(), *pending.specialistRescue,
                {candidate.revision, raidSquadSourceId(pending.settlementId, *pending.specialistRescue) + ":admission"}, &pending);
        if (replacementRescue)
            return executeRaidFireSupportReplacementAdmission(candidate, publishedContentRegistry(),
                *replacement, {candidate.revision, raidFireSupportReplacementTransactionId(*replacement)});
        return executeOrdinarySurvivorAdmission(candidate, publishedContentRegistry(),
            command, {candidate.revision, std::move(transactionId)});
    };
    const OrdinarySurvivorAdmissionReceipt recoveryReceipt =
        admit(recoveryCandidate, "rescue-checkpoint:" + std::string{rescue.definitionId.value()});
    if (!recoveryReceipt.succeeded)
    {
        persistenceMessage_ = recoveryReceipt.message;
        cancelInteraction();
        return false;
    }
    auto &marked = nightRendezvous
        ? raidCandidate.pendingRaid->nightRendezvous : raidCandidate.pendingRaid->rescue;
    if (!replacementRescue && (nightRendezvous || !pending.specialistRescue)) marked->secured = true;
    const OrdinarySurvivorAdmissionReceipt raidReceipt =
        admit(raidCandidate, nextRaidTransaction("rescue"));
    if (!raidReceipt.succeeded)
    {
        persistenceMessage_ = raidReceipt.message;
        cancelInteraction();
        return false;
    }
    const ProfileValidationResult validation = validateProfileState(
        raidCandidate,
        publishedContentRegistry());
    if (!validation.valid)
    {
        persistenceMessage_ = validation.message;
        cancelInteraction();
        return false;
    }

    return true;
}

bool GameSession::secureOrdinarySurvivorRescue()
{
    ProfileState raidCandidate,recoveryCandidate;
    if(!prepareSurvivorRescueCandidate(raidCandidate,recoveryCandidate,false))return false;
    if(saveRepository_) {
        const auto saved=saveRepository_->save(recoveryCandidate,publishedContentRegistry().contentVersion());
        if(!saved.succeeded){persistenceMessage_=saved.message;world_->cancelOrdinarySurvivorRescueInteraction();return false;}
        persistenceMessage_=saved.message;
    }
    profile_=std::move(raidCandidate);
    auto prepared=std::make_shared<PreparedPlayerTransition>();prepared->kind=PreparedPlayerTransition::Kind::Rescue;
    prepared->raidRecoveryProfile=std::move(recoveryCandidate);completePreparedPlayerTransition(prepared);return true;
}

std::string GameSession::nextRaidTransaction(std::string_view prefix)
{
    const std::string owner = profile_.pendingRaid.has_value()
        ? profile_.pendingRaid->raidId
        : profile_.activeBaseDefense.has_value()
        ? profile_.activeBaseDefense->eventId
        : profile_.profileId;
    const std::string stem = std::string{prefix} + ":" + owner + ":";
    while (raidCommandSequence_ != std::numeric_limits<std::uint64_t>::max())
    {
        const std::string transaction = stem + std::to_string(++raidCommandSequence_);
        if (profile_.committedTransactions.contains(transaction)) continue;
        if (prefix == "reload-action")
        {
            // A reload commits stage children, rather than its parent ID.
            const std::string family = transaction + "/";
            const auto child = profile_.committedTransactions.lower_bound(family);
            if (child != profile_.committedTransactions.end() && child->starts_with(family)) continue;
        }
        return transaction;
    }
    persistenceMessage_ = "TRANSACTION IDS EXHAUSTED";
    return {};
}

const char *gameSessionStateName(
    GameSessionState state) noexcept
{
    switch (state)
    {
    case GameSessionState::InRaid:
        return "InRaid";
    case GameSessionState::SettlementBlocked:
        return "SettlementBlocked";
    case GameSessionState::BetweenRaids:
        return "BetweenRaids";
    }

    return "Unknown";
}
