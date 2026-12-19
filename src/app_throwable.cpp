#include "app.h"
#include "noise_decoy_domain.h"
#include <algorithm>
#include <cmath>
#include <fmt/format.h>

void App::cancelThrowableUi()
{
    throwableWheelOpen_=false;throwableWheelOptions_.clear();selectedThrowable_.reset();
}
void App::updateThrowableInput(GameplayInput &input)
{
    const bool wasModal=throwableWheelOpen_ || selectedThrowable_.has_value();
    const auto *selected = selectedThrowable_
        ? gameSession_.profile().assets.find(*selectedThrowable_) : nullptr;
    const auto *selectedDefinition = selected
        ? &publishedContentRegistry().item(selected->definitionId) : nullptr;
    const bool selectingGrenade = selectedDefinition && selectedDefinition->grenadeUse;
    const bool selectingIllumination = selectedDefinition && selectedDefinition->thrownIlluminationUse;
    const bool selectingSmoke = selectedDefinition && selectedDefinition->smokeUse;
    const bool selectingFireBottle = selectedDefinition && selectedDefinition->fireZoneUse;
    const bool selectingAlarm = selectedDefinition && selectedDefinition->alarmUse;
    const bool right=input_.isSecondaryPointerPressed();
    const bool cancel= input_.wasActionJustPressed(GameAction::InventoryCancel) || (right && !throwableRightWasDown_);
    throwableRightWasDown_=right;
    const bool available=windowHasInputFocus_ && !inventoryOverlayState_.isOpen() && !tacticalMapOpen_ &&
        !medicalWheelOpen_ && !magazineWheelOpen_ && !developerWeaponPanelOpen_ && !developerWeaponPanelBlocksGameplayThisFrame_ &&
        !pauseMenu_.isOpen() && !baseConstructionPanelOpen_ && !basePlacementState_ &&
        !baseFixedFacilityPlacementState_ && !gameFlow_.activeBaseFacility() && gameSession_.canSelectThrowable();
    bool opened=false;
    if(!available){
        if(input_.wasActionJustPressed(GameAction::SelectThrowable) && (gameFlow_.state()==GameFlowState::Base?gameFlow_.baseWorld().grenade().active():gameSession_.world().grenade().active()))
            uiMessage_="LIVE GRENADE | WAIT FOR EXPLOSION";
        cancelThrowableUi();
    }
    else if (wasModal && cancel) {
        cancelThrowableUi();
        if (selectingAlarm) uiMessage_ = "ALARM PLACEMENT CANCELLED";
        else if (selectingFireBottle) uiMessage_ = "FIRE BOTTLE CANCELLED";
        else if (selectingSmoke) uiMessage_ = "SMOKE CANCELLED";
        else if (selectingIllumination) uiMessage_ = "ILLUMINATION CANCELLED";
        else uiMessage_ = selectingGrenade ? "GRENADE CANCELLED" : "DECOY CANCELLED";
    }
    else if(input_.wasActionJustPressed(GameAction::SelectThrowable) && !wasModal){
        if(gameSession_.beginThrowableSelection()){
            throwableWheelOptions_=quickWheelCandidates(gameSession_.profile(),publishedContentRegistry(),UiQuickWheelKind::Throwable);
            if (!gameSession_.ordinaryRaidThrowablesAllowed())
                std::erase_if(throwableWheelOptions_, [&](AssetInstanceId id) {
                    const auto &definition = gameSession_.profile().assets.find(id)->definitionId;
                    return definition == kRaidSmokeItemId || definition == kRaidFireBottleItemId ||
                        definition == kRaidAlarmItemId;
                });
            throwableWheelSelected_=0;quickWheelPage_=0;wheelPointerOffset_={};pendingRelativeAimMotion_={};
            throwableWheelOpen_=true;opened=true;uiMessage_.clear();
        }else uiMessage_=gameSession_.persistenceMessage();
        // The selection edge also interrupts the old F interaction and cannot fire.
        input.throwableModal=true;
    }
    if(throwableWheelOpen_){
        if(const auto sector=quickWheelSector(wheelPointerOffset_))throwableWheelSelected_=quickWheelPage_*8+*sector;
        if(!opened && input_.wasActionJustReleased(GameAction::SelectThrowable)){
            if(throwableWheelSelected_<throwableWheelOptions_.size())selectedThrowable_=throwableWheelOptions_[throwableWheelSelected_];
            else selectedThrowable_.reset();
            throwableWheelOpen_=false;throwableWheelOptions_.clear();
            input_.suppressPrimaryPointerUntilRelease();
        }
    }else if(selectedThrowable_ && !cancel && input_.wasPrimaryPointerJustPressed()){
        const auto id=*selectedThrowable_;
        const Vec2 aim=gameFlow_.state()==GameFlowState::Base
            ? gameFlow_.baseWorld().weaponAimWorldPosition():gameSession_.world().weaponAimWorldPosition();
        const auto receipt=gameSession_.throwThrowable(id,aim,
            {gameSession_.profile().revision,nextProfileTransactionId("throwable-ui")});
        if (!receipt.succeeded) uiMessage_ = receipt.message;
        else if (selectingAlarm) uiMessage_ = "ALARM DEPLOYED";
        else if (selectingFireBottle) uiMessage_ = "FIRE BOTTLE THROWN";
        else if (selectingSmoke) uiMessage_ = "SMOKE THROWN";
        else if (selectingIllumination) uiMessage_ = "ILLUMINATION THROWN";
        else uiMessage_ = selectingGrenade ? "GRENADE THROWN" : "DECOY THROWN";
        cancelThrowableUi();
    }
    input.throwableModal=input.throwableModal || wasModal || throwableWheelOpen_ || selectedThrowable_.has_value();
    if(input.throwableModal){
        input.sprint=input.aimDownSights=false;
        input.reloadJustPressed=input.healJustPressed=input.interactPressed=input.interactJustPressed=false;
        input.cycleFireModeJustPressed=false;input.raidReloadIntents.clear();
        input.reloadGestureJustPressed=false;
        input.weaponSlotJustPressed.reset();input.meleePressed=input.meleeJustPressed=false;
        input.meleeHeavyJustPressed = input.meleeHeavyHeld = false;
        input.quitRaidJustPressed=false;input_.suppressPrimaryPointerUntilRelease();
    }
    if(throwableWheelOpen_)input.aimMotionDelta=Vec2{};
}
void App::renderThrowableUi()
{
    if(!gameSession_.playerGameplayContext().available ||
       inventoryOverlayState_.isOpen() || tacticalMapOpen_ || developerWeaponPanelOpen_ || developerRangePanelOpen_)return;
    if(throwableWheelOpen_)renderQuickWheel(UiQuickWheelKind::Throwable,throwableWheelOptions_,throwableWheelSelected_);
    else if(selectedThrowable_){
        const SDL_FRect panel{434,424,412,46};uiFinalPanel(renderer_,panel);
        const auto *asset = gameSession_.profile().assets.find(*selectedThrowable_);
        const char *hint = "LEFT CLICK THROW | RIGHT CLICK / ESC CANCEL";
        if (asset && asset->definitionId == kRaidSmokeItemId) hint = "SMOKE · LEFT CLICK THROW | RMB / ESC CANCEL";
        if (asset && asset->definitionId == kRaidFireBottleItemId) hint = "FIRE BOTTLE · LEFT CLICK THROW | RMB / ESC CANCEL";
        if (asset && asset->definitionId == kRaidAlarmItemId) {
            const auto &world=gameSession_.world();
            const auto &use=publishedContentRegistry().item(asset->definitionId).alarmUse;
            if (!world.proximityAlarms().canPlace()) hint="ALARM LIMIT REACHED";
            else hint=world.previewProximityAlarm(world.weaponAimWorldPosition(),*use)
                ? "ALARM · LEFT CLICK PLACE NEARBY | RMB / ESC CANCEL" : "ALARM · AIM AT CLEAR GROUND NEARBY | RMB / ESC CANCEL";
        }
        uiFinalText(renderer_,uiTextRenderer_,{446,430,388,38},hint,13,2);
    }else if(gameFlow_.state()!=GameFlowState::Base && !medicalWheelOpen_ && !magazineWheelOpen_)uiFinalText(renderer_,uiTextRenderer_,{780,666,390,24},"4 THROWABLES | CHEST RIG",12,1);
}
void App::renderEmptyPlayerCorpses(bool useVisibilityField)
{
    const auto context = gameSession_.playerGameplayContext();
    if (!context.available || context.activity.activity == WeaponActionActivity::Raid)
        return;

    const bool base = gameFlow_.state() == GameFlowState::Base;
    for (const BaseCorpseRecord &corpse : gameSession_.profile().baseCorpses)
    {
        if (corpse.activity != context.activity ||
            (useVisibilityField && !base && raidBloodVfx_.hasHeadDeath(corpse.sourceEnemyId)))
            continue;
        const Rect bounds{
            {corpse.position.x - corpse.size.x * 0.5F,
             corpse.position.y - corpse.size.y * 0.5F},
            corpse.size};
        if(useVisibilityField) {
            const Rect shape{{corpse.position.x-corpse.size.x*.34F,corpse.position.y-corpse.size.y*.18F},
                {corpse.size.x*.68F,corpse.size.y*.36F}};
            const bool seen=raidVisibilityV6_.drawRemains(renderer_,"empty/"+corpse.corpseId+"/"+std::to_string(corpse.cycleIndex),
                shape,[&](const SDL_FRect &rect){
                    SDL_SetRenderDrawColor(renderer_,62,67,53,255);SDL_RenderFillRect(renderer_,&rect);
                    SDL_SetRenderDrawColor(renderer_,123,126,101,255);SDL_RenderRect(renderer_,&rect);
                });
            if(seen)renderWorldLabel(shape.position.x,shape.position.y-20.F,"CORPSE EMPTY");
            continue;
        }
        if (!(useVisibilityField ? raidVisibilityV6_.visiblePoint(corpse.position) :
              (base ? gameFlow_.baseWorld().boundsObservable(bounds)
                    : gameSession_.world().raidBoundsObservable(bounds))))
            continue;

        const SDL_FRect body{
            corpse.position.x - corpse.size.x * 0.34F,
            corpse.position.y - corpse.size.y * 0.18F,
            corpse.size.x * 0.68F, corpse.size.y * 0.36F};
        SDL_SetRenderDrawColor(renderer_, 62, 67, 53, 255);
        SDL_RenderFillRect(renderer_, &body);
        SDL_SetRenderDrawColor(renderer_, 123, 126, 101, 255);
        SDL_RenderRect(renderer_, &body);
        renderWorldLabel(body.x, body.y - 20.0F, "CORPSE EMPTY");
    }
}

void App::renderNoiseDecoyWorld()
{
    if(gameFlow_.state()!=GameFlowState::Base && !gameSession_.world().noiseDecoyEnabled() &&
       !gameSession_.world().grenadeEnabled() && explosionSmoke_.activeCount()==0 &&
       !ignition_.activeCount() && !hybridGroundFire_.activeCount() && !flare_.active() &&
       !gameSession_.world().thrownIllumination().active())return;
    const auto draw=[&](const auto &world,const auto &space,const auto &observable) {
    SDL_BlendMode blend;SDL_GetRenderDrawBlendMode(renderer_,&blend);SDL_SetRenderDrawBlendMode(renderer_,SDL_BLENDMODE_BLEND);
    auto marker=[&](Vec2 p,float radius){
        SDL_SetRenderDrawColor(renderer_,224,193,106,230);const SDL_FRect box{p.x-4,p.y-4,8,8};SDL_RenderFillRect(renderer_,&box);
        Vec2 last{p.x+radius,p.y};for(int i=1;i<=24;++i){const float angle=i*6.28318530718F/24;
            const Vec2 next{p.x+std::cos(angle)*radius,p.y+std::sin(angle)*radius};SDL_RenderLine(renderer_,last.x,last.y,next.x,next.y);last=next;}};
    const auto &runtime=world.noiseDecoy();
    if(const auto &f=runtime.flight();f && f->landing.space==space){
        const float progress=std::clamp(static_cast<float>(f->elapsed/f->landing.use.flightSeconds),0.0F,1.0F);
        const Vec2 p{f->landing.origin.x+(f->landing.point.x-f->landing.origin.x)*progress,
                     f->landing.origin.y+(f->landing.point.y-f->landing.origin.y)*progress};
        SDL_SetRenderDrawColor(renderer_,224,193,106,180);SDL_RenderLine(renderer_,f->landing.origin.x,f->landing.origin.y,p.x,p.y);marker(p,5);
    }
    if(const auto &s=runtime.source();s && s->landing.space==space)marker(s->landing.point,8+static_cast<float>(std::fmod(s->elapsed,1.0))*24);
    const auto grenadeVisible=[&](Vec2 p){return observable({{p.x-6,p.y-6},{12,12}});};
    const auto fireVisible=[&](Vec2 p) {
        return useRaidVisibilityV6() ? raidVisibilityV6_.visiblePoint(p) : grenadeVisible(p);
    };
    const auto &walls=playerSmokeGeometry();
    hybridGroundFire_.draw(renderer_,walls,fireVisible,false);
    ignition_.draw(renderer_,walls,fireVisible,false);
    explosionSmoke_.draw(renderer_,grenadeVisible);
    ignition_.draw(renderer_,walls,fireVisible,true);
    hybridGroundFire_.draw(renderer_,walls,fireVisible,true);
    const auto grenadeMarker=[&](Vec2 p,float radius,Uint8 alpha){
        if(!grenadeVisible(p))return;
        SDL_SetRenderDrawColor(renderer_,220,166,103,alpha);
        const SDL_FRect box{p.x-3,p.y-3,6,6};SDL_RenderFillRect(renderer_,&box);
        Vec2 last{p.x+radius,p.y};
        for(int i=1;i<=32;++i){const float angle=i*6.28318530718F/32;
            const Vec2 next{p.x+std::cos(angle)*radius,p.y+std::sin(angle)*radius};
            SDL_RenderLine(renderer_,last.x,last.y,next.x,next.y);last=next;}
    };
    const auto &grenade=world.grenade();
    if(const auto &f=grenade.flight();f && f->landing.space==space){
        const float progress=std::clamp(static_cast<float>(f->elapsed/f->landing.use.flightSeconds),0.0F,1.0F);
        const Vec2 p{f->landing.origin.x+(f->landing.point.x-f->landing.origin.x)*progress,
                     f->landing.origin.y+(f->landing.point.y-f->landing.origin.y)*progress};
        grenadeMarker(p,5,200);
    }
    if(const auto &f=grenade.fuse();f && f->landing.space==space)
        grenadeMarker(f->landing.point,7+static_cast<float>(std::fmod(f->elapsed,0.3))*15,210);
    const auto &illumination = world.thrownIllumination();
    const auto &flight = illumination.flight();
    if (flare_.active() || (flight && flight->landing.space == space)) {
        const bool base = gameFlow_.state() == GameFlowState::Base;
        const auto &view = base ? gameFlow_.baseWorld().observation() : gameSession_.world().raidObservation();
        const bool field = base ? !baseConstructionPanelOpen_ && !basePlacementState_ &&
                                    !baseFixedFacilityPlacementState_ : useRaidVisibilityV6();
        // Reuse the two already occluded source fans and their observer for the
        // whole sprite. Do not rebuild the projection for each spark or wisp.
        std::optional<RaidVisibilityBoundsQuery> fallback;
        if (!field && view.valid) fallback.emplace(view);
        const auto flareVisible = [&](Vec2 point) {
            if (field) return raidVisibilityV6_.visiblePoint(point) ||
                              (view.illumination && view.illumination->pointVisible(point));
            return fallback ? fallback->pointVisible(point) : grenadeVisible(point);
        };
        if (flight && flight->landing.space == space)
            VfxFlare::drawFlight(renderer_, *flight, walls, flareVisible);
        flare_.draw(renderer_, walls, flareVisible);
    }
    if (const auto *source = activeFlareSource(); source && grenadeVisible(source->landing.point)) {
        const auto point = source->landing.point;
        const int seconds = static_cast<int>(std::ceil(source->landing.use.durationSeconds - source->elapsed));
        uiFinalWorldLabel(renderer_, uiTextRenderer_, point.x + 8, point.y + 4,
            fmt::format("{} s", seconds));
    }
    if(selectedThrowable_){
        const auto *asset=gameSession_.profile().assets.find(*selectedThrowable_);
        if(asset){const auto &definition=publishedContentRegistry().item(asset->definitionId);
            if(definition.grenadeUse){
                const auto landing=world.previewGrenade(world.weaponAimWorldPosition(),*definition.grenadeUse);
                if(landing && grenadeVisible(landing->point)){
                    SDL_SetRenderDrawColor(renderer_,220,166,103,130);
                    SDL_RenderLine(renderer_,landing->origin.x,landing->origin.y,landing->point.x,landing->point.y);
                    grenadeMarker(landing->point,12,170);
                }
            } else if (definition.thrownIlluminationUse) {
                const auto landing = world.previewThrownIllumination(
                    world.weaponAimWorldPosition(), *definition.thrownIlluminationUse);
                if (landing && grenadeVisible(landing->point)) {
                    SDL_SetRenderDrawColor(renderer_, 250, 208, 142, 155);
                    SDL_RenderLine(renderer_, landing->origin.x, landing->origin.y,
                        landing->point.x, landing->point.y);
                    const SDL_FRect mark{landing->point.x - 5, landing->point.y - 5, 10, 10};
                    SDL_RenderRect(renderer_, &mark);
                }
            }else{
                const auto &use=definition.noiseDecoyUse;
                const auto landing=use ? world.previewNoiseDecoy(world.weaponAimWorldPosition(),*use):std::nullopt;
                if(landing){SDL_SetRenderDrawColor(renderer_,208,192,123,130);SDL_RenderLine(renderer_,landing->origin.x,landing->origin.y,landing->point.x,landing->point.y);marker(landing->point,12);}
            }
        }
    }
    SDL_SetRenderDrawBlendMode(renderer_,blend);
    };
    if(gameFlow_.state()==GameFlowState::Base) {
        const auto &world=gameFlow_.baseWorld();
        draw(world,world.activeSpaceId(),[&](Rect bounds){return world.boundsObservable(bounds);});
    } else {
        const auto &world=gameSession_.world();
        draw(world,world.activeRaidSpaceId(),[&](Rect bounds){return world.raidBoundsObservable(bounds);});
        renderRaidAreaThrows();
    }
}

void App::renderProfileDecoyDetails(const AssetRecord &asset, const ItemDefinition &definition)
{
    const auto model = projectUiItemDetails(gameSession_.profile(), publishedContentRegistry(), asset.instanceId, uiTextRenderer_.language());
    if (!model) return;
    if (itemDetailsInteraction_.synchronize({asset.instanceId, 0, gameSession_.profile().revision, 0,
        uiTextRenderer_.language(), gameSession_.alphaRaidActive()})) deviceBatteryDrag_.reset();
    uiFinalPanel(renderer_, uiItemDetailsPanel());
    uiFinalTextAt(renderer_, uiTextRenderer_, 70, 96, model->title, 600, 22);
    renderFoundationButton(21000, uiItemDetailsBack(), "BACK TO INVENTORY", true, false, false, {}, 14);
    uiFinalTextAt(renderer_, uiTextRenderer_, 70, 148, model->name, 1120, 20);
    uiFinalPanel(renderer_, {70, 184, 540, 258});
    renderBaseSupplyImage(definition.definitionId, uiItemDetailsImage(model->kind));
    for (std::size_t i = 0; i < model->metrics.size(); ++i) {
        const auto r = uiItemDetailsMetric(model->kind, i);
        uiFinalText(renderer_, uiTextRenderer_, {r.x, r.y, r.w, 23}, model->metrics[i].label, 12, 1, {157, 181, 174, 255});
        uiFinalText(renderer_, uiTextRenderer_, {r.x, r.y + 29, r.w, 31}, model->metrics[i].value, 20);
    }
    uiFinalText(renderer_, uiTextRenderer_, {70, 452, 1120, 31}, model->status, 16, 1, {113, 191, 179, 255});
    for (std::size_t i = 0; i < model->notes.size(); ++i)
        uiFinalText(renderer_, uiTextRenderer_, {84, 300 + static_cast<float>(i) * 34, 512, 34}, model->notes[i], 12, 2);
    renderUiItemDetailsFeedback(renderer_, uiTextRenderer_, itemDetailsInteraction_, model->kind, uiMessage_);
}
