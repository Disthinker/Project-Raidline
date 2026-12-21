#include "app.h"
#include "ui_field_item_info.h"
#include <algorithm>
#include <fmt/core.h>

namespace {
using Control = UiBaseSupplyControl;
using Tab = UiBaseSupplyTab;
const char *tabName(Tab tab) {
    switch (tab) {
    case Tab::Purchase: return "BUY";
    case Tab::Recycle: return "RECYCLE";
    default: return "MAINT.";
    }
}
}

namespace {
MerchantTradeCommand merchantOrder(const UiMerchant::Request &r)
{
    return {r.definition, r.instance, r.stash ? ProfileContainerId::stash()
                                             : ProfileContainerId::compartment(r.owner, 0),
            r.quantity, r.unitPrice};
}

std::string merchantReason(const MerchantLimit &limit, UiLanguage language)
{
    if (language == UiLanguage::SimplifiedChinese) return limit.message;
    if (limit.message == "单次数量上限") return "Maximum 999";
    if (limit.message == "资金不足") return "Insufficient funds";
    if (limit.message == "库存上限") return "Not enough items";
    if (limit.message == "仓库空间不足") return "Stash full";
    if (limit.message == "背包空间不足") return "Backpack full";
    if (limit.message == "资金已达上限") return "Wallet full";
    if (limit.error == DomainErrorCode::StaleRevision) return "Select again to refresh the price";
    return "Trade unavailable";
}
}

UiMerchant::View App::merchantView()
{
    const auto &p = gameSession_.profile();
    const auto lang = uiTextRenderer_.language();
    if (!merchantProjection_ || merchantProjection_->revision != p.revision ||
        merchantProjection_->profile != p.profileId || merchantProjection_->language != lang)
        merchantProjection_ = projectUiMerchant(p, publishedContentRegistry(), lang);

    return {*merchantProjection_, [this, lang](const UiMerchant::Request &r) -> UiMerchant::Limit {
        const auto &live = gameSession_.profile();
        if (r.revision != live.revision)
            return {0, lang == UiLanguage::SimplifiedChinese ? "物品已变动，请重新选择" : "Select again"};
        const auto limit = queryMerchantLimit(live, publishedContentRegistry(), merchantOrder(r));
        return {limit.maximum, merchantReason(limit, lang)};
    }, profileUiBusy()};
}

void App::returnToMerchant()
{
    merchantServices_ = false;
    merchant_.cancelPointer();
    pendingSupplyEvents_.clear();
    supplyUi_.reset();
    supplyRowsRevision_.reset();
    uiMessage_.clear();
    input_.suppressPrimaryPointerUntilRelease();
}

void App::handleMerchantAction(const UiMerchant::Result &result)
{
    using Action = UiMerchant::Action;
    switch (result.action) {
    case Action::None:
        return;
    case Action::Close:
        gameFlow_.closeBaseFacility();
        resetBaseSupplyUi();
        uiMessage_.clear();
        input_.suppressPrimaryPointerUntilRelease();
        return;
    case Action::Services:
        merchantServices_ = true;
        merchant_.cancelPointer();
        supplyUi_.selectTab(Tab::Maintenance);
        uiMessage_.clear();
        refreshBaseSupplyRows(true);
        return;
    case Action::Trade:
        break;
    }

    const auto &r = result.request;
    const auto &p = gameSession_.profile();
    const bool zh = uiTextRenderer_.language() == UiLanguage::SimplifiedChinese;
    if (!merchantProjection_ || merchantProjection_->profile != p.profileId || r.revision != p.revision) {
        merchant_.finish(false, zh ? "物品已变动，请重新选择" : "Select again");
        return;
    }
    // Submit once for the entire order. Only a successful persistence receipt can
    // close the dialog and expose new funds or a changed inventory to the player.
    submitProfileUi<EconomyReceipt>(EconomyCommand{merchantOrder(r)}, nextProfileTransactionId("merchant"),
        [this, zh](const EconomyReceipt &receipt) {
            const auto failure = zh ? "交易未完成，请检查存档后重试" : "Trade failed. Check save and retry.";
            merchant_.finish(receipt.succeeded, receipt.succeeded ? "" : failure);
            merchantProjection_.reset();
            supplyRowsRevision_.reset();
            if (!receipt.alreadyCommitted)
                gameAudio_.play(receipt.succeeded ? SoundEventId::UiConfirm : SoundEventId::UiDeny);
        });
}

bool App::drawMerchantItem(const UiMerchantItem &item, SDL_FRect bounds)
{
    const auto &content = publishedContentRegistry();
    const auto &def = content.item(item.definition);
    const auto *assembled = !def.weaponUse ? nullptr : item.instance
        ? gunsmithArt_.sprite(renderer_, gameSession_.profile(), content, item.instance)
        : gunsmithArt_.preview(renderer_,item.definition.value(),{});
    const auto *image = assembled ? &assembled->texture : inventoryIconFor(item.definition);
    if (!image || !image->valid()) return false;
    if (ui_field_item_info::drawGridIcon(renderer_,image->get(),def,bounds,static_cast<int>(item.orientation))) return true;
    const auto source = assembled ? assembled->content : image->contentBounds();
    const auto fit = fitInventoryTexture(source.w, source.h, {bounds.x, bounds.y, bounds.w, bounds.h},
                                         item.orientation, 0.F);
    const SDL_FRect dest{fit.x, fit.y, fit.width, fit.height};
    SDL_ScaleMode prior{};
    SDL_GetTextureScaleMode(image->get(), &prior);
    SDL_SetTextureScaleMode(image->get(), SDL_SCALEMODE_NEAREST);
    const bool drawn=SDL_RenderTextureRotated(renderer_, image->get(), &source, &dest,
                                    90.0 * static_cast<int>(item.orientation), nullptr, SDL_FLIP_NONE);
    SDL_SetTextureScaleMode(image->get(), prior);
    return drawn;
}

void App::refreshBaseSupplyRows(bool force) {
    const auto &p = gameSession_.profile();
    if (force || supplyRowsRevision_ != p.revision || supplyRowsProfile_ != p.profileId ||
        supplyRowsLanguage_ != uiTextRenderer_.language() || supplyRowsTab_ != supplyUi_.tab || supplyRowsSelection_ != supplyUi_.selection) {
        // Purchase rows are a pure projection of the immutable published catalogue
        // and locale. Reconcile every input against live state without localising
        // hundreds of static names again on pointer down, up and selection.
        if (supplyUi_.tab != Tab::Purchase || supplyRows_.empty() ||
            supplyRowsTab_ != Tab::Purchase || supplyRowsLanguage_ != uiTextRenderer_.language())
            supplyRows_ = projectUiBaseSupplyRows(p, publishedContentRegistry(), supplyUi_.tab, uiTextRenderer_.language());
        supplyRowsRevision_ = p.revision;
        supplyRowsProfile_ = p.profileId;
        supplyRowsLanguage_ = uiTextRenderer_.language();
        supplyRowsTab_ = supplyUi_.tab;
        supplyUi_.reconcile(supplyRows_);
        supplyRowsSelection_ = supplyUi_.selection;
        supplyReliefEligible_ = isReliefEligible(p, publishedContentRegistry());
        supplyMaintenancePlan_.reset(); supplyCollectionPlan_.reset();
        if (supplyUi_.tab == Tab::Maintenance) {
            if (p.gunsmithMaintenanceJob) supplyCollectionPlan_ = queryGunsmithCollection(p, publishedContentRegistry());
            else if (supplyUi_.selection) supplyMaintenancePlan_ = queryGunsmithMaintenance(p, publishedContentRegistry(), {supplyUi_.selection->instanceId});
        }
    }
}
void App::resetBaseSupplyUi() {
    merchant_.reset();
    merchantServices_ = false;
    merchantProjection_.reset();
    supplyUi_.reset(); pendingSupplyEvents_.clear(); supplyRows_.clear(); supplyRowsRevision_.reset();
    if (weaponComponentsOpen_) resetWeaponComponentsUi();
    weaponComponentsOpen_ = false;
}
void App::handleBaseSupplyEvent(const UiBaseSupplyEvent &event) {
    if(profileUiBusy())return;
    if (gameFlow_.state() != GameFlowState::Base || gameFlow_.activeBaseFacility() != BaseFacilityKind::Supply ||
        inventoryOverlayState_.isOpen() || pauseMenu_.isOpen() || !windowHasInputFocus_) {
        supplyUi_.press.reset(); return;
    }
    if (merchantReady_ && !merchantServices_) {
        if (event.kind == UiBaseSupplyEventKind::Key) {
            handleMerchantAction(merchant_.key(merchantView(), event.key, event.repeat, event.shift));
        } else {
            using Pointer = UiMerchant::Pointer;
            const auto kind = event.kind == UiBaseSupplyEventKind::Down ? Pointer::Down :
                              event.kind == UiBaseSupplyEventKind::Up ? Pointer::Up :
                              event.kind == UiBaseSupplyEventKind::Move ? Pointer::Move : Pointer::Wheel;
            handleMerchantAction(merchant_.pointer(merchantView(), {kind, event.position, event.pageDelta}));
        }
        return;
    }
    if (event.kind == UiBaseSupplyEventKind::Key) return;
    if (weaponComponentsOpen_) {
        const auto kind = event.kind == UiBaseSupplyEventKind::Down ? UiComponentEventKind::Down :
            event.kind == UiBaseSupplyEventKind::Up ? UiComponentEventKind::Up :
            event.kind == UiBaseSupplyEventKind::Move ? UiComponentEventKind::Move : UiComponentEventKind::Wheel;
        handleWeaponComponentsEvent(kind, event.position, event.pageDelta);
        return;
    }
    // Input is infrequent; re-read sources even if an outside caller failed to bump revision.
    refreshBaseSupplyRows(event.kind != UiBaseSupplyEventKind::Move);
    if (event.kind == UiBaseSupplyEventKind::Wheel) {
        supplyUi_.press.reset();
        if (uiContains({540,608,676,48},event.position)) {
            finalFeedbackScroll_ = std::max(0.0F, finalFeedbackScroll_ + event.pageDelta * 2.0F);
            return;
        }
        if (uiContains(uiBaseSupplyListRect(), event.position) && event.pageDelta) {
            supplyUi_.page(event.pageDelta, supplyRows_.size()); uiMessage_.clear();
        }
        return;
    }
    auto hit = hitUiBaseSupply(event.position, supplyUi_, supplyRows_);
    if (merchantServices_ && hit && hit->control == Control::Tab) hit.reset();
    if (hit && hit->control == Control::Main && supplyUi_.tab == Tab::Maintenance && gameSession_.profile().gunsmithMaintenanceJob) {
        const auto *held=gameSession_.profile().assets.find(gameSession_.profile().gunsmithMaintenanceJob->weaponAssetId);
        if (held) hit->key=UiBaseSupplyKey{held->definitionId,held->instanceId};
    }
    if (event.kind == UiBaseSupplyEventKind::Move) {
        if (hit != supplyUi_.press) supplyUi_.press.reset();
        return;
    }
    if (event.kind == UiBaseSupplyEventKind::Down) { supplyUi_.press = hit; return; }
    const auto pressed = supplyUi_.press;
    supplyUi_.press.reset();
    if (!hit || hit != pressed) return;
    switch (hit->control) {
    case Control::Row: supplyUi_.selection = hit->key; uiMessage_.clear(); break;
    case Control::Tab: supplyUi_.selectTab(static_cast<Tab>(hit->index)); supplyRowsRevision_.reset(); uiMessage_.clear(); break;
    case Control::Previous: supplyUi_.page(-1, supplyRows_.size()); uiMessage_.clear(); break;
    case Control::Next: supplyUi_.page(1, supplyRows_.size()); uiMessage_.clear(); break;
    case Control::Close:
        if (merchantServices_) { returnToMerchant(); break; }
        gameFlow_.closeBaseFacility(); resetBaseSupplyUi(); uiMessage_.clear(); input_.suppressPrimaryPointerUntilRelease(); break;
    case Control::Components:
        supplyUi_.selection.reset(); openWeaponComponentsUi(); weaponComponentsOpen_ = true; break;
    case Control::Relief: {
        if (!isReliefEligible(gameSession_.profile(), publishedContentRegistry())) return;
        submitProfileUi<EconomyReceipt>(EconomyCommand{ClaimReliefCommand{nextProfileTransactionId("relief-batch")}},nextProfileTransactionId("claim-relief"),
            [this](const auto &receipt){
                uiMessage_=receipt.succeeded?"RELIEF BATCH ADDED TO STASH":receipt.message;
                gameAudio_.play(receipt.succeeded?SoundEventId::UiConfirm:SoundEventId::UiDeny);
                supplyRowsRevision_.reset();
            });
        break;
    }
    case Control::Main: executeBaseSupplyAction(); break;
    }
}
void App::executeBaseSupplyAction() {
    if(profileUiBusy())return;
    refreshBaseSupplyRows(true);
    const auto &p = gameSession_.profile();
    const auto tab=supplyUi_.tab;
    const auto finish=[this,tab](bool succeeded,std::string message){
        uiMessage_=std::move(message);
        if(succeeded && tab!=Tab::Purchase)supplyUi_.selection.reset();
        supplyUi_.press.reset();supplyRowsRevision_.reset();refreshBaseSupplyRows();
        gameAudio_.play(succeeded?SoundEventId::UiConfirm:SoundEventId::UiDeny);
    };
    if(tab==Tab::Maintenance && p.gunsmithMaintenanceJob) {
        submitProfileUi<GunsmithCollectionReceipt>(ProfileUiCollectGunsmithCommand{},nextProfileTransactionId("collect-gunsmith"),
            [finish](const auto &r){finish(r.succeeded,r.succeeded?"SERVICED WEAPON COLLECTED":r.message);});
    } else {
        if(!supplyUi_.selection)return;
        const auto selected=*supplyUi_.selection;
        const auto row=std::find_if(supplyRows_.begin(),supplyRows_.end(),[&](const auto &r){return r.key==selected;});
        if(row==supplyRows_.end()){supplyUi_.selection.reset();uiMessage_="ITEM STATE CHANGED";return;}
        if(tab==Tab::Maintenance) {
            submitProfileUi<GunsmithMaintenanceReceipt>(StartGunsmithMaintenanceCommand{selected.instanceId},nextProfileTransactionId("start-gunsmith"),
                [finish](const auto &r){finish(r.succeeded,r.succeeded?fmt::format("WEAPON FULLY SERVICED | PAID {}",r.currencyPaid):r.message);});
        } else {
            const auto command=tab==Tab::Purchase?EconomyCommand{PurchaseCommand{selected.definitionId,row->quantity}}:EconomyCommand{RecycleCommand{selected.instanceId}};
            submitProfileUi<EconomyReceipt>(command,nextProfileTransactionId(tab==Tab::Purchase?"purchase":"recycle"),
                [this,finish,tab](const auto &r){finish(r.succeeded,r.succeeded?fmt::format("{} | CURRENCY {}",tab==Tab::Purchase?"PURCHASED":"RECYCLED",gameSession_.profile().currency):r.message);});
        }
    }

}

void App::renderBaseSupplyImage(const ItemDefinitionId &id, const SDL_FRect &bounds) {
    const auto &d = publishedContentRegistry().item(id);
    if (d.weaponUse) {
        if (const auto* image=gunsmithArt_.preview(renderer_,id.value(),{})) {
            const auto placed=UiGunsmithArt::place(*image,bounds);
            SDL_RenderTexture(renderer_,image->texture.get(),&image->content,&placed);
            return;
        }
    }
    const Texture *texture = inventoryIconFor(id);
    if (!texture && (d.smokeUse || d.fireZoneUse || d.alarmUse)) {
        renderAreaThrowableIcon(d, bounds, 255);
        return;
    }
    if (texture && texture->valid()) {
        const auto source = texture->contentBounds();
        const auto fit = fitInventoryTexture(source.w, source.h, {bounds.x, bounds.y, bounds.w, bounds.h}, ItemOrientation::Degrees0, 1);
        const SDL_FRect destination{fit.x, fit.y, fit.width, fit.height};
        SDL_RenderTexture(renderer_, texture->get(), &source, &destination);
    } else {
        SDL_SetRenderDrawColor(renderer_, 44, 59, 58, 255); SDL_RenderFillRect(renderer_, &bounds);
        SDL_SetRenderDrawColor(renderer_, 164, 184, 176, 255);
        uiTextRenderer_.renderBox(renderer_, {bounds.x+3,bounds.y+bounds.h/2-9,bounds.w-6,20},
            bounds.w < 100 ? "—" : compactUiItemName(d, uiTextRenderer_.language()), {12,UiTextAlign::Center,1});
    }
}

void App::renderBaseSupply() {
    if (merchantReady_ && !merchantServices_) {
        if (merchant_.draw(merchantView(), [this](const UiMerchantItem &item, SDL_FRect rect) {
                return drawMerchantItem(item, rect);
            })) return;
        SDL_Log("Merchant render failed, using standard supply and recovery");
        merchantReady_ = false;
        resetBaseSupplyUi();
    }
    refreshBaseSupplyRows();
    const auto &p = gameSession_.profile(); const auto &c = publishedContentRegistry();
    const auto drawSupplyItem=[&](const UiBaseSupplyKey& key,SDL_FRect box) {
        if (key.instanceId && c.item(key.definitionId).weaponUse) {
            if (const auto* image=gunsmithArt_.sprite(renderer_,p,c,key.instanceId)) {
                const auto placed=UiGunsmithArt::place(*image,box);
                SDL_RenderTexture(renderer_,image->texture.get(),&image->content,&placed);
                return;
            }
        }
        renderBaseSupplyImage(key.definitionId,box);
    };
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
    const SDL_FRect panel{40,70,1200,600}, detail{636,190,580,354};
    SDL_SetRenderDrawColor(renderer_, 21,29,31,252); SDL_RenderFillRect(renderer_, &panel);
    SDL_SetRenderDrawColor(renderer_, 69,88,87,255); SDL_RenderRect(renderer_, &panel);
    SDL_SetRenderDrawColor(renderer_, 27,38,40,255); SDL_RenderFillRect(renderer_, &detail);
    const auto text = [&](SDL_FRect box, std::string_view value, int size=14, UiTextAlign align=UiTextAlign::Left, int lines=0) {
        SDL_SetRenderDrawColor(renderer_, 222,231,226,255); uiTextRenderer_.renderBox(renderer_,box,value,{size,align,lines});
    };
    const auto button = [&](Control control, const char *label, bool enabled=true, bool danger=false) {
        renderFoundationButton(3200+static_cast<int>(control),uiBaseSupplyControlRect(control),label,enabled,danger,false,{},14);
    };
    text({64,88,520,34},"SUPPLY & RECOVERY",22);
    text({760,92,310,26},fmt::format("CURRENCY {}",p.currency),16,UiTextAlign::Right);
    const bool zh = uiTextRenderer_.language() == UiLanguage::SimplifiedChinese;
    button(Control::Close, merchantServices_ ? (zh ? "返回商店" : "Back to shop") : "CLOSE SUPPLY");
    const auto operations = projectBaseOperations(p.baseResources,c.baseOperations(),previewBaseRationPolicy(p).dailyDemand);
    const char *tier = operations.tier == BaseOperationalTier::Supported ? "SUPPORTED" : operations.tier == BaseOperationalTier::Stable ? "STABLE" : operations.tier == BaseOperationalTier::Strained ? "STRAINED" : "CRITICAL";
    constexpr const char *resources[]{"FOOD","HYGIENE","MORALE","SECURITY"};
    text({648,148,568,22},fmt::format("BASE OPERATIONS {} | LIMITING {}",tier,resources[static_cast<std::size_t>(operations.limitingResource)]),12,UiTextAlign::Right);
    if (merchantServices_)
        text({64,140,548,36}, zh ? "维修与其他服务" : "Maintenance and services", 17);
    else for (std::size_t i=0;i<3;++i) renderFoundationButton(3220+static_cast<int>(i),uiBaseSupplyTabRect(i),tabName(static_cast<Tab>(i)),true,false,static_cast<std::size_t>(supplyUi_.tab)==i,{},14);
    const auto first=supplyUi_.currentPage()*kUiBaseSupplyPageSize;
    for (std::size_t i=0;i<kUiBaseSupplyPageSize && first+i<supplyRows_.size();++i) {
        const auto &row=supplyRows_[first+i]; const auto box=uiBaseSupplyRowRect(i);
        renderFoundationButton(3240+static_cast<int>(i),box,"",true,false,supplyUi_.selection==row.key,{},14);
        drawSupplyItem(row.key,{box.x+14,box.y+5,52,32});
        text({box.x+78,box.y+10,262,22},row.shortName,14,UiTextAlign::Left,1);
        const auto price=row.quote?fmt::format("{}",*row.quote):"—";
        text({box.x+346,box.y+11,190,20},fmt::format("{}x{}   {}",row.relief?"* ":"",row.quantity,price),12,UiTextAlign::Right,1);
    }
    if (supplyRows_.empty()) text({84,302,508,54},"NO ITEMS IN THIS LIST",14,UiTextAlign::Center);
    button(Control::Previous,"PREV",supplyUi_.currentPage()>0);
    button(Control::Next,"NEXT",supplyUi_.currentPage()+1<uiBaseSupplyPageCount(supplyRows_.size()));
    text({204,558,268,22},fmt::format("PAGE {}/{}",supplyUi_.currentPage()+1,uiBaseSupplyPageCount(supplyRows_.size())),12,UiTextAlign::Center);

    const UiBaseSupplyRow *selected=nullptr;
    for (const auto &row:supplyRows_) if(supplyUi_.selection==row.key) selected=&row;
    bool enabled=selected!=nullptr;
    const char *action=supplyUi_.tab==Tab::Purchase?"BUY SELECTED ITEM":supplyUi_.tab==Tab::Recycle?"RECYCLE SELECTED":"START FULL MAINTENANCE";
    std::string status;
    if (supplyUi_.tab==Tab::Maintenance && p.gunsmithMaintenanceJob) {
        const auto &plan=*supplyCollectionPlan_;enabled=plan.canCommit;action="COLLECT SERVICED WEAPON";
        const auto *asset=p.assets.find(p.gunsmithMaintenanceJob->weaponAssetId);
        text({656,200,540,42},"HELD MAINTENANCE WEAPON",18);
        if(asset) {drawSupplyItem({asset->definitionId,asset->instanceId},{672,248,508,124});text({656,388,540,40},c.item(asset->definitionId).displayName,16);}
        status=plan.canCommit?"GUNSMITH READY | COLLECT TO STASH":plan.message;
    } else if (selected) {
        const auto &d=c.item(selected->key.definitionId);
        text({656,200,540,42},d.displayName,18);
        drawSupplyItem(selected->key,{672,248,508,124});
        text({656,386,260,26},fmt::format("QUANTITY {}",selected->quantity));
        text({916,386,280,26},selected->quote?fmt::format("TOTAL {}",*selected->quote):"TOTAL —",18,UiTextAlign::Right);
        if (supplyUi_.tab==Tab::Purchase) status="SELECT THEN PURCHASE | DELIVERED TO STASH";
        else if(supplyUi_.tab==Tab::Recycle) {
            status=selected->relief?"RELIEF-LOCKED":"RECYCLE WHOLE ITEM OR STACK";
            if(selected->componentValue)status+=fmt::format("\nINCLUDES COMPONENTS | {}",selected->componentValue);
        } else {
            const auto &plan=*supplyMaintenancePlan_;
            enabled=plan.canCommit; action="START FULL MAINTENANCE";
            status=plan.canCommit?"WEAPON MAINTENANCE\nINSTANT | FULL FACTORY CONDITION":plan.message;
        }
        if(selected->durability)status+=fmt::format("\nCONDITION {:.1f}/{:.1f}",*selected->durability/100.0,selected->maximumDurability/100.0);
    } else {
        text({672,290,508,58},supplyUi_.tab==Tab::Maintenance?"SELECT A STASH WEAPON":"SELECT AN ITEM TO VIEW DETAILS",16,UiTextAlign::Center);
    }
    if (uiPointerInside_ && pointerWorldPosition_ && uiContains({636,140,580,36},*pointerWorldPosition_))
        status="SUPPLY OPERATIONS HELP";
    text({656,430,540,108},status);
    button(Control::Main,action,enabled,supplyUi_.tab==Tab::Recycle);
    button(Control::Relief,supplyReliefEligible_?"CLAIM RELIEF BATCH":"RELIEF NOT REQUIRED",supplyReliefEligible_);
    button(Control::Components,"WEAPON COMPONENTS");
    renderFinalFeedback({540,608,676,48},uiMessage_.empty() ? (merchantServices_ ? (zh ? "Esc 返回商店" : "Esc to shop") :
        "SELECTING DOES NOT TRADE | ESC CLOSE") : uiMessage_,12);
    if (weaponComponentsOpen_) renderWeaponComponents();
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
}
