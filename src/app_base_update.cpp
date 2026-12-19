#include "app.h"
#include "home_town_supply.h"
#include "app_view_support.h"
#include "app_inventory_layout.h"
#include "ui_field_canvas.h"
#include "ui_pixel_font.h"
#include "content_registry.h"
#include "developer_range_panel.h"
#include "frame_timing.h"
#include "profile_container_presentation.h"
#include "raid_tactical_map_presentation.h"
#include <fmt/core.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <utility>

using namespace raidline::view;

namespace {
constexpr float kBaseOperationNoticeLifetimeSeconds{9.0F};

std::optional<std::pair<EquipmentSlotKind, AssetInstanceId>>
firstEquippedWeapon(const ProfileState &profile) noexcept
{
    for (const EquipmentSlotKind slot : kWeaponEquipmentSlots)
    {
        if (const auto weapon = equippedAsset(profile, slot))
        {
            return std::pair{slot, *weapon};
        }
    }
    return std::nullopt;
}
} // namespace

void App::updateBase(float deltaTime)
{
    updateBaseOperationNotices(deltaTime);
    if (developerWeaponPanelBlocksGameplayThisFrame_)
    {
        pendingBaseClicks_.clear();
        pendingBaseRightClicks_.clear();
        pendingInventoryUiEvents_.clear();
        pendingProfileRightClicks_.clear();
        input_.suppressPrimaryPointerUntilRelease();
        return;
    }

    if (handleBaseDefenseControls()) return;
    if (updateBaseSiegeWarning(deltaTime)) return;

    if (baseConstructionPanelOpen_)
    {
        if (input_.wasActionJustPressed(GameAction::InventoryCancel))
        {
            if (cancelBaseFortificationUi())
            {
                pendingBaseClicks_.clear(); pendingBaseRightClicks_.clear();
                uiMessage_.clear(); input_.suppressPrimaryPointerUntilRelease(); return;
            }
            if (baseFacilityContextMenu_.has_value())
            {
                baseFacilityContextMenu_.reset();
                pendingBaseClicks_.clear();
                pendingBaseRightClicks_.clear();
                uiMessage_.clear();
                input_.suppressPrimaryPointerUntilRelease();
                return;
            }
            baseConstructionPanelOpen_ = false; resetBaseFinalDetailsUi();
            deactivateBaseBuildCamera();
            selectedBasePlacedAssetId_.reset();
            selectedBaseFixedFacility_.reset();
            pendingBaseClicks_.clear();
            pendingBaseRightClicks_.clear();
            uiMessage_ = "BASE BUILD PANEL CLOSED";
            input_.suppressPrimaryPointerUntilRelease();
            return;
        }
        if (updateBaseBuildCameraKeyboard(deltaTime))
        {
            baseFacilityContextMenu_.reset();
            fortificationBuildUi_.menu.reset();
        }
        updateBaseFortificationUi();
        if (!baseConstructionPanelOpen_)
        {
            pendingBaseClicks_.clear(); pendingBaseRightClicks_.clear(); return;
        }
        for (const BasePointerClick &click : pendingBaseClicks_)
        {
            if (baseFacilityContextMenu_.has_value())
                handleBaseFacilityContextMenuClick(click.position);
            else
                handleBaseConstructionPanelClick(click.position);
        }
        for (MousePosition position : pendingBaseRightClicks_)
            handleBaseConstructionRightClick(position);
        pendingBaseClicks_.clear();
        pendingBaseRightClicks_.clear();
        pendingInventoryUiEvents_.clear();
        pendingProfileRightClicks_.clear();
        input_.suppressPrimaryPointerUntilRelease();
        return;
    }

    if (baseFixedFacilityPlacementState_.has_value())
    {
        if (input_.wasActionJustPressed(GameAction::InventoryCancel))
        {
            const bool reopenPanel =
                baseFixedFacilityPlacementState_->returnToBuildPanel;
            baseFixedFacilityPlacementState_.reset();
            baseConstructionPanelOpen_ = reopenPanel;
            if (!reopenPanel)
                deactivateBaseBuildCamera();
            pendingBaseClicks_.clear();
            uiMessage_ = "BASE FACILITY PLACEMENT CANCELLED";
            input_.suppressPrimaryPointerUntilRelease();
            return;
        }
        static_cast<void>(updateBaseBuildCameraKeyboard(deltaTime));
        for (const BasePointerClick &click : pendingBaseClicks_)
        {
            const Vec2 worldPosition = baseScreenToWorld(
                {click.position.x, click.position.y});
            const BaseFacilityKind facility =
                baseFixedFacilityPlacementState_->facility;
            const bool installing =
                baseFixedFacilityPlacementState_->mode ==
                BaseFixedFacilityPlacementState::Mode::Install;
            const bool reopenPanel=baseFixedFacilityPlacementState_->returnToBuildPanel;
            const BaseWorldUiCommand command=installing?BaseWorldUiCommand{BaseUiInstallFacility{facility,worldPosition}}:
                BaseWorldUiCommand{BaseUiRepositionFacility{facility,worldPosition}};
            trackProfileUiResult<BaseFacilityLayoutReceipt>(gameFlow_.requestBaseWorldUiCommand(command,nextProfileTransactionId("base-core-facility-placement")),
                [this,installing,reopenPanel](const auto &receipt){
                    uiMessage_=receipt.succeeded?(installing?"BASE FACILITY INSTALLED":"BASE FACILITY REPOSITIONED"):receipt.message;
                    gameAudio_.play(receipt.succeeded?SoundEventId::InventoryMoveOrPlace:SoundEventId::UiDeny);
                    if(receipt.succeeded){baseFixedFacilityPlacementState_.reset();baseConstructionPanelOpen_=reopenPanel;
                        if(!reopenPanel)deactivateBaseBuildCamera();}
                });
            break;
        }
        pendingBaseClicks_.clear();
        input_.suppressPrimaryPointerUntilRelease();
        return;
    }

    if (basePlacementState_.has_value())
    {
        if (input_.wasActionJustPressed(GameAction::InventoryCancel))
        {
            const bool reopenPanel =
                basePlacementState_->returnToBuildPanel;
            basePlacementState_.reset();
            baseFixedFacilityPlacementState_.reset();
            baseConstructionPanelOpen_ = reopenPanel;
            if (!reopenPanel)
                deactivateBaseBuildCamera();
            pendingBaseClicks_.clear();
            pendingBaseRotate_ = false;
            uiMessage_ = "BASE FACILITY PLACEMENT CANCELLED";
            input_.suppressPrimaryPointerUntilRelease();
            return;
        }
        const AssetRecord *asset = gameSession_.profile().assets.find(
            basePlacementState_->assetId);
        if (asset == nullptr)
        {
            basePlacementState_.reset();
            deactivateBaseBuildCamera();
            pendingBaseClicks_.clear();
            pendingBaseRotate_ = false;
            uiMessage_ = "ASSET NO LONGER EXISTS";
            return;
        }
        static_cast<void>(updateBaseBuildCameraKeyboard(deltaTime));
        const ItemDefinition &definition = publishedContentRegistry().item(
            asset->definitionId);
        if (pendingBaseRotate_ && definition.canRotate)
        {
            basePlacementState_->orientation = rotatedClockwise(
                basePlacementState_->orientation);
        }
        pendingBaseRotate_ = false;
        for (const BasePointerClick &click : pendingBaseClicks_)
        {
            const Vec2 worldPosition = baseScreenToWorld(
                {click.position.x, click.position.y});
            const bool reposition = basePlacementState_->mode ==
                BasePlacementState::Mode::Reposition;
            const auto placement=*basePlacementState_;
            const BaseWorldUiCommand command=reposition?BaseWorldUiCommand{BaseUiRepositionAsset{placement.assetId,placement.orientation,worldPosition}}:
                BaseWorldUiCommand{BaseUiDropAsset{placement.assetId,placement.quantity,placement.orientation,worldPosition}};
            trackProfileUiResult<BaseGroundReceipt>(gameFlow_.requestBaseWorldUiCommand(command,nextProfileTransactionId("base-facility-placement")),
                [this,reposition,reopenPanel=placement.returnToBuildPanel](const auto &receipt){
                    uiMessage_=receipt.succeeded?(reposition?"BASE FACILITY REPOSITIONED":"BASE FACILITY PLACED"):receipt.message;
                    gameAudio_.play(receipt.succeeded?SoundEventId::InventoryMoveOrPlace:SoundEventId::UiDeny);
                    if(receipt.succeeded){basePlacementState_.reset();baseConstructionPanelOpen_=reopenPanel;
                        if(!reopenPanel)deactivateBaseBuildCamera();}
                });
            break;
        }
        pendingBaseClicks_.clear();
        input_.suppressPrimaryPointerUntilRelease();
        return;
    }

    const bool tacticalToggle = input_.wasActionJustPressed(
        GameAction::ToggleTacticalMap);
    const bool escapePressed = input_.wasActionJustPressed(
        GameAction::InventoryCancel);
    if (tacticalMapOpen_ && (tacticalToggle || escapePressed))
    {
        tacticalMapOpen_ = false;
        uiMessage_ = "HOME REGION MAP CLOSED";
    }
    else if (tacticalToggle &&
             !inventoryOverlayState_.isOpen() &&
             !gameFlow_.activeBaseFacility().has_value() &&
             !developerWeaponPanelOpen_)
    {
        tacticalMapOpen_ = true;
        uiMessage_ = "HOME REGION MAP OPEN - WORLD CONTINUES";
        input_.suppressPrimaryPointerUntilRelease();
    }

    const InventoryFrameInputDecision inventoryDecision =
        decideInventoryFrameInput(
            inventoryOverlayState_.isOpen(),
            !tacticalMapOpen_ &&
                input_.wasActionJustPressed(GameAction::ToggleInventory),
            escapePressed);

    if (inventoryDecision.controlAction == InventoryFrameControlAction::OpenInventory)
    {
        openedBaseGroundContainerId_.reset();
        gameFlow_.closeBaseFacility();
        resetBaseSupplyUi();
        resetBaseMedicalUi();
        resetBaseDormitoryUi();
        resetBaseAllocationUi();
        resetBaseDeploymentUi();
        lostRaidRecordsOpen_ = false;
        regionalOperationsOpen_ = false;
        resetRegionalOperationsUi();
        resetLostRecoveryUi();
        if (gameFlow_.baseWorld().canAccessStash())
        {
            inventoryOverlayState_.openContainerInventory();
            uiMessage_.clear();
        }
        else
        {
            inventoryOverlayState_.openPlayerInventory();
            if (fieldKitActive()) uiMessage_.clear();
            else uiMessage_ = "WAREHOUSE DISCONNECTED - RETURN TO BASE PARCEL";
        }
    }
    else if (inventoryDecision.controlAction == InventoryFrameControlAction::CloseInventory)
    {
        closeInventory();
    }
    else if (inventoryDecision.controlAction == InventoryFrameControlAction::CancelInteraction)
    {
        handleInventoryCancel();
    }

    syncFieldKitAccess();
    if (inventoryOverlayState_.isOpen())
    {
        if(browsingTown_>=0){
            auto walk=makeBaseGameplayInput();
            if(!windowHasInputFocus_ || gameFlow_.townSupplyTarget()!=browsingTown_ ||
               walk.moveLeft || walk.moveRight || walk.moveUp || walk.moveDown) {
                closeInventory();
                return;
            }
            const int unknown=townSupplyNextUnknown(gameSession_.profile().homeFounding.town.supply,browsingTown_);
            if (browsingTown_==kTownPoliceNote || browsingTown_==kTownPoliceGun) {
                const bool reading=unknown>=0 && !profileUiBusy() && !profileInventoryInteraction_.pointerGestureActive();
                gameAudio_.townSupply().setAction(reading ? (browsingTown_==kTownPoliceNote?0:4) : -1);
            }
            if(unknown>=0 && !profileUiBusy() && !profileInventoryInteraction_.pointerGestureActive()) {
                BaseInput reading{};
                gameFlow_.updateTownSupply(reading,deltaTime);
                const int next=townSupplyNextUnknown(gameSession_.profile().homeFounding.town.supply,browsingTown_);
                if (next!=unknown) profileItemLastPointer_.reset();
                if (next<0 || (next==unknown && gameFlow_.townSupplyProgress()==0.F))
                    gameAudio_.townSupply().setAction(-1);
            }
        }
        if (inventoryDecision.processUiEvents)
        {
            for (const InventoryUiEvent &event : pendingInventoryUiEvents_)
            {
                handleProfileInventoryUiEvent(event, false);
            }
            for (MousePosition position : pendingProfileRightClicks_)
            {
                handleProfileRightClick(position, false);
            }
        }
        pendingInventoryUiEvents_.clear();
        pendingProfileRightClicks_.clear();
        if (gameSession_.baseDefenseActive())
        {
            BaseInput inventoryInput = makeBaseGameplayInput();
            inventoryInput.inventoryOpen = true;
            inventoryInput.fireJustPressed = inventoryInput.firePressed = false;
            inventoryInput.interactJustPressed = inventoryInput.interactPressed = false;
            if(profileUiBusy())return;
            gameFlow_.updateBase(inventoryInput, deltaTime);
            syncFieldKitAccess();
            samplePlayerWeaponPose(inventoryInput, deltaTime);
            consumePresentationAudioEvents();
        }
        return;
    }

    if (gameFlow_.activeBaseFacility().has_value())
    {
        if (gameSession_.baseDefenseActive())
        {
            BaseInput modalInput;
            modalInput.inventoryOpen = true;
            if(profileUiBusy())return;
            gameFlow_.updateBase(modalInput, deltaTime);
            samplePlayerWeaponPose(modalInput, deltaTime);
            consumePresentationAudioEvents();
        }
        if (pendingDeploymentKey_) {
            const auto press = *pendingDeploymentKey_;
            pendingDeploymentKey_.reset();
            pendingDeploymentEvents_.clear();
            handleDeploymentBoardKey(press.key, false, press.index);
            return;
        }
        if (input_.wasActionJustPressed(GameAction::InventoryCancel))
        {
            if (gameFlow_.activeBaseFacility() == BaseFacilityKind::Supply && merchantServices_ && !weaponComponentsOpen_) {
                returnToMerchant();
                return;
            }
            if (gameFlow_.activeBaseFacility() == BaseFacilityKind::Medical && medicalUi_.doses.open) {
                medicalUi_.doses = {};
                medicalUi_.press.reset();
                pendingMedicalEvents_.clear();
                medicalFeedback_.clear();
                uiMessage_.clear();
                refreshBaseMedicalUi(true);
                return;
            }
            if (gameFlow_.activeBaseFacility() == BaseFacilityKind::Workshop && workshopUi_.expediteOpen) {
                if (workshopUi_.selectedMaterial) workshopUi_.selectedMaterial.reset();
                else workshopUi_.expediteOpen = false;
                workshopUi_.press.reset();
                pendingWorkshopEvents_.clear();
                workshopFeedback_.clear();
                uiMessage_.clear();
                refreshBaseWorkshopUi(true);
                return;
            }
            if (gameFlow_.activeBaseFacility() == BaseFacilityKind::Workshop && workshopUi_.salvageOpen) {
                if (workshopUi_.salvageConfirmation) workshopUi_.salvageConfirmation.reset();
                else {
                    workshopUi_.salvageOpen = false;
                    workshopUi_.selectedGun.reset();
                }
                workshopUi_.press.reset();
                pendingWorkshopEvents_.clear();
                workshopFeedback_.clear();
                refreshBaseWorkshopUi(true);
                return;
            }
            if (gameFlow_.activeBaseFacility() == BaseFacilityKind::RaidGate &&
                regionalOperationsOpen_)
            {
                regionalOperationsOpen_ = false;
                resetRegionalOperationsUi();
                resetBaseDeploymentUi();
                deploymentWarningArmed_ = false;
                input_.suppressPrimaryPointerUntilRelease();
                pendingBaseClicks_.clear();
                uiMessage_.clear();
                return;
            }
            if (gameFlow_.activeBaseFacility() == BaseFacilityKind::RaidGate &&
                lostRaidRecordsOpen_)
            {
                lostRaidRecordsOpen_ = false;
                resetLostRecoveryUi();
                resetBaseDeploymentUi();
                input_.suppressPrimaryPointerUntilRelease();
                pendingBaseClicks_.clear();
                uiMessage_.clear();
                return;
            }
            gameFlow_.closeBaseFacility();
            resetBaseSupplyUi();
            resetBaseMedicalUi();
            resetBaseWorkshopUi();
            resetBaseGeneratorUi();
            resetBaseDormitoryUi();
        resetBaseAllocationUi();
        resetBaseDeploymentUi();
            profileAssetSelection_.reset();
            pendingBaseClicks_.clear();
            deploymentWarningArmed_ = false;
            lostRaidRecordsOpen_ = false;
            regionalOperationsOpen_ = false;
            resetRegionalOperationsUi();
            resetLostRecoveryUi();
            uiMessage_.clear();
            return;
        }

        if (pendingBaseRotate_ && profileAssetSelection_.has_value())
        {
            profileAssetSelection_->orientation = rotatedClockwise(
                profileAssetSelection_->orientation);
        }
        updateRegionalOperationsUi();
        auto lostRecoveryEvents = std::move(pendingLostRecoveryEvents_);
        pendingLostRecoveryEvents_.clear();
        for (const auto &event : lostRecoveryEvents) handleLostRecoveryEvent(event);
        auto deploymentEvents = std::move(pendingDeploymentEvents_);
        pendingDeploymentEvents_.clear();
        for (const auto &event : deploymentEvents) handleBaseDeploymentEvent(event);
        auto allocationEvents = std::move(pendingAllocationEvents_);
        pendingAllocationEvents_.clear();
        for (const auto &event : allocationEvents) handleBaseAllocationEvent(event);
        // Move the queue: closing the panel may clear its member queue.
        auto supplyEvents = std::move(pendingSupplyEvents_);
        pendingSupplyEvents_.clear();
        for (const auto &event : supplyEvents) handleBaseSupplyEvent(event);
        auto workshopEvents = std::move(pendingWorkshopEvents_);
        pendingWorkshopEvents_.clear();
        for (const auto &event : workshopEvents) handleBaseWorkshopEvent(event);
        auto generatorEvents = std::move(pendingGeneratorEvents_);
        pendingGeneratorEvents_.clear();
        for (const auto &event : generatorEvents) handleBaseGeneratorEvent(event);
        auto dormitoryEvents = std::move(pendingDormitoryEvents_);
        pendingDormitoryEvents_.clear();
        for (const auto &event : dormitoryEvents) handleBaseDormitoryEvent(event);
        auto medicalEvents = std::move(pendingMedicalEvents_);
        pendingMedicalEvents_.clear(); pendingWorkshopEvents_.clear();
        for (const auto &event : medicalEvents) handleBaseMedicalEvent(event);
        for (const BasePointerClick &click : pendingBaseClicks_)
        {
            handleBasePointerClick(click);
        }
        pendingBaseClicks_.clear();
        return;
    }

    BaseInput input = makeBaseGameplayInput();
    input.freezeObservationDirection=tacticalMapOpen_ || !windowHasInputFocus_;
    if (tacticalMapOpen_)
    {
        input.movementSpeedMultiplier = 0.45F;
        input.sprint = false;
        input.fireJustPressed = false;
        input.firePressed = false;
        input.aimDownSights = false;
        input.weaponSlotJustPressed.reset();
        input.interactJustPressed = false;
        input.interactPressed = false;
    }
    // The shop owns F, while E still reaches any ground item underfoot.
    const bool supplyContext = gameFlow_.townSupplyContext();
    const bool supplyEdge = supplyContext && input_.supplyKeyEdge() &&
        !input.freezeObservationDirection && !input.inventoryOpen;
    if (!supplyEdge && input.interactJustPressed && !gameSession_.blocksInteractionForOptics(input, deltaTime))
    {
        if (const auto nearest = gameFlow_.nearestBaseGroundAsset())
        {
            const AssetRecord *asset = gameSession_.profile().assets.find(
                nearest->assetId);
            const bool isContainer = asset != nullptr &&
                !publishedContentRegistry().item(asset->definitionId)
                    .containerCompartments.empty();
            if (isContainer)
            {
                const BaseGroundPlan plan =
                    gameFlow_.queryBaseGroundContainerAccess(
                        nearest->assetId);
                if (plan.canCommit)
                {
                    openedBaseGroundContainerId_ = nearest->assetId;
                    inventoryOverlayState_.openContainerInventory();
                    uiMessage_ = "BASE GROUND CONTAINER OPENED";
                    input_.suppressPrimaryPointerUntilRelease();
                }
                else
                {
                    uiMessage_ = plan.message;
                    gameAudio_.play(SoundEventId::UiDeny);
                }
            }
            else
            {
                trackProfileUiResult<BaseGroundReceipt>(gameFlow_.requestBaseWorldUiCommand(BaseUiPickupAsset{nearest->assetId,false},
                    nextProfileTransactionId("base-ground-pickup")),[this](const auto &receipt){
                        uiMessage_=receipt.succeeded?"BASE GROUND ITEM PICKED UP":receipt.message;
                        gameAudio_.play(receipt.succeeded?SoundEventId::InventoryPickup:SoundEventId::UiDeny);
                    });
            }
            input.interactJustPressed = false;
            input.interactPressed = false;
        }
        else if(const auto corpse=gameSession_.nearbyBaseCorpse())
        {
            const auto inspection=gameSession_.queryBaseCorpseInspection(corpse->corpseId);
            uiMessage_=inspection.canCommit?"CORPSE EMPTY":inspection.message;
            input.interactJustPressed=input.interactPressed=false;
        }
    }
    if (supplyContext) {
        input.interactJustPressed = supplyEdge;
        input.interactPressed = !input.freezeObservationDirection && input_.supplyKeyHeld();
    }
    updatePlayerActionInput(input);
    input.freezeObservationDirection=input.freezeObservationDirection || medicalWheelOpen_ ||
        throwableWheelOpen_ || magazineWheelOpen_ || inventoryOverlayState_.isOpen();
    const auto actionMessageBefore=gameSession_.persistenceMessage();
    if(profileUiBusy())return;
    const auto previousSupply=gameSession_.profile().homeFounding.town.supply;
    const bool delivered=gameSession_.profile().homeFounding.town.returnedFood;
    const auto *oldRoom=gameFlow_.baseWorld().townRoom();
    const bool wasShop=oldRoom && oldRoom->id=="food";
    gameFlow_.updateBase(input, deltaTime);
    if (gameFlow_.baseWorld().townRoom()!=oldRoom) townFade_={};
    townFade_.tick(deltaTime);
    const int container=gameFlow_.townSupplyTarget();
    const bool unlocked=container==kTownPoliceGun && !previousSupply.opened[kTownPoliceGun] &&
        gameSession_.profile().homeFounding.town.supply.opened[kTownPoliceGun];
    if (gameFlow_.townRadioStep()==0) {
        radioPress_=radioIntent_=0;
        gameAudio_.survival().setPaused(false,true);
        gameAudio_.survival().play("radioIn");
        input_.suppressPrimaryPointerUntilRelease();
    }
    if((supplyEdge || unlocked) && fieldKit_ && !fieldKitLegacy_ && container>=0 && container!=6 &&
        !input.moveLeft && !input.moveRight && !input.moveUp && !input.moveDown &&
        gameFlow_.baseWorld().townRoom()==oldRoom && oldRoom &&
        !gameSession_.playerActionState().active() && !visibleWeaponOpticView() &&
        gameSession_.profile().homeFounding.town.supply.opened[container] &&
        (unlocked || gameFlow_.townSupplyProgress()>0 || gameSession_.profile().homeFounding.town.supply.known[container])) {
        browsingTown_=container;
        openedBaseGroundContainerId_.reset();
        inventoryOverlayState_.openPlayerInventory();
        input_.suppressPrimaryPointerUntilRelease();
        profileItemLastPointer_.reset();
        uiMessage_.clear();
    }
    auto notice = gameFlow_.takeTownNotice();
    updateTownSupplyPresentation(deltaTime, previousSupply, wasShop, delivered, supplyEdge && !notice.empty());
    if (!notice.empty()) uiMessage_=std::move(notice);
    samplePlayerWeaponPose(input, deltaTime);
    if((input.cycleFireModeJustPressed || !input.raidReloadIntents.empty() ||
        input.lightJustPressed || input.lightJustReleased || input.weaponSlotJustPressed) &&
       gameSession_.persistenceMessage()!=actionMessageBefore && !gameSession_.persistenceMessage().empty())
        uiMessage_=gameSession_.persistenceMessage();
    consumePresentationAudioEvents();
    const BaseWorld &baseWorld = gameFlow_.baseWorld();
    if (baseWorld.thrownIllumination().expiredLastAdvance() &&
        (uiMessage_.empty() || uiMessage_ == "ILLUMINATION THROWN"))
        uiMessage_ = "ILLUMINATION EXPIRED";
    for(unsigned pulse=0;pulse<baseWorld.noiseDecoy().pulsesLastUpdate();++pulse)
        gameAudio_.play(SoundEventId::NoiseDecoyPulse);
    if(baseWorld.grenadeExplodedLastUpdate())gameAudio_.play(SoundEventId::ImpactObstacle);
    if (baseWorld.shotFiredLastUpdate())
    {
        const auto tuning = gameSession_.developerWeaponTuning();
        const auto &acoustics = baseWorld.shotAcousticsLastUpdate();
        gameAudio_.play(
            weaponShotSound(tuning), acoustics.fireGain);
        gameAudio_.play(SoundEventId::WeaponFireTailOutdoor,
                        acoustics.outdoorTailGain);
    }
    for (const HitResult &hit : baseWorld.hitResultsLastUpdate())
    {
        if (hit.targetKind == HitTargetKind::Enemy)
        {
            gameAudio_.play(SoundEventId::ImpactEnemy);
            gameAudio_.play(hit.targetKilled ? SoundEventId::InfectedDeath : SoundEventId::InfectedHit);
        }
        else if (!wasShop || hit.obstacleId!=kTownSupplyDoorBlockerId)
            gameAudio_.play(hit.targetKind == HitTargetKind::Obstacle
                ? SoundEventId::ImpactObstacle : SoundEventId::ImpactGround);
    }
    if (gameFlow_.activeBaseFacility() == BaseFacilityKind::Storage)
    {
        gameFlow_.closeBaseFacility();
        openedBaseGroundContainerId_.reset();
        inventoryOverlayState_.openContainerInventory();
        uiMessage_.clear();
    }
}

void App::handleBasePointerClick(const BasePointerClick &click)
{
    const auto facility = gameFlow_.activeBaseFacility();
    if (!facility.has_value())
    {
        return;
    }

    if (*facility == BaseFacilityKind::RaidGate)
    {
        // Regional commands are owned by their native down/up adapter.
        if (regionalOperationsOpen_) return;
        // Lost-record commands are owned by their native down/up adapter.
        if (lostRaidRecordsOpen_) return;
        // Ordinary deployment input is owned by the native down/up queue.
        return;
    }

    // This conditionally available page has no inventory transactions.
    if (*facility == BaseFacilityKind::KitchenWater) return;

    // Allocation owns its native down/up queue; no down-only transaction route.
    if (*facility == BaseFacilityKind::Allocation) return;

    // These facilities own native down/up queues.
    if (*facility == BaseFacilityKind::Workshop || *facility == BaseFacilityKind::Generator) return;

    // Medical owns its down/up queue; the legacy down-only adapter must
    // never execute the same transaction through a second route.
    if (*facility == BaseFacilityKind::Medical) return;

    // Dormitory owns its native down/up queue; no legacy command adapter.
    if (*facility == BaseFacilityKind::Dormitory) return;

    if (*facility == BaseFacilityKind::Supply)
    {
        // Supply owns down/up gestures; legacy down-only callbacks cannot trade.
        return;
    }

    const ProfileState &profile = gameSession_.profile();
    for (EquipmentSlotKind slot : kProfileEquipmentSlots)
    {
        if (!contains(equipmentSlotRect(slot), click.position))
        {
            continue;
        }
        if (!profileAssetSelection_.has_value())
        {
            if (const auto equipped = equippedAsset(profile, slot))
            {
                const AssetRecord *asset = profile.assets.find(*equipped);
                profileAssetSelection_ = ProfileAssetSelection{
                    *equipped, 0, asset->orientation};
            }
            return;
        }
        if(submitInventoryUi(InventoryEquipCommand{profileAssetSelection_->instanceId,slot},
            nextProfileTransactionId("equip"),false,"EQUIPMENT UPDATED",SoundEventId::InventoryEquip))profileAssetSelection_.reset();
        return;
    }

    for (std::size_t actionIndex = 0; actionIndex < 5; ++actionIndex)
    {
        if (!contains(baseActionButton(actionIndex), click.position))
        {
            continue;
        }
        if (actionIndex == 3)
        {
            const auto weapon = firstEquippedWeapon(profile);
            if (!weapon.has_value())
            {
                uiMessage_ = "NO WEAPON EQUIPPED";
                return;
            }
            const AssetRecord *record = profile.assets.find(weapon->second);
            if (record->chamberedRound.has_value())
            {
                uiMessage_ = "WEAPON ALREADY CHAMBERED";
                return;
            }
            executeProfileContextAction(weapon->second,false);
            return;
        }
        if (!profileAssetSelection_.has_value())
        {
            uiMessage_ = "SELECT AN ASSET FIRST";
            return;
        }
        const AssetRecord *selected = profile.assets.find(
            profileAssetSelection_->instanceId);
        if (selected == nullptr)
        {
            profileAssetSelection_.reset();
            return;
        }
        const AssetInstanceId selectedId = selected->instanceId;
        if (actionIndex == 0)
        {
            const ItemDefinition &definition =
                publishedContentRegistry().item(selected->definitionId);
            if (definition.category != ItemCategory::Magazine ||
                !definition.magazineUse.has_value())
            {
                uiMessage_ = "SELECT A MAGAZINE TO FILL";
                return;
            }
            const AssetRecord *ammunition{};
            for (const AssetRecord *candidate : assetsInContainer(
                     profile,
                     ProfileContainerId::stash()))
            {
                if (publishedContentRegistry().ammunitionFitsMagazine(
                        candidate->definitionId, selected->definitionId))
                {
                    ammunition = candidate;
                    break;
                }
            }
            if (ammunition == nullptr)
            {
                uiMessage_ = "NO COMPATIBLE STASH AMMUNITION";
                return;
            }
            if(gameSession_.startAlphaLoadMagazine(ammunition->instanceId,selectedId,0)) {
                uiMessage_="MAGAZINE PACKING STARTED";closeInventory();
            } else uiMessage_="AMMUNITION CANNOT BE LOADED";
            return;
        }
        if (actionIndex == 1)
        {
            executeProfileContextAction(selectedId,false);
            return;
        }
        if (actionIndex == 2)
        {
            std::optional<AssetInstanceId> weapon;
            for (const EquipmentSlotKind slot : kWeaponEquipmentSlots)
            {
                const auto candidate = equippedAsset(profile, slot);
                if (candidate.has_value() && queryWeaponAmmo(
                        profile,
                        publishedContentRegistry(),
                        InstallMagazineCommand{*candidate, selected->instanceId})
                        .canCommit)
                {
                    weapon = candidate;
                    break;
                }
            }
            if (!weapon.has_value())
            {
                uiMessage_ = "NO COMPATIBLE EQUIPPED WEAPON";
                return;
            }
            if(gameSession_.startAlphaReload(*weapon,selectedId)) {
                uiMessage_="RELOAD STARTED (2 SEC)";profileAssetSelection_.reset();closeInventory();
            } else uiMessage_="MAGAZINE CANNOT BE INSTALLED";
            return;
        }

        executeProfileContextAction(selectedId,false);
        profileAssetSelection_.reset();
        return;
    }

    for (const ProfileGridView &view : profileGridViews(profile, true))
    {
        InventoryGridSize size{};
        try
        {
            size = profileContainerSize(
                profile,
                publishedContentRegistry(),
                view.container);
        }
        catch (...)
        {
            continue;
        }
        const SDL_FRect bounds{
            view.x,
            view.y,
            static_cast<float>(size.width) * view.cellSize,
            static_cast<float>(size.height) * view.cellSize};
        if (!contains(bounds, click.position))
        {
            continue;
        }
        const GridPosition cell{
            static_cast<int>((click.position.x - view.x) / view.cellSize),
            static_cast<int>((click.position.y - view.y) / view.cellSize)};
        if (!profileAssetSelection_.has_value())
        {
            const auto occupant = profileAssetAtCell(
                profile,
                publishedContentRegistry(),
                view.container,
                cell);
            if (occupant.has_value())
            {
                const AssetRecord *asset = profile.assets.find(*occupant);
                std::uint32_t quantity{};
                if (click.controlPressed != click.shiftPressed)
                {
                    quantity = click.controlPressed
                        ? 1U
                        : (asset->quantity + 1U) / 2U;
                }
                profileAssetSelection_ = ProfileAssetSelection{
                    *occupant,
                    quantity,
                    asset->orientation};
                uiMessage_ = quantity == 0
                    ? "ASSET SELECTED"
                    : fmt::format("LOCKED QUANTITY {}", quantity);
            }
            return;
        }

        if(submitInventoryUi(InventoryMoveCommand{profileAssetSelection_->instanceId,profileAssetSelection_->quantity,
            StoredAssetLocation{view.container,cell},profileAssetSelection_->orientation},nextProfileTransactionId("move"),
            false,"INVENTORY UPDATED",SoundEventId::InventoryMoveOrPlace))profileAssetSelection_.reset();
        return;
    }

    profileAssetSelection_.reset();
    uiMessage_.clear();
}

void App::updateBaseOperationNotices(float deltaTime)
{
    if (!std::isfinite(deltaTime) || deltaTime <= 0.0F)
        return;
    baseOperationNoticePulseSeconds_ += deltaTime;
    for (BaseOperationNotice &notice : baseOperationNotices_)
        notice.remainingSeconds = std::max(
            0.0F, notice.remainingSeconds - deltaTime);
    std::erase_if(
        baseOperationNotices_,
        [](const BaseOperationNotice &notice)
        {
            return notice.remainingSeconds <= 0.0F;
        });
}

void App::pushBaseOperationNotice(
    BaseOperationNoticeKind kind,
    BaseFacilityKind facility)
{
    const auto matching = std::find_if(
        baseOperationNotices_.begin(), baseOperationNotices_.end(),
        [&](const BaseOperationNotice &notice)
        {
            return notice.kind == kind && notice.facility == facility;
        });
    if (matching != baseOperationNotices_.end())
    {
        return;
    }
    if (baseOperationNotices_.size() >= 4U)
        baseOperationNotices_.erase(baseOperationNotices_.begin());
    baseOperationNotices_.push_back(BaseOperationNotice{
        kind, facility, kBaseOperationNoticeLifetimeSeconds});
}

bool App::hasBaseOperationNotice(BaseFacilityKind facility) const noexcept
{
    return std::any_of(
        baseOperationNotices_.begin(), baseOperationNotices_.end(),
        [&](const BaseOperationNotice &notice)
        {
            return notice.facility == facility;
        });
}
