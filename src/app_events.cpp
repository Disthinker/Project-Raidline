#include "ui_base_defense_presentation.h"
#include "app.h"
#include "app_view_support.h"
#include "app_inventory_layout.h"
#include "authored_player_sprite.h"
#include "content_registry.h"
#include "developer_range_panel.h"
#include "profile_container_presentation.h"
#include "raid_tactical_map_presentation.h"
#include <algorithm>
#include <cmath>
#include <optional>
#include <string>

using namespace raidline::view;

namespace {
std::optional<InventoryPointerEvent>
toInventoryPointerEvent(
    const SDL_Event &event) noexcept
{
    if (event.type == SDL_EVENT_MOUSE_MOTION)
    {
        return InventoryPointerEvent{
            InventoryPointerEventType::Motion,
            MousePosition{
                event.motion.x,
                event.motion.y}};
    }

    if (event.type != SDL_EVENT_MOUSE_BUTTON_DOWN &&
        event.type != SDL_EVENT_MOUSE_BUTTON_UP)
    {
        return std::nullopt;
    }

    if (event.button.button != SDL_BUTTON_LEFT)
    {
        return std::nullopt;
    }

    return InventoryPointerEvent{
        event.type == SDL_EVENT_MOUSE_BUTTON_DOWN
            ? InventoryPointerEventType::LeftButtonDown
            : InventoryPointerEventType::LeftButtonUp,
        MousePosition{
            event.button.x,
            event.button.y}};
}

std::optional<InventoryUiEvent>
toInventoryUiEvent(
    const SDL_Event &event,
    bool controlPressed,
    bool shiftPressed,
    UiViewport viewport) noexcept
{
    if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat &&
        (event.key.scancode == SDL_SCANCODE_PAGEUP ||
         event.key.scancode == SDL_SCANCODE_PAGEDOWN))
    {
        float x{}, y{};
        SDL_GetMouseState(&x, &y);
        const auto p = viewport.toLogical({x, y});
        return InventoryNavigationEvent{
            {p.x, p.y},
            event.key.scancode == SDL_SCANCODE_PAGEUP ? -1 : 1,
            0,
            0};
    }
    if (event.type == SDL_EVENT_MOUSE_WHEEL)
    {
        const auto p =
            viewport.toLogical({event.wheel.mouse_x, event.wheel.mouse_y});
        const float direction =
            event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1.0F : 1.0F;
        const int rows =
            static_cast<int>(std::round(-event.wheel.y * direction));
        return InventoryNavigationEvent{
            {p.x, p.y},
            0,
            shiftPressed
                ? rows
                : static_cast<int>(std::round(-event.wheel.x * direction)),
            shiftPressed ? 0 : rows};
    }
    if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
        event.button.button == SDL_BUTTON_LEFT &&
        (controlPressed || shiftPressed))
    {
        return InventoryUiEvent{
            InventoryPartialTransferEvent{
                MousePosition{
                    event.button.x,
                    event.button.y},
                controlPressed,
                shiftPressed}};
    }

    const std::optional<InventoryPointerEvent> pointerEvent =
        toInventoryPointerEvent(event);

    if (pointerEvent.has_value())
    {
        return InventoryUiEvent{*pointerEvent};
    }

    if (event.type == SDL_EVENT_KEY_DOWN &&
        event.key.scancode == SDL_SCANCODE_R &&
        !event.key.repeat)
    {
        return InventoryUiEvent{
            InventoryRotateEvent{}};
    }

    if (event.type == SDL_EVENT_KEY_DOWN &&
        event.key.scancode == SDL_SCANCODE_F &&
        !event.key.repeat)
    {
        float pointerX{};
        float pointerY{};
        static_cast<void>(
            SDL_GetMouseState(
                &pointerX,
                &pointerY));
        const auto logical=viewport.toLogical({pointerX,pointerY});
        pointerX=logical.x; pointerY=logical.y;

        return InventoryUiEvent{
            InventoryQuickTransferEvent{
                MousePosition{
                    pointerX,
                    pointerY}}};
    }

    if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
        event.button.button == SDL_BUTTON_RIGHT &&
        controlPressed)
    {
        return InventoryUiEvent{
            InventoryQuickTransferEvent{
                MousePosition{
                    event.button.x,
                    event.button.y}}};
    }

    return std::nullopt;
}
} // namespace

// Process SDL events, set running_ to false if quit event is received
bool App::queueDeploymentKey(const SDL_Event &event)
{
    if (!deploymentBoardReady_ || event.type != SDL_EVENT_KEY_DOWN || deploymentUi_.squadOpen ||
        !deploymentInputAllowed()) return false;
    using Key = UiDeploymentBoard::Key;
    const auto code = event.key.scancode;
    DeploymentKeyPress press{};
    switch (code) {
    case SDL_SCANCODE_RETURN: case SDL_SCANCODE_KP_ENTER: press.key = Key::Accept; break;
    case SDL_SCANCODE_ESCAPE: press.key = Key::Back; break;
    case SDL_SCANCODE_LEFT: press.key = Key::Previous; break;
    case SDL_SCANCODE_RIGHT: press.key = Key::Next; break;
    case SDL_SCANCODE_UP: press.key = Key::FocusPrevious; break;
    case SDL_SCANCODE_DOWN: press.key = Key::FocusNext; break;
    case SDL_SCANCODE_B: press.key = Key::Brief; break;
    case SDL_SCANCODE_M: press.key = Key::Travel; break;
    default:
        if (code < SDL_SCANCODE_1 || code > SDL_SCANCODE_0) return false;
        press = {Key::MapIndex, static_cast<std::size_t>(code - SDL_SCANCODE_1)};
        break;
    }
    // A repeat or a second binding in this frame must never confirm the next page.
    if (!event.key.repeat && !pendingDeploymentKey_) pendingDeploymentKey_ = press;
    return true;
}

void App::processEvents()
{
    syncRaidChalkRoutes();
    syncBaseSiegeWarningUi();
    pendingSiegeWarningAction_.reset();
    pendingLostRecoveryEvents_.clear();
    pendingRegionalEvents_.clear();
    pendingDeploymentEvents_.clear();
    pendingDeploymentKey_.reset();
    siegeWarningBlocksGameplayThisFrame_ = baseSiegeWarningVisible();
    pendingInventoryUiEvents_.clear();
    pendingProfileRightClicks_.clear();
    pendingBaseClicks_.clear();
    pendingSupplyEvents_.clear();
    pendingAllocationEvents_.clear();
    pendingMedicalEvents_.clear(); pendingWorkshopEvents_.clear(); pendingDormitoryEvents_.clear();
    pendingGeneratorEvents_.clear();
    pendingBaseRightClicks_.clear();
    pendingBaseRotate_ = false;
    pendingMainMenuCommand_.reset();
    pendingPauseMenuCommand_.reset();
    finalDiscreteSubmitted_ = false;
    pendingScreenConfirm_ = false;
    pendingRaidResultEvents_.clear();
    raidResultConfirmRequested_ = false;
    raidResultInputCancelledThisFrame_ = false;
    fieldIntelligenceTradeUi_.interactRequested = false;
    fireSupportUiBlocksGameplayThisFrame_ = fireSupportOrdersOpen_;
    fireSupportTreatmentStartedThisFrame_ = false;
    homeFoundingInputBlockedThisFrame_ = homeFoundingPrompt_.has_value();
    developerWeaponPanelBlocksGameplayThisFrame_ =
        developerWeaponPanelOpen_;

    SDL_Event event;
    while (SDL_PollEvent(&event))
    {
        if (!windowHasInputFocus_ &&
            (event.type == SDL_EVENT_KEY_DOWN || event.type == SDL_EVENT_MOUSE_BUTTON_DOWN))
            continue;
        const auto viewport=windowUiViewport();
        if(event.type==SDL_EVENT_MOUSE_MOTION) {
            const auto point=viewport.toLogical({event.motion.x,event.motion.y});
            event.motion.x=point.x; event.motion.y=point.y;
            event.motion.xrel/=viewport.scale; event.motion.yrel/=viewport.scale;
            uiPointerInside_=true;
        } else if(event.type==SDL_EVENT_MOUSE_BUTTON_DOWN || event.type==SDL_EVENT_MOUSE_BUTTON_UP) {
            if (windowHasInputFocus_) uiPointerInside_=true;
            const auto point=viewport.toLogical({event.button.x,event.button.y});
            event.button.x=point.x; event.button.y=point.y;
            if(event.button.button==SDL_BUTTON_LEFT) uiPointerPressed_=event.type==SDL_EVENT_MOUSE_BUTTON_DOWN;
        }
        if (gameFlow_.townRadioStep()>=0 && routeTownRadio(event)) continue;
        if(event.type==SDL_EVENT_WINDOW_MOUSE_LEAVE || event.type==SDL_EVENT_WINDOW_FOCUS_LOST) {
            uiPointerInside_=false; uiPointerPressed_=false; uiHoveredButton_=-1;
        }
        if (event.type == SDL_EVENT_WINDOW_DISPLAY_CHANGED && window_) {
            const auto *mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(window_));
            fieldKitRefreshHz_ = mode ? mode->refresh_rate : 0.f;
        }
        if(event.type==SDL_EVENT_WINDOW_MOUSE_ENTER) uiPointerInside_=true;
        if (event.type == SDL_EVENT_WINDOW_MOUSE_LEAVE ||
            event.type == SDL_EVENT_WINDOW_FOCUS_LOST ||
            event.type == SDL_EVENT_WINDOW_RESIZED ||
            event.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED) {
            merchant_.cancelPointer();
            pendingSupplyEvents_.clear();
            raidChalkRoutes_.endStroke();
            raidChalkPress_.cancel();
            fieldIntelligenceTradeUi_.press.cancel();
            fireSupportPress_.cancel();
            fieldIntelligenceTradeUi_.pendingRow.reset();
            itemDetailsInteraction_ = {}; deviceBatteryDrag_.reset();
            raidResultUi_.press.reset();
            pendingRaidResultEvents_.clear();
            raidResultConfirmRequested_ = false;
            raidResultInputCancelledThisFrame_ = true;
            regionalUi_.press.reset();
            if (regionalUi_.confirmationKey) deploymentWarningArmed_ = false;
            regionalUi_.confirmationKey.reset();
            pendingRegionalEvents_.clear();
            lostRecoveryUi_.press.reset();
            lostRecoveryUi_.confirmationKey.reset();
            pendingLostRecoveryEvents_.clear();
            deploymentUi_.press.reset();
            deploymentBoard_.cancelPointer();
            pendingDeploymentKey_.reset();
            pendingDeploymentEvents_.clear();
            deploymentUi_.confirmAfterInventorySave = false;
            if (deploymentUi_.confirmationKey) deploymentWarningArmed_ = false;
            deploymentUi_.confirmationKey.reset();
        }
        if (routeNeeds(event)) {
            input_.releaseForUi(event);
            continue;
        }
        if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat && windowHasInputFocus_ &&
            fieldKit_ && (fieldKitPageOpen() || raidFieldKitOpen()) && !pauseMenu_.isOpen() && !profileDetailsAsset_ &&
            !profileContextMenu_ && !inventoryWeaponComponentsOpen_ && !uiPointerPressed_ &&
            !profileInventoryInteraction_.pointerGestureActive() && pendingInventoryUiEvents_.empty() &&
            (event.key.scancode == SDL_SCANCODE_F2 || event.key.scancode == SDL_SCANCODE_F3)) {
            if (event.key.scancode == SDL_SCANCODE_F2) {
                fieldKitLegacy_ = !fieldKitLegacy_;
                fieldKitWasOpen_ = false;
                profilePresentation_.chestScroll = 0;
                clearProfileItemContext();
            } else fieldKitReducedMotion_ = !fieldKitReducedMotion_;
            continue;
        }
        if (routeSquadDeploymentShortcut(event)) {
            deploymentBoard_.cancelPointer();
            pendingDeploymentKey_.reset();
            continue;
        }
        if (queueDeploymentKey(event)) continue;
        // Dispatch in the same queue as clicks so a digit or Return is applied to
        // the right dialog. Tab and Escape must not also open a game overlay.
        if ((event.type == SDL_EVENT_KEY_DOWN || event.type == SDL_EVENT_KEY_UP) &&
            merchantReady_ && !merchantServices_ &&
            gameFlow_.state() == GameFlowState::Base && gameFlow_.activeBaseFacility() == BaseFacilityKind::Supply &&
            !weaponComponentsOpen_ && !inventoryOverlayState_.isOpen() && !pauseMenu_.isOpen() &&
            !baseSiegeWarningVisible() && !developerWeaponPanelOpen_ && windowHasInputFocus_) {
            if (event.type == SDL_EVENT_KEY_UP) {
                input_.releaseForUi(event);
                continue;
            }
            if (!pendingInventoryBarrierAction_ && !profileUiBusy()) {
                const auto code = SDL_GetKeyFromScancode(event.key.scancode, SDL_KMOD_NONE, false);
                const bool shift = (event.key.mod & SDL_KMOD_SHIFT) != 0;
                pendingSupplyEvents_.push_back({UiBaseSupplyEventKind::Key, {}, 0,
                    code == SDLK_UNKNOWN ? event.key.key : code, event.key.repeat, shift});
            }
            continue;
        }
        if (handleGunPresetEvent(event)) continue;
        input_.handleEvent(event);
        if ((event.type == SDL_EVENT_MOUSE_BUTTON_DOWN ||
             event.type == SDL_EVENT_MOUSE_BUTTON_UP) &&
            event.button.button == SDL_BUTTON_RIGHT &&
            (event.type == SDL_EVENT_MOUSE_BUTTON_UP || !tacticalMapOpen_))
            raidChalkAimBlockedUntilRelease_ = false;
        if (gameSession_.tacticalDeviceWheelOpen()) {
            if (event.type == SDL_EVENT_KEY_UP && event.key.scancode == SDL_SCANCODE_U)
                tacticalDeviceReleasePointer_ = wheelPointerOffset_;
            if (event.type == SDL_EVENT_MOUSE_WHEEL || event.type == SDL_EVENT_MOUSE_BUTTON_DOWN ||
                event.type == SDL_EVENT_MOUSE_BUTTON_UP) continue;
        }
        if (event.type == SDL_EVENT_WINDOW_MOUSE_LEAVE) {
            allocationUi_.press.reset(); pendingAllocationEvents_.clear();
            generatorPress_.cancel();
            pendingGeneratorEvents_.clear();
        }
        if (event.type == SDL_EVENT_WINDOW_RESIZED || event.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED) {
            medicalUi_.press.reset(); pendingMedicalEvents_.clear(); workshopUi_.cancelInteraction(); pendingWorkshopEvents_.clear(); dormitoryUi_.press.reset(); pendingDormitoryEvents_.clear(); allocationUi_.press.reset(); pendingAllocationEvents_.clear();
            generatorPress_.cancel();
            pendingGeneratorEvents_.clear();
        }
        if((medicalWheelOpen_ || throwableWheelOpen_ || magazineWheelOpen_) && event.type==SDL_EVENT_MOUSE_WHEEL) {
            const auto count=medicalWheelOpen_?medicalWheelOptions_.size():magazineWheelOpen_?magazineWheelOptions_.size():throwableWheelOptions_.size();
            const int pages=static_cast<int>(std::max<std::size_t>(1,(count+7)/8));
            const float direction=event.wheel.direction==SDL_MOUSEWHEEL_FLIPPED?-1.0F:1.0F;
            const int delta=event.wheel.y*direction>0?-1:event.wheel.y*direction<0?1:0;
            quickWheelPage_=static_cast<std::size_t>(std::clamp(static_cast<int>(quickWheelPage_)+delta,0,pages-1));
            const auto selected=quickWheelPage_*8+quickWheelSector(wheelPointerOffset_).value_or(0);
            if(medicalWheelOpen_)medicalWheelSelectedIndex_=selected;else if(magazineWheelOpen_)magazineWheelSelectedIndex_=selected;else throwableWheelSelected_=selected;
            continue;
        }

        if (event.type == SDL_EVENT_WINDOW_FOCUS_GAINED)
        {
            windowHasInputFocus_ = true;
        }
        if (event.type == SDL_EVENT_WINDOW_MOUSE_LEAVE ||
            event.type == SDL_EVENT_WINDOW_FOCUS_LOST)
        {
            if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST)
            {
                gameSession_.cancelPlayerControlIntent();
                gameSession_.cancelRaidFreightUnlock();
                gameSession_.focusRaidSearch(0);
                gameSession_.cancelRaidFreightBreach();
                gameSession_.cancelRaidFuelExtraction();
                closeFieldIntelligenceTrade();
                closeFireSupportOrders();
                windowHasInputFocus_ = false;
                if (lightingConsoleEnabled_ && gameSession_.developerLightingPreset())
                    developerRangePanelOpen_ = false;
                homeFoundingPrompt_.reset();
                static_cast<void>(
                    SDL_SetWindowRelativeMouseMode(window_, false));
                relativeMouseModeActive_ = false;wheelPointerCaptureActive_=false;wheelPointerOffset_={};quickWheelPage_=0;
                pendingRelativeAimMotion_ = Vec2{};
                static_cast<void>(SDL_ShowCursor());
                systemCursorHidden_ = false;
            }
            supplyUi_.press.reset();
            generatorPress_.cancel();
            pendingGeneratorEvents_.clear();
            medicalUi_.press.reset(); pendingMedicalEvents_.clear(); workshopUi_.cancelInteraction(); pendingWorkshopEvents_.clear(); dormitoryUi_.press.reset(); pendingDormitoryEvents_.clear(); allocationUi_.press.reset(); pendingAllocationEvents_.clear();
            componentPress_.reset(); componentHover_.reset(); componentHoverPlan_.reset();
            if (inventoryWeaponComponentsOpen_) pendingInventoryUiEvents_.clear();
            pendingSupplyEvents_.clear();
            inventoryInteraction_.cancelPointerGesture();
            profileInventoryInteraction_.cancelPointerGesture();
            clearProfileItemContext();
            medicalWheelOpen_ = false;
            medicalWheelOptions_.clear();
            cancelMagazineWheel();
            gameSession_.cancelWeaponLightInput();
            developerWeaponPanelOpen_ = false;
            developerWeaponPanelBlocksGameplayThisFrame_ = true;
            baseConstructionPanelOpen_ = false; resetBaseFinalDetailsUi();
            baseFacilityContextMenu_.reset();
            basePlacementState_.reset();
            baseFixedFacilityPlacementState_.reset();
            deactivateBaseBuildCamera();
            if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST &&
                (gameFlow_.state() == GameFlowState::Base ||
                 gameFlow_.state() == GameFlowState::Raid))
            {
                pauseMenu_.open();
            }
        }

        if (event.type == SDL_EVENT_MOUSE_MOTION)
        {
            Vec2 motion{event.motion.xrel, event.motion.yrel};
            if (quickWheelOpen())
            {
                wheelPointerOffset_=moveQuickWheelPointer(wheelPointerOffset_,motion);
            }
            else if (relativeMouseModeActive_)
            {
                pendingRelativeAimMotion_.x += motion.x;
                pendingRelativeAimMotion_.y += motion.y;
            }
            else
            {
                const std::optional<Vec2> previousPointer =
                    pointerWorldPosition_;
                pointerWorldPosition_ = Vec2{
                    event.motion.x,
                    event.motion.y};
                if (previousPointer.has_value())
                {
                    motion = Vec2{
                        pointerWorldPosition_->x - previousPointer->x,
                        pointerWorldPosition_->y - previousPointer->y};
                }
            }
            if (gameFlow_.state() == GameFlowState::Base &&
                (baseConstructionPanelOpen_ ||
                 basePlacementState_.has_value() ||
                 baseFixedFacilityPlacementState_.has_value()) &&
                baseBuildCamera_.updatePointer(
                    {event.motion.x, event.motion.y},
                    baseConstructionZoom(),
                    gameFlow_.baseWorld().worldSize(),
                    baseBuildViewportWorldSize()))
            {
                baseFacilityContextMenu_.reset();
                fortificationBuildUi_.menu.reset();
            }
            if ((gameFlow_.state() == GameFlowState::Raid ||
                 gameFlow_.state() == GameFlowState::Base) &&
                !inventoryOverlayState_.isOpen() &&
                !fieldIntelligenceTradeUi_.open && !fireSupportUiBlocksGameplayThisFrame_ &&
                !pauseMenu_.isOpen() &&
                !developerWeaponPanelOpen_ &&
                !quickWheelOpen() &&
                !baseConstructionPanelOpen_ &&
                !basePlacementState_.has_value() &&
                !baseFixedFacilityPlacementState_.has_value() &&
                gameSession_.observeAlphaWeaponClearMotion(motion))
            {
                uiMessage_ = "WEAPON MALFUNCTION CLEARED";
            }
        }
        else if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN ||
                 event.type == SDL_EVENT_MOUSE_BUTTON_UP)
        {
            if (!relativeMouseModeActive_)
            {
                pointerWorldPosition_ = Vec2{
                    event.button.x,
                    event.button.y};
            }
        }

        if (event.type == SDL_EVENT_QUIT)
        {
            requestQuitAfterInventory();
            continue;
        }
        if (routeLightingConsoleEvent(event)) continue;
        if (routeFieldIntelligenceTradeInput(event)) continue;
        if((pendingInventoryBarrierAction_ || profileUiBusy()) &&
           (event.type==SDL_EVENT_KEY_DOWN || event.type==SDL_EVENT_MOUSE_BUTTON_DOWN ||
            event.type==SDL_EVENT_MOUSE_BUTTON_UP || event.type==SDL_EVENT_MOUSE_WHEEL)) {
            input_.suppressPrimaryPointerUntilRelease();continue;
        }
        if (routeFireSupportInput(event)) continue;

        if (baseConstructionPanelOpen_ && baseFinalDetailsOpen_ && !baseFacilityContextMenu_ &&
            !fortificationBuildUi_.menu && event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
            uiContains(uiBaseManagementExplanationRect(), {event.button.x,event.button.y})) {
            finalDiscretePress_.cancel();
            if (event.button.button == SDL_BUTTON_LEFT) input_.suppressPrimaryPointerUntilRelease();
            continue;
        }
        if (event.type==SDL_EVENT_KEY_DOWN && event.key.scancode==SDL_SCANCODE_ESCAPE && !event.key.repeat)
            resetBaseFinalDetailsUi();
        if (routeFinalDiscretePointer(event)) continue;
        if (routeFinalFeedbackWheel(event)) continue;
        if (event.type == SDL_EVENT_MOUSE_WHEEL && event.wheel.y != 0.F &&
            (gameFlow_.state() == GameFlowState::Raid ||
             (gameFlow_.state()==GameFlowState::Base && gameFlow_.townSupplyContext() &&
              !baseConstructionPanelOpen_ && !fortificationBuildUi_.menu && !profileUiBusy())) &&
            windowHasInputFocus_ && !inventoryOverlayState_.isOpen() && !tacticalMapOpen_ && !quickWheelOpen() &&
            !pauseMenu_.isOpen() && !developerWeaponPanelOpen_ && !developerRangePanelOpen_ &&
            !fireSupportOrdersOpen_ && !fieldIntelligenceTradeUi_.open && !selectedThrowable_ &&
            !raidSaveProtectionVisible() && !visibleWeaponOpticView())
        {
            const float delta = event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -event.wheel.y : event.wheel.y;
            const int step=delta>0.F?-1:1;
            if (gameFlow_.state()==GameFlowState::Raid ? selectRaidSearchTarget(step) :
                gameFlow_.cycleTownSupply(step)) continue;
        }

        if (event.type == SDL_EVENT_MOUSE_WHEEL &&
            (baseConstructionPanelOpen_ || gameSession_.baseDefenseSaveBlocked() || gameSession_.baseDailySaveBlocked() || baseSiegeWarningVisible())) {
            const auto point = viewport.toLogical({event.wheel.mouse_x, event.wheel.mouse_y});
            const bool feedback = (gameSession_.baseDefenseSaveBlocked() || gameSession_.baseDailySaveBlocked())
                ? uiContains(uiBaseDefenseFeedbackRect(), point) : baseSiegeWarningVisible()
                    ? uiContains({330,584,620,112}, point)
                    : baseConstructionPanelOpen_ && baseFinalDetailsOpen_ && uiContains(uiBaseManagementExplanationRect(), point);
            if (feedback) {
                const float direction = event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1.0F : 1.0F;
                baseFinalFeedbackScroll_ = std::max(0.0F, baseFinalFeedbackScroll_ - event.wheel.y * direction * 2.0F);
                continue;
            }
        }

        if((gameFlow_.state()==GameFlowState::MainMenu && settingsOpen_) ||
           (pauseMenu_.isOpen() && pauseMenu_.settingsOpen())) {
            if(event.type==SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button==SDL_BUTTON_LEFT) {
                bool sizeClick=false;
                const auto available=availableUiWindowArea();
                for(std::size_t i=0;i<kUiWindowSizes.size();++i) if(uiWindowSizeAllowed(kUiWindowSizes[i],available.width,available.height) && uiContains(uiSettingsSizeButton(i),{event.button.x,event.button.y})) {
                    pendingUiWindowSize_=i; sizeClick=true; break;
                }
                if(sizeClick) { input_.suppressPrimaryPointerUntilRelease(); continue; }
            }
        }
        if (homeFoundingPrompt_)
        {
            homeFoundingInputBlockedThisFrame_ = true;
            const bool key = event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat;
            const bool click = event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button == SDL_BUTTON_LEFT;
            const bool confirm = (key && event.key.scancode == SDL_SCANCODE_RETURN) ||
                (click && contains(SDL_FRect{370,405,240,42}, MousePosition{event.button.x,event.button.y}));
            const bool cancel = (key && event.key.scancode == SDL_SCANCODE_ESCAPE) ||
                (click && contains(SDL_FRect{660,405,240,42}, MousePosition{event.button.x,event.button.y}));
            if (confirm)
            {
                const auto submission=gameFlow_.requestBaseWorldUiCommand(
                    BaseUiEstablishHome{*homeFoundingPrompt_},nextProfileTransactionId("establish-home"));
                trackProfileUiResult<HomeFoundingReceipt>(submission,[this](const auto &receipt) {
                    uiMessage_=receipt.succeeded?"MAIN BASE ESTABLISHED - YOUR ITEMS ARE UNCHANGED":receipt.message;
                    if(receipt.succeeded)homeFoundingPrompt_.reset();
                });
            }
            else if (cancel) homeFoundingPrompt_.reset();
            input_.suppressPrimaryPointerUntilRelease();
            continue;
        }
        if (gameFlow_.state() != GameFlowState::MainMenu &&
            !pauseMenu_.isOpen() && !developerWeaponPanelOpen_ &&
            event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat &&
            event.key.scancode == SDL_SCANCODE_H &&
            !gameSession_.profile().homeFounding.hintsDismissed)
        {
            // A Raid-local display choice is never a save of the active Raid.
            if (gameFlow_.state() == GameFlowState::Raid)
                firstRaidHintsHiddenForRun_ = true;
            else if (!failedHomeHintsProfileId_.empty() &&
                     failedHomeHintsProfileId_==gameSession_.profile().profileId &&
                     failedProfileUiContinuation_ && gameSession_.profileUiCommitPending())
                static_cast<void>(retryPendingProfileUi());
            else {
                const auto profileId=gameSession_.profile().profileId;
                trackProfileUiSubmission(gameSession_.requestProfileUiCommand(ProfileUiHintsCommand{false},nextProfileTransactionId("dismiss-home-hints")),
                    [this,profileId](const ProfileUiCompletion &completion) {
                        if(!completion.succeeded) {
                            uiMessage_=completion.message;
                            if(completion.requestId && gameSession_.profile().profileId==profileId)
                                failedHomeHintsProfileId_=profileId;
                        } else {failedHomeHintsProfileId_.clear();uiMessage_.clear();}
                    });
            }
            continue;
        }
        if (gameFlow_.state() == GameFlowState::Base &&
            !pauseMenu_.isOpen() && !developerWeaponPanelOpen_ &&
            !tacticalMapOpen_ && !inventoryOverlayState_.isOpen() &&
            !gameFlow_.activeBaseFacility() &&
            event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat)
        {
            if (event.key.scancode == SDL_SCANCODE_E && gameFlow_.baseWorld().surveying() &&
                !gameFlow_.baseWorld().townRoom())
            {
                const auto &world = gameFlow_.baseWorld();
                const Vec2 center{world.playerPosition().x + world.playerSize().x*0.5F,
                    world.playerPosition().y + world.playerSize().y*0.5F};
                for (const auto &plot : homePlotDefinitions(world.layout().layoutVersion))
                {
                    const float dx = center.x - plot.corePosition.x, dy = center.y - plot.corePosition.y;
                    if (dx*dx + dy*dy <= 140.0F*140.0F)
                    {
                        homeFoundingPrompt_ = std::string{plot.id};
                        homeFoundingInputBlockedThisFrame_ = true;
                        break;
                    }
                }
                if (homeFoundingPrompt_) continue;
            }
        }

#ifndef NDEBUG
        if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat &&
            event.key.scancode == SDL_SCANCODE_F7 && !pauseMenu_.isOpen() &&
            gameFlow_.state()==GameFlowState::Base && gameFlow_.baseWorld().townRoom()) {
            townContactsOpen_=!townContactsOpen_;
            continue;
        }
#endif
        if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat &&
            event.key.scancode == SDL_SCANCODE_F9 &&
            (gameFlow_.state() == GameFlowState::Base ||
             gameFlow_.state() == GameFlowState::Raid))
        {
            developerPerformanceOverlayOpen_ =
                !developerPerformanceOverlayOpen_;
            performanceOverlayLines_ = {};
            uiMessage_ = developerPerformanceOverlayOpen_
                ? "DEVELOPER PERFORMANCE OVERLAY OPEN"
                : "DEVELOPER PERFORMANCE OVERLAY CLOSED";
            continue;
        }

        if (gameSession_.developerRangeActive() && !pauseMenu_.isOpen())
        {
            if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat &&
                event.key.scancode == SDL_SCANCODE_F8)
            {
                if (developerRangePanelOpen_ || gameSession_.developerRangeAtConsole())
                {
                    developerRangePanelOpen_ = !developerRangePanelOpen_;
                    closeInventory();
                    developerWeaponPanelOpen_ = false;
                    tacticalMapOpen_ = false;
                }
                else uiMessage_ = "RETURN TO RANGE CONSOLE TO OPEN F8";
                developerWeaponPanelBlocksGameplayThisFrame_ = true;
                input_.suppressPrimaryPointerUntilRelease();
                continue;
            }
            if (developerRangePanelOpen_)
            {
                developerWeaponPanelBlocksGameplayThisFrame_ = true;
                input_.suppressPrimaryPointerUntilRelease();
                if (event.type == SDL_EVENT_KEY_DOWN && event.key.scancode == SDL_SCANCODE_ESCAPE)
                    developerRangePanelOpen_ = false;
                else if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button == SDL_BUTTON_LEFT)
                    handleDeveloperRangeClick({event.button.x, event.button.y});
                continue;
            }
        }
        const bool developerPanelAvailable =
            gameFlow_.state() == GameFlowState::Base ||
            (gameFlow_.state() == GameFlowState::Raid &&
             gameSession_.alphaRaidActive());
        if (developerPanelAvailable && !pauseMenu_.isOpen())
        {
            if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat &&
                event.key.scancode == SDL_SCANCODE_F10)
            {
                developerWeaponPanelOpen_ = !developerWeaponPanelOpen_;
                developerWeaponPanelBlocksGameplayThisFrame_ = true;
                input_.suppressPrimaryPointerUntilRelease();
                if (developerWeaponPanelOpen_)
                {
                    closeInventory();
                    baseConstructionPanelOpen_ = false; resetBaseFinalDetailsUi();
                    basePlacementState_.reset();
                    baseFixedFacilityPlacementState_.reset();
                    deactivateBaseBuildCamera();
                    medicalWheelOpen_ = false;
                    medicalWheelOptions_.clear();
                    tacticalMapOpen_ = false;
                    clearProfileItemContext();
                    uiMessage_ = "DEVELOPER RUNTIME PANEL OPEN";
                }
                else
                {
                    uiMessage_ = "DEVELOPER RUNTIME PANEL CLOSED";
                }
                continue;
            }

            if (developerWeaponPanelOpen_)
            {
                if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
                    event.button.button == SDL_BUTTON_LEFT)
                {
                    input_.suppressPrimaryPointerUntilRelease();
                    handleDeveloperPanelClick(
                        MousePosition{event.button.x, event.button.y});
                    developerWeaponPanelBlocksGameplayThisFrame_ = true;
                    continue;
                }
                if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat)
                {
                    constexpr std::size_t parameterCount{
                        static_cast<std::size_t>(
                            DeveloperWeaponParameter::Count)};
                    switch (event.key.scancode)
                    {
                    case SDL_SCANCODE_UP:
                        developerWeaponParameterIndex_ =
                            (developerWeaponParameterIndex_ +
                             parameterCount - 1U) %
                            parameterCount;
                        break;
                    case SDL_SCANCODE_DOWN:
                        developerWeaponParameterIndex_ =
                            (developerWeaponParameterIndex_ + 1U) %
                            parameterCount;
                        break;
                    case SDL_SCANCODE_LEFT:
                    case SDL_SCANCODE_RIGHT:
                    {
                        const int direction =
                            event.key.scancode == SDL_SCANCODE_RIGHT ? 1 : -1;
                        if (gameSession_.adjustDeveloperWeaponTuning(
                                static_cast<DeveloperWeaponParameter>(
                                    developerWeaponParameterIndex_),
                                direction,
                                input_.isShiftPressed()))
                        {
                            uiMessage_ = "RUNTIME WEAPON TUNING UPDATED";
                        }
                        break;
                    }
                    case SDL_SCANCODE_R:
                        uiMessage_ = gameSession_.resetDeveloperWeaponTuning()
                            ? "RUNTIME WEAPON TUNING RESET"
                            : "WEAPON ALREADY USES CONTENT DEFAULTS";
                        break;
                    case SDL_SCANCODE_ESCAPE:
                        developerWeaponPanelOpen_ = false;
                        uiMessage_ = "DEVELOPER RUNTIME PANEL CLOSED";
                        break;
                    default:
                        break;
                    }
                }
                developerWeaponPanelBlocksGameplayThisFrame_ = true;
                continue;
            }
        }

        if (raidSaveProtectionVisible() && !pauseMenu_.isOpen() &&
            event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button == SDL_BUTTON_LEFT)
        {
            if(handleRaidSaveProtectionClick({event.button.x,event.button.y}))continue;
        }
        if (gameFlow_.state() == GameFlowState::Base &&
            (gameSession_.baseDefenseSaveBlocked() || gameSession_.baseDailySaveBlocked() || baseDefenseResultVisible_) &&
            !pauseMenu_.isOpen() && event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
            event.button.button == SDL_BUTTON_LEFT)
        {
            input_.suppressPrimaryPointerUntilRelease();
            pendingBaseClicks_.push_back(BasePointerClick{
                MousePosition{event.button.x,event.button.y}, false, false});
            continue;
        }
        if ((gameFlow_.state() == GameFlowState::Base ||
             gameFlow_.state() == GameFlowState::Raid) &&
            pauseMenu_.isOpen())
        {
            if (pauseMenu_.settingsOpen() &&
                event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat &&
                event.key.scancode == SDL_SCANCODE_L)
            {
                pendingPauseMenuCommand_ = PauseMenuCommand::ToggleLanguage;
                continue;
            }
            if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
                event.button.button == SDL_BUTTON_LEFT)
            {
                input_.suppressPrimaryPointerUntilRelease();
                pendingPauseMenuCommand_ = pauseMenuCommandAt(
                    event.button.x, event.button.y);
            }
            continue;
        }

        if (developerWeaponPanelBlocksGameplayThisFrame_)
            continue;
        if (routeRaidChalkEvent(event))
            continue;
        syncBaseSiegeWarningUi();
        if (routeBaseSiegeWarningEvent(event))
            continue;

        if (gameFlow_.state() == GameFlowState::Base &&
            gameSession_.playerGameplayContext().coreBuildAvailable &&
            !gameFlow_.baseWorld().townRoom() && !pauseMenu_.isOpen() &&
            event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat &&
            event.key.scancode == SDL_SCANCODE_B)
        {
            if (gameSession_.baseDefenseActive())
            {
                uiMessage_ = "BASE LAYOUT LOCKED DURING DEFENSE";
                continue;
            }
            if (!gameSession_.profile().homeFounding.established)
            {
                uiMessage_ = "Establish your main base before building";
                continue;
            }
            if (basePlacementState_.has_value())
                basePlacementState_.reset();
            if (baseFixedFacilityPlacementState_.has_value())
                baseFixedFacilityPlacementState_.reset();
            if (baseConstructionPanelOpen_)
            {
                baseConstructionPanelOpen_ = false; resetBaseFinalDetailsUi();
                deactivateBaseBuildCamera();
                selectedBasePlacedAssetId_.reset();
                selectedBaseFixedFacility_.reset();
                baseFacilityContextMenu_.reset();
                uiMessage_ = "BASE BUILD PANEL CLOSED";
            }
            else if (!gameFlow_.baseWorld().canAccessStash())
            {
                uiMessage_ =
                    "BASE BUILD PANEL REQUIRES BASE PARCEL ACCESS";
                gameAudio_.play(SoundEventId::UiDeny);
            }
            else
            {
                closeInventory();
                gameFlow_.closeBaseFacility();
                tacticalMapOpen_ = false;
                medicalWheelOpen_ = false;
                baseConstructionPanelOpen_ = true; resetBaseFinalDetailsUi();
                fortificationBuildUi_ = {};
                fortificationBuildUi_.category = gameSession_.profile().baseSiege.warningActive;
                baseConstructionCatalogPage_ = 0U;
                selectedBasePlacedAssetId_.reset();
                selectedBaseFixedFacility_.reset();
                baseFacilityContextMenu_.reset();
                activateBaseBuildCamera();
                uiMessage_ = "BASE BUILD PANEL OPEN";
            }
            input_.suppressPrimaryPointerUntilRelease();
            continue;
        }

        if (gameFlow_.state() == GameFlowState::Base &&
            !pauseMenu_.isOpen() &&
            event.type == SDL_EVENT_MOUSE_WHEEL &&
            (baseConstructionPanelOpen_ || basePlacementState_.has_value() ||
             baseFixedFacilityPlacementState_.has_value()))
        {
            if (event.wheel.y != 0.0F)
            {
                adjustBaseConstructionZoom(event.wheel.y > 0.0F ? 1 : -1);
            }
            continue;
        }

        if (gameFlow_.state() == GameFlowState::MainMenu)
        {
            if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
                event.button.button == SDL_BUTTON_LEFT)
            {
                input_.suppressPrimaryPointerUntilRelease();
                pendingMainMenuCommand_ = mainMenuCommandAt(
                    event.button.x,
                    event.button.y);
            }
            else if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat)
            {
                if (settingsOpen_ && event.key.scancode == SDL_SCANCODE_L)
                {
                    pendingMainMenuCommand_ = MainMenuCommand::ToggleLanguage;
                    continue;
                }
                switch (event.key.scancode)
                {
                case SDL_SCANCODE_C:
                    pendingMainMenuCommand_ = MainMenuCommand::Continue;
                    break;
                case SDL_SCANCODE_N:
                    pendingMainMenuCommand_ = MainMenuCommand::NewGame;
                    break;
                case SDL_SCANCODE_S:
                    pendingMainMenuCommand_ = MainMenuCommand::Settings;
                    break;
                case SDL_SCANCODE_Q:
                    pendingMainMenuCommand_ = MainMenuCommand::Exit;
                    break;
                default:
                    break;
                }
            }
        }

        else if (gameFlow_.state() == GameFlowState::Base)
        {
            if (baseConstructionPanelOpen_)
            {
                if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
                    event.button.button == SDL_BUTTON_LEFT)
                {
                    input_.suppressPrimaryPointerUntilRelease();
                    pendingBaseClicks_.push_back(BasePointerClick{
                        MousePosition{event.button.x, event.button.y},
                        input_.isControlPressed(),
                        input_.isShiftPressed()});
                }
                else if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
                         event.button.button == SDL_BUTTON_RIGHT)
                {
                    const MousePosition position{
                        event.button.x, event.button.y};
                    if (fortificationBuildUi_.category && contains(baseBuildBarBounds(), position))
                        pendingBaseRightClicks_.push_back(position);
                    else if (!contains(baseBuildBarBounds(), position) &&
                        (fortificationBuildUi_.category ||
                        (!contains(baseFacilityInspectorBounds(), position) &&
                        !contains(baseOperationsOverviewBounds(), position))))
                        baseBuildCamera_.beginPointer(
                            {position.x, position.y});
                }
                else if (event.type == SDL_EVENT_MOUSE_BUTTON_UP &&
                         event.button.button == SDL_BUTTON_RIGHT)
                {
                    const BaseBuildPointerRelease release =
                        baseBuildCamera_.endPointer();
                    if (release == BaseBuildPointerRelease::Click)
                    {
                        pendingBaseRightClicks_.push_back(
                            MousePosition{
                                event.button.x, event.button.y});
                    }
                }
            }
            else if (basePlacementState_.has_value() ||
                     baseFixedFacilityPlacementState_.has_value())
            {
                if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
                    event.button.button == SDL_BUTTON_LEFT)
                {
                    input_.suppressPrimaryPointerUntilRelease();
                    pendingBaseClicks_.push_back(BasePointerClick{
                        MousePosition{event.button.x, event.button.y},
                        input_.isControlPressed(),
                        input_.isShiftPressed()});
                }
                else if (basePlacementState_.has_value() &&
                         event.type == SDL_EVENT_KEY_DOWN &&
                         event.key.scancode == SDL_SCANCODE_R &&
                         !event.key.repeat)
                {
                    pendingBaseRotate_ = true;
                }
                else if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
                         event.button.button == SDL_BUTTON_RIGHT)
                {
                    baseBuildCamera_.beginPointer(
                        {event.button.x, event.button.y});
                }
                else if (event.type == SDL_EVENT_MOUSE_BUTTON_UP &&
                         event.button.button == SDL_BUTTON_RIGHT)
                {
                    static_cast<void>(baseBuildCamera_.endPointer());
                }
            }
            else if (inventoryOverlayState_.isOpen())
            {
                if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
                    event.button.button == SDL_BUTTON_RIGHT &&
                    !input_.isControlPressed())
                {
                    pendingProfileRightClicks_.push_back(
                        MousePosition{event.button.x, event.button.y});
                }
                else if (const auto uiEvent = toInventoryUiEvent(
                             event,
                             input_.isControlPressed(),
                             input_.isShiftPressed(), windowUiViewport()))
                {
                    pendingInventoryUiEvents_.push_back(*uiEvent);
                }
            }
            else if (gameFlow_.activeBaseFacility() == BaseFacilityKind::RaidGate && regionalOperationsOpen_)
            {
                if ((event.type == SDL_EVENT_MOUSE_BUTTON_DOWN || event.type == SDL_EVENT_MOUSE_BUTTON_UP) && event.button.button == SDL_BUTTON_LEFT) {
                    input_.suppressPrimaryPointerUntilRelease();
                    pendingRegionalEvents_.push_back({event.type == SDL_EVENT_MOUSE_BUTTON_DOWN ? UiRegionalOperationsEventKind::Down : UiRegionalOperationsEventKind::Up, {event.button.x, event.button.y}});
                } else if (event.type == SDL_EVENT_MOUSE_MOTION)
                    pendingRegionalEvents_.push_back({UiRegionalOperationsEventKind::Move, {event.motion.x, event.motion.y}});
                else if (event.type == SDL_EVENT_MOUSE_WHEEL) {
                    const float direction = event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1.0F : 1.0F;
                    const int delta = event.wheel.y * direction > 0 ? -1 : event.wheel.y * direction < 0 ? 1 : 0;
                    pendingRegionalEvents_.push_back({UiRegionalOperationsEventKind::Wheel, windowUiViewport().toLogical({event.wheel.mouse_x, event.wheel.mouse_y}), delta});
                }
            }
            else if (gameFlow_.activeBaseFacility() == BaseFacilityKind::RaidGate &&
                     lostRaidRecordsOpen_ && !regionalOperationsOpen_)
            {
                if ((event.type == SDL_EVENT_MOUSE_BUTTON_DOWN || event.type == SDL_EVENT_MOUSE_BUTTON_UP) && event.button.button == SDL_BUTTON_LEFT) {
                    input_.suppressPrimaryPointerUntilRelease();
                    pendingLostRecoveryEvents_.push_back({event.type == SDL_EVENT_MOUSE_BUTTON_DOWN ? UiLostRecoveryEventKind::Down : UiLostRecoveryEventKind::Up, {event.button.x, event.button.y}});
                } else if (event.type == SDL_EVENT_MOUSE_MOTION)
                    pendingLostRecoveryEvents_.push_back({UiLostRecoveryEventKind::Move, {event.motion.x, event.motion.y}});
                else if (event.type == SDL_EVENT_MOUSE_WHEEL) {
                    const float direction = event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1.0F : 1.0F;
                    const int delta = event.wheel.y * direction > 0 ? -1 : event.wheel.y * direction < 0 ? 1 : 0;
                    pendingLostRecoveryEvents_.push_back({UiLostRecoveryEventKind::Wheel, windowUiViewport().toLogical({event.wheel.mouse_x, event.wheel.mouse_y}), delta});
                }
            }
            else if (gameFlow_.activeBaseFacility() == BaseFacilityKind::RaidGate &&
                     !regionalOperationsOpen_ && !lostRaidRecordsOpen_)
            {
                if ((event.type == SDL_EVENT_MOUSE_BUTTON_DOWN || event.type == SDL_EVENT_MOUSE_BUTTON_UP) && event.button.button == SDL_BUTTON_LEFT) {
                    input_.suppressPrimaryPointerUntilRelease();
                    pendingDeploymentEvents_.push_back({event.type == SDL_EVENT_MOUSE_BUTTON_DOWN ? UiDeploymentEventKind::Down : UiDeploymentEventKind::Up, {event.button.x, event.button.y}});
                } else if (event.type == SDL_EVENT_MOUSE_MOTION)
                    pendingDeploymentEvents_.push_back({UiDeploymentEventKind::Move, {event.motion.x, event.motion.y}});
                else if (event.type == SDL_EVENT_MOUSE_WHEEL) {
                    const float direction = event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1.0F : 1.0F;
                    const int delta = event.wheel.y * direction > 0 ? -1 : event.wheel.y * direction < 0 ? 1 : 0;
                    pendingDeploymentEvents_.push_back({UiDeploymentEventKind::Wheel, windowUiViewport().toLogical({event.wheel.mouse_x, event.wheel.mouse_y}), delta});
                }
            }
            else if (gameFlow_.activeBaseFacility() == BaseFacilityKind::Allocation)
            {
                if ((event.type == SDL_EVENT_MOUSE_BUTTON_DOWN || event.type == SDL_EVENT_MOUSE_BUTTON_UP) && event.button.button == SDL_BUTTON_LEFT) {
                    input_.suppressPrimaryPointerUntilRelease();
                    pendingAllocationEvents_.push_back({event.type == SDL_EVENT_MOUSE_BUTTON_DOWN ? UiAllocationEventKind::Down : UiAllocationEventKind::Up, {event.button.x, event.button.y}});
                } else if (event.type == SDL_EVENT_MOUSE_MOTION)
                    pendingAllocationEvents_.push_back({UiAllocationEventKind::Move, {event.motion.x, event.motion.y}});
                else if (event.type == SDL_EVENT_MOUSE_WHEEL) {
                    const float direction = event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1.0F : 1.0F;
                    const int delta = event.wheel.y * direction > 0 ? -1 : event.wheel.y * direction < 0 ? 1 : 0;
                    pendingAllocationEvents_.push_back({UiAllocationEventKind::Wheel, windowUiViewport().toLogical({event.wheel.mouse_x, event.wheel.mouse_y}), delta});
                }
            }
            else if (gameFlow_.activeBaseFacility() == BaseFacilityKind::Dormitory)
            {
                if (const auto shortcut = uiDormitoryShortcut(event)) {
                    pendingDormitoryEvents_.push_back(*shortcut);
                } else if ((event.type == SDL_EVENT_MOUSE_BUTTON_DOWN || event.type == SDL_EVENT_MOUSE_BUTTON_UP) && event.button.button == SDL_BUTTON_LEFT) {
                    input_.suppressPrimaryPointerUntilRelease();
                    pendingDormitoryEvents_.push_back({event.type == SDL_EVENT_MOUSE_BUTTON_DOWN ? UiDormitoryEventKind::Down : UiDormitoryEventKind::Up, {event.button.x, event.button.y}});
                } else if (event.type == SDL_EVENT_MOUSE_MOTION)
                    pendingDormitoryEvents_.push_back({UiDormitoryEventKind::Move, {event.motion.x, event.motion.y}});
                else if (event.type == SDL_EVENT_MOUSE_WHEEL) {
                    const float direction = event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1.0F : 1.0F;
                    const int delta = event.wheel.y * direction > 0 ? -1 : event.wheel.y * direction < 0 ? 1 : 0;
                    pendingDormitoryEvents_.push_back({UiDormitoryEventKind::Wheel, windowUiViewport().toLogical({event.wheel.mouse_x, event.wheel.mouse_y}), delta});
                }
            }
            else if (gameFlow_.activeBaseFacility() == BaseFacilityKind::Workshop)
            {
                if (const auto shortcut = uiWorkshopExpediteShortcut(event,workshopUi_)) {
                    pendingWorkshopEvents_.push_back(*shortcut);
                } else if ((event.type == SDL_EVENT_MOUSE_BUTTON_DOWN || event.type == SDL_EVENT_MOUSE_BUTTON_UP) && event.button.button == SDL_BUTTON_LEFT) {
                    input_.suppressPrimaryPointerUntilRelease();
                    pendingWorkshopEvents_.push_back({event.type == SDL_EVENT_MOUSE_BUTTON_DOWN ? UiWorkshopEventKind::Down : UiWorkshopEventKind::Up, {event.button.x, event.button.y}});
                } else if (event.type == SDL_EVENT_MOUSE_MOTION)
                    pendingWorkshopEvents_.push_back({UiWorkshopEventKind::Move, {event.motion.x, event.motion.y}});
                else if (event.type == SDL_EVENT_MOUSE_WHEEL) {
                    const float direction = event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1.0F : 1.0F;
                    const int delta = event.wheel.y * direction > 0 ? -1 : event.wheel.y * direction < 0 ? 1 : 0;
                    pendingWorkshopEvents_.push_back({UiWorkshopEventKind::Wheel, windowUiViewport().toLogical({event.wheel.mouse_x, event.wheel.mouse_y}), delta});
                }
            }
            else if (gameFlow_.activeBaseFacility() == BaseFacilityKind::Generator)
            {
                if ((event.type == SDL_EVENT_MOUSE_BUTTON_DOWN || event.type == SDL_EVENT_MOUSE_BUTTON_UP) &&
                    event.button.button == SDL_BUTTON_LEFT) {
                    input_.suppressPrimaryPointerUntilRelease();
                    const auto kind = event.type == SDL_EVENT_MOUSE_BUTTON_DOWN ? UiWorkshopEventKind::Down : UiWorkshopEventKind::Up;
                    pendingGeneratorEvents_.push_back({kind, {event.button.x, event.button.y}});
                } else if (event.type == SDL_EVENT_MOUSE_MOTION) {
                    pendingGeneratorEvents_.push_back({UiWorkshopEventKind::Move, {event.motion.x, event.motion.y}});
                }
            }
            else if (gameFlow_.activeBaseFacility() == BaseFacilityKind::Medical)
            {
                if ((event.type == SDL_EVENT_MOUSE_BUTTON_DOWN || event.type == SDL_EVENT_MOUSE_BUTTON_UP) && event.button.button == SDL_BUTTON_LEFT) {
                    input_.suppressPrimaryPointerUntilRelease();
                    pendingMedicalEvents_.push_back({event.type == SDL_EVENT_MOUSE_BUTTON_DOWN ? UiBaseMedicalEventKind::Down : UiBaseMedicalEventKind::Up, {event.button.x, event.button.y}});
                } else if (event.type == SDL_EVENT_MOUSE_MOTION)
                    pendingMedicalEvents_.push_back({UiBaseMedicalEventKind::Move, {event.motion.x, event.motion.y}});
                else if (event.type == SDL_EVENT_MOUSE_WHEEL) {
                    const float direction = event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1.0F : 1.0F;
                    const int delta = event.wheel.y * direction > 0 ? -1 : event.wheel.y * direction < 0 ? 1 : 0;
                    pendingMedicalEvents_.push_back({UiBaseMedicalEventKind::Wheel, windowUiViewport().toLogical({event.wheel.mouse_x, event.wheel.mouse_y}), delta});
                }
            }
            else if (gameFlow_.activeBaseFacility() == BaseFacilityKind::Supply)
            {
                if ((event.type == SDL_EVENT_MOUSE_BUTTON_DOWN || event.type == SDL_EVENT_MOUSE_BUTTON_UP) && event.button.button == SDL_BUTTON_LEFT)
                {
                    input_.suppressPrimaryPointerUntilRelease();
                    pendingSupplyEvents_.push_back({event.type == SDL_EVENT_MOUSE_BUTTON_DOWN ? UiBaseSupplyEventKind::Down : UiBaseSupplyEventKind::Up, {event.button.x,event.button.y}});
                }
                else if (event.type == SDL_EVENT_MOUSE_MOTION)
                    pendingSupplyEvents_.push_back({UiBaseSupplyEventKind::Move, {event.motion.x,event.motion.y}});
                else if (event.type == SDL_EVENT_MOUSE_WHEEL)
                {
                    const float direction=event.wheel.direction==SDL_MOUSEWHEEL_FLIPPED?-1.0F:1.0F;
                    const int delta=event.wheel.y*direction>0?-1:event.wheel.y*direction<0?1:0;
                    pendingSupplyEvents_.push_back({UiBaseSupplyEventKind::Wheel, windowUiViewport().toLogical({event.wheel.mouse_x,event.wheel.mouse_y}),delta});
                }
            }
            else if (gameFlow_.activeBaseFacility().has_value() &&
                event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
                event.button.button == SDL_BUTTON_LEFT)
            {
                input_.suppressPrimaryPointerUntilRelease();
                pendingBaseClicks_.push_back(BasePointerClick{
                    MousePosition{event.button.x, event.button.y},
                    input_.isControlPressed(),
                    input_.isShiftPressed()});
            }
            else if (gameFlow_.activeBaseFacility().has_value() &&
                     event.type == SDL_EVENT_KEY_DOWN &&
                     event.key.scancode == SDL_SCANCODE_R &&
                     !event.key.repeat)
            {
                pendingBaseRotate_ = true;
            }
        }

        else if (gameFlow_.state() == GameFlowState::RaidResult)
        {
            if (gameSession_.world().isAlphaRaidWorld())
            {
                if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat &&
                    (event.key.scancode == SDL_SCANCODE_RETURN ||
                     event.key.scancode == SDL_SCANCODE_KP_ENTER) &&
                    input_.wasActionJustPressed(GameAction::ScreenConfirm))
                    raidResultConfirmRequested_ = true;
                if ((event.type == SDL_EVENT_MOUSE_BUTTON_DOWN ||
                     event.type == SDL_EVENT_MOUSE_BUTTON_UP) &&
                    event.button.button == SDL_BUTTON_LEFT)
                {
                    input_.suppressPrimaryPointerUntilRelease();
                    pendingRaidResultEvents_.push_back({
                        event.type == SDL_EVENT_MOUSE_BUTTON_DOWN
                            ? UiRaidResultEventKind::Down : UiRaidResultEventKind::Up,
                        {event.button.x, event.button.y}});
                }
                else if (event.type == SDL_EVENT_MOUSE_MOTION)
                    pendingRaidResultEvents_.push_back({UiRaidResultEventKind::Move,
                        {event.motion.x, event.motion.y}});
                else if (event.type == SDL_EVENT_MOUSE_WHEEL)
                {
                    const float direction = event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1.0F : 1.0F;
                    const int delta = event.wheel.y * direction > 0 ? -1 : event.wheel.y * direction < 0 ? 1 : 0;
                    pendingRaidResultEvents_.push_back({UiRaidResultEventKind::Wheel,
                        windowUiViewport().toLogical({event.wheel.mouse_x, event.wheel.mouse_y}), delta});
                }
                continue;
            }
            if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
                event.button.button == SDL_BUTTON_LEFT)
            {
                input_.suppressPrimaryPointerUntilRelease();
                if (screenPrimaryButtonContains(event.button.x, event.button.y))
                {
                    pendingScreenConfirm_ = true;
                }
            }
        }

        else if (inventoryOverlayState_.isOpen())
        {
            if (gameSession_.world().isAlphaRaidWorld())
            {
                if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
                    event.button.button == SDL_BUTTON_RIGHT &&
                    !input_.isControlPressed())
                {
                    pendingProfileRightClicks_.push_back(
                        MousePosition{event.button.x, event.button.y});
                }
                else if (const auto uiEvent = toInventoryUiEvent(
                             event,
                             input_.isControlPressed(),
                             input_.isShiftPressed(), windowUiViewport()))
                {
                    pendingInventoryUiEvents_.push_back(*uiEvent);
                }
                continue;
            }
            if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
                event.button.button == SDL_BUTTON_LEFT)
            {
                input_.suppressPrimaryPointerUntilRelease();
            }

            const std::optional<InventoryUiEvent> uiEvent =
                toInventoryUiEvent(
                    event,
                    input_.isControlPressed(),
                    input_.isShiftPressed(), windowUiViewport());

            if (uiEvent.has_value())
            {
                pendingInventoryUiEvents_.push_back(
                    *uiEvent);
            }
        }
    }
}
