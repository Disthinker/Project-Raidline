#include "app.h"
#include "ui_field_item_info.h"
#include <cmath>
#include "content_registry.h"
#include "ui_localization.h"
#include <algorithm>

std::vector<UiTownNeeds::Row> App::needRows() const {
    const auto &profile = gameSession_.profileForInventoryPresentation();
    const auto &content = publishedContentRegistry();
    auto needs = projectTownNeeds(profile,content);
    std::vector<UiTownNeeds::Row> rows;
    const auto lang = uiTextRenderer_.language();
    for (const auto &def : content.items()) {
        const auto &n = needs[def.definitionId];
        const auto &id = def.definitionId.value();
        auto name = localizeUiText(lang,def.displayName);
        if (lang == UiLanguage::SimplifiedChinese) {
            if (id == "item.loot.industrial_fasteners") name="工业紧固件";
            if (id == "item.loot.cleaning_supplies") name="清洁用品";
            if (id == "item.loot.electronics") name="电子元件";
            if (id == "item.loot.canned_meal") name="罐装餐食";
            if (id == "item.loot.sealed_water") name="密封饮用水";
        }
        if (n.required>n.base+n.carried && def.baseContribution &&
            id!="item.loot.canned_meal" && n.required>n.reserve)
            name+=lang==UiLanguage::SimplifiedChinese?" · 可替代":" (alternative)";
        rows.push_back({std::string(id),name,n.base,n.carried,n.required,n.reserve});
    }
    return rows;
}

bool App::routeNeeds(const SDL_Event &e) {
    if (!fieldKitActive() || pauseMenu_.isOpen() || profileDetailsAsset_ ||
        profileContextMenu_ || inventoryWeaponComponentsOpen_ || !windowHasInputFocus_) {
        needsOpen_=false;
        return false;
    }
    if (!needsOpen_) {
        if (e.type!=SDL_EVENT_KEY_DOWN || e.key.repeat || e.key.scancode!=SDL_SCANCODE_N ||
            profileInventoryInteraction_.pointerGestureActive() || uiPointerPressed_ ||
            !pendingInventoryUiEvents_.empty() || profileUiBusy()) return false;
        needsPanel_.open();
        fieldKitOpenProgress_=1.f;
        needsOpen_=true;
        needsPointer_.reset();
        clearProfileItemContext();
        return true;
    }
    switch(e.type) {
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP: needsPointer_=SDL_FPoint{e.button.x,e.button.y}; break;
    case SDL_EVENT_MOUSE_MOTION: needsPointer_=SDL_FPoint{e.motion.x,e.motion.y}; break;
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP:
    case SDL_EVENT_MOUSE_WHEEL: break;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
    case SDL_EVENT_WINDOW_RESIZED: needsOpen_=false; return false;
    case SDL_EVENT_WINDOW_MOUSE_LEAVE: needsPointer_.reset(); needsPanel_.open(); return false;
    default: return false;
    }
    if (needsPointer_ && (needsPointer_->x<0 || needsPointer_->y<0 ||
                         needsPointer_->x>=1280 || needsPointer_->y>=720)) needsPointer_.reset();
    // A raid projection is read-only. Navigation and exit remain live.
    if (raidFieldKitOpen() &&
        ((e.type==SDL_EVENT_KEY_DOWN && (e.key.key==SDLK_RETURN || e.key.key==SDLK_KP_ENTER)) ||
         ((e.type==SDL_EVENT_MOUSE_BUTTON_DOWN || e.type==SDL_EVENT_MOUSE_BUTTON_UP) &&
          needsPointer_ && needsPointer_->y>=244 && needsPointer_->y<564))) {
        return true;
    }
    const auto rows=needRows();
    const auto action=needsPanel_.handle(e,rows,needsPointer_);
    if (action.kind==UiTownNeeds::Kind::Close) {
        needsOpen_=false;
        input_.suppressPrimaryPointerUntilRelease();
    } else if (action.kind==UiTownNeeds::Kind::Set || action.kind==UiTownNeeds::Kind::Clear) {
        const int target = action.kind==UiTownNeeds::Kind::Clear ? 0 : action.target;
        if (raidFieldKitOpen() || target<0 || target>9999 || profileUiBusy()) {
            gameAudio_.play(SoundEventId::UiDeny);
            return true;
        }
        submitProfileUi<EconomyReceipt>(
            EconomyCommand{SetSupplyTargetCommand{ItemDefinitionId{action.id},static_cast<std::uint32_t>(target)}},
            nextProfileTransactionId("supply-target"),[this](const EconomyReceipt &receipt){
                if (!receipt.alreadyCommitted)
                    gameAudio_.play(receipt.succeeded?SoundEventId::UiConfirm:SoundEventId::UiDeny);
                if (!receipt.succeeded) uiMessage_=receipt.message;
            });
    }
    return true;
}

void App::drawNeeds() {
    if (!needsOpen_) return;
    if (!fieldKitActive() || pauseMenu_.isOpen() || !windowHasInputFocus_) {
        needsOpen_=false;
        return;
    }
    const auto rows=needRows();
    uiTextRenderer_.setPixelStyle(true);
    needsPanel_.draw(renderer_,uiTextRenderer_,rows,needsPointer_);
    // Use the ledger's unused binding margin. No hit boxes or quantities depend on art.
    if (!needsPanel_.editing()) {
        const auto filter = needsPanel_.filter();
        int index = -needsPanel_.offset();
        for (const auto &row : rows) {
            if (row.id.empty() ||
                (filter == UiTownNeeds::Filter::Missing && !UiTownNeeds::missing(row)) ||
                (filter == UiTownNeeds::Filter::Reserve && row.reserve <= 0)) continue;
            if (index >= 8) break;
            const int slot = index++;
            if (slot < 0) continue;
            const ItemDefinitionId id{row.id};
            const auto *icon = inventoryIconFor(id);
            if (!icon || !icon->valid()) continue;
            const auto &definition = publishedContentRegistry().item(id);
            const SDL_FRect box{266,249 + 40.f*slot,26,30};
            auto *texture = icon->get();
            if (ui_field_item_info::drawGridIcon(renderer_,texture,definition,box,0)) continue;
            const auto src = icon->contentBounds();
            if (src.w <= 0 || src.h <= 0) continue;
            const float k = std::min(box.w/src.w,box.h/src.h);
            const float w = std::round(src.w*k), h = std::round(src.h*k);
            const SDL_FRect dst{box.x+std::floor((box.w-w)/2),box.y+std::floor((box.h-h)/2),w,h};
            SDL_ScaleMode old{};
            SDL_GetTextureScaleMode(texture,&old);
            SDL_SetTextureScaleMode(texture,SDL_SCALEMODE_NEAREST);
            SDL_RenderTexture(renderer_,texture,&src,&dst);
            SDL_SetTextureScaleMode(texture,old);
        }
    }
    if (raidFieldKitOpen()) {
        SDL_SetRenderDrawColor(renderer_,248,220,153,255);
        uiTextRenderer_.renderBox(renderer_,{300,64,680,28},
            uiTextRenderer_.language()==UiLanguage::SimplifiedChinese ?
            "远征中仅查看，返回基地后可调整储备" : "Read only during raids. Edit at base.",
            {15,UiTextAlign::Center,1});
    }
    uiTextRenderer_.setPixelStyle(false);
}
