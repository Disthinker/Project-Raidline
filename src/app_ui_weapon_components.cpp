#include "app.h"

#include <algorithm>
#include <fmt/format.h>

namespace {
using Control = UiComponentControl;
using Kind = UiComponentEventKind;
std::string_view slotLabel(WeaponComponentSlot slot, UiLanguage language) {
    switch (slot) {
    case WeaponComponentSlot::Barrel: return "BARREL";
    case WeaponComponentSlot::Handguard: return language == UiLanguage::English ? "FOREND" : "HANDGUARD";
    case WeaponComponentSlot::Grip: return language == UiLanguage::English ? "FOREGRIP" : "前握把";
    case WeaponComponentSlot::Light: return language == UiLanguage::English ? "LIGHT" : "WEAPON LIGHT";
    case WeaponComponentSlot::Muzzle: return "MUZZLE";
    case WeaponComponentSlot::Optic: return "OPTIC";
    case WeaponComponentSlot::Stock: return language == UiLanguage::English ? "STOCK" : "枪托";
    default: {
        const auto key = weaponComponentSlotKey(slot);
        if (key == "magazine") return language == UiLanguage::English ? "MAGAZINE" : "弹匣";
        if (key == "rear_grip") return language == UiLanguage::English ? "REAR GRIP" : "后握把";
        if (key == "special") return language == UiLanguage::English ? "SPECIAL" : "特殊组件";
        if (key == "tactical") return language == UiLanguage::English ? "TACTICAL" : "战术配件";
        return key;
    }
    }
}
bool samePlan(const WeaponComponentPlan &a, const WeaponComponentPlan &b) {
    if (a.canCommit != b.canCommit || a.revision != b.revision || a.before != b.before ||
        a.after != b.after || a.returned.size() != b.returned.size()) return false;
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
    const bool changed = componentRowsRevision_ &&
        (*componentRowsRevision_ != p.revision || componentRowsProfile_ != p.profileId);
    if (changed) {
        if (componentActionSelected_) uiMessage_ = "COMPONENT STATE CHANGED - SELECT AGAIN";
        clearWeaponComponentAction();
        if (componentRowsProfile_ != p.profileId) componentWeapon_ = 0;
    }
    if (!force && !changed && componentRowsRevision_ && componentRowsWeapon_ == componentWeapon_ &&
        componentRowsSlot_ == componentSlot_ && componentRowsLanguage_ == uiTextRenderer_.language()) return;
    const auto project = [&] {
        auto rows = projectUiWeaponComponents(p, publishedContentRegistry(), componentWeapon_, componentSlot_, uiTextRenderer_.language());
        if (const auto* gun = rows.current ? p.assets.find(componentWeapon_) : nullptr) {
            std::vector<UiGunsmithMountedPart> installed;
            for (std::size_t i = 0; i < rows.installed.size(); ++i)
                if (const auto* part = p.assets.find(rows.installed[i]))
                    installed.push_back({std::string(weaponComponentSlotKey(static_cast<WeaponComponentSlot>(i))),
                                         std::string(part->definitionId.value())});
            if (const auto* slots = gunsmithArt_.slots(gun->definitionId.value(), installed)) {
                for (std::size_t i = 0; i < rows.supported.size(); ++i) {
                    const auto key = weaponComponentSlotKey(static_cast<WeaponComponentSlot>(i));
                    rows.supported[i] = std::find(slots->begin(), slots->end(), key) != slots->end();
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
    return {componentWeapon_, componentSlot_, choice == installed ? AssetInstanceId{} : choice};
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

void App::renderWeaponComponents() {
    refreshWeaponComponents();
    const auto &profile = gameSession_.profile();
    const auto &content = publishedContentRegistry();
    const auto language = uiTextRenderer_.language();
    const bool english = language == UiLanguage::English;
    const auto *selected = componentActionSelected_ ? &weaponComponentPreview() : nullptr;
    const auto *preview = componentHoverPlan_ ? &*componentHoverPlan_ : selected;
    const auto focused = componentHover_.value_or(componentChoice_);
    const auto *focusPart = (componentHover_ || selected) ? profile.assets.find(focused) : nullptr;
    const auto *weapon = profile.assets.find(componentWeapon_);
    const auto text = [&](SDL_FRect box, std::string_view value, int size = 14, UiTextAlign align = UiTextAlign::Left, bool muted = false) {
        SDL_SetRenderDrawColor(renderer_, muted ? 150 : 222, muted ? 169 : 231, muted ? 164 : 226, 255);
        uiTextRenderer_.renderBox(renderer_, box, value, {size, align, 1});
    };
    const auto fill = [&](SDL_FRect box, SDL_Color color) {
        SDL_SetRenderDrawColor(renderer_, color.r, color.g, color.b, color.a);
        SDL_RenderFillRect(renderer_, &box);
    };
    const auto button = [&](Control c, std::string_view label, bool enabled = true) {
        renderFoundationButton(3400 + static_cast<int>(c), uiComponentControl(c), label, enabled, false, false, {}, 14);
    };
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
    fill({0, 0, 1280, 720}, {7, 14, 14, 100});
    const SDL_FRect panel{72, 54, 1136, 610};
    fill(panel, {21, 29, 31, 250});
    SDL_SetRenderDrawColor(renderer_, 80, 111, 105, 255);
    SDL_RenderRect(renderer_, &panel);
    fill(kUiComponentDiagram, {29, 41, 42, 255});
    fill(uiComponentDetails(), {27, 38, 40, 255});
    text({92, 70, 220, 34}, "WEAPON MODIFICATION", 23);
    button(Control::Back, inventoryWeaponComponentsOpen_ ? "BACK TO INVENTORY" : "BACK TO SUPPLY");

    const auto pages = [&](std::size_t page, std::size_t rows, Control previous, Control next, SDL_FRect caption) {
        const auto count = uiComponentPageCount(rows);
        if (count <= 1) return;
        button(previous, "<", page != 0);
        button(next, ">", page + 1 < count);
        text(caption, fmt::format("{}/{}", page + 1, count), 12, UiTextAlign::Center, true);
    };
    if (weapon && componentRows_.current) {
        if (const auto *sprite = gunsmithArt_.sprite(renderer_, profile, content, componentWeapon_)) {
            const auto placed = UiGunsmithArt::place(*sprite, kUiComponentPicture);
            SDL_RenderTexture(renderer_, sprite->texture.get(), &sprite->content, &placed);
        } else {
            renderBaseSupplyImage(weapon->definitionId, kUiComponentPicture);
        }
    } else {
        text(kUiComponentPicture, "SELECT AN ACCESSIBLE WEAPON", 14, UiTextAlign::Center);
    }

    for (std::size_t i = 0; i < kUiComponentSlotCount; ++i) {
        if (!componentRows_.supported[i]) continue;
        const auto slot = static_cast<WeaponComponentSlot>(i);
        const auto box = uiComponentSlot(i, componentRows_);
        const bool active = componentPickerOpen_ && componentSlot_ == slot;
        if (const auto &point = componentRows_.mounts[i]) {
            const SDL_FPoint end{std::clamp(point->x, box.x + 8, box.x + box.w - 8),
                                std::clamp(point->y, box.y + 8, box.y + box.h - 8)};
            const bool side = box.y >= kUiComponentPicture.y - 3 && box.y < kUiComponentPicture.y + kUiComponentPicture.h;
            const bool before = side ? box.x < kUiComponentPicture.x : box.y < kUiComponentPicture.y;
            const auto color = active ? SDL_Color{161, 234, 214, 255} : SDL_Color{110, 172, 158, 192};
            SDL_SetRenderDrawColor(renderer_, color.r, color.g, color.b, color.a);
            if (side) {
                const float edge = before ? box.x + box.w : box.x;
                const float bend = edge + (before ? 9 : -9);
                SDL_RenderLine(renderer_, point->x, point->y, bend, end.y);
                SDL_RenderLine(renderer_, bend, end.y, edge, end.y);
            } else {
                const float edge = before ? box.y + box.h : box.y;
                const float bend = edge + (before ? 6 : -6);
                SDL_RenderLine(renderer_, point->x, point->y, end.x, bend);
                SDL_RenderLine(renderer_, end.x, bend, end.x, edge);
            }
            fill({point->x - 2, point->y - 2, 4, 4}, color);
        }
        renderFoundationButton(3440 + static_cast<int>(i), box, "", true, false, active, {}, 14);
        if (const auto *part = profile.assets.find(componentRows_.installed[i]))
            renderBaseSupplyImage(part->definitionId, {box.x + 6, box.y + 3, box.w - 12, box.h - 21});
        else text({box.x + 3, box.y + 4, box.w - 6, box.h - 22}, "+", 16, UiTextAlign::Center, true);
        text({box.x + 3, box.y + box.h - 20, box.w - 6, 18}, slotLabel(slot, language), 12, UiTextAlign::Center);
    }
    if (componentPickerOpen_) {
        if (componentRows_.choices.empty())
            text({102, 382, 790, 24}, english ? "No available parts for this mount" : "此挂点暂无可用配件", 14, UiTextAlign::Center, true);
        for (std::size_t i = 0; i < kUiComponentPageSize; ++i) {
            const auto index = componentChoicePage_ * kUiComponentPageSize + i;
            if (index >= componentRows_.choices.size()) break;
            const auto &r = componentRows_.choices[index];
            const auto box = uiComponentChoiceRow(i);
            renderFoundationButton(3460 + static_cast<int>(i), box, "", true, false,
                componentHover_ == r.id || (componentActionSelected_ && componentChoice_ == r.id), {}, 13);
            renderBaseSupplyImage(r.definitionId, {box.x + 6, box.y + 5, box.w - 12, 30});
            text({box.x + 4, box.y + 38, box.w - 8, 18}, r.name, 12, UiTextAlign::Center);
            if (r.id == componentRows_.installed[static_cast<std::size_t>(componentSlot_)]) {
                fill({box.x + box.w - 50, box.y + 3, 46, 17}, {19, 45, 43, 245});
                text({box.x + box.w - 50, box.y + 3, 46, 17}, english ? "Fitted" : "已装", 11, UiTextAlign::Center);
            }
        }
        pages(componentChoicePage_, componentRows_.choices.size(), Control::ChoicePrevious, Control::ChoiceNext, {380,442,238,20});
    }

    const auto detail = uiComponentDetails();
    text({detail.x+12, detail.y+9, detail.w-24, 23},
        focusPart ? content.item(focusPart->definitionId).displayName : (english ? "Component" : "配件"), 15);
    std::vector<std::string> details;
    const auto add = [&](std::string_view value) {
        for (const auto &line : wrapUiText(localizeUiText(language, value), detail.w - 24, 0,
            [&](std::string_view s) { return uiTextRenderer_.measure(s, 12); })) details.push_back(line.text);
    };
    if (!uiMessage_.empty()) add(uiMessage_);
    if (focusPart) {
        const auto& definition = content.item(focusPart->definitionId);
        if (const auto& part = definition.weaponComponent) {
            const auto stat = [&](const char* label, double delta) {
                if (delta) add(fmt::format("{} {:+g}", localizeUiText(language,label), delta));
            };
            stat("RECOIL CONTROL", part->recoilControl);
            stat("STABILITY", part->stability);
            stat("HANDLING", part->handlingSpeed);
            stat("ERGONOMICS", part->ergonomics);
            stat("ACCURACY", part->accuracy);
            stat("EFFECTIVE RANGE", part->effectiveRange);
        }
        for (const auto &line : projectUiItemSummary(*focusPart, content.item(focusPart->definitionId))) add(line);
        const auto row = std::find_if(componentRows_.choices.begin(), componentRows_.choices.end(), [&](const auto &r){ return r.id == focused; });
        if (row != componentRows_.choices.end()) add(row->source);
    }
    if (preview && preview->canCommit) {
        for (const auto &returned : preview->returned) {
            if (const auto *part = profile.assets.find(returned.assetId))
                add("RETURN PART: " + localizeUiText(language, content.item(part->definitionId).displayName));
            if (returned.destination.container.kind == ProfileContainerKind::Stash)
                add(uiComponentStashDestination(profile, content, returned.destination.origin));
            else add(english ? "Carried inventory" : "随身收纳");
        }
    } else if (preview) add(preview->message);
    else add(english ? "Select a mount to inspect its parts." : "点击挂点查看可用配件");
    constexpr int visible = 12;
    componentDetailScroll_ = std::clamp(componentDetailScroll_, 0, std::max(0, static_cast<int>(details.size()) - visible));
    for (int i = 0; i < visible && i + componentDetailScroll_ < static_cast<int>(details.size()); ++i)
        text({detail.x+12, detail.y+43+i*20.0F, detail.w-24, 19}, details[componentDetailScroll_ + i], 12);
    if (details.size() > visible) text({detail.x+12, detail.y+295, detail.w-24, 20}, "SCROLL TO READ ALL DETAILS", 12, UiTextAlign::Right, true);

    fill({92,481,1088,1}, {71, 101, 92, 255});
    text({92, 486, 700, 24}, english ? "Weapon attributes" : "枪械属性", 16);
    if (componentRows_.current) {
        const auto &now = *componentRows_.current;
        const auto &next = preview && preview->canCommit ? preview->after : now;
        const auto stat = [&](int index, const char *label, double before, double after, bool fractional = false) {
            const float x = 92 + 274.0F * (index % 4), y = 516 + 27.0F * (index / 4);
            const auto number = [fractional](double n) { return fractional ? fmt::format("{:.1f}", n) : fmt::format("{:.0f}", n); };
            const auto a = number(before), b = number(after);
            text({x, y, 122, 24}, label, 13, UiTextAlign::Left, true);
            text({x+122, y, 124, 24}, a == b ? a : fmt::format("{} → {}", a, b), 14, UiTextAlign::Right);
            fill({x, y+22, 246, 1}, {48, 66, 64, 255});
        };
        stat(0, "RECOIL CONTROL", now.recoilControl, next.recoilControl);
        stat(1, "STABILITY", now.stability, next.stability);
        stat(2, "HANDLING", now.handlingSpeed, next.handlingSpeed);
        stat(3, "ERGONOMICS", now.ergonomics, next.ergonomics);
        stat(4, "ACCURACY", now.accuracy, next.accuracy);
        stat(5, "EFFECTIVE RANGE", now.effectiveRange, next.effectiveRange, true);
        stat(6, "SHOT NOISE %", now.acoustics.noiseRadiusMultiplier*100, next.acoustics.noiseRadiusMultiplier*100);
        stat(7, english ? "Base damage" : "基础伤害", now.baseDamage, next.baseDamage);
        stat(8, english ? "Shot interval (ms)" : "射击间隔（毫秒）", now.shotIntervalSeconds*1000, next.shotIntervalSeconds*1000);
        stat(9, english ? "Maximum range" : "最大射程", now.maximumRange, next.maximumRange, true);
        stat(10, english ? "Projectile speed" : "弹速", now.logicalBallisticSpeed, next.logicalBallisticSpeed);
    }
    const bool busy = gameSession_.playerActionState().active().has_value();
    const auto installed = componentRows_.installed[static_cast<std::size_t>(componentSlot_)];
    button(Control::Confirm, uiComponentActionLabel(installed, componentChoice_), selected && selected->canCommit && !busy);
    if (busy && uiMessage_.empty()) text({92,610,811,28}, "WEAPON ACTION IN PROGRESS", 13);
    if (!uiMessage_.empty()) text({92,610,811,28}, uiMessage_, 13);

    const auto weaponName = weapon && componentRows_.current
        ? compactUiItemName(content.item(weapon->definitionId), language)
        : std::string{};
    if (weaponComponentsOpen_ && !inventoryWeaponComponentsOpen_) {
        const auto chooseWeapon = english ? "Select weapon" : "选择枪械";
        button(Control::WeaponSelector,
            fmt::format("{}  {}", weaponName.empty() ? chooseWeapon : weaponName, componentWeaponSelectorOpen_ ? "▴" : "▾"),
            !componentRows_.weapons.empty());
        if (componentWeaponSelectorOpen_) {
            fill(kUiComponentWeaponList, {20, 32, 34, 255});
            SDL_SetRenderDrawColor(renderer_, 80, 111, 105, 255);
            SDL_RenderRect(renderer_, &kUiComponentWeaponList);
            for (std::size_t i = 0; i < kUiComponentPageSize; ++i) {
                const auto index = componentWeaponPage_ * kUiComponentPageSize + i;
                if (index >= componentRows_.weapons.size()) break;
                const auto &row = componentRows_.weapons[index];
                const auto box = uiComponentWeaponRow(i);
                renderFoundationButton(3420 + static_cast<int>(i), box, "", true, false, row.id == componentWeapon_, {}, 14);
                renderBaseSupplyImage(row.definitionId, {box.x + 5, box.y + 7, 50, 30});
                text({box.x + 62, box.y + 4, 150, 19}, row.name, 13);
                text({box.x + 62, box.y + 24, 150, 18}, row.source, 11, UiTextAlign::Left, true);
            }
            pages(componentWeaponPage_, componentRows_.weapons.size(), Control::WeaponPrevious, Control::WeaponNext,
                {156, 439, 100, 20});
        }
    } else {
        text({326, 71, 400, 32}, weaponName, 18);
    }
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
}
