#include "home_perimeter_domain.h"
#include "game_session.h"
#include "home_town_progress.h"
#include "base_world.h"
#include "base_emergency_power_domain.h"
#include "raid_fire_support_domain.h"
#include "raid_squad_domain.h"
#include "weapon_ammo_domain.h"
#include <algorithm>
#include <limits>
#include <stdexcept>
#include <utility>

namespace {
FireSupportConfig npcWeaponConfig(const ProfileState &profile, AssetInstanceId weaponId,
                                  const ItemDefinitionId &ammunitionId)
{
    const auto &content = publishedContentRegistry();
    const auto weapon = effectiveWeaponUse(profile, content, weaponId);
    const auto &ammunition = content.item(ammunitionId).ammunitionUse.value();
    return {weapon.baseDamage, weapon.logicalBallisticSpeed, ammunition.penetration,
            900.0F * weapon.acoustics.noiseRadiusMultiplier};
}

bool hasCommittedRaidResult(const ProfileState &profile)
{
    return !profile.pendingRaid && profile.lastRaidResult &&
        profile.lastRaidResult->outcome!=RaidResultOutcome::AbnormalQuit &&
        profile.committedSettlements.contains(profile.lastRaidResult->settlementId);
}
}

bool GameSession::prepareDailyOutingEndCandidate(ProfileState &candidate,BaseWorld &baseWorld,bool rescued)
{
    const auto &content=publishedContentRegistry();
    const RegionalBaseSiteDefinitionId site{baseWorld.siteDefinitionId()};
    if(alphaRaidActive_ || candidate.pendingRaid || candidate.activeBaseDefense ||
       !candidate.homeFounding.established) {persistenceMessage_="DAILY OUTING UNAVAILABLE";return false;}
    if(!homePerimeterOutingActive(candidate,site)) {
        if(!rescued){persistenceMessage_="DAILY RETURN REQUIRES ITS ACTIVE OUTING";return false;}
        const auto begun=beginHomePerimeterOuting(candidate,site,
            {candidate.revision,nextRaidTransaction("home-perimeter-outing")});
        if(!begun.succeeded){persistenceMessage_=begun.message;return false;}
    }
    const auto result=completeHomePerimeterOuting(candidate,rescued,
        {candidate.revision,nextRaidTransaction(rescued?"home-perimeter-rescue":"home-perimeter-return")});
    if(!result.succeeded){persistenceMessage_=result.message;return false;}
    if(rescued) {
        const auto key=baseWorld.observationKey();
        const auto recovered=recoverBaseReloadInCandidate(candidate,content,raidReloadAccess(key));
        if(!recovered.succeeded){persistenceMessage_=recovered.message;return false;}
        if(candidate.basePlayerEffects)candidate.basePlayerEffects->medical.reset();
    }
    static_cast<void>(synchronizeBaseWorkThrough(candidate, content, result.minutesApplied));
    static_cast<void>(applyRecoveryTaskThrough(candidate));
    if(!captureBasePlayerEffects(candidate))return false;
    if(rescued && candidate.basePlayerEffects) {
        auto &effects=*candidate.basePlayerEffects;
        effects.medical.reset();effects.playerPosition=baseWorld.medicalRespawnPosition();
        effects.controlRemainingSeconds=effects.impactSlowRemainingSeconds=0;
        effects.dailyDamageProtectionSeconds=.25F;
    }
    if (rescued || baseWorld.playerSafetyZone() == HomeRegionSafetyZone::SafeCore)
        static_cast<void>(tryStartAutomaticResidentTreatment(candidate, content));
    const auto valid=validateProfileState(candidate,content);
    if(!valid.valid){persistenceMessage_=valid.message;return false;}
    return true;
}

bool GameSession::prepareBaseBoundaryInCandidate(ProfileState &candidate,bool requireFinishedThrowables,bool allowOwnedUiOperation)
{
    if(profileUiCommitPending() && !allowOwnedUiOperation){persistenceMessage_="WAIT FOR THE ACTIVE SAVE";return false;}
    if(inventoryPersistencePending()) {
        persistenceMessage_="WAIT FOR THE ACTIVE SAVE";return false;
    }
    if(!basePlayerWorld_ || alphaRaidActive_ || candidate.pendingRaid)return true;
    if(requireFinishedThrowables && (basePlayerWorld_->grenade().active() ||
        basePlayerWorld_->noiseDecoy().flight() || basePlayerWorld_->noiseDecoy().source())) {
        persistenceMessage_="WAIT FOR ACTIVE THROWABLE EFFECT";return false;
    }
    if(!captureBasePlayerEffects(candidate))return false;
    if(candidate.baseReloadRecovery) {
        const auto key=basePlayerWorld_->observationKey();
        const auto receipt=recoverBaseReloadInCandidate(candidate,publishedContentRegistry(),raidReloadAccess(key));
        if(!receipt.succeeded){persistenceMessage_=receipt.message;return false;}
    }
    if(candidate.basePlayerEffects)candidate.basePlayerEffects->medical.reset();
    const auto validation=validateProfileState(candidate,publishedContentRegistry());
    if(!validation.valid){persistenceMessage_=validation.message;return false;}
    return true;
}

void GameSession::completeProfileUiCommand(const ProfileUiCommandResult &result)
{
    const auto &facts=result.facts;
    if(facts.medicalCompleted)presentationEvents_.push_back(GameSessionPresentationEvent::MedicalCompleted);
    if(facts.resetWorldClockAccumulator){pendingWorldSeconds_=0;worldClockCheckpointElapsedSeconds_=0;}
    if(facts.clearWeaponOverrides)developerWeaponOverrides_.clear();
    if(facts.resetWeaponConfiguration){configuredWeaponAssetId_.reset();configuredBaseWeaponAssetId_.reset();}
    if(facts.releaseWeaponTrigger)cancelPlayerControlIntent();
    if(facts.weaponMagazineRemoved)presentationEvents_.push_back(GameSessionPresentationEvent::WeaponMagazineRemoved);
    if(facts.weaponMagazineInserted)presentationEvents_.push_back(GameSessionPresentationEvent::WeaponMagazineInserted);
    if(facts.weaponChambered)presentationEvents_.push_back(GameSessionPresentationEvent::WeaponChambered);
    if(facts.restCompletion)recordBaseCompletionEvents(facts.restCompletion->construction,
        facts.restCompletion->manufacturing,facts.restCompletion->residentTreatment,false);
    // Tutorial/state changes were prepared in the private candidate. Geometry
    // refresh is owned by GameFlow after it consumes the durable completion.
}

std::shared_ptr<PreparedPlayerTransition> GameSession::prepareAlphaDeployment(
    const AlphaDeployRequest &request,ProfileState &candidate,ProfileState &recoveryProfile,
    const RaidDeploymentProgressCallback &progress)
{
    const auto seed=request.seed;auto mapDefinitionId=request.mapDefinitionId;
    const auto intelligence=request.intelligence;auto selfRecoveryRecordId=request.selfRecoveryRecordId;
    auto outpostRestorationId=request.outpostRestorationId;auto baseSiteClearanceId=request.baseSiteClearanceId;
    auto basePerimeterSweepId=request.basePerimeterSweepId;
    if (!homeTownExpeditionReady(profile_)) {
        persistenceMessage_="远征需先选址、带粮回家并清通东口";
        return {};
    }
    if (alphaRaidActive_ || profile_.pendingRaid.has_value() || baseDefenseActive() || seed == 0 ||
        mapDefinitionId.value().empty())
    {
        return {};
    }
    const std::size_t number = profile_.committedSettlements.size() + 1U;
    recoveryProfile = profile_;
    if (!prepareBaseBoundaryInCandidate(recoveryProfile,true)) return {};
    if (recoveryProfile.basePlayerEffects)
        recoveryProfile.basePlayerEffects->thrownIllumination = {};
    // Reopening after a committed result may skip its result-screen button.
    // A second deployment acknowledges that guide in the same clean Base
    // checkpoint as deployment; rejection or save failure commits neither.
    if (!recoveryProfile.homeFounding.hintsDismissed &&
        hasCommittedRaidResult(recoveryProfile))
    {
        if (recoveryProfile.revision == std::numeric_limits<ProfileRevision>::max()) return {};
        recoveryProfile.homeFounding.hintsDismissed = true;
        recoveryProfile.tutorial = TutorialProgress::Complete;
        ++recoveryProfile.revision;
    }
    candidate = recoveryProfile;
    const std::string ordinal = std::to_string(number);
    const std::string raidPrefix = candidate.profileId + "-raid-" + ordinal;
    const std::string settlementPrefix = candidate.profileId + "-settlement-" + ordinal;
    std::string raidId = raidPrefix;
    std::string settlementId = settlementPrefix;
    // Restoring a pending save returns the kit but retains its transaction journal.
    // A new attempt needs a fresh identity even though the displayed raid number is unchanged.
    for (std::size_t attempt = 1; candidate.committedTransactions.contains("deploy:" + raidId) ||
         candidate.committedSettlements.contains(settlementId); ++attempt)
    {
        const auto suffix = "-attempt-" + std::to_string(attempt);
        raidId = raidPrefix + suffix;
        settlementId = settlementPrefix + suffix;
    }
    reportRaidDeploymentProgress(
        progress, 0.08F, RaidDeploymentProgressStage::Validating);
    const DeployReceipt receipt = executeDeploy(
        candidate,
        publishedContentRegistry(),
        DeployCommand{
            raidId,
            settlementId,
            seed,
            std::move(mapDefinitionId),
            intelligence,
            std::move(selfRecoveryRecordId),
            std::move(outpostRestorationId),
            std::move(baseSiteClearanceId),
            std::move(basePerimeterSweepId),
            request.fireSupport, request.squad, request.specialistRescue},
        CommandContext{
            recoveryProfile.revision,
            "deploy:" + raidId},
        progress);
    if (!receipt.succeeded || !candidate.pendingRaid.has_value())
    {
        persistenceMessage_ = receipt.message;
        return {};
    }

    std::unique_ptr<GameplayWorld> candidateWorld;
    try
    {
        reportRaidDeploymentProgress(
            progress, 0.82F, RaidDeploymentProgressStage::BuildingWorld);
        const PendingRaidSnapshot &snapshot = *candidate.pendingRaid;
        const auto *pursuit = snapshot.selfRecovery && snapshot.selfRecovery->pursuit
            ? &*snapshot.selfRecovery->pursuit : nullptr;
        std::vector<EnemySpawn> enemies;
        enemies.reserve(snapshot.enemies.size());
        for (const RaidEnemySnapshot &enemy : snapshot.enemies)
        {
            if (enemy.spaceId != outdoorRaidSpaceId())
            {
                continue;
            }
            const auto group = std::find_if(
                snapshot.encounterGroups.begin(),
                snapshot.encounterGroups.end(),
                [&](const RaidEncounterGroupSnapshot &candidate)
                {
                    return candidate.instanceId ==
                        enemy.encounterGroupInstanceId;
                });
            EnemySpawn spawn{
                enemy.position,
                enemy.size,
                enemy.maximumHealth};
            spawn.torsoArmor = enemy.torsoArmor;
            spawn.variant = enemy.variant;
            spawn.sourceEnemyId = enemy.sourceEnemyId;
            const auto scavenger = std::find_if(snapshot.armedScavengers.begin(), snapshot.armedScavengers.end(),
                [&](const auto &entry) { return entry.sourceEnemyId == enemy.sourceEnemyId; });
            if (scavenger != snapshot.armedScavengers.end())
            {
                if (scavenger->escaped)
                    continue;
                const auto *pistol = candidate.assets.find(scavenger->pistolAssetId);
                const auto installed = installedMagazine(candidate, scavenger->pistolAssetId);
                if (!pistol || !installed || (*installed != scavenger->firstMagazineId && *installed != scavenger->secondMagazineId))
                    throw std::invalid_argument("invalid armed scavenger loadout");
                const bool reloaded = *installed == scavenger->secondMagazineId;
                const int loaded = static_cast<int>(magazineRoundCount(candidate, *installed)) +
                    (pistol->chamberedRound ? 1 : 0);
                const int spare = reloaded ? 0 : static_cast<int>(magazineRoundCount(candidate, scavenger->secondMagazineId));
                spawn.armedScavenger = RaidArmedScavengerConfig{
                    npcWeaponConfig(candidate, scavenger->pistolAssetId, ItemDefinitionId{"item.ammunition.9mm_basic"}),
                    loaded, spare, reloaded, scavenger->retreatPoint};
            }
            if (group != snapshot.encounterGroups.end())
            {
                spawn.encounterGroupInstanceId = group->instanceId;
                spawn.encounterKind = group->kind;
                spawn.encounterHome = group->homePosition;
                spawn.patrolPoints = group->patrolPoints;
                spawn.ambushActivationDistance = group->activationDistance;
            }
            if (pursuit && enemy.position.x == pursuit->carrierSpawn.x &&
                enemy.position.y == pursuit->carrierSpawn.y)
            {
                spawn.lostWeaponCarrier = true;
                spawn.encounterKind = RaidEncounterKind::Patrol;
                spawn.encounterHome = {enemy.position.x + enemy.size.x * 0.5F,
                                       enemy.position.y + enemy.size.y * 0.5F};
                spawn.patrolPoints.assign(pursuit->patrolPoints.begin(), pursuit->patrolPoints.end());
            }
            enemies.push_back(std::move(spawn));
        }
        const MapDefinition &map =
            publishedContentRegistry().map(snapshot.mapDefinitionId);
        std::vector<BallisticBlocker> blockers;
        blockers.reserve(snapshot.spatialLayout.ballisticBlockers.size());
        for (std::size_t index = 0;
             index < snapshot.spatialLayout.ballisticBlockers.size();
             ++index)
        {
            const ContentRect &definition =
                snapshot.spatialLayout.ballisticBlockers[index];
            blockers.push_back(BallisticBlocker{
                static_cast<BallisticBlockerId>(index + 1U),
                Rect{definition.position, definition.size}});
        }
        std::vector<EnemySpawn> pressureSpawns;
        if (snapshot.highRiskCrisis.has_value())
        {
            pressureSpawns.reserve(
                snapshot.highRiskCrisis->pressureSpawns.size());
            for (const RaidHighRiskPressureSpawnSnapshot &spawn :
                 snapshot.highRiskCrisis->pressureSpawns)
            {
                pressureSpawns.push_back(EnemySpawn{
                    spawn.position, spawn.size, spawn.maximumHealth});
            }
        }
        else
        {
            pressureSpawns.reserve(map.highRisk.pressureSpawns.size());
            for (std::size_t index{};
                 index < map.highRisk.pressureSpawns.size(); ++index)
            {
                const EnemySpawnDefinition &spawn =
                    map.highRisk.pressureSpawns[index];
                const RaidAnchorPlacementSnapshot *placement =
                    findRaidAnchorPlacement(
                        snapshot.spatialLayout,
                        raidIndexedAnchorId("pressure", index));
                pressureSpawns.push_back(EnemySpawn{
                    placement != nullptr
                        ? placement->bounds.position
                        : spawn.position,
                    spawn.size,
                    spawn.maximumHealth});
            }
        }

        const auto frozenRegion = [&](std::string_view id,
                                      ContentRect fallback)
        {
            const RaidAnchorPlacementSnapshot *placement =
                findRaidAnchorPlacement(snapshot.spatialLayout, id);
            return placement != nullptr ? placement->bounds : fallback;
        };

        RaidWorldConfig worldConfig;
        if (snapshot.fireSupport)
            worldConfig.fireSupport = npcWeaponConfig(candidate, snapshot.fireSupport->rifle.assetId,
                                                      kRaidFireSupportAmmunitionId);
        worldConfig.squadInitialHealth[0] = snapshot.fireSupportHealth;
        for (const auto &member : snapshot.squadMembers)
        {
            const auto slot = static_cast<std::size_t>(member.role);
            worldConfig.squadWeapons.at(slot) = npcWeaponConfig(candidate, member.weapon.assetId,
                member.role == RaidSquadRole::Support ? kRaidSquadSupportAmmoId : kRaidSquadSniperAmmoId);
            worldConfig.squadInitialHealth.at(slot) = member.health;
        }
        const bool ordinaryToolsEnabled = !snapshot.selfRecovery && !snapshot.outpostRestoration &&
            !snapshot.baseSiteClearance && !snapshot.basePerimeterSweep;
        worldConfig.noiseDecoyEnabled = pursuit || ordinaryToolsEnabled;
        worldConfig.grenadeEnabled = ordinaryToolsEnabled;
        if (pursuit)
            worldConfig.lostWeaponPursuitFallback = pursuit->fallbackSearchPosition;
        worldConfig.freightBreachEnabled = snapshot.freightBreachEnabled;
        worldConfig.lightConeObservationEnabled =
            candidate.pendingRaid->mapDefinitionId == MapDefinitionId{"map.raid.frontier_exchange"} ||
            candidate.pendingRaid->mapDefinitionId == MapDefinitionId{"map.raid.hospital_district"};
        worldConfig.worldSize = map.worldSize;
        worldConfig.playerSpawn = snapshot.playerSpawn;
        worldConfig.extractionPoint = snapshot.extractionPoint;
        worldConfig.initialEnemies = std::move(enemies);
        worldConfig.playerMaximumHealth = playerHealthLimit(candidate);
        worldConfig.playerCurrentHealth = candidate.currentHealth;
        worldConfig.deferPlayerDamageResolution = true;
        worldConfig.ballisticBlockers = std::move(blockers);
        worldConfig.outdoorLayout = snapshot.spatialLayout;
        if (ordinaryToolsEnabled && !snapshot.specialistRescue &&
            snapshot.mapDefinitionId ==
                MapDefinitionId{"map.raid.frontier_exchange"})
        {
            std::vector<Vec2> initialThreats;
            initialThreats.reserve(worldConfig.initialEnemies.size());
            for (const auto &enemy : worldConfig.initialEnemies)
                initialThreats.push_back({enemy.position.x + enemy.size.x * 0.5F,
                    enemy.position.y + enemy.size.y * 0.5F});
            worldConfig.urbanWildlifeHabitats = chooseRaidUrbanWildlifeHabitats(
                snapshot.seed, map.walkableBounds, snapshot.playerSpawn, snapshot.extractionPoint,
                snapshot.spatialLayout, map.proceduralOutdoor.columns, map.proceduralOutdoor.rows,
                initialThreats);
        }
        worldConfig.volatileBarrels = snapshot.volatileBarrels;
        worldConfig.outdoorColumns = map.proceduralOutdoor.columns;
        worldConfig.outdoorRows = map.proceduralOutdoor.rows;
        worldConfig.outdoorChunkSizeCells =
            map.proceduralOutdoor.chunkSizeCells;
        worldConfig.interiors.reserve(snapshot.interiors.size());
        for (const RaidInteriorSnapshot &interior : snapshot.interiors)
        {
            RaidInteriorWorldConfig runtime;
            runtime.id = interior.id;
            runtime.displayName = interior.displayName;
            runtime.layoutKnown = interior.layoutKnown;
            runtime.worldSize = interior.worldSize;
            runtime.exteriorEntrance = interior.exteriorEntrance;
            runtime.exteriorReturn = interior.exteriorReturn;
            runtime.interiorSpawn = interior.interiorSpawn;
            runtime.interiorExit = interior.interiorExit;
            runtime.ballisticBlockers.reserve(
                interior.ballisticBlockers.size());
            const auto authoredRoom = std::ranges::find(map.interiors, interior.id, &RaidInteriorDefinition::id);
            for (std::size_t index{}; index < interior.ballisticBlockers.size(); ++index)
            {
                const auto &bounds = interior.ballisticBlockers[index];
                auto material = SceneImpactMaterial::Default;
                if (authoredRoom != map.interiors.end()) {
                    const auto authored = std::ranges::find(authoredRoom->ballisticBlockers,
                        bounds, &BallisticBlockerDefinition::bounds);
                    if (authored != authoredRoom->ballisticBlockers.end()) {
                        if (authored->id == "freight_upper_rack" || authored->id == "freight_lower_rack")
                            material = SceneImpactMaterial::MetalRack;
                        else if (authored->id == "freight_east_pallets")
                            material = SceneImpactMaterial::WoodPallet;
                    }
                }
                runtime.ballisticBlockers.push_back({static_cast<BallisticBlockerId>(index + 1U),
                    {bounds.position,bounds.size},material});
            }
            for (const RaidEnemySnapshot &enemy : snapshot.enemies)
            {
                if (enemy.spaceId == interior.id)
                {
                    runtime.initialEnemies.push_back(EnemySpawn{
                        enemy.position,
                        enemy.size,
                        enemy.maximumHealth});
                    runtime.initialEnemies.back().torsoArmor = enemy.torsoArmor;
                    runtime.initialEnemies.back().variant = enemy.variant;
                }
            }
            worldConfig.interiors.push_back(std::move(runtime));
        }
        worldConfig.normalExtractionDurationSeconds =
            map.raidRules.extractionDurationSeconds;
        worldConfig.credentialExtraction = snapshot.credentialExtraction;
        worldConfig.intelligence = snapshot.intelligence;
        if (snapshot.fieldIntelligenceTrade)
            worldConfig.fieldIntelligenceContact = snapshot.fieldIntelligenceTrade->position;
        if (snapshot.rescue.has_value() && !snapshot.rescue->secured)
        {
            worldConfig.rescue = RaidWorldConfig::OrdinarySurvivorRescue{
                snapshot.rescue->transferPoint,
                snapshot.rescue->interactionDurationSeconds,
                snapshot.rescue->escortStart};
        }
        if (snapshot.nightRendezvous && !snapshot.nightRendezvous->secured)
            worldConfig.nightRendezvous = snapshot.nightRendezvous->transferPoint;
        worldConfig.nightRendezvousUnavailable = ordinaryToolsEnabled &&
            map.nightRendezvous && !snapshot.nightRendezvous && candidate.nightRendezvousUnlocked &&
            !candidate.committedRescues.contains(map.nightRendezvous->id) &&
            raidNightRendezvousWindowOpen(projectWorldClock(candidate.worldClock));
        const RaidHighRiskCrisisSnapshot *crisis =
            snapshot.highRiskCrisis.has_value()
            ? &*snapshot.highRiskCrisis
            : nullptr;
        if (crisis)
            worldConfig.roadBlockade = crisis->roadBlockade;
        worldConfig.highRisk = HighRiskWorldConfig{
            map.highRisk.enabled,
            map.highRisk.regularPhaseDurationSeconds,
            frozenRegion(kRaidAnchorEmergencyExtraction,
                         map.highRisk.emergencyExtractionPoint),
            map.highRisk.emergencyExtractionDurationSeconds,
            crisis != nullptr
                ? crisis->initialWaveDelaySeconds
                : map.highRisk.initialWaveDelaySeconds,
            crisis != nullptr
                ? crisis->waveIntervalSeconds
                : map.highRisk.waveIntervalSeconds,
            crisis != nullptr ? crisis->waveSize : map.highRisk.waveSize,
            crisis != nullptr
                ? crisis->activeEnemyCap
                : map.highRisk.activeEnemyCap,
            std::move(pressureSpawns),
            frozenRegion(kRaidAnchorHighRiskControl,
                         map.highRisk.activationControlPoint),
            map.highRisk.activationDurationSeconds,
            crisis != nullptr
                ? crisis->focusArea
                : frozenRegion(kRaidAnchorAdvancedResource,
                               map.highRisk.advancedResourceArea),
            snapshot.seed,
            frozenRegion(kRaidAnchorConditionalExtraction,
                         map.highRisk.conditionalExtractionPoint),
            map.highRisk.conditionalExtractionDurationSeconds,
            map.highRisk.conditionalExtractionMaximumWeightGrams,
            snapshot.fuelExtractionLootAssetId.has_value()};
        if (map.highRisk.enabled)
        {
            worldConfig.tacticalObjectives.push_back(
                RaidTacticalObjective{
                    RaidTacticalObjectiveKind::HighRiskControl,
                    frozenRegion(
                        kRaidAnchorHighRiskControl,
                        map.highRisk.activationControlPoint),
                    RaidTacticalObjectiveVisibility::Explored});
        }
        if (snapshot.rescue.has_value() && !snapshot.rescue->secured)
        {
            worldConfig.tacticalObjectives.push_back(
                RaidTacticalObjective{
                    RaidTacticalObjectiveKind::Rescue,
                    snapshot.rescue->transferPoint,
                    RaidTacticalObjectiveVisibility::Briefed});
        }
        if (snapshot.selfRecovery && !pursuit)
        {
            constexpr Vec2 markerSize{96.0F, 96.0F};
            const Vec2 cache = snapshot.selfRecovery->cachePosition;
            const ContentRect marker{
                {std::clamp(
                     cache.x - markerSize.x * 0.5F,
                     0.0F,
                     map.worldSize.x - markerSize.x),
                 std::clamp(
                     cache.y - markerSize.y * 0.5F,
                     0.0F,
                     map.worldSize.y - markerSize.y)},
                markerSize};
            worldConfig.tacticalObjectives.push_back(
                RaidTacticalObjective{
                    RaidTacticalObjectiveKind::SelfRecovery,
                    marker,
                    RaidTacticalObjectiveVisibility::Briefed});
        }
        candidateWorld =
            std::make_unique<GameplayWorld>(std::move(worldConfig));
    }
    catch (const std::exception &error)
    {
        persistenceMessage_ = error.what();
        return {};
    }
    auto prepared=std::make_shared<PreparedPlayerTransition>();
    prepared->kind=PreparedPlayerTransition::Kind::Deploy;
    prepared->world=std::move(candidateWorld);prepared->raidRecoveryProfile=recoveryProfile;prepared->raidNumber=number;
    return prepared;
}

ProfileUiSubmission GameSession::requestDeployAlpha(const AlphaDeployRequest &request,
    const RaidDeploymentProgressCallback &progress)
{
    if(profileUiCommitPending() || inventoryPersistencePending())
        return {0,false,false,DomainErrorCode::IllegalDestination,"WAIT FOR THE ACTIVE SAVE"};
    ProfileState candidate,recovery;
    auto prepared=prepareAlphaDeployment(request,candidate,recovery,progress);
    if(!prepared)return {0,false,false,DomainErrorCode::IllegalDestination,persistenceMessage_.empty()?"DEPLOYMENT IS NOT AVAILABLE":persistenceMessage_};
    prepared->requirePhysicalRelease=true;
    reportRaidDeploymentProgress(progress,.93F,RaidDeploymentProgressStage::SavingProfile);
    return enqueuePreparedProfileUi(std::move(candidate),std::move(recovery),ProfileUiCompletionKind::Deploy,std::nullopt,std::move(prepared));
}

ProfileUiSubmission GameSession::requestRaidSettlement(RaidResultOutcome outcome)
{
    if(profileUiCommitPending() || developerRange_)return {0,false,false,DomainErrorCode::IllegalDestination,"A PLAYER TRANSITION IS ALREADY ACTIVE"};
    ProfileState candidate;
    if(!prepareRaidSettlementCandidate(outcome,candidate))return {0,false,false,DomainErrorCode::IllegalDestination,persistenceMessage_};
    auto prepared=std::make_shared<PreparedPlayerTransition>();prepared->kind=PreparedPlayerTransition::Kind::RaidSettlement;
    return enqueuePreparedProfileUi(std::move(candidate),std::nullopt,ProfileUiCompletionKind::RaidSettlement,std::nullopt,std::move(prepared));
}

ProfileUiSubmission GameSession::requestActiveQuitAlphaRaid()
{
    if(!alphaRaidActive_)return {0,false,false,DomainErrorCode::IllegalDestination,"NO ACTIVE RAID"};
    return requestRaidSettlement(RaidResultOutcome::ActiveQuit);
}

ProfileUiSubmission GameSession::requestOrdinarySurvivorRescue()
{
    if(profileUiCommitPending())return {0,false,false,DomainErrorCode::IllegalDestination,"A PLAYER TRANSITION IS ALREADY ACTIVE"};
    ProfileState live,recovery;
    if(!prepareSurvivorRescueCandidate(live,recovery,false))return {0,false,false,DomainErrorCode::IllegalDestination,persistenceMessage_};
    auto prepared=std::make_shared<PreparedPlayerTransition>();prepared->kind=PreparedPlayerTransition::Kind::Rescue;
    prepared->raidRecoveryProfile=recovery;
    return enqueuePreparedProfileUi(std::move(live),std::move(recovery),ProfileUiCompletionKind::Rescue,std::nullopt,std::move(prepared));
}

ProfileUiSubmission GameSession::requestNightRendezvous()
{
    if (profileUiCommitPending())
        return {0, false, false, DomainErrorCode::IllegalDestination, "A PLAYER TRANSITION IS ALREADY ACTIVE"};
    ProfileState live;
    ProfileState recovery;
    if (!prepareSurvivorRescueCandidate(live, recovery, true))
        return {0, false, false, DomainErrorCode::IllegalDestination, persistenceMessage_};
    auto prepared = std::make_shared<PreparedPlayerTransition>();
    prepared->kind = PreparedPlayerTransition::Kind::NightRendezvous;
    prepared->raidRecoveryProfile = recovery;
    return enqueuePreparedProfileUi(std::move(live), std::move(recovery),
        ProfileUiCompletionKind::Rescue, std::nullopt, std::move(prepared));
}

bool GameSession::tryLearnHospitalFloorplan(
    AssetInstanceId assetId, bool inventoryOpen, const RaidObservationKey &observation)
{
    const auto *asset = profile_.assets.find(assetId);
    if (!asset || asset->definitionId != kHospitalFloorplanItemId ||
        !profile_.pendingRaid || profile_.pendingRaid->mapDefinitionId != kHospitalFloorplanMapId ||
        world_->activeRaidSpaceId() != kHospitalFloorplanSpaceId ||
        profile_.raidInteriorIntelligence.knows(kHospitalFloorplanSpaceId))
        return false;

    if (!raidWorldInteractionAvailable(inventoryOpen) || world_->player().isControlled())
        return true;
    if (!activeRaidRecoveryProfile_ ||
        activeRaidRecoveryProfile_->revision == std::numeric_limits<ProfileRevision>::max())
    {
        persistenceMessage_ = "Save protection is waiting for retry";
        return true;
    }

    ProfileState live = profile_;
    const auto interior = std::find_if(live.pendingRaid->interiors.begin(),
        live.pendingRaid->interiors.end(), [](const RaidInteriorSnapshot &snapshot) {
            return snapshot.id == kHospitalFloorplanSpaceId;
        });
    if (interior == live.pendingRaid->interiors.end())
        return true;

    // Inventory validates the same candidate that will publish the learned layout.
    // The frozen loot validator ties the floorplan to the reception slot.
    live.raidInteriorIntelligence.knownLayouts.insert(kHospitalFloorplanSpaceId);
    interior->layoutKnown = true;
    const auto &content = publishedContentRegistry();
    const auto receipt = pickupRaidLoot(live, content, assetId,
        {profile_.revision, nextRaidTransaction("pickup")},
        &world_->raidObservation(), &observation);
    if (!receipt.succeeded)
    {
        persistenceMessage_ = receipt.message;
        return true;
    }

    // Checkpoint only permanent knowledge onto the pre-Raid recovery state.
    // All live loot, health and time remain subject to normal Raid settlement.
    ProfileState recovery = *activeRaidRecoveryProfile_;
    recovery.raidInteriorIntelligence.knownLayouts.insert(kHospitalFloorplanSpaceId);
    ++recovery.revision;
    auto prepared = std::make_shared<PreparedPlayerTransition>();
    prepared->kind = PreparedPlayerTransition::Kind::HospitalFloorplan;
    prepared->raidRecoveryProfile = recovery;
    const auto submitted = enqueuePreparedProfileUi(std::move(live), std::move(recovery),
        ProfileUiCompletionKind::HospitalFloorplan, std::nullopt, std::move(prepared));
    if (!submitted.accepted)
        persistenceMessage_ = submitted.message;
    return true;
}

void GameSession::completePreparedPlayerTransition(const std::shared_ptr<PreparedPlayerTransition> &prepared)
{
    if(!prepared)return;
    if(prepared->kind==PreparedPlayerTransition::Kind::Deploy) {
    freightUnlock_ = {};
    raidSearch_.reset();
    freightBreach_ = {};
    if (basePlayerWorld_)
        basePlayerWorld_->commitThrownIllumination({});
    world_=std::move(prepared->world);
    world_->setRaidDaylight(worldClockProjection().timeOfDay == WorldTimeOfDay::Day);
    activeRaidRecoveryProfile_ = std::move(prepared->raidRecoveryProfile);
    deferredRaidBasePresentationEvents_.clear();
    settlement_ = RaidSettlement{};
    state_ = GameSessionState::InRaid;
    raidNumber_ = prepared->raidNumber;
    alphaRaidActive_ = true;
    recoveredAbandonedRaid_ = false;
    medicTreatment_.reset();
    medicSearchDelay_ = 0;
    raidActionState_.cancel();
    weaponTriggerGate_.reset();
    droppedRaidMagazineIds_.clear();
    droppedRaidBackpackIds_.clear();
    medicalTickAccumulatorSeconds_ = 0.0F;
    medicalRandomSequence_ = 0;
    woundRandomSequence_ = 0;
    fractureRandomSequence_ = 0;
    weaponFaultSequence_ = 0;
    raidElapsedSeconds_ = 0.0F;
    selfRecoveryInteractionSeconds_ = 0.0F;
    outpostRestorationObjectiveSecured_ = false;
    baseSiteClearanceObjectiveSecured_ = false;
    basePerimeterSweepObjectiveSecured_ = false;
    weaponClearGesture_.reset();
    fireSuppressedUntilRelease_ = false;
    sprintSuppressedUntilRelease_ = false;
    sprintFireIntentPending_ = false;
    sprintFireReadyRemaining_ = 0.0F;
    activeWeaponSlot_ = EquipmentSlotKind::PrimaryWeapon;
    configuredWeaponAssetId_.reset();
    nightVisionBindingRevision_.reset();
    cancelWeaponLightInput();
    synchronizeActiveAlphaWeapon();
    synchronizeNightVision();
    if(prepared->requirePhysicalRelease)cancelPlayerControlIntent();
    } else if(prepared->kind==PreparedPlayerTransition::Kind::RaidSettlement) {
    freightUnlock_ = {};
    raidSearch_.reset();
    freightBreach_ = {};
    cancelWeaponLightInput();
    world_->commitNoiseDecoy({});
    world_->commitGrenade({});
    world_->commitThrownIllumination({});
    world_->commitSmoke({});
    world_->commitFireZone({});
    world_->commitProximityAlarms({});
    decoyFireSuppressedUntilRelease_=false;
    raidActionState_.cancel();
    weaponTriggerGate_.reset();
    droppedRaidMagazineIds_.clear();
    droppedRaidBackpackIds_.clear();
    weaponClearGesture_.reset();
    raidElapsedSeconds_ = 0.0F;
    selfRecoveryInteractionSeconds_ = 0.0F;
    outpostRestorationObjectiveSecured_ = false;
    baseSiteClearanceObjectiveSecured_ = false;
    basePerimeterSweepObjectiveSecured_ = false;
    medicalTickAccumulatorSeconds_ = 0.0F;
    fireSuppressedUntilRelease_ = false;
    sprintSuppressedUntilRelease_ = false;
    sprintFireIntentPending_ = false;
    sprintFireReadyRemaining_ = 0.0F;
    activeWeaponSlot_ = EquipmentSlotKind::PrimaryWeapon;
    configuredWeaponAssetId_.reset();
    activeRaidRecoveryProfile_.reset();
    alphaRaidActive_ = false;
    publishDeferredRaidBasePresentationEvents();
    state_ = GameSessionState::BetweenRaids;
    } else if (prepared->kind == PreparedPlayerTransition::Kind::Rescue ||
               prepared->kind == PreparedPlayerTransition::Kind::NightRendezvous) {
        activeRaidRecoveryProfile_ = std::move(prepared->raidRecoveryProfile);
        if (prepared->kind == PreparedPlayerTransition::Kind::NightRendezvous)
            world_->confirmNightRendezvous();
        else
            world_->confirmOrdinarySurvivorRescue();
        presentationEvents_.push_back(GameSessionPresentationEvent::RescueSecured);
    } else if (prepared->kind == PreparedPlayerTransition::Kind::HospitalFloorplan) {
        activeRaidRecoveryProfile_ = std::move(prepared->raidRecoveryProfile);
        world_->confirmRaidInteriorLayout(kHospitalFloorplanSpaceId);
        presentationEvents_.push_back(GameSessionPresentationEvent::LootPickedUp);
    } else if(prepared->kind==PreparedPlayerTransition::Kind::DefenseStart) {
        raidActionState_.cancel();cancelPlayerControlIntent();
        if(basePlayerWorld_ && !restoreBaseDefenseRuntime(*basePlayerWorld_))baseDefenseSaveBlocked_=true;
    } else if(prepared->kind==PreparedPlayerTransition::Kind::TimedBaseCompletion) {
        pendingWorldSeconds_=prepared->pendingWorldSeconds;
        recordBaseCompletionEvents(prepared->construction,prepared->manufacturing,prepared->residentTreatment,false);
    } else if(prepared->kind==PreparedPlayerTransition::Kind::BaseSnapshot || prepared->kind==PreparedPlayerTransition::Kind::DailyEnd) {
        if(prepared->warningAccumulatorSeconds)baseSiegeWarningSecondAccumulator_=*prepared->warningAccumulatorSeconds;
        if(basePlayerWorld_ && prepared->restorePerimeterSite) {
            basePlayerWorld_->configureHomePerimeter(nullptr);
            const auto site=profile_.homePerimeter.sites.find(*prepared->restorePerimeterSite);
            if(site!=profile_.homePerimeter.sites.end())basePlayerWorld_->configureHomePerimeter(&site->second);
        }
        if(prepared->rescued && basePlayerWorld_) {
            raidActionState_.cancel();cancelPlayerControlIntent();basePlayerWorld_->resetAtMedicalPoint();
            if(profile_.basePlayerEffects) {
                static_cast<void>(basePlayerWorld_->restorePlayerBody(
                    profile_.basePlayerEffects->playerPosition,profile_.basePlayerEffects->facingDirection,0,0));
                basePlayerWorld_->perimeterDamageProtectionRemainingSeconds_=
                    profile_.basePlayerEffects->dailyDamageProtectionSeconds;
            }
        }
        if(prepared->resumeBaseFrame) {
            finishBasePlayerFrame(prepared->resumeInput,prepared->resumeDelta,prepared->resumeWeaponActionDelta);
            finishBaseDailyFrame();
        }
    }
}
