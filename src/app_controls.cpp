#include "raid_pointer_capture.h"
#include "app.h"
#include "observable_hit_feedback.h"
#include "town_scene.h"
#include "app_view_support.h"
#include "ui_field_canvas.h"
#include "ui_pixel_font.h"
#include "authored_player_sprite.h"
#include "ui_weapon_optic_view.h"
#include "content_registry.h"
#include "profile_container_presentation.h"
#include "raid_camera.h"
#include "raid_tactical_map_presentation.h"
#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>
#include <variant>

using namespace raidline::view;

// 把输入状态翻译成 gameplay 输入
GameplayInput App::makeGameplayControls() const
{
    GameplayInput input{};
    input.moveUp=input_.isActionPressed(GameAction::MoveUp);
    input.moveDown=input_.isActionPressed(GameAction::MoveDown);
    input.moveLeft=input_.isActionPressed(GameAction::MoveLeft);
    input.moveRight=input_.isActionPressed(GameAction::MoveRight);
    input.sprint = input_.isShiftPressed();
    input.fireJustPressed=input_.wasActionJustPressed(GameAction::Fire) || input_.wasPrimaryPointerJustPressed();
    input.firePressed=input_.isActionPressed(GameAction::Fire) || input_.isPrimaryPointerPressed();
    input.firePhysicallyPressed=input_.isActionPressed(GameAction::Fire) || input_.isPrimaryPointerPhysicallyPressed();
    input.aimDownSights = input_.isSecondaryPointerPressed() && !raidChalkAimBlockedUntilRelease_;
    input.allowWeaponOptics = !opticAimBlockedUntilRelease_;
    input.developerInfiniteAmmo = developerInfiniteAmmoEnabled_;
    input.interactJustPressed =
        input_.wasActionJustPressed(
            GameAction::Interact);

    input.interactPressed = input_.isActionPressed(GameAction::Interact);

    input.reloadJustPressed =
        input_.wasActionJustPressed(GameAction::Reload);
    input.reloadGestureJustPressed=std::any_of(input_.reloadTransitions().begin(),
        input_.reloadTransitions().end(),[](const auto &edge){return edge.pressed;});
    input.cycleFireModeJustPressed=input_.wasActionJustPressed(GameAction::CycleFireMode);
    input.healJustPressed =
        input_.wasActionJustPressed(GameAction::Heal);
    input.lightJustPressed = input_.wasActionJustPressed(GameAction::WeaponLight);
    input.lightJustReleased = input_.wasActionJustReleased(GameAction::WeaponLight);
    input.lightPressed = input_.isActionPressed(GameAction::WeaponLight);
    input.meleeHeavyJustPressed = input_.heavyMeleeJustPressed();
    input.meleeHeavyHeld = input_.heavyMeleeHeld();
    input.meleeJustPressed = input_.wasActionJustPressed(GameAction::QuickMelee) && !input.meleeHeavyJustPressed;
    input.meleePressed = input_.isActionPressed(GameAction::QuickMelee);
    if (input_.wasActionJustPressed(GameAction::SelectWeapon1))
    {
        input.weaponSlotJustPressed = EquipmentSlotKind::PrimaryWeapon;
    }
    else if (input_.wasActionJustPressed(GameAction::SelectWeapon2))
    {
        input.weaponSlotJustPressed = EquipmentSlotKind::SecondaryWeapon;
    }
    else if (input_.wasActionJustPressed(GameAction::SelectWeapon3))
    {
        input.weaponSlotJustPressed = EquipmentSlotKind::Sidearm;
    }
    return input;
}

GameplayInput App::makeGameplayInput() const
{
    GameplayInput input=makeGameplayControls();
    const Vec2 aimCamera=raidWorldCameraOffset();
    const auto &aimPointer=worldAimPointerAnchor_.has_value()?worldAimPointerAnchor_:pointerWorldPosition_;
    if(aimPointer)input.aimWorldPosition=raidScreenToWorld(*aimPointer,aimCamera);
    input.aimViewport=Rect{aimCamera,{static_cast<float>(kWindowWidth),static_cast<float>(kWindowHeight)}};
    input.aimWorldBounds=raidReticleWorldBounds(aimCamera,input.aimViewport->size);
    if(relativeMouseModeActive_ && shouldCaptureWorldPointer())input.aimMotionDelta=pendingRelativeAimMotion_;
    else if(gameFlow_.isRaidScreen())input.aimMotionDelta=Vec2{};
    return input;
}

GameplayInput App::makeBaseGameplayInput() const
{
    GameplayInput input=makeGameplayControls();

    const Vec2 aimCamera = baseWorldCameraOffset();
    const auto &aimPointer = worldAimPointerAnchor_.has_value()
        ? worldAimPointerAnchor_ : pointerWorldPosition_;
    if (aimPointer.has_value())
    {
        input.aimWorldPosition = raidScreenToWorld(
            *aimPointer, aimCamera);
    }
    input.aimWorldBounds = raidReticleWorldBounds(
        aimCamera,
        {static_cast<float>(kWindowWidth),
         static_cast<float>(kWindowHeight)});
    if (!baseBuildCamera_.active())
    {
        input.aimViewport = Rect{
            aimCamera,
            {static_cast<float>(kWindowWidth), static_cast<float>(kWindowHeight)}};
    }
    input.aimMotionDelta = relativeMouseModeActive_ && shouldCaptureWorldPointer()
        ? pendingRelativeAimMotion_ : Vec2{};
    return input;
}

bool App::quickWheelOpen() const noexcept
{
    return medicalWheelOpen_ || throwableWheelOpen_ || magazineWheelOpen_ ||
        gameSession_.tacticalDeviceWheelOpen();
}

bool App::shouldCaptureWorldPointer() const noexcept
{
    const bool baseWorldActive = gameFlow_.state() == GameFlowState::Base &&
        !gameFlow_.activeBaseFacility().has_value() &&
        !gameSession_.baseDefenseSaveBlocked() && !gameSession_.baseDailySaveBlocked() && !baseDefenseResultVisible_ &&
        !baseSiegeWarningVisible() && !siegeWarningBlocksGameplayThisFrame_;
    const bool raidWorldActive = gameFlow_.isRaidScreen() && !raidSaveProtectionVisible() &&
        gameSession_.world().raidSession().isActive();
    return shouldCaptureRaidPointer(
        RaidPointerCaptureContext{
            raidWorldActive || baseWorldActive,
            raidWorldActive || baseWorldActive,
            inventoryOverlayState_.isOpen() ||
                fieldIntelligenceTradeUi_.open || fireSupportOrdersOpen_ ||
                basePlacementState_.has_value() ||
                baseFixedFacilityPlacementState_.has_value() ||
                baseConstructionPanelOpen_ || homeFoundingPrompt_.has_value(),
            quickWheelOpen(),
            developerWeaponPanelOpen_ || developerRangePanelOpen_,
            pauseMenu_.isOpen(),
            tacticalMapOpen_,
            windowHasInputFocus_});
}

void App::syncRaidPointerCapture() noexcept
{
    const bool wheel=quickWheelOpen() && windowHasInputFocus_ &&
        !inventoryOverlayState_.isOpen() && !pauseMenu_.isOpen() && !tacticalMapOpen_;
    if(wheelPointerCaptureActive_!=wheel) {
        wheelPointerCaptureActive_=wheel;pendingRelativeAimMotion_={};
        if(!wheel) {wheelPointerOffset_={};quickWheelPage_=0;}
        input_.suppressPrimaryPointerUntilRelease();
    }
    const bool shouldCapture = shouldCaptureWorldPointer() || wheel;
    if (shouldCapture != relativeMouseModeActive_)
    {
        const bool inRaid = gameFlow_.isRaidScreen();
        const Vec2 aim = inRaid ? gameSession_.world().weaponAimWorldPosition()
                               : gameFlow_.baseWorld().weaponAimWorldPosition();
        const auto &optic = inRaid ? gameSession_.world().weaponOpticView()
                                   : gameFlow_.baseWorld().weaponOpticView();
        const Vec2 reticle = optic ? optic->worldToScreen(aim)
            : raidWorldToScreen(aim, inRaid ? raidWorldCameraOffset() : baseWorldCameraOffset());
        if (!shouldCapture && windowHasInputFocus_ && window_ != nullptr)
        {
            pointerWorldPosition_ = Vec2{
                std::clamp(reticle.x, 0.0F, static_cast<float>(kWindowWidth - 1)),
                std::clamp(reticle.y, 0.0F, static_cast<float>(kWindowHeight - 1))};
            // SDL uses this position when relative mode ends. Warp before
            // releasing capture so its motion cannot enter world aiming.
            const auto windowPoint=windowUiViewport().toWindow(*pointerWorldPosition_);
            SDL_WarpMouseInWindow(window_, windowPoint.x, windowPoint.y);
        }
        if (SDL_SetWindowRelativeMouseMode(window_, shouldCapture))
        {
            if (shouldCapture && !worldAimPointerAnchor_)
                worldAimPointerAnchor_ = pointerWorldPosition_.value_or(reticle);
            relativeMouseModeActive_ = shouldCapture;
            pendingRelativeAimMotion_ = Vec2{};
            if (shouldCapture) input_.suppressPrimaryPointerUntilRelease();
        }
    }

    if (relativeMouseModeActive_ && !systemCursorHidden_)
    {
        if (SDL_HideCursor())
        {
            systemCursorHidden_ = true;
        }
        return;
    }

    if (!relativeMouseModeActive_ && systemCursorHidden_ && SDL_ShowCursor())
    {
        systemCursorHidden_ = false;
    }
}

void App::renderAimCrosshair()
{
    const bool inBaseWorld = gameFlow_.state() == GameFlowState::Base &&
        !gameFlow_.activeBaseFacility().has_value() &&
        !gameSession_.baseDefenseSaveBlocked() && !gameSession_.baseDailySaveBlocked() && !baseDefenseResultVisible_ &&
        !baseSiegeWarningVisible() && !siegeWarningBlocksGameplayThisFrame_;
    const bool inRaidWorld = gameFlow_.isRaidScreen() &&
        gameSession_.world().raidSession().isActive();
    if (inventoryOverlayState_.isOpen() ||
        fieldIntelligenceTradeUi_.open || fireSupportOrdersOpen_ ||
        basePlacementState_.has_value() ||
        baseFixedFacilityPlacementState_.has_value() ||
        baseConstructionPanelOpen_ ||
        quickWheelOpen() ||
        tacticalMapOpen_ ||
        developerWeaponPanelOpen_ ||
        developerRangePanelOpen_ ||
        pauseMenu_.isOpen() ||
        (!inBaseWorld && !inRaidWorld))
    {
        return;
    }

    const WeaponAccuracyProjection accuracy = inBaseWorld
        ? gameFlow_.baseWorld().weaponAccuracyProjection()
        : gameSession_.world().weaponAccuracyProjection();
    const Vec2 camera = inBaseWorld
        ? baseWorldCameraOffset() : raidWorldCameraOffset();
    const auto *optic = visibleWeaponOpticView();
    const Vec2 screenCenter = optic ? optic->worldToScreen(accuracy.center)
                                    : raidWorldToScreen(accuracy.center, camera);
    const Vec2 center{
        std::round(screenCenter.x),
        std::round(screenCenter.y)};

    const bool high = optic && optic->lensRadius > 0.0F;
    const float weight = optic ? optic->transitionWeight : 0.0F;
    const float armLength = high ? std::lerp(15.0F, 12.0F, weight) : 15.0F;
    const float ordinarySpread = std::max(10.0F, accuracy.reticleRadius);
    const float projectedSpread = optic
        ? std::lerp(ordinarySpread, std::max(4.0F, accuracy.worldRadius * optic->scale), weight)
        : ordinarySpread;
    const float feedbackRadius = std::round(projectedSpread);
    const bool armsFit = !high || feedbackRadius + armLength + 2.0F < optic->lensRadius;
    const float armsOpacity = armsFit ? 1.0F : std::max(0.0F, 1.0F - 2.0F * weight);
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
    if (accuracy.beyondEffectiveRange)
    {
        SDL_SetRenderDrawColor(renderer_, 232, 62, 52, static_cast<Uint8>(235.0F * armsOpacity));
    }
    else
    {
        SDL_SetRenderDrawColor(renderer_, 235, 240, 225, static_cast<Uint8>(220.0F * armsOpacity));
    }
    const auto drawHorizontalArm = [&](float startX, float endX)
    {
        for (const float offset : {-1.0F, 0.0F, 1.0F})
        {
            SDL_RenderLine(
                renderer_, startX, center.y + offset,
                endX, center.y + offset);
        }
    };
    const auto drawVerticalArm = [&](float startY, float endY)
    {
        for (const float offset : {-1.0F, 0.0F, 1.0F})
        {
            SDL_RenderLine(
                renderer_, center.x + offset, startY,
                center.x + offset, endY);
        }
    };
    if (armsOpacity > 0.0F)
    {
        drawHorizontalArm(
            center.x - feedbackRadius - armLength,
            center.x - feedbackRadius);
        drawHorizontalArm(
            center.x + feedbackRadius,
            center.x + feedbackRadius + armLength);
        drawVerticalArm(
            center.y - feedbackRadius - armLength,
            center.y - feedbackRadius);
        drawVerticalArm(
            center.y + feedbackRadius,
            center.y + feedbackRadius + armLength);
    }
    if (high)
    {
        SDL_SetRenderDrawColor(renderer_, 16, 23, 19, static_cast<Uint8>(210.0F * weight));
        const SDL_FRect centerShadow{center.x - 2.0F, center.y - 2.0F, 5.0F, 5.0F};
        SDL_RenderFillRect(renderer_, &centerShadow);
        SDL_SetRenderDrawColor(renderer_, 235, 240, 225, static_cast<Uint8>(235.0F * weight));
        SDL_RenderPoint(renderer_, center.x, center.y);
    }
    const auto hitFeedback = [&] {
        if (!inBaseWorld) return gameSession_.world().observableHitFeedback();
        const auto &base = gameFlow_.baseWorld();
        return observableFeedbackFor(base.hitFeedbackPresentation(),
            [&](Vec2 p) {
                const auto &observation = base.observation();
                const auto *room = base.townRoom();
                return observation.pointVisible(p) &&
                       (!room || townRoomVisible(room->id, observation.observer, p));
            },
            [&](CombatTargetId id) { return base.enemyObservable(id); });
    }();
    const auto feedbackSourceOnScreen = [&](const std::optional<HitFeedbackSource> &source)
    {
        if (optic)
        {
            if (!source || !makeUiWeaponOpticView(*optic, accuracy.center).includes(source->position))
                return false;
            const Rect bounds{{source->position.x - 1.0F, source->position.y - 1.0F}, {2.0F, 2.0F}};
            if (inBaseWorld)
                return gameFlow_.baseWorld().boundsObservable(bounds);
            const auto &raid = gameSession_.world();
            return !raid.isAlphaRaidWorld() || raid.raidObservation().pointVisible(source->position);
        }
        if (!inBaseWorld && !gameSession_.world().lightConeObservationEnabled()) return true;
        if (!source) return false;
        return source->position.x>=camera.x && source->position.y>=camera.y &&
            source->position.x<camera.x+kWindowWidth && source->position.y<camera.y+kWindowHeight;
    };
    if (hitFeedback.armorFeedbackSeconds > 0.0F && feedbackSourceOnScreen(hitFeedback.armorSource))
    {
        const char *label = hitFeedback.armorBroken ? "ENEMY ARMOR BROKEN" : "ENEMY ARMOR ABSORBED HIT";
        if (high)
        {
            const float width = optic->lensRadius;
            uiTextRenderer_.renderBox(renderer_,
                {center.x - width / 2.0F, center.y + 26.0F, width, 24.0F},
                label, {12, UiTextAlign::Center, 1});
        }
        else
            uiTextRenderer_.render(renderer_, center.x + 24, center.y + 26, label);
    }
    if (hitFeedback.remainingSeconds > 0.0F && feedbackSourceOnScreen(hitFeedback.semanticSource))
    {
        const Uint8 red = hitFeedback.semantic == HitSemantic::WeakPoint
            ? 246
            : 250;
        const Uint8 green = hitFeedback.semantic == HitSemantic::WeakPoint
            ? 92
            : 194;
        const Uint8 blue = hitFeedback.semantic == HitSemantic::WeakPoint
            ? 92
            : 72;
        SDL_SetRenderDrawColor(renderer_, red, green, blue, 245);
        constexpr float kHitMarkHalfExtent{5.0F};
        SDL_RenderLine(
            renderer_,
            center.x - kHitMarkHalfExtent,
            center.y - kHitMarkHalfExtent,
            center.x + kHitMarkHalfExtent,
            center.y + kHitMarkHalfExtent);
        SDL_RenderLine(
            renderer_,
            center.x + kHitMarkHalfExtent,
            center.y - kHitMarkHalfExtent,
            center.x - kHitMarkHalfExtent,
            center.y + kHitMarkHalfExtent);
    }
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
}

void App::openMedicalWheel()
{
    medicalWheelOptions_=quickWheelCandidates(gameSession_.profile(),publishedContentRegistry(),UiQuickWheelKind::Medical);
    medicalWheelSelectedIndex_=0;quickWheelPage_=0;wheelPointerOffset_={};
    pendingRelativeAimMotion_={};medicalWheelOpen_=true;uiMessage_.clear();
}

void App::cancelMagazineWheel()
{
    if(magazineWheelOpen_)magazineFireSuppressedUntilRelease_=input_.isActionPressed(GameAction::Fire);
    magazineWheelOpen_=false;magazineWheelOptions_.clear();magazineWheelWeapon_.reset();
    reloadGesture_.cancel(input_.isActionPressed(GameAction::Reload));
    reloadGestureWeapon_.reset();
}

void App::openMagazineWheel(AssetInstanceId weapon)
{
    if(gameSession_.playerGameplayContext().activeWeapon!=weapon)return;
    magazineWheelWeapon_=weapon;
    magazineWheelOptions_=quickWheelCandidates(gameSession_.profile(),publishedContentRegistry(),
        UiQuickWheelKind::Magazine,weapon);
    magazineWheelSelectedIndex_=0;quickWheelPage_=0;wheelPointerOffset_={};
    if(const auto preferred=selectRaidReloadMagazine(gameSession_.profile(),publishedContentRegistry(),weapon)) {
        const auto at=std::find(magazineWheelOptions_.begin(),magazineWheelOptions_.end(),*preferred);
        if(at!=magazineWheelOptions_.end())magazineWheelSelectedIndex_=static_cast<std::size_t>(at-magazineWheelOptions_.begin());
        quickWheelPage_=magazineWheelSelectedIndex_/8;
    }
    pendingRelativeAimMotion_={};magazineWheelOpen_=true;
    magazineFireSuppressedUntilRelease_=true;uiMessage_.clear();
}

void App::updateTacticalDeviceWheelInput(GameplayInput &input)
{
    const bool cancel = inventoryOverlayState_.isOpen() || tacticalMapOpen_ ||
        developerWeaponPanelBlocksGameplayThisFrame_ ||
        input_.wasActionJustPressed(GameAction::InventoryCancel) ||
        input_.wasSecondaryPointerJustPressed();
    if (cancel || input_.wasActionJustReleased(GameAction::WeaponLight)) {
        const auto sector = cancel ? std::nullopt : quickWheelSector(tacticalDeviceReleasePointer_);
        if (sector == kTacticalWheelLightSector || sector == kTacticalWheelVisionSector) {
            const auto kind = sector == kTacticalWheelLightSector
                ? TacticalDeviceKind::WeaponLight : TacticalDeviceKind::NightVision;
            const auto result = gameSession_.selectTacticalDevice(kind);
            uiMessage_ = result.succeeded ? gameSession_.persistenceMessage() : result.message;
        } else {
            gameSession_.cancelWeaponLightInput();
            if (!inventoryOverlayState_.isOpen() && !tacticalMapOpen_)
                uiMessage_ = "TACTICAL DEVICE SELECTION CANCELLED";
        }
    }
    if (input_.isSecondaryPointerPressed()) opticAimBlockedUntilRelease_ = true;
    gameSession_.cancelPlayerControlIntent();
    input_.suppressPrimaryPointerUntilRelease();
    GameplayInput wheelInput;
    wheelInput.firePhysicallyPressed = input.firePhysicallyPressed;
    wheelInput.aimWorldPosition = input.aimWorldPosition;
    wheelInput.aimViewport = input.aimViewport;
    wheelInput.aimWorldBounds = input.aimWorldBounds;
    wheelInput.aimMotionDelta = Vec2{};
    wheelInput.allowWeaponOptics = false;
    wheelInput.freezeObservationDirection = true;
    input = std::move(wheelInput);
}

void App::updatePlayerActionInput(GameplayInput &gameplayInput)
{
    if (gameSession_.tacticalDeviceWheelOpen()) {
        updateTacticalDeviceWheelInput(gameplayInput);
        return;
    }
    gameplayInput.healJustPressed=false;
    if(gameFlow_.state()==GameFlowState::Base && gameSession_.playerGameplayContext().coreBuildAvailable)
        gameplayInput.cycleFireModeJustPressed=false;
    updateRaidReloadInput(gameplayInput);
    const auto context=gameSession_.playerGameplayContext();
    if (context.available && windowHasInputFocus_ &&
        !pauseMenu_.isOpen() && !baseConstructionPanelOpen_ &&
        !basePlacementState_ && !baseFixedFacilityPlacementState_ && !gameFlow_.activeBaseFacility() &&
        !inventoryOverlayState_.isOpen() &&
        !tacticalMapOpen_ &&
        !developerWeaponPanelOpen_)
    {
        if (!throwableWheelOpen_ && !magazineWheelOpen_ && !selectedThrowable_ &&
            input_.wasActionJustPressed(GameAction::Heal) &&
            !gameSession_.playerActionState().active().has_value())
        {
            openMedicalWheel();
            gameplayInput.healJustPressed = false;
            gameplayInput.weaponSlotJustPressed.reset();
        }
        if (medicalWheelOpen_)
        {
            updateMedicalWheelSelection();
            gameplayInput.aimMotionDelta={};
            input_.suppressPrimaryPointerUntilRelease();
            gameplayInput.fireJustPressed = false;
            gameplayInput.firePressed = false;
            gameplayInput.reloadJustPressed = false;
            gameplayInput.interactJustPressed = false;
            gameplayInput.interactPressed = false;
            gameplayInput.healJustPressed = false;
            if (input_.wasActionJustPressed(GameAction::InventoryCancel))
            {
                medicalWheelOpen_ = false;
                medicalWheelOptions_.clear();
                gameplayInput.quitRaidJustPressed = false;
                uiMessage_ = "MEDICAL SELECTION CANCELLED";
            }
            else if (input_.wasActionJustReleased(GameAction::Heal))
            {
                commitMedicalWheelSelection();
            }
        }
    }
    else
    {
        medicalWheelOpen_ = false;
        medicalWheelOptions_.clear();
    }
    updateThrowableInput(gameplayInput);
    updateWeaponOpticPointerGate();
    gameplayInput.allowWeaponOptics = !opticAimBlockedUntilRelease_ && !gameplayInput.throwableModal;
    if(gameplayInput.throwableModal || medicalWheelOpen_ || inventoryOverlayState_.isOpen() || tacticalMapOpen_) {
        gameSession_.cancelPlayerControlIntent();
        gameplayInput.meleeHeavyJustPressed = gameplayInput.meleeHeavyHeld = false;
        gameplayInput.cycleFireModeJustPressed=false;gameplayInput.raidReloadIntents.clear();
        gameplayInput.reloadGestureJustPressed=false;
    }
}

void App::updateRaidReloadInput(GameplayInput &input)
{
    // All weapon activities consume the R edges through this one gesture.
    // Never let the old press shortcut start a reload alongside a long hold.
    input.reloadJustPressed=false;
    bool wheelThisFrame=magazineWheelOpen_;
    const auto suppressWheelInput=[&] {
        input.fireJustPressed=input.firePressed=false;input.interactJustPressed=input.interactPressed=false;
        input.reloadJustPressed=input.healJustPressed=input.meleeJustPressed=input.meleePressed=false;
        input.meleeHeavyJustPressed = input.meleeHeavyHeld = false;
        input.sprint=false;input.cycleFireModeJustPressed=false;input.weaponSlotJustPressed.reset();
        input.aimMotionDelta=Vec2{};input.quitRaidJustPressed=false;
        input_.suppressPrimaryPointerUntilRelease();
    };
    if(magazineFireSuppressedUntilRelease_) {
        if(input_.isActionPressed(GameAction::Fire) || input_.isPrimaryPointerPressed())
            input.fireJustPressed=input.firePressed=false;
        else magazineFireSuppressedUntilRelease_=false;
    }
    const auto context=gameSession_.playerGameplayContext();
    const bool available=context.available && windowHasInputFocus_ &&
        !inventoryOverlayState_.isOpen() && !tacticalMapOpen_ && !pauseMenu_.isOpen() &&
        !developerWeaponPanelOpen_ && !developerRangePanelOpen_ &&
        !developerWeaponPanelBlocksGameplayThisFrame_ && !medicalWheelOpen_ &&
        !throwableWheelOpen_ && !selectedThrowable_ && !baseConstructionPanelOpen_ &&
        !basePlacementState_ && !baseFixedFacilityPlacementState_ && !gameFlow_.activeBaseFacility();
    const auto weapon=context.activeWeapon;
    if(!available || !weapon) {
        cancelMagazineWheel();input.cycleFireModeJustPressed=false;input.reloadGestureJustPressed=false;
        return;
    }
    if(reloadGestureWeapon_ && reloadGestureWeapon_!=weapon)cancelMagazineWheel();
    if(input.weaponSlotJustPressed || input.meleeJustPressed || input.meleeHeavyJustPressed || input.sprint ||
        context.controlled) {
        cancelMagazineWheel();return;
    }
    if(magazineWheelOpen_)
        if(const auto sector=quickWheelSector(wheelPointerOffset_))magazineWheelSelectedIndex_=quickWheelPage_*8+*sector;
    double now=static_cast<double>(SDL_GetTicksNS())/1e9;
    for(const auto &edge:input_.reloadTransitions())now=std::max(now,edge.timeSeconds);
    const bool cancelRequested=input_.wasActionJustPressed(GameAction::InventoryCancel) ||
        input_.wasSecondaryPointerJustPressed();
    const auto emit=[&](const std::vector<RaidReloadGestureEvent> &events) {
        for(const auto &event:events) {
            if(event.kind==RaidReloadGestureKind::OpenWheel) {
                wheelThisFrame=true;
                if(cancelRequested) {cancelMagazineWheel();continue;}
                openMagazineWheel(*weapon);
                continue;
            }
            RaidReloadIntent intent;
            intent.expectedWeaponId=reloadGestureWeapon_.value_or(0);
            intent.ageSeconds=static_cast<float>(std::max(0.0,now-event.timeSeconds));
            intent.gestureId=event.gestureId;
            intent.doubleTapSeconds=event.doubleTapSeconds;
            if(event.kind==RaidReloadGestureKind::Selected) {
                if(magazineWheelOpen_ && magazineWheelSelectedIndex_<magazineWheelOptions_.size()) {
                    intent.kind=RaidReloadInputKind::Selected;
                    intent.magazineId=magazineWheelOptions_[magazineWheelSelectedIndex_];
                } else {
                    magazineWheelOpen_=false;magazineWheelOptions_.clear();magazineWheelWeapon_.reset();
                    magazineFireSuppressedUntilRelease_=input_.isActionPressed(GameAction::Fire);
                    continue;
                }
                magazineWheelOpen_=false;magazineWheelOptions_.clear();magazineWheelWeapon_.reset();
                magazineFireSuppressedUntilRelease_=input_.isActionPressed(GameAction::Fire);
            } else {
                intent.kind=event.kind==RaidReloadGestureKind::Automatic ?
                    RaidReloadInputKind::Automatic:RaidReloadInputKind::UpgradeEmergency;
                if(event.kind==RaidReloadGestureKind::Automatic && magazineWheelOpen_) {
                    magazineWheelOpen_=false;magazineWheelOptions_.clear();magazineWheelWeapon_.reset();
                }
            }
            if(input.raidReloadIntents.size()<2)input.raidReloadIntents.push_back(intent);
        }
    };
    const bool cancel=magazineWheelOpen_ && cancelRequested;
    if(cancel) {
        cancelMagazineWheel();input_.suppressPrimaryPointerUntilRelease();
        input.quitRaidJustPressed=false;input.cycleFireModeJustPressed=false;
        uiMessage_="MAGAZINE SELECTION CANCELLED";
        suppressWheelInput();
        return;
    }
    const auto &active=gameSession_.playerActionState().active();
    const bool unrelated=active && !std::holds_alternative<ReloadRaidAction>(*active) &&
        !std::holds_alternative<ChamberRaidAction>(*active);
    for(const auto &edge:input_.reloadTransitions()) {
        if(edge.pressed) {
            if(unrelated)reloadGesture_.cancel(false);
            reloadGestureWeapon_=weapon;
            emit(reloadGesture_.press(edge.timeSeconds,active.has_value() || !input.raidReloadIntents.empty()));
        } else emit(reloadGesture_.release(edge.timeSeconds));
    }
    emit(reloadGesture_.advance(now));
    if(wheelThisFrame) {
        gameSession_.cancelPlayerControlIntent();
        if(const auto sector=quickWheelSector(wheelPointerOffset_))magazineWheelSelectedIndex_=quickWheelPage_*8+*sector;
        suppressWheelInput();
    }
}

void App::updateMedicalWheelSelection()
{
    if(!medicalWheelOpen_)return;
    if(const auto sector=quickWheelSector(wheelPointerOffset_))medicalWheelSelectedIndex_=quickWheelPage_*8+*sector;
}

void App::commitMedicalWheelSelection()
{
    if (!medicalWheelOpen_ || medicalWheelSelectedIndex_ >= medicalWheelOptions_.size())
    {
        medicalWheelOpen_ = false;
        medicalWheelOptions_.clear();
        return;
    }
    const AssetInstanceId selected =
        medicalWheelOptions_[medicalWheelSelectedIndex_];
    medicalWheelOpen_ = false;
    medicalWheelOptions_.clear();
    if (gameSession_.startAlphaMedical(selected))
    {
        uiMessage_ = "MEDICAL ACTION STARTED";
    }
    else
    {
        uiMessage_ = "SELECTED MEDICAL ITEM IS NOT APPLICABLE";
    }
}
