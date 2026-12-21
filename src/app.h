#pragma once

#include "town_supply_art.h"
#include "town_reveal.h"
#include <memory>
class TownSurvivalArt;
class VfxTownSurvival;
#include "town_supply_weather.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>
#include <utility>

#include <SDL3/SDL.h>

#include "base_build_camera.h"
#include "base_fortification_build_ui.h"
#include "base_operations_presentation.h"
#include "game_flow.h"
#include "raid_hospital_outdoor.h"
#include "game_audio.h"
#include "gameplay_input.h"
#include "frame_pacing.h"
#include "frame_performance.h"
#include "input_system.h"
#include "inventory_interaction.h"
#include "item_definition.h"
#include "pause_menu.h"
#include "player_motion.h"
#include "profile_inventory_interaction.h"
#include "profile_container_presentation.h"
#include "raid_camera.h"
#include "raid_tactical_map_presentation.h"
#include "texture.h"
#include "frontier_road_art.h"
#include "frontier_surface_art.h"
#include "raid_urban_wildlife_art.h"
#include "authored_weapon_layer.h"
#include "player_muzzle_vfx.h"
#include "player_decorative_smoke.h"
#include "explosion_smoke_c.h"
#include "hybrid_ground_fire.h"
#include "search_box_art.h"
#include "vfx_wind.h"
#include "vfx_motes.h"
#include "vfx_ignition.h"
#include "vfx_flare.h"
#include "vfx_fire_bottle.h"
#include "smoke_screen_vfx.h"
#include "raid_blood_vfx.h"
#include "field_pixel_effects.h"
#include "authored_weapon_pose.h"
#include "ui_text_renderer.h"
#include "ui_field_canvas.h"
#include "ui_weapon_flashlight.h"
#include "ui_raid_visibility_v6.h"
#include "ui_item_context_presentation.h"
#include "ui_quick_wheel_presentation.h"
#include "ui_quick_wheel_backdrop.h"
#include "ui_base_supply_presentation.h"
#include "ui_merchant.h"
#include "ui_town_needs.h"
#include "town_needs.h"
#include "ui_weapon_components_presentation.h"
#include "ui_gunsmith_art.h"
#include "ui_gun_presets.h"
#include "ui_base_medical_presentation.h"
#include "ui_base_workshop_presentation.h"
#include "ui_base_dormitory_presentation.h"
#include "ui_base_allocation_presentation.h"
#include "ui_base_deployment_presentation.h"
#include "ui_deployment_board.h"
#include "ui_lost_recovery_presentation.h"
#include "ui_regional_operations_presentation.h"
#include "ui_raid_result_presentation.h"
#include "ui_discrete_press.h"
#include "ui_item_details_presentation.h"
#include "ui_raid_hud_presentation.h"
#include "ui_base_management_presentation.h"
#include "weapon_supply_projection.h"

enum class MainMenuCommand
{
    Continue,
    NewGame,
    Settings,
    Exit,
    ToggleLanguage
};

struct BasePointerClick
{
    MousePosition position;
    bool controlPressed{};
    bool shiftPressed{};
};

struct ProfileAssetSelection
{
    AssetInstanceId instanceId{};
    std::uint32_t quantity{};
    ItemOrientation orientation{ItemOrientation::Degrees0};
};

struct ProfileContextMenu
{
    AssetInstanceId instanceId{};
    MousePosition position{};
    ProfileDragSource source;
    std::string profileId;
    bool inRaid{};
    UiLanguage language{};
    std::vector<UiItemActionEntry> actions;
    UiItemContextLayout layout;
    UiItemMenuPress press;
    std::optional<std::size_t> hoveredRow;
    float hoverStarted{};
};

struct BasePlacementState
{
    enum class Mode
    {
        PlaceOwned,
        Reposition
    };

    AssetInstanceId assetId{};
    std::uint32_t quantity{};
    ItemOrientation orientation{ItemOrientation::Degrees0};
    Mode mode{Mode::PlaceOwned};
    bool returnToBuildPanel{};
};

enum class BaseConstructionPage
{
    Purchase,
    Owned
};

enum class BaseFacilityContextMenuMode
{
    Facility,
    WorkforceStation,
    ResidentArea,
    ResourceFlowArea
};

struct BaseFacilityContextMenu
{
    std::optional<AssetInstanceId> assetId;
    std::optional<BaseFacilityKind> fixedFacility;
    MousePosition position{};
    BaseFacilityContextMenuMode mode{
        BaseFacilityContextMenuMode::Facility};
};

struct BaseFixedFacilityPlacementState
{
    enum class Mode
    {
        Move,
        Install
    };

    BaseFacilityKind facility{BaseFacilityKind::Storage};
    Mode mode{Mode::Move};
    bool returnToBuildPanel{true};
};

enum class BaseOperationNoticeKind
{
    FacilityUpgrade,
    Manufacturing,
    ArmorRepairResearch,
    ResidentTreatment,
};

struct BaseOperationNotice
{
    BaseOperationNoticeKind kind{BaseOperationNoticeKind::FacilityUpgrade};
    BaseFacilityKind facility{BaseFacilityKind::Storage};
    float remainingSeconds{};
};

struct UiWeaponOpticView;

struct HomeTownRoom;

class App
{
public:
    App();

    App(const App &) = delete;
    App &operator=(const App &) = delete;
    App(App &&) = delete;
    App &operator=(App &&) = delete;

    int run(std::string_view testProfile = {});

private:
    // Headless event-router regression tests; never runs the game loop.
    friend struct InventoryPresentationUiTestAccess;
    friend class FieldKitCapture;
    friend struct UiItemContextTestAccess;
    friend struct UiQuickWheelTestAccess;
    friend struct UiMagazineWheelTestAccess;
    friend struct PlayerInventoryLatencyTestAccess;
    friend struct UiBaseSupplyTestAccess;
    friend struct UiMerchantAppTestAccess;
    friend struct UiWeaponComponentsTestAccess;
    friend struct UiBaseMedicalTestAccess;
    friend struct UiBaseWorkshopTestAccess;
    friend struct UiBaseDormitoryTestAccess;
    friend struct UiBaseAllocationTestAccess;
    friend struct UiBaseDeploymentTestAccess;
    friend struct UiLostRecoveryTestAccess;
    friend struct UiRegionalOperationsTestAccess;
    friend struct UiRaidResultTestAccess;
    friend struct UiFoundationTestAccess;
    friend struct AppTownSupplyTestAccess;
    friend struct AppTownArmamentSearchTestAccess;
    friend struct AppArmamentTestAccess;
    int radioPress_{};
    int radioIntent_{};
    bool routeTownRadio(const SDL_Event &event);
    void updateTownRadio();
    void renderTownRadio();
    friend struct UiFinalConsolidationTestAccess;
    friend struct UiFinalContainersTestAccess;
    friend struct UiBaseManagementTestAccess;
    friend struct UiBaseDefensePresentationTestAccess;
    friend struct UiItemDetailsTestAccess;
    friend struct UiRaidHudTestAccess;
    friend struct RaidCredentialSessionTestAccess;
    friend struct BaseSiegeUiTestAccess;
    friend struct FortificationBuildUiTestAccess;
    friend struct WeaponInventoryUiTestAccess;
    friend struct TacticalDeviceUiTestAccess;
    friend struct NightVisionUiTestAccess;
    friend struct MeleeUiTestAccess;
    friend struct NoiseDecoyUiTestAccess;
    friend struct DeveloperRangeUiTestAccess;
    friend struct RaidSceneContainerUiTestAccess;
    friend struct WorldSearchIntegrationTestAccess;
    friend struct WorldEnvironmentTestAccess;
    friend struct RaidFreightUiTestAccess;
    friend struct PointerContinuityUiTestAccess;
    friend struct RaidIndoorVisibilityUiTestAccess;
    friend struct RaidLightConeVisibilityUiTestAccess;
    friend struct RunnerInfectedUiTestAccess;
    SDL_Window *window_{nullptr};
    SDL_Renderer *renderer_{nullptr};
    Texture largeRaidScene_;
    Texture indoorInformationLayer_;
    Texture indoorShadowMask_;
    UiWeaponFlashlight weaponFlashlight_;
    UiRaidVisibilityV6 raidVisibilityV6_;
    Texture raidSmokeTerrain_;

    InputSystem input_;
    Uint64 lastCounter_{};

    bool running_{false};
    InventoryOverlayState inventoryOverlayState_;

    GameFlow gameFlow_;

    // 非拥有别名；gameFlow_ 先构造、后销毁，且 App 禁止复制/移动。
    GameSession &gameSession_;
    struct HospitalFacade {
        HospitalParcelFamily family;
        bool mainBuilding;
    };
    std::optional<std::uint64_t> hospitalFacadeLayout_;
    std::map<std::uint32_t, HospitalFacade> hospitalFacades_;

    bool pendingScreenConfirm_{false};
    std::optional<MainMenuCommand> pendingMainMenuCommand_;
    std::optional<PauseMenuCommand> pendingPauseMenuCommand_;
    std::vector<BasePointerClick> pendingBaseClicks_;
    bool pendingBaseRotate_{};
    std::optional<Vec2> pointerWorldPosition_;
    // Stable screen anchor for world aim; UI cursor travel never changes it.
    std::optional<Vec2> worldAimPointerAnchor_;
    bool systemCursorHidden_{false};
    bool relativeMouseModeActive_{false};
    bool wheelPointerCaptureActive_{};
    Vec2 wheelPointerOffset_{};
    std::size_t quickWheelPage_{};
    std::size_t quickWheelVisualIndex_{static_cast<std::size_t>(-1)};
    bool windowHasInputFocus_{true};
    Vec2 pendingRelativeAimMotion_{};
    bool opticAimBlockedUntilRelease_{};
    GameAudioOutput gameAudio_;
    UiTextRenderer uiTextRenderer_;
    std::filesystem::path settingsPath_;
    UiWindowSize uiWindowSize_{};
    std::optional<std::size_t> pendingUiWindowSize_;
    float uiClockSeconds_{};
    float uiHoverStarted_{};
    int uiHoveredButton_{-1};
    bool uiPointerInside_{true};
    bool uiPointerPressed_{};
    std::string uiHoveredHint_;
    UiDiscretePress finalDiscretePress_;
    UiItemDetailsInteraction itemDetailsInteraction_;
    void handleProfileDetailsNavigation(const InventoryNavigationEvent &);
    bool finalDiscreteSubmitted_{};
    float baseFinalFeedbackScroll_{};
    bool baseFinalDetailsOpen_{};
    std::string baseFinalFeedbackKey_;
    float finalFeedbackScroll_{};
    std::string finalFeedbackKey_;
    std::string baseToastMessage_, baseToastProfileId_;
    float baseToastSeconds_{};
    bool baseToastInBase_{};
    void updateBasePresentation(float deltaTime);
    [[nodiscard]] std::string_view visibleFeedbackMessage() const noexcept;
    [[nodiscard]] std::string_view raidHudFeedback() const;
    [[nodiscard]] bool baseWorldHudVisible() const;
    [[nodiscard]] bool baseCombatStatusVisible() const;
    struct DeferredWorldLabel { Vec2 position; std::string text; };
    std::vector<DeferredWorldLabel> deferredWorldLabels_;
    bool deferWorldLabels_{};
    int baseManagementActionAt(MousePosition position) const;
    bool handleBaseFinalDetailsClick(MousePosition position);
    void resetBaseFinalDetailsUi();
    int finalDiscreteActionAt(Vec2 point) const;
    std::string finalDiscreteContext() const;
    bool routeFinalDiscretePointer(SDL_Event &event);
    void renderBaseDailyHud();
    [[nodiscard]] UiGameplayBottomHudLayout baseBottomHudLayout();
    [[nodiscard]] std::string meleeStatusLabel() const;
    void renderBaseFeedback();
    void renderBaseCombatVitals();
    void renderBasePlayerActionHud();
    void renderFinalFeedback(SDL_FRect bounds, std::string_view message, int size = 14, int hintSize = 0);
    bool routeFinalFeedbackWheel(const SDL_Event &event);
    [[nodiscard]] UiViewport windowUiViewport() const noexcept;
    [[nodiscard]] UiWindowSize availableUiWindowArea() const noexcept;
    void applyUiWindowSize(std::size_t index);
    void renderFoundationMenu(bool paused);
    void renderFoundationSettings(bool paused);
    void renderFoundationButton(int id, SDL_FRect bounds, std::string_view label,
        bool enabled = true, bool danger = false, bool selected = false,
        std::string_view hint = {}, int fontSize = 0);
    UiLostRecoveryState lostRecoveryUi_;
    UiLostRecoveryProjection lostRecoveryProjection_;
    std::optional<ProfileRevision> lostRecoveryProjectionRevision_;
    std::string lostRecoveryViewKey_, lostRecoveryFeedback_;
    std::uint64_t lostRecoveryProjectionGeneration_{};
    std::vector<UiLostRecoveryEvent> pendingLostRecoveryEvents_;
    void resetLostRecoveryUi();
    void refreshLostRecoveryUi(bool force = false);
    void handleLostRecoveryEvent(const UiLostRecoveryEvent &);
    UiRegionalOperationsState regionalUi_;
    UiRegionalOperationsProjection regionalProjection_;
    std::optional<ProfileRevision> regionalProjectionRevision_;
    std::string regionalViewKey_, regionalFeedback_;
    std::uint64_t regionalProjectionGeneration_{};
    std::vector<UiRegionalOperationsEvent> pendingRegionalEvents_;
    void resetRegionalOperationsUi();
    void refreshRegionalOperationsUi(bool force = false);
    void updateRegionalOperationsUi();
    void handleRegionalOperationsEvent(const UiRegionalOperationsEvent &);
    void openRegionalConstruction(bool reserve);
    UiRaidResultState raidResultUi_;
    UiRaidResultProjection raidResultProjection_;
    std::string raidResultProjectionKey_, raidResultViewKey_, raidResultFeedback_;
    std::uint64_t raidResultProjectionGeneration_{};
    std::vector<UiRaidResultEvent> pendingRaidResultEvents_;
    bool raidResultConfirmRequested_{};
    bool raidResultConfirmConsumedThisFrame_{};
    bool raidResultInputCancelledThisFrame_{};
    void resetRaidResultUi();
    void refreshRaidResultUi(bool force = false);
    void handleRaidResultEvent(const UiRaidResultEvent &);
    void updateRaidResultUi(float deltaTime);
    bool handleRaidResultConfirm();
    void renderRaidResult();
    UiDeploymentBoard deploymentBoard_;
    UiDeploymentKit deploymentKit_;
    bool deploymentBoardReady_{};
    bool deploymentReceiptPending_{};
    float deploymentBoardClock_{};
    float deploymentFeedbackUntil_{};
    struct DeploymentKeyPress {
        UiDeploymentBoard::Key key;
        std::size_t index{};
    };
    std::optional<DeploymentKeyPress> pendingDeploymentKey_;
    bool queueDeploymentKey(const SDL_Event &);
    bool deploymentInputAllowed() const;
    void handleDeploymentBoardKey(UiDeploymentBoard::Key key, bool repeat = false, std::size_t index = 0);
    void dispatchDeploymentBoardResult(UiDeploymentBoard::Result result);
    void setDeploymentFeedback(std::string message);
    void applyDeploymentHit(const UiDeploymentHit &action);
    bool moveDeploymentKit(const InventoryMoveCommand &command);
    UiDeploymentState deploymentUi_;
    UiDeploymentProjection deploymentProjection_;
    std::optional<ProfileRevision> deploymentProjectionRevision_;
    std::string deploymentViewKey_, deploymentFeedback_;
    std::uint64_t deploymentProjectionGeneration_{};
    std::vector<UiDeploymentEvent> pendingDeploymentEvents_;
    bool deploymentConfirmConsumedThisFrame_{};
    void resetBaseDeploymentUi();
    void refreshBaseDeploymentUi(bool force = false);
    void handleBaseDeploymentEvent(const UiDeploymentEvent &);
    bool handleBaseDeploymentConfirm();
    UiAllocationState allocationUi_;
    UiAllocationProjection allocationProjection_;
    std::optional<ProfileRevision> allocationProjectionRevision_;
    std::string allocationViewKey_, allocationFeedback_;
    std::uint64_t allocationProjectionGeneration_{};
    std::vector<UiAllocationEvent> pendingAllocationEvents_;
    void resetBaseAllocationUi();
    void refreshBaseAllocationUi(bool force = false);
    void handleBaseAllocationEvent(const UiAllocationEvent &);
    UiDormitoryState dormitoryUi_;
    UiDormitoryProjection dormitoryProjection_;
    std::optional<ProfileRevision> dormitoryProjectionRevision_;
    UiLanguage dormitoryProjectionLanguage_{};
    std::uint64_t dormitoryProjectionGeneration_{};
    std::string dormitoryFeedback_;
    std::vector<UiDormitoryEvent> pendingDormitoryEvents_;
    void resetBaseDormitoryUi();
    void refreshBaseDormitoryUi(bool force = false);
    void handleBaseDormitoryEvent(const UiDormitoryEvent &);
    UiWorkshopState workshopUi_;
    UiWorkshopProjection workshopProjection_;
    std::optional<ProfileRevision> workshopProjectionRevision_;
    UiLanguage workshopProjectionLanguage_{};
    std::uint64_t workshopProjectionGeneration_{};
    std::string workshopFeedback_;
    std::vector<UiWorkshopEvent> pendingWorkshopEvents_;
    void resetBaseWorkshopUi();
    void refreshBaseWorkshopUi(bool force = false);
    void handleBaseWorkshopEvent(const UiWorkshopEvent &);
    UiDiscretePress generatorPress_;
    std::string generatorFeedback_;
    std::vector<UiWorkshopEvent> pendingGeneratorEvents_;
    void resetBaseGeneratorUi();
    void handleBaseGeneratorEvent(const UiWorkshopEvent &);
    UiTownNeeds needsPanel_;
    bool needsOpen_{};
    std::optional<SDL_FPoint> needsPointer_;
    TownNeeds kitNeeds_;
    std::vector<UiTownNeeds::Row> needRows() const;
    bool routeNeeds(const SDL_Event &);
    void drawNeeds();
    UiMerchant merchant_;
    bool merchantReady_{};
    bool merchantServices_{};
    std::optional<UiMerchantProjection> merchantProjection_;
    UiMerchant::View merchantView();
    void handleMerchantAction(const UiMerchant::Result &);
    void returnToMerchant();
    bool drawMerchantItem(const UiMerchantItem &, SDL_FRect);
    UiBaseSupplyState supplyUi_;
    UiBaseMedicalState medicalUi_;
    UiBaseMedicalProjection medicalProjection_;
    std::optional<UiBaseMedicalTransferProjection> medicalTransferProjection_;
    std::optional<ProfileRevision> medicalProjectionRevision_;
    UiLanguage medicalProjectionLanguage_{};
    std::uint64_t medicalProjectionGeneration_{};
    std::string medicalFeedback_;
    std::vector<UiBaseMedicalEvent> pendingMedicalEvents_;
    void resetBaseMedicalUi();
    void refreshBaseMedicalUi(bool force = false);
    [[nodiscard]] const UiBaseMedicalTransferProjection &medicalTransferProjection();
    void handleBaseMedicalEvent(const UiBaseMedicalEvent &);
    std::vector<UiBaseSupplyEvent> pendingSupplyEvents_;
    std::vector<UiBaseSupplyRow> supplyRows_;
    std::optional<ProfileRevision> supplyRowsRevision_;
    std::string supplyRowsProfile_;
    UiLanguage supplyRowsLanguage_{};
    UiBaseSupplyTab supplyRowsTab_{};
    std::optional<UiBaseSupplyKey> supplyRowsSelection_;
    bool supplyReliefEligible_{};
    std::optional<GunsmithMaintenancePlan> supplyMaintenancePlan_;
    std::optional<GunsmithCollectionPlan> supplyCollectionPlan_;
    void refreshBaseSupplyRows(bool force = false);
    void resetBaseSupplyUi();
    void handleBaseSupplyEvent(const UiBaseSupplyEvent &);
    void executeBaseSupplyAction();
    void renderBaseSupplyImage(const ItemDefinitionId &, const SDL_FRect &);
    void renderQuickWheel(UiQuickWheelKind, const std::vector<AssetInstanceId> &, std::size_t);
    void renderQuickWheelEntries(UiQuickWheelKind, const std::vector<UiQuickWheelEntry> &,
                                 const UiQuickWheelLayout &);
    void renderTacticalDeviceWheel();
    void updateTacticalDeviceWheelInput(GameplayInput &);
    [[nodiscard]] bool quickWheelOpen() const noexcept;
    Vec2 tacticalDeviceReleasePointer_{};
    UiQuickWheelBackdrop quickWheelBackdrop_;
    UiQuickWheelProjection quickWheelProjection_;
    UiQuickWheelLayout quickWheelLayout_;
    UiQuickWheelEmphasis quickWheelEmphasis_;
    std::uint64_t quickWheelLayoutGeneration_{};
    UiLanguage quickWheelLayoutLanguage_{};
    UiWindowSize quickWheelLayoutWindow_{};


    // 只保存 UI 交互状态，不拥有 ItemInstance。
    InventoryInteractionState
        inventoryInteraction_;

    ProfileInventoryInteractionState
        profileInventoryInteraction_;

    ProfileInventoryPresentation profilePresentation_;
    struct FieldKitCell {
        AssetInstanceId id{};
        SDL_FRect bounds{};
    };
    struct FieldKitGrid {
        ProfileContainerId container;
        ProfileInventoryViewport viewport;
        SDL_FRect clip{};
        std::string heading;
        int occupied{};
        std::vector<FieldKitCell> items;
        bool carried{};
    };
    struct FieldKitSlot {
        EquipmentSlotKind slot;
        SDL_FRect bounds{}, magazine{};
        std::string label;
    };
    struct FieldKitProjection {
        const ProfileState *source{};
        std::string profileId;
        ProfileRevision revision{};
        ProfileInventoryPresentation view;
        std::vector<FieldKitGrid> grids;
        std::vector<FieldKitSlot> slots;
        std::map<EquipmentSlotKind, AssetInstanceId> equipped;
        std::map<AssetInstanceId, AssetInstanceId> magazines;
        int maxScroll{};
        std::uint64_t weightGrams{};
        bool hasReturns{}, hasLegacy{}, includeStash{}, inRaid{};
        std::optional<AssetInstanceId> external;
        FieldLootKind lootKind{};
        std::size_t compartmentCount{};
        struct DropHint {
            ProfileDropRequest request;
            bool allowed{};
            const char *label{}; // Ordinary move, stack, swap and blocked labels are literals.
        };
        std::optional<DropHint> ordinaryDrop;
    };
    std::unique_ptr<UiFieldCanvas> fieldKit_;
    FieldKitProjection fieldKitProjection_;
    struct TownSupplyCell {
        int index{};
        const ItemDefinition *item{};
        SDL_FRect bounds{};
        bool stocked{};
        GridPosition origin{};
        std::uint32_t quantity{};
        ProfileRevision revision{};
    };
    std::optional<TownSupplyCell> townSupplyPress_;
    [[nodiscard]] std::optional<TownSupplyCell> townSupplyCell(std::optional<MousePosition> at = std::nullopt) const;
    [[nodiscard]] SDL_FRect townSupplyGrid(int index) const;
    bool handleTownSupplyInventory(const InventoryUiEvent &event);
    void renderTownSupplyCell(const TownSupplyCell &cell);
    bool renderTownSupplyDrag(const ProfileState &, const ProfileDragSource &, const InventoryDragVisual &);
    std::optional<AssetInstanceId> fieldKitSelection_;
    AssetInstanceId fieldKitDetailId_{};
    AssetInstanceId fieldKitReceiptId_{};
    bool fieldKitReceiptSucceeded_{};
    Uint64 fieldKitReceiptTick_{};
    std::uint64_t fieldKitLastTick_{};
    float fieldKitDetailProgress_{}, fieldKitOpenProgress_{};
    float fieldKitRefreshHz_{};
    void presentFieldKitSamples();
    bool fieldKitWasOpen_{}, fieldKitLegacy_{}, fieldKitReducedMotion_{};
    int fieldKitCarriedScroll_{};
    bool fieldKitPageOpen() const;
    bool raidFieldKitOpen() const;
    bool profileStashInteractive() const;
    void syncFieldKitAccess();
    void updateFieldKitMotion(float dt);
    bool renderFieldKitSheet(bool includeStash);
    void renderFieldKitDefenseStatus();
    bool fieldKitActive() const;
    bool renderFieldKit(bool includeStash);
    void rebuildFieldKitProjection(const ProfileState &, bool includeStash);
    void renderFieldKitContents(const ProfileState &, bool includeStash);
    void renderFieldKitDetail(const ProfileState &, float dt);
    void renderFieldKitItem(const AssetRecord &, SDL_FRect, bool showOverlay, bool showQuantity);
    void renderFieldKitToolbar(const ProfileInventoryViewport &, bool hasReturns, bool hasLegacy);
    std::string profilePresentationProfileId_;
    MousePosition profilePresentationPointer_{};
    int profileHoverTab_{-1};
    float profileHoverSeconds_{};
    bool handleProfilePresentationEvent(const InventoryUiEvent &, bool,
        std::optional<AssetInstanceId>);
    void updateProfilePresentationHover(float);
    const UiFieldCanvas *activeProfileCanvas() const;
    void renderProfileInventoryToolbar(bool, bool, std::optional<AssetInstanceId>);
    void locateProfileInventoryAsset(AssetInstanceId, bool,
        std::optional<AssetInstanceId>);
    void describeProfileInventoryDestination(AssetInstanceId, StoredAssetLocation);
    std::vector<InventoryUiEvent>
        pendingInventoryUiEvents_;

    std::vector<MousePosition>
        pendingProfileRightClicks_;

    std::optional<ProfileAssetSelection> profileAssetSelection_;
    std::optional<ProfileContextMenu> profileContextMenu_;
    bool profileMenuReleaseGuard_{};
    UiItemHoverState profileItemHover_;
    std::optional<ProfileDragSource> profileItemHoverSource_;
    std::optional<Vec2> profileItemLastPointer_;
    std::optional<ProfileInventoryPresentation> profileItemView_;
    ProfileRevision profileItemHitRevision_{};
    std::string profileItemProfile_;
    UiLanguage profileItemLanguage_{};
    std::optional<AssetInstanceId> profileItemExternal_;
    bool profileItemIncludesStash_{};
    bool profileItemInRaid_{};
    UiItemCardLayout profileItemCard_;
    bool profileItemCardValid_{};
    ProfileRevision profileItemCardRevision_{};
    EquipmentSlotKind profileItemCardWeaponSlot_{};
    void clearProfileItemContext() noexcept;
    void clearProfileItemHover() noexcept;
    void updateProfileItemContext(float);
    bool profileContextMenuValid(bool inRaid) const;
    void handleProfileContextMenuPointer(const InventoryPointerEvent &, bool);
    void renderProfileItemCard(bool includeStash, bool inRaid);
    std::optional<AssetInstanceId> openedBaseGroundContainerId_;
    std::optional<AssetInstanceId> openedRaidSceneContainerId_;
    bool selectRaidSearchTarget(int steps);
    void renderRaidSearchMenu(bool visibilityPass);
    std::optional<BasePlacementState> basePlacementState_;
    std::optional<BaseFixedFacilityPlacementState>
        baseFixedFacilityPlacementState_;
    bool baseConstructionPanelOpen_{};
    BaseFortificationBuildUi fortificationBuildUi_;
    std::optional<std::string> homeFoundingPrompt_;
    bool homeFoundingInputBlockedThisFrame_{};
    BaseConstructionPage baseConstructionPage_{BaseConstructionPage::Purchase};
    std::size_t baseConstructionCatalogPage_{};
    std::size_t baseConstructionZoomIndex_{2U};
    BaseBuildCameraController baseBuildCamera_;
    BaseOperationsOverviewFilter baseOperationsOverviewFilter_{
        BaseOperationsOverviewFilter::All};
    std::size_t baseOperationsOverviewPage_{};
    std::optional<AssetInstanceId> selectedBasePlacedAssetId_;
    std::optional<BaseFacilityKind> selectedBaseFixedFacility_;
    std::optional<BaseFacilityContextMenu> baseFacilityContextMenu_;
    std::vector<BaseOperationNotice> baseOperationNotices_;
    float baseOperationNoticePulseSeconds_{};
    std::vector<MousePosition> pendingBaseRightClicks_;
    std::uint64_t profileTransactionSequence_{};
    bool newGameOverwriteArmed_{};
    bool settingsOpen_{};
    PauseMenuState pauseMenu_;
    bool deploymentWarningArmed_{};
    bool lostRaidRecordsOpen_{};
    bool regionalOperationsOpen_{};
    std::optional<std::string> selectedRaidSelfRecoveryRecordId_;
    std::size_t selectedRaidMapIndex_{};
    std::size_t selectedLoadoutArchetypeIndex_{};
    RaidIntelligenceLoadout selectedRaidIntelligence_;
    BaseSupplyCategory selectedBaseSupplyCategory_{
        BaseSupplyCategory::Food};
    std::size_t baseSupplyPage_{};
    bool baseWishFocusFilter_{};
    std::size_t selectedBasePriorityIndex_{};
    std::set<AssetInstanceId> selectedBasePriorityAssetIds_;
    std::string uiMessage_;
    struct PendingInventoryUiFeedback { std::string message; SoundEventId sound; AssetInstanceId item{}; bool deployment{}; };
    std::map<std::uint64_t, PendingInventoryUiFeedback> pendingInventoryUiFeedback_;
    std::function<void()> pendingInventoryBarrierAction_;
    bool submitInventoryUi(const InventoryCommand &, std::string transactionId,
        bool inRaid, std::string successMessage, SoundEventId);
    bool deferInventoryBarrier(std::function<void()>);
    void updateInventoryUiPersistence(float);
    void requestQuitAfterInventory();
    using ProfileUiContinuation=std::function<void(const ProfileUiCompletion &)>;
    std::map<std::uint64_t,ProfileUiContinuation> profileUiContinuations_;
    ProfileUiContinuation failedProfileUiContinuation_;
    std::string failedHomeHintsProfileId_;
    bool quitAfterProfileUi_{};
    bool trackProfileUiSubmission(const ProfileUiSubmission &,ProfileUiContinuation);
    bool retryPendingProfileUi();
    [[nodiscard]] bool raidSaveProtectionVisible() const noexcept;
    bool handleRaidSaveProtectionClick(MousePosition);
    void consumeProfileUiCompletions();
    [[nodiscard]] bool profileUiBusy() const noexcept {
        const bool failed=gameSession_.baseDailySaveBlocked() || gameSession_.baseDefenseSaveBlocked();
        return !profileUiContinuations_.empty() || (gameSession_.profileUiCommitPending() && !failed);
    }
    template<class Receipt,class Callback>
    void trackProfileUiResult(const ProfileUiSubmission &submission,Callback callback) {
        auto continuation=[this,callback=std::move(callback)](const ProfileUiCompletion &completion) mutable {
            Receipt receipt{};
            if(completion.succeeded) {
                const auto *result=completion.commandResult?
                    std::get_if<Receipt>(&completion.commandResult->receipt):nullptr;
                if(!result) {uiMessage_="CHANGES SAVED | REOPEN THE PAGE";return;}
                receipt=*result;
            } else {receipt.succeeded=false;receipt.message=completion.message;}
            callback(receipt);
        };
        trackProfileUiSubmission(submission,std::move(continuation));
    }
    template<class Receipt,class Callback>
    void submitProfileUi(ProfileUiCommand command,std::string transaction,Callback callback) {
        const auto submission=gameSession_.requestProfileUiCommand(command,std::move(transaction));
        trackProfileUiResult<Receipt>(submission,std::move(callback));
    }
    WeaponSupplyProjection weaponSupplyCache_;
    std::string weaponSupplyCacheProfileId_;
    bool weaponSupplyCacheIncludesStash_{};
    bool firstRaidHintsHiddenForRun_{};
    float playerDamageFeedbackRemaining_{};
    bool lastIncomingDamageReducedByArmor_{};
    bool throwableWheelOpen_{};
    std::vector<AssetInstanceId> throwableWheelOptions_;
    std::size_t throwableWheelSelected_{};
    std::optional<AssetInstanceId> selectedThrowable_;
    bool throwableRightWasDown_{};
    std::uint64_t throwableCommandSequence_{};
    void updateThrowableInput(GameplayInput &);
    void cancelThrowableUi();
    void renderThrowableUi();
    void renderNoiseDecoyWorld();
    [[nodiscard]] bool activeRaidSmoke() const;
    void renderRaidSmokeCover(Rect visible);
    void advanceRaidSmokePresentation(float seconds);
    void clearRaidSmokePresentation();
    void renderRaidAreaThrows();
    void renderRaidAlarmDevices();
    void renderRaidFireZones(const RaidVisibilityProjection *clip = nullptr);
    void renderRaidVolatileBarrels(bool useVisibilityField = false);
    void renderAreaThrowableIcon(const ItemDefinition &, SDL_FRect, Uint8 alpha);
    void renderEmptyPlayerCorpses(bool useVisibilityField = false);
    void renderProfileDecoyDetails(const AssetRecord &, const ItemDefinition &);
    bool medicalWheelOpen_{};
    bool magazineWheelOpen_{};
    bool magazineFireSuppressedUntilRelease_{};
    RaidReloadGesture reloadGesture_;
    std::optional<AssetInstanceId> reloadGestureWeapon_;
    std::optional<AssetInstanceId> magazineWheelWeapon_;
    std::vector<AssetInstanceId> magazineWheelOptions_;
    std::size_t magazineWheelSelectedIndex_{};
    void openMagazineWheel(AssetInstanceId);
    void updateRaidReloadInput(GameplayInput &);
    void cancelMagazineWheel();
    bool tacticalMapOpen_{};
    struct RaidChalkContext
    {
        const RaidSpaceDefinitionId &space;
        RaidTacticalMapChart chart;
    };
    RaidChalkRoutes raidChalkRoutes_;
    UiDiscretePress raidChalkPress_;
    struct FieldIntelligenceTradeUi
    {
        bool open{};
        bool interactRequested{};
        bool closeRequested{};
        std::size_t focusedRow{};
        std::optional<std::size_t> pendingRow;
        std::array<RaidFieldBarterPlan, 2> barter;
        std::optional<ProfileRevision> barterRevision;
        UiDiscretePress press;
        std::string feedback;
    } fieldIntelligenceTradeUi_;
    UiDiscretePress fireSupportPress_;
    bool fireSupportOrdersOpen_{};
    bool fireSupportTreatmentOpen_{};
    std::optional<AssetInstanceId> fireSupportTreatmentKit_;
    bool fireSupportTreatmentStartedThisFrame_{};
    bool fireSupportUiBlocksGameplayThisFrame_{};
    std::string raidChalkRaidId_;
    bool raidChalkAimBlockedUntilRelease_{};
    std::vector<AssetInstanceId> medicalWheelOptions_;
    std::size_t medicalWheelSelectedIndex_{};
    std::optional<std::array<bool, 3>> savedRangeDeveloperSettings_;
    bool lightingConsoleEnabled_{};
    bool lightingIgnitionMenu_{};
    bool lightingLightMenu_{};
    bool lightingConsoleObservation_{};
    bool lightingConsoleBlockers_{};
    float lightingConsoleAmbient_{0.25F};
    std::optional<float> lightingConsoleSmokeWind_;
    std::optional<double> developerSmokeSeconds_;
    bool routeLightingConsoleEvent(const SDL_Event &event);
    void renderLightingConsole();
    void renderLightingConsoleDiagnostics();
    void handleLightingConsoleClick(MousePosition position);
    bool developerRangePanelOpen_{};
    std::array<std::size_t, 7> developerRangeSelection_{};
    void renderDeveloperRangePanel();
    void handleDeveloperRangeClick(MousePosition position);
    bool developerWeaponPanelOpen_{};
    bool developerWeaponPanelBlocksGameplayThisFrame_{};
    std::size_t developerWeaponParameterIndex_{};
    bool developerMapFogEnabled_{true};
    bool developerInfiniteAmmoEnabled_{};
    bool developerCrisisRevealEnabled_{};
    bool townContactsOpen_{};
    bool developerPerformanceOverlayOpen_{};
    FramePacingConfiguration framePacingConfiguration_{};
    SoftwareFramePacer softwareFramePacer_{};
    FramePerformanceMonitor framePerformance_;
    std::uint64_t framePerformanceSequence_{};
    std::array<std::string, 8U> performanceOverlayLines_{};

    FrontierRoadArt frontierRoadArt_;
    FrontierSurfaceArt frontierSurfaceArt_;
    RaidUrbanWildlifeArt urbanWildlifeArt_;
    std::filesystem::path assetRoot_;
    bool urbanWildlifeArtLoadAttempted_{};
    Texture backgroundTexture_;
    int browsingTown_{-1};
    Texture playerAtlas_;
    AuthoredWeaponLayer playerWeaponLayer_;
    AuthoredWeaponPoseClock playerWeaponPose_;
    AuthoredWeaponComposition playerWeaponDraw_;
    PlayerMuzzleVfx muzzleVfx_;
    PlayerDecorativeSmoke decorativeSmoke_;
    ExplosionSmokeC explosionSmoke_;
    VfxIgnition ignition_;
    VfxFlare flare_;
    VfxFireBottle fireBottle_;
    HybridGroundFire hybridGroundFire_;
    SearchBoxArt searchBoxArt_;
    std::shared_ptr<TownSurvivalArt> survivalArt_;
    std::shared_ptr<VfxTownSurvival> survivalVfx_;
    int survivalCabinet_{-1};
    TownSupplyArt townSupplyArt_;
    TownFade townFade_;
    std::string townFadeRoom_;
    TownSupplyWeather townSupplyWeather_;
    bool supplySimulated_{};
    std::uint64_t supplySoundSerial_{};
    void updateTownSupplyPresentation(float dt, const HomeTownSupply &previous, bool wasShop,
                                      bool delivered, bool inputFailed);
    VfxWind environmentWind_;
    VfxMotes environmentMotes_;
    void advanceRaidEnvironment(float dt, float wind);
    void drawRaidEnvironment(Rect visible, bool v6, bool indoors);
    void clearRaidEnvironment();
    unsigned developerFireCount_{};
    SmokeScreenVfx smokeScreenVfx_;
    std::string smokeScreenSpace_;
    RaidBloodVfx raidBloodVfx_;
    FieldPixelEffects fieldPixelEffects_;
    std::optional<Vec2> currentMuzzle_;
    std::string muzzleSpace_;
    bool muzzleCross_{};
    std::size_t muzzleWeaponIndex_{};
    std::optional<AuthoredGunSprite> heldPlayerSprite();
    void samplePlayerMuzzle(float dt);
    [[nodiscard]] const ThrownIlluminationSource *activeFlareSource() const;
    [[nodiscard]] float flareLightPower() const;
    void renderFireLighting(Rect visible, float brightness, bool base, const UiRaidVisibilityV6 *view);
    void sampleFieldFootfall(const GameplayInput &,float);
    [[nodiscard]] FootfallSurface footfallSurface(Vec2) const;
    std::span<const BallisticBlocker> muzzleBlockers() const;
    const RaidSpaceBlockerIndex& playerSmokeGeometry() const;
    DecorativeSmokeSockets developerSmokeSockets() const;
    void renderMuzzleCross(const UiWeaponOpticView *view = nullptr);
    GameFlowState poseScene_{GameFlowState::MainMenu};
    bool poseSampled_{};
    Texture scavengerIdleTexture_;
    Texture scavengerMoveTexture_;
    Texture enemyMoveHorizontalTexture_;

    // 世界物品与背包物品使用不同分辨率的纹理。
    std::array<Texture, itemCount()>
        worldItemTextures_{};

    std::array<Texture, itemCount()>
        inventoryItemTextures_{};
    std::map<ItemDefinitionId, Texture> catalogWeaponIcons_;
    std::map<ItemDefinitionId, Texture> catalogWorldIcons_;
    const Texture *inventoryIconFor(const ItemDefinitionId &id) const;

    bool loadTextures();
    bool initialize(std::string_view testProfile);
    void syncAmbience();
    void consumePresentationAudioEvents();
    void updateBaseOperationNotices(float deltaTime);
    void pushBaseOperationNotice(
        BaseOperationNoticeKind kind,
        BaseFacilityKind facility);
    [[nodiscard]] bool hasBaseOperationNotice(
        BaseFacilityKind facility) const noexcept;

    GameplayInput makeGameplayInput() const;
    GameplayInput makeBaseGameplayInput() const;
    GameplayInput makeGameplayControls() const;
    void updatePlayerActionInput(GameplayInput &);

    [[nodiscard]]
    bool handleScreenConfirm();

    void handleMainMenuCommand(MainMenuCommand command);
    void toggleLanguage();
    void updateBase(float deltaTime);
    void handleBasePointerClick(const BasePointerClick &click);
    void handleProfileInventoryUiEvent(
        const InventoryUiEvent &event,
        bool inRaid);
    void handleProfileRightClick(MousePosition position, bool inRaid);
    [[nodiscard]] std::vector<UiItemActionEntry> availableProfileItemActions(AssetInstanceId, bool inRaid) const;
    void executeProfileDrop(const ProfileDropRequest &request, bool inRaid);
    void executeProfileContextAction(AssetInstanceId, bool inRaid);
    void cycleProfileFireMode(AssetInstanceId);
    void changeInventoryBattery(DeviceBatteryCommand);
    void changeInventoryHelmetDevice(HelmetDeviceCommand);
    template<class Callback> void submitWeaponAmmoUi(WeaponAmmoCommand command,std::string tx,Callback callback) {
        if(gameSession_.alphaRaidActive() || gameSession_.developerRangeActive())
            callback(gameSession_.executeProfileWeaponAmmo(command,std::move(tx)));
        else submitProfileUi<WeaponAmmoReceipt>(ProfileUiCommand{std::move(command)},std::move(tx),std::move(callback));
    }

    void openMedicalWheel();
    void updateMedicalWheelSelection();
    void commitMedicalWheelSelection();
    void handleDeveloperPanelClick(MousePosition position);
    void handleBaseConstructionPanelClick(MousePosition position);
    void updateBaseFortificationUi();
    bool handleBaseFortificationClick(MousePosition);
    bool handleBaseFortificationRightClick(MousePosition);
    bool cancelBaseFortificationUi();
    void beginFortificationPlacement(FortificationInstanceId);
    void renderBaseFortificationPanel();
    void renderBaseFortificationCategoryButton();
    void renderBaseFortificationPreview();
    [[nodiscard]] bool handleBaseOperationsOverviewClick(
        MousePosition position);
    [[nodiscard]] bool handleBaseFacilityInspectorClick(
        MousePosition position);
    void handleBaseConstructionRightClick(MousePosition position);
    void handleBaseFacilityContextMenuClick(MousePosition position);
    [[nodiscard]] std::size_t baseBuildCatalogEntryCount() const;
    void adjustBaseConstructionZoom(int direction);
    void activateBaseBuildCamera() noexcept;
    void focusBaseFixedFacility(BaseFacilityKind facility) noexcept;
    void deactivateBaseBuildCamera() noexcept;
    [[nodiscard]] bool updateBaseBuildCameraKeyboard(float deltaTime) noexcept;
    [[nodiscard]] Vec2 baseBuildViewportWorldSize() const noexcept;
    [[nodiscard]] std::optional<AssetInstanceId>
    basePlacedFacilityAt(MousePosition position) const;
    [[nodiscard]] std::optional<BaseFacilityKind>
    baseFixedFacilityAt(MousePosition position) const;
    [[nodiscard]] std::optional<BaseFacilityKind>
    baseWorkerFacilityAt(MousePosition position) const;
    [[nodiscard]] std::optional<BaseFacilityKind>
    baseResidentFacilityAt(MousePosition position) const;
    [[nodiscard]] std::optional<BaseFacilityKind>
    baseResourceFlowFacilityAt(MousePosition position) const;
    void openBasePlacedFacility(AssetInstanceId assetId);
    void openBaseFixedFacility(BaseFacilityKind facility);
    void startBasePlacement(
        AssetInstanceId assetId,
        BasePlacementState::Mode mode,
        bool returnToBuildPanel);
    void startBaseFixedFacilityPlacement(
        BaseFacilityKind facility,
        BaseFixedFacilityPlacementState::Mode mode =
            BaseFixedFacilityPlacementState::Mode::Move);
    [[nodiscard]] bool tryDeployFromBase(
        std::optional<RegionalOutpostDefinitionId>
            outpostRestorationId = std::nullopt,
        std::optional<RegionalBaseSiteDefinitionId>
            baseSiteClearanceId = std::nullopt,
        std::optional<RegionalBaseSiteDefinitionId>
            basePerimeterSweepId = std::nullopt,
        std::optional<RaidFireSupportLoadout> fireSupport = std::nullopt,
        std::vector<RaidSquadLoadout> squad = {},
        std::optional<RaidSquadRole> specialistRescue = std::nullopt);
    [[nodiscard]] const MapDefinition &selectedRaidMap() const;
    void handleRaidIntelligenceSelection(RaidIntelligenceCategory category);
    void handleRaidInteriorIntelligencePurchase(
        const RaidSpaceDefinitionId &interiorId);

    [[nodiscard]] std::string nextProfileTransactionId(
        const char *prefix);

    [[nodiscard]] std::optional<MainMenuCommand>
    mainMenuCommandAt(float x, float y) const noexcept;

    [[nodiscard]] SDL_FRect mainMenuButton(std::size_t index) const noexcept;

    [[nodiscard]] SDL_FRect pauseMenuButton(std::size_t index) const noexcept;
    [[nodiscard]] std::optional<PauseMenuCommand>
    pauseMenuCommandAt(float x, float y) const noexcept;
    void handlePauseMenuCommand(PauseMenuCommand command);

    [[nodiscard]]
    SDL_FRect screenPrimaryButton() const noexcept;

    [[nodiscard]]
    bool screenPrimaryButtonContains(
        float x,
        float y) const noexcept;

    [[nodiscard]] SDL_FRect raidLostRecordsButton() const noexcept;
    void processEvents();
    void update(float deltaTime);
    void updateGame(float deltaTime);
    void samplePlayerWeaponPose(const GameplayInput &input, float deltaTime);

    // 背包输入编排。
    void handleInventoryCancel();
    void handleInventoryPointerEvent(
        const InventoryPointerEvent &event);

    void handleInventoryQuickTransferEvent(
        const InventoryQuickTransferEvent &event);

    void handleInventoryPartialTransferEvent(
        const InventoryPartialTransferEvent &event);

    void handleInventoryRotateEvent() noexcept;

    [[nodiscard]]
    InventoryGridLayout
    inventoryGridLayout(
        InventoryContainerId container) const;

    [[nodiscard]]
    std::optional<InventoryGridLocation>
    inventoryLocationAt(
        MousePosition position) const;

    [[nodiscard]]
    GridInventory &inventoryFor(
        InventoryContainerId container) noexcept;

    [[nodiscard]]
    const GridInventory &inventoryFor(
        InventoryContainerId container) const noexcept;

    [[nodiscard]]
    SDL_FRect inventoryDropZone() const noexcept;

    [[nodiscard]]
    bool inventoryDropZoneContains(
        MousePosition position) const noexcept;

    void closeInventory();
    void openRaidSceneContainer(AssetInstanceId);

    void render();
    [[nodiscard]] bool shouldCaptureWorldPointer() const noexcept;
    void syncRaidPointerCapture() noexcept;
    void renderMainMenu();
    void renderPauseMenu();
    void renderRaidLoadingScreen(
        const MapDefinition &map,
        const RaidDeploymentProgress &progress);
    void renderBase();
    void renderBaseWorld();
    void renderBaseOutdoorGeometry(Rect visible, bool terrainOnly);
    TownReveal townPlayerPose(Vec2 position, Vec2 size, PlayerMotionFrame frame);
    void renderHomeTownStreetDetails(Rect visible);
    void renderHomeTownInterior(const HomeTownRoom &room);
    void renderHomeTownSigns(Rect visible, bool useVisibility);
    void renderHomeTownRoomMap(const HomeTownRoom &room, SDL_FRect panel, SDL_FRect chart);
    [[nodiscard]] std::string_view homeTownMapObjective() const;
    void renderBaseWorldScene(Rect visible, bool terrainOnly, bool drawAvatar = true);
    void renderBaseWorldActivity(Rect visible, bool drawAvatar);
    void renderBaseLandmarks(Rect visible, bool useVisibility);
    void renderBaseWorldInteractionHud();
    void renderBasePlacementPreview();
    void renderBaseConstructionPanel();
    void renderBaseOperationsOverview();
    void renderBaseFacilityInspector();
    void renderBaseFacilityContextMenu();
    void renderBaseOperationNotices();
    void renderHomeRegionMap();
    void renderBaseStorage();
    bool weaponComponentsOpen_{};
    bool inventoryWeaponComponentsOpen_{};
    std::optional<AssetInstanceId> profileDetailsAsset_;
    void renderProfileWeaponDetails();
    bool weaponDiagramAvailable() const;
    UiItemDetailsControls weaponDiagramControls() const;
    std::vector<std::string> weaponDiagramSlots(const ProfileState &,const AssetRecord &);
    SDL_FRect weaponBatteryTarget(AssetInstanceId deviceId) const;
    void renderWeaponDiagram(const ProfileState &, const AssetRecord &, const UiItemDetailsProjection &,
                             const ItemDetailsDevice &, const std::vector<AssetInstanceId> &);
    bool weaponDiagramFailed_{};
    struct WeaponDetailsCache {
        const ProfileState *profile{};
        std::string profileId;
        ProfileRevision revision{};
        bool inRaid{};
        UiLanguage language{};
        std::optional<UiItemDetailsProjection> model;
        std::vector<std::string> slots;
        std::vector<WeaponLightBinding> devices;
        std::vector<std::pair<AssetInstanceId,SDL_FRect>> batteryTargets;
        std::vector<AssetInstanceId> batteries;
        std::vector<std::string> ammo;
    } weaponDetailsCache_;
    bool drawCurrentWeaponDiagram(const ProfileState &, const AssetRecord &);
    void renderProfileMeleeDetails(const AssetRecord &,const ItemDefinition &);
    void renderMeleeSwing(const WorldMeleeRuntime &);
    void renderMeleeStatus();
    void handleProfileDetailsPointer(const InventoryPointerEvent &, bool inRaid);
    std::optional<ProfileDragSource> deviceBatteryDrag_;
    MousePosition deviceBatteryDragPosition_{};
    std::size_t deviceBatteryPage_{};
    void handleProfileContextMenuClick(MousePosition position, bool inRaid);
    AssetInstanceId componentWeapon_{};
    AssetInstanceId componentChoice_{};
    UiGunPresets gunPresets_;
    bool handleGunPresetEvent(const SDL_Event&);
    void openGunPresets();
    UiGunsmithArt gunsmithArt_;
    bool componentPickerOpen_{};
    bool componentWeaponSelectorOpen_{};
    std::optional<AssetInstanceId> componentHover_;
    std::optional<WeaponComponentPlan> componentHoverPlan_;
    WeaponComponentSlot componentSlot_{WeaponComponentSlot::Barrel};
    std::size_t componentWeaponPage_{};
    std::size_t componentChoicePage_{};
    bool componentActionSelected_{};
    std::optional<UiComponentHit> componentPress_;
    bool componentSecondaryAttributes_{};
    Vec2 componentPointer_{-1,-1};
    Uint64 componentSlotSelectedAt_{};
    int componentDetailScroll_{};
    UiWeaponComponentsProjection componentRows_;
    std::optional<ProfileRevision> componentRowsRevision_;
    std::string componentRowsProfile_;
    AssetInstanceId componentRowsWeapon_{};
    WeaponComponentSlot componentRowsSlot_{};
    UiLanguage componentRowsLanguage_{};
    std::optional<WeaponComponentPlan> componentPreview_;
    WeaponComponentCommand componentPreviewCommand_;
    WeaponComponentCommand dragComponentCommand_{};
    std::optional<WeaponComponentPlan> dragComponentPlan_;
    std::string dragComponentProfile_;
    std::string componentPreviewProfile_;
    [[nodiscard]] WeaponComponentCommand weaponComponentCommand(AssetInstanceId choice) const;
    const WeaponComponentPlan &weaponComponentPreview();
    void renderWeaponComponents();
    void clearWeaponComponentAction();
    void resetWeaponComponentsUi();
    bool openWeaponComponentsUi(AssetInstanceId id = 0);
    void closeWeaponComponentsUi();
    void refreshWeaponComponents(bool force = false);
    void handleWeaponComponentsEvent(UiComponentEventKind, Vec2, int delta = 0);
    void renderBaseSupply();
    void renderBaseAllocation();
    void renderBaseKitchenWater();
    void renderBaseMedicalService();
    void renderBaseDormitory();
    void renderBaseWorkshop();
    void renderBaseGenerator();
    void renderBaseDeployment();
    void renderRegionalOperations();
    void renderBaseSiegeQueuedNotice();
    void renderBaseSiegeWarning();
    void renderBaseDefenseWorld();
    void renderBaseFortifications(bool walkingView);
    void renderBaseDefenseHud();
    [[nodiscard]] bool handleBaseDefenseControls();
    void syncBaseSiegeWarningUi();
    [[nodiscard]] bool baseSiegeWarningVisible() const;
    [[nodiscard]] bool routeBaseSiegeWarningEvent(const SDL_Event &event);
    [[nodiscard]] bool updateBaseSiegeWarning(float deltaTime);
    enum class SiegeWarningAction { Dismiss, Reopen, Manual, Automatic };
    std::optional<SiegeWarningAction> pendingSiegeWarningAction_;
    std::string siegeWarningProfileId_;
    std::uint64_t siegeWarningSequence_{};
    bool siegeWarningDismissed_{};
    bool siegeWarningBlocksGameplayThisFrame_{};
    bool baseDefenseAbandonArmed_{};
    bool baseDefenseObservedActive_{};
    bool baseDefenseResultVisible_{};
    void renderLostRaidRecords();
    void renderProfileGrid(
        ProfileContainerId container,
        float x,
        float y,
        float cellSize,
        const char *label);
    void renderProfileAsset(
        const AssetRecord &asset,
        const SDL_FRect &bounds,
        float cellSize,
        Uint8 alpha = 255,
        bool showWeaponCondition = true,
        bool fitImage = true, bool showQuantity = true);
    void renderProfileInventory(
        bool includeStash,
        bool inRaid,
        std::optional<AssetInstanceId> externalContainerId = std::nullopt);
    void renderProfileDragFeedback(
        bool includeStash,
        bool inRaid,
        std::optional<AssetInstanceId> externalContainerId);
    void renderProfileContextMenu(bool inRaid);
    const WeaponSupplyProjection &weaponSupply(bool includeStash);
    std::vector<std::string> weaponSupplyTooltipLines(
        AssetInstanceId weaponId, bool includeStash, bool inRaid);
    void renderFirstRaidHints();
    void renderFirstRaidHintCard(
        const std::vector<std::string> &lines, float x, float y, float width);
    void renderMedicalWheel();
    void renderDeveloperWeaponPanel();
    void renderDeveloperPerformanceOverlay();
    void refreshDeveloperPerformanceOverlay();
    void renderPlayerAvatar(Vec2 position, Vec2 bodySize, PlayerMotionFrame frame, bool playerAir);
    void renderFieldPlayerAir(Vec2 observer, bool foreground);
    void renderScavengerAvatar(
        Vec2 position,
        Vec2 bodySize,
        Vec2 facingDirection,
        bool moving,
        std::size_t animationFrame);
    void renderPlayerPreview(const SDL_FRect &bounds);
    void renderRaidScreen();
    void renderRaidUrbanWildlife(const Rect &visible, bool useVisibilityField = false);
    void renderRaidWorldForPresentation();
    void renderUnscopedRaidWorld();
    [[nodiscard]] bool ensureIndoorObservationTargets();
    [[nodiscard]] bool renderIndoorInformationLayer(const SDL_Rect &worldViewport, bool fieldPrepared = false);
    [[nodiscard]] Vec2 baseWorldCameraOffset() const noexcept;
    [[nodiscard]] float baseConstructionZoom() const noexcept;
    [[nodiscard]] Vec2 baseScreenToWorld(Vec2 screenPosition) const noexcept;
    void renderRaidTacticalMap();
    bool routeFieldIntelligenceTradeInput(const SDL_Event &);
    bool tryOpenFieldIntelligenceTrade();
    void closeFieldIntelligenceTrade(std::string_view feedback = {});
    void updateFieldIntelligenceTradeAfterWorld();
    void suppressRaidPanelControls(GameplayInput &);
    bool routeFireSupportInput(const SDL_Event &);
    void handleSquadDeployment(UiDeploymentControl);
    bool routeSquadDeploymentShortcut(const SDL_Event &);
    void renderSquadDeployment();
    bool squadOrdersAvailable() const;
    bool specialistCommandPanel() const;
    int squadActionAt(Vec2) const;
    std::string squadActionKey(int) const;
    void renderSquadOrders();
    void handleSquadOrder(int order);
    std::optional<RaidSquadRole> squadCommandRole_;
    std::size_t squadCargoIndex_{};
    std::string squadOrderFeedback_;
    void closeFireSupportOrders();
    void renderFireSupportWorld();
    void renderFireSupportOrders();
    void renderHospitalEscortWorld(const HospitalEscortView &);
    void renderHospitalEscortMap(const HospitalEscortView &, SDL_FRect chart, Vec2 worldSize);
    void renderFieldIntelligenceContact();
    void renderFieldIntelligenceTrade();
    void refreshFieldBarter();
    void drawFieldIntelligenceTradePanel(const RaidFieldTradeView &);
    [[nodiscard]] std::optional<RaidChalkContext> raidChalkContext() const;
    void syncRaidChalkRoutes();
    [[nodiscard]] bool routeRaidChalkEvent(const SDL_Event &event);
    void renderRaidChalkLines(const RaidChalkContext &context);
    void renderRaidChalkFooter(const RaidSpaceDefinitionId &space);
    void renderScreenPrimaryButton(
        const char *label);
    void renderBackground(bool drawOutdoorDetails = true, bool terrainOnly = false,
                          std::optional<Rect> worldView = std::nullopt, bool useVisibilityField = false);
    void renderRaidTerrainLighting(Rect visible, bool fieldPrepared = false);
    SDL_FRect worldLabelBounds(float x, float y, std::string_view label);
    void renderWorldLabel(float x, float y, std::string_view label);
    void renderExtractionPoint();
    void renderNightRendezvousWorld();
    void renderRaidCredentialDocuments();
    void renderRaidSpacePortal(bool useVisibilityField = false);
    void renderStorageCabinet();
    void renderBallisticBlockers(bool terrainOnly = false,
                                 std::optional<Rect> worldView = std::nullopt, bool useVisibilityField = false);
    void renderGroundItems();
    [[nodiscard]] bool useRaidVisibilityV6() const noexcept;
    [[nodiscard]] float raidTerrainBrightness() const;
    void prepareRaidVisibilityV6(Rect visible);
    void renderAlphaRaidLoot(bool visibilityPass = false);
    void renderFieldClueCache(const RaidLootSnapshot &, bool visibilityPass = false);
    void renderFieldClueCacheMap(SDL_FRect chart, Vec2 worldSize);
    void renderEnemyAttackTelegraphs();
    void renderEnemies();
    void renderPlayer(bool playerAir = true);
    void renderShotPresentations();
    void renderShotFeedbackPresentations();
    void renderMuzzleLighting(float ambient, std::span<const Rect> walls, const UiRaidVisibilityV6 *visibility);
    [[nodiscard]] Vec2 raidWorldCameraOffset() const noexcept;
    [[nodiscard]] Vec2 raidWorldScreenShakePixels() const noexcept;
    void renderAimCrosshair();
    void updateWeaponOpticPointerGate();
    [[nodiscard]] WeaponOpticMode visibleWeaponOptic() const noexcept;
    [[nodiscard]] const WeaponOpticViewProjection *visibleWeaponOpticView() const noexcept;
    [[nodiscard]] bool renderWeaponOpticWorld(const WeaponOpticViewProjection &,
        bool inBase, Vec2 aim);
    void renderRaidOpticActivity(const RaidVisibilityProjection *clip);
    void clearUnavailableOpticView();
    void renderCombatFeedback();
    void renderParticles();
    void renderRaidBloodAir();
    void renderInventoryPlacementPreview(
        const GridInventory &inventory,
        InventoryContainerId container,
        const InventoryGridLayout &layout);

    void renderInventoryPointerFeedback(
        InventoryContainerId container,
        const InventoryGridLayout &layout);

    void renderInventoryOverlay();
    void renderStashOverlay();
    void renderDebugText();

    void releaseRenderResources();
    void shutdown();
};
