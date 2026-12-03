#include "ui_item_details_presentation.h"

#include "weapon_component_domain.h"
#include "ui_text_renderer.h"

#include <algorithm>
#include <fmt/format.h>

namespace {
std::string label(UiLanguage language, const char *chinese, const char *english) {
    return language == UiLanguage::SimplifiedChinese ? chinese : english;
}
} // namespace

bool supportsUiNightVisionMount(const ContentRegistry &content, const ItemDefinition &definition)
{
    if (definition.equipmentSlot != EquipmentSlotKind::Helmet) return false;
    const auto &definitions = content.items();
    return std::any_of(definitions.begin(), definitions.end(), [&](const ItemDefinition &device) {
        return device.nightVision && device.nightVision->helmetDefinitionId == definition.definitionId;
    });
}

std::optional<UiItemDetailsProjection> projectUiItemDetails(
    const ProfileState &profile, const ContentRegistry &content,
    AssetInstanceId id, UiLanguage language) {
    const auto *asset = profile.assets.find(id);
    if (!asset) return std::nullopt;
    const auto &definition = content.item(asset->definitionId);
    const bool helmet = supportsUiNightVisionMount(content, definition);
    const bool freightKey = definition.definitionId == kFreightCrateKeyId;
    if (!definition.weaponUse && !definition.meleeUse && !definition.noiseDecoyUse &&
        !definition.grenadeUse && !definition.thrownIlluminationUse && !definition.smokeUse && !definition.fireZoneUse &&
        !definition.alarmUse && !definition.nightVision && !helmet && !freightKey)
        return std::nullopt;
    UiItemDetailsProjection result;
    result.instanceId = id;
    result.definitionId = definition.definitionId;
    result.name = localizeUiText(language, definition.displayName);
    const auto metric = [&](const char *zh, const char *en, std::string value) {
        result.metrics.push_back({label(language, zh, en), std::move(value)});
    };
    if (definition.meleeUse) {
        const auto &use = *definition.meleeUse;
        result.kind = UiItemDetailsKind::Melee;
        result.title = label(language, "近战详情", "MELEE DETAILS");
        metric("耐久", "Durability", fmt::format("{:.1f} / {:.1f}", asset->currentDurability / 100.0F, asset->currentMaximumDurability / 100.0F));
        metric("快击伤害", "Quick damage", fmt::format("{}", use.damage));
        metric("距离 / 角度", "Reach / arc", fmt::format("{:.0f} / {:.0f}°", use.range, use.angleDegrees));
        metric("快击收招", "Quick recovery", fmt::format("{:.2f} s", use.recoverySeconds));
        metric("重量", "Weight", fmt::format("{} g", definition.unitWeightGrams));
        metric("尺寸", "Size", fmt::format("{} × {}", definition.inventoryWidthCells, definition.inventoryHeightCells));
        result.warning = asset->currentDurability == 0;
        result.status = label(language, result.warning ? "刀具已损坏 · 回基地维护" : "可用于贴身自卫", result.warning ? "Broken · service at base" : "Ready for close self-defense");
        result.notes = {
            label(language, "装备后点按 V 快击。按住 Alt + V 重击，蓄力时松开即可取消。", "Tap V for a quick strike. Hold Alt + V for a heavy strike. Release during windup to cancel."),
            label(language, "单次命中一个目标；墙体阻挡，护甲减伤。", "One target per swing; walls block and armor reduces damage."),
            label(language, "命中才磨损；局内不能维护，不造成连续硬直。", "Wear on contact only; no raid repairs or stun lock.")};
    } else if (definition.alarmUse) {
        result.kind = UiItemDetailsKind::Alarm;
        result.title = localizeUiText(language, "ALARM DETAILS");
        metric("数量", "Quantity", fmt::format("{}",asset->quantity));
        metric("单件重量", "Unit weight", fmt::format("{} g",definition.unitWeightGrams));
        metric("布设距离", "Placement range", fmt::format("{:.0f}",definition.alarmUse->maximumRange));
        metric("警戒半径", "Detection radius", fmt::format("{:.0f}",definition.alarmUse->triggerRadius));
        result.status = label(language, "普通出击 · 敌人接近时提醒一次", "Ordinary raids · alerts once when a hostile approaches");
        result.notes = {
            label(language, "放入胸挂，按住 4 选择，松开后左键布设在近处。",
                "Carry in the rig. Hold 4 to select, release and click nearby to place."),
            label(language, "最多同时布设两台，仅提示触发。",
                "Up to two can be armed. A trigger gives a brief alert.")};
    } else if (definition.fireZoneUse) {
        const auto &use = *definition.fireZoneUse;
        result.kind = UiItemDetailsKind::FireZone;
        result.title = localizeUiText(language, "FIRE BOTTLE DETAILS");
        metric("数量", "Quantity", fmt::format("{}", asset->quantity));
        metric("投掷距离", "Throw range", fmt::format("{:.0f}", use.maximumRange));
        metric("火区半径", "Fire radius", fmt::format("{:.0f}", use.radius));
        metric("持续时间", "Duration", fmt::format("{:.0f} s", use.durationSeconds));
        result.status = label(language, "普通出击 · 火区会伤及自己", "Ordinary raids · the fire can hurt you");
        result.notes = {
            label(language, "放入胸挂，按住 4 选择，松开后左键投出。",
                "Carry in the rig. Hold 4 to select, release and click to throw."),
            label(language, "离开火区即可避开之后的伤害；实体墙能挡住火势。",
                "Leave the zone to avoid further damage. Solid walls block the fire.")};
    } else if (definition.smokeUse) {
        const auto &use = *definition.smokeUse;
        result.kind = UiItemDetailsKind::Smoke;
        result.title = localizeUiText(language, "SMOKE DETAILS");
        metric("数量", "Quantity", fmt::format("{}", asset->quantity));
        metric("投掷距离", "Throw range", fmt::format("{:.0f}", use.maximumRange));
        metric("烟幕半径", "Smoke radius", fmt::format("{:.0f}", use.radius));
        metric("持续时间", "Duration", fmt::format("{:.0f} s", use.durationSeconds));
        result.status = label(language, "普通出击 · 烟幕后仍可能中弹", "Ordinary raids · bullets can pass through smoke");
        result.notes = {
            label(language, "放入胸挂，按住 4 选择，松开后左键投出。",
                "Carry in the rig. Hold 4 to select, release and click to throw."),
            label(language, "烟幕遮住双方视线，贴身仍可发现目标。",
                "Smoke screens both sides. Targets remain visible at contact distance.")};
    } else if (definition.thrownIlluminationUse) {
        const auto &use = *definition.thrownIlluminationUse;
        result.kind = UiItemDetailsKind::Illumination;
        result.title = localizeUiText(language, "ILLUMINATION DETAILS");
        metric("数量", "Quantity", fmt::format("{}", asset->quantity));
        metric("单件重量", "Unit weight", fmt::format("{} g", definition.unitWeightGrams));
        metric("投掷距离", "Throw range", fmt::format("{:.0f}", use.maximumRange));
        metric("照明半径", "Light radius", fmt::format("{:.0f}", use.radius));
        metric("持续时间", "Duration", fmt::format("{:.0f} s", use.durationSeconds));
        result.status = label(language, "合法落地后开始照明", "Lights after a valid landing");
        result.notes = {
            label(language, "放入胸挂，按住 4 选择，松开后左键投出。",
                "Carry in the rig. Hold 4 to select, release and click to throw."),
            label(language, "每次一枚。视线和光照都须通畅。",
                "One active flare. Both the player and light need line of sight.")};
    } else if (definition.grenadeUse) {
        const auto &use = *definition.grenadeUse;
        result.kind = UiItemDetailsKind::Grenade;
        result.title = label(language, "手雷详情", "GRENADE DETAILS");
        metric("数量", "Quantity", fmt::format("{}", asset->quantity));
        metric("单件重量", "Unit weight", fmt::format("{} g", definition.unitWeightGrams));
        metric("投掷距离", "Throw range", fmt::format("{:.0f}", use.range));
        metric("飞行 / 落地引信", "Flight / ground fuse", fmt::format("{:.1f} / {:.1f} s", use.flightSeconds, use.fuseSeconds));
        metric("核心 / 边缘伤害", "Core / edge damage", fmt::format("{} / {}", use.coreDamage, use.edgeDamage));
        metric("伤害半径", "Damage radius", fmt::format("{:.0f}", use.radius));
        result.warning = true;
        result.status = label(language, "普通对局使用 · 爆炸可能伤及自己", "Regular raids · the explosion can hurt you");
        result.notes = {
            label(language, "放入胸挂；按住4选择，松开瞄准，左键投掷。", "Carry in the rig; hold 4, release to aim, click to throw."),
            label(language, "右键或Esc取消；成功投掷才消耗一枚。", "Right-click or Esc cancels; only a successful throw consumes one."),
            language == UiLanguage::SimplifiedChinese ?
                fmt::format("穿甲{} / 甲伤{}；爆伤可自伤，墙体阻挡。", use.penetration, use.armorDamage) :
                fmt::format("Penetration {} / armor damage {}; walls block blast damage, including self-damage.", use.penetration, use.armorDamage),
            label(language, "未爆前不能进出建筑或开始撤离。", "Doors and new extraction progress are blocked until it explodes.")};
    } else if (definition.noiseDecoyUse) {
        const auto &use = *definition.noiseDecoyUse;
        result.kind = UiItemDetailsKind::Decoy;
        result.title = label(language, "诱饵详情", "DECOY DETAILS");
        metric("数量", "Quantity", fmt::format("{}", asset->quantity));
        metric("单件重量", "Unit weight", fmt::format("{} g", definition.unitWeightGrams));
        metric("投掷距离", "Throw range", fmt::format("{:.0f}", use.range));
        metric("声音范围", "Sound radius", fmt::format("{:.0f}", use.radius));
        metric("持续", "Duration", fmt::format("{:.1f} s", use.durationSeconds));
        metric("尺寸", "Size", fmt::format("{} × {}", definition.inventoryWidthCells, definition.inventoryHeightCells));
        result.status = label(language, "普通出击使用 · 确认投掷后消耗", "Regular raids · consumed on a successful throw");
        result.notes = {
            label(language, "放入胸挂；按住 4 选择，松开后瞄准，左键投掷。", "Carry in the rig; hold 4 to select, release to aim, click to throw."),
            label(language, "右键或 Esc 取消；声音不穿墙、不跨空间。", "Right-click or Esc cancels; sound stays in the current space and does not cross walls."),
            label(language, "吸引未发现你的普通感染者；不会解除追击。", "Attracts unaware common infected; does not end an active pursuit."),
            label(language, "不造成伤害，不提供照明；使用不消耗电池。", "No damage or illumination; using a decoy consumes no battery.")};
    } else if (helmet || definition.nightVision || freightKey) {
        result.kind = freightKey ? UiItemDetailsKind::FreightKey
            : helmet ? UiItemDetailsKind::Helmet : UiItemDetailsKind::NightVision;
        result.title = localizeUiText(language, freightKey ? "FREIGHT CRATE KEY DETAILS"
            : helmet ? "HELMET DETAILS" : "NIGHT VISION DETAILS");
        if (helmet)
            metric("耐久", "Durability", fmt::format("{} / {}",
                asset->currentDurability, asset->currentMaximumDurability));
        metric("重量", "Weight", fmt::format("{} g", definition.unitWeightGrams));
        metric("尺寸", "Size", fmt::format("{} × {}", definition.inventoryWidthCells, definition.inventoryHeightCells));
        if (freightKey)
            result.notes = {
                localizeUiText(language, "FRONTIER EXCHANGE | FREIGHT SERVICE BAY"),
                localizeUiText(language, "CARRY THE KEY AND HOLD F AT THE SEALED CRATE")};
    } else {
        const auto use = effectiveWeaponUse(profile, content, id);
        result.title = label(language, "枪械详情", "WEAPON DETAILS");
        metric("后坐控制", "Recoil control", fmt::format("{}", use.recoilControl));
        metric("稳定", "Stability", fmt::format("{}", use.stability));
        metric("操控", "Handling", fmt::format("{}", use.handlingSpeed));
        metric("人机工效", "Ergonomics", fmt::format("{}", use.ergonomics));
        metric("精度", "Accuracy", fmt::format("{}", use.accuracy));
        metric("有效距离", "Effective range", fmt::format("{:.0f}", use.effectiveRange));
        for (const auto &[partId, part] : profile.assets.records()) {
            const auto *location = std::get_if<InstalledWeaponComponentLocation>(&part.location);
            if (location && location->weaponAssetId == id)
                result.components.push_back(localizeUiText(language, content.item(part.definitionId).displayName));
        }
        result.status = label(language, "属性包含当前已装部件", "Values include installed components");
    }
    return result;
}

SDL_FRect uiItemDetailsPanel() noexcept { return {40, 48, 1200, 656}; }
SDL_FRect uiItemDetailsBack() noexcept { return {860, 92, 340, 32}; }
SDL_FRect uiItemDetailsImage(UiItemDetailsKind kind) noexcept {
    if (kind == UiItemDetailsKind::Decoy || kind == UiItemDetailsKind::Grenade ||
        kind == UiItemDetailsKind::Illumination || kind == UiItemDetailsKind::Smoke ||
        kind == UiItemDetailsKind::FireZone || kind == UiItemDetailsKind::Alarm) return {80, 190, 490, 102};
    return kind == UiItemDetailsKind::Melee
        ? SDL_FRect{80, 190, 490, 246}
        : SDL_FRect{80, 190, 490, 124};
}
SDL_FRect uiItemDetailsMetric(UiItemDetailsKind kind, std::size_t index) noexcept {
    if (kind == UiItemDetailsKind::Weapon || kind == UiItemDetailsKind::Helmet ||
        kind == UiItemDetailsKind::NightVision || kind == UiItemDetailsKind::FreightKey)
        return {70.0F + static_cast<float>(index % 3) * 180.0F,
                334.0F + static_cast<float>(index / 3) * 58.0F, 166, 48};
    return {640.0F + static_cast<float>(index % 2) * 282.0F,
            190.0F + static_cast<float>(index / 2) * 82.0F, 266, 68};
}
SDL_FRect uiItemDetailsBattery(std::size_t index) noexcept {
    return {70 + 110.0F * static_cast<float>(index), 490, 104, 70};
}
SDL_FRect uiItemDetailsBatterySlot() noexcept { return {1090, 350, 96, 76}; }
SDL_FRect uiItemDetailsRemoveBattery() noexcept { return {640, 420, 150, 30}; }
SDL_FRect uiItemDetailsHelmetDeviceButton() noexcept { return {648, 270, 184, 32}; }
SDL_FRect uiItemDetailsPrevious() noexcept { return {70, 602, 100, 32}; }
SDL_FRect uiItemDetailsNext() noexcept { return {190, 602, 100, 32}; }
SDL_FRect uiItemDetailsFeedback(UiItemDetailsKind kind) noexcept {
    if (kind == UiItemDetailsKind::Weapon || kind == UiItemDetailsKind::Helmet ||
        kind == UiItemDetailsKind::NightVision || kind == UiItemDetailsKind::FreightKey)
        return {70, 644, 1120, 52};
    if (kind == UiItemDetailsKind::Melee) return {70, 654, 1120, 42};
    return {70, 662, 1120, 34};
}

UiItemDetailsControls classicItemDetailsControls() noexcept {
    return {uiItemDetailsBack(), uiItemDetailsPrevious(), uiItemDetailsNext(), uiItemDetailsRemoveBattery(),
            uiItemDetailsBatterySlot(), uiItemDetailsBattery(0), uiItemDetailsBattery(1).x - uiItemDetailsBattery(0).x};
}

std::optional<UiItemDetailsControl> hitUiItemDetailsControl(
    Vec2 point, bool hasBatteryTray, std::size_t page, std::size_t batteries,
    bool canRemove, bool canChangeHelmetDevice, const UiItemDetailsControls &controls) noexcept {
    if (uiContains(controls.back, point)) return UiItemDetailsControl::Back;
    if (canChangeHelmetDevice && uiContains(uiItemDetailsHelmetDeviceButton(), point))
        return UiItemDetailsControl::ChangeHelmetDevice;
    if (!hasBatteryTray) return std::nullopt;
    if (page && uiContains(controls.previous, point)) return UiItemDetailsControl::Previous;
    if ((page + 1) * kUiDetailsBatteryPageSize < batteries && uiContains(controls.next, point)) return UiItemDetailsControl::Next;
    if (canRemove && uiContains(controls.remove, point)) return UiItemDetailsControl::RemoveBattery;
    return std::nullopt;
}

bool UiItemDetailsInteraction::synchronize(const UiItemDetailsIdentity &current) noexcept {
    if (identity == current) return false;
    if (!identity || identity->item != current.item) {
        diagramOpenedAt.reset();
        expandedDevice = 0;
    }
    pressedDevice = 0;
    identity = current;
    pressed.reset();
    held = false;
    return true;
}
bool UiItemDetailsInteraction::down(std::optional<UiItemDetailsControl> control) noexcept {
    if (held) return false;
    held = true;
    pressed = control;
    return true;
}
void UiItemDetailsInteraction::move(std::optional<UiItemDetailsControl> control) noexcept {
    if (pressed != control) pressed.reset();
}
std::optional<UiItemDetailsControl> UiItemDetailsInteraction::up(
    std::optional<UiItemDetailsControl> control) noexcept {
    const auto result = held && pressed == control ? pressed : std::nullopt;
    held = false;
    pressed.reset();
    return result;
}

void renderUiItemDetailsFeedback(SDL_Renderer *renderer, UiTextRenderer &text,
    UiItemDetailsInteraction &state, UiItemDetailsKind kind, std::string_view message,
    const std::vector<std::string> &detailLines, std::optional<SDL_FRect> area) {
    const auto localized = localizeUiText(text.language(), message);
    auto key = localized;
    for (const auto &line : detailLines) {
        key += '\n';
        key += line;
    }
    if (state.feedbackKey != key) {
        state.feedbackKey = std::move(key);
        state.feedbackScroll = 0;
    }
    const auto bounds = area.value_or(uiItemDetailsFeedback(kind));
    const auto visible = std::max(1, static_cast<int>(bounds.h / 17));
    const auto wrap = [&](std::string_view line) {
        return wrapUiText(line, bounds.w - 116, 0,
            [&](std::string_view part) { return text.measure(part, 12); });
    };
    auto lines = wrap(localized);
    const auto messageLineCount = lines.size();
    // Keep the existing feedback scroll dedicated to a full notice.
    if (messageLineCount < static_cast<std::size_t>(visible))
        for (const auto &detail : detailLines) {
            auto wrapped = wrap(detail);
            for (auto &line : wrapped) lines.push_back(std::move(line));
        }
    state.feedbackMaximum = std::max(0, static_cast<int>(lines.size()) - visible);
    state.feedbackScroll = std::clamp(state.feedbackScroll, 0, state.feedbackMaximum);
    for (int row = 0; row < visible && state.feedbackScroll + row < static_cast<int>(lines.size()); ++row) {
        const auto index = static_cast<std::size_t>(state.feedbackScroll + row);
        const SDL_Color color = index < messageLineCount ? SDL_Color{238, 205, 144, 255} : SDL_Color{200, 211, 220, 255};
        uiFinalText(renderer, text, {bounds.x, bounds.y + row * 17.0F, bounds.w - 116, 18},
            lines[index].text, 12, 1, color);
    }
    if (state.feedbackMaximum)
        uiFinalText(renderer, text, {bounds.x + bounds.w - 108, bounds.y, 108, bounds.h},
            label(text.language(), "滚轮查看", "Scroll to read"), 12, 2, {157, 181, 174, 255});
}
