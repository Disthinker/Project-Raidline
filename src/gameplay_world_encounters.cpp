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
constexpr float kMinimumHighRiskSpawnDistance{260.0F};

constexpr ContentRect kFreightDivider{{700.0F, 160.0F}, {80.0F, 220.0F}};

constexpr ContentRect kFreightBreachDoor{{700.0F, 210.0F}, {80.0F, 100.0F}};

constexpr float kFreightBreachReach{72.0F};

constexpr float kFreightBreachNoiseRadius{300.0F};

constexpr float kRoadBlockadeWarningSeconds{5.0F};

constexpr float kRoadBlockadeOccupancyGraceSeconds{5.0F};

constexpr float kRoadBlockadeReach{72.0F};

constexpr float kRoadBlockadeBreachNoiseRadius{400.0F};
} // namespace

bool GameplayWorld::spaceTransitionedLastUpdate() const noexcept
{
    return spaceTransitionedLastUpdate_;
}

std::optional<RaidInteriorMapProjection>
GameplayWorld::activeInteriorMapProjection() const noexcept
{
    if (!activeInteriorIndex_.has_value())
    {
        return std::nullopt;
    }
    const InteriorRuntime &interior = interiors_[*activeInteriorIndex_];
    const Vec2 center{player_.position().x + player_.size() * 0.5F,
                      player_.position().y + player_.size() * 0.5F};
    constexpr float localRadius = 180.0F;
    const Vec2 minimum{std::max(0.0F, center.x - localRadius),
                       std::max(0.0F, center.y - localRadius)};
    const Vec2 maximum{std::min(interior.worldSize.x, center.x + localRadius),
                       std::min(interior.worldSize.y, center.y + localRadius)};
    return RaidInteriorMapProjection{
        interior.id,
        interior.displayName,
        interior.worldSize,
        interior.interiorExit,
        interior.ballisticBlockers,
        interior.layoutKnown ? ContentRect{{}, interior.worldSize}
            : ContentRect{minimum, {maximum.x - minimum.x, maximum.y - minimum.y}},
        interior.layoutKnown};
}

void GameplayWorld::prepareFreightBreachDoor()
{
    const auto room = std::find_if(interiors_.begin(), interiors_.end(),
        [](const InteriorRuntime &interior) { return interior.id == kFreightCrateSpaceId; });
    if (room == interiors_.end())
    {
        throw std::invalid_argument{"Freight breach requires its freight interior"};
    }
    PreparedFreightBreach open;
    open.interiorIndex = static_cast<std::size_t>(room - interiors_.begin());
    open.blockers = room->ballisticBlockers;
    const auto divider = std::find_if(open.blockers.begin(), open.blockers.end(),
        [](const BallisticBlocker &blocker)
        {
            const auto &bounds = blocker.bounds;
            return bounds.position.x == kFreightDivider.position.x &&
                bounds.position.y == kFreightDivider.position.y &&
                bounds.size.x == kFreightDivider.size.x &&
                bounds.size.y == kFreightDivider.size.y;
        });
    const auto lastId = std::max_element(open.blockers.begin(), open.blockers.end(),
        [](const BallisticBlocker &left, const BallisticBlocker &right) { return left.id < right.id; });
    if (divider == open.blockers.end() ||
        lastId->id == std::numeric_limits<BallisticBlockerId>::max())
    {
        throw std::invalid_argument{"Freight breach divider is invalid"};
    }
    const auto lowerId = lastId->id + 1U;
    divider->bounds.size.y = kFreightBreachDoor.position.y - kFreightDivider.position.y;
    const float lowerY = kFreightBreachDoor.position.y + kFreightBreachDoor.size.y;
    open.blockers.push_back({lowerId, {{kFreightDivider.position.x, lowerY},
        {kFreightDivider.size.x, kFreightDivider.position.y + kFreightDivider.size.y - lowerY}}});
    open.blockerIndex = RaidSpaceBlockerIndex::build(room->worldSize, open.blockers);
    if (!open.blockerIndex)
    {
        throw std::invalid_argument{"Freight breach blocker index is invalid"};
    }
    for (const auto &closed : navigationFieldCache_)
    {
        if (closed.spaceId != room->id)
        {
            continue;
        }
        auto field = RaidSpaceNavigationField::build(closed.actorSize, room->worldSize, open.blockers, 2.0F);
        if (!field)
        {
            throw std::invalid_argument{"Freight breach navigation field is invalid"};
        }
        open.navigationFields.push_back({room->id, closed.actorSize, std::move(*field)});
    }
    preparedFreightBreach_ = std::move(open);
}

std::optional<ContentRect> GameplayWorld::freightBreachDoorBounds() const noexcept
{
    if (!preparedFreightBreach_ || activeInteriorIndex_ != preparedFreightBreach_->interiorIndex)
    {
        return std::nullopt;
    }
    return kFreightBreachDoor;
}

std::optional<ContentRect> GameplayWorld::nearbyFreightBreachDoor() const
{
    const auto door = freightBreachDoorBounds();
    if (!door || !raidSession_.isActive() || player_.isDead() || player_.isControlled())
    {
        return std::nullopt;
    }
    const Vec2 center = playerCenter(player_);
    const float left = door->position.x;
    const float right = left + door->size.x;
    if (center.x >= left && center.x <= right)
    {
        return std::nullopt;
    }
    const bool fromLeft = center.x < left;
    const float faceX = fromLeft ? left : right;
    const Vec2 face{faceX, std::clamp(center.y, door->position.y, door->position.y + door->size.y)};
    if (distanceSquared(center, face) > kFreightBreachReach * kFreightBreachReach)
    {
        return std::nullopt;
    }
    // Observe the near surface without casting into the closed divider itself.
    const Vec2 visibleFace{face.x + (fromLeft ? -1.0F : 1.0F), face.y};
    if (!activeBlockerIndex().hasLineOfSight(center, visibleFace))
    {
        return std::nullopt;
    }
    static_cast<void>(raidObservation());
    return observationBoundsQuery_.pointVisible(visibleFace) ? door : std::nullopt;
}

bool GameplayWorld::tryOpenFreightBreachDoor(const std::function<bool()> &commitWedge)
{
    const auto door = nearbyFreightBreachDoor();
    if (!door || !commitWedge)
    {
        return false;
    }
    auto &room = interiors_[*activeInteriorIndex_];
    const Vec2 noise{door->position.x + door->size.x * 0.5F,
                     door->position.y + door->size.y * 0.5F};
    // Prepare nodes before the asset transaction so publishing the pulse and
    // installing the prebuilt geometry need no allocations after consumption.
    decltype(localNoiseInvestigations_) listeners;
    for (const Enemy &enemy : room.enemies)
    {
        const auto id = enemy.combatTargetId();
        if (!enemy.isDead() && room.enemies.state(id).noiseResponsive &&
            enemy.awarenessState() != EnemyAwarenessState::Alerted &&
            enemy.attackPhase() == EnemyAttackPhase::Idle &&
            distanceSquared(enemyCenter(enemy), noise) <= kFreightBreachNoiseRadius * kFreightBreachNoiseRadius)
        {
            listeners.emplace(id, LocalNoiseInvestigation{room.id, noise, 0.0F, false});
        }
    }
    if (!commitWedge())
    {
        return false;
    }

    auto &open = *preparedFreightBreach_;
    room.ballisticBlockers = std::move(open.blockers);
    room.blockerIndex = std::move(open.blockerIndex);
    for (auto &field : navigationFieldCache_)
    {
        if (field.spaceId != room.id)
        {
            continue;
        }
        const auto prepared = std::find_if(open.navigationFields.begin(), open.navigationFields.end(),
            [&](const NavigationFieldCache &entry)
            { return entry.actorSize.x == field.actorSize.x && entry.actorSize.y == field.actorSize.y; });
        if (prepared != open.navigationFields.end())
        {
            field.field = std::move(prepared->field);
        }
    }
    // No stale field may survive if an unprepared footprint was queried
    // before the door opened. Normal freight actors have prebuilt fields.
    std::erase_if(navigationFieldCache_, [&](const NavigationFieldCache &field)
    {
        return field.spaceId == room.id &&
            std::none_of(open.navigationFields.begin(), open.navigationFields.end(),
                [&](const NavigationFieldCache &entry)
                { return entry.actorSize.x == field.actorSize.x && entry.actorSize.y == field.actorSize.y; });
    });
    preparedFreightBreach_.reset();
    activeGeometryRevision_ = ++room.geometryRevision;
    indoorObservationCacheReady_ = false;
    enemyObservationIndexReady_ = false;
    for (Enemy &enemy : room.enemies)
    {
        const auto id = enemy.combatTargetId();
        auto &navigation = room.enemies.state(id).navigation;
        navigation.waypoint.reset();
        navigation.initialized = false;
        if (auto listener = listeners.find(id); listener != listeners.end())
        {
            noiseDecoy_.forget(id);
            enemy.investigateSound(noise);
            listener->second.remaining = enemy.searchTimeRemaining();
            localNoiseInvestigations_.erase(id);
        }
    }
    localNoiseInvestigations_.merge(listeners);
    return true;
}

void GameplayWorld::prepareRoadBlockade(const RaidRoadBlockadeSnapshot &snapshot)
{
    const auto &bounds = snapshot.bounds;
    const Vec2 maximum{bounds.position.x + bounds.size.x, bounds.position.y + bounds.size.y};
    if (!std::isfinite(bounds.size.x) || !std::isfinite(bounds.size.y) ||
        bounds.size.x <= 0.0F || bounds.size.y <= 0.0F ||
        !pointInside(ContentRect{{}, worldSize_}, bounds.position) ||
        !pointInside(ContentRect{{}, worldSize_}, maximum))
    {
        throw std::invalid_argument{"Road blockade bounds are invalid"};
    }

    BallisticBlockerId nextId = 0;
    for (const BallisticBlocker &blocker : ballisticBlockers_)
        nextId = std::max(nextId, blocker.id);
    if (nextId == std::numeric_limits<BallisticBlockerId>::max())
        throw std::invalid_argument{"Road blockade blocker ID is unavailable"};

    RoadBlockadeRuntime blockade;
    blockade.bounds = bounds;
    blockade.inactiveBlockers = ballisticBlockers_;
    blockade.inactiveBlockers.push_back({nextId + 1, {bounds.position, bounds.size}});
    blockade.inactiveBlockerIndex = RaidSpaceBlockerIndex::build(worldSize_, blockade.inactiveBlockers);
    if (!blockade.inactiveBlockerIndex)
        throw std::invalid_argument{"Road blockade blocker index is invalid"};

    const auto prepareFootprint = [&](Vec2 size)
    {
        const auto &outdoor = outdoorRaidSpaceId();
        cacheNavigationFieldForSpace(navigationFieldCache_, outdoor, size, worldSize_, ballisticBlockers_);
        cacheNavigationFieldForSpace(blockade.closedNavigationFields, outdoor, size, worldSize_,
            blockade.inactiveBlockers);
    };
    for (const Enemy &enemy : enemies_)
        prepareFootprint(enemy.size());
    for (const EnemySpawn &spawn : highRiskPressureSpawns_)
        prepareFootprint(spawn.size);
    if (squadPresent_) prepareFootprint(RaidFireSupportRuntime::kSize);
    roadBlockade_ = std::move(blockade);
}

bool GameplayWorld::roadBlockadeOccupied() const noexcept
{
    const ContentRect &bounds = roadBlockade_->bounds;
    const Rect blockade{bounds.position, bounds.size};
    if (inOutdoorRaidSpace() && !player_.isDead() && isCollision(playerBounds(player_), blockade))
        return true;

    for (std::size_t i{}; i < squad_.size(); ++i)
        if (squad_[i] && !squadInteriors_[i] && isCollision(squad_[i]->bounds(), blockade)) return true;
    return std::any_of(enemies_.begin(), enemies_.end(), [&](const Enemy &enemy)
    {
        return !enemy.isDead() && isCollision(enemy.bounds(), blockade);
    });
}

void GameplayWorld::switchRoadBlockadeGeometry() noexcept
{
    auto &blockade = *roadBlockade_;
    ballisticBlockers_.swap(blockade.inactiveBlockers);
    outdoorBlockerIndex_.swap(blockade.inactiveBlockerIndex);
    ++outdoorGeometryRevision_;
    if (inOutdoorRaidSpace())
    {
        activeGeometryRevision_ = outdoorGeometryRevision_;
        indoorObservationCacheReady_ = false;
        enemyObservationIndexReady_ = false;
    }
    for (const Enemy &enemy : enemies_)
    {
        auto &navigation = enemies_.state(enemy.combatTargetId()).navigation;
        navigation.waypoint.reset();
        navigation.initialized = false;
    }
}

void GameplayWorld::setRoadBlockadePhase(RaidRoadBlockadePhase phase) noexcept
{
    roadBlockade_->phase = phase;
    tacticalMap_.updateDiscoveredRoadBlockadePhase(phase);
}

void GameplayWorld::updateRoadBlockade(float highRiskDeltaTime)
{
    if (raidSession_.phase() != RaidPhase::HighRisk)
        return;

    auto &blockade = *roadBlockade_;
    if (blockade.phase == RaidRoadBlockadePhase::Preparing)
    {
        blockade.secondsRemaining = kRoadBlockadeWarningSeconds + kRoadBlockadeOccupancyGraceSeconds;
        setRoadBlockadePhase(RaidRoadBlockadePhase::Warning);
    }
    if (blockade.phase == RaidRoadBlockadePhase::Warning)
    {
        blockade.secondsRemaining = std::max(0.0F, blockade.secondsRemaining - highRiskDeltaTime);
        if (blockade.secondsRemaining <= kRoadBlockadeOccupancyGraceSeconds)
        {
            if (!roadBlockadeOccupied())
            {
                switchRoadBlockadeGeometry();
                setRoadBlockadePhase(RaidRoadBlockadePhase::Closed);
            }
            else if (blockade.secondsRemaining <= 0.0F)
            {
                setRoadBlockadePhase(RaidRoadBlockadePhase::Skipped);
            }
        }
    }
    if ((blockade.phase == RaidRoadBlockadePhase::Warning ||
         blockade.phase == RaidRoadBlockadePhase::Closed) &&
        inOutdoorRaidSpace() && !tacticalMap_.discoveredRoadBlockade() &&
        roadBlockadeFaceObservable(playerCenter(player_)))
    {
        tacticalMap_.observeRoadBlockade({blockade.bounds, blockade.phase});
    }
}

bool GameplayWorld::roadBlockadeFaceObservable(Vec2 center, std::optional<float> maximumReach) const
{
    const ContentRect &bounds = roadBlockade_->bounds;
    const Vec2 closest = nearestPointOnRect(bounds, center);
    if (lightConeObservationEnabled())
    {
        float maximum = std::max(currentObservationParameters().maximumDistance, weaponLightDistance_);
        if (thrownIllumination_.source())
        {
            maximum = std::max(maximum,
                raidSightParameters(RaidLightEnvironment::DayOutdoor).maximumDistance);
        }
        if (distanceSquared(center, closest) > maximum * maximum)
            return false;
    }

    const auto sampleVisible = [&](Vec2 point)
    {
        const float distanceToFaceSquared = distanceSquared(center, point);
        if (maximumReach && distanceToFaceSquared > *maximumReach * *maximumReach)
            return false;
        // Sample just in front of the face, toward the observer.
        const float offset = std::max(1.0F, std::sqrt(distanceToFaceSquared));
        const Vec2 sample{point.x + (center.x - point.x) / offset,
            point.y + (center.y - point.y) / offset};
        if (!activeBlockerIndex().hasLineOfSight(center, sample))
            return false;
        static_cast<void>(raidObservation());
        return observationBoundsQuery_.pointVisible(sample);
    };
    if (sampleVisible(closest))
        return true;

    // A wall or a cone boundary can hide the nearest point while exposing
    // another part of the face.
    const Vec2 farCorner{bounds.position.x + bounds.size.x, bounds.position.y + bounds.size.y};
    const bool outsideHorizontal = center.x < bounds.position.x || center.x > farCorner.x;
    if (outsideHorizontal &&
        (sampleVisible({closest.x, bounds.position.y}) || sampleVisible({closest.x, farCorner.y})))
        return true;
    const bool outsideVertical = center.y < bounds.position.y || center.y > farCorner.y;
    return outsideVertical &&
        (sampleVisible({bounds.position.x, closest.y}) || sampleVisible({farCorner.x, closest.y}));
}

std::optional<RaidRoadBlockadeView> GameplayWorld::roadBlockade() const
{
    if (!roadBlockade_)
        return std::nullopt;

    const auto &blockade = *roadBlockade_;
    RaidRoadBlockadeView view{blockade.phase, blockade.bounds};
    if (blockade.phase == RaidRoadBlockadePhase::Warning)
    {
        view.awaitingClear = blockade.secondsRemaining <= kRoadBlockadeOccupancyGraceSeconds;
        view.phaseSecondsRemaining = view.awaitingClear
            ? blockade.secondsRemaining
            : blockade.secondsRemaining - kRoadBlockadeOccupancyGraceSeconds;
    }
    if (!inOutdoorRaidSpace() || !raidSession_.isActive() || player_.isDead() ||
        (blockade.phase != RaidRoadBlockadePhase::Warning &&
         blockade.phase != RaidRoadBlockadePhase::Closed))
    {
        return view;
    }

    const Vec2 center = playerCenter(player_);
    if (blockade.phase == RaidRoadBlockadePhase::Closed)
    {
        view.nearby = distanceSquared(center, nearestPointOnRect(blockade.bounds, center)) <=
            kRoadBlockadeReach * kRoadBlockadeReach;
        view.canInteract = view.nearby && !player_.isControlled() &&
            roadBlockadeFaceObservable(center, kRoadBlockadeReach);
    }
    view.visible = view.canInteract || roadBlockadeFaceObservable(center);
    return view;
}

GameplayWorld::LocalNoiseListeners GameplayWorld::prepareOutdoorLocalNoise(
    Vec2 origin, float radius) const
{
    LocalNoiseListeners listeners;
    const auto &space = outdoorRaidSpaceId();
    for (const Enemy &enemy : enemies_)
    {
        const auto id = enemy.combatTargetId();
        if (!enemy.isDead() && enemies_.state(id).noiseResponsive &&
            enemy.awarenessState() != EnemyAwarenessState::Alerted &&
            enemy.attackPhase() == EnemyAttackPhase::Idle &&
            distanceSquared(enemyCenter(enemy), origin) <= radius * radius)
        {
            listeners.emplace(id, LocalNoiseInvestigation{space, origin, 0.0F, false});
        }
    }
    return listeners;
}

void GameplayWorld::publishOutdoorLocalNoise(LocalNoiseListeners listeners, Vec2 origin)
{
    for (Enemy &enemy : enemies_)
    {
        const auto id = enemy.combatTargetId();
        const auto listener = listeners.find(id);
        if (listener == listeners.end())
            continue;
        noiseDecoy_.forget(id);
        enemy.investigateSound(origin);
        listener->second.remaining = enemy.searchTimeRemaining();
        localNoiseInvestigations_.erase(id);
    }
    localNoiseInvestigations_.merge(listeners);
}

bool GameplayWorld::tryOpenRoadBlockade(const std::function<bool()> &commitWedge)
{
    const auto view = roadBlockade();
    if (!view || !view->canInteract || !commitWedge)
        return false;

    const Vec2 noise{view->bounds.position.x + view->bounds.size.x * 0.5F,
        view->bounds.position.y + view->bounds.size.y * 0.5F};
    // Reserve the local sound event before touching the asset. On success,
    // all resulting world changes use the prepared geometry and map nodes.
    auto listeners = prepareOutdoorLocalNoise(noise, kRoadBlockadeBreachNoiseRadius);
    if (!commitWedge())
        return false;

    switchRoadBlockadeGeometry();
    setRoadBlockadePhase(RaidRoadBlockadePhase::Breached);
    publishOutdoorLocalNoise(std::move(listeners), noise);
    return true;
}

void GameplayWorld::confirmRaidInteriorLayout(const RaidSpaceDefinitionId &spaceId) noexcept
{
    for (InteriorRuntime &interior : interiors_)
    {
        if (interior.id == spaceId)
        {
            interior.layoutKnown = true;
            return;
        }
    }
}

void GameplayWorld::updateHighRiskPressure(float highRiskDeltaTime)
{
    if (raidSession_.phase() != RaidPhase::HighRisk ||
        !std::isfinite(highRiskDeltaTime) ||
        highRiskDeltaTime <= 0.0F ||
        highRiskPressureSpawns_.empty())
    {
        return;
    }

    highRiskNextWaveSeconds_ -= highRiskDeltaTime;
    while (highRiskNextWaveSeconds_ <= 0.0F &&
           outdoorAliveEnemyCount() < highRiskActiveEnemyCap_)
    {
        if (spawnHighRiskPressureWave() == 0U)
        {
            // Keep the pressure due. A later frame can retry after the player
            // or living enemies have moved away from every legal spawn.
            highRiskNextWaveSeconds_ = 0.0F;
            return;
        }
        ++highRiskPressureWaveCount_;
        highRiskNextWaveSeconds_ += highRiskWaveIntervalSeconds_;
    }
}

void GameplayWorld::updateHighRiskActivation(
    const GameplayInput &input,
    float deltaTime,
    Vec2 playerPosition)
{
    if (!inOutdoorRaidSpace() || !highRiskControlPoint_.has_value() ||
        raidSession_.phase() != RaidPhase::Regular || !raidSession_.isActive())
    {
        return;
    }

    const bool canContinue =
        !player_.isControlled() && !input.inventoryOpen &&
        input.interactPressed &&
        pointInside(*highRiskControlPoint_, playerPosition);
    if (!canContinue)
    {
        highRiskActivationElapsedSeconds_ = 0.0F;
        return;
    }
    if (!std::isfinite(deltaTime) || deltaTime <= 0.0F)
    {
        return;
    }

    highRiskActivationElapsedSeconds_ =
        std::min(highRiskActivationDurationSeconds_,
                 highRiskActivationElapsedSeconds_ + deltaTime);
    if (highRiskActivationElapsedSeconds_ >= highRiskActivationDurationSeconds_)
    {
        static_cast<void>(raidSession_.triggerHighRisk());
    }
}

void GameplayWorld::updateOrdinarySurvivorRescue(
    const GameplayInput &input,
    float deltaTime,
    Vec2 playerPosition)
{
    if (hospitalEscortActor_)
    {
        const bool held = input.interactPressed || input.interactJustPressed;
        if (!held) hospitalEscortCommandHeld_ = false;
        if (!inOutdoorRaidSpace() || ordinarySurvivorRescueSecured_ || !hospitalEscortActor_->alive() ||
            !raidSession_.isActive() || player_.isControlled() || input.inventoryOpen || input.throwableModal ||
            input.freezeObservationDirection || spaceTransitionedLastUpdate_ || !held)
        {
            ordinarySurvivorRescueElapsedSeconds_ = 0.0F;
            return;
        }
        if (hospitalEscortAtHandoff())
        {
            if (!hospitalEscortCommandHeld_ && input.interactPressed && !hospitalEscortThreatened() &&
                std::isfinite(deltaTime) && deltaTime > 0.0F)
                ordinarySurvivorRescueElapsedSeconds_ = std::min(ordinarySurvivorRescueDurationSeconds_,
                    ordinarySurvivorRescueElapsedSeconds_ + deltaTime);
            else
                ordinarySurvivorRescueElapsedSeconds_ = 0.0F;
            return;
        }
        ordinarySurvivorRescueElapsedSeconds_ = 0.0F;
        if (input.interactJustPressed && !hospitalEscortCommandHeld_ && nearHospitalEscort())
        {
            hospitalEscortCommandHeld_ = true;
            hospitalEscortOrder_ = hospitalEscortOrder_ == HospitalEscortState::Following
                ? HospitalEscortState::Waiting : HospitalEscortState::Following;
            hospitalEscortActor_->setMovementOrder(hospitalEscortOrder_ == HospitalEscortState::Following
                ? FireSupportMovementOrder::Follow : FireSupportMovementOrder::Hold);
        }
        return;
    }
    if (!inOutdoorRaidSpace() || !ordinarySurvivorRescuePoint_.has_value() ||
        ordinarySurvivorRescueSecured_ || !raidSession_.isActive())
    {
        return;
    }

    const bool canContinue =
        !player_.isControlled() && !input.inventoryOpen &&
        input.interactPressed &&
        pointInside(*ordinarySurvivorRescuePoint_, playerPosition);
    if (!canContinue)
    {
        ordinarySurvivorRescueElapsedSeconds_ = 0.0F;
        return;
    }
    if (!std::isfinite(deltaTime) || deltaTime <= 0.0F)
    {
        return;
    }
    ordinarySurvivorRescueElapsedSeconds_ = std::min(
        ordinarySurvivorRescueDurationSeconds_,
        ordinarySurvivorRescueElapsedSeconds_ + deltaTime);
}

std::optional<RaidNightRendezvousView> GameplayWorld::nightRendezvousView() const noexcept
{
    if (!nightRendezvous_)
        return std::nullopt;
    auto view = *nightRendezvous_;
    view.visible = view.visible && inOutdoorRaidSpace();
    view.inRange = view.inRange && inOutdoorRaidSpace() && raidSession_.isActive();
    return view;
}

bool GameplayWorld::nightRendezvousReady() const noexcept
{
    return nightRendezvous_ && nightRendezvous_->ready && !nightRendezvous_->secured &&
        nightRendezvous_->inRange && !nightRendezvous_->interactionBlocked &&
        inOutdoorRaidSpace() && raidSession_.isActive() && !player_.isDead() &&
        !player_.isControlled();
}

bool GameplayWorld::takeNightRendezvousCommitRequest() noexcept
{
    const bool requested = std::exchange(nightRendezvousCommitRequested_, false);
    return requested && nightRendezvousReady();
}

void GameplayWorld::confirmNightRendezvous() noexcept
{
    if (nightRendezvous_ && nightRendezvous_->ready)
    {
        nightRendezvous_->secured = true;
        nightRendezvous_->inProgress = false;
    }
}

void GameplayWorld::updateNightRendezvous(
    const GameplayInput &input, float deltaTime, bool controlsSuppressed)
{
    constexpr float coverRadius = kRaidNightRendezvousCoverRadius;
    constexpr float localNoiseRadius{400.0F};
    auto &task = *nightRendezvous_;
    const Vec2 center{task.bounds.position.x + coverRadius,
                      task.bounds.position.y + coverRadius};
    const Vec2 position = playerCenter(player_);
    const float distance = distanceSquared(position, center);
    const bool outdoors = inOutdoorRaidSpace();
    task.inRange = outdoors && distance <= coverRadius * coverRadius;
    task.visible = outdoors && distance <= localNoiseRadius * localNoiseRadius &&
        activeBlockerIndex().hasLineOfSight(position, center) &&
        (!lightConeObservationEnabled() || raidBoundsObservable(
            Rect{{center.x - 12.0F, center.y - 12.0F}, {24.0F, 24.0F}}));
    task.discovered = task.discovered || task.visible;
    task.interactionBlocked = controlsSuppressed || player_.isDead() ||
        input.inventoryOpen || input.throwableModal || input.freezeObservationDirection ||
        input.nightRendezvousInteractionBlocked || spaceTransitionedLastUpdate_;
    task.enemyInRange = false;

    if (task.secured)
        return;
    if (!task.inRange)
    {
        if (!task.ready)
        {
            task.inProgress = false;
            task.remainingSeconds = kRaidNightRendezvousDurationSeconds;
            task.progress = 0.0F;
        }
        return;
    }
    if (task.ready)
    {
        if (input.interactJustPressed && !task.interactionBlocked)
        {
            nightRendezvousConsumedInteraction_ = true;
            nightRendezvousCommitRequested_ = true;
        }
        return;
    }

    const auto &enemies = activeEnemies();
    task.enemyInRange = std::any_of(enemies.begin(), enemies.end(), [&](const Enemy &enemy)
    {
        return !enemy.isDead() &&
            distanceSquared(enemyCenter(enemy), center) <= coverRadius * coverRadius;
    });
    if (task.interactionBlocked)
        return;
    if (!task.inProgress)
    {
        if (!input.interactJustPressed || !task.visible)
            return;
        task.inProgress = true;
        nightRendezvousConsumedInteraction_ = true;
        if (!task.signalSent)
        {
            publishOutdoorLocalNoise(prepareOutdoorLocalNoise(center, localNoiseRadius), center);
            task.signalSent = true;
            nightRendezvousSignaledLastUpdate_ = true;
        }
        return;
    }
    if (task.enemyInRange || !std::isfinite(deltaTime) || deltaTime <= 0.0F)
        return;

    task.remainingSeconds = std::max(0.0F, task.remainingSeconds - deltaTime);
    task.progress = 1.0F - task.remainingSeconds / kRaidNightRendezvousDurationSeconds;
    if (task.remainingSeconds == 0.0F)
    {
        task.ready = true;
        nightRendezvousCommitRequested_ = true;
    }
}

void GameplayWorld::updateCredentialInvestigation(
    const GameplayInput &input, float deltaTime,
    bool controlsSuppressedAtFrameStart)
{
    if (!credentialExtraction_ || credentialExtraction_->investigationCompleted)
        return;
    if (controlsSuppressedAtFrameStart || !input.credentialInvestigationAllowed ||
        !input.interactPressed || input.inventoryOpen || input.throwableModal ||
        input.freezeObservationDirection || spaceTransitionedLastUpdate_ ||
        raidSpacePortalInteractionInRange() || !credentialInvestigationInRange())
    {
        cancelCredentialInvestigationInteraction();
        return;
    }
    if (pendingCredentialInvestigation_ || !std::isfinite(deltaTime) || deltaTime <= 0.0F)
        return;
    const auto &definition = credentialExtraction_->definition;
    credentialInvestigationElapsedSeconds_ = std::min(
        definition.investigationDurationSeconds,
        credentialInvestigationElapsedSeconds_ + deltaTime);
    if (credentialInvestigationElapsedSeconds_ >= definition.investigationDurationSeconds)
    {
        pendingCredentialInvestigation_ = RaidCredentialInvestigationFact{
            definition.investigationPointId, activeRaidSpaceId(), playerCenter(player_)};
    }
}

std::size_t GameplayWorld::spawnHighRiskPressureWave()
{
    if (nextCombatTargetId_ ==
        std::numeric_limits<CombatTargetId>::max())
    {
        return 0U;
    }

    const std::size_t available =
        static_cast<std::size_t>(highRiskActiveEnemyCap_) -
        outdoorAliveEnemyCount();
    const std::size_t requested = std::min(
        static_cast<std::size_t>(highRiskWaveSize_),
        available);
    std::size_t spawned{};

    for (std::size_t member = 0U; member < requested; ++member)
    {
        bool found{};
        for (std::size_t attempt = 0U;
             attempt < highRiskPressureSpawns_.size();
             ++attempt)
        {
            const EnemySpawn &candidate =
                highRiskPressureSpawns_[nextHighRiskPressureSpawnIndex_];
            nextHighRiskPressureSpawnIndex_ =
                (nextHighRiskPressureSpawnIndex_ + 1U) %
                highRiskPressureSpawns_.size();
            if (!canSpawnHighRiskEnemy(candidate))
            {
                continue;
            }
            enemies_.spawn(Enemy{
                candidate.position,
                candidate.size,
                Vec2{},
                candidate.maxHealth,
                nextCombatTargetId_++, candidate.torsoArmor, candidate.variant});
            const ContentRect pressureArea =
                highRiskAdvancedResourceArea_.value_or(ContentRect{
                    candidate.position, candidate.size});
            const Vec2 pressureTarget{
                pressureArea.position.x + pressureArea.size.x * 0.5F,
                pressureArea.position.y + pressureArea.size.y * 0.5F};
            enemies_.state(enemies_.back().combatTargetId()).encounter = EnemyEncounterRuntime{
                {},
                RaidEncounterKind::Guard,
                pressureTarget};
            ++spawned;
            found = true;
            break;
        }
        if (!found ||
            nextCombatTargetId_ ==
                std::numeric_limits<CombatTargetId>::max())
        {
            break;
        }
    }
    return spawned;
}

bool GameplayWorld::canSpawnHighRiskEnemy(
    const EnemySpawn &spawn) const noexcept
{
    const Rect candidate{spawn.position, spawn.size};
    if (candidate.position.x < 0.0F ||
        candidate.position.y < 0.0F ||
        candidate.position.x + candidate.size.x > worldSize_.x ||
        candidate.position.y + candidate.size.y > worldSize_.y)
    {
        return false;
    }

    const Vec2 spawnCenter{
        spawn.position.x + spawn.size.x * 0.5F,
        spawn.position.y + spawn.size.y * 0.5F};
    if (inOutdoorRaidSpace())
    {
        const Vec2 playerPosition = playerCenter(player_);
        const float deltaX = spawnCenter.x - playerPosition.x;
        const float deltaY = spawnCenter.y - playerPosition.y;
        if (deltaX * deltaX + deltaY * deltaY <
            kMinimumHighRiskSpawnDistance *
                kMinimumHighRiskSpawnDistance)
        {
            return false;
        }
    }

    for (const BallisticBlocker &blocker : ballisticBlockers_)
    {
        if (isCollision(candidate, blocker.bounds))
        {
            return false;
        }
    }
    return std::none_of(
        enemies_.begin(),
        enemies_.end(),
        [&candidate](const Enemy &enemy)
        {
            return !enemy.isDead() &&
                   isCollision(candidate, enemy.bounds());
        });
}
