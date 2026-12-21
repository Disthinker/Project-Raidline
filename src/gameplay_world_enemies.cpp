#include "gameplay_world.h"
#include "gameplay_world_geometry.h"
#include "profile_state.h"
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

namespace {
constexpr float kMaximumEnemyStepTime{1.0F / 120.0F};

constexpr float kMaximumEnemySubsteps{2048.0F};

constexpr float kEnemyNavigationRefreshSeconds{0.10F};

constexpr float kEnemyNavigationGoalRefreshDistance{32.0F};

constexpr int kScorePerEnemy{100};
} // namespace

void GameplayWorld::advanceScavengerRetreats(std::span<Enemy *const> actors, float seconds)
{
    if (!(seconds > 0) || !std::isfinite(seconds)) return;
    constexpr float speed = 110.0F;
    for (std::size_t i = 0; i < actors.size(); ++i)
    {
        auto *actor = actors[i];
        auto &weapon = scavengerWeapons_[i];
        auto &view = scavengerViews_[i];
        if (!actor || !weapon.retreatPoint || actor->isDead()) continue;
        checkScavengerRetreat(i, *actor);
        if (!view.retreating) continue;
        const Vec2 start = enemyCenter(*actor);
        const Vec2 goal = *weapon.retreatPoint;
        const auto reachedExit = [&](Vec2 center) {
            return std::hypot(goal.x - center.x, goal.y - center.y) <= kRaidScavengerRetreatExitRadius;
        };
        if (reachedExit(start))
        {
            view.escapeReady = true;
            view.retreatDirection = {};
            continue;
        }
        view.escapeReady = false;
        if (!weapon.nextRetreatWaypoint)
        {
            weapon.retreatRetrySeconds -= seconds;
            if (weapon.retreatRetrySeconds > 0) continue;
            const auto *field = activeNavigationField(actor->size());
            if (field) weapon.nextRetreatWaypoint = field->nextWaypoint(start, goal, 0);
            if (!weapon.nextRetreatWaypoint)
            {
                weapon.retreatRetrySeconds = 0.25F;
                view.retreatDirection = {};
                continue;
            }
        }
        const Vec2 delta{weapon.nextRetreatWaypoint->x - start.x, weapon.nextRetreatWaypoint->y - start.y};
        const float distance = std::hypot(delta.x, delta.y);
        if (distance < 0.05F)
        {
            weapon.nextRetreatWaypoint.reset();
            continue;
        }
        const float stride = std::min(distance, speed * seconds);
        const Vec2 position = actor->position();
        const Vec2 requested{position.x + delta.x * stride / distance, position.y + delta.y * stride / distance};
        const Vec2 next = resolveMovementAgainstBlockers(position, actor->size(), requested, activeBlockerIndex(),
            blockerQueryScratch_, &simulationWorkloadLastUpdate_.movementBlockersExamined);
        if (next.x == position.x && next.y == position.y)
        {
            weapon.nextRetreatWaypoint.reset();
            weapon.retreatRetrySeconds = 0.25F;
            view.retreatDirection = {};
            continue;
        }
        static_cast<void>(actor->setPosition(next));
        weapon.guardCenter = enemyCenter(*actor);
        view.retreatDirection = {delta.x / distance, delta.y / distance};
        if (reachedExit(weapon.guardCenter)) view.escapeReady = true;
        if (stride == distance) weapon.nextRetreatWaypoint.reset();
    }
}

template <bool CompanionsEnabled, bool ScavengersEnabled>
bool GameplayWorld::advanceRaidEnemies(float deltaTime, std::span<RaidFireSupportRuntime *const> squad, RaidCompanionRuntime *escort)
{
    // Bounded substeps keep attack phase transitions and one-shot hit
    // opportunities observable even when a render frame is long.
    std::size_t enemySubsteps{1U};
    if (std::isfinite(deltaTime) &&
        deltaTime > 0.0F)
    {
        const float requestedSubsteps = std::ceil(
            deltaTime / kMaximumEnemyStepTime);
        enemySubsteps = static_cast<std::size_t>(
            std::clamp(
                requestedSubsteps,
                1.0F,
                kMaximumEnemySubsteps));
    }

    const float enemyStepTime =
        deltaTime /
        static_cast<float>(enemySubsteps);

    auto &activeEnemySet = activeEnemies();
    const RaidSpaceBlockerIndex &activeStaticBlockers =
        activeBlockerIndex();
    const bool soundActionsEnabled = noiseDecoyEnabled_ || grenadeEnabled_ ||
        !localNoiseInvestigations_.empty();
    simulationWorkloadLastUpdate_.activeEnemies = activeEnemySet.size();
    simulationWorkloadLastUpdate_.activeBlockers =
        activeStaticBlockers.blockerCount();
    simulationWorkloadLastUpdate_.enemySubsteps = enemySubsteps;

    struct EnemyNavigationIntent
    {
        Rect boundsBeforeMovement{};
        EnemyNavigationRuntime *navigation{};
        bool targetVisible{};
        bool refreshRequired{};
        bool allowUnawareNavigation{};
        std::optional<Vec2> reachableGoal;
    };
    const auto enemyCount = activeEnemySet.size();
    unsigned alarmMask = proximityAlarms_.armedIn(activeRaidSpaceId());
    // The roster stays in place until all substeps finish.
    std::vector<Enemy *> guardActors;
    std::vector<InfectedGuardTarget> infectedGuardTargets;
    if constexpr (ScavengersEnabled)
    {
        guardActors.resize(scavengerViews_.size());
        infectedGuardTargets.resize(enemyCount);
        scavengerSightSamples_.resize(enemyCount * (guardActors.size() + 1));
        for (auto &actor : activeEnemySet)
            if (actor.isArmedScavenger())
                for (std::size_t i{}; i < scavengerViews_.size(); ++i)
                    if (actor.combatTargetId() == scavengerViews_[i].id)
                        guardActors[i] = &actor;
    }
    std::vector<EnemyNavigationIntent> navigationIntents(enemyCount);
    auto *const intents = navigationIntents.data();
    // The solo specialization allocates and queries no companion state.
    struct CompanionTarget {
        RaidCompanionRuntime *actor{};
        bool visible{};
        bool checkedPlayer{}, seesPlayer{};
    };
    std::vector<CompanionTarget> companionTargets;
    if constexpr (CompanionsEnabled)
        companionTargets.resize(enemyCount);
    const auto hasLineOfSight = [&](Vec2 start, Vec2 end)
    {
        std::size_t blockerTests{};
        const bool visible = activeStaticBlockers.hasLineOfSight(
            start, end, &blockerTests);
        simulationWorkloadLastUpdate_.lineOfSightBlockersExamined += blockerTests;
        return visible;
    };
    const auto canSee = [&](Vec2 start, Vec2 end)
    {
        return !activeSmokeSight_.blocks(start, end) && hasLineOfSight(start, end);
    };

    for (std::size_t step{0U};
         step < enemySubsteps;
         ++step)
    {
        const std::size_t firstFirePulse = pendingFireTicks_.size();
        double fireFrom{}, fireUntil{};
        if (frameFireIntervalCount_)
        {
            const double stepSeconds = static_cast<double>(deltaTime) / static_cast<double>(enemySubsteps);
            fireFrom = step * stepSeconds;
            fireUntil = (step + 1) * stepSeconds;
            const float fraction = static_cast<float>((static_cast<double>(step) + 0.5) / static_cast<double>(enemySubsteps));
            const Vec2 playerSample{std::lerp(firePlayerFrameStart_.x, firePlayerFrameEnd_.x, fraction),
                std::lerp(firePlayerFrameStart_.y, firePlayerFrameEnd_.y, fraction)};
            collectFireDamage(playerSample, kInvalidCombatTargetId, playerFireExposure_, fireFrom, fireUntil, firstFirePulse);
        }
        if (std::isfinite(enemyStepTime) && enemyStepTime > 0.0F)
        {
            enemyDamageProtectionRemainingSeconds_ = std::max(
                0.0F,
                enemyDamageProtectionRemainingSeconds_ - enemyStepTime);
        }
        const Vec2 playerPosition =
            playerCenter(player_);
        const Vec2 worldSize = activeWorldSize();
        if constexpr (ScavengersEnabled) advanceScavengerRetreats(guardActors, enemyStepTime);
        if constexpr (CompanionsEnabled)
        {
            const auto moveCompanion = [&](RaidCompanionRuntime &actor, Vec2 goal, float stopDistance, bool following) {
                const Rect before = actor.bounds();
                const auto *field = following ? activeNavigationField(before.size) : nullptr;
                const Vec2 requested = actor.prepareMovement(
                    goal, field, activeStaticBlockers, enemyStepTime, stopDistance);
                if (requested.x != before.position.x || requested.y != before.position.y)
                    actor.setPosition(resolveMovementAgainstBlockers(before.position, before.size, requested,
                        activeStaticBlockers, blockerQueryScratch_, &simulationWorkloadLastUpdate_.movementBlockersExamined));
            };
            for (auto *actor : squad)
            {
                const auto order = actor->view().movementOrder;
                Vec2 goal = playerPosition;
                if (order == FireSupportMovementOrder::Spread || (order == FireSupportMovementOrder::Follow && squad.size() > 1))
                {
                    const float spacing = order == FireSupportMovementOrder::Spread ? 80.0F : 34.0F;
                    if (squad_[0] && actor == &*squad_[0]) goal.x += spacing;
                    else if (squad_[1] && actor == &*squad_[1]) goal.x -= spacing;
                    else goal.y += spacing;
                    if (!activeStaticBlockers.hasLineOfSight(playerPosition, goal)) goal = playerPosition;
                }
                const float stop = order == FireSupportMovementOrder::Regroup ? 28.0F : 57.0F;
                moveCompanion(*actor, goal, stop, order != FireSupportMovementOrder::Hold);
            }
            if (escort)
            {
                const float stopDistance = pointInside(*ordinarySurvivorRescuePoint_, playerPosition) ? 12.0F : 40.0F;
                moveCompanion(*escort, playerPosition, stopDistance, hospitalEscortOrder_ == HospitalEscortState::Following);
            }
        }
        std::vector<EnemySquadMemberSnapshot> enemySnapshots;
        enemySnapshots.reserve(enemyCount);
        if constexpr (ScavengersEnabled)
            for (auto &weapon : scavengerWeapons_)
                weapon.contactProtection = std::max(0.0F, weapon.contactProtection - enemyStepTime);
        auto *nextIntent = intents;
        for (const Enemy &enemy : activeEnemySet)
        {
            auto &intent = *nextIntent++;
            intent = EnemyNavigationIntent{};
            intent.boundsBeforeMovement = enemy.bounds();
            const auto &bounds = intent.boundsBeforeMovement;
            const Vec2 position{
                bounds.position.x + bounds.size.x / 2.0F,
                bounds.position.y + bounds.size.y / 2.0F};
            if (alarmMask && enemyStepTime > 0.0F && !enemy.isDead() &&
                proximityAlarms_.observe(position, alarmMask, hasLineOfSight))
            {
                alarmTriggeredLastUpdate_ = true;
                alarmAlertSeconds_ = 2.0F;
            }
            const auto attackPhase = enemy.attackPhase();
            Vec2 targetPosition = playerPosition;
            if constexpr (CompanionsEnabled)
            {
                auto &choice = companionTargets[enemySnapshots.size()];
                choice = {};
                if (attackPhase != EnemyAttackPhase::Idle)
                {
                    for (auto *actor : squad)
                        if (actor->hasAttackLock(enemy.combatTargetId())) { choice.actor = actor; break; }
                    if (!choice.actor && escort && escort->hasAttackLock(enemy.combatTargetId())) choice.actor = escort;
                }
                else if (!enemy.isDead())
                {
                    const float playerDistance = distanceSquared(position, playerPosition);
                    const float acquire = enemy.acquireTargetDistance();
                    float closest = playerDistance;
                    // A squad and its escort share one player sight query per enemy
                    // within this substep. Positions and smoke are unchanged here.
                    const auto seesPlayer = [&]() {
                        if (!choice.checkedPlayer) {
                            choice.seesPlayer = canSee(position, playerPosition);
                            choice.checkedPlayer = true;
                        }
                        return choice.seesPlayer;
                    };
                    const auto consider = [&](RaidCompanionRuntime *actor) {
                        if (!actor || !actor->alive()) return;
                        const Vec2 candidate = actor->center();
                        const float distance = distanceSquared(position, candidate);
                        if ((distance < closest || (!choice.actor && distance <= acquire * acquire &&
                                !seesPlayer())) && canSee(position, candidate))
                        {
                            choice.actor = actor;
                            choice.visible = true;
                            closest = distance;
                        }
                    };
                    for (auto *actor : squad) consider(actor);
                    if (escort) consider(escort);
                }
                if (choice.actor) targetPosition = choice.actor->center();
            }
            if constexpr (ScavengersEnabled)
            {
                auto &choice = infectedGuardTargets[enemySnapshots.size()];
                auto *sight = scavengerSightSamples_.data() + enemySnapshots.size() * (guardActors.size() + 1);
                choice = selectInfectedGuardTarget(enemy, position, playerPosition, guardActors, sight);
                if (choice.guard >= 0) targetPosition = scavengerWeapons_[choice.guard].guardCenter;
            }
            enemySnapshots.push_back(
                EnemySquadMemberSnapshot{
                    position,
                    !enemy.isDead() && (!ScavengersEnabled || !enemy.isArmedScavenger()),
                    enemy.awarenessState(),
                    attackPhase,
                    enemy.hasAttackOpportunity(targetPosition)});
        }

        const auto *const snapshots = enemySnapshots.data();
        EnemySquadDecisionMetrics squadMetrics;
        const std::vector<EnemyTacticalDirective> directives =
            activeEnemySet.squad().decide(
                enemySnapshots,
                playerPosition,
                &squadMetrics);
        simulationWorkloadLastUpdate_.neighborCandidatesExamined +=
            squadMetrics.neighborCandidatesExamined;

        std::size_t refreshRequiredCount{};
        for (std::size_t enemyIndex{};
             enemyIndex < enemyCount;
             ++enemyIndex)
        {
            EnemyNavigationIntent &intent = intents[enemyIndex];
            const auto &snapshot = snapshots[enemyIndex];
            Enemy &enemy = activeEnemySet[enemyIndex];
            const auto targetId = enemy.combatTargetId();
            auto &attachedState = activeEnemySet.state(targetId);
            if (frameFireIntervalCount_ && !enemy.isDead())
            {
                if (attachedState.fireExposureGeneration != fireExposureGeneration_)
                {
                    attachedState.fireExposureGeneration = fireExposureGeneration_;
                    attachedState.fireExposure = 0;
                }
                collectFireDamage(snapshot.position, targetId, attachedState.fireExposure, fireFrom, fireUntil, firstFirePulse);
            }
            EnemyNavigationRuntime &navigation =
                attachedState.navigation;
            EnemyEncounterRuntime &encounter =
                attachedState.encounter;
            if (!snapshot.alive)
            {
                navigation = EnemyNavigationRuntime{};
                continue;
            }

            const Vec2 enemyPosition = snapshot.position;
            Vec2 targetPosition = playerPosition;
            if constexpr (CompanionsEnabled)
            {
                if (const auto *actor = companionTargets[enemyIndex].actor)
                    targetPosition = actor->center();
            }
            if constexpr (ScavengersEnabled)
                if (const int choice = infectedGuardTargets[enemyIndex].guard; choice >= 0)
                    targetPosition = scavengerWeapons_[choice].guardCenter;
            const bool hasNoiseInvestigation=noiseDecoy_.investigations().contains(targetId) ||
                localNoiseInvestigations_.contains(targetId);
            const bool investigatingNoise=soundActionsEnabled && hasNoiseInvestigation;
            const bool outsideAcquisition=distanceSquared(enemyPosition,targetPosition) >
                enemy.acquireTargetDistance()*enemy.acquireTargetDistance();
            // Unaware actors cannot acquire a player beyond acquisition range;
            // sound investigators also have an independent navigation goal.
            // Skip only irrelevant geometry. Ordinary searches and confirmed
            // pursuit keep their accepted visibility/lose-distance policy.
            const bool existingRouteNeedsSight=!investigatingNoise &&
                (enemy.lastKnownTargetPosition().has_value() ||
                 (snapshot.awareness==EnemyAwarenessState::Unaware &&
                  ((encounter.kind==RaidEncounterKind::Patrol && !encounter.patrolPoints.empty()) ||
                   (encounter.kind==RaidEncounterKind::Guard && distanceSquared(enemyPosition,encounter.home)>64.0F*64.0F))));
            const bool skipNoiseSight=soundActionsEnabled && !existingRouteNeedsSight && outsideAcquisition &&
                (snapshot.awareness==EnemyAwarenessState::Unaware ||
                 (investigatingNoise && snapshot.awareness==EnemyAwarenessState::Searching)) &&
                snapshot.attackPhase==EnemyAttackPhase::Idle;
            if constexpr (CompanionsEnabled)
            {
                const auto choice = companionTargets[enemyIndex];
                if (choice.visible)
                    intent.targetVisible = true;
                else if (!choice.actor && choice.checkedPlayer &&
                         (!ScavengersEnabled || infectedGuardTargets[enemyIndex].guard < 0))
                    intent.targetVisible = !skipNoiseSight && choice.seesPlayer;
                else if (choice.actor && !choice.actor->alive())
                    intent.targetVisible = false;
                else
                    intent.targetVisible = !skipNoiseSight && canSee(enemyPosition,targetPosition);
            }
            else if constexpr (ScavengersEnabled)
            {
                const auto &choice = infectedGuardTargets[enemyIndex];
                if (choice.guard >= 0 && snapshot.attackPhase == EnemyAttackPhase::Idle)
                    intent.targetVisible = true; // Already verified in this substep.
                else if (choice.guard < 0 && choice.playerVisible.has_value())
                    intent.targetVisible = !skipNoiseSight && *choice.playerVisible;
                else
                {
                    auto &sample = scavengerSightSamples_[enemyIndex * (guardActors.size() + 1) + (choice.guard + 1)];
                    intent.targetVisible = !skipNoiseSight && scavengerSight(enemyPosition, targetPosition, sample);
                }
            }
            else
            {
                intent.targetVisible = !skipNoiseSight && canSee(enemyPosition,targetPosition);
            }
            if (encounter.kind == RaidEncounterKind::Ambush &&
                snapshot.awareness == EnemyAwarenessState::Unaware &&
                distanceSquared(enemyPosition, targetPosition) >
                    encounter.ambushActivationDistance *
                        encounter.ambushActivationDistance)
            {
                intent.targetVisible = false;
            }
            std::optional<Vec2> passiveGoal;
            if (snapshot.awareness == EnemyAwarenessState::Unaware &&
                !hasNoiseInvestigation)
            {
                if (encounter.kind == RaidEncounterKind::Patrol &&
                    !encounter.patrolPoints.empty())
                {
                    encounter.patrolPointIndex %= encounter.patrolPoints.size();
                    if (distanceSquared(
                            enemyPosition,
                            encounter.patrolPoints[encounter.patrolPointIndex]) <=
                        48.0F * 48.0F)
                    {
                        encounter.patrolPointIndex =
                            (encounter.patrolPointIndex + 1U) %
                            encounter.patrolPoints.size();
                    }
                    passiveGoal =
                        encounter.patrolPoints[encounter.patrolPointIndex];
                }
                else if (encounter.kind == RaidEncounterKind::Guard &&
                         distanceSquared(enemyPosition, encounter.home) >
                             64.0F * 64.0F)
                {
                    passiveGoal = encounter.home;
                }
            }
            const bool visibleTargetIsRelevant = intent.targetVisible &&
                (snapshot.awareness != EnemyAwarenessState::Unaware ||
                 distanceSquared(enemyPosition, targetPosition) <=
                     enemy.acquireTargetDistance() *
                         enemy.acquireTargetDistance());
            const auto investigation = investigatingNoise
                ? noiseInvestigationGoal(enemy, intent.targetVisible, targetPosition)
                : std::optional<Vec2>{};
            const std::optional<Vec2> navigationGoal = investigation ? investigation : visibleTargetIsRelevant
                ? std::optional<Vec2>{targetPosition}
                : enemy.lastKnownTargetPosition().has_value()
                ? enemy.lastKnownTargetPosition()
                : passiveGoal;
            intent.allowUnawareNavigation = investigation.has_value() || (passiveGoal.has_value() &&
                !visibleTargetIsRelevant && !enemy.lastKnownTargetPosition().has_value());
            if (!navigationGoal.has_value())
            {
                navigation = EnemyNavigationRuntime{};
                continue;
            }

            const Vec2 halfEnemySize{
                intent.boundsBeforeMovement.size.x * 0.5F,
                intent.boundsBeforeMovement.size.y * 0.5F};
            // The roster is fixed until all enemy substeps complete. Consume
            // this stable-ID lookup in the execution pass of this substep.
            intent.navigation = &navigation;
            intent.reachableGoal = Vec2{
                std::clamp(
                    navigationGoal->x,
                    halfEnemySize.x,
                    worldSize.x - halfEnemySize.x),
                std::clamp(
                    navigationGoal->y,
                    halfEnemySize.y,
                    worldSize.y - halfEnemySize.y)};
            navigation.refreshRemainingSeconds = std::max(
                0.0F,
                navigation.refreshRemainingSeconds - enemyStepTime);
            const bool goalMoved = !navigation.goal.has_value() ||
                distanceSquared(*navigation.goal, *intent.reachableGoal) >=
                    kEnemyNavigationGoalRefreshDistance *
                        kEnemyNavigationGoalRefreshDistance;
            const bool perceptionChanged = navigation.initialized &&
                navigation.targetVisible != intent.targetVisible;
            intent.refreshRequired =
                snapshot.attackPhase == EnemyAttackPhase::Idle &&
                (!navigation.initialized || goalMoved || perceptionChanged ||
                 navigation.refreshRemainingSeconds <= 0.0F);
            refreshRequiredCount += intent.refreshRequired ? 1U : 0U;
        }

        std::size_t &scheduleCursor = activeNavigationScheduleCursor();
        const auto refreshSelection = selectNavigationRefresh(
            activeEnemySet.view(), scheduleCursor, enemyCount,
            [&](std::size_t candidate) { return navigationIntents[candidate].refreshRequired; });
        scheduleCursor = activeEnemySet.empty() ? 0U : refreshSelection.nextCursor;
        const std::size_t selectedRefreshCount = refreshSelection.target ? 1U : 0U;
        simulationWorkloadLastUpdate_.navigationRefreshesDeferred +=
            refreshRequiredCount - selectedRefreshCount;

        for (std::size_t enemyIndex{0U};
             enemyIndex < enemyCount;
             ++enemyIndex)
        {
            Enemy &enemy = activeEnemySet[enemyIndex];
            const auto &snapshot = snapshots[enemyIndex];
            EnemyNavigationIntent &intent = intents[enemyIndex];
            if constexpr (ScavengersEnabled)
                if (enemy.isArmedScavenger()) continue;
            if (!snapshot.alive)
            {
                static_cast<void>(enemy.updateTowardsTarget(
                    playerPosition,
                    directives[enemyIndex],
                    enemyStepTime,
                    worldSize.x,
                    worldSize.y,
                    false,
                    std::nullopt));
                continue;
            }
            if constexpr (CompanionsEnabled)
            {
                if (companionTargets[enemyIndex].visible && !companionTargets[enemyIndex].actor->alive())
                {
                    continue;
                }
            }

            std::optional<Vec2> navigationTarget;
            if (intent.reachableGoal.has_value())
            {
                EnemyNavigationRuntime &navigation = *intent.navigation;
                intent.navigation = nullptr;
                if (refreshSelection.target == enemy.combatTargetId())
                {
                    ++navigationQueriesLastUpdate_;
                    ++simulationWorkloadLastUpdate_.navigationQueries;
                    RaidSpaceNavigationField *navigationField =
                        activeNavigationField(intent.boundsBeforeMovement.size);
                    navigation.waypoint = navigationField == nullptr
                        ? std::nullopt
                        : navigationField->nextWaypoint(
                              snapshot.position,
                              *intent.reachableGoal,
                              enemy.navigationGoalTolerance(intent.targetVisible));
                    if (!navigation.waypoint.has_value())
                    {
                        navigation.waypoint = snapshot.position;
                    }
                    navigation.goal = *intent.reachableGoal;
                    navigation.targetVisible = intent.targetVisible;
                    navigation.initialized = true;
                    ++navigation.refreshCount;
                    navigation.refreshRemainingSeconds =
                        kEnemyNavigationRefreshSeconds;
                }
                navigationTarget = navigation.waypoint;
            }

            Vec2 targetPosition = playerPosition;
            if constexpr (CompanionsEnabled)
            {
                if (const auto *actor = companionTargets[enemyIndex].actor) targetPosition = actor->center();
            }
            if constexpr (ScavengersEnabled)
                if (const int choice = infectedGuardTargets[enemyIndex].guard; choice >= 0)
                    targetPosition = scavengerWeapons_[choice].guardCenter;
            static_cast<void>(
                enemy.updateTowardsTarget(
                    targetPosition,
                    directives[enemyIndex],
                    enemyStepTime,
                    worldSize.x,
                    worldSize.y,
                    intent.targetVisible,
                    navigationTarget,
                    intent.allowUnawareNavigation));
            const Vec2 resolvedEnemyPosition = resolveMovementAgainstBlockers(
                intent.boundsBeforeMovement.position,
                intent.boundsBeforeMovement.size,
                enemy.position(),
                activeStaticBlockers,
                blockerQueryScratch_,
                &simulationWorkloadLastUpdate_.movementBlockersExamined);
            static_cast<void>(enemy.setPosition(resolvedEnemyPosition));
            if (snapshot.awareness != EnemyAwarenessState::Alerted &&
                enemy.awarenessState() == EnemyAwarenessState::Alerted)
            {
                ++enemiesAlertedLastUpdate_;
            }

            if constexpr (CompanionsEnabled)
            {
                if (auto *actor = companionTargets[enemyIndex].actor)
                {
                    const auto updatedPhase = enemy.attackPhase();
                    if (snapshot.attackPhase == EnemyAttackPhase::Idle &&
                        updatedPhase != EnemyAttackPhase::Idle)
                    {
                        actor->lockAttack(enemy.combatTargetId());
                    }
                    else if (updatedPhase == EnemyAttackPhase::Idle &&
                             snapshot.attackPhase != EnemyAttackPhase::Idle)
                    {
                        actor->forgetAttack(enemy.combatTargetId());
                    }

                    const Rect bounds = actor->bounds();
                    const auto contact = resolveEnemyAttackContact(
                        enemy, bounds, actor->alive(), actor->contactProtection(), [&] {
                            if (enemy.attackType() == EnemyAttackType::LowLunge)
                            {
                                const auto corridor = lowLungeTelegraph(enemy);
                                return corridor && corridor->overlaps(bounds) &&
                                    hasLineOfSight(corridor->origin, targetPosition);
                            }
                            return hasLineOfSight(enemyCenter(enemy), targetPosition);
                        });
                    if (contact.damage)
                        actor->applyContact(*contact.damage, contact.controlDuration);
                    continue;
                }
            }

            if constexpr (ScavengersEnabled)
            {
                if (const int choice = infectedGuardTargets[enemyIndex].guard; choice >= 0)
                {
                    auto &weapon = scavengerWeapons_[choice];
                    if (snapshot.attackPhase == EnemyAttackPhase::Idle &&
                        enemy.attackPhase() != EnemyAttackPhase::Idle)
                        weapon.attackLocks.push_back(enemy.combatTargetId());
                    else if (enemy.attackPhase() == EnemyAttackPhase::Idle)
                        std::erase(weapon.attackLocks, enemy.combatTargetId());
                    if (!guardActors[choice]) continue;
                    Enemy &guard = *guardActors[choice];
                    const auto contact = resolveEnemyAttackContact(enemy, guard.bounds(), !guard.isDead(),
                        weapon.contactProtection, [&] {
                            if (enemy.attackType() == EnemyAttackType::LowLunge)
                            {
                                const auto corridor = lowLungeTelegraph(enemy);
                                return corridor && corridor->overlaps(guard.bounds()) &&
                                    hasLineOfSight(corridor->origin, targetPosition);
                            }
                            return hasLineOfSight(enemyCenter(enemy), targetPosition);
                        });
                    if (contact.damage)
                    {
                        const auto &hit = *contact.damage;
                        const auto result = resolveCombatDamage({hit.baseDamage, hit.region, hit.penetration,
                            hit.armorDamage, hit.weakPoint, std::nullopt});
                        if (result.resolved()) static_cast<void>(guard.takeDamage(result.damageApplied));
                    }
                    continue;
                }
            }
            const auto contact = resolveEnemyAttackContact(
                enemy, playerBounds(player_), !player_.isDead(),
                enemyDamageProtectionRemainingSeconds_, [&] {
                    if (enemy.attackType() == EnemyAttackType::LowLunge)
                    {
                        const auto corridor = lowLungeTelegraph(enemy);
                        return corridor && corridor->overlaps(playerBounds(player_)) &&
                            hasLineOfSight(corridor->origin, playerCenter(player_));
                    }
                    return hasLineOfSight(enemyCenter(enemy), playerCenter(player_));
                });
            if (!contact.damage)
                continue;

            // Legacy V0 owns its three-HP player. Profile-backed Raid instead
            // forwards the accepted fact to the existing armor/wound consumer.
            if (deferPlayerDamageResolution_)
                pendingPlayerDamageObservations_.push_back(*contact.damage);
            else if (damagePlayer(contact.legacyDamage))
                return false;

            if (contact.controlDuration > 0.0F)
            {
                static_cast<void>(
                    player_.applyControl(
                        contact.controlDuration));
                if (raidSession_.interruptSignalExtraction())
                    signalInterruptedSeconds_ = 3.0F;
                static_cast<void>(raidSession_.interruptCredentialExtraction());
                if (raidSession_.usesFuelExtraction()) interruptFuelExtraction();
            }
        }
    }

    if constexpr (ScavengersEnabled) consumeEnemyRemovals(activeEnemySet.removeDead());
    return true;
}

void GameplayWorld::acknowledgeCorpseDeath(std::string_view sourceId)
{
    std::erase_if(pendingCorpseDeaths_, [sourceId](const auto &fact) { return fact.sourceEnemyId == sourceId; });
}

std::optional<Vec2> GameplayWorld::lostWeaponCarrierDeath() const noexcept
{
    return lostWeaponCarrierDeath_;
}

const Player &
GameplayWorld::player() const
{
    return player_;
}

const std::vector<LogicalBallisticFlight> &
GameplayWorld::logicalBallistics() const
{
    return shooting_.logicalBallistics();
}

std::vector<ShotPresentationSnapshot>
GameplayWorld::shotPresentationSnapshots() const
{
    return shooting_.shotPresentationSnapshots();
}

std::vector<ShotFeedbackPresentationSnapshot>
GameplayWorld::shotFeedbackPresentationSnapshots() const
{
    return shooting_.shotFeedbackPresentationSnapshots();
}

Vec2 GameplayWorld::normalizedShotScreenShakeOffset() const noexcept
{
    return shooting_.normalizedScreenShakeOffset();
}

const std::vector<Enemy> &
GameplayWorld::enemies() const
{
    return activeEnemies();
}

const std::vector<BallisticBlocker> &
GameplayWorld::ballisticBlockers() const noexcept
{
    return activeBallisticBlockers();
}

std::optional<EnemyLowLungeCorridor>
GameplayWorld::lowLungeTelegraph(const Enemy &enemy) const noexcept
{
    auto corridor = enemy.lowLungeCorridor();
    if (corridor)
    {
        for (const auto &blocker : activeBallisticBlockers())
        {
            corridor->clipBefore(blocker.bounds);
            if (corridor->reach <= 0.0F)
                return std::nullopt;
        }
    }
    return corridor;
}

const RaidSpaceDefinitionId &
GameplayWorld::activeRaidSpaceId() const noexcept
{
    if (activeInteriorIndex_.has_value())
    {
        return interiors_[*activeInteriorIndex_].id;
    }
    return outdoorRaidSpaceId();
}

void GameplayWorld::consumeEnemyRemovals(std::span<const EnemyRemovalFact> deaths)
{
    for (const auto &death:deaths)
    {
        if (squadPresent_)
            for (auto &actor : squad_) if (actor) actor->forgetAttack(death.id);
        if (hospitalEscortActor_)
            hospitalEscortActor_->forgetAttack(death.id);
        for (std::size_t i{}; i < scavengerViews_.size(); ++i)
        {
            auto &weapon = scavengerWeapons_[i];
            std::erase(weapon.attackLocks, death.id);
            if (death.id == scavengerViews_[i].id)
            {
                scavengerViews_[i].alive = false;
                scavengerViews_[i].escaped = death.reason == EnemyRemovalReason::ObjectiveReached;
                scavengerViews_[i].retreating = scavengerViews_[i].escapeReady = false;
                scavengerViews_[i].retreatDirection = {};
                scavengerViews_[i].aiming = scavengerViews_[i].reloading = false;
                weapon.target.reset(); // Existing flight keeps its frozen identity and trajectory.
            }
        }
        noiseDecoy_.forget(death.id);
        localNoiseInvestigations_.erase(death.id);
        if (death.reason!=EnemyRemovalReason::Death)
        {
            corpseSources_.erase(death.id);
            continue;
        }
        if(developerRange_)trainingCorpseDeaths_.push_back({death.id,{death.position.x+25.0F,death.position.y+25.0F},{50,50}});
        score_+=kScorePerEnemy;
        if (lostWeaponPursuitFallback_ && death.id == lostWeaponCarrierId_ && !lostWeaponCarrierDeath_)
        {
            lostWeaponCarrierDeath_ = lostWeaponCorpseSearchPoint({
                death.position.x + lostWeaponCarrierHalfSize_.x,
                death.position.y + lostWeaponCarrierHalfSize_.y});
        }
        const auto source=corpseSources_.find(death.id);
        if(source==corpseSources_.end())continue;
        auto fact=source->second;fact.position.x+=death.position.x;fact.position.y+=death.position.y;
        pendingCorpseDeaths_.push_back(std::move(fact));corpseSources_.erase(source);
    }
}

Vec2 GameplayWorld::lostWeaponCorpseSearchPoint(Vec2 deathCenter) const noexcept
{
    const auto &blockers = *outdoorBlockerIndex_;
    const float halfPlayer = player_.size() / 2.0F;
    const Vec2 size = blockers.worldSize();
    const Rect standingBounds = centeredBounds(deathCenter, {halfPlayer, halfPlayer});
    if (pointInside({{halfPlayer, halfPlayer}, {size.x - player_.size(), size.y - player_.size()}},
                    deathCenter) &&
        std::none_of(blockers.allBlockerBounds().begin(), blockers.allBlockerBounds().end(),
            [&standingBounds](const Rect &wall) { return isCollision(standingBounds, wall); }))
    {
        // The carrier used the same blockers and is at least as large as the
        // player. Its death point is reachable along the path it took; nearby
        // offsets are allowed only along a clear sweep of the player's body.
        constexpr std::array<Vec2, 9> offsets{{
            {}, {4.0F, 0.0F}, {-4.0F, 0.0F}, {0.0F, 4.0F}, {0.0F, -4.0F},
            {4.0F, 4.0F}, {4.0F, -4.0F}, {-4.0F, 4.0F}, {-4.0F, -4.0F}}};
        for (const Vec2 offset : offsets)
        {
            const Vec2 candidate{deathCenter.x + offset.x, deathCenter.y + offset.y};
            if (!lostWeaponCorpseFits(candidate, blockers))
                continue;
            const Rect sweep{
                {std::min(deathCenter.x, candidate.x) - halfPlayer,
                 std::min(deathCenter.y, candidate.y) - halfPlayer},
                {player_.size() + std::abs(offset.x), player_.size() + std::abs(offset.y)}};
            if (std::none_of(blockers.allBlockerBounds().begin(), blockers.allBlockerBounds().end(),
                [&sweep](const Rect &wall) { return isCollision(sweep, wall); }))
                return candidate;
        }
    }
    return *lostWeaponPursuitFallback_;
}

bool GameplayWorld::commitPreparedMelee()
{
    if(player_.isDead() || player_.isControlled() || !raidSession_.isActive()) {melee_.cancelPrepared();return false;}
    if(!melee_.commitPrepared(activeEnemies()))return false;
    consumeEnemyRemovals(melee_.removals());
    // The observable target cache must never retain a removed actor.
    if(!melee_.removals().empty()){enemyObservationCache_.clear();enemyObservationIndexReady_=false;}
    return true;
}

// The update loop selects these four specializations at runtime.
template bool GameplayWorld::advanceRaidEnemies<false, false>(
    float, std::span<RaidFireSupportRuntime *const>, RaidCompanionRuntime *);
template bool GameplayWorld::advanceRaidEnemies<false, true>(
    float, std::span<RaidFireSupportRuntime *const>, RaidCompanionRuntime *);
template bool GameplayWorld::advanceRaidEnemies<true, false>(
    float, std::span<RaidFireSupportRuntime *const>, RaidCompanionRuntime *);
template bool GameplayWorld::advanceRaidEnemies<true, true>(
    float, std::span<RaidFireSupportRuntime *const>, RaidCompanionRuntime *);
