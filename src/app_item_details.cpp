#include "app.h"
#include "equipment_access.h"
#include "app_view_support.h"
#include "first_raid_guidance.h"
#include "content_registry.h"
#include "profile_container_presentation.h"
#include "raid_tactical_map_presentation.h"
#include <fmt/core.h>
#include <algorithm>
#include <cstdint>
#include <optional>
#include <variant>

using namespace raidline::view;

namespace
{
std::vector<AssetInstanceId> detailBatteries(const ProfileState &profile, bool carriedOnly)
{
    std::vector<AssetInstanceId> result;
    for (const auto &[id, asset] : profile.assets.records())
        if (std::holds_alternative<StoredAssetLocation>(asset.location) && publishedContentRegistry().item(asset.definitionId).battery &&
            (carriedOnly ? assetIsCarried(profile,id) : assetIsBaseAccessible(profile,id))) result.push_back(id);
    return result;
}

ItemDetailsDevice detailDevice(const GameSession &session, const ProfileState &profile,
                               const ContentRegistry &content, const AssetRecord &asset, bool inRaid)
{
    const auto &definition = content.item(asset.definitionId);
    if (definition.weaponUse) {
        const auto binding = findWeaponLight(profile, content, asset.instanceId);
        const auto active = session.activeWeaponLight();
        const auto light = queryWeaponLight(profile, content, binding,
            inRaid && active.binding.weaponAssetId == asset.instanceId && active.output);
        return {binding.deviceAssetId, binding.batteryAssetId, light.remainingMs,
            light.capacityMs, lightStateLabel(light)};
    }

    NightVisionProjection vision;
    if (supportsUiNightVisionMount(content, definition)) {
        const auto binding = findNightVision(profile, content, asset.instanceId);
        const auto active = session.activeNightVision();
        vision = queryNightVision(profile, content, binding,
            inRaid && active.binding.helmetAssetId == asset.instanceId && active.output);
    } else if (definition.nightVision && asset.deviceState) {
        vision.binding.deviceAssetId = asset.instanceId;
        vision.vision = definition.nightVision->output;
        vision.switchOn = asset.deviceState->switchOn;
        vision.interrupted = asset.deviceState->interrupted;
        vision.flickering = asset.deviceState->flickerRemainingMs != 0;
        for (const auto &[id, cell] : profile.assets.records()) {
            const auto *installed = std::get_if<InstalledDeviceBatteryLocation>(&cell.location);
            if (!installed || installed->deviceAssetId != asset.instanceId) continue;
            vision.binding.batteryAssetId = id;
            vision.remainingCharges = cell.remainingCharges;
            vision.capacityCharges = content.item(cell.definitionId).maximumCharges;
            break;
        }
    }
    return {vision.binding.deviceAssetId, vision.binding.batteryAssetId,
        vision.remainingCharges, vision.capacityCharges, uiNightVisionStateLabel(vision)};
}

std::optional<HelmetDeviceCommand> detailHelmetFitting(const ProfileState &profile,
    const ContentRegistry &content, const AssetRecord &helmet, AssetInstanceId attachedDevice)
{
    if (profile.pendingRaid || profile.activeBaseDefense || !assetIsBaseAccessible(profile, helmet.instanceId))
        return std::nullopt;
    if (attachedDevice) return HelmetDeviceCommand{helmet.instanceId, 0};
    for (const auto &[id, asset] : profile.assets.records()) {
        if (!std::holds_alternative<StoredAssetLocation>(asset.location)) continue;
        const auto &device = content.item(asset.definitionId).nightVision;
        if (device && device->helmetDefinitionId == helmet.definitionId &&
            assetIsBaseAccessible(profile, id)) return HelmetDeviceCommand{helmet.instanceId, id};
    }
    return std::nullopt;
}
}

void App::handleProfileDetailsPointer(const InventoryPointerEvent &event, bool inRaid)
{
    if (!profileDetailsAsset_ || !windowHasInputFocus_ || pauseMenu_.isOpen() || !inventoryOverlayState_.isOpen()) {
        itemDetailsInteraction_ = {};
        deviceBatteryDrag_.reset();
        return;
    }
    if (event.type == InventoryPointerEventType::Motion && !itemDetailsInteraction_.held && !deviceBatteryDrag_) {
        deviceBatteryDragPosition_ = event.position;
        return;
    }
    const auto &profile = gameSession_.profileForInventoryPresentation();
    const auto *asset = profile.assets.find(*profileDetailsAsset_);
    if (!asset) {
        profileDetailsAsset_.reset();
        itemDetailsInteraction_ = {};
        deviceBatteryDrag_.reset();
        return;
    }
    const auto &content = publishedContentRegistry();
    const auto &definition = content.item(asset->definitionId);
    const bool helmet = supportsUiNightVisionMount(content, definition);
    const bool diagram = definition.weaponUse && weaponDiagramAvailable();
    const auto devices = diagram ? findWeaponPowerDevices(profile, content, asset->instanceId) : std::vector<WeaponLightBinding>{};
    ItemDetailsDevice device;
    if (diagram) {
        for (const auto &binding : devices)
            if (binding.deviceAssetId == itemDetailsInteraction_.expandedDevice)
                device = {binding.deviceAssetId, binding.batteryAssetId};
    } else {
        device = detailDevice(gameSession_, profile, content, *asset, inRaid);
    }
    const bool canFit = helmet && gameFlow_.state() == GameFlowState::Base &&
        gameFlow_.baseWorld().canAccessStash();
    const auto fitting = canFit
        ? detailHelmetFitting(profile, content, *asset, device.device) : std::nullopt;
    const bool carriedOnly = carriedGearOnly(&gameFlow_.baseWorld(), inRaid);
    const bool accessible = carriedOnly ? assetIsCarried(profile, asset->instanceId)
                                   : assetIsBaseAccessible(profile, asset->instanceId);
    const bool hasBatteryTray = (definition.weaponUse && (!diagram || device.device)) ||
        ((helmet || definition.nightVision) && device.device && accessible);
    const auto batteries = hasBatteryTray ? detailBatteries(profile, carriedOnly) : std::vector<AssetInstanceId>{};
    if (deviceBatteryPage_ * kUiDetailsBatteryPageSize >= batteries.size()) deviceBatteryPage_ = 0;
    const bool hadDrag = deviceBatteryDrag_.has_value();
    const bool changed = itemDetailsInteraction_.synchronize({asset->instanceId, device.device,
        profile.revision, deviceBatteryPage_, uiTextRenderer_.language(), carriedOnly,
        fitting ? std::optional{fitting->deviceAssetId} : std::nullopt});
    if (changed) deviceBatteryDrag_.reset();
    deviceBatteryDragPosition_ = event.position;
    const auto controls = diagram ? weaponDiagramControls() : classicItemDetailsControls();
    auto hit = hitUiItemDetailsControl({event.position.x, event.position.y}, hasBatteryTray && (!diagram || device.device),
        deviceBatteryPage_, batteries.size(), device.battery != 0, fitting.has_value(), controls);
    AssetInstanceId icon{};
    for (const auto &binding : devices) {
        const auto target=weaponBatteryTarget(binding.deviceAssetId);
        if (target.w>0 && uiContains(target, {event.position.x,event.position.y})) {
            icon = binding.deviceAssetId;
            hit = UiItemDetailsControl::DeviceIcon;
            break;
        }
    }
    if (event.type == InventoryPointerEventType::Motion) {
        if (itemDetailsInteraction_.pressedDevice != icon) itemDetailsInteraction_.pressedDevice = 0;
        itemDetailsInteraction_.move(hit);
        return;
    }
    if (event.type == InventoryPointerEventType::LeftButtonDown) {
        if (!itemDetailsInteraction_.down(hit)) return;
        itemDetailsInteraction_.pressedDevice = icon;
        deviceBatteryDrag_.reset();
        if (hit || !hasBatteryTray || !device.device) return;
        for (std::size_t slot = 0; slot < kUiDetailsBatteryPageSize; ++slot) {
            const auto index = deviceBatteryPage_ * kUiDetailsBatteryPageSize + slot;
            if (index >= batteries.size() || !uiContains(controls.cell(slot), {event.position.x, event.position.y})) continue;
            const auto *source = profile.assets.find(batteries[index]);
            if (!source) return;
            deviceBatteryDrag_ = ProfileDragSource{source->instanceId, profile.revision, source->location, 1, source->orientation};
            input_.suppressPrimaryPointerUntilRelease();
            return;
        }
        return;
    }
    if (event.type != InventoryPointerEventType::LeftButtonUp) return;
    const auto operation = itemDetailsInteraction_.up(hit);
    const auto source = deviceBatteryDrag_;
    deviceBatteryDrag_.reset();
    if (changed) {
        if (hadDrag) uiMessage_ = "BATTERY SOURCE CHANGED";
        return;
    }
    if (operation == UiItemDetailsControl::DeviceIcon && icon && icon == itemDetailsInteraction_.pressedDevice) {
        itemDetailsInteraction_.expandedDevice = itemDetailsInteraction_.expandedDevice == icon ? 0 : icon;
        deviceBatteryPage_ = 0;
        uiMessage_.clear();
    } else if (operation == UiItemDetailsControl::Back) {
        inventoryWeaponComponentsOpen_ = false;
        profileDetailsAsset_.reset();
        itemDetailsInteraction_ = {};
        uiMessage_.clear();
    } else if (operation == UiItemDetailsControl::Previous || operation == UiItemDetailsControl::Next) {
        if (operation == UiItemDetailsControl::Previous) --deviceBatteryPage_;
        else ++deviceBatteryPage_;
        itemDetailsInteraction_.pressed.reset();
    } else if (operation == UiItemDetailsControl::ChangeHelmetDevice && fitting) {
        changeInventoryHelmetDevice(*fitting);
        itemDetailsInteraction_.pressed.reset();
    } else if (operation == UiItemDetailsControl::RemoveBattery) {
        changeInventoryBattery({device.device, 0});
        itemDetailsInteraction_.pressed.reset();
    } else if (source && hasBatteryTray && device.device &&
               uiContains(controls.drop, {event.position.x, event.position.y})) {
        if (!profileDragSourceMatches(profile, *source)) {
            uiMessage_ = "BATTERY SOURCE CHANGED";
        } else {
            changeInventoryBattery({device.device, source->instanceId});
        }
        itemDetailsInteraction_.pressed.reset();
    }
    input_.suppressPrimaryPointerUntilRelease();
}

void App::changeInventoryBattery(DeviceBatteryCommand command)
{
    if(deferInventoryBarrier([this,command]{changeInventoryBattery(command);}))return;
    const auto finish=[this](const InventoryReceipt &receipt){uiMessage_=receipt.succeeded?"BATTERY CHANGE COMPLETE":receipt.message;};
    if(gameSession_.alphaRaidActive() || gameSession_.developerRangeActive())
        finish(gameSession_.changeDeviceBattery(command,nextProfileTransactionId("device-battery")));
    else submitProfileUi<InventoryReceipt>(command,nextProfileTransactionId("device-battery"),finish);
}

void App::changeInventoryHelmetDevice(HelmetDeviceCommand command)
{
    if (deferInventoryBarrier([this, command] { changeInventoryHelmetDevice(command); })) return;
    submitProfileUi<InventoryReceipt>(command, nextProfileTransactionId("helmet-device"),
        [this, installing = command.deviceAssetId != 0](const InventoryReceipt &receipt) {
            uiMessage_ = !receipt.succeeded ? receipt.message :
                installing ? "NIGHT VISION INSTALLED" : "NIGHT VISION REMOVED";
        });
}

bool App::drawCurrentWeaponDiagram(const ProfileState &profile, const AssetRecord &asset)
{
    const auto &content = publishedContentRegistry();
    const auto language = uiTextRenderer_.language();
    const bool carriedOnly = carriedGearOnly(&gameFlow_.baseWorld(), gameSession_.alphaRaidActive());
    auto &cache = weaponDetailsCache_;
    if (!cache.model || !itemDetailsInteraction_.identity || cache.profile != &profile ||
        cache.profileId != profile.profileId || cache.revision != profile.revision ||
        cache.model->instanceId != asset.instanceId || cache.language != language || cache.inRaid != carriedOnly) {
        cache.profile = &profile;
        cache.profileId = profile.profileId;
        cache.revision = profile.revision;
        cache.language = language;
        cache.inRaid = carriedOnly;
        cache.model = projectUiItemDetails(profile, content, asset.instanceId, language);
        cache.slots = weaponDiagramSlots(profile,asset);
        cache.devices = findWeaponPowerDevices(profile, content, asset.instanceId);
        cache.batteries = detailBatteries(profile, carriedOnly);
        cache.ammo = projectUiAmmoInspectionLines(profile, content, asset, language);
    }
    if (!cache.model || !fieldKit_->draw(language == UiLanguage::SimplifiedChinese, true)) return false;
    ItemDetailsDevice device;
    for (const auto &binding : cache.devices) {
        if (binding.deviceAssetId != itemDetailsInteraction_.expandedDevice) continue;
        const auto light = queryWeaponLight(profile, content, binding, false);
        device = {binding.deviceAssetId, light.capacityMs ? binding.batteryAssetId : 0, light.remainingMs, light.capacityMs,
                  binding.laser ? "Laser Indicator" : "Weapon Flashlight"};
    }
    if (deviceBatteryPage_ * kUiDetailsBatteryPageSize >= cache.batteries.size()) deviceBatteryPage_ = 0;
    if (itemDetailsInteraction_.synchronize({asset.instanceId, device.device, profile.revision, deviceBatteryPage_,
                                              language, carriedOnly, std::nullopt})) deviceBatteryDrag_.reset();
    renderWeaponDiagram(profile, asset, *cache.model, device, cache.batteries);
    return true;
}

void App::renderProfileWeaponDetails()
{
    if (!profileDetailsAsset_) return;
    const auto &profile = gameSession_.profileForInventoryPresentation();
    const auto &content = publishedContentRegistry();
    if (weaponDiagramAvailable()) {
        const auto *selected = profile.assets.find(*profileDetailsAsset_);
        if (selected && content.item(selected->definitionId).weaponUse) {
            if (drawCurrentWeaponDiagram(profile, *selected)) return;
            weaponDiagramFailed_ = true;
        }
    }
    const auto model = projectUiItemDetails(profile, content, *profileDetailsAsset_, uiTextRenderer_.language());
    if (!model) {
        profileDetailsAsset_.reset();
        deviceBatteryDrag_.reset();
        itemDetailsInteraction_ = {};
        return;
    }
    const auto &asset = *profile.assets.find(*profileDetailsAsset_);
    const auto &definition = content.item(asset.definitionId);
    if (model->kind == UiItemDetailsKind::Melee) { renderProfileMeleeDetails(asset, definition); return; }
    if (model->kind == UiItemDetailsKind::Decoy || model->kind == UiItemDetailsKind::Grenade ||
        model->kind == UiItemDetailsKind::Illumination || model->kind == UiItemDetailsKind::Smoke ||
        model->kind == UiItemDetailsKind::FireZone || model->kind == UiItemDetailsKind::Alarm) {
        renderProfileDecoyDetails(asset, definition); return;
    }
    const auto choose = [&](const char *zh, const char *en) { return uiTextRenderer_.language() == UiLanguage::SimplifiedChinese ? zh : en; };
    const bool inRaid = gameSession_.alphaRaidActive();
    const bool helmet = model->kind == UiItemDetailsKind::Helmet;
    const bool weapon = model->kind == UiItemDetailsKind::Weapon;
    const bool freightKey = model->kind == UiItemDetailsKind::FreightKey;
    const auto device = detailDevice(gameSession_, profile, content, asset, inRaid);
    const bool canFit = helmet && gameFlow_.state() == GameFlowState::Base &&
        gameFlow_.baseWorld().canAccessStash();
    const auto fitting = canFit
        ? detailHelmetFitting(profile, content, asset, device.device) : std::nullopt;
    const bool carriedOnly = carriedGearOnly(&gameFlow_.baseWorld(), inRaid);
    const bool accessible = carriedOnly ? assetIsCarried(profile, asset.instanceId)
                                   : assetIsBaseAccessible(profile, asset.instanceId);
    const bool hasBatteryTray = weapon || (device.device && accessible);
    const auto batteries = hasBatteryTray ? detailBatteries(profile, carriedOnly) : std::vector<AssetInstanceId>{};
    if (deviceBatteryPage_ * kUiDetailsBatteryPageSize >= batteries.size()) deviceBatteryPage_ = 0;
    if (itemDetailsInteraction_.synchronize({asset.instanceId, device.device, profile.revision,
        deviceBatteryPage_, uiTextRenderer_.language(), carriedOnly,
        fitting ? std::optional{fitting->deviceAssetId} : std::nullopt})) deviceBatteryDrag_.reset();
    uiFinalPanel(renderer_, uiItemDetailsPanel());
    uiFinalTextAt(renderer_, uiTextRenderer_, 70, 96, model->title, 600, 22);
    renderFoundationButton(21000, uiItemDetailsBack(), "BACK TO INVENTORY", true, false, false, {}, 14);
    uiFinalTextAt(renderer_, uiTextRenderer_, 70, 148, model->name, 530, 20);
    uiFinalPanel(renderer_, {70, 184, 540, 140});
    renderBaseSupplyImage(model->definitionId, uiItemDetailsImage(model->kind));
    for (std::size_t i = 0; i < model->metrics.size(); ++i) {
        const auto r = uiItemDetailsMetric(model->kind, i);
        uiFinalText(renderer_, uiTextRenderer_, {r.x, r.y, r.w, 20}, model->metrics[i].label, 12, 1, {157, 181, 174, 255});
        uiFinalText(renderer_, uiTextRenderer_, {r.x, r.y + 21, r.w, 29}, model->metrics[i].value, 20);
    }
    uiFinalTextAt(renderer_, uiTextRenderer_, 70, 452, model->status, 530, 12, 1, {157, 181, 174, 255});
    if (weapon) {
        uiFinalTextAt(renderer_, uiTextRenderer_, 640, 148, "INSTALLED COMPONENTS", 548, 16);
        uiFinalPanel(renderer_, {630, 184, 570, 140});
        if (model->components.empty()) uiFinalTextAt(renderer_, uiTextRenderer_, 648, 198, "DEFAULT CONFIGURATION", 530, 14);
        const float componentStride = model->components.size() > 4 ? 21.0F : 30.0F;
        for (std::size_t i = 0; i < model->components.size(); ++i)
            uiFinalTextAt(renderer_, uiTextRenderer_, 648, 193 + static_cast<float>(i) * componentStride, model->components[i], 530, 14);
    } else if (freightKey) {
        uiFinalTextAt(renderer_, uiTextRenderer_, 640, 148, "UNLOCK LOCATION", 548, 16);
        uiFinalPanel(renderer_, {630, 184, 570, 140});
        for (std::size_t i = 0; i < model->notes.size(); ++i)
            uiFinalTextAt(renderer_, uiTextRenderer_, 648, 198 + static_cast<float>(i) * 32,
                          model->notes[i], 530, i == 0 ? 16 : 14);
    } else {
        uiFinalTextAt(renderer_, uiTextRenderer_, 640, 148, "NIGHT VISION MOUNT", 548, 16);
        uiFinalPanel(renderer_, {630, 184, 570, 140});
        if (helmet) {
            const auto *installed = profile.assets.find(device.device);
            const auto *candidate = fitting ? profile.assets.find(fitting->deviceAssetId) : nullptr;
            uiFinalTextAt(renderer_, uiTextRenderer_, 648, 198,
                installed ? content.item(installed->definitionId).displayName : "NO NIGHT VISION INSTALLED", 530, 16);
            if (!installed) uiFinalTextAt(renderer_, uiTextRenderer_, 648, 230,
                candidate ? content.item(candidate->definitionId).displayName :
                    canFit ? "NO ACCESSIBLE NIGHT VISION" : "HELMET FITTING NEEDS BASE STORAGE", 530, 14);
            renderFoundationButton(21004, uiItemDetailsHelmetDeviceButton(),
                installed ? "REMOVE NIGHT VISION" : "INSTALL NIGHT VISION",
                fitting.has_value(), false, false, {}, 14);
        } else {
            uiFinalTextAt(renderer_, uiTextRenderer_, 648, 198, "FITS BASIC HELMET", 530, 16);
            uiFinalTextAt(renderer_, uiTextRenderer_, 648, 230, "FIT AT BASE VIA HELMET DETAILS", 530, 14);
        }
    }
    if (!hasBatteryTray) {
        renderUiItemDetailsFeedback(renderer_, uiTextRenderer_, itemDetailsInteraction_, model->kind, uiMessage_);
        return;
    }
    uiFinalTextAt(renderer_, uiTextRenderer_, 640, 340, weapon ? "WEAPON LIGHT" : "NIGHT VISION", 420, 16);
    uiFinalTextAt(renderer_, uiTextRenderer_, 640, 373, device.state, 432, 14);
    uiFinalTextAt(renderer_, uiTextRenderer_, 640, 398,
        fmt::format("{} {}%", choose("电量", "Charge"), device.capacity ? static_cast<std::uint64_t>(device.remaining) * 100 / device.capacity : 0), 432, 12);
    renderFoundationButton(21001, uiItemDetailsRemoveBattery(), "REMOVE BATTERY", device.device && device.battery, false, false, {}, 12);
    uiFinalPanel(renderer_, uiItemDetailsBatterySlot(), device.device && !device.battery);
    if (device.battery) {
        const auto *battery = profile.assets.find(device.battery);
        if (battery) renderBaseSupplyImage(battery->definitionId, {1105, 357, 66, 38});
    }
    uiFinalText(renderer_, uiTextRenderer_, {1096, 397, 84, 24}, choose("电池槽", "SLOT"), 12);
    uiFinalTextAt(renderer_, uiTextRenderer_, 640, 458,
        device.device ? choose("将下方一节电池拖入电池槽", "Drag one battery into the slot") : "NO WEAPON LIGHT INSTALLED", 548, 12);
    for (std::size_t slot = 0; slot < kUiDetailsBatteryPageSize; ++slot) {
        const auto index = deviceBatteryPage_ * kUiDetailsBatteryPageSize + slot;
        const auto bounds = uiItemDetailsBattery(slot);
        uiFinalPanel(renderer_, bounds);
        if (index >= batteries.size()) continue;
        const auto &battery = *profile.assets.find(batteries[index]);
        const auto &batteryDefinition = content.item(battery.definitionId);
        renderBaseSupplyImage(battery.definitionId, {bounds.x + 7, bounds.y + 5, 38, 33});
        uiFinalText(renderer_, uiTextRenderer_, {bounds.x + 48, bounds.y + 8, 50, 23}, fmt::format("×{}", battery.quantity), 12);
        const auto percent = batteryDefinition.maximumCharges ? static_cast<std::uint64_t>(battery.remainingCharges) * 100 / batteryDefinition.maximumCharges : 0;
        uiFinalText(renderer_, uiTextRenderer_, {bounds.x + 7, bounds.y + 40, 90, 24}, fmt::format("{}%", percent), 14);
    }
    uiFinalTextAt(renderer_, uiTextRenderer_, 70, 570,
        batteries.empty() ? choose("没有可用电池", "No accessible batteries") : choose("换电后旧电池按原规则放回；取消拖放不消耗", "Old cells return through the existing rules; cancelling consumes nothing"), 1120, 12);
    renderFoundationButton(21002, uiItemDetailsPrevious(), choose("上一页", "PREV"), deviceBatteryPage_ > 0, false, false, {}, 12);
    renderFoundationButton(21003, uiItemDetailsNext(), choose("下一页", "NEXT"), (deviceBatteryPage_ + 1) * kUiDetailsBatteryPageSize < batteries.size(), false, false, {}, 12);
    uiFinalTextAt(renderer_, uiTextRenderer_, 330, 608,
        fmt::format("{} / {}", deviceBatteryPage_ + 1, std::max<std::size_t>(1, (batteries.size() + kUiDetailsBatteryPageSize - 1) / kUiDetailsBatteryPageSize)), 300, 14);
    renderUiItemDetailsFeedback(renderer_, uiTextRenderer_, itemDetailsInteraction_, model->kind, uiMessage_,
        projectUiAmmoInspectionLines(profile, content, asset, uiTextRenderer_.language()));
    if (deviceBatteryDrag_) {
        const SDL_FRect ghost{deviceBatteryDragPosition_.x - 16, deviceBatteryDragPosition_.y - 12, 32, 24};
        SDL_SetRenderDrawColor(renderer_, 113, 191, 179, 210);
        SDL_RenderFillRect(renderer_, &ghost);
    }
}
