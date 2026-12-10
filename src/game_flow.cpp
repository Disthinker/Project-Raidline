#include "game_flow.h"
#include "home_town_rooms.h"
#include "home_town_progress.h"

#include <algorithm>
#include <utility>
#include <type_traits>

namespace
{
std::optional<BaseFacilityDefinitionId> facilityDefinitionId(
    BaseFacilityKind facility)
{
    switch (facility)
    {
    case BaseFacilityKind::Storage:
        return BaseFacilityDefinitionId{"base_facility.warehouse"};
    case BaseFacilityKind::Medical:
        return BaseFacilityDefinitionId{"base_facility.medical"};
    case BaseFacilityKind::Dormitory:
        return BaseFacilityDefinitionId{"base_facility.dormitory"};
    case BaseFacilityKind::KitchenWater:
        return BaseFacilityDefinitionId{"base_facility.kitchen_water"};
    case BaseFacilityKind::Workshop:
        return BaseFacilityDefinitionId{"base_facility.workshop"};
    case BaseFacilityKind::Generator:
        return kBaseGeneratorFacilityId;
    case BaseFacilityKind::Supply:
    case BaseFacilityKind::Allocation:
    case BaseFacilityKind::RaidGate:
        return std::nullopt;
    }
    return std::nullopt;
}

std::optional<BaseFacilityKind> facilityKind(
    const BaseFacilityDefinitionId &definitionId)
{
    if (definitionId == BaseFacilityDefinitionId{"base_facility.warehouse"})
        return BaseFacilityKind::Storage;
    if (definitionId == BaseFacilityDefinitionId{"base_facility.medical"})
        return BaseFacilityKind::Medical;
    if (definitionId == BaseFacilityDefinitionId{"base_facility.dormitory"})
        return BaseFacilityKind::Dormitory;
    if (definitionId ==
        BaseFacilityDefinitionId{"base_facility.kitchen_water"})
        return BaseFacilityKind::KitchenWater;
    if (definitionId == BaseFacilityDefinitionId{"base_facility.workshop"})
        return BaseFacilityKind::Workshop;
    if (definitionId == kBaseGeneratorFacilityId)
        return BaseFacilityKind::Generator;
    return std::nullopt;
}
}

GameFlow::GameFlow() = default;

ProfileUiSubmission GameFlow::requestBaseWorldUiCommand(const BaseWorldUiCommand &command,std::string transactionId)
{
    const auto denied=[](const char *message){return ProfileUiSubmission{0,false,false,DomainErrorCode::IllegalDestination,message};};
    if(state_!=GameFlowState::Base)return denied("Base world is not active");
    return std::visit([&](const auto &typed)->ProfileUiSubmission {
        using T=std::decay_t<decltype(typed)>;
        if constexpr(std::is_same_v<T,BaseUiDropAsset>) {
            const auto position=typed.worldPosition.value_or(baseGroundAccess().dropPosition);
            return gameSession_.requestProfileUiCommand(BaseGroundCommand{DropBaseGroundAssetCommand{typed.assetId,typed.quantity,typed.orientation,baseGroundPlacementAccess(position)}},std::move(transactionId));
        } else if constexpr(std::is_same_v<T,BaseUiPickupAsset>) {
            if(typed.management && !baseWorld_.canAccessStash())return denied("Base management requires warehouse access");
            auto access=baseGroundAccess();access.managementAccess=typed.management;
            return gameSession_.requestProfileUiCommand(BaseGroundCommand{PickupBaseGroundAssetCommand{typed.assetId,std::move(access)}},std::move(transactionId));
        } else if constexpr(std::is_same_v<T,BaseUiRepositionAsset>) {
            return gameSession_.requestProfileUiCommand(BaseGroundCommand{RepositionBaseGroundAssetCommand{typed.assetId,typed.orientation,baseGroundPlacementAccess(typed.worldPosition)}},std::move(transactionId));
        } else if constexpr(std::is_same_v<T,BaseUiInstallFacility>) {
            return gameSession_.requestProfileUiCommand(baseFacilityInstallCommand(typed.facility,typed.worldPosition),std::move(transactionId));
        } else if constexpr(std::is_same_v<T,BaseUiRepositionFacility>) {
            return gameSession_.requestProfileUiCommand(baseFacilityRepositionCommand(typed.facility,typed.worldPosition),std::move(transactionId));
        } else {
            if(activeBaseFacility_)return denied("Close the Base facility before founding");
            return gameSession_.requestProfileUiCommand(ProfileUiEstablishHomeCommand{typed.plotId,RegionalBaseSiteDefinitionId{baseWorld_.siteDefinitionId()},baseGroundAccess().playerCenter},std::move(transactionId));
        }
    },command);
}

ProfileUiSubmission GameFlow::requestDeploy(MapDefinitionId map,RaidIntelligenceLoadout intelligence,
    std::optional<std::string> selfRecovery,std::optional<RegionalOutpostDefinitionId> restoration,
    std::optional<RegionalBaseSiteDefinitionId> clearance,std::optional<RegionalBaseSiteDefinitionId> sweep,
    const RaidDeploymentProgressCallback &progress, std::optional<RaidFireSupportLoadout> fireSupport,
    std::vector<RaidSquadLoadout> squad, std::optional<RaidSquadRole> specialistRescue)
{
    if (!homeTownExpeditionReady(gameSession_.profile()))
        return {0,false,false,DomainErrorCode::IllegalDestination,"先建立家址、带粮回家，再清通东口涵桥"};
    if(state_!=GameFlowState::Base || !persistentAlphaMode_)
        return {0,false,false,DomainErrorCode::IllegalDestination,"Persistent Base deployment is not active"};
    auto seed=profileStateFingerprint(gameSession_.profile())^0x726169646c696e65ULL;if(!seed)seed=1;
    return gameSession_.requestDeployAlpha({seed,std::move(map),intelligence,std::move(selfRecovery),
        std::move(restoration),std::move(clearance),std::move(sweep),std::move(fireSupport),
        std::move(squad),specialistRescue},progress);
}

bool GameFlow::completeDeploy(std::uint64_t requestId)
{
    if(state_!=GameFlowState::Base || !gameSession_.profileUiCompletionReady(requestId,ProfileUiCompletionKind::Deploy) || !gameSession_.alphaRaidActive())return false;
    activeBaseFacility_.reset();baseWorld_.clearSpatialCombatState();gameSession_.bindBasePlayerWorld(nullptr);state_=GameFlowState::Raid;return true;
}

bool GameFlow::completeReturnToMainMenu(std::uint64_t requestId)
{
    if((state_!=GameFlowState::Base && state_!=GameFlowState::Raid) || !gameSession_.profileUiCompletionReady(requestId,ProfileUiCompletionKind::WorldBarrier))return false;
    activeBaseFacility_.reset();gameSession_.bindBasePlayerWorld(nullptr);state_=GameFlowState::MainMenu;return true;
}

bool GameFlow::completeReturnToBase(std::uint64_t requestId)
{
    if(state_!=GameFlowState::RaidResult || gameSession_.state()!=GameSessionState::BetweenRaids ||
        !gameSession_.profileUiCompletionReady(requestId,ProfileUiCompletionKind::Command))return false;
    const bool extracted=gameSession_.profile().lastRaidResult && gameSession_.profile().lastRaidResult->outcome==RaidResultOutcome::Extracted;
    syncBaseWorldSite();if(extracted)baseWorld_.resetAtRaidGate();else baseWorld_.resetAtMedicalPoint();
    activeBaseFacility_.reset();state_=GameFlowState::Base;return true;
}

bool GameFlow::completeProfileUiCommand(const ProfileUiCompletion &completion)
{
    if(!completion.succeeded || completion.kind!=ProfileUiCompletionKind::Command ||
        !gameSession_.profileUiCompletionReady(completion.requestId,completion.kind))return false;
    if(completion.commandResult && completion.commandResult->facts.synchronizeBaseSite && state_==GameFlowState::Base)syncBaseWorldSite();
    return true;
}

GameFlow::GameFlow(
    InventoryGridSize stashSize)
    : gameSession_{stashSize}
{
}

bool GameFlow::startGame() noexcept
{
    if (state_ != GameFlowState::MainMenu)
    {
        return false;
    }

    state_ = GameFlowState::Base;
    persistentAlphaMode_ = false;
    syncBaseWorldSite();
    return true;
}

void GameFlow::configurePersistence(std::filesystem::path directory)
{
    const auto normalized = directory.lexically_normal();
    lightingRangeProfile_ = normalized.filename() == "lighting-console-v6" &&
        normalized.parent_path().filename() == "test-profiles";
    gameSession_.configurePersistence(std::move(directory));
}

bool GameFlow::startNewGame(std::string profileId, bool survey, std::uint32_t layoutVersion)
{
    if (state_ != GameFlowState::MainMenu ||
        !gameSession_.startNewProfile(std::move(profileId), survey, layoutVersion))
    {
        return false;
    }
    resetTownInteraction();
    state_ = GameFlowState::Base;
    persistentAlphaMode_ = true;
    activeBaseFacility_.reset();
    baseWorld_.resetCombatForProfileLoad();
    syncBaseWorldSite();
    baseWorld_.resetAtMedicalPoint();
    if (!gameSession_.restoreBaseDefenseRuntime(baseWorld_)) return false;
    restoreTownSpace();
    if (!gameSession_.restoreBasePlayerRuntime(baseWorld_)) return false;
    return true;
}

bool GameFlow::continueGame()
{
    if (state_ != GameFlowState::MainMenu ||
        !gameSession_.continueProfile())
    {
        return false;
    }
    persistentAlphaMode_ = true;
    resetTownInteraction();
    // Legacy pending saves roll back to Base without producing a settlement.
    // Keep the recovery diagnostic, but do not manufacture an empty result UI.
    state_ = GameFlowState::Base;
    activeBaseFacility_.reset();
    baseWorld_.resetCombatForProfileLoad();
    syncBaseWorldSite();
    baseWorld_.resetAtMedicalPoint();
    if (!gameSession_.restoreBaseDefenseRuntime(baseWorld_)) return false;
    restoreTownSpace();
    if (!gameSession_.restoreBasePlayerRuntime(baseWorld_)) return false;
    return true;
}

bool GameFlow::deploy(
    MapDefinitionId mapDefinitionId,
    RaidIntelligenceLoadout intelligence,
    std::optional<std::string> selfRecoveryRecordId,
    std::optional<RegionalOutpostDefinitionId>
        outpostRestorationId,
    std::optional<RegionalBaseSiteDefinitionId>
        baseSiteClearanceId,
    std::optional<RegionalBaseSiteDefinitionId>
        basePerimeterSweepId,
    const RaidDeploymentProgressCallback &progress) noexcept
{
    if (state_ != GameFlowState::Base)
    {
        return false;
    }

    if (persistentAlphaMode_)
    {
        if (!homeTownExpeditionReady(gameSession_.profile())) return false;
        std::uint64_t seed = profileStateFingerprint(
            gameSession_.profile()) ^ 0x726169646c696e65ULL;
        if (seed == 0)
        {
            seed = 1;
        }
        if (!gameSession_.deployAlpha(
                seed,
                std::move(mapDefinitionId),
                intelligence,
                std::move(selfRecoveryRecordId),
                std::move(outpostRestorationId),
                std::move(baseSiteClearanceId),
                std::move(basePerimeterSweepId),
                progress))
        {
            return false;
        }
        activeBaseFacility_.reset();
        baseWorld_.clearSpatialCombatState();
        gameSession_.bindBasePlayerWorld(nullptr);
        state_ = GameFlowState::Raid;
        return true;
    }

    if (firstDeploymentPending_)
    {
        if (gameSession_.state() !=
                GameSessionState::InRaid ||
            gameSession_.raidNumber() != 1U)
        {
            return false;
        }

        firstDeploymentPending_ = false;
        activeBaseFacility_.reset();
        baseWorld_.clearSpatialCombatState();
        gameSession_.bindBasePlayerWorld(nullptr);
        state_ = GameFlowState::Raid;
        return true;
    }

    if (!gameSession_.startNextRaid())
    {
        return false;
    }

    baseWorld_.clearSpatialCombatState();
    gameSession_.bindBasePlayerWorld(nullptr);
    state_ = GameFlowState::Raid;
    activeBaseFacility_.reset();
    return true;
}

void GameFlow::updateBase(
    const BaseInput &input,
    float deltaTime)
{
    if (state_ != GameFlowState::Base ||
        (activeBaseFacility_.has_value() && !gameSession_.baseDefenseActive()))
    {
        return;
    }
    syncBaseWorldSite();
    std::optional<BaseFacilityKind> opened;
    if (baseWorld_.layout().layoutVersion==kFixedHomeTownLayout && !baseWorld_.baseDefenseActive()) {
        BaseInput effective = input;
        const Vec2 oldCenter{baseWorld_.playerPosition().x + baseWorld_.playerSize().x * .5F,
                             baseWorld_.playerPosition().y + baseWorld_.playerSize().y * .5F};
        updateTownAction(effective, deltaTime);
        opened = gameSession_.updateBaseWorld(baseWorld_, effective, deltaTime);
        updateTownTow(oldCenter);
        syncTownEnemies();
    } else {
        opened = gameSession_.updateBaseWorld(baseWorld_,input,deltaTime);
    }
    if (!activeBaseFacility_) activeBaseFacility_ = opened;
    if (activeBaseFacility_.has_value())
    {
        gameSession_.noteBaseFacility(*activeBaseFacility_);
    }
}

void GameFlow::closeBaseFacility() noexcept
{
    activeBaseFacility_.reset();
}

bool GameFlow::openBaseFacilityForManagement(BaseFacilityKind facility)
{
    if (state_ != GameFlowState::Base || baseWorld_.townRoom() || activeBaseFacility_.has_value())
        return false;
    const auto found = std::find_if(
        baseWorld_.facilities().begin(),
        baseWorld_.facilities().end(),
        [facility](const BaseFacility &candidate)
        { return candidate.kind == facility; });
    if (found == baseWorld_.facilities().end() || !found->active)
        return false;
    activeBaseFacility_ = facility;
    gameSession_.noteBaseFacility(facility);
    return true;
}

std::optional<BaseFacilityKind> GameFlow::activeBaseFacility() const noexcept
{
    return activeBaseFacility_;
}

BaseWorld &GameFlow::baseWorld() noexcept
{
    return baseWorld_;
}

const BaseWorld &GameFlow::baseWorld() const noexcept
{
    return baseWorld_;
}

BaseGroundAccess GameFlow::baseGroundAccess() const noexcept
{
    const Vec2 playerCenter{
        baseWorld_.playerPosition().x + baseWorld_.playerSize().x * 0.5F,
        baseWorld_.playerPosition().y + baseWorld_.playerSize().y * 0.5F};
    const Vec2 facing = baseWorld_.playerFacingDirection();
    const Vec2 world = baseWorld_.worldSize();
    const Vec2 drop{
        std::clamp(playerCenter.x + facing.x * 58.0F, 12.0F, world.x - 12.0F),
        std::clamp(playerCenter.y + facing.y * 58.0F, 12.0F, world.y - 12.0F)};
    BaseGroundAccess access{
        RegionalBaseSiteDefinitionId{baseWorld_.siteDefinitionId()},
        playerCenter,
        drop,
        baseWorld_.canAccessStash(),
        84.0F};
    if (const auto *room=baseWorld_.townRoom()) access.townRoomId=room->id;
    return access;
}

BaseGroundAccess GameFlow::baseGroundPlacementAccess(
    Vec2 worldPosition) const
{
    BaseGroundAccess access = baseGroundAccess();
    access.dropPosition = worldPosition;
    access.placementContext = BaseGroundPlacementContext{
        baseWorld_.baseParcel(),
        baseWorld_.basePlacementBlockers()};
    return access;
}

BaseGroundPlan GameFlow::queryBaseGroundDrop(
    AssetInstanceId assetId,
    std::uint32_t quantity,
    ItemOrientation orientation) const
{
    if (state_ != GameFlowState::Base)
    {
        return BaseGroundPlan{
            false, DomainErrorCode::IllegalDestination,
            "Base ground is not active", gameSession_.profile().revision, 0};
    }
    const BaseGroundAccess access = baseGroundAccess();
    return queryBaseGroundDropAt(
        assetId, quantity, orientation, access.dropPosition);
}

BaseGroundPlan GameFlow::queryBaseGroundDropAt(
    AssetInstanceId assetId,
    std::uint32_t quantity,
    ItemOrientation orientation,
    Vec2 worldPosition) const
{
    if (state_ != GameFlowState::Base)
    {
        return BaseGroundPlan{
            false, DomainErrorCode::IllegalDestination,
            "Base ground is not active", gameSession_.profile().revision, 0};
    }
    return queryBaseGround(
        gameSession_.profile(),
        publishedContentRegistry(),
        DropBaseGroundAssetCommand{
            assetId, quantity, orientation,
            baseGroundPlacementAccess(worldPosition)});
}

BaseGroundReceipt GameFlow::dropBaseGroundAsset(
    AssetInstanceId assetId,
    std::uint32_t quantity,
    ItemOrientation orientation,
    std::string transactionId)
{
    if (state_ != GameFlowState::Base)
    {
        return BaseGroundReceipt{
            false, false, DomainErrorCode::IllegalDestination,
            "Base ground is not active", gameSession_.profile().revision, 0};
    }
    const BaseGroundAccess access = baseGroundAccess();
    return dropBaseGroundAssetAt(
        assetId,
        quantity,
        orientation,
        access.dropPosition,
        std::move(transactionId));
}

BaseGroundReceipt GameFlow::dropBaseGroundAssetAt(
    AssetInstanceId assetId,
    std::uint32_t quantity,
    ItemOrientation orientation,
    Vec2 worldPosition,
    std::string transactionId)
{
    if (state_ != GameFlowState::Base)
    {
        return BaseGroundReceipt{
            false, false, DomainErrorCode::IllegalDestination,
            "Base ground is not active", gameSession_.profile().revision, 0};
    }
    return gameSession_.executeBaseGroundAsset(
        DropBaseGroundAssetCommand{
            assetId,
            quantity,
            orientation,
            baseGroundPlacementAccess(worldPosition)},
        std::move(transactionId));
}

BaseGroundPlan GameFlow::queryBaseGroundRepositionAt(
    AssetInstanceId assetId,
    ItemOrientation orientation,
    Vec2 worldPosition) const
{
    if (state_ != GameFlowState::Base)
    {
        return BaseGroundPlan{
            false, DomainErrorCode::IllegalDestination,
            "Base ground is not active", gameSession_.profile().revision, 0};
    }
    BaseGroundAccess access = baseGroundPlacementAccess(worldPosition);
    access.managementAccess = access.stashAccessible;
    return queryBaseGround(
        gameSession_.profile(),
        publishedContentRegistry(),
        RepositionBaseGroundAssetCommand{
            assetId, orientation, std::move(access)});
}

BaseGroundReceipt GameFlow::repositionBaseGroundAssetAt(
    AssetInstanceId assetId,
    ItemOrientation orientation,
    Vec2 worldPosition,
    std::string transactionId)
{
    if (state_ != GameFlowState::Base)
    {
        return BaseGroundReceipt{
            false, false, DomainErrorCode::IllegalDestination,
            "Base ground is not active", gameSession_.profile().revision, 0};
    }
    BaseGroundAccess access = baseGroundPlacementAccess(worldPosition);
    access.managementAccess = access.stashAccessible;
    return gameSession_.executeBaseGroundAsset(
        RepositionBaseGroundAssetCommand{
            assetId, orientation, std::move(access)},
        std::move(transactionId));
}

BaseGroundPlan GameFlow::queryBaseGroundContainerAccess(
    AssetInstanceId containerAssetId) const
{
    if (state_ != GameFlowState::Base)
    {
        return BaseGroundPlan{
            false, DomainErrorCode::IllegalDestination,
            "Base ground is not active", gameSession_.profile().revision,
            containerAssetId};
    }
    return ::queryBaseGroundContainerAccess(
        gameSession_.profile(),
        publishedContentRegistry(),
        containerAssetId,
        baseGroundAccess());
}

InventoryPlan GameFlow::queryBaseGroundContainerInventory(
    AssetInstanceId containerAssetId,
    const InventoryCommand &command) const
{
    if (state_ != GameFlowState::Base)
    {
        return InventoryPlan{
            false, DomainErrorCode::IllegalDestination,
            "Base ground is not active", gameSession_.profile().revision};
    }
    return ::queryBaseGroundContainerInventory(
        gameSession_.profileForInventoryPresentation(),
        publishedContentRegistry(),
        containerAssetId,
        baseGroundAccess(),
        command);
}

InventoryReceipt GameFlow::executeBaseGroundContainerInventory(
    AssetInstanceId containerAssetId,
    const InventoryCommand &command,
    std::string transactionId)
{
    if (state_ != GameFlowState::Base)
    {
        return InventoryReceipt{
            false, false, DomainErrorCode::IllegalDestination,
            "Base ground is not active", gameSession_.profile().revision};
    }
    return gameSession_.executeBaseGroundContainerInventory(
        containerAssetId,
        baseGroundAccess(),
        command,
        std::move(transactionId));
}

InventoryUiSubmission GameFlow::requestBaseGroundContainerInventory(
    AssetInstanceId id, const InventoryCommand &command, std::string transactionId)
{
    if (state_ != GameFlowState::Base)
        return {0, false, false, {false, false, DomainErrorCode::IllegalDestination,
            "Base ground is not active", gameSession_.profile().revision}};
    return gameSession_.requestBaseGroundContainerInventory(id, baseGroundAccess(),
        command, std::move(transactionId));
}

std::optional<BaseGroundAssetProjection>
GameFlow::nearestBaseGroundAsset() const noexcept
{
    if (state_ != GameFlowState::Base)
        return std::nullopt;
    const BaseGroundAccess access = baseGroundAccess();
    return ::nearestBaseGroundAsset(
        gameSession_.profile(),
        access.baseSiteDefinitionId,
        access.playerCenter,
        access.interactionRange, access.townRoomId);
}

BaseGroundReceipt GameFlow::pickupBaseGroundAsset(
    AssetInstanceId assetId,
    std::string transactionId)
{
    if (state_ != GameFlowState::Base)
    {
        return BaseGroundReceipt{
            false, false, DomainErrorCode::IllegalDestination,
            "Base ground is not active", gameSession_.profile().revision, 0};
    }
    return gameSession_.executeBaseGroundAsset(
        PickupBaseGroundAssetCommand{assetId, baseGroundAccess()},
        std::move(transactionId));
}

BaseGroundReceipt GameFlow::pickupBaseGroundAssetForManagement(
    AssetInstanceId assetId,
    std::string transactionId)
{
    if (state_ != GameFlowState::Base || !baseWorld_.canAccessStash())
    {
        return BaseGroundReceipt{
            false, false, DomainErrorCode::IllegalDestination,
            "Base facility management requires warehouse access",
            gameSession_.profile().revision, 0};
    }
    BaseGroundAccess access = baseGroundAccess();
    access.managementAccess = true;
    return gameSession_.executeBaseGroundAsset(
        PickupBaseGroundAssetCommand{assetId, std::move(access)},
        std::move(transactionId));
}

BaseGroundReceipt GameFlow::pickupNearestBaseGroundAsset(
    std::string transactionId)
{
    const auto nearest = nearestBaseGroundAsset();
    if (!nearest.has_value())
    {
        return BaseGroundReceipt{
            false, false, DomainErrorCode::MissingAsset,
            "no Base ground asset is in range",
            gameSession_.profile().revision, 0};
    }
    return pickupBaseGroundAsset(
        nearest->assetId, std::move(transactionId));
}

std::vector<BaseGroundAssetProjection> GameFlow::baseGroundAssets() const
{
    if (state_ != GameFlowState::Base)
        return {};
    return projectBaseGroundAssets(
        gameSession_.profile(),
        RegionalBaseSiteDefinitionId{baseWorld_.siteDefinitionId()}, baseGroundAccess().townRoomId);
}

RepositionBaseFacilityCommand GameFlow::baseFacilityRepositionCommand(
    BaseFacilityKind facility,
    Vec2 worldPosition) const
{
    const auto definitionId = facilityDefinitionId(facility);
    const auto found = std::find_if(
        baseWorld_.facilities().begin(), baseWorld_.facilities().end(),
        [facility](const BaseFacility &candidate)
        { return candidate.kind == facility; });
    return RepositionBaseFacilityCommand{
        definitionId.value_or(BaseFacilityDefinitionId{}),
        worldPosition,
        found == baseWorld_.facilities().end()
            ? Vec2{}
            : found->bounds.size,
        BaseFacilityLayoutAccess{
            RegionalBaseSiteDefinitionId{baseWorld_.siteDefinitionId()},
            baseWorld_.baseParcel(),
            baseWorld_.basePlacementBlockersExcluding(facility)}};
}

BaseFacilityLayoutPlan GameFlow::queryBaseFacilityRepositionAt(
    BaseFacilityKind facility,
    Vec2 worldPosition) const
{
    if (state_ != GameFlowState::Base)
    {
        return BaseFacilityLayoutPlan{
            false, DomainErrorCode::IllegalDestination,
            "Base world is not active", gameSession_.profile().revision};
    }
    return queryBaseFacilityLayout(
        gameSession_.profile(),
        publishedContentRegistry(),
        baseFacilityRepositionCommand(facility, worldPosition));
}

BaseFacilityLayoutReceipt GameFlow::repositionBaseFacilityAt(
    BaseFacilityKind facility,
    Vec2 worldPosition,
    std::string transactionId)
{
    if (state_ != GameFlowState::Base)
    {
        return BaseFacilityLayoutReceipt{
            false, false, DomainErrorCode::IllegalDestination,
            "Base world is not active", gameSession_.profile().revision};
    }
    BaseFacilityLayoutReceipt receipt =
        gameSession_.executeBaseFacilityLayout(
            baseFacilityRepositionCommand(facility, worldPosition),
            std::move(transactionId));
    if (receipt.succeeded)
        syncBaseWorldSite();
    return receipt;
}

InstallBaseFacilityAtCommand GameFlow::baseFacilityInstallCommand(
    BaseFacilityKind facility,
    Vec2 worldPosition) const
{
    const RepositionBaseFacilityCommand move =
        baseFacilityRepositionCommand(facility, worldPosition);
    return InstallBaseFacilityAtCommand{
        move.facilityDefinitionId,
        move.worldCenter,
        move.footprint,
        move.access};
}

BaseFacilityLayoutPlan GameFlow::queryInstallBaseFacilityAt(
    BaseFacilityKind facility,
    Vec2 worldPosition) const
{
    if (state_ != GameFlowState::Base)
    {
        return BaseFacilityLayoutPlan{
            false, DomainErrorCode::IllegalDestination,
            "Base world is not active", gameSession_.profile().revision};
    }
    return ::queryInstallBaseFacilityAt(
        gameSession_.profile(),
        publishedContentRegistry(),
        baseFacilityInstallCommand(facility, worldPosition));
}

BaseFacilityLayoutReceipt GameFlow::installBaseFacilityAt(
    BaseFacilityKind facility,
    Vec2 worldPosition,
    std::string transactionId)
{
    if (state_ != GameFlowState::Base)
    {
        return BaseFacilityLayoutReceipt{
            false, false, DomainErrorCode::IllegalDestination,
            "Base world is not active", gameSession_.profile().revision};
    }
    BaseFacilityLayoutReceipt receipt =
        gameSession_.executeInstallBaseFacilityAt(
            baseFacilityInstallCommand(facility, worldPosition),
            std::move(transactionId));
    if (receipt.succeeded)
        syncBaseWorldSite();
    return receipt;
}

void GameFlow::update(
    const GameplayInput &input,
    float deltaTime)
{
    if (state_ != GameFlowState::Raid)
    {
        return;
    }

    gameSession_.update(input, deltaTime);
    if (suspendedRangeSession_ && gameSession_.state() == GameSessionState::BetweenRaids)
    {
        static_cast<void>(leaveDeveloperRange());
        return;
    }

    if (gameSession_.state() ==
        GameSessionState::BetweenRaids)
    {
        gameSession_.bindBasePlayerWorld(nullptr);
        state_ = GameFlowState::RaidResult;
    }
}

bool GameFlow::returnToBase() noexcept
{
    if (state_ != GameFlowState::RaidResult ||
        gameSession_.state() !=
            GameSessionState::BetweenRaids)
    {
        return false;
    }

    // Settlement was already saved before GameSession entered BetweenRaids.
    // This button only acknowledges that result; failed hint saves are retryable.
    if (persistentAlphaMode_ && !gameSession_.finishFirstRaidHints())
    {
        return false;
    }

    const bool extracted = persistentAlphaMode_
        ? gameSession_.profile().lastRaidResult.has_value() &&
          gameSession_.profile().lastRaidResult->outcome ==
              RaidResultOutcome::Extracted
        : gameSession_.settlement().state() == RaidSettlementState::Extracted;
    syncBaseWorldSite();
    if (extracted)
    {
        baseWorld_.resetAtRaidGate();
    }
    else
    {
        baseWorld_.resetAtMedicalPoint();
    }
    activeBaseFacility_.reset();
    state_ = GameFlowState::Base;
    return true;
}

void GameFlow::syncBaseWorldSite()
{
    gameSession_.bindBasePlayerWorld(&baseWorld_);
    // Existing queues may complete during combat, but the active event owns
    // its frozen collision geometry until settlement releases the layout.
    if (baseWorld_.baseDefenseActive())
    {
        const auto &active = gameSession_.profile().activeBaseDefense;
        if (active && baseWorld_.baseDefenseState()->eventId == active->eventId) return;
        baseWorld_.clearBaseDefense();
    }
    if (!persistentAlphaMode_)
        return;
    const auto &profile = gameSession_.profile();
    const RegionalBaseSiteDefinitionId siteDefinitionId = profile.homeFounding.established
        ? profile.regionalOperations.technologyCore.baseSiteDefinitionId : kFoundingRegion;
    const auto selectedPlot = profile.homeFounding.plots.find(siteDefinitionId);
    const std::string plotId = !profile.homeFounding.established ? "survey"
        : selectedPlot == profile.homeFounding.plots.end() ? "" : selectedPlot->second;
    const auto layoutVersion = plotId.empty() ? 1U : profile.homeFounding.layoutVersion;
    const ContentRect baseParcel =
        baseWorld_.siteDefinitionId() == siteDefinitionId.value() &&
            baseWorld_.plotId() == plotId && baseWorld_.layout().layoutVersion == layoutVersion
        ? baseWorld_.baseParcel()
        : plotId.empty() ? generateHomeRegionLayout(siteDefinitionId.value()).baseParcel
        : generateFoundingHomeRegionLayout(siteDefinitionId.value(), plotId, layoutVersion).baseParcel;
    std::vector<BaseFacilitySpatialOverride> overrides;
    for (const BaseFacilitySpatialProjection &projection :
         projectBaseFacilityLayout(
             gameSession_.profile(), siteDefinitionId,
             baseParcel))
    {
        const auto kind = facilityKind(projection.facilityDefinitionId);
        if (kind.has_value())
            overrides.push_back(BaseFacilitySpatialOverride{
                *kind,
                projection.worldCenter,
                baseFacilityInstalled(
                    gameSession_.profile(),
                    projection.facilityDefinitionId)});
    }
    baseWorld_.configureSite(siteDefinitionId.value(), std::move(overrides), plotId, layoutVersion);
}

bool GameFlow::establishHome(std::string_view plotId)
{
    if (state_ != GameFlowState::Base || baseWorld_.townRoom() || activeBaseFacility_) return false;
    const Vec2 center{baseWorld_.playerPosition().x + baseWorld_.playerSize().x * 0.5F,
        baseWorld_.playerPosition().y + baseWorld_.playerSize().y * 0.5F};
    if (!gameSession_.establishHome(plotId,
        RegionalBaseSiteDefinitionId{baseWorld_.siteDefinitionId()}, center)) return false;
    syncBaseWorldSite();
    return true;
}

bool GameFlow::returnToMainMenu() noexcept
{
    if (suspendedRangeSession_) {
        static_cast<void>(leaveDeveloperRange());
        if (state_ == GameFlowState::MainMenu) return true;
    }
    if (state_ != GameFlowState::Base && state_ != GameFlowState::Raid)
    {
        return false;
    }
    if (state_ == GameFlowState::Base)
    {
        try { if (!storeTownScene() || !gameSession_.checkpointWorldClock()) return false; }
        catch (...) { return false; }
    }
    // An active persistent Raid deliberately remains uncommitted in memory.
    // Continue reloads the pre-Raid save and follows the existing idempotent
    // rollback path; no implicit success/failure settlement occurs here.
    activeBaseFacility_.reset();
    gameSession_.bindBasePlayerWorld(nullptr);
    state_ = GameFlowState::MainMenu;
    return true;
}

GameFlowState GameFlow::state() const noexcept
{
    return state_;
}

bool GameFlow::isRaidScreen() const noexcept
{
    return state_ == GameFlowState::Raid;
}

GameSession &GameFlow::gameSession() noexcept
{
    return gameSession_;
}

const GameSession &
GameFlow::gameSession() const noexcept
{
    return gameSession_;
}

const char *gameFlowStateName(
    GameFlowState state) noexcept
{
    switch (state)
    {
    case GameFlowState::MainMenu:
        return "MainMenu";
    case GameFlowState::Base:
        return "Base";
    case GameFlowState::Raid:
        return "Raid";
    case GameFlowState::RaidResult:
        return "RaidResult";
    }

    return "Unknown";
}
