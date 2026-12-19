#pragma once

#include <filesystem>
#include <optional>
#include <string>

#include "base_world.h"
#include "game_session.h"
#include "game_flow_ui_command.h"

inline constexpr Vec2 kHomeTownMarketStall{4540.F,2780.F};
inline constexpr Vec2 kHomeTownWarehouseAnnex{1110.F,630.F};
inline constexpr Vec2 kHomeTownCulvertWork{12170.F,3520.F};

enum class GameFlowState
{
    MainMenu,
    Base,
    Raid,
    RaidResult,
};

// SDL 无关的顶层游戏流程。它只仲裁屏幕级状态与 Raid 生命周期，
// GameSession 继续唯一拥有 Stash、GameplayWorld、结算和稳定 ID 高水位。
class GameFlow
{
public:
    GameFlow();

    explicit GameFlow(
        InventoryGridSize stashSize);

    [[nodiscard]]
    bool startGame() noexcept;
    [[nodiscard]] bool enterDeveloperRange();
    [[nodiscard]] bool enterLightingRange(DeveloperLightingPreset preset);
    [[nodiscard]] bool leaveDeveloperRange() noexcept;

    // Story authority is read on entry, never inferred from equipment or map progress.
    using MerchantUnlockQuery = bool (*)(const ProfileState &);
    void configurePersistence(std::filesystem::path directory, MerchantUnlockQuery merchantUnlocked = nullptr);
    [[nodiscard]] bool merchantAvailable() const;
    [[nodiscard]] bool townRadioReady() const;
    [[nodiscard]] int townRadioStep() const noexcept { return radioStep_; }
    static constexpr int kRadioLines=4;
    void advanceTownRadio();
    void cancelTownRadio() noexcept { radioStep_=-1; }

    [[nodiscard]] bool startNewGame(std::string profileId, bool survey = false,
                                    std::uint32_t layoutVersion = kLegacyHomeSurveyLayout);
    [[nodiscard]] bool establishHome(std::string_view plotId);
    [[nodiscard]] bool continueGame();
    [[nodiscard]] ProfileUiSubmission requestBaseWorldUiCommand(const BaseWorldUiCommand &, std::string transactionId);
    [[nodiscard]] ProfileUiSubmission requestDeploy(
        MapDefinitionId mapDefinitionId, RaidIntelligenceLoadout intelligence = {},
        std::optional<std::string> selfRecoveryRecordId = std::nullopt,
        std::optional<RegionalOutpostDefinitionId> outpostRestorationId = std::nullopt,
        std::optional<RegionalBaseSiteDefinitionId> baseSiteClearanceId = std::nullopt,
        std::optional<RegionalBaseSiteDefinitionId> basePerimeterSweepId = std::nullopt,
        const RaidDeploymentProgressCallback &progress = {},
        std::optional<RaidFireSupportLoadout> fireSupport = std::nullopt,
        std::vector<RaidSquadLoadout> squad = {},
        std::optional<RaidSquadRole> specialistRescue = std::nullopt);
    [[nodiscard]] bool completeDeploy(std::uint64_t requestId);
    [[nodiscard]] ProfileUiSubmission requestWorldDurabilityBarrier();
    [[nodiscard]] bool completeReturnToMainMenu(std::uint64_t requestId);
    [[nodiscard]] bool completeReturnToBase(std::uint64_t requestId);
    [[nodiscard]] bool completeEnterDeveloperRange(std::uint64_t requestId);
    [[nodiscard]] bool completeProfileUiCommand(const ProfileUiCompletion &);

    [[nodiscard]]
    bool deploy(
        MapDefinitionId mapDefinitionId = MapDefinitionId{"map.v0.test"},
        RaidIntelligenceLoadout intelligence = {},
        std::optional<std::string> selfRecoveryRecordId = std::nullopt,
        std::optional<RegionalOutpostDefinitionId>
            outpostRestorationId = std::nullopt,
        std::optional<RegionalBaseSiteDefinitionId>
            baseSiteClearanceId = std::nullopt,
        std::optional<RegionalBaseSiteDefinitionId>
            basePerimeterSweepId = std::nullopt,
        const RaidDeploymentProgressCallback &progress = {}) noexcept;

    void updateBase(
        const BaseInput &input,
        float deltaTime);

    [[nodiscard]] std::string townInteractionPrompt() const;
    [[nodiscard]] bool townSupplyContext() const;
    // Only currently reachable targets. Multi-item containers expose one target per fixture.
    [[nodiscard]] int townSupplyTarget() const;
    [[nodiscard]] std::vector<int> townSupplyTargets() const;
    bool cycleTownSupply(int direction);
    [[nodiscard]] float townSupplyFailure() const { return supplyFailure_; }
    [[nodiscard]] float townSupplyElapsed() const { return supplySeconds_; }
    void updateTownSupply(BaseInput &input, float seconds);
    void cancelTownSupply() noexcept;
    [[nodiscard]] float townSupplyProgress() const;
    [[nodiscard]] std::string takeTownNotice();
    [[nodiscard]] std::optional<Rect> townTowBounds() const noexcept;

    void closeBaseFacility() noexcept;

    [[nodiscard]] bool openBaseFacilityForManagement(
        BaseFacilityKind facility);

    [[nodiscard]] std::optional<BaseFacilityKind>
    activeBaseFacility() const noexcept;

    [[nodiscard]] BaseWorld &baseWorld() noexcept;
    [[nodiscard]] const BaseWorld &baseWorld() const noexcept;

    [[nodiscard]] BaseGroundPlan queryBaseGroundDrop(
        AssetInstanceId assetId,
        std::uint32_t quantity,
        ItemOrientation orientation) const;
    [[nodiscard]] BaseGroundReceipt dropBaseGroundAsset(
        AssetInstanceId assetId,
        std::uint32_t quantity,
        ItemOrientation orientation,
        std::string transactionId);
    [[nodiscard]] BaseGroundPlan queryBaseGroundDropAt(
        AssetInstanceId assetId,
        std::uint32_t quantity,
        ItemOrientation orientation,
        Vec2 worldPosition) const;
    [[nodiscard]] BaseGroundReceipt dropBaseGroundAssetAt(
        AssetInstanceId assetId,
        std::uint32_t quantity,
        ItemOrientation orientation,
        Vec2 worldPosition,
        std::string transactionId);
    [[nodiscard]] BaseGroundPlan queryBaseGroundRepositionAt(
        AssetInstanceId assetId,
        ItemOrientation orientation,
        Vec2 worldPosition) const;
    [[nodiscard]] BaseGroundReceipt repositionBaseGroundAssetAt(
        AssetInstanceId assetId,
        ItemOrientation orientation,
        Vec2 worldPosition,
        std::string transactionId);
    [[nodiscard]] BaseGroundPlan queryBaseGroundContainerAccess(
        AssetInstanceId containerAssetId) const;
    [[nodiscard]] InventoryPlan queryBaseGroundContainerInventory(
        AssetInstanceId containerAssetId,
        const InventoryCommand &command) const;
    [[nodiscard]] InventoryReceipt executeBaseGroundContainerInventory(
        AssetInstanceId containerAssetId,
        const InventoryCommand &command,
        std::string transactionId);
    [[nodiscard]] InventoryUiSubmission requestBaseGroundContainerInventory(
        AssetInstanceId, const InventoryCommand &, std::string);
    [[nodiscard]] std::optional<BaseGroundAssetProjection>
    nearestBaseGroundAsset() const noexcept;
    [[nodiscard]] BaseGroundReceipt pickupBaseGroundAsset(
        AssetInstanceId assetId,
        std::string transactionId);
    [[nodiscard]] BaseGroundReceipt pickupBaseGroundAssetForManagement(
        AssetInstanceId assetId,
        std::string transactionId);
    [[nodiscard]] BaseGroundReceipt pickupNearestBaseGroundAsset(
        std::string transactionId);
    [[nodiscard]] std::vector<BaseGroundAssetProjection>
    baseGroundAssets() const;

    [[nodiscard]] BaseFacilityLayoutPlan queryBaseFacilityRepositionAt(
        BaseFacilityKind facility,
        Vec2 worldPosition) const;
    [[nodiscard]] BaseFacilityLayoutReceipt repositionBaseFacilityAt(
        BaseFacilityKind facility,
        Vec2 worldPosition,
        std::string transactionId);
    [[nodiscard]] BaseFacilityLayoutPlan queryInstallBaseFacilityAt(
        BaseFacilityKind facility,
        Vec2 worldPosition) const;
    [[nodiscard]] BaseFacilityLayoutReceipt installBaseFacilityAt(
        BaseFacilityKind facility,
        Vec2 worldPosition,
        std::string transactionId);

    void update(
        const GameplayInput &input,
        float deltaTime);

    [[nodiscard]]
    bool returnToBase() noexcept;

    [[nodiscard]]
    bool returnToMainMenu() noexcept;

    [[nodiscard]]
    GameFlowState state() const noexcept;

    [[nodiscard]]
    bool isRaidScreen() const noexcept;

    [[nodiscard]]
    GameSession &gameSession() noexcept;

    [[nodiscard]]
    const GameSession &gameSession() const noexcept;

private:
    void syncBaseWorldSite();
    void resetTownInteraction();
    [[nodiscard]] bool enterPersistentBase();
    [[nodiscard]] bool restoreTownSpace();
    void updateTownAction(BaseInput &input, float seconds);

    void syncTownSupplyHits();
    [[nodiscard]] std::string townSupplyPrompt() const;
    int supplyTarget_{-1};
    int supplyPreferred_{-1};
    float supplyFailure_{};
    float supplySeconds_{};
    std::vector<ShotId> supplyResolvedShots_;
    bool supplySwingResolved_{};
    void updateTownTow(Vec2 oldPlayerCenter);
    void syncTownEnemies();
    bool storeTownScene(GameSession::TownSave mode = GameSession::TownSave::Confirm);
    void switchTownDoor();
    int radioStep_{-1};
    std::string townNotice_;
    std::string townHoldTarget_;
    float townHoldSeconds_{};
    float townClearRemainder_{};
    bool townTowing_{};
    Vec2 townTowCenter_{};
    float townTowTravel_{};
    [[nodiscard]] BaseGroundAccess baseGroundAccess() const noexcept;
    [[nodiscard]] BaseGroundAccess baseGroundPlacementAccess(
        Vec2 worldPosition) const;
    [[nodiscard]] RepositionBaseFacilityCommand
    baseFacilityRepositionCommand(
        BaseFacilityKind facility,
        Vec2 worldPosition) const;
    [[nodiscard]] InstallBaseFacilityAtCommand
    baseFacilityInstallCommand(
        BaseFacilityKind facility,
        Vec2 worldPosition) const;

    GameSession gameSession_;
    std::unique_ptr<GameSession> suspendedRangeSession_;
    bool lightingRangeProfile_{};
    MerchantUnlockQuery merchantUnlocked_{};
    BaseWorld baseWorld_;
    GameFlowState state_{GameFlowState::MainMenu};
    bool firstDeploymentPending_{true};
    bool persistentAlphaMode_{};
    std::optional<BaseFacilityKind> activeBaseFacility_;
};

[[nodiscard]]
const char *gameFlowStateName(
    GameFlowState state) noexcept;
