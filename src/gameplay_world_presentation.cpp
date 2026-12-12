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

using namespace raidline::world_detail;

namespace {
constexpr float kFieldIntelligenceDiscoveryRadius{145.0F};

constexpr float kFieldIntelligenceInteractionRadius{72.0F};

constexpr float kFieldIntelligenceThreatRadius{180.0F};
} // namespace

const RaidOutdoorPresentationProjection &GameplayWorld::outdoorPresentation(
    ContentRect visibleWorldBounds) const
{
    if (!inOutdoorRaidSpace() || outdoorLayout_.layoutVersion < 3U ||
        outdoorPresentationChunks_.empty() ||
        !std::isfinite(visibleWorldBounds.position.x) ||
        !std::isfinite(visibleWorldBounds.position.y) ||
        !std::isfinite(visibleWorldBounds.size.x) ||
        !std::isfinite(visibleWorldBounds.size.y) ||
        visibleWorldBounds.size.x <= 0.0F ||
        visibleWorldBounds.size.y <= 0.0F)
    {
        outdoorPresentationCache_ = {};
        outdoorPresentationCacheValid_ = false;
        return outdoorPresentationCache_;
    }

    const float cellWidth = worldSize_.x /
        static_cast<float>(outdoorColumns_);
    const float cellHeight = worldSize_.y /
        static_cast<float>(outdoorRows_);
    const float bufferX = cellWidth * 2.0F;
    const float bufferY = cellHeight * 2.0F;
    const float firstX = std::clamp(
        visibleWorldBounds.position.x - bufferX, 0.0F, worldSize_.x);
    const float firstY = std::clamp(
        visibleWorldBounds.position.y - bufferY, 0.0F, worldSize_.y);
    const float lastX = std::clamp(
        visibleWorldBounds.position.x + visibleWorldBounds.size.x + bufferX,
        0.0F, worldSize_.x);
    const float lastY = std::clamp(
        visibleWorldBounds.position.y + visibleWorldBounds.size.y + bufferY,
        0.0F, worldSize_.y);
    const float chunkWidth = cellWidth *
        static_cast<float>(outdoorChunkSizeCells_);
    const float chunkHeight = cellHeight *
        static_cast<float>(outdoorChunkSizeCells_);
    const std::uint32_t firstChunkColumn = std::min(
        static_cast<std::uint32_t>(firstX / chunkWidth),
        outdoorChunkColumns_ - 1U);
    const std::uint32_t lastChunkColumn = std::min(
        static_cast<std::uint32_t>(lastX / chunkWidth),
        outdoorChunkColumns_ - 1U);
    const std::uint32_t firstChunkRow = std::min(
        static_cast<std::uint32_t>(firstY / chunkHeight),
        outdoorChunkRows_ - 1U);
    const std::uint32_t lastChunkRow = std::min(
        static_cast<std::uint32_t>(lastY / chunkHeight),
        outdoorChunkRows_ - 1U);

    if (outdoorPresentationCacheValid_ &&
        firstChunkColumn == outdoorPresentationFirstChunkColumn_ &&
        lastChunkColumn == outdoorPresentationLastChunkColumn_ &&
        firstChunkRow == outdoorPresentationFirstChunkRow_ &&
        lastChunkRow == outdoorPresentationLastChunkRow_)
    {
        return outdoorPresentationCache_;
    }

    outdoorPresentationCacheValid_ = true;
    outdoorPresentationFirstChunkColumn_ = firstChunkColumn;
    outdoorPresentationLastChunkColumn_ = lastChunkColumn;
    outdoorPresentationFirstChunkRow_ = firstChunkRow;
    outdoorPresentationLastChunkRow_ = lastChunkRow;
    ++outdoorPresentationVisitSequence_;
    if (outdoorPresentationVisitSequence_ == 0U)
    {
        std::fill(outdoorTerrainVisitStamps_.begin(),
                  outdoorTerrainVisitStamps_.end(), 0U);
        std::fill(outdoorRoadVisitStamps_.begin(),
                  outdoorRoadVisitStamps_.end(), 0U);
        std::fill(outdoorPropVisitStamps_.begin(),
                  outdoorPropVisitStamps_.end(), 0U);
        std::fill(outdoorLandmarkVisitStamps_.begin(),
                  outdoorLandmarkVisitStamps_.end(), 0U);
        std::fill(outdoorResourcePointVisitStamps_.begin(),
                  outdoorResourcePointVisitStamps_.end(), 0U);
        std::fill(outdoorDistrictVisitStamps_.begin(),
                  outdoorDistrictVisitStamps_.end(), 0U);
        outdoorPresentationVisitSequence_ = 1U;
    }
    const std::uint32_t visitSequence = outdoorPresentationVisitSequence_;
    auto &result = outdoorPresentationCache_;
    result.terrainSpans.clear();
    result.roadCells.clear();
    result.props.clear();
    result.resourcePoints.clear();
    result.labels.clear();
    result.queriedChunkCount = 0U;
    result.cacheRevision = ++outdoorPresentationCacheRevision_;
    for (std::uint32_t row = firstChunkRow; row <= lastChunkRow; ++row)
    {
        for (std::uint32_t column = firstChunkColumn;
             column <= lastChunkColumn; ++column)
        {
            ++result.queriedChunkCount;
            const OutdoorPresentationChunk &chunk =
                outdoorPresentationChunks_[
                    static_cast<std::size_t>(row) *
                        outdoorChunkColumns_ + column];
            for (const std::size_t index : chunk.terrainSpanIndices)
                if (outdoorTerrainVisitStamps_[index] != visitSequence)
                {
                    outdoorTerrainVisitStamps_[index] = visitSequence;
                    result.terrainSpans.push_back(
                        outdoorLayout_.terrainSpans[index]);
                }
            for (const std::size_t index : chunk.roadCellIndices)
                if (outdoorRoadVisitStamps_[index] != visitSequence)
                {
                    outdoorRoadVisitStamps_[index] = visitSequence;
                    result.roadCells.push_back(
                        outdoorLayout_.roadCells[index]);
                }
            for (const std::size_t index : chunk.propIndices)
                if (outdoorPropVisitStamps_[index] != visitSequence)
                {
                    outdoorPropVisitStamps_[index] = visitSequence;
                    result.props.push_back(outdoorLayout_.props[index]);
                }
            for (const std::size_t index : chunk.landmarkIndices)
                if (outdoorLandmarkVisitStamps_[index] != visitSequence)
                {
                    outdoorLandmarkVisitStamps_[index] = visitSequence;
                    const auto &landmark = outdoorLayout_.landmarks[index];
                    result.labels.push_back({
                        landmark.displayName,
                        {landmark.bounds.position.x +
                             landmark.bounds.size.x * 0.5F,
                         landmark.bounds.position.y + 20.0F},
                        true});
                }
            for (const std::size_t index : chunk.resourcePointIndices)
                if (outdoorResourcePointVisitStamps_[index] != visitSequence)
                {
                    outdoorResourcePointVisitStamps_[index] = visitSequence;
                    result.resourcePoints.push_back(
                        outdoorLayout_.resourcePoints[index]);
                }
            for (const std::size_t index : chunk.districtLabelIndices)
                if (outdoorDistrictVisitStamps_[index] != visitSequence)
                {
                    outdoorDistrictVisitStamps_[index] = visitSequence;
                    result.labels.push_back({
                        outdoorLayout_.districts[index].displayName,
                        outdoorLayout_.districts[index].labelPosition,
                        false});
                }
        }
    }
    return result;
}

const std::vector<Particle> &
GameplayWorld::particles() const
{
    return shooting_.particles();
}

const std::vector<GroundItem> &
GameplayWorld::groundItems() const noexcept
{
    return groundItems_;
}

GridInventory &
GameplayWorld::inventory() noexcept
{
    return inventory_;
}

const GridInventory &
GameplayWorld::inventory() const noexcept
{
    return inventory_;
}

GridInventory &
GameplayWorld::containerInventory() noexcept
{
    return storageCabinet_.inventory();
}

const GridInventory &
GameplayWorld::containerInventory() const noexcept
{
    return storageCabinet_.inventory();
}

const StorageCabinet &
GameplayWorld::storageCabinet() const noexcept
{
    return storageCabinet_;
}

const ExtractionPoint &
GameplayWorld::extractionPoint() const noexcept
{
    return extractionPoint_;
}

const std::optional<ExtractionPoint> &
GameplayWorld::emergencyExtractionPoint() const noexcept
{
    return emergencyExtractionPoint_;
}

const std::optional<ExtractionPoint> &
GameplayWorld::conditionalExtractionPoint() const noexcept
{
    return conditionalExtractionPoint_;
}

std::uint64_t
GameplayWorld::conditionalExtractionMaximumWeightGrams() const noexcept
{
    return conditionalExtractionMaximumWeightGrams_;
}

const std::optional<ExtractionPoint> &
GameplayWorld::credentialExtractionPoint() const noexcept
{
    return credentialExtractionPoint_;
}

bool GameplayWorld::credentialExtractionUnlocked() const noexcept
{
    return credentialExtraction_ && credentialExtraction_->unlockedAtDeploy;
}

const std::optional<RaidCredentialExtractionSnapshot> &
GameplayWorld::credentialExtractionSnapshot() const noexcept
{
    return credentialExtraction_;
}

bool GameplayWorld::credentialInvestigationInRange() const
{
    if (!credentialExtraction_ || credentialExtraction_->investigationCompleted ||
        !raidSession_.isActive() || player_.isDead() || player_.isControlled())
        return false;
    const auto &definition = credentialExtraction_->definition;
    const Vec2 center = playerCenter(player_);
    return activeRaidSpaceId() == definition.investigationSpaceId &&
        distanceSquared(center, definition.investigationPoint) <=
            definition.investigationRadius * definition.investigationRadius &&
        activeBlockerIndex().hasLineOfSight(center, definition.investigationPoint) &&
        raidBoundsObservable(Rect{
            {definition.investigationPoint.x - 10.0F,
             definition.investigationPoint.y - 10.0F}, {20.0F, 20.0F}});
}

float GameplayWorld::credentialInvestigationProgress() const noexcept
{
    if (!credentialExtraction_) return 0.0F;
    return std::clamp(credentialInvestigationElapsedSeconds_ /
        credentialExtraction_->definition.investigationDurationSeconds, 0.0F, 1.0F);
}

std::optional<RaidCredentialInvestigationFact>
GameplayWorld::pendingCredentialInvestigation() const
{
    return pendingCredentialInvestigation_;
}

void GameplayWorld::acknowledgeCredentialInvestigation() noexcept
{
    if (credentialExtraction_ && pendingCredentialInvestigation_)
        credentialExtraction_->investigationCompleted = true;
    pendingCredentialInvestigation_.reset();
}

void GameplayWorld::cancelCredentialInvestigationInteraction() noexcept
{
    if (!credentialExtraction_ || !credentialExtraction_->investigationCompleted)
        credentialInvestigationElapsedSeconds_ = 0.0F;
    pendingCredentialInvestigation_.reset();
}

void GameplayWorld::interruptCredentialInteraction() noexcept
{
    cancelCredentialInvestigationInteraction();
    static_cast<void>(raidSession_.interruptCredentialExtraction());
}

void GameplayWorld::interruptFuelExtraction() noexcept
{
    if (raidSession_.interruptFuelExtraction()) fuelExtractionAsset_.reset();
}

std::optional<AssetInstanceId> GameplayWorld::completedFuelExtractionAsset() const noexcept
{
    if (raidSession_.state() != RaidSessionState::Extracted ||
        raidSession_.extractionRoute() != RaidExtractionRoute::Fuel)
        return std::nullopt;
    return fuelExtractionAsset_;
}

const RaidSession &
GameplayWorld::raidSession() const noexcept
{
    return raidSession_;
}

bool GameplayWorld::triggerHighRiskForDeveloper() noexcept
{
    return raidSession_.triggerHighRisk();
}

const RaidTacticalMapState &
GameplayWorld::tacticalMap() const noexcept
{
    return tacticalMap_;
}

std::optional<Vec2> GameplayWorld::visibleFieldIntelligenceContact() const noexcept
{
    if (!fieldIntelligenceContact_ || !inOutdoorRaidSpace() ||
        !raidSession_.isActive() || player_.isDead())
    {
        return std::nullopt;
    }

    const Vec2 center = playerCenter(player_);
    if (distanceSquared(center, *fieldIntelligenceContact_) >
            kFieldIntelligenceDiscoveryRadius * kFieldIntelligenceDiscoveryRadius ||
        smokeBlocksSight(center, *fieldIntelligenceContact_) ||
        !activeBlockerIndex().hasLineOfSight(center, *fieldIntelligenceContact_))
    {
        return std::nullopt;
    }
    return fieldIntelligenceContact_;
}

RaidFieldTradeAccess GameplayWorld::fieldIntelligenceTradeStatus() const noexcept
{
    if (!fieldIntelligenceContact_ || !inOutdoorRaidSpace() ||
        !raidSession_.isActive() || player_.isDead() || player_.isControlled())
    {
        return RaidFieldTradeAccess::Unavailable;
    }

    const Vec2 center = playerCenter(player_);
    if (distanceSquared(center, *fieldIntelligenceContact_) >
        kFieldIntelligenceInteractionRadius * kFieldIntelligenceInteractionRadius)
    {
        return RaidFieldTradeAccess::OutOfRange;
    }

    const auto &blockers = activeBlockerIndex();
    if (smokeBlocksSight(center, *fieldIntelligenceContact_) || !blockers.hasLineOfSight(center, *fieldIntelligenceContact_))
        return RaidFieldTradeAccess::Obstructed;

    for (const Enemy &enemy : activeEnemies())
    {
        if (enemy.isDead())
            continue;
        const Vec2 target = enemyCenter(enemy);
        if (distanceSquared(center, target) <=
                kFieldIntelligenceThreatRadius * kFieldIntelligenceThreatRadius &&
            !smokeBlocksSight(center, target) && blockers.hasLineOfSight(center, target))
        {
            return RaidFieldTradeAccess::Threatened;
        }
    }
    return RaidFieldTradeAccess::Available;
}

void GameplayWorld::grantFieldIntelligence(RaidIntelligenceCategory category) noexcept
{
    tacticalMap_.grantIntelligence(category);
}

std::size_t GameplayWorld::aliveEnemyCount() const noexcept
{
    const std::vector<Enemy> &enemySet = activeEnemies();
    return static_cast<std::size_t>(
        std::count_if(
            enemySet.begin(),
            enemySet.end(),
            [](const Enemy &enemy)
            {
                return !enemy.isDead();
            }));
}

std::size_t GameplayWorld::aliveInitialEnemyCount() const noexcept
{
    const auto countAlivePrefix = [](
        const std::vector<Enemy> &enemies,
        std::size_t initialCount)
    {
        const std::size_t count = std::min(initialCount, enemies.size());
        return static_cast<std::size_t>(std::count_if(
            enemies.begin(), enemies.begin() + count,
            [](const Enemy &enemy) { return !enemy.isDead(); }));
    };

    std::size_t alive = countAlivePrefix(
        enemies_, initialOutdoorEnemyCount_);
    for (const InteriorRuntime &interior : interiors_)
    {
        alive += countAlivePrefix(
            interior.enemies, interior.initialEnemyCount);
    }
    return alive;
}

std::uint32_t GameplayWorld::highRiskPressureWaveCount() const noexcept
{
    return highRiskPressureWaveCount_;
}

std::uint32_t GameplayWorld::highRiskActiveEnemyCap() const noexcept
{
    return highRiskActiveEnemyCap_;
}

float GameplayWorld::highRiskNextWaveSeconds() const noexcept
{
    return std::max(0.0F, highRiskNextWaveSeconds_);
}

const std::optional<ContentRect> &
GameplayWorld::highRiskControlPoint() const noexcept
{
    return highRiskControlPoint_;
}

const std::optional<ContentRect> &
GameplayWorld::highRiskAdvancedResourceArea() const noexcept
{
    return highRiskAdvancedResourceArea_;
}

float GameplayWorld::highRiskControlProgress() const noexcept
{
    if (highRiskActivationDurationSeconds_ <= 0.0F)
    {
        return 0.0F;
    }
    return std::clamp(highRiskActivationElapsedSeconds_ /
                          highRiskActivationDurationSeconds_,
                      0.0F,
                      1.0F);
}

float GameplayWorld::highRiskControlTimeRemaining() const noexcept
{
    return std::max(0.0F,
                    highRiskActivationDurationSeconds_ -
                        highRiskActivationElapsedSeconds_);
}

bool GameplayWorld::highRiskControlInteractionInRange() const noexcept
{
    if (!inOutdoorRaidSpace() || !highRiskControlPoint_.has_value() ||
        raidSession_.phase() != RaidPhase::Regular || !raidSession_.isActive())
    {
        return false;
    }
    return pointInside(*highRiskControlPoint_, playerCenter(player_));
}

const std::optional<ContentRect> &
GameplayWorld::ordinarySurvivorRescuePoint() const noexcept
{
    return ordinarySurvivorRescuePoint_;
}

float GameplayWorld::ordinarySurvivorRescueProgress() const noexcept
{
    if (ordinarySurvivorRescueDurationSeconds_ <= 0.0F)
    {
        return 0.0F;
    }
    return std::clamp(
        ordinarySurvivorRescueElapsedSeconds_ /
            ordinarySurvivorRescueDurationSeconds_,
        0.0F,
        1.0F);
}

float GameplayWorld::ordinarySurvivorRescueTimeRemaining() const noexcept
{
    return std::max(
        0.0F,
        ordinarySurvivorRescueDurationSeconds_ -
            ordinarySurvivorRescueElapsedSeconds_);
}

bool GameplayWorld::ordinarySurvivorRescueInteractionInRange() const noexcept
{
    if (hospitalEscortActor_)
        return raidSession_.isActive() && !ordinarySurvivorRescueSecured_ &&
            (nearHospitalEscort() || hospitalEscortAtHandoff());
    return inOutdoorRaidSpace() && ordinarySurvivorRescuePoint_.has_value() &&
           !ordinarySurvivorRescueSecured_ && raidSession_.isActive() &&
           pointInside(*ordinarySurvivorRescuePoint_, playerCenter(player_));
}

bool GameplayWorld::ordinarySurvivorRescueReady() const noexcept
{
    if (ordinarySurvivorRescueDurationSeconds_ <= 0.0F ||
        ordinarySurvivorRescueElapsedSeconds_ < ordinarySurvivorRescueDurationSeconds_)
        return false;
    return ordinarySurvivorRescueInteractionInRange() &&
        (!hospitalEscortActor_ || (hospitalEscortAtHandoff() && !hospitalEscortThreatened()));
}

bool GameplayWorld::nearHospitalEscort() const noexcept
{
    if (!inOutdoorRaidSpace() || !hospitalEscortActor_ || !hospitalEscortActor_->alive()) return false;
    const Vec2 player = playerCenter(player_), survivor = hospitalEscortActor_->center();
    constexpr float reach = RaidCompanionRuntime::kInteractionReach;
    return distanceSquared(player, survivor) <= reach * reach && !smokeBlocksSight(player, survivor) &&
        activeBlockerIndex().hasLineOfSight(player, survivor);
}

bool GameplayWorld::hospitalEscortAtHandoff() const noexcept
{
    return inOutdoorRaidSpace() && hospitalEscortActor_ && hospitalEscortActor_->alive() &&
        hospitalEscortOrder_ != HospitalEscortState::AwaitingContact &&
        pointInside(*ordinarySurvivorRescuePoint_, playerCenter(player_)) &&
        pointInside(*ordinarySurvivorRescuePoint_, hospitalEscortActor_->center());
}

bool GameplayWorld::hospitalEscortThreatened() const noexcept
{
    if (!inOutdoorRaidSpace() || !hospitalEscortActor_ || !hospitalEscortActor_->alive() || ordinarySurvivorRescueSecured_)
        return false;
    const Vec2 player = playerCenter(player_), survivor = hospitalEscortActor_->center();
    const auto &geometry = activeBlockerIndex();
    for (const auto &enemy : activeEnemies())
    {
        if (enemy.isDead()) continue;
        const Vec2 threat = enemyCenter(enemy);
        constexpr float rangeSquared = 180.0F * 180.0F;
        if ((distanceSquared(threat, survivor) <= rangeSquared && !smokeBlocksSight(threat, survivor) && geometry.hasLineOfSight(threat, survivor)) ||
            (distanceSquared(threat, player) <= rangeSquared && !smokeBlocksSight(threat, player) && geometry.hasLineOfSight(threat, player)))
            return true;
    }
    return false;
}

std::optional<HospitalEscortView> GameplayWorld::hospitalEscort() const
{
    if (!hospitalEscortActor_) return std::nullopt;
    HospitalEscortView view{hospitalEscortActor_->center(), *ordinarySurvivorRescuePoint_,
        hospitalEscortActor_->health(), hospitalEscortOrder_};
    if (ordinarySurvivorRescueSecured_) view.state = HospitalEscortState::Delivered;
    else if (!hospitalEscortActor_->alive()) view.state = HospitalEscortState::Down;
    view.outdoor = inOutdoorRaidSpace();
    view.inInteractionRange = !ordinarySurvivorRescueSecured_ && nearHospitalEscort();
    view.visible = view.outdoor && (view.inInteractionRange || raidBoundsObservable(hospitalEscortActor_->bounds()));
    view.atHandoff = hospitalEscortAtHandoff();
    view.threatened = view.visible && !ordinarySurvivorRescueSecured_ && hospitalEscortThreatened();
    return view;
}

void GameplayWorld::confirmOrdinarySurvivorRescue() noexcept
{
    if (ordinarySurvivorRescueReady())
    {
        ordinarySurvivorRescueSecured_ = true;
    }
}

void GameplayWorld::cancelOrdinarySurvivorRescueInteraction() noexcept
{
    if (!ordinarySurvivorRescueSecured_)
    {
        ordinarySurvivorRescueElapsedSeconds_ = 0.0F;
    }
}

float GameplayWorld::weaponSpreadDegrees() const noexcept
{
    return shooting_.spreadDegrees();
}

float GameplayWorld::weaponVisualRecoilPixels() const noexcept
{
    return shooting_.visualRecoilPixels();
}

WeaponAccuracyProjection
GameplayWorld::weaponAccuracyProjection() const noexcept
{
    return shooting_.accuracyProjection();
}

Vec2 GameplayWorld::weaponAimWorldPosition() const noexcept
{
    return shooting_.aimWorldPosition();
}

Vec2 GameplayWorld::weaponAimDirection() const noexcept
{
    return shooting_.aimDirection();
}

float GameplayWorld::weaponAimDownSightsProgress() const noexcept
{
    return shooting_.aimDownSightsProgress();
}

bool GameplayWorld::weaponAimBeyondEffectiveRange() const noexcept
{
    return shooting_.aimBeyondEffectiveRange();
}

bool GameplayWorld::weaponAimBeyondMaximumRange() const noexcept
{
    return shooting_.aimBeyondMaximumRange();
}

const std::vector<HitResult> &
GameplayWorld::hitResultsLastUpdate() const noexcept
{
    return shooting_.hitResultsLastUpdate();
}

bool GameplayWorld::shotFiredLastUpdate() const noexcept
{
    return shooting_.shotFiredLastUpdate();
}

WeaponAcousticsDefinition GameplayWorld::shotAcousticsLastUpdate() const noexcept
{
    return shooting_.shotAcousticsLastUpdate();
}

std::size_t GameplayWorld::enemiesAlertedLastUpdate() const noexcept
{
    return enemiesAlertedLastUpdate_;
}

std::size_t GameplayWorld::navigationQueriesLastUpdate() const noexcept
{
    return navigationQueriesLastUpdate_;
}

const RaidSimulationWorkload &
GameplayWorld::simulationWorkloadLastUpdate() const noexcept
{
    return simulationWorkloadLastUpdate_;
}

std::vector<std::uint64_t> GameplayWorld::navigationRefreshCounts() const
{
    std::vector<std::uint64_t> counts;
    counts.reserve(activeEnemies().size());
    for (const Enemy &enemy : activeEnemies())
    {
        counts.push_back(activeEnemies().state(enemy.combatTargetId()).navigation.refreshCount);
    }
    return counts;
}

void GameplayWorld::configureWeaponFire(
    const WeaponUseDefinition &definition)
{
    const WeaponHandlingParameters handling =
        deriveWeaponHandling(definition);
    configureWeaponFire(definition, handling, false);
}

void GameplayWorld::configureWeaponFire(
    const WeaponUseDefinition &definition,
    const WeaponHandlingParameters &handling,
    bool preserveWeaponFireTransientState)
{
    shooting_.configureWeapon(
        definition, handling, preserveWeaponFireTransientState);
}

void GameplayWorld::configureWeaponAmmunition(
    int penetration, int unarmoredDamageBonus) noexcept
{
    shooting_.configureAmmunition(penetration, unarmoredDamageBonus);
}

bool GameplayWorld::isAlphaRaidWorld() const noexcept
{
    return alphaRaidWorld_;
}

bool GameplayWorld::restorePlayerHealth(int amount)
{
    if (!raidSession_.isActive() || player_.isDead() || amount <= 0)
    {
        return false;
    }
    return player_.restoreHealth(amount) > 0;
}

bool GameplayWorld::markPlayerDead() noexcept
{
    if (!raidSession_.isActive() ||
        player_.isDead())
    {
        return false;
    }

    // 兼容既有领域命令，但不绕过 Player 唯一拥有的 Health。
    // 活动玩家的当前生命严格大于 0，因此不会触发非法伤害异常。
    return damagePlayer(
        player_.health());
}

bool GameplayWorld::damagePlayer(int damage)
{
    if (!raidSession_.isActive())
    {
        return false;
    }

    const bool killed =
        player_.takeDamage(damage);

    if (damage > 0 && raidSession_.phase() == RaidPhase::Regular)
    {
        highRiskActivationElapsedSeconds_ = 0.0F;
    }
    if (damage > 0)
        cancelCredentialInvestigationInteraction();

    if (!killed)
    {
        return false;
    }

    const bool markedDead =
        raidSession_.markPlayerDead();
    proximityAlarms_ = {};
    alarmAlertSeconds_ = 0;
    alarmTriggeredLastUpdate_ = false;
    melee_.cancelHeavyCharge();
    thrownIllumination_.clear();

    if (!markedDead)
    {
        // 活动态检查与 Health 的首次致死转换之间没有其他状态写入；
        // 到达这里意味着内部不变量已被破坏。
        std::terminate();
    }

    return true;
}

std::vector<PlayerDamageObservation>
GameplayWorld::takePlayerDamageObservations()
{
    std::vector<PlayerDamageObservation> observations;
    observations.swap(pendingPlayerDamageObservations_);
    return observations;
}

bool GameplayWorld::canCallSignalExtraction(const GameplayInput &input) const noexcept
{
    return !grenade_.active() && input.extractionEligible && !input.inventoryOpen &&
        !raidSpacePortalInteractionInRange() &&
        !(input.conditionalExtractionEligible && conditionalExtractionPoint_.has_value() &&
          conditionalExtractionPoint_->contains(playerCenter(player_))) &&
        inOutdoorRaidSpace() && raidSession_.emergencyExtractionOpen() &&
        raidSession_.state() == RaidSessionState::InRaid &&
        !player_.isControlled() && emergencyExtractionPoint_.has_value() &&
        emergencyExtractionPoint_->contains(playerCenter(player_)) &&
        !ordinarySurvivorRescueInteractionInRange();
}
