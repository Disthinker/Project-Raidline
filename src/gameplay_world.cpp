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

namespace {
const MapDefinition &defaultMap()
{
    return defaultV0MapDefinition();
}

std::vector<EnemySpawn> makeDefaultEnemySpawns()
{
    const EnemyDeploymentDefinition &deployment =
        publishedContentRegistry().enemyDeployment(
            defaultMap().enemyDeploymentId);
    std::vector<EnemySpawn> result;
    result.reserve(deployment.enemies.size());
    for (const EnemySpawnDefinition &enemy : deployment.enemies)
    {
        result.push_back(
            EnemySpawn{
                enemy.position,
                enemy.size,
                3});
    }
    return result;
}

std::vector<EnemySpawn> makeDefaultEnemySpawns(
    int maximumHealth)
{
    std::vector<EnemySpawn> result =
        makeDefaultEnemySpawns();
    for (EnemySpawn &enemy : result)
    {
        enemy.maxHealth = maximumHealth;
    }
    return result;
}

InventoryGridSize defaultInventorySize()
{
    return InventoryGridSize{
        defaultMap().defaultInventorySize.width,
        defaultMap().defaultInventorySize.height};
}

std::vector<GroundItemSpawn>
makeDefaultGroundItemSpawns()
{
    std::vector<GroundItemSpawn> result;
    result.reserve(defaultMap().groundItems.size());
    for (const GroundItemDefinition &item : defaultMap().groundItems)
    {
        const std::optional<ItemId> legacyId =
            legacyItemId(item.itemDefinitionId);
        if (!legacyId.has_value())
        {
            throw std::logic_error{
                "V0 map content requires a legacy ItemId adapter"};
        }
        result.push_back(
            GroundItemSpawn{
                *legacyId,
                item.position,
                item.quantity});
    }
    return result;
}

RaidUrbanWildlifeFlock makeUrbanWildlifeFlock(
    const RaidUrbanWildlifeHabitat &habitat)
{
    constexpr std::array<Vec2, 2> homeOffsets{{{-24.0F, 6.0F}, {20.0F, -10.0F}}};
    constexpr std::uint64_t identityStep = 0x9e3779b97f4a7c15ULL;
    RaidUrbanWildlifeFlock flock{habitat.instanceId, habitat.groundCenter, {}};
    const std::size_t count = std::min<std::size_t>(
        homeOffsets.size(), habitat.crowCount + habitat.sparrowCount);
    for (std::size_t index{}; index < count; ++index)
    {
        auto id = habitat.instanceId ^ (identityStep * (index + 1U));
        if (id == 0U) id = index + 1U;
        flock.birds.push_back({id,
            index < habitat.crowCount ? RaidUrbanBirdSpecies::Crow : RaidUrbanBirdSpecies::Sparrow,
            {habitat.groundCenter.x + homeOffsets[index].x, habitat.groundCenter.y + homeOffsets[index].y},
            index == 0 ? !habitat.initialFacingRight : habitat.initialFacingRight});
    }
    return flock;
}
} // namespace

GameplayWorld::GameplayWorld()
    : GameplayWorld{
          makeDefaultGroundItemSpawns(),
          defaultInventorySize(),
          ItemInstanceId{1},
          makeDefaultEnemySpawns(),
          3,
          PlayerHealthOverrideTag{}}
{
}

GameplayWorld::GameplayWorld(
    ItemInstanceId firstItemInstanceId)
    : GameplayWorld{
          makeDefaultGroundItemSpawns(),
          defaultInventorySize(),
          firstItemInstanceId,
          makeDefaultEnemySpawns(),
          3,
          PlayerHealthOverrideTag{}}
{
}

GameplayWorld::GameplayWorld(
    int enemyMaxHealth)
    : GameplayWorld{
          enemyMaxHealth,
          makeDefaultGroundItemSpawns(),
          defaultInventorySize()}
{
}

GameplayWorld::GameplayWorld(
    int enemyMaxHealth,
    int playerMaxHealth)
    : GameplayWorld{
          makeDefaultGroundItemSpawns(),
          defaultInventorySize(),
          ItemInstanceId{1},
          makeDefaultEnemySpawns(enemyMaxHealth),
          playerMaxHealth,
          PlayerHealthOverrideTag{}}
{
}

GameplayWorld::GameplayWorld(
    std::vector<EnemySpawn> initialEnemies,
    int playerMaxHealth)
    : GameplayWorld{
          makeDefaultGroundItemSpawns(),
          defaultInventorySize(),
          ItemInstanceId{1},
          std::move(initialEnemies),
          playerMaxHealth,
          PlayerHealthOverrideTag{}}
{
}

GameplayWorld::GameplayWorld(RaidWorldConfig config)
    : GameplayWorld{
          std::vector<GroundItemSpawn>{},
          defaultInventorySize(),
          ItemInstanceId{1},
          std::move(config.initialEnemies),
          config.playerMaximumHealth,
          PlayerHealthOverrideTag{}}
{
    if (!std::isfinite(config.worldSize.x) ||
        !std::isfinite(config.worldSize.y) ||
        config.worldSize.x <= 0.0F || config.worldSize.y <= 0.0F ||
        config.playerCurrentHealth <= 0 ||
        config.playerCurrentHealth > config.playerMaximumHealth ||
        !std::isfinite(config.normalExtractionDurationSeconds) ||
        config.normalExtractionDurationSeconds <= 0.0F)
    {
        throw std::invalid_argument{"RaidWorldConfig is invalid"};
    }
    worldSize_ = config.worldSize;
    if (config.fieldIntelligenceContact &&
        !pointInside(ContentRect{{}, worldSize_}, *config.fieldIntelligenceContact))
    {
        throw std::invalid_argument{"RaidWorldConfig field intelligence contact is invalid"};
    }
    fieldIntelligenceContact_ = config.fieldIntelligenceContact;
    lightConeObservationEnabled_ = config.lightConeObservationEnabled;
    noiseDecoyEnabled_ = config.noiseDecoyEnabled;
    grenadeEnabled_ = config.grenadeEnabled;
    alphaRaidWorld_ = true;
    deferPlayerDamageResolution_ = config.deferPlayerDamageResolution;
    ballisticBlockers_ = std::move(config.ballisticBlockers);
    outdoorLayout_ = std::move(config.outdoorLayout);
    for (const auto &habitat : config.urbanWildlifeHabitats)
    {
        if (!urbanWildlife_.addFlock(makeUrbanWildlifeFlock(habitat)))
            throw std::invalid_argument{"RaidWorldConfig urban wildlife habitat is invalid"};
    }
    outdoorColumns_ = config.outdoorColumns;
    outdoorRows_ = config.outdoorRows;
    outdoorChunkSizeCells_ = config.outdoorChunkSizeCells;
    if (outdoorLayout_.layoutVersion >= 3U)
    {
        if (outdoorColumns_ == 0U || outdoorRows_ == 0U ||
            outdoorChunkSizeCells_ == 0U)
        {
            throw std::invalid_argument{
                "RaidWorldConfig outdoor presentation grid is invalid"};
        }
        outdoorChunkColumns_ =
            (outdoorColumns_ + outdoorChunkSizeCells_ - 1U) /
            outdoorChunkSizeCells_;
        outdoorChunkRows_ =
            (outdoorRows_ + outdoorChunkSizeCells_ - 1U) /
            outdoorChunkSizeCells_;
        outdoorPresentationChunks_.resize(
            static_cast<std::size_t>(outdoorChunkColumns_) *
            outdoorChunkRows_);
        const auto bucket = [&](std::uint32_t column,
                                std::uint32_t row)
            -> OutdoorPresentationChunk &
        {
            const std::uint32_t chunkColumn = std::min(
                column / outdoorChunkSizeCells_,
                outdoorChunkColumns_ - 1U);
            const std::uint32_t chunkRow = std::min(
                row / outdoorChunkSizeCells_,
                outdoorChunkRows_ - 1U);
            return outdoorPresentationChunks_[
                static_cast<std::size_t>(chunkRow) *
                    outdoorChunkColumns_ + chunkColumn];
        };
        for (std::size_t index{};
             index < outdoorLayout_.terrainSpans.size(); ++index)
        {
            const RaidTerrainSpan &span = outdoorLayout_.terrainSpans[index];
            const std::uint32_t lastColumn = std::min(
                outdoorColumns_ - 1U,
                static_cast<std::uint32_t>(span.firstColumn) +
                    static_cast<std::uint32_t>(span.length) - 1U);
            const std::uint32_t firstChunkColumn =
                span.firstColumn / outdoorChunkSizeCells_;
            const std::uint32_t lastChunkColumn =
                lastColumn / outdoorChunkSizeCells_;
            for (std::uint32_t chunkColumn = firstChunkColumn;
                 chunkColumn <= lastChunkColumn; ++chunkColumn)
            {
                outdoorPresentationChunks_[
                    static_cast<std::size_t>(
                        span.row / outdoorChunkSizeCells_) *
                        outdoorChunkColumns_ + chunkColumn]
                    .terrainSpanIndices.push_back(index);
            }
        }
        for (std::size_t index{};
             index < outdoorLayout_.roadCells.size(); ++index)
        {
            const RaidOutdoorRoadCell &cell =
                outdoorLayout_.roadCells[index];
            bucket(cell.column, cell.row).roadCellIndices.push_back(index);
        }
        const float cellWidth = worldSize_.x /
            static_cast<float>(outdoorColumns_);
        const float cellHeight = worldSize_.y /
            static_cast<float>(outdoorRows_);
        const auto appendRect = [&](ContentRect bounds,
                                    std::size_t index,
                                    auto member)
        {
            const std::uint32_t firstColumn = static_cast<std::uint32_t>(
                std::clamp(std::floor(bounds.position.x / cellWidth),
                           0.0F,
                           static_cast<float>(outdoorColumns_ - 1U)));
            const std::uint32_t lastColumn = static_cast<std::uint32_t>(
                std::clamp(std::floor(
                               (bounds.position.x + bounds.size.x) /
                               cellWidth),
                           0.0F,
                           static_cast<float>(outdoorColumns_ - 1U)));
            const std::uint32_t firstRow = static_cast<std::uint32_t>(
                std::clamp(std::floor(bounds.position.y / cellHeight),
                           0.0F,
                           static_cast<float>(outdoorRows_ - 1U)));
            const std::uint32_t lastRow = static_cast<std::uint32_t>(
                std::clamp(std::floor(
                               (bounds.position.y + bounds.size.y) /
                               cellHeight),
                           0.0F,
                           static_cast<float>(outdoorRows_ - 1U)));
            for (std::uint32_t row = firstRow / outdoorChunkSizeCells_;
                 row <= lastRow / outdoorChunkSizeCells_; ++row)
            {
                for (std::uint32_t column =
                         firstColumn / outdoorChunkSizeCells_;
                     column <= lastColumn / outdoorChunkSizeCells_; ++column)
                {
                    auto &indices = outdoorPresentationChunks_[
                        static_cast<std::size_t>(row) *
                            outdoorChunkColumns_ + column].*member;
                    indices.push_back(index);
                }
            }
        };
        for (std::size_t index{}; index < outdoorLayout_.props.size(); ++index)
            appendRect(outdoorLayout_.props[index].bounds, index,
                       &OutdoorPresentationChunk::propIndices);
        for (std::size_t index{};
             index < outdoorLayout_.landmarks.size(); ++index)
            appendRect(outdoorLayout_.landmarks[index].bounds, index,
                       &OutdoorPresentationChunk::landmarkIndices);
        for (std::size_t index{};
             index < outdoorLayout_.resourcePoints.size(); ++index)
            appendRect(outdoorLayout_.resourcePoints[index].bounds, index,
                       &OutdoorPresentationChunk::resourcePointIndices);
        for (std::size_t index{};
             index < outdoorLayout_.districts.size(); ++index)
        {
            const Vec2 point = outdoorLayout_.districts[index].labelPosition;
            bucket(static_cast<std::uint32_t>(std::clamp(
                       std::floor(point.x / cellWidth), 0.0F,
                       static_cast<float>(outdoorColumns_ - 1U))),
                   static_cast<std::uint32_t>(std::clamp(
                       std::floor(point.y / cellHeight), 0.0F,
                       static_cast<float>(outdoorRows_ - 1U))))
                .districtLabelIndices.push_back(index);
        }
        outdoorTerrainVisitStamps_.resize(
            outdoorLayout_.terrainSpans.size());
        outdoorRoadVisitStamps_.resize(outdoorLayout_.roadCells.size());
        outdoorPropVisitStamps_.resize(outdoorLayout_.props.size());
        outdoorLandmarkVisitStamps_.resize(
            outdoorLayout_.landmarks.size());
        outdoorResourcePointVisitStamps_.resize(
            outdoorLayout_.resourcePoints.size());
        outdoorDistrictVisitStamps_.resize(
            outdoorLayout_.districts.size());
    }
    for (const BallisticBlocker &blocker : ballisticBlockers_)
    {
        if (blocker.id == 0 ||
            !std::isfinite(blocker.bounds.position.x) ||
            !std::isfinite(blocker.bounds.position.y) ||
            !std::isfinite(blocker.bounds.size.x) ||
            !std::isfinite(blocker.bounds.size.y) ||
            blocker.bounds.size.x <= 0.0F ||
            blocker.bounds.size.y <= 0.0F)
        {
            throw std::invalid_argument{
                "RaidWorldConfig ballistic blocker is invalid"};
        }
    }
    interiors_.reserve(config.interiors.size());
    for (RaidInteriorWorldConfig &interiorConfig : config.interiors)
    {
        if (interiorConfig.id.value().empty() ||
            interiorConfig.id == outdoorRaidSpaceId() ||
            !std::isfinite(interiorConfig.worldSize.x) ||
            !std::isfinite(interiorConfig.worldSize.y) ||
            interiorConfig.worldSize.x <= 0.0F ||
            interiorConfig.worldSize.y <= 0.0F ||
            std::any_of(
                interiors_.begin(), interiors_.end(),
                [&](const InteriorRuntime &candidate)
                { return candidate.id == interiorConfig.id; }))
        {
            throw std::invalid_argument{
                "RaidWorldConfig interior identity is invalid"};
        }
        InteriorRuntime interior{
            interiorConfig.id,
            std::move(interiorConfig.displayName),
            interiorConfig.layoutKnown,
            interiorConfig.worldSize,
            interiorConfig.exteriorEntrance,
            interiorConfig.exteriorReturn,
            interiorConfig.interiorSpawn,
            interiorConfig.interiorExit,
            {},
            std::move(interiorConfig.ballisticBlockers)};
        interior.lightEnvironment = interiorConfig.lightEnvironment;
        for (const BallisticBlocker &blocker : interior.ballisticBlockers)
        {
            if (blocker.id == 0 ||
                !std::isfinite(blocker.bounds.position.x) ||
                !std::isfinite(blocker.bounds.position.y) ||
                !std::isfinite(blocker.bounds.size.x) ||
                !std::isfinite(blocker.bounds.size.y) ||
                blocker.bounds.size.x <= 0.0F ||
                blocker.bounds.size.y <= 0.0F)
            {
                throw std::invalid_argument{
                    "RaidWorldConfig interior blocker is invalid"};
            }
        }
        interior.enemies.reserve(interiorConfig.initialEnemies.size());
        for (const EnemySpawn &spawn : interiorConfig.initialEnemies)
        {
            if (!std::isfinite(spawn.position.x) ||
                !std::isfinite(spawn.position.y) ||
                !std::isfinite(spawn.size.x) ||
                !std::isfinite(spawn.size.y) || spawn.size.x <= 0.0F ||
                spawn.size.y <= 0.0F || spawn.maxHealth <= 0 ||
                nextCombatTargetId_ ==
                    std::numeric_limits<CombatTargetId>::max())
            {
                throw std::invalid_argument{
                    "RaidWorldConfig interior enemy is invalid"};
            }
            interior.enemies.spawn(Enemy{
                spawn.position,
                spawn.size,
                Vec2{},
                spawn.maxHealth,
                nextCombatTargetId_++, spawn.torsoArmor, spawn.variant});
            const Vec2 spawnCenter{
                spawn.position.x + spawn.size.x * 0.5F,
                spawn.position.y + spawn.size.y * 0.5F};
            interior.enemies.state(interior.enemies.back().combatTargetId()).encounter = EnemyEncounterRuntime{
                spawn.encounterGroupInstanceId,
                spawn.encounterKind,
                spawn.encounterGroupInstanceId.empty()
                    ? spawnCenter
                    : spawn.encounterHome,
                spawn.patrolPoints,
                0U,
                spawn.ambushActivationDistance};
            interior.enemies.state(interior.enemies.back().combatTargetId()).noiseResponsive = true;
        }
        interior.initialEnemyCount = interior.enemies.size();
        interior.blockerIndex = RaidSpaceBlockerIndex::build(
            interior.worldSize,
            interior.ballisticBlockers);
        if (!interior.blockerIndex.has_value())
        {
            throw std::invalid_argument{
                "RaidWorldConfig interior blocker index is invalid"};
        }
        interiors_.push_back(std::move(interior));
    }
    developerRange_ = config.developerRange;
    developerImpactTarget_ = config.developerRange && config.developerImpactTarget;
    for (const auto &spawn : config.volatileBarrels)
    {
        const Rect bounds = volatileBarrelBounds(spawn.center);
        if (!spawn.id || !std::isfinite(spawn.center.x) || !std::isfinite(spawn.center.y) ||
            bounds.position.x < 0 || bounds.position.y < 0 ||
            bounds.position.x + bounds.size.x > config.worldSize.x ||
            bounds.position.y + bounds.size.y > config.worldSize.y ||
            std::ranges::any_of(volatileBarrels_, [&](const auto &other) { return other.id == spawn.id; }))
            throw std::invalid_argument{"Invalid outdoor volatile barrel"};
        volatileBarrels_.push_back({spawn, false});
        intactBarrelTargets_.push_back({spawn.id, bounds});
    }
    pendingBarrelIds_.reserve(volatileBarrels_.size());
    player_ = Player{
        config.playerSpawn.x,
        config.playerSpawn.y,
        config.playerMaximumHealth,
        config.playerCurrentHealth};
    extractionPoint_ = ExtractionPoint{
        config.extractionPoint.position,
        config.extractionPoint.size};

    if (config.rescue.has_value())
    {
        const auto &rescue = *config.rescue;
        if (!std::isfinite(rescue.transferPoint.position.x) ||
            !std::isfinite(rescue.transferPoint.position.y) ||
            !std::isfinite(rescue.transferPoint.size.x) ||
            !std::isfinite(rescue.transferPoint.size.y) ||
            rescue.transferPoint.size.x <= 0.0F ||
            rescue.transferPoint.size.y <= 0.0F ||
            !std::isfinite(rescue.interactionDurationSeconds) ||
            rescue.interactionDurationSeconds <= 0.0F)
        {
            throw std::invalid_argument{
                "RaidWorldConfig rescue settings are invalid"};
        }
        ordinarySurvivorRescuePoint_ = rescue.transferPoint;
        ordinarySurvivorRescueDurationSeconds_ =
            rescue.interactionDurationSeconds;
        if (rescue.escortStart)
        {
            const Vec2 half{RaidCompanionRuntime::kSize.x * 0.5F, RaidCompanionRuntime::kSize.y * 0.5F};
            if (!std::isfinite(rescue.escortStart->x) || !std::isfinite(rescue.escortStart->y) ||
                rescue.escortStart->x < half.x || rescue.escortStart->x > config.worldSize.x - half.x ||
                rescue.escortStart->y < half.y || rescue.escortStart->y > config.worldSize.y - half.y)
                throw std::invalid_argument{"Hospital escort must start within outdoor bounds"};
            hospitalEscortActor_.emplace(Vec2{rescue.escortStart->x - half.x, rescue.escortStart->y - half.y}, 210.0F, 260.0F);
            hospitalEscortActor_->setMovementOrder(FireSupportMovementOrder::Hold);
        }
    }

    if (config.nightRendezvous)
    {
        const auto &bounds = *config.nightRendezvous;
        constexpr float diameter = kRaidNightRendezvousCoverRadius * 2.0F;
        if (!std::isfinite(bounds.position.x) || !std::isfinite(bounds.position.y) ||
            bounds.size.x != diameter || bounds.size.y != diameter ||
            bounds.position.x < 0.0F || bounds.position.y < 0.0F ||
            bounds.position.x + diameter > worldSize_.x ||
            bounds.position.y + diameter > worldSize_.y)
            throw std::invalid_argument{"Raid night rendezvous has invalid bounds"};
        nightRendezvous_ = RaidNightRendezvousView{bounds};
    }
    nightRendezvousUnavailable_ = config.nightRendezvousUnavailable;

    if (config.highRisk.enabled)
    {
        const HighRiskWorldConfig &highRisk = config.highRisk;
        const bool conditionalExtractionEnabled =
            std::isfinite(highRisk.conditionalExtractionDurationSeconds) &&
            highRisk.conditionalExtractionDurationSeconds > 0.0F;
        if (!std::isfinite(highRisk.regularPhaseDurationSeconds) ||
            highRisk.regularPhaseDurationSeconds <= 0.0F ||
            !std::isfinite(highRisk.emergencyExtractionDurationSeconds) ||
            highRisk.emergencyExtractionDurationSeconds <= 0.0F ||
            !std::isfinite(highRisk.conditionalExtractionDurationSeconds) ||
            highRisk.conditionalExtractionDurationSeconds < 0.0F ||
            (conditionalExtractionEnabled &&
             (highRisk.conditionalExtractionMaximumWeightGrams == 0U ||
              !std::isfinite(highRisk.conditionalExtractionPoint.position.x) ||
              !std::isfinite(highRisk.conditionalExtractionPoint.position.y) ||
              !std::isfinite(highRisk.conditionalExtractionPoint.size.x) ||
              !std::isfinite(highRisk.conditionalExtractionPoint.size.y) ||
              highRisk.conditionalExtractionPoint.size.x <= 0.0F ||
              highRisk.conditionalExtractionPoint.size.y <= 0.0F)) ||
            !std::isfinite(highRisk.initialWaveDelaySeconds) ||
            highRisk.initialWaveDelaySeconds <= 0.0F ||
            !std::isfinite(highRisk.waveIntervalSeconds) ||
            highRisk.waveIntervalSeconds <= 0.0F ||
            highRisk.waveSize == 0U ||
            highRisk.activeEnemyCap == 0U ||
            highRisk.waveSize > highRisk.activeEnemyCap ||
            aliveEnemyCount() > highRisk.activeEnemyCap ||
            highRisk.pressureSpawns.empty() ||
            !std::isfinite(highRisk.activationDurationSeconds) ||
            highRisk.activationDurationSeconds <= 0.0F ||
            !std::isfinite(highRisk.activationControlPoint.position.x) ||
            !std::isfinite(highRisk.activationControlPoint.position.y) ||
            !std::isfinite(highRisk.activationControlPoint.size.x) ||
            !std::isfinite(highRisk.activationControlPoint.size.y) ||
            highRisk.activationControlPoint.size.x <= 0.0F ||
            highRisk.activationControlPoint.size.y <= 0.0F ||
            !std::isfinite(highRisk.advancedResourceArea.position.x) ||
            !std::isfinite(highRisk.advancedResourceArea.position.y) ||
            !std::isfinite(highRisk.advancedResourceArea.size.x) ||
            !std::isfinite(highRisk.advancedResourceArea.size.y) ||
            highRisk.advancedResourceArea.size.x <= 0.0F ||
            highRisk.advancedResourceArea.size.y <= 0.0F)
        {
            throw std::invalid_argument{
                "RaidWorldConfig high-risk settings are invalid"};
        }
        for (const EnemySpawn &spawn : highRisk.pressureSpawns)
        {
            if (!std::isfinite(spawn.position.x) ||
                !std::isfinite(spawn.position.y) ||
                !std::isfinite(spawn.size.x) ||
                !std::isfinite(spawn.size.y) ||
                spawn.size.x <= 0.0F ||
                spawn.size.y <= 0.0F ||
                spawn.maxHealth <= 0)
            {
                throw std::invalid_argument{
                    "RaidWorldConfig high-risk pressure spawn is invalid"};
            }
        }

        emergencyExtractionPoint_.emplace(
            highRisk.emergencyExtractionPoint.position,
            highRisk.emergencyExtractionPoint.size);
        if (conditionalExtractionEnabled)
        {
            conditionalExtractionPoint_.emplace(
                highRisk.conditionalExtractionPoint.position,
                highRisk.conditionalExtractionPoint.size);
            conditionalExtractionMaximumWeightGrams_ =
                highRisk.conditionalExtractionMaximumWeightGrams;
        }
        highRiskPressureSpawns_ = highRisk.pressureSpawns;
        highRiskWaveIntervalSeconds_ = highRisk.waveIntervalSeconds;
        highRiskNextWaveSeconds_ = highRisk.initialWaveDelaySeconds;
        highRiskWaveSize_ = highRisk.waveSize;
        highRiskActiveEnemyCap_ = highRisk.activeEnemyCap;
        highRiskControlPoint_ = highRisk.activationControlPoint;
        highRiskAdvancedResourceArea_ = highRisk.advancedResourceArea;
        highRiskActivationDurationSeconds_ = highRisk.activationDurationSeconds;
        nextHighRiskPressureSpawnIndex_ =
            static_cast<std::size_t>(
                highRisk.seed % highRiskPressureSpawns_.size());
    }

    if (config.credentialExtraction)
    {
        const auto &snapshot = *config.credentialExtraction;
        const auto &definition = snapshot.definition;
        const auto interior = std::find_if(interiors_.begin(), interiors_.end(),
            [&](const InteriorRuntime &candidate)
            { return candidate.id == definition.investigationSpaceId; });
        const auto finitePoint = [](Vec2 point)
        { return std::isfinite(point.x) && std::isfinite(point.y); };
        const ContentRect exit = definition.extractionPoint;
        if (!config.highRisk.enabled || !definition.permissionId.valid() ||
            definition.investigationPointId.empty() ||
            definition.investigationSpaceId == outdoorRaidSpaceId() ||
            interior == interiors_.end() ||
            snapshot.rulesVersion != kRaidCredentialExtractionRulesVersion ||
            !finitePoint(definition.investigationPoint) ||
            definition.investigationPoint.x < 0.0F ||
            definition.investigationPoint.y < 0.0F ||
            definition.investigationPoint.x > interior->worldSize.x ||
            definition.investigationPoint.y > interior->worldSize.y ||
            !std::isfinite(definition.investigationRadius) ||
            definition.investigationRadius <= 0.0F ||
            !std::isfinite(definition.investigationDurationSeconds) ||
            definition.investigationDurationSeconds <= 0.0F ||
            !std::isfinite(definition.extractionDurationSeconds) ||
            definition.extractionDurationSeconds <= 0.0F ||
            !finitePoint(exit.position) || !finitePoint(exit.size) ||
            exit.position.x < 0.0F || exit.position.y < 0.0F ||
            exit.size.x <= 0.0F || exit.size.y <= 0.0F ||
            exit.position.x + exit.size.x > config.worldSize.x ||
            exit.position.y + exit.size.y > config.worldSize.y)
        {
            throw std::invalid_argument{
                "RaidWorldConfig credential settings are invalid"};
        }
        credentialExtraction_ = snapshot;
        credentialExtractionPoint_.emplace(exit.position, exit.size);
        if (snapshot.investigationCompleted)
            credentialInvestigationElapsedSeconds_ =
                definition.investigationDurationSeconds;
    }

    raidSession_ = RaidSession{RaidSessionConfig{
        0.0F,
        config.normalExtractionDurationSeconds,
        false,
        HighRiskRaidSessionConfig{
            config.highRisk.enabled,
            config.highRisk.regularPhaseDurationSeconds,
            config.highRisk.emergencyExtractionDurationSeconds,
            config.highRisk.conditionalExtractionDurationSeconds,
            config.highRisk.fuelExtraction},
        credentialExtraction_ && credentialExtraction_->unlockedAtDeploy
            ? credentialExtraction_->definition.extractionDurationSeconds
            : 0.0F}};
    std::vector<Vec2> initialEnemyCenters;
    initialEnemyCenters.reserve(enemies_.size());
    for (const Enemy &enemy : enemies_)
    {
        initialEnemyCenters.push_back(enemyCenter(enemy));
    }
    std::vector<RaidSpecialLocationMapState> specialLocations;
    specialLocations.reserve(interiors_.size());
    for (const InteriorRuntime &interior : interiors_)
    {
        specialLocations.push_back(RaidSpecialLocationMapState{
            interior.id,
            interior.displayName,
            interior.exteriorEntrance,
            false});
    }
    tacticalMap_.configure(
        config.worldSize,
        config.intelligence,
        config.extractionPoint,
        config.highRisk.enabled
            ? std::optional<ContentRect>{
                  config.highRisk.emergencyExtractionPoint}
            : std::nullopt,
        conditionalExtractionPoint_.has_value()
            ? std::optional<ContentRect>{
                  config.highRisk.conditionalExtractionPoint}
            : std::nullopt,
        config.highRisk.enabled
            ? std::optional<ContentRect>{config.highRisk.advancedResourceArea}
            : std::nullopt,
        std::move(initialEnemyCenters),
        std::move(specialLocations),
        std::move(config.tacticalObjectives),
        credentialExtraction_
            ? std::optional<ContentRect>{credentialExtraction_->definition.extractionPoint}
            : std::nullopt);
    tacticalMap_.configureOutdoorLayout(
        outdoorLayout_, outdoorColumns_, outdoorRows_);
    tacticalMap_.revealAround(playerCenter(player_));
    outdoorBlockerIndex_ = RaidSpaceBlockerIndex::build(
        worldSize_,
        ballisticBlockers_);
    if (!outdoorBlockerIndex_.has_value())
    {
        throw std::invalid_argument{
            "RaidWorldConfig outdoor blocker index is invalid"};
    }
    if (config.lostWeaponPursuitFallback || lostWeaponCarrierId_ != kInvalidCombatTargetId)
    {
        if (!config.lostWeaponPursuitFallback ||
            lostWeaponCarrierId_ == kInvalidCombatTargetId ||
            lostWeaponCarrierHalfSize_.x < player_.size() / 2.0F ||
            lostWeaponCarrierHalfSize_.y < player_.size() / 2.0F ||
            !lostWeaponCorpseFits(*config.lostWeaponPursuitFallback, *outdoorBlockerIndex_))
        {
            throw std::invalid_argument{"RaidWorldConfig lost weapon pursuit is invalid"};
        }
        lostWeaponPursuitFallback_ = config.lostWeaponPursuitFallback;
    }
    cacheNavigationFieldsForSpace(
        outdoorRaidSpaceId(),
        worldSize_,
        ballisticBlockers_,
        enemies_.view());
    std::array<Rect, 3> occupied{};
    std::size_t occupiedCount{};
    for (std::size_t slot{}; slot < squad_.size(); ++slot)
    {
        const auto &weapon = slot == 0 && config.fireSupport ? config.fireSupport : config.squadWeapons[slot];
        if (!weapon) continue;
        const auto landing = fireSupportLanding(playerBounds(player_), *outdoorBlockerIndex_, {}, false,
            std::span{occupied}.first(occupiedCount));
        if (!landing) throw std::invalid_argument{"RaidWorldConfig squad spawn is blocked"};
        auto &actor = squad_[slot].emplace(*weapon, *landing);
        actor.setDeploymentHealth(config.squadInitialHealth[slot]);
        occupied[occupiedCount++] = actor.bounds();
        squadPresent_ = true;
    }
    if (squadPresent_)
        cacheNavigationFieldForSpace(navigationFieldCache_, outdoorRaidSpaceId(), RaidFireSupportRuntime::kSize,
            worldSize_, ballisticBlockers_);
    for (const InteriorRuntime &interior : interiors_)
    {
        cacheNavigationFieldsForSpace(
            interior.id,
            interior.worldSize,
            interior.ballisticBlockers,
            interior.enemies.view());
        if (squadPresent_)
            cacheNavigationFieldForSpace(navigationFieldCache_, interior.id, RaidFireSupportRuntime::kSize,
                interior.worldSize, interior.ballisticBlockers);
    }
    if (config.freightBreachEnabled)
    {
        prepareFreightBreachDoor();
    }
    if (config.roadBlockade)
    {
        if (!config.highRisk.enabled)
            throw std::invalid_argument{"Road blockade requires a high-risk phase"};
        prepareRoadBlockade(*config.roadBlockade);
    }
    if (!raidSession_.start())
    {
        throw std::logic_error{"Alpha Raid session failed to start"};
    }
}

GameplayWorld::GameplayWorld(
    int enemyMaxHealth,
    std::vector<GroundItemSpawn> initialGroundItems)
    : GameplayWorld{
          enemyMaxHealth,
          std::move(initialGroundItems),
          defaultInventorySize()}
{
}

GameplayWorld::GameplayWorld(
    int enemyMaxHealth,
    std::vector<GroundItemSpawn> initialGroundItems,
    InventoryGridSize inventorySize)
    : GameplayWorld{
          enemyMaxHealth,
          std::move(initialGroundItems),
          inventorySize,
          ItemInstanceId{1}}
{
}

GameplayWorld::GameplayWorld(
    int enemyMaxHealth,
    std::vector<GroundItemSpawn> initialGroundItems,
    InventoryGridSize inventorySize,
    ItemInstanceId firstItemInstanceId)
    : GameplayWorld{
          std::move(initialGroundItems),
          inventorySize,
          firstItemInstanceId,
          makeDefaultEnemySpawns(enemyMaxHealth),
          3,
          PlayerHealthOverrideTag{}}
{
}

GameplayWorld::GameplayWorld(
    std::vector<GroundItemSpawn> initialGroundItems,
    InventoryGridSize inventorySize,
    ItemInstanceId firstItemInstanceId,
    std::vector<EnemySpawn> initialEnemies,
    int playerMaxHealth,
    PlayerHealthOverrideTag)
    : player_{
          defaultMap().playerSpawn.x,
          defaultMap().playerSpawn.y,
          playerMaxHealth},
      inventory_{inventorySize},
      storageCabinet_{
          defaultMap().storageCabinet.bounds.position,
          defaultMap().storageCabinet.bounds.size,
          defaultMap().storageCabinet.interactionRange,
          InventoryGridSize{
              defaultMap().storageCabinet.inventorySize.width,
              defaultMap().storageCabinet.inventorySize.height}},
      extractionPoint_{
          defaultMap().extractionPoint.position,
          defaultMap().extractionPoint.size},
      raidSession_{
          RaidSessionConfig{
              defaultMap().raidRules.durationSeconds,
              defaultMap().raidRules.extractionDurationSeconds}},
      nextItemInstanceId_{firstItemInstanceId}
{
    if (firstItemInstanceId == 0)
    {
        throw std::invalid_argument{
            "GameplayWorld first ItemInstanceId must be greater than zero"};
    }

    const ItemInstanceId maximumId =
        std::numeric_limits<ItemInstanceId>::max();

    if (initialGroundItems.size() >
        static_cast<std::size_t>(
            maximumId - firstItemInstanceId))
    {
        throw std::overflow_error{
            "GameplayWorld does not have enough ItemInstanceId values"};
    }

    if (initialEnemies.size() >
        static_cast<std::size_t>(
            std::numeric_limits<CombatTargetId>::max() -
            nextCombatTargetId_))
    {
        throw std::overflow_error{
            "GameplayWorld does not have enough CombatTargetId values"};
    }
    enemies_.reserve(initialEnemies.size());
    for (const EnemySpawn &spawn : initialEnemies)
    {
        if (!std::isfinite(spawn.position.x) ||
            !std::isfinite(spawn.position.y) ||
            !std::isfinite(spawn.size.x) ||
            !std::isfinite(spawn.size.y) ||
            spawn.size.x <= 0.0F ||
            spawn.size.y <= 0.0F ||
            spawn.maxHealth <= 0)
        {
            throw std::invalid_argument{
                "GameplayWorld EnemySpawn contains invalid values"};
        }

        enemies_.spawn(Enemy{
            spawn.position,
            spawn.size,
            Vec2{},
            spawn.maxHealth,
            nextCombatTargetId_++, spawn.torsoArmor, spawn.variant});
        if (spawn.armedScavenger)
        {
            enemies_.back().markArmedScavenger();
            addArmedScavenger(spawn, enemies_.back().combatTargetId());
        }
        if (!spawn.sourceEnemyId.empty())
            corpseSources_.emplace(enemies_.back().combatTargetId(), RaidCorpseDeathFact{spawn.sourceEnemyId, outdoorRaidSpaceId(), {spawn.size.x * 0.5F, spawn.size.y * 0.5F}});
        if (spawn.lostWeaponCarrier)
        {
            if (lostWeaponCarrierId_ != kInvalidCombatTargetId || !spawn.sourceEnemyId.empty() ||
                spawn.encounterKind != RaidEncounterKind::Patrol || spawn.patrolPoints.size() != 2U)
            {
                throw std::invalid_argument{"RaidWorldConfig lost weapon carrier is invalid"};
            }
            lostWeaponCarrierId_ = enemies_.back().combatTargetId();
            lostWeaponCarrierHalfSize_ = {spawn.size.x / 2.0F, spawn.size.y / 2.0F};
        }
        const Vec2 spawnCenter{
            spawn.position.x + spawn.size.x * 0.5F,
            spawn.position.y + spawn.size.y * 0.5F};
        enemies_.state(enemies_.back().combatTargetId()).encounter = EnemyEncounterRuntime{
            spawn.encounterGroupInstanceId,
            spawn.encounterKind,
            spawn.encounterGroupInstanceId.empty()
                ? spawnCenter
                : spawn.encounterHome,
            spawn.patrolPoints,
            0U,
            spawn.ambushActivationDistance};
        enemies_.state(enemies_.back().combatTargetId()).noiseResponsive = !spawn.armedScavenger;
    }
    initialOutdoorEnemyCount_ = enemies_.size();
    outdoorBlockerIndex_ = RaidSpaceBlockerIndex::build(
        worldSize_,
        ballisticBlockers_);
    if (!outdoorBlockerIndex_.has_value())
    {
        throw std::logic_error{
            "GameplayWorld failed to build its blocker index"};
    }

    groundItems_.reserve(
        initialGroundItems.size());

    for (
        const GroundItemSpawn &spawn :
        initialGroundItems)
    {
        spawnGroundItem(
            spawn.definitionId,
            spawn.position,
            spawn.quantity);
    }

    const bool raidStarted =
        raidSession_.start();

    if (!raidStarted)
    {
        throw std::logic_error{
            "GameplayWorld failed to start its raid session"};
    }
}
