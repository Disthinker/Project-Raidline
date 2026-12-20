#include "developer_test_range.h"
#include "game_session_event.h"
#include "app.h"
#include "vfx_town_survival.h"
#include "app_view_support.h"
#include "authored_player_sprite.h"
#include "content_registry.h"
#include "developer_range_panel.h"
#include "loadout_progression.h"
#include "profile_container_presentation.h"
#include "raid_tactical_map_presentation.h"
#include <algorithm>
#include <cmath>
#include <optional>
#include <variant>

using namespace raidline::view;

void App::update(float deltaTime)
{
    poseSampled_ = false;
    supplySimulated_=false;
    const auto oldState=gameFlow_.state();
    updateGame(deltaTime);
    if (oldState==GameFlowState::Base && gameFlow_.state()!=oldState)
    {
        gameAudio_.townSupply().clear();
        gameAudio_.survival().clear();
        if (survivalVfx_) survivalVfx_->clear();
        survivalCabinet_=-1;
    }
    // Inventory freezes simulation, not the sound of a committed transaction.
    const bool inventoryOnly=gameFlow_.state()==GameFlowState::Base &&
        (inventoryOverlayState_.isOpen() || gameFlow_.townRadioStep()>=0);
    const bool paused=(!supplySimulated_ && !inventoryOnly) || !windowHasInputFocus_ || pauseMenu_.isOpen();
    gameAudio_.survival().setPaused(paused,inventoryOnly);
    gameAudio_.townSupply().setPaused(paused,inventoryOnly);
    updateFieldKitMotion(deltaTime);
    if (!poseSampled_)
    {
        GameplayInput paused;
        paused.inventoryOpen = true;
        samplePlayerWeaponPose(paused, 0.0F);
    }
}

void App::samplePlayerWeaponPose(const GameplayInput &input, float deltaTime)
{
    poseSampled_ = true;
    const auto scene = gameFlow_.state();
    if (poseScene_ != scene)
    {
        playerDamageFeedbackRemaining_ = 0.F;
        lastIncomingDamageReducedByArmor_ = false;
        playerWeaponPose_ = {};
        playerWeaponDraw_ = {};
        poseScene_ = scene;
        muzzleVfx_.clear();
        decorativeSmoke_.clear();
        explosionSmoke_.clear();
        ignition_.clear();
        flare_.clear();
        fireBottle_.clear();
        hybridGroundFire_.clear();
        fieldPixelEffects_.clear();
        clearRaidEnvironment();
        clearRaidSmokePresentation();
        currentMuzzle_.reset();
        muzzleSpace_.clear();
        raidBloodVfx_.clear();
        raidVisibilityV6_.reset();
        searchBoxArt_.advance({},0.F);
    }
    if (scene == GameFlowState::Raid) {
        const auto &world = gameSession_.world();
        if (world.isAlphaRaidWorld() && world.raidSession().isActive()) {
            raidBloodVfx_.enterSpace(world.activeRaidSpaceId().value());
            searchBoxArt_.advance(world.activeRaidSpaceId().value(),deltaTime);
            // A portal can change spaces even on a zero-time update. Select
            // the destination now, but never replay the previous step's hits.
            if (deltaTime > 0.F) {
                raidBloodVfx_.advance(deltaTime);
                const auto &pending=gameSession_.profile().pendingRaid;
                const auto seed=pending ? pending->seed :
                    (gameSession_.developerLightingPreset()==DeveloperLightingPreset::FourEffects ? 11U : 0U);
                for (const auto &hit : world.hitResultsLastUpdate())
                    raidBloodVfx_.accept(hit,world.raidSpaceWorldSize(),world.weaponLightWalls(),seed);
            }
        }
    }
    if (scene == GameFlowState::Raid) advanceRaidSmokePresentation(deltaTime);
    if (scene == GameFlowState::Base || scene == GameFlowState::Raid)
    {
        if (playerWeaponLayer_.valid()) {
            playerWeaponPose_.update(gameSession_.authoredWeaponPoseInput(input), deltaTime);
            playerWeaponDraw_ = playerWeaponLayer_.compose(playerWeaponPose_.frame());
        }
        // Scene effects advance once, even when no held-item artwork is available.
        samplePlayerMuzzle(deltaTime);
        if (playerWeaponLayer_.valid() && deltaTime>0) sampleFieldFootfall(input,deltaTime);
    }
}

void App::updateGame(float deltaTime)
{
    if (gameFlow_.state() != GameFlowState::Raid || pauseMenu_.isOpen() ||
        !windowHasInputFocus_ || developerWeaponPanelOpen_ || developerRangePanelOpen_ ||
        raidSaveProtectionVisible())
        closeFieldIntelligenceTrade();
    if (fireSupportOrdersOpen_ &&
        (gameFlow_.state() != GameFlowState::Raid || pauseMenu_.isOpen() ||
         !windowHasInputFocus_ || developerWeaponPanelOpen_ || developerRangePanelOpen_ ||
         inventoryOverlayState_.isOpen() || tacticalMapOpen_ || raidSaveProtectionVisible()))
        closeFireSupportOrders();
    if (gameFlow_.townRadioStep()>=0) {
        updateTownRadio();
        return;
    }
    updateWeaponOpticPointerGate();
    uiClockSeconds_+=std::max(0.0F,deltaTime);
    deploymentConfirmConsumedThisFrame_ = false;
    updateInventoryUiPersistence(deltaTime);
    if(!failedHomeHintsProfileId_.empty() &&
       (failedHomeHintsProfileId_!=gameSession_.profile().profileId || !gameSession_.profileUiCommitPending())) {
        failedHomeHintsProfileId_.clear();failedProfileUiContinuation_={};
    }
    if(pendingInventoryBarrierAction_ || profileUiBusy()) {
        gameSession_.cancelPlayerControlIntent();
        gameSession_.cancelRaidFreightUnlock();
        gameSession_.cancelRaidFreightBreach();
        gameSession_.cancelRaidFuelExtraction();
        if (gameSession_.tacticalDeviceWheelOpen()) gameSession_.cancelWeaponLightInput();
        pendingBaseClicks_.clear();pendingBaseRightClicks_.clear();pendingInventoryUiEvents_.clear();
        if (deploymentBoardReady_) {
            pendingDeploymentKey_.reset();
            deploymentBoard_.cancelPointer();
        }
        if (deploymentUi_.confirmAfterInventorySave || deploymentBoardReady_) pendingDeploymentEvents_.clear();
        return;
    }
    if((gameFlow_.state()!=GameFlowState::Raid && gameFlow_.state()!=GameFlowState::Base) || pauseMenu_.isOpen() ||
       developerWeaponPanelOpen_ || developerRangePanelOpen_ || !windowHasInputFocus_)cancelMagazineWheel();
    if (gameSession_.tacticalDeviceWheelOpen() &&
        (gameFlow_.state() != GameFlowState::Raid || pauseMenu_.isOpen() || !windowHasInputFocus_ ||
         developerWeaponPanelOpen_ || developerRangePanelOpen_ || raidSaveProtectionVisible()))
        gameSession_.cancelWeaponLightInput();
    if (raidSaveProtectionVisible())
    {
        gameSession_.cancelRaidFreightUnlock();
        gameSession_.cancelRaidFreightBreach();
        gameSession_.cancelRaidFuelExtraction();
    }
    if(pauseMenu_.isOpen() || !windowHasInputFocus_ || developerWeaponPanelOpen_ || developerRangePanelOpen_ ||
       developerWeaponPanelBlocksGameplayThisFrame_ || medicalWheelOpen_ || throwableWheelOpen_ || magazineWheelOpen_ || selectedThrowable_ ||
       inventoryOverlayState_.isOpen() || tacticalMapOpen_ || baseConstructionPanelOpen_ ||
       basePlacementState_ || baseFixedFacilityPlacementState_ || gameFlow_.activeBaseFacility() ||
       baseSiegeWarningVisible() || baseDefenseResultVisible_ || gameSession_.baseDailySaveBlocked() || gameSession_.baseDefenseSaveBlocked())
    {
        gameSession_.cancelPlayerControlIntent();
        gameSession_.cancelRaidFreightUnlock();
        gameSession_.cancelRaidFreightBreach();
        gameSession_.cancelRaidFuelExtraction();
    }
    updateBasePresentation(deltaTime);
    if (gameFlow_.state() == GameFlowState::RaidResult &&
        (pauseMenu_.isOpen() || developerWeaponPanelOpen_ ||
         developerWeaponPanelBlocksGameplayThisFrame_ ||
         inventoryOverlayState_.isOpen() || !windowHasInputFocus_))
    {
        raidResultUi_.press.reset();
        pendingRaidResultEvents_.clear();
        raidResultConfirmRequested_ = false;
    }
    if (gameFlow_.state() != GameFlowState::Base ||
        gameFlow_.activeBaseFacility() != BaseFacilityKind::RaidGate || !regionalOperationsOpen_) {
        if (gameFlow_.state() != GameFlowState::Base ||
            gameFlow_.activeBaseFacility() != BaseFacilityKind::RaidGate) regionalOperationsOpen_ = false;
        if (regionalProjectionRevision_ || regionalUi_.press || regionalUi_.confirmationKey || !pendingRegionalEvents_.empty())
            resetRegionalOperationsUi();
    }
    if (pauseMenu_.isOpen() || developerWeaponPanelOpen_ || developerWeaponPanelBlocksGameplayThisFrame_ ||
        inventoryOverlayState_.isOpen() || !windowHasInputFocus_ || baseSiegeWarningVisible() ||
        siegeWarningBlocksGameplayThisFrame_ || gameSession_.baseDefenseSaveBlocked() ||
        gameSession_.baseDailySaveBlocked() || baseDefenseResultVisible_) {
        regionalUi_.press.reset();
        if (regionalUi_.confirmationKey) deploymentWarningArmed_ = false;
        regionalUi_.confirmationKey.reset();
        pendingRegionalEvents_.clear();
    }
    if (gameFlow_.state() != GameFlowState::Base ||
        gameFlow_.activeBaseFacility() != BaseFacilityKind::RaidGate ||
        !lostRaidRecordsOpen_ || regionalOperationsOpen_) {
        if (lostRecoveryProjectionRevision_ || lostRecoveryUi_.press ||
            lostRecoveryUi_.confirmationKey || !pendingLostRecoveryEvents_.empty())
            resetLostRecoveryUi();
    }
    if (pauseMenu_.isOpen() || developerWeaponPanelOpen_ || developerWeaponPanelBlocksGameplayThisFrame_ ||
        inventoryOverlayState_.isOpen() || !windowHasInputFocus_ || baseSiegeWarningVisible() ||
        siegeWarningBlocksGameplayThisFrame_ || gameSession_.baseDefenseSaveBlocked() ||
        gameSession_.baseDailySaveBlocked() || baseDefenseResultVisible_) {
        lostRecoveryUi_.press.reset();
        lostRecoveryUi_.confirmationKey.reset();
        pendingLostRecoveryEvents_.clear();
    }
    if (gameFlow_.state() != GameFlowState::Base ||
        gameFlow_.activeBaseFacility() != BaseFacilityKind::RaidGate ||
        regionalOperationsOpen_ || lostRaidRecordsOpen_) {
        if (deploymentProjectionRevision_ || deploymentUi_.press ||
            deploymentUi_.confirmationKey || !pendingDeploymentEvents_.empty())
            resetBaseDeploymentUi();
    }
    if (pauseMenu_.isOpen() || developerWeaponPanelOpen_ || developerWeaponPanelBlocksGameplayThisFrame_ ||
        inventoryOverlayState_.isOpen() || !windowHasInputFocus_ || baseSiegeWarningVisible() ||
        gameSession_.baseDefenseSaveBlocked() || gameSession_.baseDailySaveBlocked() || baseDefenseResultVisible_) {
        deploymentUi_.press.reset(); pendingDeploymentEvents_.clear();
        pendingDeploymentKey_.reset();
        deploymentBoard_.cancelPointer();
        if (deploymentUi_.confirmationKey) deploymentWarningArmed_ = false;
        deploymentUi_.confirmationKey.reset();
    }
    if (gameFlow_.state() != GameFlowState::Base || gameFlow_.activeBaseFacility() != BaseFacilityKind::Allocation) {
        if (allocationProjectionRevision_ || allocationUi_.press || !pendingAllocationEvents_.empty()) resetBaseAllocationUi();
    }
    if (pauseMenu_.isOpen() || developerWeaponPanelOpen_ || developerWeaponPanelBlocksGameplayThisFrame_ ||
        inventoryOverlayState_.isOpen() || !windowHasInputFocus_ || baseSiegeWarningVisible() ||
        gameSession_.baseDefenseSaveBlocked() || gameSession_.baseDailySaveBlocked() || baseDefenseResultVisible_) {
        allocationUi_.press.reset(); pendingAllocationEvents_.clear();
    }
    if (gameFlow_.state() != GameFlowState::Base || gameFlow_.activeBaseFacility() != BaseFacilityKind::Dormitory) {
        if (dormitoryProjectionRevision_ || dormitoryUi_.press || !pendingDormitoryEvents_.empty()) resetBaseDormitoryUi();
    }
    if (pauseMenu_.isOpen() || developerWeaponPanelOpen_ || inventoryOverlayState_.isOpen() || !windowHasInputFocus_) {
        dormitoryUi_.press.reset(); pendingDormitoryEvents_.clear();
    }
    if (gameFlow_.state() != GameFlowState::Base || gameFlow_.activeBaseFacility() != BaseFacilityKind::Workshop) {
        if (workshopProjectionRevision_ || workshopUi_.press || !pendingWorkshopEvents_.empty()) resetBaseWorkshopUi();
    }
    if (pauseMenu_.isOpen() || developerWeaponPanelOpen_ || inventoryOverlayState_.isOpen() || !windowHasInputFocus_) {
        workshopUi_.cancelInteraction(); pendingWorkshopEvents_.clear();
    }
    if (gameFlow_.state() != GameFlowState::Base || gameFlow_.activeBaseFacility() != BaseFacilityKind::Generator) {
        resetBaseGeneratorUi();
    } else if (pauseMenu_.isOpen() || developerWeaponPanelOpen_ || inventoryOverlayState_.isOpen() ||
        !windowHasInputFocus_ || baseSiegeWarningVisible() || baseDefenseResultVisible_ ||
        gameSession_.baseDefenseSaveBlocked() || gameSession_.baseDailySaveBlocked()) {
        generatorPress_.cancel();
        pendingGeneratorEvents_.clear();
    }

    if (gameFlow_.state() != GameFlowState::Base || gameFlow_.activeBaseFacility() != BaseFacilityKind::Medical) {
        if (medicalProjectionRevision_ || medicalUi_.press || !pendingMedicalEvents_.empty()) resetBaseMedicalUi();
    }
    if (pauseMenu_.isOpen() || developerWeaponPanelOpen_ || inventoryOverlayState_.isOpen() || !windowHasInputFocus_) {
        medicalUi_.press.reset(); pendingMedicalEvents_.clear(); workshopUi_.cancelInteraction(); pendingWorkshopEvents_.clear(); dormitoryUi_.press.reset(); pendingDormitoryEvents_.clear(); allocationUi_.press.reset(); pendingAllocationEvents_.clear();
    }
    if (pauseMenu_.isOpen() || developerWeaponPanelOpen_ || !windowHasInputFocus_ ||
        (!inventoryWeaponComponentsOpen_ && !weaponComponentsOpen_)) componentPress_.reset();
    if (gameFlow_.state() != GameFlowState::Base || gameFlow_.activeBaseFacility() != BaseFacilityKind::Supply)
    {
        if (supplyRowsRevision_ || supplyUi_.selection || supplyUi_.press || weaponComponentsOpen_ ||
            merchantProjection_ || merchantServices_) resetBaseSupplyUi();
    }
    if (pauseMenu_.isOpen() || developerWeaponPanelOpen_ || inventoryOverlayState_.isOpen() || !windowHasInputFocus_)
    {
        merchant_.cancelPointer();
        supplyUi_.press.reset(); pendingSupplyEvents_.clear();
    }
    if (profilePresentationProfileId_ != gameSession_.profile().profileId)
    {
        profilePresentation_ = {};
        profileHoverTab_ = -1;
        profileHoverSeconds_ = 0;
        fieldKitCarriedScroll_ = 0;
        fieldKitOpenProgress_ = 0.f;
        profilePresentationProfileId_ = gameSession_.profile().profileId;
    }
    updateProfilePresentationHover(deltaTime);
    updateProfileItemContext(deltaTime);
    if(pendingUiWindowSize_) {const auto index=*pendingUiWindowSize_;pendingUiWindowSize_.reset();applyUiWindowSize(index);}

    // Revoke the external view before processing queued clicks or stale drags.
    if (openedRaidSceneContainerId_ && !gameSession_.raidSceneContainerAvailable(*openedRaidSceneContainerId_))
    {
        closeInventory();
        pendingInventoryUiEvents_.clear();
        pendingProfileRightClicks_.clear();
        uiMessage_ = gameSession_.world().inOutdoorRaidSpace() ? "SCENE CONTAINER OUT OF RANGE" : "STORAGE ACCESS LOST";
    }
    if (!gameSession_.developerRangeActive())
    {
        if (!(lightingConsoleEnabled_ && gameFlow_.state() == GameFlowState::MainMenu))
            developerRangePanelOpen_ = false;
        if (savedRangeDeveloperSettings_)
        {
            developerInfiniteAmmoEnabled_ = (*savedRangeDeveloperSettings_)[0];
            developerMapFogEnabled_ = (*savedRangeDeveloperSettings_)[1];
            developerCrisisRevealEnabled_ = (*savedRangeDeveloperSettings_)[2];
            savedRangeDeveloperSettings_.reset();
        }
    }
    if (developerRangePanelOpen_) return;
    if (homeFoundingInputBlockedThisFrame_) return;
    syncAmbience();
    consumePresentationAudioEvents();
    if (gameFlow_.state() != GameFlowState::Base &&
        gameFlow_.state() != GameFlowState::Raid)
    {
        developerWeaponPanelOpen_ = false;
        developerWeaponPanelBlocksGameplayThisFrame_ = false;
    }
    if (gameFlow_.state() != GameFlowState::Base &&
        gameFlow_.state() != GameFlowState::Raid)
    {
        tacticalMapOpen_ = false;
    }
    if (gameFlow_.state() != GameFlowState::Base)
    {
        basePlacementState_.reset();
        baseFixedFacilityPlacementState_.reset();
        deactivateBaseBuildCamera();
    }
    if (gameFlow_.state() != GameFlowState::Raid)
    {
        developerCrisisRevealEnabled_ = false;
    }
    const bool escapePressed = input_.wasActionJustPressed(
        GameAction::InventoryCancel);
    const bool pauseEligible =
        gameFlow_.state() == GameFlowState::Base ||
        gameFlow_.state() == GameFlowState::Raid;
    if (pauseMenu_.isOpen())
    {
        gameSession_.cancelWeaponLightInput();
        gameSession_.cancelRaidCredentialInteraction();
        gameSession_.cancelRaidFuelExtraction();
        if (escapePressed)
        {
            static_cast<void>(pauseMenu_.handleEscape());
        }
        else if (pendingPauseMenuCommand_.has_value())
        {
            handlePauseMenuCommand(*pendingPauseMenuCommand_);
        }
        pendingPauseMenuCommand_.reset();
        input_.suppressPrimaryPointerUntilRelease();
        return;
    }
    const bool existingModalHandlesEscape =
        baseSiegeWarningVisible() || siegeWarningBlocksGameplayThisFrame_ ||
        baseDefenseResultVisible_ ||
        baseConstructionPanelOpen_ ||
        inventoryOverlayState_.isOpen() ||
        fieldIntelligenceTradeUi_.open || fireSupportUiBlocksGameplayThisFrame_ ||
        basePlacementState_.has_value() ||
        baseFixedFacilityPlacementState_.has_value() ||
        quickWheelOpen() || selectedThrowable_.has_value() ||
        tacticalMapOpen_ ||
        developerWeaponPanelBlocksGameplayThisFrame_ ||
        (gameFlow_.state() == GameFlowState::Base &&
         gameFlow_.activeBaseFacility().has_value());
    if (pauseEligible && escapePressed && !existingModalHandlesEscape)
    {
        gameSession_.cancelPlayerControlIntent();
        gameSession_.cancelRaidFreightUnlock();
        gameSession_.cancelRaidFreightBreach();
        pauseMenu_.open();
        gameSession_.cancelWeaponLightInput();
        gameSession_.cancelRaidCredentialInteraction();
        gameSession_.cancelRaidFuelExtraction();
        input_.suppressPrimaryPointerUntilRelease();
        return;
    }
    const bool screenConfirm =
        pendingScreenConfirm_ ||
        input_.wasActionJustPressed(
            GameAction::ScreenConfirm);
    pendingScreenConfirm_ = false;

    if (gameFlow_.state() == GameFlowState::MainMenu)
    {
        pendingInventoryUiEvents_.clear();
        if (settingsOpen_ && escapePressed)
        {
            settingsOpen_ = false;
            return;
        }
        if (pendingMainMenuCommand_.has_value())
        {
            handleMainMenuCommand(*pendingMainMenuCommand_);
        }
        else if (screenConfirm)
        {
            static_cast<void>(
                handleScreenConfirm());
        }
        return;
    }

    if (gameFlow_.state() == GameFlowState::Base)
    {
        if (screenConfirm && !baseSiegeWarningVisible() &&
            !siegeWarningBlocksGameplayThisFrame_ && !regionalOperationsOpen_ &&
            gameFlow_.activeBaseFacility() == BaseFacilityKind::RaidGate)
        {
            // Enter and a queued pointer release share one explicit intention.
            pendingDeploymentEvents_.clear();
            deploymentUi_.press.reset();
            pendingLostRecoveryEvents_.clear();
            lostRecoveryUi_.press.reset();
            lostRecoveryUi_.confirmationKey.reset();
            static_cast<void>(handleScreenConfirm());
            return;
        }
        updateBase(deltaTime);
        return;
    }

    if (gameFlow_.state() == GameFlowState::RaidResult)
    {
        pendingInventoryUiEvents_.clear();
        if (gameSession_.world().isAlphaRaidWorld())
        {
            updateRaidResultUi(deltaTime);
            return;
        }
        if (screenConfirm)
        {
            static_cast<void>(handleScreenConfirm());
        }
        return;
    }

    const bool tacticalToggle = !fieldIntelligenceTradeUi_.open &&
        !fireSupportUiBlocksGameplayThisFrame_ && input_.wasActionJustPressed(
        GameAction::ToggleTacticalMap);
    if (tacticalMapOpen_ && (tacticalToggle || escapePressed))
    {
        tacticalMapOpen_ = false;
        uiMessage_ = "TACTICAL MAP CLOSED";
    }
    else if (tacticalToggle &&
             gameSession_.world().raidSession().isActive() &&
             !inventoryOverlayState_.isOpen() &&
             !medicalWheelOpen_ &&
             !developerWeaponPanelOpen_)
    {
        tacticalMapOpen_ = true;
        uiMessage_ = "TACTICAL MAP OPEN - WORLD CONTINUES";
        input_.suppressPrimaryPointerUntilRelease();
    }

    if (tacticalToggle || escapePressed)
        syncRaidChalkRoutes();

    const bool raidAcceptsInventoryInput =
        gameSession_.world().raidSession().isActive();

    const InventoryFrameInputDecision inputDecision =
        decideInventoryFrameInput(
            inventoryOverlayState_.isOpen(),
            !developerWeaponPanelBlocksGameplayThisFrame_ &&
            !tacticalMapOpen_ && !fieldIntelligenceTradeUi_.open &&
            !fireSupportUiBlocksGameplayThisFrame_ && raidAcceptsInventoryInput &&
                input_.wasActionJustPressed(
                    GameAction::ToggleInventory),
            !developerWeaponPanelBlocksGameplayThisFrame_ && !fieldIntelligenceTradeUi_.open &&
            !fireSupportUiBlocksGameplayThisFrame_ && input_.wasActionJustPressed(
                GameAction::InventoryCancel));

    switch (inputDecision.controlAction)
    {
    case InventoryFrameControlAction::OpenInventory:
        inventoryOverlayState_.openPlayerInventory();
        if (fieldKitActive()) uiMessage_.clear();
        break;

    case InventoryFrameControlAction::CloseInventory:
        closeInventory();
        break;

    case InventoryFrameControlAction::CancelInteraction:
        handleInventoryCancel();
        break;

    case InventoryFrameControlAction::None:
        break;
    }

    if (inputDecision.controlAction !=
        InventoryFrameControlAction::None)
    {
        input_.suppressPrimaryPointerUntilRelease();
    }

    const bool alphaRaidInventory =
        inventoryOverlayState_.isOpen() &&
        gameSession_.world().isAlphaRaidWorld();

    if (inputDecision.processUiEvents && !alphaRaidInventory)
    {
        for (const InventoryUiEvent &event :
             pendingInventoryUiEvents_)
        {
            if (const auto *pointerEvent =
                    std::get_if<InventoryPointerEvent>(&event))
            {
                handleInventoryPointerEvent(*pointerEvent);
            }
            else if (const auto *quickTransferEvent =
                         std::get_if<InventoryQuickTransferEvent>(&event))
            {
                handleInventoryQuickTransferEvent(
                    *quickTransferEvent);
            }
            else if (std::holds_alternative<InventoryRotateEvent>(event))
            {
                handleInventoryRotateEvent();
            }
            else if (std::holds_alternative<InventoryPartialTransferEvent>(
                         event))
            {
                handleInventoryPartialTransferEvent(
                    std::get<InventoryPartialTransferEvent>(event));
            }
        }
    }

    if (alphaRaidInventory)
    {
        if (inputDecision.processUiEvents)
        {
            for (const InventoryUiEvent &event : pendingInventoryUiEvents_)
            {
                handleProfileInventoryUiEvent(event, true);
            }
            for (MousePosition position : pendingProfileRightClicks_)
            {
                handleProfileRightClick(position, true);
            }
        }
    }

    pendingInventoryUiEvents_.clear();
    pendingProfileRightClicks_.clear();

    GameplayInput gameplayInput{};

    // 背包打开时世界仍继续 update；保留移动/奔跑，屏蔽战斗、
    // 快捷动作、退出和世界交互输入。
    if (gameSession_.world().raidSession().isActive())
    {
        gameplayInput =
            makeGameplayInput();
    }

    gameplayInput.inventoryOpen = inventoryOverlayState_.isOpen();
    if (developerWeaponPanelBlocksGameplayThisFrame_)
    {
        gameplayInput = GameplayInput{};
        gameplayInput.aimWorldPosition =
            gameSession_.world().weaponAimWorldPosition();
        gameplayInput.aimMotionDelta = Vec2{};
    }
    if (inventoryOverlayState_.isOpen())
    {
        gameplayInput.fireJustPressed = false;
        gameplayInput.firePressed = false;
        gameplayInput.reloadJustPressed = false;
        gameplayInput.healJustPressed = false;
        gameplayInput.weaponSlotJustPressed.reset();
        gameplayInput.quitRaidJustPressed = false;
        gameplayInput.interactJustPressed = false;
        gameplayInput.interactPressed = false;
    }
    if (tacticalMapOpen_)
    {
        gameplayInput.movementSpeedMultiplier = 0.45F;
        gameplayInput.sprint = false;
        gameplayInput.fireJustPressed = false;
        gameplayInput.firePressed = false;
        gameplayInput.aimDownSights = false;
        gameplayInput.reloadJustPressed = false;
        gameplayInput.healJustPressed = false;
        gameplayInput.weaponSlotJustPressed.reset();
        gameplayInput.quitRaidJustPressed = false;
        gameplayInput.interactJustPressed = false;
        gameplayInput.interactPressed = false;
        gameplayInput.aimWorldPosition =
            gameSession_.world().weaponAimWorldPosition();
        gameplayInput.aimMotionDelta = Vec2{};
    }
    if (fieldIntelligenceTradeUi_.open || fireSupportUiBlocksGameplayThisFrame_)
        suppressRaidPanelControls(gameplayInput);
    else
        updatePlayerActionInput(gameplayInput);
    if (inputDecision.controlAction != InventoryFrameControlAction::None)
    {
        gameplayInput.quitRaidJustPressed = false;
    }
    const bool opticsBlocksInteraction = gameSession_.blocksInteractionForOptics(gameplayInput, deltaTime);
    const auto rendezvous = gameplayInput.interactJustPressed
        ? gameSession_.world().nightRendezvousView() : std::nullopt;
    const bool rendezvousUsesInteract = rendezvous && rendezvous->inRange && !rendezvous->secured &&
        (rendezvous->ready || (!rendezvous->inProgress && rendezvous->visible));
    const auto &raid = gameSession_.profile().pendingRaid;
    const bool escortUsesInteract = gameplayInput.interactJustPressed && raid && raid->rescue &&
        raid->rescue->escortStart && gameSession_.world().ordinarySurvivorRescueInteractionInRange();
    // The nearest lock need not own an explicit wheel focus. Check the
    // original lock during the hold, without transferring F to a new target.
    if (gameplayInput.interactPressed && !gameplayInput.interactJustPressed && useRaidVisibilityV6()) {
        if (const auto lock = gameSession_.raidFreightUnlock()) {
            const auto *asset = gameSession_.profile().assets.find(lock->containerAssetId);
            const auto *location = asset ? std::get_if<RaidSceneContainerAssetLocation>(&asset->location) : nullptr;
            prepareRaidVisibilityV6({raidWorldCameraOffset(), {kWindowWidth,kWindowHeight}});
            if (!location || !raidVisibilityV6_.visiblePoint(location->position))
                gameSession_.cancelRaidFreightUnlock();
        }
    }
    if (gameplayInput.interactJustPressed && !opticsBlocksInteraction && !rendezvousUsesInteract && !escortUsesInteract &&
        !inventoryOverlayState_.isOpen() && !tacticalMapOpen_ &&
        !medicalWheelOpen_ && !developerWeaponPanelOpen_ && !developerWeaponPanelBlocksGameplayThisFrame_ &&
        inputDecision.controlAction == InventoryFrameControlAction::None)
    {
        const bool searchVisible = selectRaidSearchTarget(0);
        if (!searchVisible && (gameSession_.nearbyRaidSceneContainer() || gameSession_.raidFreightUnlock()))
        {
            // Neither a hidden container nor an unrelated action may consume its gesture.
            gameplayInput.interactJustPressed = gameplayInput.interactPressed = false;
        }
        else if (const auto container = gameSession_.nearbyRaidSceneContainer())
        {
            openRaidSceneContainer(*container);
            gameplayInput.inventoryOpen = true;
            gameplayInput.interactJustPressed = gameplayInput.interactPressed = false;
            gameplayInput.fireJustPressed = gameplayInput.firePressed = false;
            gameplayInput.reloadJustPressed = gameplayInput.healJustPressed = false;
            gameplayInput.weaponSlotJustPressed.reset();
        }
        else if (gameSession_.raidFreightUnlock())
        {
            // The session consumes this gesture, including failed or interrupted holds.
        }
        else if (gameSession_.fieldClueCacheInRange())
        {
            static_cast<void>(gameSession_.searchFieldCache());
            uiMessage_ = gameSession_.persistenceMessage();
            gameplayInput.interactJustPressed = gameplayInput.interactPressed = false;
        }
        else if(const auto corpse=gameSession_.nearbyBaseCorpse())
        {
            const auto inspection=gameSession_.queryBaseCorpseInspection(corpse->corpseId);
            uiMessage_=inspection.canCommit?"CORPSE EMPTY":inspection.message;
            gameplayInput.interactJustPressed=gameplayInput.interactPressed=false;
        }
        else if (!gameSession_.world().raidSpacePortalInteractionInRange() &&
                 !gameSession_.world().ordinarySurvivorRescueInteractionInRange() &&
                 !gameSession_.canCallSignalExtraction() && gameSession_.canTakeFireSupportMagazine())
        {
            const auto receipt = gameSession_.takeFireSupportMagazine(nextProfileTransactionId("fire-support-magazine"));
            uiMessage_ = receipt.succeeded ? "TEAMMATE MAGAZINE TAKEN" : receipt.message;
            gameplayInput.interactJustPressed = gameplayInput.interactPressed = false;
        }
        else if (tryOpenFieldIntelligenceTrade())
        {
            if (fieldIntelligenceTradeUi_.open)
                suppressRaidPanelControls(gameplayInput);
            else
                gameplayInput.interactJustPressed = gameplayInput.interactPressed = false;
        }
    }
    const InventoryContainerInteractionDecision
        containerDecision =
            decideInventoryContainerInteraction(
                inventoryOverlayState_.isOpen(),
                inputDecision.controlAction !=
                    InventoryFrameControlAction::None,
                !gameSession_.world().isAlphaRaidWorld() &&
                    gameSession_.world().canInteractWithContainer(),
                gameplayInput.interactJustPressed && !opticsBlocksInteraction);

    if (containerDecision.openContainer)
    {
        if (gameSession_.world().searchStorageCabinet())
        {
            inventoryInteraction_.reset();
            inventoryOverlayState_.openContainerInventory();
        }
    }

    if (containerDecision.suppressGameplayInput &&
        !gameSession_.world().isAlphaRaidWorld())
    {
        gameplayInput = GameplayInput{};
    }

    gameplayInput.freezeObservationDirection = gameplayInput.freezeObservationDirection ||
        inventoryOverlayState_.isOpen() || tacticalMapOpen_ || quickWheelOpen() ||
        developerWeaponPanelOpen_ || developerWeaponPanelBlocksGameplayThisFrame_ || !windowHasInputFocus_;
    gameplayInput.nightRendezvousInteractionBlocked = gameplayInput.freezeObservationDirection ||
        fieldIntelligenceTradeUi_.open;
    const bool deviceWheelWasOpen = gameSession_.tacticalDeviceWheelOpen();
    const auto actionMessageBefore=gameSession_.persistenceMessage();
    if (lightingConsoleEnabled_ && (isDeveloperIgnitionPreset(gameSession_.developerLightingPreset()) ||
                                    isDeveloperLightEffectPreset(gameSession_.developerLightingPreset())))
        gameSession_.advanceDeveloperIgnition(deltaTime);
    gameFlow_.update(
        gameplayInput,
        deltaTime);
    samplePlayerWeaponPose(gameplayInput, deltaTime);
    if (openedRaidSceneContainerId_ && inventoryOverlayState_.isOpen() &&
        windowHasInputFocus_ && !pauseMenu_.isOpen())
    {
        const auto current = gameSession_.raidSearchCurrent();
        gameSession_.advanceRaidSearch(deltaTime);
        if (current != gameSession_.raidSearchCurrent())
        {
            profileItemLastPointer_.reset();
            fieldKitProjection_.ordinaryDrop.reset();
        }
    }
    else if (gameSession_.raidSearchFocus()) selectRaidSearchTarget(0);
    if (gameSession_.world().nightRendezvousSignaledLastUpdate())
        gameAudio_.play(SoundEventId::NoiseDecoyPulse);
    updateFieldIntelligenceTradeAfterWorld();
    if (fireSupportOrdersOpen_)
    {
        if (!squadOrdersAvailable() ||
            gameSession_.world().raidSession().state() != RaidSessionState::InRaid)
            closeFireSupportOrders();
    }
    syncRaidChalkRoutes();
    if (!deviceWheelWasOpen && gameSession_.tacticalDeviceWheelOpen()) {
        wheelPointerOffset_ = tacticalDeviceReleasePointer_ = pendingRelativeAimMotion_ = {};
        input_.suppressPrimaryPointerUntilRelease();
        cancelMagazineWheel();
    }
    if((gameplayInput.cycleFireModeJustPressed || !gameplayInput.raidReloadIntents.empty() ||
        gameplayInput.lightJustPressed || gameplayInput.lightJustReleased || gameplayInput.weaponSlotJustPressed) &&
       gameSession_.persistenceMessage()!=actionMessageBefore && !gameSession_.persistenceMessage().empty())
        uiMessage_=gameSession_.persistenceMessage();
    if (gameSession_.persistenceMessage() != actionMessageBefore &&
        (gameSession_.persistenceMessage() == "ROAD BREACH OPENED" ||
         gameSession_.persistenceMessage() == "ROAD BREACH REQUIRES WEDGES"))
        uiMessage_ = gameSession_.persistenceMessage();
    if (gameFlow_.state() == GameFlowState::RaidResult &&
        gameSession_.world().isAlphaRaidWorld())
    {
        resetRaidResultUi();
        refreshRaidResultUi(true);
    }
    if (const auto opened = gameSession_.takeOpenedRaidFreightCrate();
        opened && gameFlow_.state() == GameFlowState::Raid && windowHasInputFocus_ &&
        !inventoryOverlayState_.isOpen() && !tacticalMapOpen_ && !quickWheelOpen() &&
        !selectedThrowable_ && !raidSaveProtectionVisible() &&
        gameSession_.canOpenRaidSceneContainer(*opened))
        openRaidSceneContainer(*opened);
    if (openedRaidSceneContainerId_ && !gameSession_.raidSceneContainerAvailable(*openedRaidSceneContainerId_))
    {
        closeInventory();
        uiMessage_ = gameSession_.world().inOutdoorRaidSpace() ? "SCENE CONTAINER OUT OF RANGE" : "STORAGE ACCESS LOST";
    }
    if (gameFlow_.state() == GameFlowState::Base)
    {
        closeInventory();
        tacticalMapOpen_ = false;
        medicalWheelOpen_ = false;
        developerWeaponPanelOpen_ = false;
        uiMessage_ = "RETURNED FROM TEST RANGE | ORIGINAL PROFILE RESTORED";
        input_.suppressPrimaryPointerUntilRelease();
        return;
    }
    consumePresentationAudioEvents();
    if (gameSession_.world().thrownIllumination().expiredLastAdvance() &&
        (uiMessage_.empty() || uiMessage_ == "ILLUMINATION THROWN"))
        uiMessage_ = "ILLUMINATION EXPIRED";
    for (unsigned pulse=0; pulse<gameSession_.world().noiseDecoy().pulsesLastUpdate(); ++pulse)
        gameAudio_.play(SoundEventId::NoiseDecoyPulse);
    if(gameSession_.world().grenadeExplodedLastUpdate())
        gameAudio_.play(SoundEventId::ImpactObstacle); // Existing P0 placeholder, not a new explosion sample.

    if (gameSession_.world().shotFiredLastUpdate())
    {
        const auto tuning = gameSession_.developerWeaponTuning();
        const auto &acoustics = gameSession_.world().shotAcousticsLastUpdate();
        gameAudio_.play(
            weaponShotSound(tuning), acoustics.fireGain);
        gameAudio_.play(SoundEventId::WeaponFireTailOutdoor,
                        acoustics.outdoorTailGain);
    }
    for (const auto &shot : gameSession_.world().armedScavengerShotsLastUpdate())
    {
        const auto &player = gameSession_.world().player();
        const Vec2 listener{player.position().x + player.size() * 0.5F,
            player.position().y + player.size() * 0.5F};
        const float distance = std::hypot(shot.origin.x - listener.x, shot.origin.y - listener.y);
        const float gain = std::clamp(1.0F - distance / std::max(shot.noiseRadius, 1.0F), 0.0F, 0.85F);
        if (gain > 0.0F) gameAudio_.play(SoundEventId::WeaponPistolFire, gain);
    }
    for (const auto role : {RaidSquadRole::Fire, RaidSquadRole::Support, RaidSquadRole::Sniper})
    {
        const auto shot = gameSession_.world().squadShotLastUpdate(role);
        if (!shot) continue;
        const auto &player = gameSession_.world().player();
        const Vec2 listener{player.position().x + player.size() / 2.0F,
                            player.position().y + player.size() / 2.0F};
        const float distance = std::hypot(shot->origin.x - listener.x, shot->origin.y - listener.y);
        const float gain = std::clamp(1.0F - distance / std::max(kFireSupportRange, shot->noiseRadius), 0.0F, 0.7F);
        if (gain > 0.0F)
        {
            gameAudio_.play(role == RaidSquadRole::Support ? SoundEventId::WeaponPistolFire :
                SoundEventId::WeaponRifleFire, gain);
            if (gameSession_.world().inOutdoorRaidSpace())
                gameAudio_.play(SoundEventId::WeaponFireTailOutdoor, gain);
        }
    }
    for (const HitResult &hit : gameSession_.world().hitResultsLastUpdate())
    {
        switch (hit.targetKind)
        {
        case HitTargetKind::Enemy:
            gameAudio_.play(SoundEventId::ImpactEnemy);
            gameAudio_.play(
                hit.targetKilled
                    ? SoundEventId::InfectedDeath
                    : SoundEventId::InfectedHit);
            break;
        case HitTargetKind::Obstacle:
            gameAudio_.play(SoundEventId::ImpactObstacle);
            break;
        case HitTargetKind::Ground:
            gameAudio_.play(SoundEventId::ImpactGround);
            break;
        }
    }
    for (std::size_t index{};
         index < gameSession_.world().enemiesAlertedLastUpdate();
         ++index)
    {
        gameAudio_.play(SoundEventId::InfectedAlert);
    }

    playerDamageFeedbackRemaining_ = std::max(
        0.0F,
        playerDamageFeedbackRemaining_ - std::max(0.0F, deltaTime));
    if (gameSession_.lastIncomingDamage().has_value())
    {
        lastIncomingDamageReducedByArmor_ =
            gameSession_.lastIncomingDamage()->armorReducedDamage;
        playerDamageFeedbackRemaining_ = 0.28F;
        gameAudio_.play(
            gameSession_.lastIncomingDamage()->damageApplied >= 25
                ? SoundEventId::PlayerHurtHeavy
                : SoundEventId::PlayerHurtLight);
    }

    if ((!gameFlow_.isRaidScreen() ||
         gameSession_.world().raidSession().isTerminal()) &&
        inventoryOverlayState_.isOpen())
    {
        closeInventory();
    }
    if (!gameFlow_.isRaidScreen() ||
        gameSession_.world().raidSession().isTerminal())
    {
        developerWeaponPanelOpen_ = false;
    }
}

void App::syncAmbience()
{
    switch (gameFlow_.state())
    {
    case GameFlowState::Base:
        gameAudio_.setAmbience(SoundEventId::AmbienceBaseSafeLow);
        break;
    case GameFlowState::Raid:
        gameAudio_.setAmbience(SoundEventId::AmbienceRaidUrbanLow);
        break;
    case GameFlowState::MainMenu:
    case GameFlowState::RaidResult:
        gameAudio_.setAmbience(std::nullopt);
        break;
    }
}

void App::consumePresentationAudioEvents()
{
    for (const GameSessionPresentationEvent event :
         gameSession_.takePresentationEvents())
    {
        switch (event)
        {
        case GameSessionPresentationEvent::DefenseDecoyPulse:
            gameAudio_.play(SoundEventId::NoiseDecoyPulse);
            break;
        case GameSessionPresentationEvent::DefenseGrenadeExplosion:
            gameAudio_.play(SoundEventId::ImpactObstacle);
            break;
        case GameSessionPresentationEvent::PlayerHurtLight:
        case GameSessionPresentationEvent::PlayerHurtHeavy:
            gameAudio_.play(event == GameSessionPresentationEvent::PlayerHurtHeavy
                ? SoundEventId::PlayerHurtHeavy : SoundEventId::PlayerHurtLight);
            break;
        case GameSessionPresentationEvent::WeaponDryFire:
            gameAudio_.play(SoundEventId::WeaponDryFire);
            break;
        case GameSessionPresentationEvent::WeaponChambered:
            gameAudio_.play(SoundEventId::WeaponChamber);
            break;
        case GameSessionPresentationEvent::WeaponMagazineRemoved:
            gameAudio_.play(SoundEventId::WeaponMagazineOut);break;
        case GameSessionPresentationEvent::WeaponMagazineInserted:
            gameAudio_.play(SoundEventId::WeaponMagazineIn);break;
        case GameSessionPresentationEvent::ReloadStarted:
        case GameSessionPresentationEvent::ReloadCompleted:
            break;
        case GameSessionPresentationEvent::MagazineLoaded:
            gameAudio_.play(SoundEventId::InventoryMoveOrPlace);
            break;
        case GameSessionPresentationEvent::MagazineUnloaded:
            gameAudio_.play(SoundEventId::WeaponMagazineOut);
            break;
        case GameSessionPresentationEvent::MedicalStarted:
            gameAudio_.play(SoundEventId::MedicalStart);
            break;
        case GameSessionPresentationEvent::MedicalCompleted:
            gameAudio_.play(SoundEventId::MedicalComplete);
            break;
        case GameSessionPresentationEvent::MedicalInterrupted:
            gameAudio_.play(SoundEventId::MedicalInterrupt);
            break;
        case GameSessionPresentationEvent::WeaponEquipped:
            gameAudio_.play(SoundEventId::InventoryEquip);
            break;
        case GameSessionPresentationEvent::MalfunctionCleared:
            gameAudio_.play(SoundEventId::WeaponMalfunctionClear);
            break;
        case GameSessionPresentationEvent::LootPickedUp:
            gameAudio_.play(SoundEventId::InventoryPickup);
            break;
        case GameSessionPresentationEvent::RescueSecured:
            gameAudio_.play(SoundEventId::UiConfirm);
            break;
        case GameSessionPresentationEvent::BaseDormitoryUpgradeCompleted:
            pushBaseOperationNotice(
                BaseOperationNoticeKind::FacilityUpgrade,
                BaseFacilityKind::Dormitory);
            gameAudio_.play(SoundEventId::UiConfirm);
            break;
        case GameSessionPresentationEvent::BaseKitchenWaterUpgradeCompleted:
            pushBaseOperationNotice(
                BaseOperationNoticeKind::FacilityUpgrade,
                BaseFacilityKind::KitchenWater);
            gameAudio_.play(SoundEventId::UiConfirm);
            break;
        case GameSessionPresentationEvent::BaseWorkshopUpgradeCompleted:
            pushBaseOperationNotice(
                BaseOperationNoticeKind::FacilityUpgrade,
                BaseFacilityKind::Workshop);
            gameAudio_.play(SoundEventId::UiConfirm);
            break;
        case GameSessionPresentationEvent::BaseMedicalUpgradeCompleted:
            pushBaseOperationNotice(
                BaseOperationNoticeKind::FacilityUpgrade,
                BaseFacilityKind::Medical);
            gameAudio_.play(SoundEventId::UiConfirm);
            break;
        case GameSessionPresentationEvent::BaseManufacturingCompleted:
            pushBaseOperationNotice(
                BaseOperationNoticeKind::Manufacturing,
                BaseFacilityKind::Workshop);
            gameAudio_.play(SoundEventId::UiConfirm);
            break;
        case GameSessionPresentationEvent::BaseArmorRepairResearchCompleted:
            pushBaseOperationNotice(
                BaseOperationNoticeKind::ArmorRepairResearch,
                BaseFacilityKind::Workshop);
            gameAudio_.play(SoundEventId::UiConfirm);
            break;
        case GameSessionPresentationEvent::BaseResidentTreatmentCompleted:
            pushBaseOperationNotice(
                BaseOperationNoticeKind::ResidentTreatment,
                BaseFacilityKind::Medical);
            gameAudio_.play(SoundEventId::MedicalComplete);
            break;
        }
    }
}
