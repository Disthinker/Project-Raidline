#include "app.h"
#include "content_registry.h"
#include "gun_catalog.h"

#include <algorithm>
#include <cmath>
#include <fmt/format.h>

namespace {
constexpr SDL_Color ink{229,225,216,255}, muted{185,180,172,255}, dim{157,154,149,255};
constexpr SDL_Color selected{224,196,153,255}, rim{103,94,86,255}, plate{28,32,36,244};
void paint(SDL_Renderer *r, SDL_Color c) { SDL_SetRenderDrawColor(r,c.r,c.g,c.b,c.a); }
void fill(SDL_Renderer *r, SDL_FRect box, SDL_Color c) { paint(r,c); SDL_RenderFillRect(r,&box); }
SDL_FRect inset(SDL_FRect r,float dx,float dy) { return {r.x+dx,r.y+dy,r.w-2*dx,r.h-2*dy}; }
// Stepped corners keep the battery legible at the native pixel scale.
void drawMountBattery(SDL_Renderer *renderer, SDL_FRect target, const WeaponLightProjection &charge,
                      bool focused, bool reduceMotion, Uint64 ticks) {
    const float x=std::round(target.x+(target.w-41.f)/2);
    const float y=std::round(target.y+(target.h-18.f)/2);
    const int level=uiBatteryFillWidth(charge.remainingMs,charge.capacityMs);
    const bool low=std::uint64_t{charge.remainingMs}*100 <= std::uint64_t{charge.capacityMs}*30;
    const SDL_Color green{48,209,88,255}, red{255,69,58,255}, well{22,25,28,255};
    SDL_Color border=focused ? ink : SDL_Color{183,185,177,255};
    if (!level) {
        const double phase=static_cast<double>(ticks%1600)*6.28318530718/1600.;
        const auto pulse=reduceMotion ? 1. : .83+.17*std::cos(phase);
        border={static_cast<Uint8>(red.r*pulse),static_cast<Uint8>(red.g*pulse),
                static_cast<Uint8>(red.b*pulse),255};
    }
    const auto rounded=[&](SDL_FRect box,float corner,SDL_Color color) {
        fill(renderer,{box.x+corner,box.y,box.w-2*corner,box.h},color);
        fill(renderer,{box.x,box.y+corner,box.w,box.h-2*corner},color);
    };
    rounded({x,y,36,18},2,border);
    rounded({x+2,y+2,32,14},1,well);
    fill(renderer,{x+38,y+5,3,8},border);
    if (level) {
        rounded({x+4,y+4,static_cast<float>(level),10},level>=3 ? 1.f : 0.f,low ? red : green);
    }
}

enum class CardEdge { Top, Bottom, Left, Right };
struct CardSeat { std::string_view slot; CardEdge edge; int index; };
// A slot keeps its seat when its contents or a neighbouring mount changes.
constexpr CardSeat seats[]{
    {"handguard",CardEdge::Top,0}, {"optic",CardEdge::Top,1}, {"laser",CardEdge::Top,2},
    {"rear_grip",CardEdge::Bottom,0}, {"magazine",CardEdge::Bottom,1},
    {"grip",CardEdge::Bottom,2}, {"aux_light",CardEdge::Bottom,3},
    {"light",CardEdge::Left,0}, {"special",CardEdge::Left,1}, {"stock",CardEdge::Left,2},
    {"barrel",CardEdge::Right,0}, {"tactical",CardEdge::Right,1}, {"muzzle",CardEdge::Right,2}
};
static_assert(std::size(seats)==kUiComponentSlotCount);

struct Annotation {
    std::string key;
    const UiGunsmithMountedPart *part{};
    std::optional<SDL_FPoint> anchor;
    SDL_FRect box{};
    const WeaponLightBinding *power{};
    CardEdge edge{};
};
void drawPixels(SDL_Renderer *r, const Texture *texture, SDL_FRect source, SDL_FRect dest) {
    if (!texture || !texture->valid() || source.w<=0 || source.h<=0) return;
    SDL_ScaleMode prior{};
    SDL_GetTextureScaleMode(texture->get(),&prior);
    SDL_SetTextureScaleMode(texture->get(),SDL_SCALEMODE_NEAREST);
    SDL_RenderTexture(r,texture->get(),&source,&dest);
    SDL_SetTextureScaleMode(texture->get(),prior);
}
SDL_FRect placePixels(SDL_FRect source,SDL_FRect area) {
    float scale=std::min(area.w/source.w,area.h/source.h);
    if (scale>=1) scale=std::floor(scale);
    const float w=source.w*scale,h=source.h*scale;
    return {std::round(area.x+(area.w-w)/2),std::round(area.y+(area.h-h)/2),w,h};
}
std::string_view slotName(std::string_view key, UiLanguage language) {
    for (size_t i=0;i<kUiComponentSlotCount;++i) {
        const auto slot=static_cast<WeaponComponentSlot>(i);
        if (weaponComponentSlotKey(slot)==key) return uiWeaponSlotLabel(slot,language);
    }
    return key;
}
}

bool App::weaponDiagramAvailable() const {
    return fieldKit_ && fieldKit_->hasWeaponPage() && !fieldKitLegacy_ && !weaponDiagramFailed_;
}

std::vector<std::string> App::weaponDiagramSlots(const ProfileState &profile,const AssetRecord &weapon) {
    const auto &content=publishedContentRegistry();
    const auto &parts=gunsmithArt_.mountedParts(profile,content,weapon.instanceId);
    // V1 lists only the old mount subset. The active item definitions describe
    // the valid slots for each of the new assemblies, including the old eight.
    const auto *authored=gunsmithArt_.nativeCatalogEnabled() ? nullptr :
        gunsmithArt_.slots(weapon.definitionId.value(),parts);
    std::vector<std::string> slots=authored ? *authored : std::vector<std::string>{};
    bool lightRail=false, underbarrel=false;
    for (const auto &part:parts) {
        const auto &cap=content.item(ItemDefinitionId{part.definition}).weaponComponent;
        if (cap) {
            lightRail|=cap->providesLightMount;
            underbarrel|=cap->providesUnderbarrel;
        }
    }
    const auto installed=[&](const ItemDefinitionId &id) {
        return std::ranges::any_of(parts,[&](const auto &part){return part.definition==id.value();});
    };
    std::vector<std::string> installedIds;
    for (const auto& part:parts) installedIds.push_back(part.definition);
    for (const auto &def:content.items()) {
        const auto mount=weaponComponentSlotFor(def,weapon.definitionId);
        if (!mount || (authored && *mount!=WeaponComponentSlot::AuxiliaryLight && *mount!=WeaponComponentSlot::Laser))
            continue;
        const auto &cap=*def.weaponComponent;
        if ((cap.requiresLightMount && !lightRail && !gun39::isExpansion(def.definitionId.value())) ||
            (cap.requiresUnderbarrel && !underbarrel) ||
            gun39::missingMount(weapon.definitionId.value(),def.definitionId.value(),installedIds)) continue;
        const auto *rule=cap.mountFor(weapon.definitionId);
        if (rule && (!std::ranges::all_of(rule->requiresAll,installed) || std::ranges::any_of(rule->excludes,installed)))
            continue;
        const auto key=weaponComponentSlotKey(*mount);
        if (std::ranges::find(slots,key)==slots.end()) slots.emplace_back(key);
    }
    return slots;
}

SDL_FRect App::weaponBatteryTarget(AssetInstanceId deviceId) const {
    const auto &cache=weaponDetailsCache_;
    if (!cache.model || profileDetailsAsset_!=cache.model->instanceId) return {};
    for (const auto &[id,rect] : cache.batteryTargets)
        if (id==deviceId) return rect;
    return {};
}

UiItemDetailsControls App::weaponDiagramControls() const {
    const auto cell=fieldKit_->bounds("w-cell");
    return {fieldKit_->bounds("w-back"),fieldKit_->bounds("w-prev"),fieldKit_->bounds("w-next"),
            fieldKit_->bounds("w-remove"),fieldKit_->bounds("w-drop"),cell,cell.w+12};
}

void App::renderWeaponDiagram(const ProfileState &profile,const AssetRecord &asset,
    const UiItemDetailsProjection &model,const ItemDetailsDevice &device,const std::vector<AssetInstanceId> &batteries) {
    const auto lang=uiTextRenderer_.language();
    const bool zh=lang==UiLanguage::SimplifiedChinese;
    const auto &content=publishedContentRegistry();
    const auto box=[&](std::string_view key){return fieldKit_->bounds(key);};
    auto *r=renderer_;
    uiTextRenderer_.setPixelStyle(true);
    const auto text=[&](SDL_FRect area,std::string_view value,int size,SDL_Color tint,int lines=1,UiTextAlign align=UiTextAlign::Left) {
        paint(r,tint);
        uiTextRenderer_.renderBox(r,area,value,{size,align,lines});
    };
    const auto hover=[&](SDL_FRect area) {
        return windowHasInputFocus_ && uiContains(area,{deviceBatteryDragPosition_.x,deviceBatteryDragPosition_.y});
    };
    const auto button=[&](SDL_FRect area,std::string_view caption,bool enabled) {
        fill(r,area,enabled && hover(area) ? SDL_Color{71,66,63,255} : SDL_Color{45,50,53,255});
        fill(r,{area.x,area.y,3,area.h},enabled ? selected : rim);
        text(inset(area,5,5),caption,area.h>38?18:14,enabled?ink:dim,1,UiTextAlign::Center);
    };
    const auto controls=weaponDiagramControls();
    button(controls.back,"BACK TO INVENTORY",true);
    const auto titleBox=box("w-title");
    text(titleBox,model.name,uiTextRenderer_.measure(model.name,44)>titleBox.w ? 24 : 44,ink,2);
    const auto &mounted=gunsmithArt_.mountedParts(profile,content,asset.instanceId);
    const auto count=mounted.size();
    text(box("w-count"),count ? (zh ? fmt::format("{} 件已装部件",count) : fmt::format("{} installed",count))
                              : (zh?"默认结构":"Default configuration"),19,muted);
    const auto *sprite=gunsmithArt_.sprite(r,profile,content,asset.instanceId);
    const auto picture=box(device.device?"w-picture-powered":"w-picture");
    SDL_FRect placed=picture;
    if (sprite && sprite->content.w>0 && sprite->content.h>0) {
        placed=placePixels(sprite->content,picture);
        drawPixels(r,&sprite->texture,sprite->content,placed);
    } else if (const auto *icon=inventoryIconFor(asset.definitionId); icon && icon->valid()) {
        const auto src=icon->contentBounds();
        if (src.w>0 && src.h>0) drawPixels(r,icon,src,placePixels(src,picture));
    } else {
        fieldKit_->drawSlotGuide(EquipmentSlotKind::PrimaryWeapon,inset(picture,95,18),{143,150,152,255});
    }

    std::vector<Annotation> nodes;
    const auto add=[&](const std::string &key,const UiGunsmithMountedPart *part) {
        auto it=std::find_if(nodes.begin(),nodes.end(),[&](const Annotation &n){return n.key==key;});
        if (it!=nodes.end()) {it->part=part;return;}
        Annotation n{key,part,{},{}};
        if (sprite) {
            auto at=sprite->anchors.find(key);
            if (at!=sprite->anchors.end()) n.anchor=UiGunsmithArt::placeAnchor(*sprite,placed,at->second);
        }
        nodes.push_back(std::move(n));
    };
    for (const auto &key:weaponDetailsCache_.slots) add(key,nullptr);
    for (const auto &part:mounted) add(part.slot,&part);
    for (const auto &binding : weaponDetailsCache_.devices) {
        const auto *installed=profile.assets.find(binding.deviceAssetId);
        if (!installed) continue;
        const auto slot=weaponComponentSlotFor(content.item(installed->definitionId),asset.definitionId);
        if (!slot) continue;
        const auto node=std::find_if(nodes.begin(),nodes.end(),[&](const Annotation &n){
            return n.part && n.key==weaponComponentSlotKey(*slot);
        });
        if (node!=nodes.end()) node->power=&binding;
    }
    const bool compact=device.device!=0;
    const auto top=box(compact?"w-top-open":"w-top");
    const auto bottom=box(compact?"w-bottom-open":"w-bottom");
    const auto left=box(compact?"w-left-open":"w-left");
    const auto right=box(compact?"w-right-open":"w-right");
    for (auto &node:nodes) {
        const auto seat=std::ranges::find(seats,node.key,&CardSeat::slot);
        if (seat==std::end(seats)) continue;
        node.edge=seat->edge;
        const bool horizontal=node.edge==CardEdge::Top || node.edge==CardEdge::Bottom;
        if (horizontal) {
            const auto band=node.edge==CardEdge::Top ? top : bottom;
            const float stride=band.w/(node.edge==CardEdge::Top ? 3.f : 4.f);
            const float width=std::min(256.f,stride-16);
            node.box={std::round(band.x+stride*(seat->index+.5f)-width/2),band.y,width,band.h};
        } else {
            const auto band=node.edge==CardEdge::Left ? left : right;
            const float stride=band.h/3;
            const float height=std::min(66.f,stride-6);
            node.box={band.x,std::round(band.y+stride*(seat->index+.5f)-height/2),band.w,height};
        }
    }
    const auto now=SDL_GetTicks();
    if (!itemDetailsInteraction_.diagramOpenedAt) itemDetailsInteraction_.diagramOpenedAt=now;
    const float progress=fieldKitReducedMotion_ ? 1.f : std::min(1.f,(now-*itemDetailsInteraction_.diagramOpenedAt)/160.f);
    auto &targets=weaponDetailsCache_.batteryTargets;
    targets.clear();
    const auto accentFor=[&](const Annotation &n) {
        return hover(n.box) ? selected : n.part ? SDL_Color{181,166,143,255} : SDL_Color{119,118,114,255};
    };
    // Paint leaders underneath every card, including cards with no calibrated art anchor.
    for (const auto &n:nodes) {
        if (!n.anchor || n.box.w<=0) continue;
        const auto b=n.box;
        const bool vertical=n.edge==CardEdge::Top || n.edge==CardEdge::Bottom;
        const float endX=vertical ? std::clamp(n.anchor->x,b.x+12,b.x+b.w-12) :
                                    n.edge==CardEdge::Left ? b.x+b.w : b.x;
        const float endY=vertical ? (n.edge==CardEdge::Top ? b.y+b.h : b.y) : b.y+b.h/2;
        const float elbowX=vertical ? endX : n.anchor->x+(n.edge==CardEdge::Left ? -40.f : 40.f);
        const float elbowY=vertical ? endY+(n.edge==CardEdge::Top ? 14.f : -14.f) : endY;
        const float step=std::min(1.f,progress*2);
        paint(r,accentFor(n));
        SDL_RenderLine(r,n.anchor->x,n.anchor->y,n.anchor->x+(elbowX-n.anchor->x)*step,n.anchor->y+(elbowY-n.anchor->y)*step);
        if (progress>.5f) SDL_RenderLine(r,elbowX,elbowY,elbowX+(endX-elbowX)*(2*progress-1),elbowY+(endY-elbowY)*(2*progress-1));
        SDL_FRect marker{n.anchor->x-3,n.anchor->y-3,6,6};SDL_RenderRect(r,&marker);
    }
    for (const auto &n:nodes) {
        const auto b=n.box;
        if (b.w<=0) continue;
        const bool active=hover(b);
        const auto accent=accentFor(n);
        fill(r,b,active ? SDL_Color{48,47,46,250} : plate);fill(r,{b.x,b.y,b.w,1},rim);
        fill(r,{b.x,b.y,3,b.h},accent);
        const auto *partIcon=n.part ? inventoryIconFor(ItemDefinitionId{n.part->definition}) : nullptr;
        const float pad=partIcon && partIcon->valid() && b.h>=50 ? 67.f : 13.f;
        if (pad>15) {
            if (partIcon && partIcon->valid()) {
                const auto src=partIcon->contentBounds();
                if (src.w>0 && src.h>0) drawPixels(r,partIcon,src,placePixels(src,{b.x+10,b.y+8,45,b.h-16}));
            }
        }
        float nameWidth=b.w-pad-8;
        if (n.power) {
            const float hitHeight=std::min(40.f,b.h-4.f);
            const SDL_FRect target{b.x+b.w-60.f,b.y+(b.h-hitHeight)/2,54.f,hitHeight};
            targets.emplace_back(n.power->deviceAssetId,target);
            nameWidth=target.x-6.f-(b.x+pad);
            const auto charge=queryWeaponLight(profile,content,*n.power,false);
            const bool focused=hover(target) || device.device==n.power->deviceAssetId;
            if (focused) fill(r,target,{57,55,52,255});
            drawMountBattery(r,target,charge,focused,fieldKitReducedMotion_,now);
        }
        const bool factory=n.key=="magazine" || n.key=="rear_grip" || n.key=="stock";
        const auto value=n.part ? localizeUiText(lang,content.item(ItemDefinitionId{n.part->definition}).displayName)
                                : std::string(factory?(zh?"默认配置":"Standard"):(zh?"未安装":"Not installed"));
        if (b.h<43) {
            const auto label=n.part ? value : fmt::format("{} · {}",slotName(n.key,lang),value);
            text({b.x+pad,b.y+(b.h-23)/2,nameWidth,23},label,15,n.part?ink:muted);
            continue;
        }
        text({b.x+pad,b.y+4,nameWidth,19},slotName(n.key,lang),13,muted);
        const int nameSize=b.h<52 ? 13 : uiTextRenderer_.measure(value,23)>nameWidth ? 15 : 23;
        text({b.x+pad,b.y+21,nameWidth,b.h-22},value,nameSize,n.part?ink:muted,2);
    }

    if (device.device) {
        const auto tray=box("w-power");fill(r,tray,plate);
        text({tray.x+20,tray.y+8,172,38},zh?"更换电池":"Batteries",21,ink);
        text({tray.x+196,tray.y+9,421,34},content.item(profile.assets.find(device.device)->definitionId).displayName,15,muted);
        if (device.capacity) text({tray.x+635,tray.y+9,318,34},fmt::format("{}  {}%",zh?"电量":"Charge",
            static_cast<unsigned long long>(device.remaining)*100/device.capacity),16,ink);
        fill(r,controls.drop,{45,51,56,255});paint(r,deviceBatteryDrag_ && hover(controls.drop)?selected:rim);SDL_RenderRect(r,&controls.drop);
        const auto drawCell=[&](AssetInstanceId id,SDL_FRect area) {
            const auto *cell=profile.assets.find(id);if (!cell) return;
            const auto &def=content.item(cell->definitionId);

            const auto percent=def.maximumCharges?static_cast<unsigned long long>(cell->remainingCharges)*100/def.maximumCharges:0;
            const SDL_FRect body{area.x+7,area.y+(area.h-16)/2,22,16};
            paint(r,muted); SDL_RenderRect(r,&body);
            fill(r,{body.x+22,body.y+4,3,8},muted);
            fill(r,{body.x+3,body.y+3,std::round(16.f*percent/100.f),10},{138,153,136,255});
            text({area.x+36,area.y+4,area.w-38,area.h-5},fmt::format("{}% ×{}",percent,cell->quantity),12,ink,2);
        };
        if (device.battery) drawCell(device.battery,controls.drop);
        else text(inset(controls.drop,4,6),zh?"电池槽":"Battery slot",14,dim,2,UiTextAlign::Center);
        button(controls.remove,"REMOVE BATTERY",device.battery!=0);
        for (size_t i=0;i<kUiDetailsBatteryPageSize && i+deviceBatteryPage_*kUiDetailsBatteryPageSize<batteries.size();++i) {
            const auto b=controls.cell(i);
            fill(r,b,{44,51,56,255});paint(r,hover(b)?selected:rim);SDL_RenderRect(r,&b);
            drawCell(batteries[i+deviceBatteryPage_*kUiDetailsBatteryPageSize],b);
        }
        text({tray.x+20,tray.y+136,770,45},batteries.empty()?(zh?"没有可用电池":"No accessible batteries"):
            (zh?"将一节电池拖入电池槽":"Drag a battery into the slot"),15,muted);
        if (batteries.size()>kUiDetailsBatteryPageSize) {
            button(controls.previous,zh?"上一页":"Prev",deviceBatteryPage_>0);
            button(controls.next,zh?"下一页":"Next",(deviceBatteryPage_+1)*kUiDetailsBatteryPageSize<batteries.size());
            text(box("w-page"),fmt::format("{} / {}",deviceBatteryPage_+1,(batteries.size()+kUiDetailsBatteryPageSize-1)/kUiDetailsBatteryPageSize),14,ink,1,UiTextAlign::Center);
        }
    }
    const auto metrics=box("w-metrics");fill(r,metrics,{34,38,41,241});fill(r,{metrics.x,metrics.y,metrics.w,1},rim);
    text({metrics.x+23,metrics.y+15,170,37},zh?"武器属性":"Attributes",21,muted);
    const float stride=(metrics.w-202)/std::max<size_t>(1,model.metrics.size());
    for (size_t i=0;i<model.metrics.size();++i) {
        const auto x=metrics.x+202+stride*i;
        text({x,metrics.y+7,stride-4,21},model.metrics[i].label,13,dim);
        text({x,metrics.y+31,stride-4,34},model.metrics[i].value,21,ink);
    }
    text({32,679,143,30},zh?"Esc  返回背包":"Esc  Back",14,muted);
    renderUiItemDetailsFeedback(r,uiTextRenderer_,itemDetailsInteraction_,model.kind,uiMessage_,
        weaponDetailsCache_.ammo,box("w-feedback"));
    if (deviceBatteryDrag_) {
        SDL_FRect ghost{deviceBatteryDragPosition_.x-17,deviceBatteryDragPosition_.y-17,34,34};
        fill(r,ghost,plate); paint(r,selected); SDL_RenderRect(r,&ghost);
        fill(r,{ghost.x+6,ghost.y+12,20,10},muted);
        fill(r,{ghost.x+26,ghost.y+14,3,6},muted);
    }
    uiTextRenderer_.setPixelStyle(false);
}
