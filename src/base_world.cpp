#include "base_world.h"
#include "home_town_spatial.h"
#include "enemy_attack_contact.h"
#include "base_defense_positions.h"
#include "home_town_progress.h"
#include "raid_camera.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <utility>
#include <vector>

#include "collision.h"

namespace
{
struct FacilityBinding
{
    BaseFacilityKind kind;
    std::string_view id;
    bool placeable;
};

constexpr FacilityBinding facilityBindings[]{
    {BaseFacilityKind::Storage, "base_facility.warehouse", true},
    {BaseFacilityKind::Supply, "base_facility.supply", false},
    {BaseFacilityKind::Allocation, "base_facility.allocation", false},
    {BaseFacilityKind::Medical, "base_facility.medical", true},
    {BaseFacilityKind::Dormitory, "base_facility.dormitory", true},
    {BaseFacilityKind::KitchenWater, "base_facility.kitchen_water", true},
    {BaseFacilityKind::Workshop, "base_facility.workshop", true},
    {BaseFacilityKind::RaidGate, "base_facility.raid_gate", false},
    {BaseFacilityKind::Generator, "base_facility.generator", true}};

bool pointInside(Vec2 point, const ContentRect &rect) noexcept
{
    return point.x >= rect.position.x && point.y >= rect.position.y &&
        point.x <= rect.position.x + rect.size.x &&
        point.y <= rect.position.y + rect.size.y;
}

float resolveHorizontalMovement(
    Vec2 position,
    Vec2 size,
    float desiredX,
    const RaidSpaceBlockerIndex &index,
    const std::vector<std::size_t> &candidates) noexcept
{
    float resolvedX = desiredX;
    for (const std::size_t candidate : candidates)
    {
        resolvedX = resolveHorizontalCollision(
            Rect{position, size},
            resolvedX,
            index.blockerBounds(candidate));
    }
    return resolvedX;
}

float resolveVerticalMovement(
    Vec2 position,
    Vec2 size,
    float desiredY,
    const RaidSpaceBlockerIndex &index,
    const std::vector<std::size_t> &candidates) noexcept
{
    float resolvedY = desiredY;
    for (const std::size_t candidate : candidates)
    {
        resolvedY = resolveVerticalCollision(
            Rect{position, size},
            resolvedY,
            index.blockerBounds(candidate));
    }
    return resolvedY;
}

bool finiteRect(ContentRect bounds) noexcept
{
    return std::isfinite(bounds.position.x) &&
        std::isfinite(bounds.position.y) &&
        std::isfinite(bounds.size.x) && std::isfinite(bounds.size.y) &&
        bounds.size.x > 0.0F && bounds.size.y > 0.0F;
}

void reserveTownDoorLandings(const HomeRegionLayout &layout,std::vector<ContentRect> &blockers)
{
    if (layout.layoutVersion!=kFixedHomeTownLayout) return;
    for (const auto &room:homeTownRooms()) {
        for (const auto &door:room.doors) {
            if (!pointInside(door.outdoorPoint,layout.baseParcel)) continue;
            blockers.push_back({{door.outdoorPoint.x-44,door.outdoorPoint.y-48},{88,96}});
        }
    }
}

// Skip the fields, west food store and all three return lanes. Occupied
// approaches are offset from door anchors so a player on foot can bypass them.
constexpr std::array<Vec2,5> kTownGuardPosts{{
    {10560,2320}, {11520,6245}, {7500,3180}, {10010,4575}, {9340,6040}
}};
constexpr unsigned kFirstTownGuard=20001;

bool streetGuard(CombatTargetId id) noexcept
{
    return id>=kFirstTownGuard && id<kFirstTownGuard+kTownGuardPosts.size();
}

std::vector<HomeTownEnemyState> streetSnapshots(const EnemyRoster<Vec2> &street)
{
    std::vector<HomeTownEnemyState> result;
    for (const auto &enemy:street)
        if (streetGuard(enemy.combatTargetId()))
            result.push_back({static_cast<std::uint32_t>(enemy.combatTargetId()),enemy.position(),enemy.health()});
    return result;
}

void restoreStreetGuards(EnemyRoster<Vec2> &roster,std::span<const HomeTownEnemyState> saved,
                         bool initialized)
{
    for (unsigned i=0;i<kTownGuardPosts.size();++i) {
        const auto localId=kFirstTownGuard+i;
        const auto post=kTownGuardPosts[i];
        Vec2 position=post;
        constexpr int maximumHealth=12;
        int health=maximumHealth;
        if (initialized) {
            const auto state=std::ranges::find(saved,localId,&HomeTownEnemyState::localId);
            if (state==saved.end() || state->health<=0) continue;
            position=state->position;
            health=std::min(maximumHealth,state->health);
        }
        Enemy guard{position,{46,52},{},maximumHealth,localId,std::nullopt,ordinaryEnemyVariantSnapshot()};
        if (health<maximumHealth) static_cast<void>(guard.takeDamage(maximumHealth-health,EnemyImpactReaction::None));
        roster.spawn(std::move(guard),post);
    }
}

std::string defenseLayoutIdentity(const HomeRegionLayout &layout,
    const std::vector<BallisticBlocker> &blockers)
{
    std::uint64_t h=layout.layoutHash;
    for (const auto &b:blockers) {
        for (float f:{b.bounds.position.x,b.bounds.position.y,b.bounds.size.x,b.bounds.size.y}) {
            h^=std::bit_cast<std::uint32_t>(f);h*=1099511628211ULL;
        }
    }
    return "home-defense-layout-"+std::to_string(h);
}
}

BaseWorld::BaseWorld()
{
    rebuildSite("regional_base_site.greyline_yard");
}

void BaseWorld::configureSite(std::string_view siteDefinitionId)
{
    configureSite(siteDefinitionId, {});
}

BaseFacilityAccessGeometry baseFacilityAccessGeometry(
    const BaseFacility &facility) noexcept
{
    return projectBaseFacilityAccessGeometry(
        {facility.bounds.position.x + facility.bounds.size.x * 0.5F,
         facility.bounds.position.y + facility.bounds.size.y * 0.5F},
        facility.bounds.size);
}

std::optional<BaseFacilityDefinitionId> baseFacilityPlacementId(BaseFacilityKind kind)
{
    for (const auto &binding : facilityBindings)
        if (binding.placeable && binding.kind == kind)
            return BaseFacilityDefinitionId{std::string{binding.id}};
    return std::nullopt;
}

std::optional<BaseFacilityKind> baseFacilityPlacementKind(
    const BaseFacilityDefinitionId &definitionId) noexcept
{
    for (const auto &binding : facilityBindings)
        if (binding.placeable && binding.id == definitionId.value())
            return binding.kind;
    return std::nullopt;
}

std::optional<BaseFacilityWorkSocketProjection>
baseFacilityWorkSocket(const BaseFacility &facility) noexcept
{
    if (facility.kind == BaseFacilityKind::Generator) return std::nullopt;
    const auto definitionId = baseFacilityPlacementId(facility.kind);
    if (!definitionId) return std::nullopt;
    return projectBaseFacilityWorkSocket(
        *definitionId,
        {facility.bounds.position.x + facility.bounds.size.x * 0.5F,
         facility.bounds.position.y + facility.bounds.size.y * 0.5F},
        facility.bounds.size);
}

void BaseWorld::configureSite(
    std::string_view siteDefinitionId,
    std::vector<BaseFacilitySpatialOverride> overrides,
    std::string plotId, std::uint32_t layoutVersion)
{
    // Queue outcomes remain authoritative in Profile. Their new spatial
    // geometry takes effect after this frozen defense activity concludes.
    if (baseDefense_) return;
    const std::string normalized = siteDefinitionId.empty()
        ? "regional_base_site.greyline_yard" : std::string{siteDefinitionId};
    if (normalized != siteDefinitionId_ || overrides != facilityOverrides_ ||
        plotId != plotId_ || (!plotId.empty() && layoutVersion != foundingLayoutVersion_))
    {
        const bool sameSite = normalized == siteDefinitionId_;
        const auto *previousRoom = sameSite && plotId == plotId_ ? townRoom_ : nullptr;
        const auto previousRoomEnemies = previousRoom ? townRoomEnemySnapshots() : std::vector<HomeTownEnemyState>{};
        const bool keepStreet = sameSite && layout_.layoutVersion == kFixedHomeTownLayout &&
            layoutVersion == kFixedHomeTownLayout;
        const auto previousStreet = keepStreet ? streetSnapshots(townRoom_ ? parkedOutdoorEnemies_ : perimeterEnemies_) : std::vector<HomeTownEnemyState>{};
        const unsigned retainedStage = sameSite ? townClearanceStage_ : 0U;
        if (!keepStreet) townSupplyDoorOpen_ = false;
        if (!sameSite || plotId != plotId_) thrownIllumination_.clear();
        const Vec2 previousPlayerPosition = playerPosition_;
        facilityOverrides_ = std::move(overrides);
        plotId_ = std::move(plotId);
        foundingLayoutVersion_ = layoutVersion;
        rebuildSite(normalized);
        if (keepStreet) {
            perimeterEnemies_.reset();
            restoreStreetGuards(perimeterEnemies_,previousStreet,true);
        }
        setTownClearanceStage(retainedStage);
        if (previousRoom) {
            static_cast<void>(setTownRoom(previousRoom->id,
                {previousPlayerPosition.x + playerSize_.x / 2, previousPlayerPosition.y + playerSize_.y / 2},
                previousRoomEnemies, true));
        } else if (sameSite)
        {
            playerPosition_ = previousPlayerPosition;
            shooting_.reanchor(
                {playerPosition_.x + playerSize_.x * 0.5F,
                 playerPosition_.y + playerSize_.y * 0.5F},
                playerFacingDirection_, layout_.worldSize);
        }
    }
}

void BaseWorld::rebuildSite(std::string_view siteDefinitionId)
{
    townRoom_ = nullptr;
    parkedOutdoorEnemies_.reset();
    townClearanceStage_ = 0;
    siteDefinitionId_ = siteDefinitionId;
    spaceId_ = RaidSpaceDefinitionId{"base_space." + siteDefinitionId_};
    groundBlockers_.clear();
    configuredFortifications_.reset();
    dailyFortifications_ = {};
    layout_ = plotId_.empty() ? generateHomeRegionLayout(siteDefinitionId_)
        : generateFoundingHomeRegionLayout(siteDefinitionId_, plotId_, foundingLayoutVersion_);
    walkableBounds_ = Rect{{24.0F, 24.0F},
                           {layout_.worldSize.x - 48.0F,
                            layout_.worldSize.y - 48.0F}};
    const Vec2 origin = layout_.baseParcel.position;
    facilities_ = {
        BaseFacility{BaseFacilityKind::Storage,
                     {{origin.x + 80.0F, origin.y + 220.0F},
                      {300.0F, 220.0F}}},
        BaseFacility{BaseFacilityKind::Supply,
                     {{origin.x + 1220.0F, origin.y + 220.0F},
                      {300.0F, 220.0F}}},
        BaseFacility{BaseFacilityKind::Allocation,
                     {{origin.x + 80.0F, origin.y + 760.0F},
                      {300.0F, 180.0F}}},
        BaseFacility{BaseFacilityKind::Medical,
                     {{origin.x + 1220.0F, origin.y + 760.0F},
                      {300.0F, 180.0F}}},
        BaseFacility{BaseFacilityKind::Dormitory,
                     {{origin.x + 460.0F, origin.y + 790.0F},
                      {270.0F, 150.0F}}},
        BaseFacility{BaseFacilityKind::KitchenWater,
                     {{origin.x + 450.0F, origin.y + 310.0F},
                      {300.0F, 180.0F}}, false},
        BaseFacility{BaseFacilityKind::Workshop,
                     {{origin.x + 870.0F, origin.y + 520.0F},
                      {270.0F, 170.0F}}},
        BaseFacility{BaseFacilityKind::Generator,
                     {{origin.x + layout_.baseParcel.size.x * kBaseGeneratorDefaultCenter.x -
                            kBaseGeneratorFootprint.x * 0.5F,
                       origin.y + layout_.baseParcel.size.y * kBaseGeneratorDefaultCenter.y -
                            kBaseGeneratorFootprint.y * 0.5F},
                      kBaseGeneratorFootprint}, false},
        BaseFacility{BaseFacilityKind::RaidGate,
                     {{origin.x + 650.0F, origin.y + 40.0F},
                      {300.0F, 130.0F}}}};
    if (layout_.layoutVersion == kFixedHomeTownLayout && !surveying()) {
        for (auto &facility : facilities_) {
            const auto binding = std::ranges::find(facilityBindings, facility.kind, &FacilityBinding::kind);
            if (binding == std::end(facilityBindings)) continue;
            const auto center = homeTownFacilityCenter(plotId_, binding->id);
            if (center) facility.bounds.position={
                origin.x+center->x*layout_.baseParcel.size.x-facility.bounds.size.x/2,
                origin.y+center->y*layout_.baseParcel.size.y-facility.bounds.size.y/2};
        }
    }
    for (const BaseFacilitySpatialOverride &override : facilityOverrides_)
    {
        const auto facility = std::find_if(
            facilities_.begin(), facilities_.end(),
            [&](const BaseFacility &candidate)
            { return candidate.kind == override.kind; });
        if (facility == facilities_.end() ||
            !std::isfinite(override.worldCenter.x) ||
            !std::isfinite(override.worldCenter.y))
            continue;
        facility->active = override.active;
        facility->bounds.position = {
            override.worldCenter.x - facility->bounds.size.x * 0.5F,
            override.worldCenter.y - facility->bounds.size.y * 0.5F};
    }
    if (surveying())
    {
        for (auto &facility : facilities_) facility.active = false;
        facilities_[0] = BaseFacility{BaseFacilityKind::Storage,
            {{origin.x + 30, origin.y + 30}, {100,80}}, true};
    }
    rebuildCollisionIndex();
    presentationCache_ = {};
    presentationCacheValid_ = false;
    resetAtMedicalPoint();
    shooting_.clearSpatialTransientPresentation();
    baseDefense_.reset();
    perimeterEnemies_.reset();
    if (layout_.layoutVersion==kFixedHomeTownLayout) restoreStreetGuards(perimeterEnemies_,{},false);
    perimeterRemovals_.clear();
    perimeterCycleIndex_.reset();
    shooting_.reanchor(
        {playerPosition_.x + playerSize_.x * 0.5F,
         playerPosition_.y + playerSize_.y * 0.5F},
        playerFacingDirection_,
        layout_.worldSize);
}

void BaseWorld::rebuildCollisionIndex()
{
    ++placementGeometryRevision_;
    movementBlockers_.clear();
    BallisticBlockerId id{1U};
    movementBlockers_.reserve(layout_.movementBlockers.size() +
                              facilities_.size() + groundBlockers_.size());
    if (townRoom_) {
        for (const Rect &wall : townRoom_->walls)
            movementBlockers_.push_back({id++, wall});
        if (townRoom_->id == "food") {
            // Only the locked leaf may be hit as a break-in target. The
            // folded leaf still occupies its narrow strip along the jamb.
            if (townSupplyDoorOpen_)
                movementBlockers_.push_back({id++, kTownSupplyOpenLeaf});
            else
                movementBlockers_.push_back({kTownSupplyDoorBlockerId, townSupplyDoorBounds()});
        }
    } else {
        for (const ContentRect &bounds : layout_.movementBlockers)
            movementBlockers_.push_back({id++, Rect{bounds.position, bounds.size}});
        for (const BaseFacility &facility : facilities_)
            if (facility.active)
                movementBlockers_.push_back({id++, facility.bounds});
    }
    for (const ContentRect &bounds : groundBlockers_)
        movementBlockers_.push_back(BallisticBlocker{
            id++, Rect{bounds.position, bounds.size}});
    movementBlockerIndex_ = RaidSpaceBlockerIndex::build(
        worldSize(), movementBlockers_, 320.0F);
    if (!movementBlockerIndex_.has_value())
        throw std::logic_error{"Home Region blocker index is invalid"};
    refreshDailyShotBlockers();
}

void BaseWorld::refreshDailyShotBlockers()
{
    ++placementGeometryRevision_;
    playerEffectsIndex_.reset();
    dailyShotBlockers_ = movementBlockers_;
    if (townRoom_) return;
    for (const auto &f : dailyFortifications_.snapshots())
        if (f.durability)
            dailyShotBlockers_.push_back({std::numeric_limits<BallisticBlockerId>::max() -
                static_cast<unsigned>(f.slot.side), f.footprint});
}

bool BaseWorld::configureFortifications(const BaseFortificationState &state,
                                       const ContentRegistry &content)
{
    // Defense owns its checked-out state until its final Profile commit.
    if (baseDefense_ || townRoom_) return true;
    if (configuredFortifications_ && configuredFortifications_->instances == state.instances)
        return true;
    std::vector<FortificationSnapshot> snapshots;
    for (const auto &[id, record] : state.instances)
    {
        if (!record.slot) continue;
        if (record.slot->site.value() != siteDefinitionId_ || record.slot->plot != plotId_)
            return false;
        const auto *definition = content.findFortification(record.definition);
        if (!definition) return false;
        const auto slots = baseDefensePositionCandidates(layout_, plotId_, *definition);
        const auto side = static_cast<std::size_t>(record.slot->side);
        if (side >= slots.size() || !slots[side].available || slots[side].key != *record.slot)
            return false;
        const auto r = slots[side].footprint;
        snapshots.push_back({id, record.definition, *record.slot, {r.position, r.size},
            definition->maximumDurability, record.durability, record.durability});
    }
    FortificationRuntime candidate;
    if (!candidate.restore(snapshots, 0)) return false;
    dailyFortifications_ = std::move(candidate);
    configuredFortifications_ = state;
    refreshDailyShotBlockers();
    return true;
}

std::span<const FortificationSnapshot> BaseWorld::fortifications() const noexcept
{
    if (townRoom_) return {};
    return baseDefense_ ? baseDefense_->fortifications().snapshots() : dailyFortifications_.snapshots();
}

std::optional<BaseFacilityKind> BaseWorld::update(
    const BaseInput &rawInput,
    float deltaTime,
    const std::function<bool()> &commitGrenade)
{
    BaseInput input = rawInput;
    if (baseDefense_ && std::isfinite(deltaTime)) deltaTime=std::clamp(deltaTime,0.0F,0.1F);
    const bool wasControlled = playerControlled();
    float movementTime = deltaTime;
    if (std::isfinite(deltaTime) && deltaTime > 0) {
        const float slowed = std::min(deltaTime, playerImpactSlowRemaining_);
        movementTime = slowed * .28F + deltaTime - slowed;
        playerImpactSlowRemaining_ = std::max(0.0F, playerImpactSlowRemaining_ - deltaTime);
        if (playerImpactSlowRemaining_ <= .00001F) playerImpactSlowRemaining_ = 0;
        playerControlRemaining_ = std::max(0.0F, playerControlRemaining_ - deltaTime);
    }
    if (wasControlled) {
        input.moveUp = input.moveDown = input.moveLeft = input.moveRight = false;
        input.firePressed = input.fireJustPressed = input.meleeJustPressed = input.interactJustPressed = false;
        input.meleeHeavyJustPressed = input.meleeHeavyHeld = false;
        input.allowWeaponOptics = false;
    }
    perimeterDamageObservation_.reset();
    perimeterRemovals_.clear();
    baseEnemyDeaths_.clear();
    perimeterDamageProtectionRemainingSeconds_ = std::max(
        0.0F,
        perimeterDamageProtectionRemainingSeconds_ -
            std::max(0.0F, deltaTime));
    shooting_.beginFrame(deltaTime);
    melee_.beginFrame(deltaTime);
    const bool pointerAiming = input.aimWorldPosition.has_value() ||
        input.aimMotionDelta.has_value();
    if (std::isfinite(deltaTime) && deltaTime > 0.0F)
    {
        Vec2 direction{
            static_cast<float>(input.moveRight) -
                static_cast<float>(input.moveLeft),
            static_cast<float>(input.moveDown) -
                static_cast<float>(input.moveUp)};
        const float lengthSquared =
            direction.x * direction.x + direction.y * direction.y;
        if (lengthSquared > 0.0F)
        {
            const float inverseLength = 1.0F / std::sqrt(lengthSquared);
            direction.x *= inverseLength;
            direction.y *= inverseLength;
            if (direction.x != 0.0F)
            {
                playerHorizontalFacing_ = direction.x;
            }
            playerFacingDirection_ = direction;
            if (playerFacingDirection_.x == 0.0F)
            {
                playerFacingDirection_.x = playerHorizontalFacing_;
            }
            playerIsMoving_ = true;
            if (!pointerAiming) playerMotion_.face(direction.x);
            playerMotion_.move(input.sprint, movementTime, input.heldWeaponMotion);
            const float speed = (input.sprint ? 360.0F : 240.0F) *
                std::clamp(input.movementSpeedMultiplier, 0.0F, 1.0F);
            const float maximumY = walkableBounds_.position.y +
                walkableBounds_.size.y - playerSize_.y;
            const float maximumPlayerX = walkableBounds_.position.x +
                walkableBounds_.size.x - playerSize_.x;

            const float desiredX = std::clamp(
                playerPosition_.x + direction.x * speed * movementTime,
                walkableBounds_.position.x,
                maximumPlayerX);
            const float desiredYForQuery = std::clamp(
                playerPosition_.y + direction.y * speed * movementTime,
                walkableBounds_.position.y,
                maximumY);
            const Rect queryBounds{
                {std::min(playerPosition_.x, desiredX),
                 std::min(playerPosition_.y, desiredYForQuery)},
                {std::abs(desiredX - playerPosition_.x) + playerSize_.x,
                 std::abs(desiredYForQuery - playerPosition_.y) +
                     playerSize_.y}};
            const Vec2 beforeMovement = playerPosition_;
            const bool furnished=townRoom_ && furnishedTownRoom(townRoom_->id);
            // Broad phase covers both the structural body and protruding shoes.
            auto query=queryBounds;
            if (furnished) {
                const auto foot=townContact({playerPosition_,playerSize_},TownOcclusion::Low);
                query.size.y+=std::max(0.F,foot.position.y+foot.size.y-playerPosition_.y-playerSize_.y);
                // Include the projected rear even when a single step stops
                // short of the original wall used by sight and projectiles.
                query.size.y+=kTownIslandBlockerY-kTownIslandRear;
            }
            movementBlockerIndex_->queryCandidateIndices(query, movementCandidates_);
            const auto sweep=[&](bool horizontal,float desired) {
                for (const auto i:movementCandidates_) {
                    const Rect body{playerPosition_,playerSize_};
                    const Rect feet=townWallContact(*townRoom_,i,body);
                    const auto obstacle=i<townRoom_->walls.size() ? townFootprint(*townRoom_,i)
                                           : movementBlockerIndex_->blockerBounds(i);
                    const float offset=horizontal ? feet.position.x-body.position.x :
                                                    feet.position.y-body.position.y;
                    const float clipped=horizontal
                        ? resolveHorizontalCollision(feet,desired+offset,obstacle)
                        : resolveVerticalCollision(feet,desired+offset,obstacle);
                    if (clipped!=desired+offset) desired=clipped-offset;
                }
                return desired;
            };
            playerPosition_.x = furnished ? sweep(true,desiredX) : resolveHorizontalMovement(
                playerPosition_,playerSize_,desiredX,*movementBlockerIndex_,movementCandidates_);

            for (const auto &f : fortifications())
                if (f.durability) playerPosition_.x = resolveHorizontalCollision(
                    {beforeMovement, playerSize_}, playerPosition_.x, f.footprint);

            const float desiredY = std::clamp(
                playerPosition_.y + direction.y * speed * movementTime,
                walkableBounds_.position.y,
                maximumY);
            playerPosition_.y = furnished ? sweep(false,desiredY) : resolveVerticalMovement(
                playerPosition_,playerSize_,desiredY,*movementBlockerIndex_,movementCandidates_);
            for (const auto &f : fortifications())
                if (f.durability) playerPosition_.y = resolveVerticalCollision(
                    {{playerPosition_.x, beforeMovement.y}, playerSize_}, playerPosition_.y, f.footprint);
        }
        else
        {
            playerIsMoving_ = false;
            playerMotion_.stop();
        }
    }

    const Vec2 playerCenter{
        playerPosition_.x + playerSize_.x * 0.5F,
        playerPosition_.y + playerSize_.y * 0.5F};
    if (pointerAiming)
    {
        shooting_.updateAim(
            input,
            playerCenter,
            playerFacingDirection_,
            worldSize(),
            deltaTime);
        playerFacingDirection_ = shooting_.aimDirection();
        playerMotion_.face(playerFacingDirection_.x);
        if (playerFacingDirection_.x != 0.0F)
        {
            playerHorizontalFacing_ = playerFacingDirection_.x;
        }
    }
    else
    {
        shooting_.reanchor(
            playerCenter, playerFacingDirection_, worldSize());
    }
    if (!input.freezeObservationDirection) observationDirection_ = playerFacingDirection_;
    if (baseDefense_) {
        baseDefense_->advance(input,deltaTime,playerPosition_,playerSize_,
            playerIsMoving_,shooting_,movementBlockers_,&melee_, &noiseDecoy_, spaceId_, [&] {
                advanceThrowables(deltaTime);
                return !grenade_.pendingExplosion() || (commitGrenade && commitGrenade());
            });
        applyPlayerControl(baseDefense_->controlLastUpdate());
        if (playerControlled()) shooting_.cancelWeaponOptic();
        if (baseDefense_->damageLastUpdate() > 0) applyPlayerImpactSlow(.18F);
        baseEnemyDeaths_.insert(baseEnemyDeaths_.end(), baseDefense_->deathsLastUpdate().begin(), baseDefense_->deathsLastUpdate().end());
        return input.interactJustPressed ? interactableFacility() : std::nullopt;
    }
    // Combat order matches Raid: movement/contact first, shots/removal second.
    // No actor reference or index escapes this loop into shot-driven removal.
    const HomeRegionSafetyZone playerZone = playerSafetyZone();
    for (std::size_t index = 0; index < perimeterEnemies_.size(); ++index)
    {
        Enemy &enemy = perimeterEnemies_[index];
        if (enemy.isDead())
            continue;
        const Vec2 before = enemy.position();
        const Vec2 enemyCenter{
            before.x + enemy.size().x * 0.5F,
            before.y + enemy.size().y * 0.5F};
        const Vec2 offset{
            playerCenter.x - enemyCenter.x,
            playerCenter.y - enemyCenter.y};
        const float distanceSquared =
            offset.x * offset.x + offset.y * offset.y;
        bool guardReturning=false;
        if (!townRoom_ && streetGuard(enemy.combatTargetId())) {
            const auto post=kTownGuardPosts[enemy.combatTargetId()-kFirstTownGuard];
            guardReturning=std::hypot(post.x-playerCenter.x,post.y-playerCenter.y)>880.F;
        }
        const bool playerExposed = playerZone == HomeRegionSafetyZone::Perimeter && !guardReturning;
        const bool targetVisible = playerExposed &&
            movementBlockerIndex_->hasLineOfSight(enemyCenter, playerCenter) &&
            (townRoom_ || dailyFortifications_.lineOfSight(enemyCenter, playerCenter)) &&
            distanceSquared <= 900.0F * 900.0F;
        if (targetVisible)
            enemy.hearTarget(playerCenter);

        EnemyTacticalDirective directive;
        directive.role = EnemyTacticalRole::Engage;
        directive.canStartAttack = playerExposed;
        std::optional<Vec2> navigationTarget = playerExposed
            ? std::nullopt
            : std::optional<Vec2>{perimeterEnemies_.state(enemy.combatTargetId())};
        std::optional<Vec2> investigation;
        if (targetVisible || enemy.awarenessState() == EnemyAwarenessState::Alerted || enemy.attackPhase() != EnemyAttackPhase::Idle)
            noiseDecoy_.forget(enemy.combatTargetId());
        else investigation = noiseDecoy_.investigationGoal(enemy.combatTargetId(), spaceId_, enemyCenter);
        if (!investigation && !targetVisible && enemy.awarenessState() == EnemyAwarenessState::Searching &&
            enemy.attackPhase() == EnemyAttackPhase::Idle && enemy.searchTimeRemaining() > 0)
            investigation = enemy.lastKnownTargetPosition();
        if (guardReturning) investigation.reset();
        if (investigation) { navigationTarget = investigation; directive.canStartAttack = false; }
        static_cast<void>(enemy.updateTowardsTarget(
            investigation.value_or(playerExposed ? playerCenter : perimeterEnemies_.state(enemy.combatTargetId())),
            directive,
            deltaTime,
            worldSize().x,
            worldSize().y,
            targetVisible,
            navigationTarget,
            !playerExposed || investigation.has_value()));

        Vec2 resolved = enemy.position();
        const Rect queryBounds{
            {std::min(before.x, resolved.x), std::min(before.y, resolved.y)},
            {std::abs(resolved.x - before.x) + enemy.size().x,
             std::abs(resolved.y - before.y) + enemy.size().y}};
        movementBlockerIndex_->queryCandidateIndices(
            queryBounds, movementCandidates_);
        resolved.x = resolveHorizontalMovement(
            before, enemy.size(), resolved.x,
            *movementBlockerIndex_, movementCandidates_);
        for (const auto &f : fortifications())
            if (f.durability) resolved.x = resolveHorizontalCollision(
                {before, enemy.size()}, resolved.x, f.footprint);
        resolved.y = resolveVerticalMovement(
            {resolved.x, before.y}, enemy.size(), resolved.y,
            *movementBlockerIndex_, movementCandidates_);
        for (const auto &f : fortifications())
            if (f.durability) resolved.y = resolveVerticalCollision(
                {{resolved.x, before.y}, enemy.size()}, resolved.y, f.footprint);
        const Vec2 resolvedCenter{
            resolved.x + enemy.size().x * 0.5F,
            resolved.y + enemy.size().y * 0.5F};
        if (safetyAt(resolvedCenter) !=
            HomeRegionSafetyZone::Perimeter)
            resolved = before;
        static_cast<void>(enemy.setPosition(resolved));

        const auto contact = resolveEnemyAttackContact(
            enemy, Rect{playerPosition_, playerSize_}, playerExposed,
            perimeterDamageProtectionRemainingSeconds_, [&] {
                const auto p = enemy.position();
                return movementBlockerIndex_->hasLineOfSight(
                    {p.x + enemy.size().x * 0.5F, p.y + enemy.size().y * 0.5F}, playerCenter) &&
                    (townRoom_ || dailyFortifications_.lineOfSight(
                    {p.x + enemy.size().x * 0.5F, p.y + enemy.size().y * 0.5F}, playerCenter));
            });
        if (contact.damage) { perimeterDamageObservation_ = contact.damage; applyPlayerImpactSlow(.18F); }
        applyPlayerControl(contact.controlDuration);
    }

    advanceThrowables(deltaTime);
    if (grenade_.pendingExplosion() && (!commitGrenade || !commitGrenade())) return {};
    const auto shotSizes = captureBaseEnemySizes(perimeterEnemies_);
    const auto shotRemovals = shooting_.advanceShots(
        input, deltaTime, playerCenter,
        std::max(playerSize_.x, playerSize_.y), playerIsMoving_, wasControlled || playerControlled(),
        worldSize(), perimeterEnemies_, dailyShotBlockers_).removals;
    perimeterRemovals_.insert(perimeterRemovals_.end(), shotRemovals.begin(), shotRemovals.end());
    appendBaseEnemyDeaths(baseEnemyDeaths_, shotRemovals, shotSizes);
    melee_.prepare(input.meleeJustPressed,input.inventoryOpen || wasControlled || playerControlled(),
        playerCenter,shooting_.aimDirection(),
        perimeterEnemies_,[&](Vec2 a,Vec2 b){return movementBlockerIndex_->hasLineOfSight(a,b) && (townRoom_ || dailyFortifications_.lineOfSight(a,b));},
        HeavyMeleeInput::from(input));
    // Only accepted shots alert survivors. Awareness changes now; movement
    // consumes it on the next update, never by replaying the current frame.
    if (shooting_.shotFiredLastUpdate() &&
        playerZone == HomeRegionSafetyZone::Perimeter)
    {
        const float noiseRadius = 1500.0F *
            shooting_.shotAcousticsLastUpdate().noiseRadiusMultiplier;
        for (auto &enemy : perimeterEnemies_)
        {
            const Vec2 p = enemy.position();
            const float dx = p.x + enemy.size().x * 0.5F - playerCenter.x;
            const float dy = p.y + enemy.size().y * 0.5F - playerCenter.y;
            if (dx * dx + dy * dy <= noiseRadius * noiseRadius)
                enemy.hearTarget(playerCenter);
        }
    }

    if (playerControlled()) shooting_.cancelWeaponOptic();
    if (input.interactJustPressed)
    {
        return interactableFacility();
    }
    return std::nullopt;
}

HomeRegionSafetyZone BaseWorld::safetyAt(Vec2 point) const noexcept
{
    if (townRoom_) return townRoom_->id == plotId_ ? HomeRegionSafetyZone::SafeCore
                                                   : HomeRegionSafetyZone::Perimeter;
    return queryHomeRegionSafetyZone(point, layout_.baseParcel);
}

const HomeTownRoom *BaseWorld::townDoorRoom(const HomeTownDoor &door) const
{
    for (const auto &room : homeTownRooms())
        for (const auto &entry : room.doors)
            if (&entry == &door) return &room;
    return nullptr;
}

const HomeTownDoor *BaseWorld::nearbyTownDoor() const
{
    if (layout_.layoutVersion != kFixedHomeTownLayout || baseDefense_ || playerControlled())
        return nullptr;
    const Vec2 center{playerPosition_.x + playerSize_.x / 2, playerPosition_.y + playerSize_.y / 2};
    // Keep a checkout interaction from opening the nearby exterior door.
    float nearest = townRoom_ && furnishedTownRoom(townRoom_->id) ? 48.0F : 91.0F;
    const HomeTownDoor *result{};
    for (const auto &room : homeTownRooms()) {
        if (townRoom_ && &room != townRoom_) continue;
        for (const auto &door : room.doors) {
            const auto at = townRoom_ ? door.insidePoint : door.outdoorPoint;
            const float distance = std::hypot(at.x - center.x, at.y - center.y);
            if (distance < nearest && movementBlockerIndex_->hasLineOfSight(center, at)) {
                nearest = distance;
                result = &door;
            }
        }
    }
    return result;
}

bool BaseWorld::setTownRoom(std::string_view id, Vec2 center,
                            std::span<const HomeTownEnemyState> saved, bool initialized)
{
    if (layout_.layoutVersion != kFixedHomeTownLayout || baseDefense_) return false;
    if (!validHomeTownArrival(id, center, playerSize_, layout_.worldSize)) return false;
    if (id == "food" && !townSupplyPositionValid(center,townSupplyDoorOpen_)) return false;
    const auto *room = id.empty() ? nullptr : findHomeTownRoom(id);
    const Vec2 extent = room ? room->size : layout_.worldSize;
    Rect body{{center.x - playerSize_.x / 2, center.y - playerSize_.y / 2}, playerSize_};
    if (!room && !townRoom_) {
        // Old street saves can lie in the strips added to the sides of the
        // two resized facades. Resolve only that overlap, never a doorway exit.
        for (const auto &district : layout_.districts) {
            if (district.stableId!="house" && district.stableId!="clothes") continue;
            const Rect facade{district.bounds.position,district.bounds.size};
            if (!isCollision(body,facade)) continue;
            const float oldLeft=district.stableId=="house" ? 900.F : 9565.F;
            const float oldRight=district.stableId=="house" ? 1400.F : 9960.F;
            if (body.position.x>=oldRight)
                body.position.x=facade.position.x+facade.size.x;
            else if (body.position.x+body.size.x<=oldLeft)
                body.position.x=facade.position.x-body.size.x;
        }
    }
    if (!room && townRoom_) {
        const bool staticOverlap=std::ranges::any_of(layout_.movementBlockers,[&](const ContentRect &wall) {
            return isCollision(body,{wall.position,wall.size});
        });
        if (staticOverlap || std::ranges::any_of(facilities_,[&](const BaseFacility &facility) {
            return facility.active && isCollision(body,facility.bounds);
        })) return false;
    }
    EnemyRoster<Vec2> incoming;
    if (room && room->risk != HomeTownRisk::Low) {
        const bool high = room->risk == HomeTownRisk::High;
        const auto spawn = [&](unsigned localId, Vec2 anchor, EnemyVariantSnapshot variant) {
            const int maximum = variant.kind == EnemyVariantKind::Runner ? 8 : 12;
            Vec2 position = anchor;
            int health = maximum;
            if (initialized) {
                const auto state = std::ranges::find(saved,localId,&HomeTownEnemyState::localId);
                if (state == saved.end() || state->health <= 0) return;
                position = state->position;
                health = std::min(state->health,maximum);
            }
            const Vec2 size{40,50};
            Enemy enemy{position,size,{},maximum,localId,std::nullopt,variant};
            if (health < maximum) static_cast<void>(enemy.takeDamage(maximum-health,EnemyImpactReaction::None));
            incoming.spawn(std::move(enemy),anchor);
        };
        spawn(10001,id=="police" ? Vec2{850,650} : id=="tools" ? Vec2{300,186} : id=="clothes" ? Vec2{240,188} : high ? Vec2{room->size.x-230,room->size.y-240} : Vec2{room->size.x-120,80},
              high ? runnerEnemyVariantSnapshot() : ordinaryEnemyVariantSnapshot());
        if (high)
            spawn(10002,id=="police" ? Vec2{374,450} : Vec2{160,125},lowLungeEnemyVariantSnapshot());
    }

    if (!townRoom_ && room) parkedOutdoorEnemies_ = std::move(perimeterEnemies_);
    if (room) perimeterEnemies_ = std::move(incoming);
    else if (townRoom_) perimeterEnemies_ = std::move(parkedOutdoorEnemies_);
    if (!room && initialized) {
        EnemyRoster<Vec2> restored;
        for (const auto &enemy:perimeterEnemies_)
            if (!streetGuard(enemy.combatTargetId()))
                restored.spawn(enemy,perimeterEnemies_.state(enemy.combatTargetId()));
        restoreStreetGuards(restored,saved,true);
        perimeterEnemies_=std::move(restored);
    }
    townRoom_ = room;
    spaceId_ = RaidSpaceDefinitionId{room ? "home_town." + std::string{room->id} : "base_space." + siteDefinitionId_};
    walkableBounds_ = room ? Rect{{0,0},extent} : Rect{{24,24},{extent.x-48,extent.y-48}};
    groundBlockers_.clear();
    rebuildCollisionIndex();
    presentationCacheValid_ = false;
    clearSpatialCombatState();
    noiseDecoy_.clear();
    grenade_.clear();
    thrownIllumination_.clear();
    lastGrenadeExplosion_.reset();
    grenadeExplodedLastUpdate_ = false;
    grenadeFlashSeconds_ = 0;
    melee_.cancelPrepared();
    melee_.clearSwingPresentation();
    melee_.cancelHeavyCharge();
    return restorePlayerBody(body.position,playerFacingDirection_,0,0);
}

void BaseWorld::setTownSupplyDoor(bool open)
{
    if (townSupplyDoorOpen_ == open) return;
    townSupplyDoorOpen_ = open;
    if (townRoom_ && townRoom_->id == "food") {
        // Refresh movement, ballistic and visibility geometry together. A
        // leaf opening does not switch spaces or discard active projectiles.
        rebuildCollisionIndex();
        presentationCacheValid_ = false;
    }
}

std::vector<HomeTownEnemyState> BaseWorld::townRoomEnemySnapshots() const
{
    if (!townRoom_) return streetSnapshots(perimeterEnemies_);
    std::vector<HomeTownEnemyState> result;
    result.reserve(perimeterEnemies_.size());
    for (const auto &enemy : perimeterEnemies_)
        result.push_back({static_cast<std::uint32_t>(enemy.combatTargetId()),enemy.position(),enemy.health()});
    return result;
}



void BaseWorld::setTownClearanceStage(unsigned stage)
{
    if (layout_.layoutVersion != kFixedHomeTownLayout || stage > 3 || stage == townClearanceStage_) return;
    townClearanceStage_ = stage;
    updateTownCulvertGeometry(layout_, stage);
    presentationCacheValid_ = false;
    rebuildCollisionIndex();
}

void BaseWorld::configureHomePerimeter(
    const HomePerimeterSiteSnapshot *snapshot)
{
    if (townRoom_) return;
    if (snapshot == nullptr)
    {
        if (!perimeterCycleIndex_ && layout_.layoutVersion==kFixedHomeTownLayout) return;
        const auto guards=streetSnapshots(perimeterEnemies_);
        if (perimeterCycleIndex_ && !baseDefense_)
            clearSpatialCombatState();
        perimeterEnemies_.reset();
        if (layout_.layoutVersion==kFixedHomeTownLayout) restoreStreetGuards(perimeterEnemies_,guards,true);
        perimeterRemovals_.clear();
        perimeterCycleIndex_.reset();
        return;
    }
    if (perimeterCycleIndex_.has_value() &&
        *perimeterCycleIndex_ == snapshot->cycleIndex)
        return;

    // Local enemy IDs may be reused by a new cycle. Never carry a previous
    // cycle's aim intent/flight into it; an active Defense owns its own shots.
    if (!baseDefense_)
        clearSpatialCombatState();
    const auto street=streetSnapshots(perimeterEnemies_);
    perimeterEnemies_.reset();
    if (layout_.layoutVersion==kFixedHomeTownLayout) restoreStreetGuards(perimeterEnemies_,street,true);
    perimeterRemovals_.clear();
    perimeterEnemies_.reserve(snapshot->enemies.size());
    for (const HomePerimeterEnemySnapshot &enemy : snapshot->enemies)
    {
        if (enemy.health <= 0)
        {
            perimeterEnemies_.restoreRetiredIdentity(enemy.localId);
            continue;
        }
        perimeterEnemies_.spawn(Enemy{
            enemy.position,
            enemy.size,
            Vec2{},
            enemy.maximumHealth,
            static_cast<CombatTargetId>(enemy.localId)}, enemy.spawnPosition);
        const int damage = enemy.maximumHealth - enemy.health;
        if (damage > 0)
            static_cast<void>(perimeterEnemies_.back().takeDamage(damage));
    }
    perimeterCycleIndex_ = snapshot->cycleIndex;
}

HomeRegionSafetyZone BaseWorld::playerSafetyZone() const noexcept
{
    return safetyAt({playerPosition_.x + playerSize_.x * 0.5F,
                     playerPosition_.y + playerSize_.y * 0.5F});
}

const std::vector<Enemy> &BaseWorld::perimeterEnemies() const noexcept
{
    return perimeterEnemies_;
}

std::vector<HomePerimeterEnemySnapshot>
BaseWorld::perimeterEnemySnapshots() const
{
    std::vector<HomePerimeterEnemySnapshot> result;
    if (townRoom_) return result;
    result.reserve(perimeterEnemies_.size());
    for (std::size_t index = 0; index < perimeterEnemies_.size(); ++index)
    {
        const Enemy &enemy = perimeterEnemies_[index];
        if (streetGuard(enemy.combatTargetId())) continue;
        result.push_back(HomePerimeterEnemySnapshot{
            static_cast<std::uint32_t>(enemy.combatTargetId()),
            perimeterEnemies_.state(enemy.combatTargetId()),
            enemy.position(),
            enemy.size(),
            enemy.maxHealth(),
            enemy.health()});
    }
    return result;
}

int BaseWorld::perimeterDamageLastUpdate() const noexcept
{
    return perimeterDamageObservation_ ? perimeterDamageObservation_->baseDamage : 0;
}

std::optional<BaseDefenseSnapshot> BaseWorld::prepareBaseDefenseSnapshot(
    BaseDefenseSnapshot s, const EnemyCombatDefinition &enemyDefinition) const
{
    if (baseDefense_ || townRoom_ || surveying()) return std::nullopt;
    s.siteDefinitionId=siteDefinitionId_;s.plotId=plotId_;
    s.worldSize=layout_.worldSize;s.safeCore={layout_.baseParcel.position,layout_.baseParcel.size};
    s.layoutIdentity=defenseLayoutIdentity(layout_,movementBlockers_);
    s.movementBlockers.clear();
    for (const auto &blocker:movementBlockers_) s.movementBlockers.push_back(blocker.bounds);
    s.playerPosition=playerPosition_;s.shooting=shooting_.checkpoint();
    // A new activity reuses local target IDs, not the previous activity's shots.
    // Only the candidate is changed; a rejected start preserves the live world.
    s.shooting.flights.clear();
    return BaseDefenseRuntime::prepare(std::move(s),movementBlockers_,enemyDefinition);
}
std::optional<BaseDefenseSnapshot> BaseWorld::checkoutFrozenDefense(BaseDefenseSnapshot s) const
{
    if (baseDefense_ || townRoom_ || surveying() || s.siteDefinitionId != siteDefinitionId_ || s.plotId != plotId_)
        return std::nullopt;
    std::vector<BallisticBlocker> frozen;
    BallisticBlockerId next = 1;
    for (const auto &bounds : s.movementBlockers) frozen.push_back({next++, bounds});
    if (s.layoutIdentity != defenseLayoutIdentity(layout_, frozen) ||
        s.worldSize.x != layout_.worldSize.x || s.worldSize.y != layout_.worldSize.y)
        return std::nullopt;
    const Rect body{playerPosition_, playerSize_};
    for (const auto &bounds : s.movementBlockers)
        if (isCollision(body, bounds)) return std::nullopt;
    for (const auto &f : s.fortifications)
        if (f.durability && isCollision(body, f.footprint)) return std::nullopt;
    // Spawn retains its existing player-distance safety gate. Walking toward
    // a frozen entry delays that spawn rather than rerolling the approach.
    s.playerPosition = playerPosition_;
    s.shooting = shooting_.checkpoint();
    s.shooting.flights.clear();
    return s;
}

bool BaseWorld::resumeBaseDefense(const BaseDefenseSnapshot &s)
{
    std::vector<BallisticBlocker> frozen;
    BallisticBlockerId next=1;
    for (auto rect:s.movementBlockers) frozen.push_back({next++,rect});
    if (s.siteDefinitionId!=siteDefinitionId_ || s.plotId!=plotId_ ||
        s.worldSize.x!=layout_.worldSize.x || s.worldSize.y!=layout_.worldSize.y ||
        s.safeCore.position.x!=layout_.baseParcel.position.x ||
        s.safeCore.position.y!=layout_.baseParcel.position.y ||
        s.safeCore.size.x!=layout_.baseParcel.size.x || s.safeCore.size.y!=layout_.baseParcel.size.y ||
        s.layoutIdentity!=defenseLayoutIdentity(layout_,frozen)) return false;
    BaseDefenseRuntime candidate;
    if (!candidate.resume(s,frozen)) return false;
    auto index=RaidSpaceBlockerIndex::build(layout_.worldSize,frozen,320);
    if (!index) return false;
    const Rect playerBody{s.playerPosition,playerSize_};
    if (!candidate.fortifications().clear(playerBody)) return false;
    if(playerBody.position.x<0 || playerBody.position.y<0 ||
        playerBody.position.x+playerBody.size.x>s.worldSize.x ||
        playerBody.position.y+playerBody.size.y>s.worldSize.y) return false;
    std::vector<std::size_t> playerCandidates;
    index->queryCandidateIndices(playerBody,playerCandidates);
    for(auto i:playerCandidates)
        if(isCollision(playerBody,index->blockerBounds(i))) return false;
    WorldShootingRuntime shootingCandidate=shooting_;
    if (!shootingCandidate.restoreCheckpoint(s.shooting)) return false;
    WorldMeleeRuntime meleeCandidate=melee_;
    if(!meleeCandidate.restoreRecovery(s.meleeRecoverySeconds))return false;
    baseDefense_=std::move(candidate);shooting_=std::move(shootingCandidate);melee_=std::move(meleeCandidate);
    movementBlockers_=std::move(frozen);movementBlockerIndex_=std::move(index);
    playerPosition_=s.playerPosition;
    playerFacingDirection_=shooting_.aimDirection();playerIsMoving_=false;
    playerMotion_.face(playerFacingDirection_.x);
    if(playerFacingDirection_.x!=0) playerHorizontalFacing_=playerFacingDirection_.x;
    playerMotion_.stop();
    return true;
}
std::optional<BaseDefenseSnapshot> BaseWorld::baseDefenseCheckpoint() const
{
    if (!baseDefense_) return std::nullopt;
    auto result=baseDefense_->checkpoint(shooting_);
    result.meleeRecoverySeconds=melee_.recoverySeconds();
    return result;
}
const BaseDefenseSnapshot *BaseWorld::baseDefenseState() const noexcept
{
    return baseDefense_ ? &baseDefense_->state() : nullptr;
}
bool BaseWorld::baseDefenseActive() const noexcept {return baseDefense_.has_value();}
const std::vector<Enemy> &BaseWorld::baseDefenseEnemies() const noexcept
{
    static const std::vector<Enemy> empty;
    return baseDefense_ ? baseDefense_->enemies() : empty;
}
int BaseWorld::baseDefenseDamageLastUpdate() const noexcept
{
    return baseDefense_ ? baseDefense_->damageLastUpdate() : 0;
}
std::optional<EnemyAttackType> BaseWorld::baseDefenseAttackTypeLastUpdate() const noexcept
{
    return baseDefense_ ? baseDefense_->attackTypeLastUpdate() : std::nullopt;
}
const BaseDefenseRuntimeMetrics &BaseWorld::baseDefenseMetrics() const noexcept
{
    static const BaseDefenseRuntimeMetrics empty;
    return baseDefense_ ? baseDefense_->metrics() : empty;
}
void BaseWorld::clearBaseDefense() noexcept
{
    if (!baseDefense_) return;
    baseDefense_.reset();clearSpatialCombatState();
    rebuildCollisionIndex();
    perimeterDamageProtectionRemainingSeconds_=0.25F;
}

void BaseWorld::clearSpatialCombatState() noexcept
{
    shooting_.clearSpatialTransientPresentation();
    shooting_.cancelWeaponOptic();
    perimeterRemovals_.clear();
    baseEnemyDeaths_.clear();
    perimeterDamageObservation_.reset();
    observationCache_ = {}; lightBackgroundCache_ = {};
}

void BaseWorld::resetCombatForProfileLoad() noexcept
{
    if (townRoom_) {
        const Vec2 position = medicalRespawnPosition();
        static_cast<void>(setTownRoom({}, {position.x + playerSize_.x / 2, position.y + playerSize_.y / 2}));
    }
    noiseDecoy_.clear(); grenade_.clear(); thrownIllumination_.clear(); lastGrenadeExplosion_.reset();
    grenadeExplodedLastUpdate_ = false; grenadeFlashSeconds_ = 0;
    playerControlRemaining_ = playerImpactSlowRemaining_ = 0;
    clearBaseDefense();
    configuredFortifications_.reset();
    dailyFortifications_ = {};
    refreshDailyShotBlockers();
    configureHomePerimeter(nullptr);
    if (layout_.layoutVersion==kFixedHomeTownLayout) {
        perimeterEnemies_.reset();
        restoreStreetGuards(perimeterEnemies_,{},false);
    }
    clearSpatialCombatState();
    shooting_ = WorldShootingRuntime{};
    melee_ = WorldMeleeRuntime{};
    perimeterDamageProtectionRemainingSeconds_ = 0.0F;
}

void BaseWorld::discardUncommittedShot() noexcept
{
    shooting_.clearSpatialTransientPresentation();
}

bool BaseWorld::willOpenHighOptic(const GameplayInput &input, float deltaTime) const noexcept
{
    if (baseDefense_ && std::isfinite(deltaTime))
        deltaTime = std::clamp(deltaTime, 0.0F, 0.1F);
    return !playerControlled() && (input.aimWorldPosition || input.aimMotionDelta) &&
        shooting_.willOpenHighOptic(input, deltaTime);
}

Vec2 BaseWorld::playerPosition() const noexcept
{
    return playerPosition_;
}

Vec2 BaseWorld::playerSize() const noexcept
{
    return playerSize_;
}

Vec2 BaseWorld::playerFacingDirection() const noexcept
{
    return playerFacingDirection_;
}

bool BaseWorld::playerIsMoving() const noexcept
{
    return playerIsMoving_;
}

std::size_t BaseWorld::playerAnimationFrame() const noexcept
{
    return playerMotionFrame().index;
}

const std::array<BaseFacility, 9> &BaseWorld::facilities() const noexcept
{
    return facilities_;
}

void BaseWorld::configureWeaponFire(const WeaponUseDefinition &definition)
{
    shooting_.configureWeapon(definition);
}

void BaseWorld::configureWeaponFire(
    const WeaponUseDefinition &definition,
    const WeaponHandlingParameters &handling,
    bool preserveWeaponFireTransientState)
{
    shooting_.configureWeapon(
        definition, handling, preserveWeaponFireTransientState);
}

void BaseWorld::configureWeaponAmmunition(
    int penetration, int unarmoredDamageBonus) noexcept
{
    shooting_.configureAmmunition(penetration, unarmoredDamageBonus);
}

std::vector<ShotPresentationSnapshot>
BaseWorld::shotPresentationSnapshots() const
{
    return shooting_.shotPresentationSnapshots();
}

std::vector<ShotFeedbackPresentationSnapshot>
BaseWorld::shotFeedbackPresentationSnapshots() const
{
    return shooting_.shotFeedbackPresentationSnapshots();
}

const std::vector<Particle> &BaseWorld::particles() const noexcept
{
    return shooting_.particles();
}

const std::vector<HitResult> &
BaseWorld::hitResultsLastUpdate() const noexcept
{
    return shooting_.hitResultsLastUpdate();
}

bool BaseWorld::shotFiredLastUpdate() const noexcept
{
    return shooting_.shotFiredLastUpdate();
}

WeaponAcousticsDefinition BaseWorld::shotAcousticsLastUpdate() const noexcept
{
    return shooting_.shotAcousticsLastUpdate();
}

WeaponAccuracyProjection BaseWorld::weaponAccuracyProjection() const noexcept
{
    return shooting_.accuracyProjection();
}

Vec2 BaseWorld::weaponAimWorldPosition() const noexcept
{
    return shooting_.aimWorldPosition();
}

Vec2 BaseWorld::weaponAimDirection() const noexcept
{
    return shooting_.aimDirection();
}

Vec2 BaseWorld::normalizedShotScreenShakeOffset() const noexcept
{
    return shooting_.normalizedScreenShakeOffset();
}

Vec2 BaseWorld::worldSize() const noexcept
{
    return townRoom_ ? townRoom_->size : layout_.worldSize;
}

const std::string &BaseWorld::siteDefinitionId() const noexcept
{
    return siteDefinitionId_;
}

const ContentRect &BaseWorld::baseParcel() const noexcept
{
    return layout_.baseParcel;
}

bool BaseWorld::canAccessStash() const noexcept
{
    if (townRoom_) return townRoom_->id == plotId_;
    return playerPosition_.x >= layout_.baseParcel.position.x &&
        playerPosition_.y >= layout_.baseParcel.position.y &&
        playerPosition_.x + playerSize_.x <=
            layout_.baseParcel.position.x + layout_.baseParcel.size.x &&
        playerPosition_.y + playerSize_.y <=
            layout_.baseParcel.position.y + layout_.baseParcel.size.y;
}

std::vector<ContentRect> BaseWorld::basePlacementBlockers() const
{
    std::vector<ContentRect> result = layout_.movementBlockers;
    reserveTownDoorLandings(layout_,result);
    result.reserve(
        result.size() + facilities_.size() * 2U +
        groundBlockers_.size() + 1U);
    for (const BaseFacility &facility : facilities_)
    {
        if (!facility.active)
            continue;
        result.push_back(ContentRect{
            facility.bounds.position, facility.bounds.size});
        result.push_back(baseFacilityAccessGeometry(facility).workZone);
    }
    for (const ContentRect &bounds : groundBlockers_)
        result.push_back(bounds);
    result.push_back(ContentRect{playerPosition_, playerSize_});
    for (const auto &f : fortifications())
        result.push_back({f.footprint.position, f.footprint.size}); // remnants reserve repair space
    return result;
}

std::vector<ContentRect> BaseWorld::basePlacementBlockersExcluding(
    BaseFacilityKind excluded) const
{
    std::vector<ContentRect> result = layout_.movementBlockers;
    reserveTownDoorLandings(layout_,result);
    result.reserve(
        result.size() + facilities_.size() * 2U +
        groundBlockers_.size() + 1U);
    for (const BaseFacility &facility : facilities_)
    {
        if (!facility.active || facility.kind == excluded)
            continue;
        result.push_back(ContentRect{
            facility.bounds.position, facility.bounds.size});
        result.push_back(baseFacilityAccessGeometry(facility).workZone);
    }
    for (const ContentRect &bounds : groundBlockers_)
        result.push_back(bounds);
    result.push_back(ContentRect{playerPosition_, playerSize_});
    for (const auto &f : fortifications())
        result.push_back({f.footprint.position, f.footprint.size});
    return result;
}

void BaseWorld::configureGroundBlockers(
    std::vector<ContentRect> blockers)
{
    if (baseDefense_) return;
    if (blockers == groundBlockers_)
        return;
    groundBlockers_ = std::move(blockers);
    rebuildCollisionIndex();
}

const HomeRegionLayout &BaseWorld::layout() const noexcept
{
    return layout_;
}

const HomeRegionPresentationProjection &BaseWorld::outdoorPresentation(
    ContentRect visibleWorldBounds) const
{
    if (townRoom_ || !finiteRect(visibleWorldBounds))
    {
        presentationCache_ = {};
        presentationCacheValid_ = false;
        return presentationCache_;
    }
    const float chunkWorldSize = static_cast<float>(layout_.chunkSizeCells) *
        (layout_.worldSize.x / static_cast<float>(layout_.columns));
    const std::uint32_t chunkColumns =
        (layout_.columns + layout_.chunkSizeCells - 1U) /
        layout_.chunkSizeCells;
    const std::uint32_t chunkRows =
        (layout_.rows + layout_.chunkSizeCells - 1U) /
        layout_.chunkSizeCells;
    const std::uint32_t firstColumn = std::min(
        static_cast<std::uint32_t>(std::max(0.0F,
            visibleWorldBounds.position.x - 160.0F) / chunkWorldSize),
        chunkColumns - 1U);
    const std::uint32_t lastColumn = std::min(
        static_cast<std::uint32_t>((visibleWorldBounds.position.x +
            visibleWorldBounds.size.x + 160.0F) / chunkWorldSize),
        chunkColumns - 1U);
    const std::uint32_t firstRow = std::min(
        static_cast<std::uint32_t>(std::max(0.0F,
            visibleWorldBounds.position.y - 160.0F) / chunkWorldSize),
        chunkRows - 1U);
    const std::uint32_t lastRow = std::min(
        static_cast<std::uint32_t>((visibleWorldBounds.position.y +
            visibleWorldBounds.size.y + 160.0F) / chunkWorldSize),
        chunkRows - 1U);
    if (presentationCacheValid_ &&
        firstColumn == cachedFirstChunkColumn_ &&
        lastColumn == cachedLastChunkColumn_ &&
        firstRow == cachedFirstChunkRow_ && lastRow == cachedLastChunkRow_)
        return presentationCache_;

    cachedFirstChunkColumn_ = firstColumn;
    cachedLastChunkColumn_ = lastColumn;
    cachedFirstChunkRow_ = firstRow;
    cachedLastChunkRow_ = lastRow;
    presentationCacheValid_ = true;
    HomeRegionPresentationProjection next;
    next.cacheRevision = presentationCache_.cacheRevision + 1U;
    next.queriedChunkCount = static_cast<std::size_t>(
        lastColumn - firstColumn + 1U) * (lastRow - firstRow + 1U);
    const ContentRect query{
        {firstColumn * chunkWorldSize, firstRow * chunkWorldSize},
        {(lastColumn - firstColumn + 1U) * chunkWorldSize,
         (lastRow - firstRow + 1U) * chunkWorldSize}};
    const float cellWidth = layout_.worldSize.x /
        static_cast<float>(layout_.columns);
    const float cellHeight = layout_.worldSize.y /
        static_cast<float>(layout_.rows);
    for (const RaidTerrainSpan &span : layout_.terrainSpans)
    {
        const ContentRect bounds{{span.firstColumn * cellWidth,
                                  span.row * cellHeight},
                                 {span.length * cellWidth, cellHeight}};
        if (isCollision(Rect{bounds.position, bounds.size},
                        Rect{query.position, query.size}))
            next.terrainSpans.push_back(span);
    }
    for (const RaidOutdoorRoadCell &road : layout_.roadCells)
    {
        const ContentRect bounds{{road.column * cellWidth,
                                  road.row * cellHeight},
                                 {cellWidth, cellHeight}};
        if (isCollision(Rect{bounds.position, bounds.size},
                        Rect{query.position, query.size}))
            next.roadCells.push_back(road);
    }
    for (const RaidOutdoorPropSnapshot &prop : layout_.props)
        if (isCollision(Rect{prop.bounds.position, prop.bounds.size},
                        Rect{query.position, query.size}))
            next.props.push_back(prop);
    for (const HomeRegionDistrictSnapshot &district : layout_.districts)
        if (isCollision(Rect{district.bounds.position, district.bounds.size},
                        Rect{query.position, query.size}))
            next.districts.push_back(district);
    presentationCache_ = std::move(next);
    return presentationCache_;
}

std::optional<BaseFacilityKind> BaseWorld::interactableFacility() const noexcept
{
    if (townRoom_) return std::nullopt;
    const Vec2 center{
        playerPosition_.x + playerSize_.x / 2.0F,
        playerPosition_.y + playerSize_.y / 2.0F};
    for (const BaseFacility &facility : facilities_)
    {
        if (!facility.active)
            continue;
        if (pointInside(
                center,
                baseFacilityAccessGeometry(facility).interactionZone))
        {
            return facility.kind;
        }
    }
    return std::nullopt;
}

void BaseWorld::resetAtRaidGate() noexcept
{
    clearSpatialCombatState();
    const BaseFacility &gate = facilities_.back();
    playerPosition_ = Vec2{
        gate.bounds.position.x + gate.bounds.size.x * 0.5F -
            playerSize_.x * 0.5F,
        gate.bounds.position.y + gate.bounds.size.y + 28.0F};
    if (townRoom_) {
        static_cast<void>(setTownRoom({}, {playerPosition_.x+playerSize_.x/2,playerPosition_.y+playerSize_.y/2}));
        return;
    }
    playerIsMoving_ = false;
    playerMotion_.stop();
    shooting_.reanchor(
        {playerPosition_.x + playerSize_.x * 0.5F,
         playerPosition_.y + playerSize_.y * 0.5F},
        playerFacingDirection_,
        layout_.worldSize);
}

void BaseWorld::resetAtMedicalPoint() noexcept
{
    clearSpatialCombatState();
    playerPosition_ = medicalRespawnPosition();
    if (townRoom_) {
        static_cast<void>(setTownRoom({}, {playerPosition_.x+playerSize_.x/2,playerPosition_.y+playerSize_.y/2}));
        return;
    }
    playerIsMoving_ = false;
    playerMotion_.stop();
    shooting_.reanchor(
        {playerPosition_.x + playerSize_.x * 0.5F,
         playerPosition_.y + playerSize_.y * 0.5F},
        playerFacingDirection_,
        layout_.worldSize);
}

Vec2 BaseWorld::medicalRespawnPosition() const noexcept
{
    const auto origin = layout_.baseParcel.position;
    if (surveying() && layout_.layoutVersion == kFixedHomeTownLayout)
        return {origin.x + 200, origin.y + 12};
    return surveying() ? Vec2{origin.x + 140, origin.y + 150}
                       : Vec2{origin.x + 780, origin.y + 900};
}

const char *baseFacilityName(BaseFacilityKind kind) noexcept
{
    switch (kind)
    {
    case BaseFacilityKind::Storage:
        return "STORAGE & LOADOUT";
    case BaseFacilityKind::Supply:
        return "SUPPLY & RECOVERY";
    case BaseFacilityKind::Allocation:
        return "ALLOCATION & NEEDS";
    case BaseFacilityKind::Medical:
        return "MEDICAL SERVICE";
    case BaseFacilityKind::Dormitory:
        return "DORMITORY & REST";
    case BaseFacilityKind::KitchenWater:
        return "KITCHEN & WATER";
    case BaseFacilityKind::Workshop:
        return "WORKSHOP & PRODUCTION";
    case BaseFacilityKind::RaidGate:
        return "RAID DEPLOYMENT";
    case BaseFacilityKind::Generator:
        return "GENERATOR ROOM";
    }
    return "UNKNOWN";
}

bool BaseWorld::commitPreparedMelee()
{
    if(baseDefense_) {
        const auto before = baseDefense_->deathsLastUpdate().size();
        if (!baseDefense_->commitPreparedMelee(melee_)) return false;
        baseEnemyDeaths_.insert(baseEnemyDeaths_.end(), baseDefense_->deathsLastUpdate().begin() + before, baseDefense_->deathsLastUpdate().end());
        return true;
    }
    const auto sizes = captureBaseEnemySizes(perimeterEnemies_);
    if(!melee_.commitPrepared(perimeterEnemies_))return false;
    appendBaseEnemyDeaths(baseEnemyDeaths_, melee_.removals(), sizes);
    perimeterRemovals_.insert(perimeterRemovals_.end(),melee_.removals().begin(),melee_.removals().end());
    return true;
}
