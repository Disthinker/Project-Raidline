#include "app.h"
#include "ui_field_item_info.h"
#include "ui_town_survival.h"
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

std::string fieldItemName(const ItemDefinition &def, UiTextRenderer &text, float width) {
    // The narrowest rotated footprint has 28 px of ink. Prefer the complete
    // name where it fits. Do not derive an alias from a clipped UTF-8 prefix.
    const auto lang=text.language();
    const auto full=localizeUiText(lang,def.displayName);
    if (!ui_town_survival::isProvisionIcon(def.definitionId.value()) &&
        text.measure(full,12)<=width-4) return full;
    struct Name { std::string_view id, zh, en; };
    static constexpr Name names[]{
        {"item.component.weapon_flashlight_basic", "枪灯", "Light"}, {"item.component.auxiliary_flashlight", "副手电", "Lamp"},
        {"item.component.laser_indicator", "激光器", "Laser"}, {"item.battery.universal", "电池", "Cell"},
        {"item.device.night_vision_basic", "夜视仪", "NVG"}, {"item.component.suppressor_5_45", "消音器", "Can"},
        {"item.component.optic_1_5x_5_45", "1.5倍", "1.5x"}, {"item.component.optic_4x_5_45", "4倍镜", "4x"},
        {"item.component.precision_barrel", "枪管", "Barrel"}, {"item.component.rail_handguard", "轨护木", "Rail"},
        {"item.component.vertical_grip", "竖握把", "Grip"}, {"item.loot.book_basic", "旧书", "Book"},
        {"item.loot.toilet_paper", "卫生纸", "Paper"}, {"item.ammunition.9mm_basic", "9mm弹", "9mm"},
        {"item.ammunition.9mm_enhanced", "9mm+", "9mm+"}, {"item.ammunition.5_45x39_standard", "5.45弹", "5.45"},
        {"item.ammunition.5_45x39_enhanced", "5.45+", "5.45+"}, {"item.ammunition.5_45x39_expanding", "扩张弹", "Expand"},
        {"item.ammunition.7_62x51_standard", "7.62弹", "7.62"}, {"item.ammunition.7_62x51_enhanced", "7.62+", "7.62+"},
        {"item.magazine.9mm_30", "9mm匣", "9 mag"}, {"item.magazine.9mm_15_pistol", "短弹匣", "15rd"},
        {"item.magazine.5_45x39_30", "5.45匣", "5.45M"}, {"item.magazine.7_62x51_20", "7.62匣", "7.62M"},
        {"item.magazine.7_62x51_100_box", "100发弹箱", "100-rd box"}, {"item.weapon.dmr_7_62x51_service", "精确步枪", "7.62 DMR"},
        {"item.weapon.carbine_5_45_compact", "卡宾枪", "Carbine"}, {"item.medical.bandage_basic", "绷带", "Wrap"},
        {"item.medical.bandage_roll_basic", "绷带卷", "Roll"}, {"item.medical.tourniquet_basic", "止血带", "TQ"},
        {"item.medical.field_splint", "夹板", "Splint"}, {"item.medical.painkiller_basic", "止痛药", "Pills"},
        {"item.maintenance.weapon_kit_basic", "修枪包", "Repair"}, {"item.maintenance.armor_kit_basic", "修甲包", "Patch"},
        {"item.protective_gear.helmet_scout", "侦察盔", "Scout"}, {"item.protective_gear.helmet_heavy", "重型头盔", "Heavy helm"},
        {"item.protective_gear.body_armor_light", "轻型护甲", "Light vest"}, {"item.loot.scrap_parts", "废零件", "Scrap"},
        {"item.loot.electronics", "电子元件", "Electronics"}, {"item.loot.sealed_water", "饮用水", "Water"},
        {"item.loot.canned_meal", "罐头", "Food"}, {"item.loot.cleaning_supplies", "清洁剂", "Soap"},
        {"item.loot.compact_game_set", "游戏盒", "Game"}, {"item.loot.first_aid_stock", "急救品", "Aid"},
        {"item.loot.industrial_fasteners", "紧固件", "Bolts"}, {"item.loot.copper_wire_spool", "铜线卷", "Wire"},
        {"item.loot.machine_tool_set", "机修工具", "Tool set"}, {"item.loot.precision_components", "精密件", "Parts"},
        {"item.loot.raw_intelligence_document", "情报", "Intel"}, {"item.loot.freight_crate_key", "钥匙", "Key"},
        {"item.loot.armor_repair_blueprint", "蓝图", "Plan"}, {"item.intelligence.hospital_floorplan", "楼层图", "Map"},
        {"item.loot.freight_breach_wedges", "破拆楔", "Wedge"}, {"item.throwable.frag_grenade_basic", "手雷", "Frag"},
        {"item.throwable.smoke_canister", "烟雾弹", "Smoke"}, {"item.throwable.fire_bottle", "燃烧瓶", "Fire"},
        {"item.utility.proximity_alarm", "警戒器", "Alarm"}, {"item.component.x_comp_grip", "竞锋柄", "X grip"},
        {"item.component.g_mag25", "25发匣", "G25"}, {"item.component.s12k_mag10", "10发匣", "10rd"},
        {"item.component.mp5_drum50", "弹鼓", "Drum"}, {"item.component.panoramic_red_dot", "红点镜", "Dot"},
        {"item.component.ar_bastion_grip", "壁垒柄", "AR"}, {"item.component.stock_416_light", "轻枪托", "Stock"},
        {"item.component.ak_service_grip", "AK柄", "AK"}, {"item.component.ak_mag30", "30发匣", "AK30"},
        {"item.component.ak_mag40", "40发匣", "AK40"}, {"item.component.m14_mag20", "20发匣", "20rd"},
        {"item.component.m14_tactical_frame", "M14架", "Frame"}, {"item.component.service_vertical_grip", "直握把", "V grip"},
        {"item.component.lr01_scope", "LR-01", "LR-01"}, {"item.component.pkm_belt_box", "弹链箱", "Belt"},
        {"item.loot.lockpick", "撬锁器", "Pick"}, {"item.medical.medkit_alpha", "急救包", "Medkit"},
    };
    const auto *entry=std::ranges::find(names,def.definitionId.value(),&Name::id);
    if (entry!=std::end(names))
        return std::string{lang==UiLanguage::SimplifiedChinese ? entry->zh : entry->en};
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
    } else if (id=="item.loot.lockpick") {
        block(1,2,12,2,ink); block(2,2,10,1,bone); block(11,1,2,2,bone);
        block(0,1,6,4,ink); block(1,2,4,2,brass);
        block(2,6,11,3,ink); block(3,7,9,1,0xc4c0b7); block(11,7,1,3,bone);
        block(1,6,5,4,ink); block(2,7,3,2,0x88665a);
    } else if (id=="item.loot.cola_basic") {
        block(3,0,8,12,ink); block(4,1,6,10,bone);
        block(4,2,6,8,0x9a4233); block(5,2,1,8,0xc86149);
        block(4,6,3,1,bone); block(6,5,4,1,bone);
    } else if (id=="item.loot.toilet_paper") {
        block(2,2,10,9,ink); block(3,1,8,11,ink);
        block(3,3,8,8,0xa3977e); block(3,3,6,7,bone); block(3,4,1,5,0xffedc9);
        block(2,2,10,2,bone); block(3,1,8,3,0xf2e6c7); block(5,2,4,2,0x61432d);
        block(9,5,3,5,0xc5b999); block(11,8,2,2,bone);
    } else if (id=="item.loot.cleaning_supplies") {
        block(5,0,4,2,0xc98643); block(5,2,4,2,0xa7bab2);
        block(3,4,8,8,ink); block(4,3,6,8,0x969059);
        block(4,4,5,2,0x95bcbb); block(4,6,6,3,bone);
        block(6,7,4,1,0xae6e39); block(4,4,1,6,0xd8e1d4);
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
    } else if (id=="item.loot.copper_wire_spool") {
        block(2,1,10,11,ink); block(3,2,8,8,rust); block(3,1,8,2,bone);
        block(3,10,8,1,0xa7a18c); block(4,4,5,5,brass);
        for (int i=4;i<10;i+=2) block(3,i,7,1,0xe6985f);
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
    const auto &id=asset.definitionId.value();
    // Published legacy identifiers are not a visual approval. In particular,
    // seven medical definitions map to the same generic first-aid bag.
    const auto &path=def.inventoryTexturePath;
    const bool retired=path.ends_with("item_medkit_basic_v1_128x128.png") ||
        path.ends_with("item_rifle_basic_v1_256x128.png") ||
        path.ends_with("item_cola_basic_v1_64x64.png");
    const Texture *image=retired ? nullptr :
        assembled ? &assembled->texture : inventoryIconFor(asset.definitionId);
    const auto drawArt=[&](SDL_FRect art) {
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
        } else if ((fieldKitProjection_.inRaid && def.category==ItemCategory::Loot) ||
                   id=="item.loot.cola_basic" || id=="item.loot.lockpick" ||
                   id=="item.loot.cleaning_supplies") {
            // Temporary inventory marks, shared by the shelf, drag and carried views.
            if (!ui_town_survival::isProvisionIcon(id)) supplyMark(renderer_,art,id);
        }
    };
    if (showName) {
        // The already identified town source uses the same reserved title,
        // art inset and overlay as one whole carried item. Never label a drag ghost.
        namespace info=ui_field_item_info;
        const Clip clip(renderer_,bounds);
        static_cast<void>(info::draw(renderer_,uiTextRenderer_,bounds,bounds,{true},
            [&] {
                auto value=info::project(asset,def,fieldItemName(def,uiTextRenderer_,bounds.w));
                if (!showQuantity) value.count.reset();
                return value;
            },drawArt));
        return;
    }
    drawArt(bounds);
    if (showQuantity && asset.quantity>1) {
        const auto value=fmt::format("{}",asset.quantity);
        const float width=std::min(bounds.w,uiTextRenderer_.measure(value,12)+6);
        SDL_FRect qty{bounds.x+bounds.w-width,bounds.y+bounds.h-18,width,18};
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
    if (!page.inRaid && gameFlow_.state()==GameFlowState::Base &&
        gameFlow_.baseWorld().layout().layoutVersion==kFixedHomeTownLayout) {
        // Pending inventory previews can lag behind the live survival tick.
        const auto& live=gameSession_.profile().homeFounding.town.survival;
        const bool inspect=allowSlotHover && pointerWorldPosition_ && fieldKitOpenProgress_>=1.f &&
            !profileInventoryInteraction_.pointerGestureActive() && !townSupplyPress_ &&
            !profileUiBusy() && !baseFacilityContextMenu_;
        ui_town_survival::draw(renderer_,uiTextRenderer_,ui_town_survival::kit(),
            ui_town_survival::project(live),inspect ? std::optional{cursor} : std::nullopt);
    }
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
    const bool searching=page.inRaid && page.external.has_value();
    const bool takenEmpty=searching && gameSession_.raidSearchEmptiedByTransfer(*page.external);
    const auto searchBox=searching ?
        raidline::frontier::box(gameSession_,*page.external) : std::nullopt;
    bool carried=false;
    for (const auto &grid : page.grids) {
        if (!grid.carried && !includeStash && !page.external) continue;
        const auto &v=grid.viewport;
        const auto c=grid.clip;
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
            // A page or compartment can be empty while the same root holds
            // other items. Only a committed last withdrawal earns the note.
            if (searching) {
                if (takenEmpty)
                    text(bounds("stash-count"),zh?"空":"Empty",16,{212,197,169,255},UiTextAlign::Right);
            } else {
                text(bounds("stash-count"),fmt::format("{} / {}{}",grid.occupied,capacity,zh?" 格":""),
                     14,secondaryText,UiTextAlign::Right);
            }
            if (!searching && !page.hasReturns && !page.hasLegacy && capacity>0) {
                const auto area=bounds("stash-grid");
                capacityLine(renderer_,{area.x,area.y-20,area.w,3},grid.occupied,capacity);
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
        } else if (takenEmpty)
            emptySearchGrid(renderer_,c);
        namespace info = ui_field_item_info;
        const bool source=searching && !grid.carried;
        const auto current=source ? gameSession_.raidSearchCurrent() : 0;
        for (const auto &item : grid.items) {
            // Reveal state changes without a profile revision. The renderer
            // checks it before resolving any item metadata or inventory art.
            const info::Reveal reveal{!source || gameSession_.raidSearchKnown(item.id),
                current==item.id, source ? gameSession_.raidSearchElapsed() : 0.F, fieldKitReducedMotion_};
            const AssetRecord *asset=nullptr;
            const auto result=info::draw(renderer_,uiTextRenderer_,item.bounds,c,reveal,
                [&]() -> std::optional<info::Known> {
                    asset=profile.assets.find(item.id);
                    if (!asset) return {};
                    const auto &def=content.item(asset->definitionId);
                    // No demand marker without a real outstanding request.
                    auto value=info::project(*asset,def,fieldItemName(def,uiTextRenderer_,item.bounds.w));
                    if (def.maximumCharges && !def.medicalUse) {
                        // Battery milliseconds and repair units are not uses.
                        value.count.reset();
                        if (asset->quantity>1) value.count=asset->quantity;
                    }
                    return value;
                },
                [&](SDL_FRect art) { renderFieldKitItem(*asset,art,false,false); });
            if (result==info::Result::Drawn || result==info::Result::ReviewLabel)
                accentItem(item.id,item.bounds);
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

