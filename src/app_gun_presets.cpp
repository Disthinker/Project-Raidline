#include "app.h"
#include "equipment_access.h"
#include "gun_presets.h"

#include <algorithm>
#include <cmath>
#include <fmt/format.h>

namespace {
using UI=UiGunPresets;
using Mode=WeaponFireMode;

std::string modeId(Mode mode)
{
    if (mode==Mode::Automatic) return "automatic";
    if (mode==Mode::ThreeRoundBurst) return "burst";
    return "semi";
}

std::string modeName(Mode mode, bool english)
{
    if (mode==Mode::Automatic) return english ? "Auto" : "全自动";
    if (mode==Mode::ThreeRoundBurst) return english ? "Burst" : "三连发";
    return english ? "Semi" : "单发";
}

UI::Draft picks(const GunPreset &preset,const UI::Model &model)
{
    UI::Draft draft;
    for (const auto &slot : model.slots) {
        std::string id;
        if (slot.id=="fire_mode") id=modeId(preset.mode);
        else for (const auto &choice : slot.choices)
            if (!choice.id.empty() && preset.parts.contains(ItemDefinitionId{choice.id})) {
                id=choice.id;
                break;
            }
        draft.push_back({slot.id,id});
    }
    return draft;
}

GunPreset structure(const ItemDefinitionId &gun,const UI::Draft &draft)
{
    GunPreset result{gun,Mode::SemiAutomatic,{}};
    for (const auto &pick : draft) {
        if (pick.slot=="fire_mode") {
            if (pick.component=="automatic") result.mode=Mode::Automatic;
            if (pick.component=="burst") result.mode=Mode::ThreeRoundBurst;
        } else if (!pick.component.empty()) result.parts.emplace(pick.component);
    }
    return result;
}

std::string describe(const GunPresetIssue &issue,UiLanguage language,const ProfileState &profile)
{
    const bool en=language==UiLanguage::English;
    using Kind=GunPresetIssueKind;
    const auto name=[&](const ItemDefinitionId &id) {
        if (!id.valid()) return std::string{};
        if (!profile.knownGunComponents.contains(id))
            return std::string{en?"Undiscovered part":"未解锁的组件"};
        return localizeUiText(language,publishedContentRegistry().item(id).displayName);
    };
    switch (issue.kind) {
    case Kind::WrongModel: return en?"Wrong weapon model":"枪型不符";
    case Kind::InvalidMode: return en?"Unsupported fire mode":"不支持该射击模式";
    case Kind::Unknown: return en?"Unknown part":"未解锁的组件";
    case Kind::Incompatible: return (en?"Incompatible  ":"不兼容  ")+name(issue.part);
    case Kind::Conflict: return (en?"Conflict  ":"冲突  ")+name(issue.part)+" / "+name(issue.other);
    case Kind::MissingMount:
        return name(issue.part)+(en?" needs a mount  ":" 缺少挂载条件  ")+name(issue.other);
    case Kind::MissingPart: return (en?"Missing  ":"缺件  ")+name(issue.part);
    case Kind::NoSpace: return (en?"No stash space  ":"仓库放不下  ")+name(issue.part);
    default: return en?"Weapon unavailable":"当前无法使用改枪台";
    }
}
}

void App::openGunPresets()
{
    const auto &profile=gameSession_.profile();
    const auto id=componentWeapon_;
    const auto current=currentGunPreset(profile,id);
    if (!current.weapon.valid()) return;
    const auto language=uiTextRenderer_.language();
    const bool en=language==UiLanguage::English;
    const auto &content=publishedContentRegistry();
    const auto &weapon=content.item(current.weapon);
    if (!weapon.weaponUse) return;
    UI::Model model;
    model.weapon=compactUiItemName(weapon,language);
    std::map<ItemDefinitionId,int> owned;
    for (const auto &[assetId,asset] : profile.assets.records()) {
        if (!weaponComponentAccessible(profile,assetId)) continue;
        const auto *installed=std::get_if<InstalledWeaponComponentLocation>(&asset.location);
        if (std::holds_alternative<StoredAssetLocation>(asset.location) ||
            (installed && installed->weaponAssetId==id)) ++owned[asset.definitionId];
    }
    std::map<WeaponComponentSlot,UI::Slot> slots;
    for (const auto &part : content.items()) {
        if (!part.weaponComponent || part.magazineUse ||
            (!owned.contains(part.definitionId) && !profile.knownGunComponents.contains(part.definitionId))) continue;
        const auto mount=weaponComponentSlotFor(part,current.weapon);
        if (!mount) continue;
        auto &slot=slots[*mount];
        if (slot.choices.empty()) {
            slot.id=weaponComponentSlotKey(*mount);
            slot.name=localizeUiText(language,uiWeaponSlotLabel(*mount,language));
            slot.choices.push_back({"",en?"Default":"默认结构"});
        }
        slot.choices.push_back({std::string(part.definitionId.value()),localizeUiText(language,part.displayName),
                                owned[part.definitionId]});
    }
    for (auto &[key,slot] : slots) model.slots.push_back(std::move(slot));
    UI::Slot trigger{"fire_mode",en?"Fire mode":"射击模式",{}};
    for (const auto mode : weapon.weaponUse->supportedFireModes)
        trigger.choices.push_back({modeId(mode),modeName(mode,en)});
    model.slots.push_back(std::move(trigger));
    model.current=picks(current,model);
    for (const auto key : kGunPresetNames) {
        const auto it=profile.gunPresets.find({current.weapon,std::string(key)});
        const bool empty=it==profile.gunPresets.end();
        const auto index=model.presets.size()+1;
        model.presets.push_back({std::string(key),fmt::format("{} {}{}",en?"Preset":"预设",index,
            empty?(en?"  ·  Empty":"  ·  空"):""),empty?UI::Draft{}:picks(it->second,model),empty});
    }
    const auto revision=profile.revision;
    const auto available=[this,id,revision,owner=profile.profileId] {
        const auto &live=gameSession_.profile();
        return componentWeapon_==id && live.profileId==owner && live.revision==revision &&
            gameFlow_.state()==GameFlowState::Base && !carriedGearOnly(&gameFlow_.baseWorld()) &&
            !profileUiBusy() && !gameSession_.inventoryPersistencePending() &&
            !gameSession_.playerActionState().active();
    };
    UI::Hooks hooks;
    hooks.query=[this,available,id,current,en,language](const UI::Draft &draft) {
        UI::View view;
        if (!available()) {
            view.issues.push_back(en?"Inventory changed. Reopen presets.":"库存已变化，请重新打开预设");
            return view;
        }
        const auto target=structure(current.weapon,draft);
        const auto plan=queryGunPreset(gameSession_.profile(),publishedContentRegistry(),id,target);
        view.canSave=plan.canSave;
        view.canApply=plan.canApply && current!=target;
        for (const auto &issue : plan.issues) view.issues.push_back(describe(issue,language,gameSession_.profile()));
        const auto stat=[&](const char *name, auto a, auto b, int positive=1) {
            view.stats.push_back({name,fmt::format("{}",a),fmt::format("{}",b),((b>a)-(b<a))*positive});
        };
        const auto &a=plan.before;
        const auto &b=plan.after;
        stat(en?"Recoil control":"后坐控制",a.recoilControl,b.recoilControl);
        stat(en?"Stability":"稳定性",a.stability,b.stability);
        stat(en?"Handling":"操控速度",a.handlingSpeed,b.handlingSpeed);
        stat(en?"Ergonomics":"人机工效",a.ergonomics,b.ergonomics);
        stat(en?"Accuracy":"精度",a.accuracy,b.accuracy);
        stat(en?"Range":"有效射程",a.effectiveRange,b.effectiveRange);
        stat(en?"Damage":"基础伤害",a.baseDamage,b.baseDamage);
        stat(en?"Time / ms":"射击间隔（毫秒）",std::lround(a.shotIntervalSeconds*1000),std::lround(b.shotIntervalSeconds*1000),-1);
        stat(en?"Max range":"最大射程",a.maximumRange,b.maximumRange);
        stat(en?"Shot speed":"弹速",a.logicalBallisticSpeed,b.logicalBallisticSpeed);
        stat(en?"Noise %":"枪声范围 %",static_cast<int>(a.acoustics.noiseRadiusMultiplier*100+.5F),
                                     static_cast<int>(b.acoustics.noiseRadiusMultiplier*100+.5F),-1);
        view.stats.push_back({en?"Fire mode":"射击模式",modeName(current.mode,en),modeName(target.mode,en),0});
        for (const auto &item : plan.returned) {
            const auto &p=gameSession_.profile();
            const auto &registry=publishedContentRegistry();
            const auto *asset=p.assets.find(item.assetId);
            if (!asset) continue;
            const auto slot=weaponComponentSlotFor(registry.item(asset->definitionId),current.weapon);
            if (!slot) continue;
            const auto &cell=item.destination.origin;
            const auto name=localizeUiText(language,uiWeaponSlotLabel(*slot,language));
            ProfileInventoryViewport stash;
            stash.size=profileContainerSize(p,registry,ProfileContainerId::stash());
            stash.isolatedPages=true;
            stash.reveal(cell,{1,1});
            view.stats.push_back({name,en?"Fitted":"已装",fmt::format("{}{} ({},{})",en?"P":"仓",
                stash.page()+1,cell.x-stash.origin.x+1,cell.y-stash.origin.y+1),0});
        }
        return view;
    };
    hooks.commit=[this,available,id,revision,gun=current.weapon,en](UI::Kind kind,const std::string &dest,
                                                                  const UI::Draft &draft) {
        if (!available() || (kind==UI::Kind::Save && dest.empty()))
            return UI::Result{false,en?"Reopen presets":"请重新打开预设"};
        const auto receipt=gameSession_.executeBaseGunPreset({id,structure(gun,draft),dest},
            {revision,nextProfileTransactionId("gun-preset")});
        return UI::Result{receipt.succeeded,en ? receipt.message :
            localizeUiText(UiLanguage::SimplifiedChinese,receipt.message)};
    };
    hooks.picture=[this,id,gun=current.weapon](SDL_Renderer *renderer,SDL_FRect bounds,const UI::Draft &,bool live) {
        const auto &state=gameSession_.profile();
        const auto &registry=publishedContentRegistry();
        std::vector<std::string> parts;
        for (const auto &pick : gunPresets_.draft())
            if (pick.slot!="fire_mode" && !pick.component.empty()) parts.push_back(pick.component);
        // Real feed stays on the instance. It contributes to preview pixels only.
        if (const auto mag=installedMagazine(state,id)) {
            const auto &def=registry.item(state.assets.find(*mag)->definitionId);
            if (def.inventoryTexturePath.starts_with("gunsmith/native39/")) parts.emplace_back(def.definitionId.value());
        }
        const auto *equipped=gunsmithArt_.sprite(renderer,state,registry,id);
        const auto *draft=gunsmithArt_.preview(renderer,gun.value(),parts);
        const auto *sprite=live ? equipped : draft;
        if (!sprite) return false;
        auto placed=UiGunsmithArt::place(*sprite,bounds);
        if (equipped && draft && equipped->worldPixelSize==2.F && draft->worldPixelSize==2.F) {
            // Centre the union in each panel with identical scale and origin.
            // Changing a barrel must not resize or shift the receiver.
            SDL_FRect span{};
            if (!SDL_GetRectUnionFloat(&equipped->content,&draft->content,&span) || span.w<=0 || span.h<=0)
                return false;
            const float k=std::floor(std::min(bounds.w/span.w,bounds.h/span.h));
            placed={bounds.x+std::floor((bounds.w-span.w*k)*.5F)+(sprite->content.x-span.x)*k,
                    bounds.y+std::floor((bounds.h-span.h*k)*.5F)+(sprite->content.y-span.y)*k,
                    sprite->content.w*k,sprite->content.h*k};
        }
        return SDL_RenderTexture(renderer,sprite->texture.get(),&sprite->content,&placed);
    };
    clearWeaponComponentAction();
    componentPickerOpen_=componentWeaponSelectorOpen_=false;
    gunPresets_.open(std::move(model),std::move(hooks));
}

bool App::handleGunPresetEvent(const SDL_Event &event)
{
    const bool base=gameFlow_.state()==GameFlowState::Base;
    const bool openKey=event.type==SDL_EVENT_KEY_DOWN && !event.key.repeat &&
                       (event.key.scancode==SDL_SCANCODE_P || event.key.key==SDLK_P);
    if (openKey && base && profileDetailsAsset_ && !inventoryWeaponComponentsOpen_ &&
        (inventoryOverlayState_.isOpen() || gameFlow_.activeBaseFacility()==BaseFacilityKind::Storage) &&
        !profileUiBusy() && !gameSession_.inventoryPersistencePending() && !gameSession_.playerActionState().active() &&
        !pauseMenu_.isOpen() && !developerWeaponPanelOpen_ && windowHasInputFocus_ &&
        !carriedGearOnly(&gameFlow_.baseWorld(),gameSession_.alphaRaidActive())) {
        const auto *asset=gameSession_.profile().assets.find(*profileDetailsAsset_);
        if (asset && asset->fireMode && openWeaponComponentsUi(*profileDetailsAsset_)) {
            inventoryWeaponComponentsOpen_=true;
            profileDetailsAsset_.reset();
            itemDetailsInteraction_={};
            deviceBatteryDrag_.reset();
        }
    }
    const bool panel=(weaponComponentsOpen_ && gameFlow_.activeBaseFacility()==BaseFacilityKind::Supply) ||
        (inventoryWeaponComponentsOpen_ && (inventoryOverlayState_.isOpen() ||
                                           gameFlow_.activeBaseFacility()==BaseFacilityKind::Storage));
    if (!base || !panel || carriedGearOnly(&gameFlow_.baseWorld(),gameSession_.alphaRaidActive())) {
        if (gunPresets_.active()) gunPresets_={};
        return false;
    }
    const bool pointerButton=event.type==SDL_EVENT_MOUSE_BUTTON_DOWN || event.type==SDL_EVENT_MOUSE_BUTTON_UP;
    if (pointerButton) componentPointer_={event.button.x,event.button.y};
    if (event.type==SDL_EVENT_MOUSE_MOTION) componentPointer_={event.motion.x,event.motion.y};
    if (event.type==SDL_EVENT_MOUSE_WHEEL && gunPresets_.active()) {
        const auto point=windowUiViewport().toLogical({event.wheel.mouse_x,event.wheel.mouse_y});
        componentPointer_={point.x,point.y};
    }
    if (!gunPresets_.active()) {
        if (!openKey ||
            pauseMenu_.isOpen() || developerWeaponPanelOpen_ || !windowHasInputFocus_ || profileUiBusy() ||
            gameSession_.inventoryPersistencePending() || gameSession_.playerActionState().active()) return false;
        pendingInventoryUiEvents_.clear();
        pendingSupplyEvents_.clear();
        supplyUi_.press.reset();
        inventoryInteraction_.cancelPointerGesture();
        profileInventoryInteraction_.cancelPointerGesture();
        refreshWeaponComponents(true);
        openGunPresets();
        return gunPresets_.active();
    }
    if (pauseMenu_.isOpen() || developerWeaponPanelOpen_) return false;
    const bool inside=uiPointerInside_ && componentPointer_.x>=0 && componentPointer_.x<1280 &&
                      componentPointer_.y>=0 && componentPointer_.y<720;
    auto routed=event;
    if (event.type==SDL_EVENT_KEY_DOWN && event.key.key==SDLK_UNKNOWN)
        routed.key.key=SDL_GetKeyFromScancode(event.key.scancode,SDL_KMOD_NONE,false);
    const auto kind=gunPresets_.handle(routed,inside ?
        std::optional{SDL_FPoint{componentPointer_.x,componentPointer_.y}}:std::nullopt);
    if (kind==UI::Kind::Apply || kind==UI::Kind::Save) {
        refreshWeaponComponents(true);
        const bool en=uiTextRenderer_.language()==UiLanguage::English;
        uiMessage_=kind==UI::Kind::Apply ? (en?"Preset applied":"配装已应用") : (en?"Preset saved":"预设已保存");
        gameAudio_.play(SoundEventId::UiConfirm);
    }
    if (event.type==SDL_EVENT_KEY_UP || event.type==SDL_EVENT_MOUSE_BUTTON_UP)
        input_.releaseForUi(event);
    return pointerButton || event.type==SDL_EVENT_MOUSE_MOTION || event.type==SDL_EVENT_MOUSE_WHEEL ||
           event.type==SDL_EVENT_KEY_DOWN || event.type==SDL_EVENT_KEY_UP;
}
