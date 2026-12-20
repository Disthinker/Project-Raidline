#include "app.h"
#include "equipment_access.h"

#include <algorithm>
#include <cmath>
#include <span>
#include <fmt/format.h>

namespace {
using Control = UiComponentControl;
using Kind = UiComponentEventKind;
bool samePlan(const WeaponComponentPlan &a, const WeaponComponentPlan &b) {
    if (a.canCommit != b.canCommit || a.revision != b.revision || a.before != b.before ||
        a.after != b.after || a.mountConflicts != b.mountConflicts || a.returned.size() != b.returned.size()) return false;
    for (std::size_t i = 0; i < a.returned.size(); ++i)
        if (a.returned[i].assetId != b.returned[i].assetId || a.returned[i].destination != b.returned[i].destination) return false;
    return true;
}
}

void App::clearWeaponComponentAction() {
    componentHover_.reset(); componentHoverPlan_.reset();
    componentActionSelected_ = false;
    componentChoice_ = 0;
    componentPreview_.reset();
    componentPress_.reset();
    componentDetailScroll_ = 0;
}
void App::resetWeaponComponentsUi() {
    clearWeaponComponentAction();
    componentWeapon_ = 0; componentSlot_ = WeaponComponentSlot::Barrel;
    componentWeaponPage_ = componentChoicePage_ = 0;
    componentSecondaryAttributes_ = false;
    componentPickerOpen_ = componentWeaponSelectorOpen_ = false;
    componentRows_ = {}; componentRowsRevision_.reset();
}
bool App::openWeaponComponentsUi(AssetInstanceId id) {
    resetWeaponComponentsUi();
    refreshWeaponComponents();
    const auto it = std::find_if(componentRows_.weapons.begin(), componentRows_.weapons.end(),
        [id](const auto &r) { return r.id == id; });
    if (id && it == componentRows_.weapons.end()) return false;
    if (id) {
        componentWeapon_ = id;
        componentWeaponPage_ = static_cast<std::size_t>(it - componentRows_.weapons.begin()) / kUiComponentPageSize;
    } else if (!componentRows_.weapons.empty()) componentWeapon_ = componentRows_.weapons.front().id;
    refreshWeaponComponents();
    uiMessage_.clear();
    return true;
}
void App::refreshWeaponComponents(bool force) {
    const auto &p = gameSession_.profile();
    const bool carriedOnly = carriedGearOnly(&gameFlow_.baseWorld(), gameSession_.alphaRaidActive());
    const bool changed = componentRowsRevision_ &&
        (componentRows_.carriedOnly != carriedOnly || *componentRowsRevision_ != p.revision || componentRowsProfile_ != p.profileId);
    if (changed) {
        if (componentActionSelected_) uiMessage_ = "COMPONENT STATE CHANGED - SELECT AGAIN";
        clearWeaponComponentAction();
        if (componentRowsProfile_ != p.profileId) componentWeapon_ = 0;
    }
    if (!force && !changed && componentRowsRevision_ && componentRowsWeapon_ == componentWeapon_ &&
        componentRowsSlot_ == componentSlot_ && componentRowsLanguage_ == uiTextRenderer_.language()) return;
    const auto project = [&] {
        auto rows = projectUiWeaponComponents(p, publishedContentRegistry(), componentWeapon_, componentSlot_, uiTextRenderer_.language(), carriedOnly);
        if (const auto* gun = rows.current ? p.assets.find(componentWeapon_) : nullptr) {
            rows.powerDevices = findWeaponPowerDevices(p, publishedContentRegistry(), componentWeapon_);
            std::vector<UiGunsmithMountedPart> installed;
            for (std::size_t i = 0; i < rows.installed.size(); ++i)
                if (const auto* part = p.assets.find(rows.installed[i]))
                    installed.push_back({std::string(weaponComponentSlotKey(static_cast<WeaponComponentSlot>(i))),
                                         std::string(part->definitionId.value())});
            if (const auto* slots = gunsmithArt_.slots(gun->definitionId.value(), installed)) {
                for (std::size_t i = 0; i < rows.supported.size(); ++i) {
                    const auto key = weaponComponentSlotKey(static_cast<WeaponComponentSlot>(i));
                    if (key == "aux_light" || key == "laser") {
                        const auto &content = publishedContentRegistry();
                        const bool rail = std::any_of(installed.begin(), installed.end(), [&](const auto &part) {
                            const auto &component = content.item(ItemDefinitionId{part.definition}).weaponComponent;
                            return component && component->providesLightMount;
                        });
                        rows.supported[i] = rows.supported[i] && rail;
                    } else {
                        rows.supported[i] = std::find(slots->begin(), slots->end(), key) != slots->end();
                    }
                }
                if (renderer_) {
                    if (const auto* sprite = gunsmithArt_.sprite(renderer_, p, publishedContentRegistry(), componentWeapon_)) {
                        const auto placed = UiGunsmithArt::place(*sprite, kUiComponentPicture);
                        for (std::size_t i = 0; i < rows.mounts.size(); ++i) {
                            const auto key = std::string(weaponComponentSlotKey(static_cast<WeaponComponentSlot>(i)));
                            const auto anchor = sprite->anchors.find(key);
                            if (anchor != sprite->anchors.end())
                                rows.mounts[i] = UiGunsmithArt::placeAnchor(*sprite, placed, anchor->second);
                        }
                    }
                }
            }
        }
        layoutUiComponentSlots(rows);
        return rows;
    };
    componentRows_ = project();
    if (componentRows_.current && !componentRows_.supported[static_cast<std::size_t>(componentSlot_)]) {
        const auto first = std::find(componentRows_.supported.begin(), componentRows_.supported.end(), true);
        if (first != componentRows_.supported.end()) {
            componentPickerOpen_ = false;
            componentSlot_ = static_cast<WeaponComponentSlot>(first - componentRows_.supported.begin());
            componentRows_ = project();
        }
    }
    if (componentWeapon_ && !componentRows_.current) {
        componentWeapon_ = 0;
        componentPickerOpen_ = false;
        clearWeaponComponentAction();
        uiMessage_ = "COMPONENT STATE CHANGED - SELECT AGAIN";
    }
    if (componentActionSelected_ && std::none_of(componentRows_.choices.begin(), componentRows_.choices.end(),
        [&](const auto &r) { return r.id == componentChoice_; })) {
        clearWeaponComponentAction(); uiMessage_ = "COMPONENT STATE CHANGED - SELECT AGAIN";
    }
    componentWeaponPage_ = std::min(componentWeaponPage_, uiComponentPageCount(componentRows_.weapons.size()) - 1);
    componentChoicePage_ = std::min(componentChoicePage_, uiComponentPageCount(componentRows_.choices.size()) - 1);
    componentRowsRevision_ = p.revision; componentRowsProfile_ = p.profileId;
    componentRowsWeapon_ = componentWeapon_; componentRowsSlot_ = componentSlot_;
    componentRowsLanguage_ = uiTextRenderer_.language();
}
WeaponComponentCommand App::weaponComponentCommand(AssetInstanceId choice) const
{
    const auto installed = componentRows_.installed[static_cast<std::size_t>(componentSlot_)];
    return {componentWeapon_, componentSlot_, choice == installed ? AssetInstanceId{} : choice,
            carriedGearOnly(&gameFlow_.baseWorld(), gameSession_.alphaRaidActive())};
}
const WeaponComponentPlan &App::weaponComponentPreview() {
    const auto &p = gameSession_.profile();
    const auto command = weaponComponentCommand(componentChoice_);
    if (!componentPreview_ || componentPreview_->revision != p.revision || componentPreviewProfile_ != p.profileId || componentPreviewCommand_ != command) {
        componentPreview_ = queryWeaponComponentChange(p, publishedContentRegistry(), command);
        componentPreviewCommand_ = command; componentPreviewProfile_ = p.profileId;
    }
    return *componentPreview_;
}
void App::closeWeaponComponentsUi() {
    if (inventoryWeaponComponentsOpen_) inventoryWeaponComponentsOpen_ = false;
    else {
        weaponComponentsOpen_ = false;
        supplyUi_.selection.reset(); supplyRowsRevision_.reset(); supplyUi_.press.reset();
    }
    resetWeaponComponentsUi(); uiMessage_.clear();
    input_.suppressPrimaryPointerUntilRelease();
}
void App::handleWeaponComponentsEvent(Kind kind, Vec2 position, int delta) {
    if(profileUiBusy())return;
    componentPointer_=position;
    const bool base = gameFlow_.state() == GameFlowState::Base;
    const bool raid = gameFlow_.state() == GameFlowState::Raid;
    const bool validSource = (inventoryWeaponComponentsOpen_ && (inventoryOverlayState_.isOpen() ||
        (base && gameFlow_.activeBaseFacility() == BaseFacilityKind::Storage))) ||
        (weaponComponentsOpen_ && base && gameFlow_.activeBaseFacility() == BaseFacilityKind::Supply);
    if (!validSource || (!base && !raid) || pauseMenu_.isOpen() || developerWeaponPanelOpen_ || !windowHasInputFocus_) {
        componentPress_.reset(); return;
    }
    refreshWeaponComponents(kind != Kind::Move);
    const bool canSelectWeapon = weaponComponentsOpen_ && !inventoryWeaponComponentsOpen_;
    if (kind == Kind::Wheel) {
        componentPress_.reset();
        if (!delta) return;
        if (uiContains(uiComponentDetails(), position)) {
            componentDetailScroll_ = std::max(0, componentDetailScroll_ + delta * 3); return;
        }
        const bool weapon = canSelectWeapon && componentWeaponSelectorOpen_ &&
            uiContains(kUiComponentWeaponList, position);
        const bool choice = componentPickerOpen_ && uiContains(kUiComponentChoices, position);
        if (!weapon && !choice) return;
        auto &page = weapon ? componentWeaponPage_ : componentChoicePage_;
        const auto count = uiComponentPageCount(weapon ? componentRows_.weapons.size() : componentRows_.choices.size());
        page = static_cast<std::size_t>(std::clamp(static_cast<int>(page) + delta, 0, static_cast<int>(count) - 1));
        clearWeaponComponentAction(); uiMessage_.clear(); return;
    }
    const auto command = componentActionSelected_ ? std::optional{weaponComponentCommand(componentChoice_)} : std::nullopt;
    const auto hit = hitUiWeaponComponents(position, componentRows_, componentWeaponPage_, componentChoicePage_,
        command, componentPickerOpen_, canSelectWeapon, componentWeaponSelectorOpen_);
    if (kind == Kind::Move) {
        if (hit != componentPress_) componentPress_.reset();
        const auto hover = hit && hit->control == Control::Choice ? std::optional{hit->id} : std::nullopt;
        if (hover != componentHover_) {
            componentHover_ = hover;
            componentHoverPlan_.reset();
            if (hover) componentHoverPlan_ = queryWeaponComponentChange(gameSession_.profile(), publishedContentRegistry(),
                weaponComponentCommand(*hover));
        }
        return;
    }
    if (kind == Kind::Down) { componentPress_ = hit; return; }
    const auto pressed = componentPress_; componentPress_.reset();
    if (!hit || hit != pressed) {
        if (!hit && !pressed && !uiContains(kUiComponentWeaponList, position))
            componentWeaponSelectorOpen_ = false;
        return;
    }
    switch (hit->control) {
    case Control::Back: closeWeaponComponentsUi(); return;
    case Control::WeaponSelector:
        componentWeaponSelectorOpen_ = !componentWeaponSelectorOpen_;
        clearWeaponComponentAction();
        break;
    case Control::Weapon:
        clearWeaponComponentAction();
        componentWeaponSelectorOpen_ = componentPickerOpen_ = false;
        componentWeapon_ = hit->id;
        componentChoicePage_ = 0;
        break;
    case Control::Slot:
        clearWeaponComponentAction();
        componentWeaponSelectorOpen_ = false;
        componentPickerOpen_ = true;
        componentSlot_ = static_cast<WeaponComponentSlot>(hit->index);
        componentSlotSelectedAt_ = SDL_GetTicks();
        componentChoicePage_ = 0;
        break;
    case Control::Choice:
        clearWeaponComponentAction(); componentChoice_ = hit->id; componentActionSelected_ = true;
        componentHover_ = hit->id; componentHoverPlan_ = weaponComponentPreview(); break;
    case Control::WeaponPrevious: case Control::WeaponNext: case Control::ChoicePrevious: case Control::ChoiceNext: {
        auto &page = (hit->control == Control::WeaponPrevious || hit->control == Control::WeaponNext) ? componentWeaponPage_ : componentChoicePage_;
        const auto count = uiComponentPageCount((&page == &componentWeaponPage_) ? componentRows_.weapons.size() : componentRows_.choices.size());
        const int direction = (hit->control == Control::WeaponPrevious || hit->control == Control::ChoicePrevious) ? -1 : 1;
        page = static_cast<std::size_t>(std::clamp(static_cast<int>(page) + direction, 0, static_cast<int>(count) - 1));
        clearWeaponComponentAction(); break;
    }
    case Control::MoreAttributes: componentSecondaryAttributes_ = !componentSecondaryAttributes_; return;
    case Control::Confirm: {
        if (!command || !componentPreview_ || !componentPreview_->canCommit) return;
        if (gameSession_.playerActionState().active()) {
            uiMessage_ = "WEAPON ACTION IN PROGRESS";
            return;
        }
        // Re-query once on explicit confirmation. Never silently accept a plan
        // different from the preview, even if an external caller missed revision.
        const auto fresh = queryWeaponComponentChange(gameSession_.profile(), publishedContentRegistry(), *command);
        if (!samePlan(*componentPreview_, fresh)) {
            clearWeaponComponentAction(); uiMessage_ = "COMPONENT STATE CHANGED - SELECT AGAIN"; return;
        }
        submitProfileUi<InventoryReceipt>(*command,nextProfileTransactionId("weapon-component"),[this](const auto &receipt){
            gameAudio_.play(receipt.succeeded?SoundEventId::UiConfirm:SoundEventId::UiDeny);
            if(receipt.succeeded){clearWeaponComponentAction();refreshWeaponComponents(true);uiMessage_="COMPONENT CHANGE SAVED";}
            else {uiMessage_=receipt.message;componentDetailScroll_=0;}
        });
        return;
    }
    }
    uiMessage_.clear(); refreshWeaponComponents();
    if (componentActionSelected_) static_cast<void>(weaponComponentPreview());
}

namespace {
using Slot = WeaponComponentSlot;
using SlotIcon = std::array<std::string_view,8>;
constexpr SDL_Color ink{231,225,215,255};

// Neutral category silhouettes, independent of the mounted item's inventory art.
constexpr std::array<SlotIcon,kUiComponentSlotCount> mountIcons{{
    {"","          ##"," ###########","############","############"," ###########","          ##",""}, // barrel
    {"","   ########","  ##########"," ###########","  ##########","   # # # #","    # # #",""}, // handguard
    {"","  ########","   ######","   #####","   #####","    ####","    ####","    ####"}, // foregrip
    {"","         ###","  ##########"," ###########"," ###########","  ##########","         ###",""}, // light
    {"","   #######","  #########"," ###########"," ###########","  #########","   #######",""}, // muzzle
    {"","   ####","  ##  ##","  ##  ##","  ##  #####","  ##########"," ###########",""}, // optic
    {"","       #####","  ##########"," ###########"," ###########"," ##    #####","       #####",""}, // stock
    {"  ######","  ######","  ######","   ######","   ######","    #####","    ######","     #####"}, // magazine
    {"   #####","  ######","  #####","  #####"," ### ##"," #####"," #####","  ####"}, // rear grip
    {"","   ########","  ##########"," ###########"," ###########","  ## # # ##","  ##     ##",""}, // special
    {"","        ####"," ###########","############","############"," ###########","        ####",""}, // tactical
    {"","     ###"," #########"," ###########"," ##########","  ########","    ####",""}, // auxiliary
    {"","   ###","  ########"," ###########"," ###########","  ########","   ####",""} // laser
}};
}

void App::renderWeaponComponents() {
    refreshWeaponComponents();
    const auto &profile = gameSession_.profile();
    const auto &content = publishedContentRegistry();
    const auto language = uiTextRenderer_.language();
    const bool en = language == UiLanguage::English;
    const auto *selected = componentActionSelected_ ? &weaponComponentPreview() : nullptr;
    const auto *preview = componentHoverPlan_ ? &*componentHoverPlan_ : selected;
    const auto *weapon = profile.assets.find(componentWeapon_);
    const std::span<const WeaponMountConflict> conflicts = preview ? std::span{preview->mountConflicts}
                                                                  : std::span<const WeaponMountConflict>{};
    constexpr SDL_Color muted{177,170,159,255}, accent{226,191,149,255};
    constexpr SDL_Color warning{235,140,122,255}, good{139,199,140,255}, border{87,75,68,255};
    constexpr SDL_Color panel{25,28,31,255}, card{32,35,38,255}, focus{58,46,40,255}, conflictFill{57,38,35,255};

    SDL_BlendMode oldBlend{};
    SDL_GetRenderDrawBlendMode(renderer_, &oldBlend);
    const bool oldPixel=uiTextRenderer_.pixelStyle();
    if (!(fieldKit_ && fieldKit_->hasWeaponPage() && fieldKit_->draw(!en, true))) {
        SDL_SetRenderDrawColor(renderer_, 21,24,27,255);
        const SDL_FRect screen{0,0,1280,720};
        SDL_RenderFillRect(renderer_, &screen);
    }
    uiTextRenderer_.setPixelStyle(true);
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);

    const auto paint = [&](SDL_Color color) {
        SDL_SetRenderDrawColor(renderer_, color.r, color.g, color.b, color.a);
    };
    const auto fill = [&](SDL_FRect box, SDL_Color color) {
        paint(color);
        SDL_RenderFillRect(renderer_, &box);
    };
    const auto text = [&](SDL_FRect box, std::string_view value, int size = 14, SDL_Color color = ink,
                          UiTextAlign align = UiTextAlign::Left, int lines = 1) {
        paint(color);
        uiTextRenderer_.renderBox(renderer_, box, value, {size, align, lines});
    };
    const auto line = [&](SDL_FRect box, SDL_Color color) {
        fill({box.x,box.y,box.w,1},color);
    };
    const auto hovered = [&](SDL_FRect box) {
        return windowHasInputFocus_ && uiContains(box,componentPointer_);
    };
    const auto button = [&](Control control, std::string_view label, bool enabled = true, bool primary = false) {
        const auto box=uiComponentControl(control);
        const auto hi=enabled && hovered(box);
        const auto background=primary && enabled ? SDL_Color{hi ? Uint8{118} : Uint8{92},52,45,255}
                                                 : hi ? focus : card;
        fill(box,background);
        line(box, primary && enabled ? warning : border);
        fill({box.x,box.y,3,box.h},enabled ? (primary ? warning : accent) : border);
        text({box.x+6, box.y+3, box.w-12, box.h-6},label,primary ? 17 : 15,enabled ? ink : muted,UiTextAlign::Center);
    };
    const auto icon = [&](Slot slot,float x,float y,SDL_Color color) {
        const auto &rows=mountIcons[static_cast<std::size_t>(slot)];
        paint(color);
        for (std::size_t row=0; row<rows.size(); ++row) {
            for (std::size_t start=0; start<rows[row].size();) {
                const auto count=rows[row].find_first_not_of('#',start);
                if (rows[row][start]!='#') { ++start; continue; }
                const auto end=count==std::string_view::npos ? rows[row].size() : count;
                const SDL_FRect run{x+2.f*start,y+2.f*row,2.f*(end-start),2.f};
                SDL_RenderFillRect(renderer_, &run);
                start=end;
            }
        }
    };
    const auto title = [&](Slot slot) { return uiModificationSlotLabel(slot,language); };
    const auto pages = [&](std::size_t page, std::size_t rows, Control previous, Control next, SDL_FRect caption) {
        const auto count=uiComponentPageCount(rows);
        if (count<=1) return;
        button(previous,"<",page!=0);
        button(next,">",page+1<count);
        text(caption,fmt::format("{}/{}",page+1,count),13,muted,UiTextAlign::Center);
    };

    fill({0,0,1280,80},{17,20,23,255});
    fill({0,77,1280,1},border);
    fill({0,78,184,3},{150,82,74,255});
    text({34,15,190,49},en ? "Weapon mod" : "WEAPON MODIFICATION",en ? 24 : 31);
    button(Control::Back,inventoryWeaponComponentsOpen_ ? "BACK TO INVENTORY" : "BACK TO SUPPLY");

    if (weapon && componentRows_.current) {
        if (const auto *sprite=gunsmithArt_.sprite(renderer_,profile,content,componentWeapon_)) {
            const auto placed=UiGunsmithArt::place(*sprite,kUiComponentPicture);
            SDL_RenderTexture(renderer_,sprite->texture.get(),&sprite->content,&placed);
        } else renderBaseSupplyImage(weapon->definitionId,kUiComponentPicture);
    } else text(kUiComponentPicture,"SELECT AN ACCESSIBLE WEAPON",15,muted,UiTextAlign::Center);

    const auto mountState = [&](std::size_t i) {
        const auto slot=static_cast<Slot>(i);
        const bool active=componentPickerOpen_ && componentSlot_==slot;
        const bool conflict=std::ranges::any_of(conflicts,[slot](const auto &entry){ return entry.slot==slot; });
        return std::pair{active,conflict};
    };
    const float selectionProgress = fieldKitReducedMotion_ ? 1.f :
        std::min(1.f,static_cast<float>(SDL_GetTicks()-componentSlotSelectedAt_)/120.f);
    for (std::size_t i=0; i<kUiComponentSlotCount; ++i) {
        if (!componentRows_.supported[i] || !componentRows_.mounts[i]) continue;
        const auto box=uiComponentSlot(i,componentRows_);
        const auto point=*componentRows_.mounts[i];
        const auto [active,conflict]=mountState(i);
        const auto color=conflict ? warning : active ? accent : muted;
        const bool side=box.y>=204 && box.y<400;
        const bool before=side ? box.x<kUiComponentPicture.x : box.y<kUiComponentPicture.y;
        const float edge=side ? (before ? box.x+box.w : box.x) : (before ? box.y+box.h : box.y);
        const auto shift=before ? 12.f : -12.f;
        const SDL_FPoint end=side ? SDL_FPoint{edge,box.y+box.h/2}
                                  : SDL_FPoint{std::clamp(point.x,box.x+10,box.x+box.w-10),edge};
        const SDL_FPoint elbow=side ? SDL_FPoint{end.x+shift,end.y} : SDL_FPoint{end.x,end.y+shift};
        paint(color);
        SDL_RenderLine(renderer_,point.x,point.y,elbow.x,elbow.y);
        SDL_RenderLine(renderer_,elbow.x,elbow.y,end.x,end.y);
        fill({point.x-2,point.y-2,4,4},color);
    }
    for (std::size_t i=0; i<kUiComponentSlotCount; ++i) {
        if (!componentRows_.supported[i]) continue;
        const auto slot=static_cast<Slot>(i);
        const auto box=uiComponentSlot(i,componentRows_);
        const auto [active,conflict]=mountState(i);
        const auto signal=conflict ? warning : active ? accent : muted;
        const auto *part=profile.assets.find(componentRows_.installed[i]);
        const bool stockSlot=slot==Slot::Magazine || slot==Slot::Stock || slot==Slot::RearGrip;
        auto value=part ? localizeUiText(language,content.item(part->definitionId).displayName)
                        : std::string(stockSlot ? (en ? "Standard" : "默认配置") : (en ? "Not installed" : "未安装"));
        if (en && part) {
            constexpr std::pair<std::string_view,std::string_view> names[]{
                {"item.component.weapon_flashlight_basic","Flashlight"},
                {"item.component.auxiliary_flashlight","Aux light"},
                {"item.component.laser_indicator","Laser"},
                {"item.component.panoramic_red_dot","Red dot sight"},
                {"item.component.m14_tactical_frame","M14 rail frame"}
            };
            const auto name=std::ranges::find_if(names,[&](const auto &entry) {
                return entry.first==part->definitionId.value();
            });
            if (name!=std::end(names)) value=name->second;
        }
        fill(box,conflict ? conflictFill : active || hovered(box) ? focus : card);
        line(box,conflict ? warning : border);
        if (active && !conflict) line({box.x,box.y,box.w*selectionProgress,1},accent);
        fill({box.x,box.y,3,box.h},signal);
        icon(slot,box.x+12,box.y+(box.h-16)/2,signal);
        text({box.x+46,box.y+4,box.w-53,20},title(slot),13,signal);
        const auto device=std::ranges::find(componentRows_.powerDevices,componentRows_.installed[i],&WeaponLightBinding::deviceAssetId);
        const bool powered=device!=componentRows_.powerDevices.end();
        text({box.x+46,box.y+27,box.w-(powered ? 88.f : 54.f),box.h-28},value,15,part ? ink : muted,UiTextAlign::Left,2);
        if (powered) {
            const auto charge=queryWeaponLight(profile,content,*device,false);
            const auto width=uiBatteryFillWidth(charge.remainingMs,charge.capacityMs);
            const auto batteryColor=std::uint64_t{charge.remainingMs}*100 <= std::uint64_t{charge.capacityMs}*30
                ? warning : SDL_Color{48,209,88,255};
            const SDL_FRect battery{box.x+box.w-33,box.y+30,25,13};
            paint(width ? muted : warning);
            SDL_RenderRect(renderer_,&battery);
            fill({battery.x+26,battery.y+3,2,7},width ? muted : warning);
            if (width) fill({battery.x+2,battery.y+2,std::max(1.f,std::round(21.f*width/28.f)),9},batteryColor);
        }
    }

    fill(kUiComponentChoices,panel);
    line(kUiComponentChoices,border);
    text({48,501,680,27},componentPickerOpen_ ? title(componentSlot_) :
         (en ? "Select a mount" : "选择改装位置"),19);
    if (componentPickerOpen_) {
        if (componentRows_.choices.empty())
            text({48,544,818,24},en ? "No available parts for this mount" : "此挂位暂无可用配件",15,muted);
        for (std::size_t i=0; i<kUiComponentPageSize; ++i) {
            const auto index=componentChoicePage_*kUiComponentPageSize+i;
            if (index>=componentRows_.choices.size()) break;
            const auto &row=componentRows_.choices[index];
            const auto box=uiComponentChoiceRow(i);
            const bool mounted=row.id==componentRows_.installed[static_cast<std::size_t>(componentSlot_)];
            const bool chosen=componentActionSelected_ && componentChoice_==row.id;
            fill(box,chosen || hovered(box) ? focus : card);
            line(box,chosen ? accent : border);
            if (chosen) fill({box.x,box.y,3,box.h},accent);
            renderBaseSupplyImage(row.definitionId,{box.x+8,box.y+6,box.w-16,25});
            if (mounted) text({box.x+5,box.y+3,box.w-10,17},en ? "Fitted" : "已装",11,accent);
            text({box.x+5,box.y+31,box.w-10,31},row.name,13,ink,UiTextAlign::Center,2);
        }
        const auto installed=componentRows_.installed[static_cast<std::size_t>(componentSlot_)];
        if (componentActionSelected_ && componentChoice_==installed && installed)
            text({592,501,274,27},en ? "Restore standard" : "待确认  恢复默认结构",14,accent,UiTextAlign::Right);
        pages(componentChoicePage_,componentRows_.choices.size(),Control::ChoicePrevious,Control::ChoiceNext,{370,611,176,27});
    }

    fill({913,104,333,550},panel);
    line({913,104,333,24},border);
    text({932,121,287,34},en ? "Attribute changes" : "属性变化",23);
    text({1094,165,65,20},en ? "Current" : "当前",13,muted,UiTextAlign::Right);
    text({1160,165,63,20},en ? "Preview" : "预览",13,muted,UiTextAlign::Right);
    if (componentRows_.current) {
        const auto &now=*componentRows_.current;
        const auto *next=preview && preview->canCommit ? &preview->after : nullptr;
        const auto stat=[&](int row,std::string_view label,double value,double changed,bool decimals=false) {
            const float y=kUiComponentAttributes.y+16+28.f*row;
            const bool differs=next && value!=changed;
            if (differs) fill({929,y-2,298,26},focus);
            text({933,y,155,23},label,13,muted);
            text({1095,y,65,23},decimals ? fmt::format("{:.1f}",value) : fmt::format("{:.0f}",value),14,ink,UiTextAlign::Right);
            const auto after=next ? decimals ? fmt::format("{:.1f}",changed) : fmt::format("{:.0f}",changed) : std::string("-");
            text({1161,y,62,23},after,14,differs ? changed>value ? good : warning : muted,UiTextAlign::Right);
        };
        const auto &after=next ? *next : now;
        if (componentSecondaryAttributes_) {
            stat(0,"SHOT NOISE %",now.acoustics.noiseRadiusMultiplier*100,after.acoustics.noiseRadiusMultiplier*100);
            stat(1,en ? "Base damage" : "基础伤害",now.baseDamage,after.baseDamage);
            stat(2,en ? "Shot interval (ms)" : "射击间隔（毫秒）",now.shotIntervalSeconds*1000,after.shotIntervalSeconds*1000);
            stat(3,en ? "Maximum range" : "最大射程",now.maximumRange,after.maximumRange,true);
            stat(4,en ? "Projectile speed" : "弹速",now.logicalBallisticSpeed,after.logicalBallisticSpeed);
        } else {
            stat(0,"RECOIL CONTROL",now.recoilControl,after.recoilControl);
            stat(1,"STABILITY",now.stability,after.stability);
            stat(2,"HANDLING",now.handlingSpeed,after.handlingSpeed);
            stat(3,"ERGONOMICS",now.ergonomics,after.ergonomics);
            stat(4,"ACCURACY",now.accuracy,after.accuracy);
            stat(5,"EFFECTIVE RANGE",now.effectiveRange,after.effectiveRange,true);
        }
        button(Control::MoreAttributes,componentSecondaryAttributes_ ? (en ? "Core attributes" : "返回常用属性")
                                                                   : (en ? "Other attributes" : "其他属性"));
    }

    const auto conflictArea=uiComponentDetails();
    line(conflictArea,border);
    text({933,429,268,30},en ? "Mount conflicts" : "冲突改装位置",21);
    if (conflicts.empty())
        text({933,473,293,28},en ? "No conflicting mounts" : "无冲突挂位",15,muted);
    constexpr int visibleConflicts=3;
    componentDetailScroll_=std::clamp(componentDetailScroll_,0,std::max(0,static_cast<int>(conflicts.size())-visibleConflicts));
    for (std::size_t i=0; i<visibleConflicts && i+componentDetailScroll_<conflicts.size(); ++i) {
        const auto &entry=conflicts[i+componentDetailScroll_];
        const float y=462+30.f*i;
        fill({931,y,297,28},conflictFill);
        fill({931,y,2,28},warning);
        icon(entry.slot,938,y+6,warning);
        text({968,y+3,119,23},title(entry.slot),14,warning);
        const auto reason=entry.reason==WeaponMountConflictReason::MissingMount
            ? (en ? "Mount required" : "缺少挂载条件") : (en ? "Incompatible" : "配件不兼容");
        text({1087,y+3,133,23},reason,12,muted,UiTextAlign::Right);
    }
    if (conflicts.size()>visibleConflicts)
        text({1180,433,47,20},fmt::format("{}/{}",componentDetailScroll_+1,conflicts.size()),12,muted,UiTextAlign::Right);

    const bool busy=gameSession_.playerActionState().active().has_value() || profileUiBusy();
    const auto installed=componentRows_.installed[static_cast<std::size_t>(componentSlot_)];
    const auto feedback=preview && !preview->canCommit ? std::string_view(preview->message)
                        : !uiMessage_.empty() ? std::string_view(uiMessage_)
                        : busy ? std::string_view("WEAPON ACTION IN PROGRESS") : std::string_view{};
    text({931,553,297,48},feedback,13,preview && !preview->canCommit ? warning : muted,UiTextAlign::Left,2);
    const auto action=componentActionSelected_ && componentChoice_==installed && installed
        ? (en ? "Confirm restore" : "确认恢复") : uiComponentActionLabel(installed,componentChoice_);
    button(Control::Confirm,action,selected && selected->canCommit && !busy,true);
    fill({0,670,1280,50},{17,20,23,255});
    text({34,680,360,29},inventoryWeaponComponentsOpen_ ? (en ? "Esc   Back to inventory" : "Esc   返回背包") : "Esc",14,muted);

    const auto weaponName=weapon && componentRows_.current
        ? compactUiItemName(content.item(weapon->definitionId),language) : std::string{};
    if (weaponComponentsOpen_ && !inventoryWeaponComponentsOpen_) {
        const auto choose=en ? "Select weapon" : "选择枪械";
        button(Control::WeaponSelector,fmt::format("{}  {}",weaponName.empty() ? choose : weaponName,
            componentWeaponSelectorOpen_ ? "-" : "+"),!componentRows_.weapons.empty());
        if (componentWeaponSelectorOpen_) {
            fill(kUiComponentWeaponList,panel);
            line(kUiComponentWeaponList,accent);
            for (std::size_t i=0; i<kUiComponentPageSize; ++i) {
                const auto index=componentWeaponPage_*kUiComponentPageSize+i;
                if (index>=componentRows_.weapons.size()) break;
                const auto &row=componentRows_.weapons[index];
                const auto box=uiComponentWeaponRow(i);
                fill(box,row.id==componentWeapon_ || hovered(box) ? focus : card);
                renderBaseSupplyImage(row.definitionId,{box.x+5,box.y+7,49,30});
                text({box.x+60,box.y+4,167,19},row.name,13);
                text({box.x+60,box.y+24,167,18},row.source,11,muted);
            }
            pages(componentWeaponPage_,componentRows_.weapons.size(),Control::WeaponPrevious,Control::WeaponNext,{297,395,128,27});
        }
    } else text({231,25,410,34},weaponName,18,accent);
    uiTextRenderer_.setPixelStyle(oldPixel);
    SDL_SetRenderDrawBlendMode(renderer_,oldBlend);
}
