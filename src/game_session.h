#pragma once

#include "authored_weapon_pose.h"

enum class DeveloperLightingPreset;

#include "weapon_component_domain.h"
#include "tactical_device_domain.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "economy_domain.h"
#include "base_construction_domain.h"
#include "base_ground_domain.h"
#include "base_facility_layout_domain.h"
#include "base_migration_domain.h"
#include "base_site_feature_domain.h"
#include "base_siege_domain.h"
#include "base_fortification_domain.h"
#include "base_workforce_domain.h"
#include "base_manufacturing_domain.h"
#include "base_resident_medical_domain.h"
#include "base_population_domain.h"
#include "base_resource_domain.h"
#include "base_medical_service_domain.h"
#include "base_service_domain.h"
#include "gameplay_world.h"
#include "inventory_domain.h"
#include "recovery_task_domain.h"
#include "regional_operations_domain.h"
#include "raid_action.h"
#include "raid_lifecycle.h"
#include "raid_intelligence_domain.h"
#include "raid_settlement.h"
#include "save_repository.h"
#include "raid_search.h"
#include "base_defense_checkpoint_writer.h"
#include "stash.h"
#include "maintenance_domain.h"
#include "weapon_clear_gesture.h"
#include "profile_inventory_persistence.h"
#include "profile_ui_persistence.h"
#include "player_transition.h"

enum class BaseFacilityKind;
class BaseWorld;
struct IncomingDamageCommand;
struct LostRaidAgingPreview;
struct LostRaidRecordProjection;
struct OrdinarySurvivorAdmissionPlan;
struct InstallFortificationCommand;
struct FortificationPlacementPlan;

enum class TacticalDeviceKind { WeaponLight, NightVision };

struct RaidFreightUnlockProjection
{
    AssetInstanceId containerAssetId{};
    bool hasKey{};
    float progress{};
};

struct RaidFreightBreachProjection
{
    bool hasTool{};
    float progress{};
};

enum class MedicOrderStatus { Ready, Busy, NoSupplies, NoReachablePatient, NoSuitableSupply, Unavailable, NoPatient };

enum class GameSessionState
{
    InRaid,
    SettlementBlocked,
    BetweenRaids,
};

enum class DeveloperWeaponParameter
{
    RecoilControl,
    Stability,
    HandlingSpeed,
    Ergonomics,
    Accuracy,
    ShotInterval,
    BaseDamage,
    EffectiveRange,
    MaximumRange,
    LogicalBallisticSpeed,
    MaximumReticleSpeed,
    ReticleControlAcceleration,
    SpreadPerShot,
    RecoilLateralRatio,
    RecoilBendDuration,
    MovingSpreadFraction,
    SprintingSpreadFraction,
    ReticleMotionSpreadRate,
    NearDistanceSpreadScale,
    DistanceBloomAtEffectiveRange,
    AdsAccuracyMultiplier,
    AdsStabilityMultiplier,
    WeakTracerLength,
    WeakTracerOpacity,
    WeakTracerLifetime,
    Count,
};

// Client-facing semantic facts. These do not name audio files and are not
// persisted; the SDL client decides how to present them.
enum class GameSessionPresentationEvent
{
    WeaponDryFire,
    WeaponChambered,
    ReloadStarted,
    ReloadCompleted,
    MagazineLoaded,
    MagazineUnloaded,
    MedicalStarted,
    MedicalCompleted,
    MedicalInterrupted,
    WeaponEquipped,
    MalfunctionCleared,
    LootPickedUp,
    RescueSecured,
    BaseDormitoryUpgradeCompleted,
    BaseKitchenWaterUpgradeCompleted,
    BaseWorkshopUpgradeCompleted,
    BaseMedicalUpgradeCompleted,
    BaseManufacturingCompleted,
    BaseResidentTreatmentCompleted,
    PlayerHurtLight,
    PlayerHurtHeavy,
    WeaponMagazineRemoved,
    WeaponMagazineInserted,
    BaseArmorRepairResearchCompleted,
};

struct DeveloperWeaponTuningSnapshot
{
    AssetInstanceId weaponAssetId{};
    ItemDefinitionId weaponDefinitionId;
    WeaponUseDefinition weaponUse;
    WeaponHandlingParameters handling;
    bool overridden{};
};

struct PlayerGameplayContext
{
    bool available{};
    WeaponActionScope activity;
    std::optional<AssetInstanceId> activeWeapon;
    Vec2 playerCenter{}, playerSize{}, facingDirection{}, worldSize{};
    RaidSpaceDefinitionId spaceId;
    bool controlled{}, dead{}, stashAccessible{}, coreBuildAvailable{};
};

struct RaidSelfRecoveryProjection
{
    std::string recordId;
    MapDefinitionId mapDefinitionId;
    Vec2 cachePosition{};
    std::size_t rootCount{};
    bool opened{};
    bool interactionInRange{};
    float interactionProgress{};
};

struct RaidOperationProjection
{
    bool basePerimeterSweepActive{};
    bool objectiveSecured{};
};

struct RaidHighRiskCrisisProjection
{
    std::string definitionId;
    std::string displayName;
    std::string warning;
    std::uint16_t districtInstanceId{};
    std::string resourcePointInstanceId;
    ContentRect focusArea;
    float initialWaveDelaySeconds{};
    float waveIntervalSeconds{};
    std::uint32_t waveSize{};
    std::uint32_t activeEnemyCap{};
    std::size_t pressureSpawnCount{};
    std::array<Vec2, 8> pressureSpawnCenters{};
    float nextWaveSeconds{};
    bool detailsKnown{};
    bool active{};
};

// 当前会话组合根。ProfileState 是新版 Base 的跨进程权威状态；旧 Stash、
// GameplayWorld 与 RaidSettlement 仅作为隔离的 V0 Raid 适配器保留。
// 本类型不负责 SDL 输入或渲染。
class GameSession
{
public:
    GameSession();
    // Only a fresh, repository-free session may become the disposable range.
    [[nodiscard]] bool startDeveloperRange(std::optional<DeveloperLightingPreset> lighting = std::nullopt);
    [[nodiscard]] std::optional<DeveloperLightingPreset> developerLightingPreset() const noexcept { return developerLightingPreset_; }
    [[nodiscard]] bool developerLightingDoorOpen() const noexcept;
    [[nodiscard]] bool toggleDeveloperLightingDoor();
    [[nodiscard]] bool triggerDeveloperExplosionSmoke();
    void advanceDeveloperIgnition(float seconds);
    [[nodiscard]] bool developerRangeActive() const noexcept { return developerRange_; }
    [[nodiscard]] bool developerRangeAtConsole() const noexcept;
    [[nodiscard]] bool grantDeveloperRangeLoadout(const ItemDefinitionId &weapon,
        const ItemDefinitionId &ammunition, const std::optional<ItemDefinitionId> &armor);
    [[nodiscard]] bool equipMuzzleCalibrationWeapon(const ItemDefinitionId&);
    [[nodiscard]] bool grantDeveloperRangeItem(const ItemDefinitionId &item);
    [[nodiscard]] bool resetDeveloperRangeEnemies(const EnemyCombatDefinitionId &enemy,
        std::size_t pad, std::size_t count);


    explicit GameSession(
        InventoryGridSize stashSize);

    // Integration tests can isolate a long non-combat settlement slice with
    // an explicit first-raid deployment. Shipped sessions use the default.
    explicit GameSession(
        std::vector<EnemySpawn> firstRaidEnemies);

    void update(
        const GameplayInput &input,
        float deltaTime);

    [[nodiscard]] std::optional<BaseFacilityKind> updateBaseWorld(
        BaseWorld &baseWorld,
        const GameplayInput &input,
        float deltaTime);
    void bindBasePlayerWorld(BaseWorld *world) noexcept;
    [[nodiscard]] PlayerGameplayContext playerGameplayContext() const noexcept;
    [[nodiscard]] AuthoredWeaponPoseInput authoredWeaponPoseInput(const GameplayInput &acceptedInput) const noexcept;
    [[nodiscard]] const RaidActionState &playerActionState() const noexcept { return raidActionState_; }
    [[nodiscard]] std::optional<BaseCorpseRecord> nearbyBaseCorpse() const;
    [[nodiscard]] InventoryPlan queryBaseCorpseInspection(std::string_view corpseId) const;
    void cancelPlayerControlIntent() noexcept;
    void cancelWeaponOptics() noexcept;
    // The client opens containers before update(); this non-mutating query
    // uses the same scope and F-release policy as the session update.
    [[nodiscard]] bool blocksInteractionForOptics(const GameplayInput &, float deltaTime) const noexcept;
    [[nodiscard]] bool preparePlayerActivityBoundary(bool requireFinishedThrowables = true);
    [[nodiscard]] bool restoreBasePlayerRuntime(BaseWorld &);

    // 只有完整结算后才能开始下一局。候选世界完整构造成功后才交换，
    // 因此失败不会破坏旧终局、Stash、结算或 Raid 编号。
    [[nodiscard]]
    bool startNextRaid() noexcept;

    [[nodiscard]]
    GameplayWorld &world() noexcept;

    [[nodiscard]]
    const GameplayWorld &world() const noexcept;

    [[nodiscard]]
    Stash &stash() noexcept;

    [[nodiscard]]
    const Stash &stash() const noexcept;

    [[nodiscard]]
    const RaidSettlement &settlement() const noexcept;

    [[nodiscard]] std::uint64_t currentRaidCarriedWeightGrams() const noexcept;

    [[nodiscard]] std::uint64_t
    conditionalExtractionWeightLimitGrams() const noexcept;

    [[nodiscard]] bool conditionalExtractionEligible() const;
    [[nodiscard]] bool raidFuelExtractionEnabled() const noexcept;
    [[nodiscard]] RaidFieldTradeAccess fieldIntelligenceTradeStatus() const noexcept;
    [[nodiscard]] std::optional<RaidFieldTradeView> fieldIntelligenceTradeView() const;
    [[nodiscard]] RaidFieldBarterPlan queryFieldBarter(std::size_t offerIndex) const;
    [[nodiscard]] RaidFieldCacheReadPlan queryFieldCacheClue(AssetInstanceId documentId) const;
    [[nodiscard]] bool readFieldCacheClue(AssetInstanceId documentId, ProfileRevision expectedRevision);
    [[nodiscard]] bool searchFieldCache();
    [[nodiscard]] bool exchangeFieldBarter(std::size_t offerIndex, AssetInstanceId input, ProfileRevision expectedRevision);
    [[nodiscard]] bool sellFieldIntelligenceDocument(AssetInstanceId);
    [[nodiscard]] bool buyFieldIntelligenceOffer(std::size_t);
    [[nodiscard]] bool canCallSignalExtraction(bool inventoryOpen = false) const noexcept;

    [[nodiscard]]
    GameSessionState state() const noexcept;

    [[nodiscard]]
    bool canStartNextRaid() const noexcept;

    [[nodiscard]]
    std::size_t raidNumber() const noexcept;

    [[nodiscard]]
    ItemInstanceId nextItemInstanceId() const noexcept;

    void configurePersistence(std::filesystem::path directory);

    [[nodiscard]] bool hasSavedProfile() const;
    [[nodiscard]] bool startNewProfile(std::string profileId, bool survey = false,
                                       std::uint32_t layoutVersion = kLegacyHomeSurveyLayout);
    [[nodiscard]] HomeTownActionResult searchHomeTownRoom(std::string_view roomId);
    [[nodiscard]] HomeTownActionResult operateTownSupply(
        int index, std::string_view action, Vec2 center, int damage = 0,
        AssetInstanceId source = {}, std::optional<StoredAssetLocation> destination = std::nullopt,
        std::optional<GridPosition> cell = std::nullopt);
    [[nodiscard]] HomeTownActionResult deliverHomeTownFood();
    [[nodiscard]] HomeTownActionResult restoreTownWarehouse(Vec2 crateCenter);
    enum class TownSave { Confirm, Checkpoint };
    [[nodiscard]] HomeTownActionResult saveHomeTownProgress(
        const HomeTownProgress &, TownSave mode = TownSave::Confirm);
    [[nodiscard]] bool establishHome(std::string_view plotId,
        const RegionalBaseSiteDefinitionId &region, Vec2 playerCenter);
    [[nodiscard]] bool dismissHomeHints();
    [[nodiscard]] bool finishFirstRaidHints();
    [[nodiscard]] bool continueProfile();

    void advanceBaseWorldClock(float deltaTime, bool allowAutomaticAdmission = true);
    [[nodiscard]] bool startBaseRealtimeDefense(BaseWorld &world);
    [[nodiscard]] bool restoreBaseDefenseRuntime(BaseWorld &world);
    [[nodiscard]] bool abandonBaseRealtimeDefense();
    [[nodiscard]] bool retryBaseDefenseSave();
    [[nodiscard]] bool triggerDeveloperBaseSiegeWarning();
    [[nodiscard]] bool baseDefenseActive() const noexcept;
    [[nodiscard]] bool baseDefenseSaveBlocked() const noexcept;
    [[nodiscard]] bool baseDefenseNeedsCheckpointReload() const noexcept { return baseDefenseSimulationRejected_; }
    [[nodiscard]] BaseDefenseCheckpointStatus baseDefenseCheckpointStatus() const;
    [[nodiscard]] bool baseDailySaveBlocked() const noexcept;
    [[nodiscard]] bool retryBaseDailySave();
    [[nodiscard]] BaseDefenseCheckpointStatus baseDailyCheckpointStatus() const;
    [[nodiscard]] bool checkpointWorldClock();
    [[nodiscard]] WorldClockProjection worldClockProjection() const noexcept;
    [[nodiscard]] BaseThreatProjection baseThreatProjection() const noexcept;
    [[nodiscard]] BaseAutoDefensePlan baseAutoDefensePlan() const noexcept;
    [[nodiscard]] BaseAutoDefenseReceipt executeBaseAutoDefense(
        std::string transactionId);
    [[nodiscard]] std::optional<RaidTravelPreview> raidTravelPreview(
        const MapDefinitionId &mapDefinitionId) const noexcept;
    [[nodiscard]] std::vector<LostRaidRecordProjection>
    lostRaidRecordProjections() const;
    [[nodiscard]] LostRaidAgingPreview lostRaidAgingPreview() const noexcept;
    [[nodiscard]] RecoveryTaskQuote recoveryTaskQuote(
        const std::string &recordId) const;
    [[nodiscard]] std::optional<RecoveryTaskProjection>
    recoveryTaskProjection() const;
    [[nodiscard]] RecoveryTaskReceipt startRecoveryTask(
        const std::string &recordId,
        std::string transactionId);
    [[nodiscard]] RecoveryTaskReceipt cancelRecoveryTask(
        std::string transactionId);
    [[nodiscard]] RecoveryTaskReceipt collectRecoveryTask(
        std::string transactionId);

    [[nodiscard]] bool deployAlpha(
        std::uint64_t seed,
        MapDefinitionId mapDefinitionId = MapDefinitionId{"map.v0.test"},
        RaidIntelligenceLoadout intelligence = {},
        std::optional<std::string> selfRecoveryRecordId = std::nullopt,
        std::optional<RegionalOutpostDefinitionId>
            outpostRestorationId = std::nullopt,
        std::optional<RegionalBaseSiteDefinitionId>
            baseSiteClearanceId = std::nullopt,
        std::optional<RegionalBaseSiteDefinitionId>
            basePerimeterSweepId = std::nullopt,
        const RaidDeploymentProgressCallback &progress = {});
    [[nodiscard]] bool outpostRestorationObjectiveSecured() const noexcept;
    [[nodiscard]] bool baseSiteClearanceObjectiveSecured() const noexcept;
    [[nodiscard]] bool basePerimeterSweepObjectiveSecured() const noexcept;
    [[nodiscard]] RaidOperationProjection
    raidOperationProjection() const noexcept;
    [[nodiscard]] std::optional<RaidHighRiskCrisisProjection>
    raidHighRiskCrisisProjection() const noexcept;
    [[nodiscard]] bool triggerDeveloperHighRisk() noexcept;
    [[nodiscard]] std::optional<RaidSelfRecoveryProjection>
    raidSelfRecoveryProjection() const noexcept;
    [[nodiscard]] RaidIntelligencePurchaseReceipt
    purchaseRaidIntelligence(
        const RaidIntelligencePurchaseCommand &command,
        std::string transactionId);
    [[nodiscard]] RaidInteriorIntelligencePurchaseReceipt
    purchaseRaidInteriorIntelligence(
        const RaidInteriorIntelligencePurchaseCommand &command,
        std::string transactionId);
    [[nodiscard]] bool activeQuitAlphaRaid();
    [[nodiscard]] bool startAlphaReload(
        AssetInstanceId weaponAssetId,
        AssetInstanceId magazineAssetId);
    [[nodiscard]] bool startAlphaChamber(AssetInstanceId weaponAssetId);
    [[nodiscard]] bool upgradeAlphaReloadEmergency(AssetInstanceId expectedWeaponId);
    [[nodiscard]] std::optional<WeaponFireMode> weaponFireMode(
        AssetInstanceId weaponAssetId) const noexcept;
    [[nodiscard]] std::vector<AssetInstanceId> droppedRaidMagazineIds() const;
    [[nodiscard]] InventoryReceipt dropRaidBackpack(AssetInstanceId, const CommandContext &);
    [[nodiscard]] std::span<const AssetInstanceId> droppedRaidBackpackIds() const noexcept
    { return droppedRaidBackpackIds_; }
    [[nodiscard]] std::optional<Vec2> observableRaidBackpackPosition(AssetInstanceId) const;
    [[nodiscard]] bool startAlphaLoadMagazine(
        AssetInstanceId ammunitionAssetId,
        AssetInstanceId magazineAssetId,
        std::uint32_t quantity);
    [[nodiscard]] bool startAlphaUnloadMagazine(
        AssetInstanceId magazineAssetId);
    [[nodiscard]] bool startAlphaHeal(AssetInstanceId medkitAssetId);
    [[nodiscard]] bool startAlphaMedical(AssetInstanceId medicalAssetId);
    [[nodiscard]] std::vector<AssetInstanceId> fireSupportTreatmentKits() const;
    [[nodiscard]] MedicalUsePlan queryFireSupportTreatment(AssetInstanceId medicalAssetId) const;
    [[nodiscard]] bool startFireSupportTreatment(AssetInstanceId medicalAssetId);
    [[nodiscard]] bool startAlphaWeaponMaintenance(
        AssetInstanceId kitAssetId,
        AssetInstanceId weaponAssetId);
    [[nodiscard]] bool startAlphaArmorMaintenance(
        AssetInstanceId kitAssetId,
        AssetInstanceId armorAssetId);
    [[nodiscard]] bool startAlphaWeaponSwitch(EquipmentSlotKind targetSlot);
    [[nodiscard]] bool observeAlphaWeaponClearMotion(Vec2 delta);
    [[nodiscard]] WeaponLightProjection activeWeaponLight() const;
    [[nodiscard]] NightVisionProjection activeNightVision() const;
    [[nodiscard]] bool tacticalDeviceWheelOpen() const noexcept { return tacticalDeviceWheelOpen_; }
    [[nodiscard]] TacticalDeviceKind selectedTacticalDevice() const noexcept { return selectedTacticalDevice_; }
    [[nodiscard]] InventoryReceipt selectTacticalDevice(TacticalDeviceKind);
    [[nodiscard]] InventoryReceipt changeDeviceBattery(DeviceBatteryCommand, std::string transactionId);
    [[nodiscard]] InventoryReceipt toggleWeaponLight();
    void cancelWeaponLightInput() noexcept;
    void cancelRaidCredentialInteraction() noexcept;
    void cancelRaidFuelExtraction() noexcept;
    [[nodiscard]] bool alphaRaidActive() const noexcept;
    [[nodiscard]] bool recoveredAbandonedRaid() const noexcept;

    [[nodiscard]] bool
    raidLootAccessible(const RaidLootSnapshot &loot) const;
    [[nodiscard]] const RaidLootSnapshot *fieldClueCacheLoot() const noexcept;
    [[nodiscard]] bool fieldClueCacheInRange() const;

    [[nodiscard]] const ProfileState &profile() const noexcept;
    [[nodiscard]] EquipmentSlotKind activeAlphaWeaponSlot() const noexcept;
    [[nodiscard]] std::optional<AssetInstanceId>
    activeAlphaWeapon() const noexcept;

    [[nodiscard]] WeaponUseDefinition equippedWeaponUse(AssetInstanceId weapon) const;
    [[nodiscard]] std::optional<DeveloperWeaponTuningSnapshot>
    developerWeaponTuning() const;
    [[nodiscard]] bool adjustDeveloperWeaponTuning(
        DeveloperWeaponParameter parameter,
        int direction,
        bool coarseStep);
    [[nodiscard]] bool resetDeveloperWeaponTuning();
    [[nodiscard]] WarehouseCatalogGrantReceipt
    grantDeveloperWarehouseCatalog();
    [[nodiscard]] bool developerWarehouseCatalogGranted() const noexcept;

    void beginRaidSearch(AssetInstanceId id);
    void endRaidSearch();
    void advanceRaidSearch(float seconds);
    [[nodiscard]] bool raidSearchKnown(AssetInstanceId item) const;
    [[nodiscard]] bool raidSearchOpened(AssetInstanceId id) const { return raidSearch_.roots_.contains(id); }
    [[nodiscard]] bool raidSearchComplete(AssetInstanceId container) const;
    [[nodiscard]] bool raidSearchEmptiedByTransfer(AssetInstanceId container) const;
    [[nodiscard]] AssetInstanceId raidSearchCurrent() const;
    [[nodiscard]] float raidSearchElapsed() const;
    [[nodiscard]] bool isRaidPickBox(AssetInstanceId id) const noexcept;
    [[nodiscard]] bool raidLockpickCarried() const;
    [[nodiscard]] std::vector<AssetInstanceId> raidSearchTargets() const;
    void focusRaidSearch(AssetInstanceId id);
    [[nodiscard]] AssetInstanceId raidSearchFocus() const { return freightUnlock_.focus; }
    [[nodiscard]] float raidPickFailureSeconds() const { return freightUnlock_.failureSeconds; }
    [[nodiscard]] std::optional<AssetInstanceId> nearbyRaidSceneContainer() const;
    [[nodiscard]] bool raidSceneContainerAvailable(AssetInstanceId id) const;
    [[nodiscard]] bool canOpenRaidSceneContainer(AssetInstanceId id) const;
    [[nodiscard]] bool isRaidFreightCrate(AssetInstanceId id) const noexcept;
    [[nodiscard]] std::optional<RaidFreightUnlockProjection> raidFreightUnlock() const;
    [[nodiscard]] std::optional<RaidFreightBreachProjection> raidFreightBreach() const;
    [[nodiscard]] std::optional<RaidFreightBreachProjection> raidRoadBlockadeBreach() const;
    void cancelRaidFreightBreach() noexcept;
    [[nodiscard]] std::optional<AssetInstanceId> takeOpenedRaidFreightCrate() noexcept;
    void cancelRaidFreightUnlock() noexcept;
    [[nodiscard]] InventoryPlan queryRaidSceneContainerInventory(AssetInstanceId id, const InventoryCommand &command) const;
    [[nodiscard]] InventoryReceipt executeRaidSceneContainerInventory(AssetInstanceId id, const InventoryCommand &command, std::string transactionId);

    [[nodiscard]] InventoryReceipt executeProfileInventory(
        const InventoryCommand &command,
        std::string transactionId);
    [[nodiscard]] InventoryUiSubmission requestProfileInventory(const InventoryCommand &, std::string);
    [[nodiscard]] InventoryUiSubmission requestBaseGroundContainerInventory(
        AssetInstanceId, const BaseGroundAccess &, const InventoryCommand &, std::string);
    [[nodiscard]] const ProfileState &profileForInventoryPresentation() const noexcept;
    [[nodiscard]] std::vector<InventoryUiCompletion> takeInventoryUiCompletions();
    void updateInventoryPersistence(float);
    [[nodiscard]] bool inventoryPersistencePending() const noexcept;
    void requestInventoryPersistenceBarrier();
    [[nodiscard]] bool inventoryPersistenceBarrierReady() const noexcept;
    [[nodiscard]] ProfileUiSubmission requestProfileUiCommand(const ProfileUiCommand &, std::string);
    [[nodiscard]] std::vector<ProfileUiCompletion> takeProfileUiCompletions();
    [[nodiscard]] bool profileUiCommitPending() const noexcept;
    [[nodiscard]] ProfileUiSubmission requestWorldDurabilityBarrier();
    [[nodiscard]] bool profileUiCompletionReady(std::uint64_t, ProfileUiCompletionKind) const noexcept;
    [[nodiscard]] ProfileUiSubmission retryProfileUiCommit();
    [[nodiscard]] ProfileUiSubmission requestDeployAlpha(const AlphaDeployRequest &,
        const RaidDeploymentProgressCallback &progress = {});
    [[nodiscard]] ProfileUiSubmission requestActiveQuitAlphaRaid();
    [[nodiscard]] ProfileUiSubmission requestStartBaseRealtimeDefense(BaseWorld &);

    [[nodiscard]] FortificationReceipt executeBaseFortification(const FortificationCommand &);
    [[nodiscard]] FortificationReceipt repairBaseFortification(const BaseWorld &, FortificationInstanceId);
    [[nodiscard]] FortificationPlacementPlan queryBaseFortificationPlacement(
        const BaseWorld &, const InstallFortificationCommand &) const;
    [[nodiscard]] FortificationReceipt installBaseFortification(
        const BaseWorld &, const InstallFortificationCommand &, ProfileRevision expectedRevision);
    [[nodiscard]] BaseGroundReceipt executeBaseGroundAsset(
        const BaseGroundCommand &command,
        std::string transactionId);

    [[nodiscard]] BaseFacilityLayoutReceipt executeBaseFacilityLayout(
        const RepositionBaseFacilityCommand &command,
        std::string transactionId);

    [[nodiscard]] BaseFacilityLayoutReceipt executeInstallBaseFacilityAt(
        const InstallBaseFacilityAtCommand &command,
        std::string transactionId);

    [[nodiscard]] InventoryReceipt executeBaseGroundContainerInventory(
        AssetInstanceId containerAssetId,
        const BaseGroundAccess &access,
        const InventoryCommand &command,
        std::string transactionId);

    [[nodiscard]] EconomyReceipt executeProfileEconomy(
        const EconomyCommand &command,
        std::string transactionId);

    struct BasePlaceablePurchaseReceipt
    {
        bool succeeded{};
        DomainErrorCode error{DomainErrorCode::None};
        std::string message;
        ProfileRevision revision{};
        AssetInstanceId assetId{};
        std::int64_t currencyDelta{};
    };

    [[nodiscard]] BasePlaceablePurchaseReceipt purchaseBasePlaceable(
        ItemDefinitionId definitionId,
        std::string transactionId);

    [[nodiscard]] BaseResourceReceipt executeBaseResourceContribution(
        AssetInstanceId assetId,
        std::string transactionId);

    [[nodiscard]] BaseSupplyAssignmentReceipt executeBaseSupplyAssignment(
        ItemDefinitionId definitionId,
        std::optional<BaseSupplyCategory> category,
        std::string transactionId);

    [[nodiscard]] ConstructionMaterialReceipt
    executeConstructionMaterialContribution(
        AssetInstanceId assetId,
        std::string transactionId);

    [[nodiscard]] BaseConstructionReceipt executeStartBaseConstruction(
        BaseConstructionProjectDefinitionId definitionId,
        std::string transactionId);

    [[nodiscard]] BaseConstructionReceipt executeCancelBaseConstruction(
        BaseConstructionProjectDefinitionId definitionId,
        std::string transactionId);

    [[nodiscard]] BaseMigrationReceipt executeBaseMigration(
        RegionalBaseSiteDefinitionId targetSiteDefinitionId,
        std::string transactionId);

    [[nodiscard]] BaseSiteFeatureRepairReceipt executeBaseSiteFeatureRepair(
        RegionalBaseSiteDefinitionId siteDefinitionId,
        std::string transactionId);

    [[nodiscard]] InstallBaseFacilityReceipt executeInstallBaseFacility(
        BaseFacilityDefinitionId definitionId,
        std::string transactionId);

    [[nodiscard]] RegionalOutpostReceipt executeEstablishRegionalOutpost(
        RegionalOutpostDefinitionId definitionId,
        std::string transactionId);

    [[nodiscard]] RegionalOutpostStaffingReceipt
    executeRegionalOutpostStaffing(
        RegionalOutpostDefinitionId definitionId,
        bool assign,
        std::string transactionId);

    [[nodiscard]] BaseWorkforceReceipt executeAssignBestBaseWorker(
        BaseFacilityStaffingKind facility,
        std::string transactionId);
    [[nodiscard]] BaseWorkforceReceipt executeClearBaseWorker(
        BaseFacilityStaffingKind facility,
        std::string transactionId);
    [[nodiscard]] BaseWorkforceReceipt executeAutoFillBaseWorkers(
        std::string transactionId);

    [[nodiscard]] BasePriorityReceipt executeBaseWishFocus(
        std::optional<BaseWishInstanceId> focus, std::string transactionId);
    [[nodiscard]] BasePriorityReceipt executeBasePrioritySubmission(
        BasePriorityDefinitionId priorityDefinitionId,
        std::vector<AssetInstanceId> assetIds,
        std::string transactionId);

    [[nodiscard]] BaseRestReceipt executeBaseRest(
        std::uint32_t hours,
        std::string transactionId);

    [[nodiscard]] BaseManufacturingReceipt executeStartBaseManufacturing(
        BaseManufacturingRecipeDefinitionId definitionId,
        std::string transactionId);
    [[nodiscard]] BaseManufacturingReceipt executeExpediteBaseManufacturing(
        BaseServiceJobId jobId, AssetInstanceId materialId, ProfileRevision expectedRevision, std::string transactionId);
    [[nodiscard]] BaseManufacturingReceipt executeCancelBaseManufacturing(
        std::string transactionId);
    [[nodiscard]] BaseManufacturingReceipt executeCollectBaseManufacturing(
        std::string transactionId);

    [[nodiscard]] WeaponAmmoReceipt executeProfileWeaponAmmo(
        const WeaponAmmoCommand &command,
        std::string transactionId);

    [[nodiscard]] HealReceipt executeBaseHeal(
        AssetInstanceId medkitAssetId,
        std::string transactionId);
    [[nodiscard]] MedicalUseReceipt executeBaseMedical(
        AssetInstanceId medicalAssetId,
        std::string transactionId);
    [[nodiscard]] BaseMedicalServiceReceipt executeBasePaidMedicalService(
        std::string transactionId);
    [[nodiscard]] ResidentTreatmentReceipt executeStartResidentTreatment(
        std::string transactionId);
    [[nodiscard]] WeaponMaintenanceReceipt executeBaseWeaponMaintenance(
        AssetInstanceId kitAssetId,
        AssetInstanceId weaponAssetId,
        std::string transactionId);
    [[nodiscard]] ArmorMaintenanceReceipt executeBaseArmorMaintenance(
        AssetInstanceId kitAssetId,
        AssetInstanceId armorAssetId,
        std::string transactionId);
    [[nodiscard]] InventoryReceipt executeBaseWeaponComponentChange(const WeaponComponentCommand &, std::string transactionId);

    [[nodiscard]] GunsmithMaintenanceReceipt executeBaseGunsmithMaintenance(
        AssetInstanceId weaponAssetId,
        std::string transactionId);
    [[nodiscard]] GunsmithCollectionReceipt collectBaseGunsmithMaintenance(
        std::string transactionId);

    [[nodiscard]] const RaidActionState &raidActionState() const noexcept;
    [[nodiscard]] const std::optional<CombatDamageResolution> &
    lastIncomingDamage() const noexcept;

    [[nodiscard]] std::vector<GameSessionPresentationEvent>
    takePresentationEvents();

    [[nodiscard]] SaveLoadStatus lastSaveLoadStatus() const noexcept;
    [[nodiscard]] const std::string &persistenceMessage() const noexcept;
    [[nodiscard]] std::optional<OrdinarySurvivorAdmissionPlan>
    ordinarySurvivorRescuePlan() const;
    [[nodiscard]] std::optional<OrdinarySurvivorAdmissionPlan>
    nightRendezvousAdmissionPlan() const;

    [[nodiscard]] bool orderMedicTreatment();
    [[nodiscard]] MedicOrderStatus medicOrderStatus() const;
    [[nodiscard]] std::vector<AssetInstanceId> squadCargo(RaidSquadRole) const;
    [[nodiscard]] InventoryReceipt takeSquadCargo(RaidSquadRole, AssetInstanceId, std::string transactionId);
    [[nodiscard]] bool canTakeFireSupportMagazine() const;
    [[nodiscard]] InventoryReceipt takeFireSupportMagazine(std::string transactionId);

    [[nodiscard]] bool canSelectNoiseDecoy() const;
    [[nodiscard]] bool beginNoiseDecoySelection();
    [[nodiscard]] InventoryReceipt throwNoiseDecoy(AssetInstanceId, Vec2 aim, const CommandContext &);
    [[nodiscard]] bool canSelectThrowable() const;
    [[nodiscard]] bool ordinaryRaidThrowablesAllowed() const noexcept;
    [[nodiscard]] bool beginThrowableSelection();
    [[nodiscard]] InventoryReceipt throwThrowable(AssetInstanceId, Vec2 aim, const CommandContext &);
    void noteBaseFacility(BaseFacilityKind facility);

private:
    friend class GameFlow;
    [[nodiscard]] HomeTownActionResult finishTownRadio();
    std::optional<MeleeUseDefinition> currentMeleeDefinition() const;
    bool currentMeleeUsable() const;
    bool prepareMeleeInput(GameplayInput &,float seconds,const WorldMeleeRuntime &);
    void cancelWeaponControlIntent() noexcept;
    bool commitPlayerMelee(GameplayWorld &,bool allow=true);
    bool commitPlayerMelee(BaseWorld &,bool allow=true,ProfileState *privateCandidate=nullptr);
    bool meleeSuppressedUntilRelease_{};
    bool decoyFireSuppressedUntilRelease_{};
    void prepareNoiseDecoyInput(GameplayInput &, const GameplayInput &);
    friend struct RaidIndoorVisibilityUiTestAccess;
    friend struct RaidLightConeVisibilityUiTestAccess;
    friend struct TacticalDeviceUiTestAccess;
    friend struct MeleeUiTestAccess;
    friend struct MeleeTestAccess;
    friend struct NoiseDecoyTestAccess;
    friend struct GrenadeTestAccess;
    friend struct RunnerInfectedTestAccess;
    friend struct WeaponHandlingTestAccess;
    friend struct RaidCarryWeightTestAccess;
    friend struct InventoryCheckpointTestAccess;
    friend struct ProfileUiPersistenceTestAccess;
    friend struct RunnerInfectedUiTestAccess;
    bool commitPendingRaidExplosion();
    bool commitPendingFireDamage();
    std::optional<int> applyRaidAreaPlayerDamage(const std::optional<CombatDamageCommand> &damage, const char *transactionKind);
    bool processGrenadeExplosion(std::optional<IncomingDamageCommand> *dailyDamage=nullptr);
    friend struct NoiseDecoyUiTestAccess;
    friend struct BaseDailyCheckpointTestAccess;
    bool replaceRangeLoadout(const ItemDefinitionId&,const ItemDefinitionId&,const std::optional<ItemDefinitionId>&, bool calibration);
    bool developerRange_{};
    std::optional<DeveloperLightingPreset> developerLightingPreset_;
    float developerIgnitionDelay_{};
    unsigned developerIgnitionThrowsLeft_{};
    ProfileState profile_;
    std::shared_ptr<ProfileInventoryPersistenceState> inventoryPersistence_;
    std::shared_ptr<ProfileUiPersistenceState> profileUiPersistence_;
    std::uint64_t profileUiEpoch_{1};
    // Receipts from an earlier Profile must never alias a later operation.
    std::uint64_t profileUiNextRequestId_{1};
    void pollProfileUiPersistence();
    [[nodiscard]] bool profileUiSaveOwnsWriter() const noexcept;
    [[nodiscard]] ProfileUiSubmission enqueuePreparedProfileUi(ProfileState,
        std::optional<ProfileState>, ProfileUiCompletionKind,
        std::optional<ProfileUiCommandResult>, std::shared_ptr<PreparedPlayerTransition>);
    void completePreparedPlayerTransition(const std::shared_ptr<PreparedPlayerTransition> &);
    void completeProfileUiCommand(const ProfileUiCommandResult &);
    [[nodiscard]] bool prepareBaseBoundaryInCandidate(ProfileState &, bool, bool allowOwnedUiOperation = false);
    [[nodiscard]] bool prepareDailyOutingEndCandidate(ProfileState &,BaseWorld &,bool rescued);
    [[nodiscard]] bool prepareBaseDefenseStartCandidate(BaseWorld &, ProfileState &);
    [[nodiscard]] std::shared_ptr<PreparedPlayerTransition> prepareAlphaDeployment(
        const AlphaDeployRequest &, ProfileState &, ProfileState &,
        const RaidDeploymentProgressCallback &);
    [[nodiscard]] ProfileUiSubmission requestRaidSettlement(RaidResultOutcome);
    [[nodiscard]] ProfileUiSubmission requestOrdinarySurvivorRescue();
    [[nodiscard]] ProfileUiSubmission requestNightRendezvous();
    [[nodiscard]] bool tryLearnHospitalFloorplan(
        AssetInstanceId, bool inventoryOpen, const RaidObservationKey &);
    [[nodiscard]] bool prepareRaidSettlementCandidate(RaidResultOutcome, ProfileState &);
    [[nodiscard]] bool prepareSurvivorRescueCandidate(
        ProfileState &raidCandidate, ProfileState &recoveryCandidate, bool nightRendezvous);
    [[nodiscard]] ProfileState inventoryCheckpointCandidate(const ProfileState &current);
    void noteInventoryCheckpointRequested(std::uint64_t generation, bool defense);
    [[nodiscard]] bool drainProfileWritersForReplacement();
    std::optional<SaveRepository> saveRepository_;
    std::optional<ProfileState> activeRaidRecoveryProfile_;
    SaveLoadStatus lastSaveLoadStatus_{SaveLoadStatus::NotFound};
    std::string persistenceMessage_;
    Stash stash_;
    std::unique_ptr<GameplayWorld> world_;
    RaidSettlement settlement_;
    GameSessionState state_{GameSessionState::InRaid};
    std::size_t raidNumber_{1};
    bool alphaRaidActive_{};
    bool recoveredAbandonedRaid_{};
    RaidActionState raidActionState_;
    std::optional<CombatDamageResolution> lastIncomingDamage_;
    std::vector<GameSessionPresentationEvent> presentationEvents_;
    std::vector<GameSessionPresentationEvent>
        deferredRaidBasePresentationEvents_;
    std::uint64_t raidCommandSequence_{};
    std::uint64_t medicalRandomSequence_{};
    std::uint64_t woundRandomSequence_{};
    std::uint64_t fractureRandomSequence_{};
    std::uint64_t weaponFaultSequence_{};
    float raidElapsedSeconds_{};
    float selfRecoveryInteractionSeconds_{};
    RaidSearch raidSearch_;
    [[nodiscard]] bool raidSearchPermits(AssetInstanceId id, const InventoryCommand &command) const;
    void refreshRaidSearch(AssetInstanceId id, bool transferred);
    void raidSearchTransferred(AssetInstanceId id) { refreshRaidSearch(id, true); }
    struct RaidFreightUnlockRuntime
    {
        std::optional<AssetInstanceId> target;
        std::optional<AssetInstanceId> opened;
        AssetInstanceId focus{};
        float failureSeconds{};
        float elapsedSeconds{};
        bool consumesInteraction{};
    } freightUnlock_;
    enum class RaidBreachTarget { FreightDoor, RoadBlockade };
    struct RaidFreightBreachRuntime
    {
        std::optional<AssetInstanceId> tool;
        float elapsedSeconds{};
        int startingHealth{};
        RaidBreachTarget target{RaidBreachTarget::FreightDoor};
        bool consumesInteraction{};
    } freightBreach_;
    bool outpostRestorationObjectiveSecured_{};
    bool baseSiteClearanceObjectiveSecured_{};
    bool basePerimeterSweepObjectiveSecured_{};
    double pendingWorldSeconds_{};
    float worldClockCheckpointElapsedSeconds_{};
    float baseSiegeWarningSecondAccumulator_{};
    bool worldClockDirty_{};
    WeaponClearGesture weaponClearGesture_;
    WeaponTriggerGate weaponTriggerGate_;
    // Updated only by actual drop/pickup receipts, never a per-frame Registry scan.
    std::vector<AssetInstanceId> droppedRaidMagazineIds_;
    std::vector<AssetInstanceId> droppedRaidBackpackIds_;
    [[nodiscard]] bool beginAlphaReload(AssetInstanceId, AssetInstanceId, RaidReloadSource);
    [[nodiscard]] bool cancelActiveRaidAction();
    [[nodiscard]] bool advanceRaidWeaponAction(float deltaTime, bool interrupted);
    [[nodiscard]] float preparePlayerActionInput(GameplayInput &, float deltaTime, bool meleeSuppressed);
    void advancePlayerAction(const GameplayInput &, float deltaTime, float weaponActionDelta);
    [[nodiscard]] MedicalUsePlan queryActiveFireSupportTreatment(AssetInstanceId medicalAssetId) const;
    void preparePlayerCombatInput(GameplayInput &, const GameplayInput &, float,
        const std::optional<WeaponHandlingParameters> &);
    void gateOpticInteraction(GameplayInput &input, GameplayInput &simulationInput, float deltaTime) noexcept;
    [[nodiscard]] bool willOpenHighOptic(const GameplayInput &, float deltaTime) const noexcept;
    [[nodiscard]] bool updatePlayerLightGesture(const GameplayInput &, float);
    void advancePlayerLights(bool toggle, const GameplayInput &, float);
    void finishBasePlayerFrame(const GameplayInput &, float, float,
                               std::optional<ProfileRevision> townFrameRevision = std::nullopt);
    void recordBaseEnemyDeaths(ProfileState &);
    [[nodiscard]] bool playerThrowFlightActive() const noexcept;
    void recordRaidReloadReceipt(const RaidReloadReceipt &);
    [[nodiscard]] RaidDroppedMagazineLocation raidMagazineDrop() const;
    [[nodiscard]] RaidReloadWorldAccess raidReloadAccess(
        const RaidObservationKey &key) const;
    void prepareWeaponTrigger(GameplayInput &, const GameplayInput &,
        std::optional<AssetInstanceId> weapon, bool controlsAvailable);
    struct CarriedWeightCache
    {
        ProfileRevision revision{};
        std::uint64_t profileEpoch{};
        std::size_t assetCount{};
        std::uint64_t grams{};
    };
    mutable std::optional<CarriedWeightCache> carriedWeightCache_;
    [[nodiscard]] const std::vector<WeaponLightBinding> &activeWeaponPowerDevices() const;
    mutable AssetInstanceId powerWeaponId_{};
    mutable std::vector<WeaponLightBinding> powerDevices_;
    mutable ProfileRevision weaponLightBindingRevision_{};
    mutable NightVisionBinding nightVisionBinding_;
    mutable std::optional<ProfileRevision> nightVisionBindingRevision_;
    TacticalDeviceKind selectedTacticalDevice_{TacticalDeviceKind::WeaponLight};
    bool lightKeyPending_{}, lightLongPressConsumed_{}, tacticalDeviceWheelOpen_{};
    float lightKeyHeldSeconds_{};
    [[nodiscard]] bool nightVisionAvailable() const noexcept;
    [[nodiscard]] NightVisionBinding equippedNightVision() const;
    [[nodiscard]] InventoryReceipt toggleNightVision();
    void synchronizeWeaponLight(float seconds = 0);
    void synchronizeNightVision(float seconds = 0);
    float medicalTickAccumulatorSeconds_{};
    bool fireSuppressedUntilRelease_{};
    bool sprintSuppressedUntilRelease_{};
    bool opticInteractionNeedsRelease_{};
    bool sprintFireIntentPending_{};
    float sprintFireReadyRemaining_{};
    bool authoredPoseAimRequested_{};
    EquipmentSlotKind activeWeaponSlot_{EquipmentSlotKind::PrimaryWeapon};
    std::optional<AssetInstanceId> configuredWeaponAssetId_;
    std::optional<AssetInstanceId> configuredBaseWeaponAssetId_;
    float baseCombatElapsedSeconds_{};
    // BaseWorld is owned by the surrounding GameFlow. No worker accesses it.
    BaseWorld *baseDefenseWorld_{};
    BaseWorld *basePlayerWorld_{};
    std::unique_ptr<BaseDefenseCheckpointWriter> baseDefenseWriter_;
    float baseDefenseCheckpointElapsed_{};
    bool baseDefenseSaveBlocked_{};
    bool baseDefenseLagPause_{};
    bool baseDefenseSimulationRejected_{};
    std::optional<BaseDefenseEndReason> pendingBaseDefenseEnd_;
    std::optional<ProfileState> pendingBaseDefenseSettlement_;
    std::uint64_t pendingBaseDefenseSettlementGeneration_{};
    // Reuses the bounded immutable-Profile writer, never a second concurrent
    // writer for the same repository. Daily owns only its cadence/failure policy.
    std::unique_ptr<BaseDefenseCheckpointWriter> baseDailyWriter_;
    float baseDailyCheckpointElapsed_{};
    bool townProgressDirty_{};
    bool baseDailySaveBlocked_{};

    struct DeveloperWeaponHiddenOverrides
    {
        std::optional<float> maximumReticleSpeed;
        std::optional<float> reticleControlAcceleration;
        std::optional<float> spreadPerShotDegrees;
        std::optional<float> recoilLateralRatio;
        std::optional<float> recoilBendDurationSeconds;
        std::optional<float> movingSpreadFraction;
        std::optional<float> sprintingSpreadFraction;
        std::optional<float> reticleMotionSpreadDegreesPerSecond;
        std::optional<float> nearDistanceSpreadScale;
        std::optional<float> distanceBloomAtEffectiveRange;
        std::optional<float> adsAccuracyMultiplier;
        std::optional<float> adsStabilityMultiplier;
        std::optional<float> weakTracerLength;
        std::optional<float> weakTracerOpacity;
        std::optional<float> weakTracerLifetimeSeconds;

        friend bool operator==(
            const DeveloperWeaponHiddenOverrides &,
            const DeveloperWeaponHiddenOverrides &) = default;
    };

    struct DeveloperWeaponOverride
    {
        AssetInstanceId weaponAssetId{};
        WeaponUseDefinition weaponUse;
        DeveloperWeaponHiddenOverrides hidden;

        friend bool operator==(
            const DeveloperWeaponOverride &,
            const DeveloperWeaponOverride &) = default;
    };

    std::vector<DeveloperWeaponOverride> developerWeaponOverrides_;

    [[nodiscard]] bool commitProfileCandidate(
        ProfileState candidate,
        bool persist = true);
    [[nodiscard]] bool captureBaseDefenseCheckpoint(ProfileState &candidate) const;
    [[nodiscard]] bool captureBasePlayerEffects(ProfileState &candidate) const;
    [[nodiscard]] bool restoreBasePlayerEffects(BaseWorld &world);
    [[nodiscard]] bool checkpointBaseDefense(bool wait);
    [[nodiscard]] bool finalizeBaseDefense(BaseDefenseEndReason reason, bool wait = false);
    [[nodiscard]] bool prepareBaseDefenseFrame(BaseWorld &world);
    void finishBaseDefenseFrame(BaseWorld &world, float deltaTime);
    [[nodiscard]] bool prepareBaseDailyFrame(float deltaTime);
    void finishBaseDailyFrame();
    [[nodiscard]] bool checkpointBaseDaily(bool wait);
    [[nodiscard]] bool drainBaseDailyCheckpoint();
    void refreshLoadoutTutorial();
    void advanceWorldClockFromSimulation(
        float deltaTime,
        bool allowPeriodicCheckpoint,
        bool allowAutomaticAdmission = false);
    void advanceBaseSiegeFromSimulation(float deltaTime);
    void resetWorldClockRuntime() noexcept;
    void recordBaseCompletionEvents(
        const BaseConstructionAdvanceResult &construction,
        const BaseManufacturingAdvanceResult &manufacturing,
        const ResidentTreatmentAdvanceResult &residentTreatment,
        bool deferUntilRaidSettlement);
    void publishDeferredRaidBasePresentationEvents();
    void updateAlphaRaid(const GameplayInput &input, float deltaTime);
    void applyAlphaIncomingDamage();
    void advanceAlphaMedicalStatus(float deltaTime);
    void synchronizeActiveAlphaWeapon();
    void synchronizeActiveBaseWeapon(BaseWorld &baseWorld);
    [[nodiscard]] std::optional<std::size_t>
    developerWeaponOverrideIndex(AssetInstanceId weaponAssetId) const noexcept;
    [[nodiscard]] WeaponHandlingParameters effectiveDeveloperHandling(
        const DeveloperWeaponOverride &override) const noexcept;
    [[nodiscard]] bool advanceContinuousHealing(
        MedicalRaidAction &action,
        float deltaTime);
    [[nodiscard]] bool settleAlphaRaid(RaidResultOutcome outcome);
    [[nodiscard]] bool secureOrdinarySurvivorRescue();
    [[nodiscard]] bool recordSquadCondition(ProfileState &);
    struct MedicTreatment
    {
        RaidSpaceDefinitionId space;
        std::optional<RaidSquadRole> patient;
        AssetInstanceId medicine{};
        float remaining{};
        bool ordered{};
        int patientHealth{};
    };
    std::optional<MedicTreatment> medicTreatment_;
    float medicSearchDelay_{};
    [[nodiscard]] MedicOrderStatus planMedicTreatment(bool ordered, MedicTreatment &) const;
    [[nodiscard]] bool beginMedicTreatment(bool ordered);
    void advanceMedicTreatment(float seconds);
    [[nodiscard]] std::string nextRaidTransaction(std::string_view prefix);
    [[nodiscard]] std::optional<AssetInstanceId> nearbyRaidLoot() const;
    [[nodiscard]] RaidSceneContainerAccess raidSceneAccess(AssetInstanceId) const;
    [[nodiscard]] std::optional<AssetInstanceId> nearestObservableRaidSceneContainer() const;
    [[nodiscard]] std::optional<AssetInstanceId> nearbyLockedFreightCrate() const;
    void prepareRaidFreightUnlock(const GameplayInput &rawInput, GameplayInput &input, GameplayInput &simulationInput);
    void advanceRaidFreightUnlock(float deltaTime);
    [[nodiscard]] bool freightBreachToolCarried(AssetInstanceId) const noexcept;
    [[nodiscard]] std::optional<AssetInstanceId> carriedFreightBreachTool() const;
    [[nodiscard]] bool roadBlockadeBreachAvailable() const;
    void prepareRaidFreightBreach(const GameplayInput &rawInput, GameplayInput &input, GameplayInput &simulationInput);
    void advanceRaidFreightBreach(float deltaTime);
    [[nodiscard]] bool selfRecoveryCacheInRange() const noexcept;
    [[nodiscard]] bool raidWorldInteractionAvailable(bool inventoryOpen) const noexcept;
};

[[nodiscard]]
const char *gameSessionStateName(
    GameSessionState state) noexcept;
