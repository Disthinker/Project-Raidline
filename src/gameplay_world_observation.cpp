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
#include "content_registry.h"
#include "hit_resolution.h"
#include "raid_space_query.h"

using namespace raidline::world_detail;

bool GameplayWorld::inOutdoorRaidSpace() const noexcept
{
    return !activeInteriorIndex_.has_value();
}

std::string_view GameplayWorld::activeRaidSpaceDisplayName() const noexcept
{
    if (activeInteriorIndex_.has_value())
    {
        return interiors_[*activeInteriorIndex_].displayName;
    }
    return "Outdoor";
}

Vec2 GameplayWorld::raidSpaceWorldSize() const noexcept
{
    return activeWorldSize();
}

void GameplayWorld::updateObservationLight(float seconds)
{
    const auto environment =
        activeInteriorIndex_
            ? interiors_[*activeInteriorIndex_].lightEnvironment
            : (raidDaylight_ ? RaidLightEnvironment::DayOutdoor
                             : RaidLightEnvironment::NightOutdoor);
    const auto target = raidSightParameters(environment);
    if (observationLightSpace_ != activeRaidSpaceId())
    {
        observationLightSpace_ = activeRaidSpaceId();
        observationLightEnvironment_ = environment;
        observationParameters_ = observationTransitionStart_ = target;
        observationLightTransitionSeconds_ = 0.5F;
        return;
    }
    if (observationLightEnvironment_ != environment)
    {
        observationLightEnvironment_ = environment;
        observationTransitionStart_ = observationParameters_;
        observationLightTransitionSeconds_ = 0;
    }
    if (std::isfinite(seconds) && seconds > 0)
        observationLightTransitionSeconds_ =
            std::min(0.5F, observationLightTransitionSeconds_ + seconds);
    const float t = observationLightTransitionSeconds_ / 0.5F;
    observationParameters_ = {
        observationTransitionStart_.angleDegrees +
            (target.angleDegrees - observationTransitionStart_.angleDegrees) *
                t,
        observationTransitionStart_.maximumDistance +
            (target.maximumDistance -
             observationTransitionStart_.maximumDistance) *
                t};
}

RaidLightEnvironment GameplayWorld::spaceLightEnvironment() const noexcept
{
    return activeInteriorIndex_ ? interiors_[*activeInteriorIndex_].lightEnvironment :
        (raidDaylight_ ? RaidLightEnvironment::DayOutdoor : RaidLightEnvironment::NightOutdoor);
}

RaidLightEnvironment GameplayWorld::currentObservationEnvironment() const noexcept
{
    return lightConeObservationEnabled() ? spaceLightEnvironment() : RaidLightEnvironment::WeakIndoor;
}

RaidSightParameters GameplayWorld::currentObservationParameters() const noexcept
{
    const auto optic = activeWeaponOptic();
    if (!lightConeObservationEnabled_ && optic == WeaponOpticMode::None)
        return {360, 0};
    auto ambient = observationLightSpace_ == activeRaidSpaceId()
        ? observationParameters_ : raidSightParameters(currentObservationEnvironment());
    if (nightVisionOutdoor_.maximumDistance > 0)
    {
        const auto environment = currentObservationEnvironment();
        if (environment != RaidLightEnvironment::DayOutdoor)
        {
            const auto powered = environment == RaidLightEnvironment::WeakIndoor
                ? nightVisionIndoor_ : nightVisionOutdoor_;
            ambient.angleDegrees = std::max(ambient.angleDegrees, powered.angleDegrees);
            ambient.maximumDistance = std::max(ambient.maximumDistance, powered.maximumDistance);
        }
    }
    if (optic == WeaponOpticMode::None)
        return ambient;
    const auto environment = inOutdoorRaidSpace()
        ? currentObservationEnvironment() : RaidLightEnvironment::WeakIndoor;
    return raidOpticSightParameters(ambient, environment, optic);
}

Vec2 GameplayWorld::currentObservationDirection() const noexcept
{
    if (!lightConeObservationEnabled()) return {1, 0};
    Vec2 direction = observationDirectionFrozen_ ? observationDirection_ : weaponAimDirection();
    const float length=std::hypot(direction.x,direction.y);
    return std::isfinite(length) && length>0.0001F ? Vec2{direction.x/length,direction.y/length} : observationDirection_;
}

void GameplayWorld::setNightVision(RaidSightParameters outdoor, RaidSightParameters indoor) noexcept
{
    nightVisionOutdoor_ = nightVisionSupported() ? outdoor : RaidSightParameters{};
    nightVisionIndoor_ = nightVisionSupported() ? indoor : RaidSightParameters{};
}

void GameplayWorld::setWeaponLight(std::uint64_t device, std::uint64_t battery, float angle, float distance, float radius) noexcept
{
    const bool active = lightConeObservationEnabled_ && device && battery && std::isfinite(angle) && angle>0 && angle<=180 && std::isfinite(distance) && distance>0 && distance<=1500;
    weaponLightDevice_=active?device:0; weaponLightBattery_=active?battery:0;
    weaponLightAngle_=active?angle:0; weaponLightDistance_=active?distance:0;
    const float background=active && std::isfinite(radius)?std::clamp(radius,0.0F,200.0F):0;
    if (background!=weaponLightBackgroundRadius_) indoorObservationCacheReady_=false;
    weaponLightBackgroundRadius_=background;
}

const std::shared_ptr<const RaidIlluminationCoverage> &
GameplayWorld::activeThrownIlluminationCoverage() const
{
    static const std::shared_ptr<const RaidIlluminationCoverage> inactive;
    const auto &source = thrownIllumination_.source();
    if (!source || !raidSession_.isActive() || source->landing.space != activeRaidSpaceId())
        return inactive;
    const auto &landing = source->landing;
    return getRaidIlluminationCoverage(thrownIlluminationCoverage_, activeBlockerIndex(),
        landing.space, activeGeometryRevision_, landing.effectIdentity, landing.point, landing.use.radius);
}

const std::array<RaidVisibilityProjection, 2> &
GameplayWorld::thrownIlluminationBackgroundObservations() const
{
    static const std::array<RaidVisibilityProjection, 2> inactive;
    const auto &coverage = activeThrownIlluminationCoverage();
    return coverage ? coverage->fans : inactive;
}

RaidIlluminationObservationKey GameplayWorld::currentThrownIlluminationObservation() const
{
    // Use the map's own observation capability, not an optic temporarily
    // enabling observation on a map whose ordinary sight rules stay unchanged.
    if (!thrownIllumination_.source() || !lightConeObservationEnabled_ ||
        !isDarkForNightVision())
        return {};
    const auto &coverage = activeThrownIlluminationCoverage();
    if (!coverage)
        return {};
    const auto &optic = weaponOpticView();
    return raidIlluminationObservationKey(coverage, optic ? &*optic : nullptr,
        weaponAimWorldPosition());
}

float GameplayWorld::thrownIlluminationGlareSeconds() const noexcept
{
    const auto &source = thrownIllumination_.source();
    return source && source->nightVisionGlareTriggered &&
        source->landing.space == activeRaidSpaceId() && nightVisionOutdoor_.maximumDistance > 0 &&
        isDarkForNightVision() ? thrownIlluminationGlareSeconds_ : 0.0F;
}

void GameplayWorld::updateThrownIlluminationGlare(float seconds)
{
    const auto &source = thrownIllumination_.source();
    if (!source)
    {
        thrownIlluminationGlareSeconds_ = 0.0F;
        return;
    }
    thrownIlluminationGlareSeconds_ = std::max(
        0.0F, thrownIlluminationGlareSeconds_ - seconds);
    if (source->nightVisionGlareTriggered || source->landing.space != activeRaidSpaceId() ||
        nightVisionOutdoor_.maximumDistance <= 0 || !isDarkForNightVision())
        return;
    const auto center = playerCenter(player_);
    const auto point = source->landing.point;
    const float dx = point.x - center.x, dy = point.y - center.y;
    if (dx * dx + dy * dy > 120.0F * 120.0F)
        return;
    const auto &observation = raidObservation();
    if (!observation.illuminationKey.insideLens(point) || !observation.pointVisible(point))
        return;
    thrownIllumination_.markNightVisionGlareTriggered();
    thrownIlluminationGlareSeconds_ = 0.35F;
}

RaidObservationKey GameplayWorld::raidObservationKey() const
{
    const auto parameters = currentObservationParameters();
    return {activeRaidSpaceId(),
            playerCenter(player_),
            currentObservationDirection(),
            parameters.angleDegrees,
            parameters.maximumDistance,
            currentObservationEnvironment(),
            activeGeometryRevision_, weaponLightDevice_, weaponLightBattery_, weaponLightAngle_, weaponLightDistance_,
            currentThrownIlluminationObservation(), activeSmokeSight_};
}

const RaidVisibilityProjection &GameplayWorld::indoorObservation() const
{
    const Vec2 center = playerCenter(player_);
    if (!isAlphaRaidWorld())
    {
        indoorObservationCache_.valid = false;
        indoorObservationCacheReady_ = false;
        return indoorObservationCache_;
    }
    const auto direction = currentObservationDirection();
    const auto parameters = currentObservationParameters();
    const auto illumination = currentThrownIlluminationObservation();
    // Compare borrowed space identity and scalar parameters on the hot path.
    // Only a rebuild or a submitted command needs an owned context string.
    if (!indoorObservationCacheReady_ ||
        indoorObservationCache_.spaceId != activeRaidSpaceId() ||
        indoorObservationCache_.observer.x != center.x ||
        indoorObservationCache_.observer.y != center.y ||
        indoorObservationCache_.direction.x != direction.x ||
        indoorObservationCache_.direction.y != direction.y ||
        indoorObservationCache_.angleDegrees != parameters.angleDegrees ||
        indoorObservationCache_.maximumDistance != parameters.maximumDistance ||
        indoorObservationCache_.environment !=
            currentObservationEnvironment() ||
        indoorObservationCache_.geometryRevision != activeGeometryRevision_ || indoorObservationCache_.lightAssetId != weaponLightDevice_ ||
        indoorObservationCache_.lightBatteryId != weaponLightBattery_ || indoorObservationCache_.lightAngleDegrees != weaponLightAngle_ ||
        indoorObservationCache_.lightDistance != weaponLightDistance_ ||
        indoorObservationCache_.illuminationKey != illumination)
    {
        const RaidObservationKey key{activeRaidSpaceId(), center, direction, parameters.angleDegrees,
            parameters.maximumDistance, currentObservationEnvironment(), activeGeometryRevision_, weaponLightDevice_,
            weaponLightBattery_, weaponLightAngle_, weaponLightDistance_, illumination, activeSmokeSight_};
        enemyObservationCache_.clear();
        enemyObservationIndexReady_ = false;
        if (lightConeObservationEnabled())
            indoorObservationCache_ = buildRaidSpaceConeVisibility(
                activeBlockerIndex(), key, &observationWork_);
        else if (!inOutdoorRaidSpace())
        {
            indoorObservationCache_ = buildRaidSpaceVisibility(
                activeBlockerIndex(), activeRaidSpaceId(), center);
            indoorObservationCache_.geometryRevision = activeGeometryRevision_;
        }
        else
        {
            // Out-of-scope activities retain their existing unobstructed
            // presentation, but submissions still receive a current context.
            indoorObservationCache_ = {};
            indoorObservationCache_.spaceId = activeRaidSpaceId();
            indoorObservationCache_.observer = center;
            indoorObservationCache_.worldSize = activeWorldSize();
            indoorObservationCache_.geometryRevision = activeGeometryRevision_;
            const auto size = activeWorldSize();
            indoorObservationCache_.boundary = {
                {0, 0}, {size.x, 0}, size, {0, size.y}};
            indoorObservationCache_.valid = true;
        }
        if (illumination.source)
            addRaidIlluminatedObservation(indoorObservationCache_, activeBlockerIndex(),
                key, &observationWork_);
        indoorObservationCache_.smoke = activeSmokeSight_;
        observationBoundsQuery_ =
            RaidVisibilityBoundsQuery{indoorObservationCache_};
        weaponLightBackgroundCache_ = {};
        if (weaponLightDevice_ && weaponLightBackgroundRadius_>0)
            for (std::size_t side=0; side<2; ++side)
            {
                RaidObservationKey near{activeRaidSpaceId(), center, {side ? -1.0F : 1.0F,0}, 180,
                                        weaponLightBackgroundRadius_, currentObservationEnvironment(),activeGeometryRevision_};
                RaidObservationWork nearWork;
                weaponLightBackgroundCache_[side]=buildRaidSpaceConeVisibility(activeBlockerIndex(),near,&nearWork);
                observationWork_.localBlockers+=nearWork.localBlockers; observationWork_.rays+=nearWork.rays;
                observationWork_.blockerTests+=nearWork.blockerTests;
            }
        ++indoorObservationBuildCount_;
        indoorObservationCacheReady_ = true;
    }
    return indoorObservationCache_;
}

bool GameplayWorld::raidBoundsObservable(Rect bounds) const
{
    if (!isAlphaRaidWorld())
        return true;
    static_cast<void>(indoorObservation());
    return observationBoundsQuery_.boundsVisible(bounds);
}

HitFeedbackPresentationSnapshot GameplayWorld::observableHitFeedback() const
{
    auto feedback = hitFeedbackPresentation();
    if (!isAlphaRaidWorld() || !lightConeObservationEnabled())
        return feedback;
    const auto visible = [&](const std::optional<HitFeedbackSource> &source)
    {
        if (!source || source->targetId == kInvalidCombatTargetId ||
            !raidObservation().pointVisible(source->position))
            return false;
        // Removed targets retain the actual impact fact; living targets must
        // still be observable at their current position. Never infer a hit.
        return source->targetKilled || raidEnemyObservable(source->targetId);
    };
    if (!visible(feedback.semanticSource))
    {
        feedback.remainingSeconds = 0;
        feedback.semantic = HitSemantic::Normal;
    }
    if (!visible(feedback.armorSource))
    {
        feedback.armorFeedbackSeconds = 0;
        feedback.armorBroken = false;
    }
    return feedback;
}

bool GameplayWorld::raidEnemyObservable(CombatTargetId id) const
{
    if (!lightConeObservationEnabled())
    {
        const Enemy *found = activeEnemies().find(id);
        return found && raidBoundsObservable(found->bounds());
    }
    static_cast<void>(raidObservation()); // Refresh pose/light/space before
                                          // cached eligibility.
    const auto &roster = activeEnemies().view();
    if (!enemyObservationIndexReady_)
    {
        // Spawns usually append increasing IDs. Restored or reordered actors
        // still need the same stable-ID index, independent of roster order.
        enemyObservationCache_.resize(roster.size());
        auto *const entries = enemyObservationCache_.data();
        const auto *const actors = roster.data();
        bool ordered = true;
        for (std::size_t position = 0; position < roster.size(); ++position)
        {
            const auto target = actors[position].combatTargetId();
            entries[position] = {target, {}, false, false, position};
            if (position && target < entries[position - 1].id)
                ordered = false;
        }
        if (!ordered)
            std::sort(entries, entries + roster.size(),
                      [](const auto &a, const auto &b) { return a.id < b.id; });
        enemyObservationIndexReady_ = true;
    }
    if (enemyObservationCache_.empty())
        return false;
    auto *const first = enemyObservationCache_.data();
    auto *const end = first + enemyObservationCache_.size();
    const auto cached = std::lower_bound(first, end, id,
        [](const auto &entry, CombatTargetId target) { return entry.id < target; });
    if (cached == end || cached->id != id || cached->position >= roster.size())
        return false;
    const Enemy *found = &roster[cached->position];
    if (found->combatTargetId() != id || found->isDead())
        return false;
    const auto bounds = found->bounds();
    if (cached->computed)
    {
        const auto previous = cached->bounds;
        if (previous.position.x == bounds.position.x &&
            previous.position.y == bounds.position.y &&
            previous.size.x == bounds.size.x &&
            previous.size.y == bounds.size.y)
            return cached->observable;
    }
    ++enemyObservationSolveCount_;
    const bool observable = observationBoundsQuery_.boundsVisible(bounds);
    cached->bounds = bounds;
    cached->observable = observable;
    cached->computed = true;
    return observable;
}

std::optional<Rect> GameplayWorld::visibleLostWeaponCarrier() const
{
    if (!lostWeaponPursuitFallback_ || lostWeaponCarrierDeath_ ||
        !inOutdoorRaidSpace() || !raidSession_.isActive() || player_.isDead())
    {
        return std::nullopt;
    }
    const Enemy *carrier = enemies_.find(lostWeaponCarrierId_);
    if (!carrier || !activeBlockerIndex().hasLineOfSight(playerCenter(player_), enemyCenter(*carrier)) ||
        !raidEnemyObservable(lostWeaponCarrierId_))
    {
        return std::nullopt;
    }
    return carrier->bounds();
}

bool GameplayWorld::lostWeaponCorpseObservable() const
{
    if (!lostWeaponCarrierDeath_ || !inOutdoorRaidSpace() || !raidSession_.isActive() ||
        player_.isDead())
    {
        return false;
    }
    const Vec2 point = *lostWeaponCarrierDeath_;
    return activeBlockerIndex().hasLineOfSight(playerCenter(player_), point) &&
        raidBoundsObservable(centeredBounds(point, kLostWeaponCorpseHalfSize));
}

std::vector<RaidSpacePortalProjection>
GameplayWorld::visibleRaidSpacePortals() const
{
    std::vector<RaidSpacePortalProjection> result;
    const Vec2 center = playerCenter(player_);
    if (activeInteriorIndex_.has_value())
    {
        const InteriorRuntime &interior = interiors_[*activeInteriorIndex_];
        result.push_back(RaidSpacePortalProjection{
            interior.id,
            "Outdoor",
            interior.interiorExit,
            true,
            pointInside(interior.interiorExit, center)});
        return result;
    }
    result.reserve(interiors_.size());
    for (const InteriorRuntime &interior : interiors_)
    {
        if (tacticalMap_.specialLocationVisible(interior.id))
        {
            result.push_back(RaidSpacePortalProjection{
                interior.id,
                interior.displayName,
                interior.exteriorEntrance,
                false,
                pointInside(interior.exteriorEntrance, center)});
        }
    }
    return result;
}

bool GameplayWorld::raidSpacePortalInteractionInRange() const noexcept
{
    if (!raidSession_.isActive())
    {
        return false;
    }
    const Vec2 center = playerCenter(player_);
    if (activeInteriorIndex_.has_value())
    {
        return pointInside(
            interiors_[*activeInteriorIndex_].interiorExit, center);
    }
    return std::any_of(
        interiors_.begin(), interiors_.end(),
        [&](const InteriorRuntime &interior)
        { return pointInside(interior.exteriorEntrance, center); });
}

float GameplayWorld::worldWidth() const noexcept
{
    return activeWorldSize().x;
}

float GameplayWorld::worldHeight() const noexcept
{
    return activeWorldSize().y;
}

Vec2 GameplayWorld::activeWorldSize() const noexcept
{
    return activeInteriorIndex_.has_value()
        ? interiors_[*activeInteriorIndex_].worldSize
        : worldSize_;
}

EnemyRoster<GameplayWorld::EnemyAttachedState> &GameplayWorld::activeEnemies() noexcept
{
    return activeInteriorIndex_.has_value()
        ? interiors_[*activeInteriorIndex_].enemies
        : enemies_;
}

const EnemyRoster<GameplayWorld::EnemyAttachedState> &GameplayWorld::activeEnemies() const noexcept
{
    return activeInteriorIndex_.has_value()
        ? interiors_[*activeInteriorIndex_].enemies
        : enemies_;
}

const std::vector<BallisticBlocker> &
GameplayWorld::activeBallisticBlockers() const noexcept
{
    return activeInteriorIndex_.has_value()
        ? interiors_[*activeInteriorIndex_].ballisticBlockers
        : ballisticBlockers_;
}

const RaidSpaceBlockerIndex &
GameplayWorld::activeBlockerIndex() const noexcept
{
    const std::optional<RaidSpaceBlockerIndex> &index =
        activeInteriorIndex_.has_value()
            ? interiors_[*activeInteriorIndex_].blockerIndex
            : outdoorBlockerIndex_;
    if (!index.has_value())
    {
        std::terminate();
    }
    return *index;
}

std::size_t &GameplayWorld::activeNavigationScheduleCursor() noexcept
{
    return activeInteriorIndex_.has_value()
        ? interiors_[*activeInteriorIndex_].navigationScheduleCursor
        : outdoorNavigationScheduleCursor_;
}

RaidSpaceNavigationField *
GameplayWorld::activeNavigationField(Vec2 actorSize)
{
    const RaidSpaceDefinitionId &spaceId = activeRaidSpaceId();
    auto &cache = inOutdoorRaidSpace() && roadBlockade_ &&
            roadBlockade_->phase == RaidRoadBlockadePhase::Closed
        ? roadBlockade_->closedNavigationFields
        : navigationFieldCache_;
    const auto found = std::find_if(
        cache.begin(),
        cache.end(),
        [&](const NavigationFieldCache &candidate)
        {
            return candidate.spaceId == spaceId &&
                   candidate.actorSize.x == actorSize.x &&
                   candidate.actorSize.y == actorSize.y;
        });
    if (found != cache.end())
    {
        return &found->field;
    }

    std::optional<RaidSpaceNavigationField> field =
        RaidSpaceNavigationField::build(
            actorSize,
            activeWorldSize(),
            activeBallisticBlockers(),
            2.0F);
    if (!field.has_value())
    {
        return nullptr;
    }
    cache.push_back(NavigationFieldCache{spaceId, actorSize, std::move(*field)});
    return &cache.back().field;
}

void GameplayWorld::cacheNavigationFieldsForSpace(
    const RaidSpaceDefinitionId &spaceId,
    Vec2 worldSize,
    std::span<const BallisticBlocker> blockers,
    std::span<const Enemy> enemies)
{
    for (const Enemy &enemy : enemies)
        cacheNavigationFieldForSpace(navigationFieldCache_, spaceId, enemy.size(), worldSize, blockers);
}

void GameplayWorld::cacheNavigationFieldForSpace(
    std::vector<NavigationFieldCache> &cache,
    const RaidSpaceDefinitionId &spaceId,
    Vec2 actorSize,
    Vec2 worldSize,
    std::span<const BallisticBlocker> blockers)
{
    const bool alreadyCached = std::any_of(cache.begin(), cache.end(),
        [&](const NavigationFieldCache &candidate)
        {
            return candidate.spaceId == spaceId &&
                candidate.actorSize.x == actorSize.x &&
                candidate.actorSize.y == actorSize.y;
        });
    if (alreadyCached)
        return;

    if (auto field = RaidSpaceNavigationField::build(actorSize, worldSize, blockers, 2.0F))
        cache.push_back(NavigationFieldCache{spaceId, actorSize, std::move(*field)});
}

std::size_t GameplayWorld::outdoorAliveEnemyCount() const noexcept
{
    return static_cast<std::size_t>(std::count_if(
        enemies_.begin(), enemies_.end(),
        [](const Enemy &enemy) { return !enemy.isDead(); }));
}

bool GameplayWorld::tryTransitionRaidSpace(
    const GameplayInput &input,
    const std::function<bool()> &beforeSpaceTransition)
{
    if (grenade_.active() || !input.interactJustPressed || input.inventoryOpen ||
        player_.isControlled() || !raidSession_.isActive())
    {
        return false;
    }
    const Vec2 center = playerCenter(player_);
    const auto transferSupport = [&](ContentRect entrance, std::optional<std::size_t> destination,
        Vec2 playerLanding, const RaidSpaceBlockerIndex &destinationBlockers, std::span<const Enemy> occupants)
    {
        std::array<Rect, 3> occupied{};
        std::size_t count{};
        for (std::size_t i{}; i < squad_.size(); ++i)
            if (squad_[i] && squadInteriors_[i] == destination)
                occupied[count++] = squad_[i]->bounds();
        for (std::size_t i{}; i < squad_.size(); ++i)
        {
            auto &actor = squad_[i];
            if (!actor || squadInteriors_[i] != activeInteriorIndex_ || !actor->alive()) continue;
            // A report remains valid only within one continuous observation in one space.
            if (i == 2) actor->clearSpatialTransient();
            if (actor->view().movementOrder == FireSupportMovementOrder::Hold) continue;
            constexpr float reach = 96.0F;
            const auto companion = actor->center();
            const auto gate = nearestPointOnRect(entrance, companion);
            const auto &walls = activeBlockerIndex();
            if (distanceSquared(companion, gate) > reach * reach ||
                !fireSupportCanPass(companion, gate, walls) || !walls.hasLineOfSight(companion, center)) continue;
            const auto landing = fireSupportLanding({playerLanding, {player_.size(), player_.size()}},
                destinationBlockers, occupants, true, std::span{occupied}.first(count));
            if (!landing) continue;
            for (Enemy &enemy : activeEnemies())
                if (actor->hasAttackLock(enemy.combatTargetId())) enemy.cancelAttackOnDepartedTarget();
            actor->setPosition(*landing);
            actor->leaveSpace();
            squadInteriors_[i] = destination;
            occupied[count++] = actor->bounds();
        }
    };
    if (activeInteriorIndex_.has_value())
    {
        InteriorRuntime &interior = interiors_[*activeInteriorIndex_];
        if (!pointInside(interior.interiorExit, center))
        {
            return false;
        }
        if (beforeSpaceTransition && !beforeSpaceTransition()) return false;
        transferSupport(interior.interiorExit, std::nullopt, interior.exteriorReturn, *outdoorBlockerIndex_, enemies_.view());
        activeInteriorIndex_.reset();
        activeGeometryRevision_ = outdoorGeometryRevision_;
        static_cast<void>(player_.setPosition(interior.exteriorReturn));
    }
    else
    {
        const auto interior = std::find_if(
            interiors_.begin(), interiors_.end(),
            [&](const InteriorRuntime &candidate)
            { return pointInside(candidate.exteriorEntrance, center); });
        if (interior == interiors_.end())
        {
            return false;
        }
        if (beforeSpaceTransition && !beforeSpaceTransition()) return false;
        const auto destination = static_cast<std::size_t>(std::distance(interiors_.begin(), interior));
        transferSupport(interior->exteriorEntrance, destination, interior->interiorSpawn, *interior->blockerIndex,
                        interior->enemies.view());
        activeInteriorIndex_ = destination;
        activeGeometryRevision_ = interior->geometryRevision;
        static_cast<void>(player_.setPosition(interior->interiorSpawn));
    }
    clearSpatialTransientPresentation();
    shooting_.relocate(
        center,
        playerCenter(player_),
        activeWorldSize(),
        input.aimViewport);
    return true;
}

void GameplayWorld::clearSpatialTransientPresentation() noexcept
{
    melee_.cancelHeavyCharge();
    melee_.clearSwingPresentation();
    shooting_.clearSpatialTransientPresentation();
    shooting_.cancelWeaponOptic();
    clearScavengerAim();
    pendingPlayerDamageObservations_.clear();
}
