#include "app.h"
#include "ui_raid_search.h"
#include "content_registry.h"
#include "frontier_scene_projection.h"

#include <algorithm>
#include <cmath>
#include <fmt/format.h>

namespace {
constexpr SDL_Color mainText{235,222,196,255}, secondaryText{206,193,168,255};
constexpr SDL_Color brightText{237,231,220,255}, mutedText{185,171,143,255}, selection{230,196,149,255};
constexpr SDL_Color tray{56,51,45,255}, rule{119,102,80,255};
constexpr SDL_Color paperCell{54,52,48,255}, paperLine{93,87,77,255};

void color(SDL_Renderer *renderer, SDL_Color c) {
    SDL_SetRenderDrawColor(renderer,c.r,c.g,c.b,c.a);
}
void fill(SDL_Renderer *renderer, SDL_FRect box, SDL_Color c) {
    color(renderer,c);
    SDL_RenderFillRect(renderer,&box);
}

std::string fieldItemName(const ItemDefinition &def, UiLanguage lang, bool inRaid) {
    if (inRaid && def.category==ItemCategory::Loot) {
        const bool zh=lang==UiLanguage::SimplifiedChinese;
        if (def.definitionId.value()=="item.loot.sealed_water") return zh?"饮用水":"Water";
        if (def.definitionId.value()=="item.loot.toilet_paper") return zh?"卫生纸":"Paper";
        if (!zh && def.definitionId==kFreightCrateSupplyId) return "Components";
        if (!zh && def.definitionId.value()=="item.loot.scrap_parts") return "Scrap";
    }
    return compactUiItemName(def,lang);
}

void emptySearchGrid(SDL_Renderer *renderer, SDL_FRect grid) {
    const auto x=std::round(grid.x+grid.w*.5F), y=std::round(grid.y+grid.h*.5F);
    constexpr SDL_Color edge{148,134,111,255};
    fill(renderer,{x-10,y-6,20,14},edge);
    fill(renderer,{x-8,y-4,16,10},{53,47,37,255});
    fill(renderer,{x-10,y-1,20,2},edge);
    fill(renderer,{x-2,y-3,4,6},edge);
}

void capacityLine(SDL_Renderer *r, SDL_FRect line, int occupied, int capacity) {
    if (capacity<=0) return;
    fill(r,line,{89,76,62,255});
    line.w=std::round(line.w*std::clamp(float(occupied)/capacity,0.f,1.f));
    fill(r,line,{186,94,78,255});
}
void label(SDL_Renderer *renderer, UiTextRenderer &type, SDL_FRect box,
           std::string_view value, int size, SDL_Color c, UiTextAlign align=UiTextAlign::Left, int rows=1) {
    color(renderer,c);
    type.renderBox(renderer,box,value,{size,align,rows});
}
void brackets(SDL_Renderer *renderer, SDL_FRect box, SDL_Color c) {
    for (int edge=0; edge<2; ++edge) {
        const float x=box.x+(edge ? box.w-2 : 0);
        for (int end=0; end<2; ++end) {
            const float y=box.y+(end ? box.h-2 : 0);
            fill(renderer,{x-(edge ? 5.f : 0.f),y,7,2},c);
            fill(renderer,{x,y-(end ? 5.f : 0.f),2,7},c);
        }
    }
}
// Inventory marks for supplies that ship without a catalog thumbnail. They
// never replace a texture or add an entry to the content registry.
void supplyMark(SDL_Renderer *renderer, SDL_FRect area, std::string_view id) {
    const float unit=std::max(1.f,std::floor(std::min(area.w/14,area.h/12)));
    const float x=std::round(area.x+area.w*.5f)-7*unit;
    const float y=std::round(area.y+area.h*.5f)-6*unit;
    const auto block=[&](int col,int row,int w,int h,Uint32 rgb) {
        fill(renderer,{x+unit*col,y+unit*row,unit*w,unit*h},
             {Uint8(rgb>>16),Uint8(rgb>>8),Uint8(rgb),255});
    };
    constexpr Uint32 ink=0x1d1b1b, bone=0xe0d1ad, brass=0xbf8c48, rust=0x875033;
    if (id=="item.loot.freight_crate_key") {
        block(1,1,7,7,ink); block(2,1,5,6,brass); block(1,2,7,4,brass);
        block(2,1,5,1,0xffda83); block(1,2,1,3,bone); block(3,3,3,2,ink);
        for (int i=0;i<6;++i) {
            block(6+i,5+i,3,2,ink); block(6+i,5+i,2,1,0xe7b764);
        }
        block(10,7,2,1,brass); block(12,9,2,1,brass);
        block(1,7,3,3,0x9c4631); block(2,7,2,1,0xe2774c);
    } else if (id=="item.loot.toilet_paper") {
        block(2,2,10,9,ink); block(3,1,8,11,ink);
        block(3,3,8,8,0xa3977e); block(3,3,6,7,bone); block(3,4,1,5,0xffedc9);
        block(2,2,10,2,bone); block(3,1,8,3,0xf2e6c7); block(5,2,4,2,0x61432d);
        block(9,5,3,5,0xc5b999); block(11,8,2,2,bone);
    } else if (id=="item.loot.sealed_water" || id=="item.loot.cleaning_supplies") {
        const bool water=id=="item.loot.sealed_water";
        block(5,0,4,2,water?0x599cac:0xc98643); block(5,2,4,2,0xa7bab2);
        block(3,4,8,8,ink); block(4,3,6,8,water?0x487880:0x969059);
        block(4,4,5,2,0x95bcbb); block(4,6,6,3,bone);
        block(6,7,4,1,water?0x4e8a93:0xae6e39); block(4,4,1,6,0xd8e1d4);
    } else if (id=="item.loot.scrap_parts" || id=="item.loot.industrial_fasteners") {
        block(0,4,7,7,ink); block(1,3,5,7,rust); block(2,4,3,4,ink);
        block(0,3,6,2,brass); block(1,3,4,1,bone);
        for (int i=0;i<4;++i) {
            block(5+i*2,8-i*2,3,3,ink); block(5+i*2,7-i*2,2,2,0xa1a297);
        }
        block(7,7,6,4,0x77624d); block(8,6,4,5,0xb59b72);
        block(8,6,4,1,bone); block(9,8,2,2,ink);
    } else if (id=="item.loot.precision_components" || id=="item.loot.electronics") {
        block(0,2,14,9,ink); block(1,2,12,8,0x477363); block(1,2,12,1,0x84a78b);
        for (int i=2;i<12;i+=2) block(i,9,1,2,0xe2b963);
        block(3,3,6,6,ink); block(4,4,4,4,0x837a65); block(4,4,3,2,bone);
        block(10,4,2,2,0xd59758); block(10,7,2,1,bone); block(1,3,1,4,0x91af83);
    } else if (id=="item.loot.canned_meal" || id=="item.loot.copper_wire_spool") {
        block(2,1,10,11,ink); block(3,2,8,8,rust); block(3,1,8,2,bone);
        block(3,10,8,1,0xa7a18c); block(4,4,5,5,brass);
        for (int i=4;i<10;i+=2) block(3,i,7,1,0xe6985f);
        if (id=="item.loot.canned_meal") block(4,5,5,3,bone);
    } else if (id=="item.loot.raw_intelligence_document" || id=="item.loot.book_basic" ||
               id=="item.loot.armor_repair_blueprint") {
        block(2,1,10,11,ink); block(2,0,9,11,0x905442); block(4,0,7,10,bone);
        for (int i=2;i<8;i+=2) block(5,i,4,1,0x7a6b53);
    } else {
        // Generic sealed parcel. Names and quantities remain authoritative.
        block(0,2,14,10,ink); block(1,2,12,9,0x80573b); block(1,2,10,8,0xae8056);
        block(1,2,12,2,bone); block(5,2,3,9,0xd6aa6d); block(2,6,2,2,bone);
        if (id=="item.loot.first_aid_stock") {
            block(4,5,5,2,0x9b3528); block(6,4,1,5,0x9b3528);
        }
    }
}

class Clip {
    SDL_Renderer *renderer;
    SDL_Rect previous{};
    bool enabled;
public:
    Clip(SDL_Renderer *r, SDL_FRect b) : renderer(r), enabled(SDL_RenderClipEnabled(r)) {
        SDL_GetRenderClipRect(r,&previous);
        SDL_Rect requested{int(b.x),int(b.y),int(b.w),int(b.h)};
        SDL_Rect actual=requested;
        if (enabled && !SDL_GetRectIntersection(&previous,&requested,&actual)) actual={};
        SDL_SetRenderClipRect(r,&actual);
    }
    ~Clip() { SDL_SetRenderClipRect(renderer,enabled ? &previous : nullptr); }
};
}

bool App::fieldKitPageOpen() const {
    return gameFlow_.state()==GameFlowState::Base && !openedBaseGroundContainerId_ &&
        (inventoryOverlayState_.isOpen() || gameFlow_.activeBaseFacility()==BaseFacilityKind::Storage);
}
bool App::raidFieldKitOpen() const {
    return gameFlow_.state()==GameFlowState::Raid && inventoryOverlayState_.isOpen() &&
        gameSession_.world().isAlphaRaidWorld();
}
bool App::fieldKitActive() const {
    return fieldKit_ && !fieldKitLegacy_ && (fieldKitPageOpen() || raidFieldKitOpen());
}

bool App::profileStashInteractive() const {
    return fieldKitPageOpen() && gameFlow_.baseWorld().canAccessStash() &&
        (inventoryOverlayState_.showsExternalContainer() || gameFlow_.activeBaseFacility()==BaseFacilityKind::Storage);
}

void App::syncFieldKitAccess() {
    if (!inventoryOverlayState_.isOpen() || !fieldKitPageOpen()) return;
    const bool access = gameFlow_.baseWorld().canAccessStash();
    if (access == inventoryOverlayState_.showsExternalContainer()) return;

    // The defense simulation can move the player with the inventory still open.
    // Never carry a press, drag, menu or warehouse locator across that boundary.
    if (access) inventoryOverlayState_.openContainerInventory();
    else inventoryOverlayState_.openPlayerInventory();
    const int scroll = profilePresentation_.chestScroll;
    profilePresentation_ = {};
    profilePresentation_.chestScroll = scroll;
    profileInventoryInteraction_.reset();
    clearProfileItemContext();
    profileAssetSelection_.reset();
    fieldKitSelection_.reset();
    fieldKitDetailId_ = 0;
    fieldKitDetailProgress_ = 0;
    profileHoverTab_ = -1;
    profileHoverSeconds_ = 0;
    pendingInventoryUiEvents_.clear();
    pendingProfileRightClicks_.clear();
    if (!access) {
        inventoryWeaponComponentsOpen_ = false;
        resetWeaponComponentsUi();
        profileDetailsAsset_.reset();
        itemDetailsInteraction_ = {};
        deviceBatteryDrag_.reset();
    }
}

void App::updateFieldKitMotion(float dt) {
    const bool open = fieldKitActive();
    if (gameFlow_.state()==GameFlowState::Raid) {
        // Do not keep painting a looted container after close or loss of access.
        if (!open) fieldKitOpenProgress_=0.f;
        else if (fieldKitReducedMotion_ || profileDetailsAsset_ || inventoryWeaponComponentsOpen_ ||
                 profileContextMenu_ || profileInventoryInteraction_.pointerGestureActive())
            fieldKitOpenProgress_=1.f;
        else fieldKitOpenProgress_=std::min(1.f,fieldKitOpenProgress_+std::max(0.f,dt)/.11f);
        return;
    }
    if (!fieldKit_ || fieldKitLegacy_ || gameFlow_.state()!=GameFlowState::Base ||
        openedBaseGroundContainerId_ || (!open && (gameFlow_.activeBaseFacility() ||
        tacticalMapOpen_ || baseConstructionPanelOpen_ || homeFoundingPrompt_ ||
        pauseMenu_.isOpen() || baseSiegeWarningVisible() || baseDefenseResultVisible_))) {
        fieldKitOpenProgress_ = 0.f;
        return;
    }
    if (open && !fieldKitWasOpen_) profilePresentation_.chestScroll = fieldKitCarriedScroll_;
    // Reversing a Tab press keeps the fold at its current height. A real item
    // interaction takes precedence over the reveal and uses the final layout.
    if (fieldKitReducedMotion_ || profileDetailsAsset_ || inventoryWeaponComponentsOpen_ ||
        profileContextMenu_ || profileInventoryInteraction_.pointerGestureActive()) {
        fieldKitOpenProgress_ = open ? 1.f : 0.f;
        return;
    }
    fieldKitOpenProgress_ = fieldKitFoldProgress(fieldKitOpenProgress_, open, dt);
}

void App::renderFieldKitItem(const AssetRecord &asset, SDL_FRect bounds, bool showName, bool showQuantity) {
    const auto &content=publishedContentRegistry();
    const auto &def=content.item(asset.definitionId);
    const auto *assembled=def.weaponUse ? gunsmithArt_.sprite(renderer_,gameSession_.profileForInventoryPresentation(),
                                                              content,asset.instanceId) : nullptr;
    const Texture *image=assembled ? &assembled->texture : inventoryIconFor(asset.definitionId);
    SDL_FRect art=bounds;
    const bool compactLabel=showName && bounds.h>=32;
    if (compactLabel) art.h-=15;
    if (image && image->valid()) {
        const auto source=assembled ? assembled->content : image->contentBounds();
        const auto fit=fitInventoryTexture(source.w,source.h,
            {art.x,art.y,art.w,art.h},asset.orientation,1);
        const SDL_FRect dst{std::round(fit.x),std::round(fit.y),std::round(fit.width),std::round(fit.height)};
        SDL_ScaleMode prior{};
        SDL_GetTextureScaleMode(image->get(),&prior);
        SDL_SetTextureScaleMode(image->get(),SDL_SCALEMODE_NEAREST);
        SDL_RenderTextureRotated(renderer_,image->get(),&source,&dst,
            90.0*static_cast<int>(asset.orientation),nullptr,SDL_FLIP_NONE);
        SDL_SetTextureScaleMode(image->get(),prior);
    } else if (const auto* equipped=std::get_if<EquippedAssetLocation>(&asset.location)) {
        fieldKit_->drawSlotGuide(equipped->slot,art,{209,203,183,255});
    } else if (def.smokeUse || def.fireZoneUse || def.alarmUse) {
        renderAreaThrowableIcon(def,art,255);
    } else if (fieldKitProjection_.inRaid && def.category==ItemCategory::Loot) {
        supplyMark(renderer_,art,def.definitionId.value());
    }
    if (compactLabel) {
        const auto name=fieldItemName(def,uiTextRenderer_.language(),fieldKitProjection_.inRaid);
        const SDL_FRect strip{bounds.x,bounds.y+bounds.h-16,bounds.w,16};
        label(renderer_,uiTextRenderer_,strip,name,11,brightText,UiTextAlign::Center);
    }
    if (showQuantity && asset.quantity>1) {
        const auto value=fmt::format("{}",asset.quantity);
        const float width=std::min(bounds.w,uiTextRenderer_.measure(value,12)+6);
        SDL_FRect qty{bounds.x+bounds.w-width,bounds.y,width,18};
        label(renderer_,uiTextRenderer_,qty,value,12,brightText,UiTextAlign::Center);
    }
    if (showQuantity && asset.currentMaximumDurability>0 && bounds.w>45) {
        const auto ratio=std::clamp(float(asset.currentDurability)/asset.currentMaximumDurability,0.f,1.f);
        fill(renderer_,{bounds.x,bounds.y+bounds.h-2,std::round(bounds.w*ratio),2},
             ratio<.25F ? SDL_Color{240,143,127,255} : SDL_Color{134,160,153,255});
    }
}

void App::renderFieldKitContents(const ProfileState &profile, bool includeStash) {
    const auto &page=fieldKitProjection_;
    const bool zh=uiTextRenderer_.language()==UiLanguage::SimplifiedChinese;
    const auto &content=publishedContentRegistry();
    const auto bounds=[&](std::string_view id){return fieldKit_->bounds(id);};
    const auto text=[&](SDL_FRect b,std::string_view s,int size,SDL_Color c,UiTextAlign a=UiTextAlign::Left){
        label(renderer_,uiTextRenderer_,b,s,size,c,a);
    };
    if (page.inRaid) {
        const auto clock=gameSession_.worldClockProjection();
        const auto location=gameSession_.world().inOutdoorRaidSpace() ?
             (zh?"战区  /  室外":"RAID  /  OUTDOORS") : (zh?"战区  /  室内":"RAID  /  INDOORS");
        text(bounds("location"),fmt::format("{}    {:02}:{:02}",location,clock.hour,clock.minute),
             12,{194,180,163,255});
    } else {
        const auto &world=gameFlow_.baseWorld();
        const auto pos=world.playerPosition();
        const bool town=world.layout().layoutVersion==kFixedHomeTownLayout;
        const bool west=town && !world.townRoom() &&
            std::abs(pos.x - (kHomeTownSurveyCamp.position.x+kHomeTownSurveyCamp.size.x*.5f)) < kHomeTownSurveyCamp.size.x &&
            std::abs(pos.y - (kHomeTownSurveyCamp.position.y+kHomeTownSurveyCamp.size.y*.5f)) < kHomeTownSurveyCamp.size.y;
        text(bounds("location"),west ? (zh?"小镇  /  西口":"TOWN  /  WEST GATE") :
             town ? (zh?"小镇":"TOWN") : (zh?"基地":"BASE"),12,{181,176,170,255});
    }
    const auto stats=bounds("stats");
    if (page.inRaid) {
        const auto &player=gameSession_.world().player();
        const bool critical=player.health()<.3f*player.maxHealth();
        const bool hit=player.impactSlowRemaining()>0.f;
        const auto weight=fmt::format(fmt::runtime(zh?"负重 {:.1f} kg":"LOAD {:.1f} kg"),page.weightGrams/1000.0);
        text(stats,weight,18,brightText,UiTextAlign::Right);
        const float end=stats.x+stats.w-uiTextRenderer_.measure(weight,18)-30;
        if (critical || hit) {
            fill(renderer_,{end-92,stats.y-4,101,35},hit ? SDL_Color{137,48,41,255} : SDL_Color{78,33,31,255});
            fill(renderer_,{end-92,stats.y-4,4,35},{246,101,84,255});
        }
        text({stats.x,stats.y,end-stats.x,stats.h},
             fmt::format(fmt::runtime(zh?"生命 {}":"HP {}"),player.health()),
             18,critical ? SDL_Color{255,165,143,255} : brightText,UiTextAlign::Right);
    } else {
        text(stats,fmt::format(fmt::runtime(zh?"生命 {}    负重 {:.1f} kg":"HP {}    LOAD {:.1f} kg"),
                              profile.currentHealth,page.weightGrams/1000.0),18,brightText,UiTextAlign::Right);
    }
    const auto gear=bounds("equip");
    renderPlayerPreview({gear.x+gear.w-49,gear.y-47,46,43});
    const auto accentItem=[&](AssetInstanceId id, SDL_FRect b) {
        if (id==fieldKitSelection_ || (profileItemHover_.instanceId==id && !profileInventoryInteraction_.pointerGestureActive()))
            brackets(renderer_,b,selection);
        const auto age=SDL_GetTicks()-fieldKitReceiptTick_;
        if (fieldKitReceiptId_==id && age < (fieldKitReducedMotion_ ? 450u : 300u))
            brackets(renderer_,b,fieldKitReceiptSucceeded_ ? SDL_Color{157,207,181,255} : SDL_Color{255,151,134,255});
    };

    const SDL_FPoint cursor{pointerWorldPosition_ ? pointerWorldPosition_->x : -1,
                            pointerWorldPosition_ ? pointerWorldPosition_->y : -1};
    const bool allowSlotHover=fieldKitActive() && windowHasInputFocus_ && uiPointerInside_ && !inventoryWeaponComponentsOpen_ &&
        !profileContextMenu_ && !profileDetailsAsset_ && !pauseMenu_.isOpen();
    for (const auto &slot : page.slots) {
        const auto b=slot.bounds;
        const auto it=page.equipped.find(slot.slot);
        const auto* asset=it==page.equipped.end() ? nullptr : profile.assets.find(it->second);
        const bool hasMag=asset && page.magazines.contains(asset->instanceId);
        const bool hovered=allowSlotHover && SDL_PointInRectFloat(&cursor,&b);
        const bool active=page.inRaid && asset && isWeaponEquipmentSlot(slot.slot) &&
            gameSession_.activeAlphaWeaponSlot()==slot.slot;
        fill(renderer_,b,hovered ? selection : active ? SDL_Color{138,181,155,255} : rule);
        fill(renderer_,{b.x+1,b.y+1,b.w-2,b.h-2},paperCell);
        const auto art=SDL_FRect{b.x+5,b.y+2,b.w-(hasMag ? 33.f : 10.f),b.h-4};
        if (asset) {
            renderFieldKitItem(*asset,art,false,false);
        } else {
            fieldKit_->drawSlotGuide(slot.slot,art,{157,146,125,255});
        }
        const char* shortcut=nullptr;
        switch (slot.slot) {
        case EquipmentSlotKind::PrimaryWeapon: shortcut="1"; break;
        case EquipmentSlotKind::SecondaryWeapon: shortcut="2"; break;
        case EquipmentSlotKind::Sidearm: shortcut="3"; break;
        case EquipmentSlotKind::QuickMelee: shortcut="V"; break;
        default: break;
        }
        if (shortcut) text({b.x+6,b.y+2,16,20},shortcut,12,mutedText);
        if (hovered) {
            std::string caption=localizeUiText(uiTextRenderer_.language(),slot.label);
            if (asset) {
                caption+="  /  ";
                caption+=localizeUiText(uiTextRenderer_.language(),content.item(asset->definitionId).displayName);
            }
            text({gear.x,gear.y+gear.h+1,gear.w,24},caption,12,brightText,UiTextAlign::Center);
        }
        if (!asset) continue;
        if (hasMag) {
            const auto *mag=profile.assets.find(page.magazines.at(asset->instanceId));
            if (mag) {
                renderFieldKitItem(*mag,slot.magazine,false,true);
                accentItem(mag->instanceId,slot.magazine);
            }
        }
        accentItem(asset->instanceId,b);
    }
    const auto drop=bounds("ground-drop");
    if (page.inRaid) {
        // This space is a status strip, never a base drop target.
        const auto pulse=SDL_Color{226,112,91,255};
        fill(renderer_,{drop.x,drop.y,drop.w,2},{112,76,61,255});
        fill(renderer_,{drop.x,drop.y+drop.h,drop.w,2},{75,61,51,255});
        const float x=drop.x+16,y=drop.y+20;
        fill(renderer_,{x,y,12,2},pulse);
        fill(renderer_,{x+10,y-7,3,9},pulse);
        fill(renderer_,{x+13,y-12,3,9},pulse);
        fill(renderer_,{x+16,y-4,3,14},pulse);
        fill(renderer_,{x+19,y+4,3,6},pulse);
        fill(renderer_,{x+22,y,13,2},pulse);
        text({drop.x+58,drop.y+6,drop.w-65,drop.h-6},zh?"战局未暂停":"RAID IN PROGRESS",
             16,{239,174,145,255},UiTextAlign::Center);
    } else {
        fill(renderer_,drop,rule);
        fill(renderer_,{drop.x+2,drop.y+2,drop.w-4,drop.h-4},tray);
        for (float x : {drop.x+9,drop.x+drop.w-13}) {
            fill(renderer_,{x,drop.y+14,4,12},{125,92,65,255});
            fill(renderer_,{x,drop.y+14,4,2},{184,147,98,255});
        }
        text({drop.x,drop.y+8,drop.w,25},"DROP TO BASE GROUND",15,brightText,UiTextAlign::Center);
    }
    const auto personal=bounds("carried-clip");
    const auto searchBox=page.inRaid && page.external ?
        raidline::frontier::box(gameSession_,*page.external) : std::nullopt;
    bool carried=false;
    for (const auto &grid : page.grids) {
        if (!grid.carried && !includeStash && !page.external) continue;
        const auto &v=grid.viewport;
        const auto c=grid.clip;
        const float listX=v.x+v.size.width*v.cellSize+12;
        const float listW=personal.x+personal.w-listX;
        const bool showList=grid.carried && listW>=99 && !grid.items.empty();
        if (grid.carried) {
            carried=true;
            Clip clip(renderer_,personal);
            const int capacity=v.size.width*v.size.height;
            fill(renderer_,{personal.x,v.y-22,4,14},{160,79,64,255});
            text({personal.x+11,v.y-29,personal.w-105,28},grid.heading,17,mainText);
            if (uiTextRenderer_.measure(grid.heading,17) < personal.w-184)
                capacityLine(renderer_,{personal.x+personal.w-158,v.y-16,66,3},grid.occupied,capacity);
            text({personal.x+personal.w-93,v.y-27,90,24},
                 fmt::format("{} / {}{}",grid.occupied,capacity,zh?" 格":""),
                 13,secondaryText,UiTextAlign::Right);
            if (showList) {
                const int limit=std::max(1,int(v.size.height*v.cellSize/24));
                const auto count=std::min(grid.items.size(),static_cast<std::size_t>(limit));
                fill(renderer_,{listX,v.y+2,2,float(count)*24},{110,91,66,255});
                for (std::size_t i=0;i<count;++i) {
                    const auto &item=grid.items[i];
                    const auto *asset=profile.assets.find(item.id);
                    if (!asset) continue;
                    const auto &stored=std::get<StoredAssetLocation>(asset->location);
                    const float y=v.y+float(i)*24;
                    const std::string position=fmt::format("{}{}",char('A'+stored.origin.x),stored.origin.y+1);
                    fill(renderer_,{listX+4,y+23,listW-4,1},{72,65,54,255});
                    text({listX+7,y+3,31,21},position,12,{199,166,119,255});
                    text({listX+36,y,listW-36,24},compactUiItemName(content.item(asset->definitionId),uiTextRenderer_.language()),14,mainText);
                }
            }
        } else {
            std::string_view title=grid.heading;
            if (searchBox) {
                using enum raidline::frontier::BoxKind;
                switch (searchBox->kind) {
                case Storage: title=zh?"储物箱":"Storage"; break;
                case Lockbox: title=zh?"普通锁箱":"Lockbox"; break;
                case SealedFreight: title=zh?"封存货箱":"Sealed crate"; break;
                }
            } else if (page.external && page.lootKind==FieldLootKind::PersonalEffects) {
                if (title=="SCAVENGER CORPSE") title=zh?"枪手遗物袋":"SCAVENGER KIT";
                else if (title=="TEAMMATE CORPSE") title=zh?"队友遗物袋":"TEAMMATE KIT";
                else title=zh?"遗物袋":"PERSONAL EFFECTS";
            }
            text(bounds("stash-title"),title,page.external && !zh ? 16 : 24,mainText);
            const int capacity=v.size.width*v.size.height;
            if (searchBox) {
                if (searchBox->state==raidline::frontier::SearchState::Empty &&
                    gameSession_.raidSearchEmptiedByTransfer(*page.external))
                    text(bounds("stash-count"),zh?"空":"Empty",16,{212,197,169,255},UiTextAlign::Right);
            } else {
                text(bounds("stash-count"),fmt::format("{} / {}{}",grid.occupied,capacity,zh?" 格":""),
                     14,secondaryText,UiTextAlign::Right);
            }
            if (!searchBox && !page.hasReturns && !page.hasLegacy && capacity>0) {
                const auto area=bounds("stash-grid");
                const float indent=page.compartmentCount>1 ? 170.f : 0.f;
                capacityLine(renderer_,{area.x+indent,area.y-20,area.w-indent,3},grid.occupied,capacity);
                if (page.external) {
                    const bool empty=!grid.occupied;
                    const auto caption=empty && page.compartmentCount>1 ? (zh?"本区为空":"COMPARTMENT EMPTY") :
                        empty ? (zh?"已搜空":"EMPTY") :
                        grid.items.empty() ? (zh?"本页为空":"PAGE EMPTY") :
                        !zh && grid.items.size()==1 ? "1 ITEM ON PAGE" :
                        fmt::format(fmt::runtime(zh?"本页  {}  件":"{} ITEMS ON PAGE"),grid.items.size());
                    text({area.x,area.y+area.h+3,area.w,22},caption,13,
                         empty ? SDL_Color{239,165,130,255} : secondaryText,UiTextAlign::Center);
                }
            }
        }
        Clip clip(renderer_,c);
        fill(renderer_,c,paperCell);
        color(renderer_,paperLine);
        const float step=v.cellSize;
        for(float x=v.x+std::ceil((c.x-v.x)/step)*step;x<c.x+c.w;x+=step)
            SDL_RenderLine(renderer_,x,c.y,x,c.y+c.h);
        for(float y=v.y+std::ceil((c.y-v.y)/step)*step;y<c.y+c.h;y+=step)
            SDL_RenderLine(renderer_,c.x,y,c.x+c.w,y);
        if (grid.carried) {
            // Clip the real outer edge only. Scrolling never produces a false rail.
            const SDL_FRect rim{v.x,v.y,v.size.width*step,v.size.height*step};
            color(renderer_,rule);
            SDL_RenderRect(renderer_,&rim);
        } else if (searchBox && searchBox->state==raidline::frontier::SearchState::Empty)
            emptySearchGrid(renderer_,c);
        for(const auto &item:grid.items) {
            // Identification changes without a profile revision. Keep the cached
            // layout but resolve the reveal state on every draw.
            if (page.inRaid && page.external && !grid.carried && !gameSession_.raidSearchKnown(item.id)) {
                ui_raid_search::drawUnknown(renderer_,item.bounds,c,item.id==gameSession_.raidSearchCurrent(),
                                            gameSession_.raidSearchElapsed(),fieldKitReducedMotion_);
                continue;
            }
            if (const auto *asset=profile.assets.find(item.id)) {
                const auto b=item.bounds;
                SDL_FRect inset{b.x+1,b.y+1,b.w-2,b.h-2};
                const bool listed=showList && grid.items.size()<=static_cast<std::size_t>(std::max(1,int(v.size.height*v.cellSize/24)));
                const bool searchLabel=searchBox && !grid.carried && inset.h>=32;
                if (searchLabel) {
                    const auto name=fieldItemName(content.item(asset->definitionId),uiTextRenderer_.language(),true);
                    // A 12 px line needs at least 17 px in UiTextRenderer.
                    text({b.x+3,b.y,b.w-5,17},name,12,{238,228,207,255});
                    inset.y+=16;
                    inset.h-=16;
                }
                renderFieldKitItem(*asset,inset,!listed && !searchLabel,true);
                if (!grid.carried && page.external) {
                    SDL_FRect visible{};
                    if (SDL_GetRectIntersectionFloat(&b,&c,&visible) && (visible.w<b.w || visible.h<b.h)) {
                        const SDL_FRect marker{visible.x+2,visible.y+2,36,15};
                        fill(renderer_,marker,{86,58,44,244});
                        text(marker,zh?"跨页":"CONT.",12,mainText,UiTextAlign::Center);
                    }
                }
                accentItem(item.id,b);
            }
        }
    }
    if (!carried && !page.equipped.contains(EquipmentSlotKind::ChestRig) && !page.equipped.contains(EquipmentSlotKind::Backpack))
        text(personal,"NO CARRIED CONTAINER",16,secondaryText);
    if (page.maxScroll>0) {
        const auto thumb=std::max(24.f,personal.h*personal.h/(personal.h+page.maxScroll));
        fill(renderer_,{personal.x+personal.w+4,personal.y,3,personal.h},{69,59,48,255});
        fill(renderer_,{personal.x+personal.w+4,personal.y+(personal.h-thumb)*page.view.chestScroll/page.maxScroll,3,thumb},secondaryText);
    }
    const auto footer=bounds("footer");
    text(footer,zh?"拖放    R 旋转    右键 操作    Tab 收起":"Drag    R Rotate    RMB Actions    Tab Close",14,brightText);
    if (includeStash || page.external)
        text(footer,zh?"F 快速转移    PgUp / PgDn 翻页":"F Quick transfer    PgUp / PgDn Pages",
             14,brightText,UiTextAlign::Right);
    if (fieldKitActive() && !uiMessage_.empty() && (!includeStash || !profilePresentation_.locateAsset)) {
        const bool denied=fieldKitReceiptTick_ && !fieldKitReceiptSucceeded_ &&
            (!page.inRaid || SDL_GetTicks()-fieldKitReceiptTick_<900);
        const auto feedback=denied || (page.inRaid && uiMessage_=="NO QUICK-TRANSFER SPACE") ? SDL_Color{255,170,152,255} : brightText;
        if (page.inRaid)
            text({386,footer.y,508,footer.h},uiMessage_,14,feedback,UiTextAlign::Center);
        else {
            fill(renderer_,{330,645,918,24},{33,34,37,255});
            text({335,646,895,23},uiMessage_,14,feedback);
        }
    }
    if(profile.medicalStatus.bleeding!=BleedingSeverity::None || profile.medicalStatus.legFractured) {
        std::string status;
        if(profile.medicalStatus.bleeding!=BleedingSeverity::None)
            status=localizeUiText(uiTextRenderer_.language(),profile.medicalStatus.bleeding==BleedingSeverity::Heavy?"HEAVY BLEEDING":"LIGHT BLEEDING");
        if(profile.medicalStatus.legFractured) status+="  "+localizeUiText(uiTextRenderer_.language(),"LEG FRACTURE");
        if (gameSession_.baseDefenseActive())
            text({404,54,556,24},status,14,{255,155,140,255},UiTextAlign::Center);
        else text({584,31,375,35},status,16,{255,155,140,255},UiTextAlign::Right);
    }
}

void App::renderFieldKitDetail(const ProfileState &profile,float dt) {
    AssetInstanceId id=fieldKitSelection_.value_or(profileItemHover_.visible()?profileItemHover_.instanceId:0);
    if (profileInventoryInteraction_.pointerGestureActive() || !windowHasInputFocus_) id=0;
    if (id && !profile.assets.find(id)) { fieldKitSelection_.reset(); id=0; }
    if (id && id!=fieldKitDetailId_) {
        fieldKitDetailId_=id;
        fieldKitDetailProgress_=0;
    }
    if (fieldKitReducedMotion_) fieldKitDetailProgress_=id ? 1.f : 0.f;
    else fieldKitDetailProgress_=std::clamp(fieldKitDetailProgress_+(id?dt:-dt)/.18f,0.f,1.f);
    if (!id && (fieldKitDetailProgress_==0 || profileInventoryInteraction_.pointerGestureActive())) {
        fieldKitDetailId_=0; fieldKitDetailProgress_=0; return;
    }
    const auto *asset=profile.assets.find(fieldKitDetailId_);
    if (!asset || (openedRaidSceneContainerId_ && !gameSession_.raidSearchKnown(fieldKitDetailId_))) return;
    const auto language=uiTextRenderer_.language();
    const bool zh=language==UiLanguage::SimplifiedChinese;
    const auto &def=publishedContentRegistry().item(asset->definitionId);
    auto b=fieldKit_->bounds("detail");
    const float t=1-(1-fieldKitDetailProgress_)*(1-fieldKitDetailProgress_);
    // The card is display-only. The item and all drop targets stay stationary.
    b.y-=2*std::round(4*(1-t));
    const Uint8 alpha=static_cast<Uint8>(185+70*t);
    fill(renderer_,{b.x+4,b.y+4,b.w,b.h},{9,11,13,alpha});
    fill(renderer_,b,{48,46,41,alpha});
    color(renderer_,{128,106,78,alpha});
    SDL_RenderRect(renderer_,&b);
    brackets(renderer_,b,{188,158,110,255});
    fill(renderer_,{b.x,b.y,6,b.h},{170,88,77,255});
    const float x=b.x+82;
    const auto title=localizeUiText(language,def.displayName);
    if (uiTextRenderer_.measure(title,19)>b.w-96) {
        label(renderer_,uiTextRenderer_,{b.x+13,b.y+4,b.w-24,47},def.displayName,16,mainText,UiTextAlign::Left,2);
        renderFieldKitItem(*asset,{b.x+13,b.y+51,57,b.h-60},false,false);
    } else {
        label(renderer_,uiTextRenderer_,{x,b.y+8,b.w-96,36},def.displayName,19,mainText);
        renderFieldKitItem(*asset,{b.x+12,b.y+18,60,b.h-40},false,false);
    }
    const auto shape=inventoryFootprint(def,asset->orientation);
    label(renderer_,uiTextRenderer_,{x,b.y+48,b.w-88,22},fmt::format(fmt::runtime(zh?"{} × {} 格   数量 {}":"{} × {}   Qty {}"),shape.width,shape.height,asset->quantity),14,mainText);
    label(renderer_,uiTextRenderer_,{x,b.y+75,b.w-88,22},fmt::format("{:.2f} kg",def.unitWeightGrams/1000.),15,mainText);
    label(renderer_,uiTextRenderer_,{x,b.y+104,b.w-89,23},zh?"悬停 + Shift 完整参数":"Hover + Shift for full specs",12,secondaryText);
}

