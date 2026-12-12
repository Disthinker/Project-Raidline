#include "gameplay_world.h"
#include "gameplay_world_geometry.h"
#include "developer_test_range.h"
#include "profile_state.h"
#include "raid_camera.h"
#include "enemy_attack_contact.h"
#include "navigation_refresh_selection.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <exception>
#include <limits>
#include <stdexcept>
#include <utility>
#include "collision.h"
#include "content_registry.h"
#include "hit_resolution.h"
#include "raid_space_query.h"

using namespace raidline::world_detail;

void GameplayWorld::update(
    const GameplayInput &input,
    float deltaTime,
    const std::function<bool()> &commitGrenade,
    const std::function<bool()> &beforeSpaceTransition,
    bool portalInteractionRequested,
    const RaidFuelSelector &selectFuel)
{
    spaceTransitionedLastUpdate_ = false;
    alarmTriggeredLastUpdate_ = false;
    if (alarmAlertSeconds_ > 0 && std::isfinite(deltaTime) && deltaTime > 0)
        alarmAlertSeconds_ = std::max(0.0F, alarmAlertSeconds_ - deltaTime);
    nightRendezvousConsumedInteraction_ = false;
    nightRendezvousSignaledLastUpdate_ = false;
    grenadeExplodedLastUpdate_=false;
    explosionPresentation_.clear();
    if(std::isfinite(deltaTime) && deltaTime>0)grenadeFlashSeconds_=std::max(0.0F,grenadeFlashSeconds_-deltaTime);
    if(grenadeFlashSeconds_<=0)lastGrenadeExplosion_.reset();
    enemyObservationCache_.clear(); // Bound to this simulation frame; never retain removed actors.
    enemyObservationIndexReady_ = false;
    scavengerShotEvents_.clear();
    for (auto &view : scavengerViews_) view.ammunitionChangedLastUpdate = false;
    shooting_.beginFrame(deltaTime);
    melee_.beginFrame(deltaTime);
    enemiesAlertedLastUpdate_ = 0U;
    navigationQueriesLastUpdate_ = 0U;
    simulationWorkloadLastUpdate_ = RaidSimulationWorkload{};
    if (squadPresent_)
        for (std::size_t i{}; i < squad_.size(); ++i)
            if (squad_[i]) squad_[i]->beginFrame(i == 0 && input.treatingFireSupport, i == 1 && medicWorking_);
    if (!raidSession_.isActive())
    {
        melee_.cancelHeavyCharge();
        noiseDecoy_.clear();
        grenade_.clear();
        thrownIllumination_.clear();
        smoke_ = {};
        refreshSmokeSight();
        fireZones_ = {};
        frameFireIntervalCount_ = 0;
        playerFireExposure_ = 0;
        ++fireExposureGeneration_;
        pendingFireTicks_.clear();
        proximityAlarms_ = {};
        alarmAlertSeconds_ = 0;
        localNoiseInvestigations_.clear();
        return;
    }

    if (hasPendingFireDamage() && commitGrenade && (!commitGrenade() || !raidSession_.isActive()))
        return;
    const bool controlsSuppressedAtFrameStart =
        player_.isControlled();

    // Capture the swept segment before the throwable runtimes advance: a
    // projectile can land this frame and no longer have a flight afterwards.
    std::array<std::pair<Vec2, Vec2>, 5> wildlifeThrows;
    std::size_t wildlifeThrowCount{};
    if (urbanWildlife_.active() && inOutdoorRaidSpace())
    {
        const auto sample = [&](const auto &landing, double elapsed) {
            if (landing.space != activeRaidSpaceId()) return;
            const auto pointAt = [&](double time) {
                const float t = static_cast<float>(std::clamp(time / landing.use.flightSeconds, 0.0, 1.0));
                return Vec2{std::lerp(landing.origin.x, landing.point.x, t),
                    std::lerp(landing.origin.y, landing.point.y, t)};
            };
            wildlifeThrows[wildlifeThrowCount++] = {pointAt(elapsed), pointAt(elapsed + deltaTime)};
        };
        if (const auto &flight = grenade_.flight()) sample(flight->landing, flight->elapsed);
        if (const auto &flight = noiseDecoy_.flight()) sample(flight->landing, flight->elapsed);
        if (const auto &flight = thrownIllumination_.flight()) sample(flight->landing, flight->elapsed);
        if (const auto &flight = smoke_.flight()) sample(*flight, flight->elapsed);
        if (const auto &flight = fireZones_.flight()) sample(*flight, flight->elapsed);
    }
    const Vec2 playerPositionBeforeMovement = player_.position();
    player_.update(
        input,
        deltaTime,
        worldWidth(),
        worldHeight(),
        Player::FacingSource::ResolvedAim);
    const Vec2 requestedPlayerPosition = player_.position();

    const Vec2 resolvedPlayerPosition = resolveMovementAgainstBlockers(
        playerPositionBeforeMovement,
        Vec2{player_.size(), player_.size()},
        requestedPlayerPosition,
        activeBlockerIndex(),
        blockerQueryScratch_,
        &simulationWorkloadLastUpdate_.movementBlockersExamined);
    static_cast<void>(player_.setPosition(resolvedPlayerPosition));

    if (smoke_.flight() || !smoke_.clouds().empty())
    {
        smoke_.advance(deltaTime);
        refreshSmokeSight();
    }
    const bool exploredOutdoor = inOutdoorRaidSpace();
    const Vec2 explorationCenter = playerCenter(player_);
    if (exploredOutdoor)
    {
        tacticalMap_.revealAround(explorationCenter);
        if (fieldIntelligenceContact_ && !tacticalMap_.discoveredFieldIntelligenceContact())
        {
            if (const auto contact = visibleFieldIntelligenceContact())
                tacticalMap_.discoverFieldIntelligenceContact(*contact);
        }
    }
    if (portalInteractionRequested)
    {
        GameplayInput portalInput = input;
        portalInput.interactJustPressed = true;
        spaceTransitionedLastUpdate_ = tryTransitionRaidSpace(portalInput, beforeSpaceTransition);
    }
    else
        spaceTransitionedLastUpdate_ = tryTransitionRaidSpace(input, beforeSpaceTransition);

    if (spaceTransitionedLastUpdate_ && !smoke_.clouds().empty())
        refreshSmokeSight();

    const Vec2 centerAfterMovement = playerCenter(player_);
    if (fireZones_.flight() || !fireZones_.zones().empty() || frameFireIntervalCount_)
    {
        const float half = player_.size() * 0.5F;
        advanceFireZones(deltaTime, {playerPositionBeforeMovement.x + half, playerPositionBeforeMovement.y + half},
            centerAfterMovement, spaceTransitionedLastUpdate_);
    }
    GameplayInput aimInput = input;
    aimInput.allowWeaponOptics = input.allowWeaponOptics && !controlsSuppressedAtFrameStart;
    const bool freezeObservation = input.freezeObservationDirection || input.inventoryOpen;
    if (freezeObservation && !observationDirectionFrozen_)
        observationDirection_ = weaponAimDirection();
    observationDirectionFrozen_ = freezeObservation;
    shooting_.updateAim(
        aimInput,
        centerAfterMovement,
        player_.facingDirection(),
        activeWorldSize(),
        deltaTime,
        !spaceTransitionedLastUpdate_);
    static_cast<void>(player_.faceDirection(shooting_.aimDirection()));
    if (!observationDirectionFrozen_) observationDirection_ = weaponAimDirection();
    updateObservationLight(deltaTime);
    if (thrownIllumination_.active() || thrownIllumination_.expiredLastAdvance())
    {
        thrownIllumination_.advance(deltaTime);
        updateThrownIlluminationGlare(deltaTime);
    }

    // 撤离使用移动后的 Player 逻辑中心，而不是更大的渲染精灵。
    const float highRiskTimeBeforeUpdate =
        raidSession_.highRiskTimeElapsed();
    const bool playerInEmergencyExtraction =
        inOutdoorRaidSpace() &&
        emergencyExtractionPoint_.has_value() &&
        emergencyExtractionPoint_->contains(playerCenter(player_));
    const bool usesFuel = raidSession_.usesFuelExtraction();
    const bool playerInConditionalZone =
        inOutdoorRaidSpace() &&
        conditionalExtractionPoint_.has_value() &&
        (usesFuel || input.conditionalExtractionEligible) &&
        conditionalExtractionPoint_->contains(playerCenter(player_));
    std::optional<AssetInstanceId> eligibleFuel;
    if (usesFuel && playerInConditionalZone &&
        raidSession_.conditionalExtractionOpen() && input.extractionEligible &&
        !grenade_.active() && !controlsSuppressedAtFrameStart &&
        !player_.isControlled() && !input.inventoryOpen && !input.throwableModal &&
        !input.freezeObservationDirection && !spaceTransitionedLastUpdate_ && selectFuel)
    {
        // An interrupted countdown cannot switch to a different fuel can.
        eligibleFuel = selectFuel(fuelExtractionAsset_);
    }
    const bool playerInConditionalExtraction =
        playerInConditionalZone && (!usesFuel || eligibleFuel.has_value());
    const bool wasCallingSignal =
        raidSession_.extractionRoute() == RaidExtractionRoute::EmergencySignal;
    const bool playerInCredentialExtraction =
        !grenade_.active() && input.extractionEligible && inOutdoorRaidSpace() &&
        !controlsSuppressedAtFrameStart && !player_.isControlled() &&
        !input.inventoryOpen && !input.throwableModal &&
        !input.freezeObservationDirection && !spaceTransitionedLastUpdate_ &&
        credentialExtractionUnlocked() && credentialExtractionPoint_ &&
        credentialExtractionPoint_->contains(playerCenter(player_));
    if (std::isfinite(deltaTime) && deltaTime > 0.0F)
    {
        signalInterruptedSeconds_ = std::max(0.0F, signalInterruptedSeconds_ - deltaTime);
    }
    // A control that expires during Player::update must still interrupt this call.
    if (controlsSuppressedAtFrameStart)
        static_cast<void>(raidSession_.interruptSignalExtraction());
    raidSession_.update(
        deltaTime,
        !grenade_.active() && input.extractionEligible && inOutdoorRaidSpace() &&
            !player_.isControlled() && extractionPoint_.contains(
                playerCenter(player_)),
        !grenade_.active() && input.extractionEligible && !player_.isControlled() &&
            playerInEmergencyExtraction,
        !grenade_.active() && input.extractionEligible && !player_.isControlled() &&
            playerInConditionalExtraction,
        input.interactJustPressed && !controlsSuppressedAtFrameStart &&
            !spaceTransitionedLastUpdate_ && canCallSignalExtraction(input),
        playerInCredentialExtraction);
    if (usesFuel)
    {
        fuelExtractionAsset_ = raidSession_.extractionRoute() == RaidExtractionRoute::Fuel
            ? eligibleFuel : std::nullopt;
    }
    if (wasCallingSignal && raidSession_.isActive() &&
        raidSession_.extractionRoute() != RaidExtractionRoute::EmergencySignal)
    {
        signalInterruptedSeconds_ = 3.0F;
    }
    if (raidSession_.signalCalledLastUpdate())
    {
        signalInterruptedSeconds_ = 0.0F;
        // One local stimulus per accepted call. Unlike gunshot group alerts,
        // this must not recruit remote members or inactive interior spaces.
        constexpr float signalNoiseRadius = 1200.0F;
        for (Enemy &enemy : activeEnemies())
        {
            if (!enemy.isDead() && distanceSquared(enemyCenter(enemy), centerAfterMovement) <=
                signalNoiseRadius * signalNoiseRadius)
            {
                enemy.hearTarget(centerAfterMovement);
            }
        }
    }
    updateHighRiskActivation(input, deltaTime, centerAfterMovement);
    updateOrdinarySurvivorRescue(input, deltaTime, centerAfterMovement);
    if (raidSession_.phase() == RaidPhase::HighRisk)
    {
        highRiskActivationElapsedSeconds_ = highRiskActivationDurationSeconds_;
    }

    // 终局形成后，本帧不再产生拾取、射击、敌人或命中结果。
    if (!raidSession_.isActive())
    {
        melee_.cancelHeavyCharge();
        thrownIllumination_.clear();
        proximityAlarms_ = {};
        alarmAlertSeconds_ = 0;
        return;
    }

    const float highRiskDeltaTime =
        std::max(0.0F, raidSession_.highRiskTimeElapsed() - highRiskTimeBeforeUpdate);
    if (roadBlockade_)
        updateRoadBlockade(highRiskDeltaTime);
    updateHighRiskPressure(highRiskDeltaTime);

    updateNoiseDecoy(deltaTime);
    updateLocalNoiseInvestigations(deltaTime);
    if(grenadeEnabled_)grenade_.advance(activeRaidSpaceId(),deltaTime);
    // Service-owned Profile damage joins this one immediate simulation event.
    // The callback is never retained by a world/copy. Retire blast victims
    // before taking actor references or permitting their AI/contact this frame.
    if(hasPendingRaidExplosion() && commitGrenade && !commitGrenade())return;
    if(!raidSession_.isActive())return;

    std::array<RaidFireSupportRuntime *, 3> activeSquad{};
    std::size_t memberCount{};
    if (squadPresent_)
        for (std::size_t i{}; i < squad_.size(); ++i)
            if (squad_[i] && squadInteriors_[i] == activeInteriorIndex_)
                activeSquad[memberCount++] = &*squad_[i];
    const auto members = std::span{activeSquad}.first(memberCount);
    RaidCompanionRuntime *escort = hospitalEscortActor_ && inOutdoorRaidSpace() && !ordinarySurvivorRescueSecured_ &&
        hospitalEscortOrder_ != HospitalEscortState::AwaitingContact ? &*hospitalEscortActor_ : nullptr;
    const bool activeScavengers = !scavengerViews_.empty() && !activeInteriorIndex_;
    const bool enemiesAdvanced = developerImpactTarget_ || (memberCount || escort
        ? (activeScavengers ? advanceRaidEnemies<true, true>(deltaTime, members, escort)
                            : advanceRaidEnemies<true>(deltaTime, members, escort))
        : (activeScavengers ? advanceRaidEnemies<false, true>(deltaTime, {})
                            : advanceRaidEnemies<false>(deltaTime, {})));
    if (!enemiesAdvanced)
        return;
    if (hasPendingFireDamage() && commitGrenade && !commitGrenade()) return;
    if (!raidSession_.isActive()) return;

    const bool controlsSuppressed =
        controlsSuppressedAtFrameStart ||
        player_.isControlled();
    if (escort && ordinarySurvivorRescueElapsedSeconds_ > 0.0F &&
        (controlsSuppressed || !hospitalEscortAtHandoff() || hospitalEscortThreatened()))
        ordinarySurvivorRescueElapsedSeconds_ = 0.0F;

    if (nightRendezvous_)
        updateNightRendezvous(input, deltaTime, controlsSuppressed);

    if (!spaceTransitionedLastUpdate_ && !controlsSuppressed &&
        !raidSession_.signalCalledLastUpdate() && input.interactJustPressed &&
        !nightRendezvousConsumedInteraction_ && !(escort && ordinarySurvivorRescueInteractionInRange()) &&
        !(input.credentialInvestigationAllowed && credentialInvestigationInRange()))
    {
        tryPickupOne();
    }

    auto &activeEnemySet = activeEnemies();
    const auto &activeBlockerSet = activeBallisticBlockers();
    const WorldShootingAdvance shootingAdvance = shooting_.advanceShots(
        input,
        deltaTime,
        playerCenter(player_),
        player_.size(),
        player_.isMoving(),
        controlsSuppressed,
        activeWorldSize(),
        activeEnemySet,
        activeBlockerSet, inOutdoorRaidSpace() ? std::span<const BallisticBlocker>{intactBarrelTargets_}
                                              : std::span<const BallisticBlocker>{}, isAlphaRaidWorld());

    consumeEnemyRemovals(shootingAdvance.removals);
    if (!intactBarrelTargets_.empty() && inOutdoorRaidSpace())
    {
        for (const auto &hit : shooting_.hitResultsLastUpdate())
        {
            if (!hit.environmentObjectId) continue;
            const auto id = static_cast<std::uint32_t>(hit.environmentObjectId);
            if (std::ranges::find(pendingBarrelIds_, id) == pendingBarrelIds_.end())
                pendingBarrelIds_.push_back(id);
        }
        if (!pendingBarrelIds_.empty() && commitGrenade && !commitGrenade()) return;
        if (!raidSession_.isActive()) return;
    }
    for (auto *support : members)
    {
        const bool sniper = squad_[2] && support == &*squad_[2];
        if (sniper)
        {
            const auto environment = activeInteriorIndex_ ? interiors_[*activeInteriorIndex_].lightEnvironment :
                (raidDaylight_ ? RaidLightEnvironment::DayOutdoor : RaidLightEnvironment::NightOutdoor);
            std::array<const RaidIlluminationCoverage *, 1 + RaidFireZoneRuntime::kCapacity> lights{};
            std::size_t lightCount{};
            if (environment != RaidLightEnvironment::DayOutdoor)
            {
                if (const auto &flare = activeThrownIlluminationCoverage()) lights[lightCount++] = flare.get();
                for (const auto &zone : fireZones_.zones())
                    if (const auto fire = fireZoneCoverage(zone)) lights[lightCount++] = fire.get();
            }
            support->observeSniperTargets(activeEnemySet, activeBlockerIndex(), activeSmokeSight_,
                raidSightParameters(environment), deltaTime, std::span{lights}.first(lightCount));
        }
        const auto advance = support->updateWeapon(
            deltaTime, playerBounds(player_), activeEnemySet, activeBlockerIndex(), activeBlockerSet, activeSmokeSight_, sniper);
        consumeEnemyRemovals(advance.removals);
        if (const auto &shot = support->shotEvent())
            emitRaidNoise(shot->origin, shot->noiseRadius);
    }
    if (activeScavengers)
    {
        updateScavengerWeapons(deltaTime);
        if (!raidSession_.isActive()) return;
    }
    if (urbanWildlife_.active() && inOutdoorRaidSpace() && !spaceTransitionedLastUpdate_)
    {
        const bool observing = !input.inventoryOpen && !input.freezeObservationDirection && !input.throwableModal;
        if (observing && urbanWildlife_.needsStimuli(centerAfterMovement))
        {
            for (const auto &[from, to] : std::span{wildlifeThrows}.first(wildlifeThrowCount))
                urbanWildlife_.noticeThrow(from, to);
            if (shooting_.shotFiredLastUpdate()) urbanWildlife_.noticeGunshot(centerAfterMovement);
            for (const auto &shot : scavengerShotEvents_) urbanWildlife_.noticeGunshot(shot.origin);
            for (const auto *member : members)
            {
                if (const auto &shot = member->shotEvent()) urbanWildlife_.noticeGunshot(shot->origin);
                if (member->alive()) urbanWildlife_.noticeActor(member->center());
            }
            if (escort && escort->alive()) urbanWildlife_.noticeActor(escort->center());
            for (const Enemy &enemy : activeEnemySet)
                if (!enemy.isDead()) urbanWildlife_.noticeActor(enemyCenter(enemy));
        }

        const Vec2 size = input.aimViewport ? input.aimViewport->size : Vec2{1280, 720};
        const Rect ordinary{raidCameraOffset(centerAfterMovement, activeWorldSize(), size), size};
        const auto &optic = shooting_.weaponOpticView();
        urbanWildlife_.advance(deltaTime, centerAfterMovement, optic ? optic->worldBounds() : ordinary, observing);
    }
    melee_.prepare(input.meleeJustPressed,controlsSuppressed || input.inventoryOpen || !raidSession_.isActive(),
        playerCenter(player_),shooting_.aimDirection(),
        activeEnemySet,[&](Vec2 a,Vec2 b){return activeBlockerIndex().hasLineOfSight(a,b);},
        spaceTransitionedLastUpdate_ ? HeavyMeleeInput{} : HeavyMeleeInput::from(input));

    updateCredentialInvestigation(input, deltaTime, controlsSuppressedAtFrameStart);
    if (player_.isControlled() || !raidSession_.isActive())
        shooting_.cancelWeaponOptic();
}

void GameplayWorld::emitPlayerNoise(float radius) noexcept
{
    emitRaidNoise(playerCenter(player_), radius);
}

bool GameplayWorld::setSquadOrders(RaidSquadRole role, FireSupportMovementOrder movement, FireSupportFireOrder fire) noexcept
{
    const auto slot = static_cast<std::size_t>(role);
    if (slot >= squad_.size() || !squad_[slot] || squadInteriors_[slot] != activeInteriorIndex_ ||
        !squad_[slot]->alive() || !raidSession_.isActive()) return false;
    squad_[slot]->setOrders(movement, role == RaidSquadRole::Sniper ? FireSupportFireOrder::HoldFire : fire);
    return true;
}

bool GameplayWorld::setAllSquadOrders(FireSupportMovementOrder movement, FireSupportFireOrder fire) noexcept
{
    bool applied = false;
    for (const auto role : {RaidSquadRole::Fire, RaidSquadRole::Support, RaidSquadRole::Sniper})
        applied |= setSquadOrders(role, movement, fire);
    return applied;
}

bool GameplayWorld::authorizeSniperShot(std::uint64_t token) noexcept
{
    return raidSession_.isActive() && squad_[2] && squadInteriors_[2] == activeInteriorIndex_ &&
        squad_[2]->authorizeSniperShot(token);
}

void GameplayWorld::cancelSniperAuthorization() noexcept
{
    if (squad_[2]) squad_[2]->cancelSniperAuthorization();
}

std::optional<FireSupportView> GameplayWorld::squadMember(RaidSquadRole role) const
{
    const auto slot = static_cast<std::size_t>(role);
    if (slot >= squad_.size() || !squad_[slot]) return std::nullopt;
    auto result = squad_[slot]->view();
    result.outdoor = inOutdoorRaidSpace();
    result.sameSpace = squadInteriors_[slot] == activeInteriorIndex_;
    result.inInteractionRange = canInteractWithSquad(role);
    result.visible = result.sameSpace && (result.inInteractionRange || raidBoundsObservable(result.bounds));
    if (!result.sameSpace || !result.alive()) result.sniperReport.reset();
    return result;
}

std::optional<int> GameplayWorld::squadHealth(RaidSquadRole role) const noexcept
{
    const auto i = static_cast<std::size_t>(role);
    return i < squad_.size() && squad_[i] ? std::optional{squad_[i]->health()} : std::nullopt;
}

const RaidSpaceDefinitionId &GameplayWorld::squadSpaceId(RaidSquadRole role) const noexcept
{
    const auto i = static_cast<std::size_t>(role);
    return i < squad_.size() && squadInteriors_[i] ? interiors_[*squadInteriors_[i]].id : outdoorRaidSpaceId();
}

std::optional<Vec2> GameplayWorld::squadDeathPosition(RaidSquadRole role) const noexcept
{
    const auto i = static_cast<std::size_t>(role);
    return i < squad_.size() && squad_[i] && !squad_[i]->alive() ? std::optional{squad_[i]->center()} : std::nullopt;
}

bool GameplayWorld::canInteractWithSquad(RaidSquadRole role) const noexcept
{
    const auto i = static_cast<std::size_t>(role);
    if (i >= squad_.size() || !squad_[i] || squadInteriors_[i] != activeInteriorIndex_ || !raidSession_.isActive() ||
        player_.isDead() || player_.isControlled()) return false;
    const Vec2 center = playerCenter(player_);
    const Vec2 target = squad_[i]->center();
    constexpr float reach = RaidFireSupportRuntime::kInteractionReach;
    return distanceSquared(center, target) <= reach * reach && !smokeBlocksSight(center, target) &&
        activeBlockerIndex().hasLineOfSight(center, target);
}

bool GameplayWorld::medicCanReach(std::optional<RaidSquadRole> patient) const noexcept
{
    constexpr auto medic = static_cast<std::size_t>(RaidSquadRole::Support);
    if (!squad_[medic] || !squad_[medic]->alive() || squad_[medic]->treatmentBlocked() ||
        squadInteriors_[medic] != activeInteriorIndex_ || !raidSession_.isActive()) return false;
    const auto origin = squad_[medic]->center();
    Vec2 target = playerCenter(player_);
    if (patient)
    {
        const auto i = static_cast<std::size_t>(*patient);
        if (i >= squad_.size() || !squad_[i] || !squad_[i]->alive() || squad_[i]->treatmentBlocked() ||
            squadInteriors_[i] != activeInteriorIndex_) return false;
        target = squad_[i]->center();
    }
    else if (player_.isDead() || player_.isControlled()) return false;
    constexpr float reach = RaidFireSupportRuntime::kInteractionReach;
    return distanceSquared(origin, target) <= reach * reach && !smokeBlocksSight(origin, target) &&
        activeBlockerIndex().hasLineOfSight(origin, target);
}

bool GameplayWorld::squadMedicalThreat() const noexcept
{
    if (!squad_[1] || squadInteriors_[1] != activeInteriorIndex_) return true;
    const auto origin = squad_[1]->center();
    for (const auto &enemy : activeEnemies())
    {
        if (enemy.isDead()) continue;
        const auto center = enemyCenter(enemy);
        if (distanceSquared(origin, center) < kFireSupportRange * kFireSupportRange &&
            !smokeBlocksSight(origin, center) && activeBlockerIndex().hasLineOfSight(origin, center)) return true;
    }
    return false;
}

void GameplayWorld::restoreSquadHealth(RaidSquadRole role, int amount)
{
    const auto i = static_cast<std::size_t>(role);
    if (i < squad_.size() && squad_[i]) squad_[i]->restoreHealth(amount);
}

std::optional<FireSupportShotEvent> GameplayWorld::squadShotLastUpdate(RaidSquadRole role) const noexcept
{
    const auto i = static_cast<std::size_t>(role);
    return i < squad_.size() && squad_[i] ? squad_[i]->shotEvent() : std::nullopt;
}

bool GameplayWorld::setFireSupportOrders(FireSupportMovementOrder movement, FireSupportFireOrder fire) noexcept
{
    return setSquadOrders(RaidSquadRole::Fire, movement, fire);
}
std::optional<FireSupportView> GameplayWorld::fireSupport() const { return squadMember(RaidSquadRole::Fire); }
std::optional<int> GameplayWorld::fireSupportHealth() const noexcept { return squadHealth(RaidSquadRole::Fire); }
bool GameplayWorld::fireSupportTreatmentBlocked() const noexcept { return !squad_[0] || squad_[0]->treatmentBlocked(); }
void GameplayWorld::restoreFireSupportHealth(int amount) { restoreSquadHealth(RaidSquadRole::Fire, amount); }
const RaidSpaceDefinitionId &GameplayWorld::fireSupportSpaceId() const noexcept { return squadSpaceId(RaidSquadRole::Fire); }
std::optional<Vec2> GameplayWorld::fireSupportDeathPosition() const noexcept { return squadDeathPosition(RaidSquadRole::Fire); }
bool GameplayWorld::canInteractWithFireSupport() const noexcept { return canInteractWithSquad(RaidSquadRole::Fire); }
std::optional<FireSupportShotEvent> GameplayWorld::fireSupportShotLastUpdate() const noexcept
{
    return squadShotLastUpdate(RaidSquadRole::Fire);
}

void GameplayWorld::emitRaidNoise(Vec2 source, float radius) noexcept
{
    if (!raidSession_.isActive() || !std::isfinite(radius) || radius <= 0.0F)
    {
        return;
    }
    const float radiusSquared = radius * radius;
    auto &enemies = activeEnemies();
    std::vector<std::string_view> alertedGroups;
    for (std::size_t index{}; index < enemies.size(); ++index)
    {
        Enemy &enemy = enemies[index];
        if (enemy.isArmedScavenger()) continue;
        const Vec2 center = enemyCenter(enemy);
        const float dx = center.x - source.x;
        const float dy = center.y - source.y;
        if (dx * dx + dy * dy <= radiusSquared)
        {
            enemy.hearTarget(source);
            const std::string &group = enemies.state(enemies[index].combatTargetId()).encounter.groupInstanceId;
            if (!group.empty() &&
                std::find(alertedGroups.begin(), alertedGroups.end(), group) ==
                    alertedGroups.end())
            {
                alertedGroups.push_back(group);
            }
        }
    }
    if (alertedGroups.empty())
    {
        return;
    }
    for (std::size_t index{}; index < enemies.size(); ++index)
    {
        const std::string &group = enemies.state(enemies[index].combatTargetId()).encounter.groupInstanceId;
        if (!group.empty() &&
            std::find(alertedGroups.begin(), alertedGroups.end(), group) !=
                alertedGroups.end())
        {
            if (!enemies[index].isArmedScavenger()) enemies[index].hearTarget(source);
        }
    }
}

bool GameplayWorld::toggleDeveloperLightingDoor(Rect doorBounds)
{
    if (!developerRange_ || !raidSession_.isActive()) return false;
    auto &walls = activeInteriorIndex_ ? interiors_[*activeInteriorIndex_].ballisticBlockers : ballisticBlockers_;
    auto replacement = walls;
    const auto door = std::find_if(replacement.begin(), replacement.end(),
        [](const BallisticBlocker &wall) { return wall.id == kDeveloperLightingDoorId; });
    if (door != replacement.end()) replacement.erase(door);
    else {
        if (isCollision(playerBounds(player_), doorBounds)) return false;
        replacement.push_back({kDeveloperLightingDoorId, doorBounds});
    }
    auto index = RaidSpaceBlockerIndex::build(activeWorldSize(), replacement);
    if (!index) return false;
    walls.swap(replacement);
    auto &activeIndex = activeInteriorIndex_ ? interiors_[*activeInteriorIndex_].blockerIndex : outdoorBlockerIndex_;
    activeIndex.swap(index);
    auto &revision = activeInteriorIndex_ ? interiors_[*activeInteriorIndex_].geometryRevision : outdoorGeometryRevision_;
    activeGeometryRevision_ = ++revision;
    navigationFieldCache_.clear();
    indoorObservationCacheReady_ = false;
    enemyObservationIndexReady_ = false;
    return true;
}

bool GameplayWorld::resetDeveloperRangeEnemies(const EnemyCombatDefinition &definition,
    std::size_t pad, std::size_t count)
{
    if (!developerRange_ || !raidSession_.isActive() || pad >= kDeveloperRangePads.size() ||
        count > 5 || nextCombatTargetId_ >= std::numeric_limits<CombatTargetId>::max() - count ||
        definition.maximumHealth <= 0 || (definition.torsoArmor && !definition.torsoArmor->valid())) return false;
    EnemyRoster<EnemyAttachedState> candidate;
    auto nextId = nextCombatTargetId_;
    for (std::size_t i = 0; i < count; ++i)
    {
        const Vec2 position{kDeveloperRangePads[pad].x + static_cast<float>(i % 3) * 80,
            kDeveloperRangePads[pad].y + static_cast<float>(i / 3) * 90};
        candidate.spawn(Enemy{position, {50, 50}, {}, definition.maximumHealth, nextId++, definition.torsoArmor});
        candidate.state(candidate.back().combatTargetId()).encounter.home = position;
    }
    enemyObservationCache_.clear();
    enemies_ = std::move(candidate);
    trainingCorpseDeaths_.clear();
    enemyObservationIndexReady_ = false;
    nextCombatTargetId_ = nextId;
    initialOutdoorEnemyCount_ = enemies_.size();
    navigationFieldCache_.clear();
    clearSpatialTransientPresentation();
    return true;
}
