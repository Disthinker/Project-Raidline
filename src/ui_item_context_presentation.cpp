#include "ui_item_context_presentation.h"
#include "home_town_progress.h"
#include "ui_item_details_presentation.h"
#include "medical_domain.h"
#include "weapon_ammo_domain.h"
#include "ui_raid_hud_presentation.h"

#include <algorithm>
#include <cmath>
#include <fmt/format.h>
#include <iterator>

std::string compactUiItemName(const ItemDefinition &d,UiLanguage language) {
    struct Name {std::string_view id,en,zh;};
    static constexpr Name names[]{
        {"item.protective_gear.helmet_basic","Helmet","头盔"},
        {"item.protective_gear.body_armor_basic","Armor","护甲"},
        {"item.maintenance.weapon_kit_basic","Gun kit","枪械工具"},
        {"item.maintenance.armor_kit_basic","Armor kit","防具工具"},
        {"item.container.backpack_small","Pack","背包"},
        {"item.container.backpack_field","Field pack","野战背包"},
        {"item.container.backpack_expedition","Exp. pack","远征背包"},
        {"item.weapon.pistol_basic","Pistol","手枪"},
        {"item.weapon.rifle_basic","Rifle","步枪"},
        {"item.weapon.carbine_5_45_compact","5.45 Carbine","5.45卡宾"},
        {"item.weapon.rifle_5_45_service","5.45 Rifle","5.45步枪"},
        {"item.weapon.dmr_7_62x51_service","7.62 DMR","7.62精确"},
        {"item.weapon.lmg_7_62x51_service","7.62 LMG","7.62机枪"},
        {"item.weapon.utility_knife","Knife","匕首"},
        {"item.ammunition.9mm_basic","9mm S","9mm标"},
        {"item.ammunition.9mm_enhanced","9mm E","9mm强"},
        {"item.ammunition.5_45x39_standard","5.45 S","5.45标"},
        {"item.ammunition.5_45x39_enhanced","5.45 E","5.45强"},
        {"item.ammunition.5_45x39_expanding","5.45 HP","5.45扩"},
        {"item.ammunition.7_62x51_standard","7.62 S","7.62标"},
        {"item.ammunition.7_62x51_enhanced","7.62 E","7.62强"},
        {"item.medical.medkit_alpha","Medkit","医疗包"},
        {"item.medical.bandage_basic","Bandage","绷带"},
        {"item.medical.tourniquet_basic","Tourniquet","止血带"},
        {"item.medical.painkiller_basic","Painkiller","止痛药"},
        {"item.throwable.noise_decoy","Decoy","诱饵"},
        {"item.throwable.frag_grenade_basic","Frag","破片"},
        {"item.throwable.field_flare","Flare","照明弹"},
        {"item.component.suppressor_5_45","Suppressor","消音器"},
        {"item.loot.freight_crate_key","Key","货箱钥匙"},
        {"item.intelligence.hospital_floorplan","Floor Plan","医院图纸"},
        {"item.container.chest_rig_small","Light rig","小胸挂"},
        {"item.container.chest_rig_patrol","Patrol rig","巡逻胸挂"},
        {"item.container.chest_rig_assault","Assault rig","突击胸挂"}
    };
    for(const auto &name:names)if(d.definitionId.value()==name.id)
        return std::string{language==UiLanguage::SimplifiedChinese?name.zh:name.en};
    return localizeUiText(language,d.displayName);
}

std::vector<std::string> projectUiAmmoInspectionLines(
    const ProfileState &profile, const ContentRegistry &content, const AssetRecord &asset,
    UiLanguage language) {
    const auto &definition = content.item(asset.definitionId);
    const bool chinese = language == UiLanguage::SimplifiedChinese;
    std::vector<std::string> lines;
    const AssetRecord *magazine = nullptr;
    if (definition.weaponUse &&
        (definition.weaponUse->fixedCapacity ||
         content.ammunitionFitsWeapon(kExpanding545AmmunitionId, definition.definitionId))) {
        const auto chamber = asset.chamberedRound
            ? localizeUiText(language, content.item(asset.chamberedRound->definitionId).displayName)
            : std::string{chinese ? "空" : "Empty"};
        lines.push_back(fmt::format("{} {}", chinese ? "枪膛" : "Chamber", chamber));
        if (definition.weaponUse->fixedCapacity)
            magazine = &asset;
        else if (const auto id = installedMagazine(profile, asset.instanceId))
            magazine = profile.assets.find(*id);
    } else if (definition.magazineUse &&
               content.ammunitionFitsMagazine(kExpanding545AmmunitionId, definition.definitionId)) {
        magazine = &asset;
    }
    if (!magazine) return lines;

    std::string feed = chinese ? "供弹顺序" : "Feed order";
    const auto &rounds = magazine->magazineRounds;
    if (rounds.empty()) feed += chinese ? " 空" : " Empty";
    // The ammo domain feeds from the front. Count adjacent rounds only.
    for (auto first = rounds.begin(); first != rounds.end();) {
        const auto end = std::find_if(std::next(first), rounds.end(), [&](const auto &round) {
            return round.definitionId != first->definitionId;
        });
        feed += fmt::format("{}{} ×{}", first == rounds.begin() ? " " : " → ",
            compactUiItemName(content.item(first->definitionId), language), std::distance(first, end));
        first = end;
    }
    lines.push_back(std::move(feed));
    return lines;
}

const char *uiWeaponOpticBehaviorText(WeaponOpticMode mode) noexcept {
    switch (mode) {
    case WeaponOpticMode::Low: return "WIDE VIEW | TIGHT SPREAD | WEAK TRACERS";
    case WeaponOpticMode::High: return "LONG-RANGE LENS | TIGHT SPREAD | NO TRACERS";
    default: return "MECHANICAL SIGHTS";
    }
}

std::vector<UiItemActionEntry> projectUiItemActions(
    const ProfileState &profile, const ContentRegistry &content,
    AssetInstanceId id, bool inRaid, MedicalAccess medicalAccess) {
    const auto *asset = profile.assets.find(id);
    if (!asset) return {};
    const auto &definition = content.item(asset->definitionId);
    std::vector<UiItemActionEntry> result;
    if (definition.weaponUse)
        result = {{UiItemAction::WeaponDetails, "WEAPON DETAILS"},
                  {UiItemAction::ModifyWeapon, "MODIFY WEAPON"}};
    if(definition.weaponUse && definition.weaponUse->supportedFireModes.size()>1) {
        if(const auto mode=queryWeaponFireMode(profile,content,id)) {
            const auto &modes=definition.weaponUse->supportedFireModes;
            const auto at=std::find(modes.begin(),modes.end(),*mode);
            const auto next=at==modes.end() || std::next(at)==modes.end()?modes.front():*std::next(at);
            if(queryWeaponAmmo(profile,content,SetWeaponFireModeCommand{id,next}).canCommit)
                result.push_back({UiItemAction::CycleFireMode,fmt::format("FIRE MODE {} -> {}",
                    uiWeaponFireModeName(*mode,UiLanguage::English),uiWeaponFireModeName(next,UiLanguage::English))});
        }
    }
    if (definition.meleeUse)
        result = {{UiItemAction::MeleeDetails, "MELEE DETAILS"}};
    if (definition.noiseDecoyUse)
        result = {{UiItemAction::DecoyDetails, "DECOY DETAILS"}};
    if (definition.grenadeUse)
        result = {{UiItemAction::DecoyDetails, "GRENADE DETAILS"}};
    if (definition.thrownIlluminationUse)
        result = {{UiItemAction::DecoyDetails, "ILLUMINATION DETAILS"}};
    if (definition.smokeUse)
        result = {{UiItemAction::DecoyDetails, "SMOKE DETAILS"}};
    if (definition.fireZoneUse)
        result = {{UiItemAction::DecoyDetails, "FIRE BOTTLE DETAILS"}};
    if (definition.alarmUse)
        result = {{UiItemAction::DecoyDetails, "ALARM DETAILS"}};
    if (definition.nightVision)
        result = {{UiItemAction::NightVisionDetails, "NIGHT VISION DETAILS"}};
    else if (supportsUiNightVisionMount(content, definition))
        result = {{UiItemAction::HelmetDetails, "HELMET DETAILS"}};
    else if (definition.definitionId == kFreightCrateKeyId)
        result = {{UiItemAction::FreightKeyDetails, "FREIGHT CRATE KEY DETAILS"}};
    if (!inRaid && townProvisionAvailable(profile,id))
        result.push_back({UiItemAction::ConsumeProvision,
            townProvisionIsDrink(asset->definitionId.value()) ? "饮用" : "食用"});
    if (inRaid && profile.pendingRaid && profile.pendingRaid->backpackRecoveryEnabled &&
        equippedAsset(profile, EquipmentSlotKind::Backpack) == id)
        result.push_back({UiItemAction::DropBackpack, "DROP BACKPACK"});
    if (const auto action = queryProfileContextAction(profile, content, id, inRaid)) {
        switch (*action) {
        case ProfileContextActionKind::UnloadMagazine:
            result.push_back({UiItemAction::UnloadMagazine,
                inRaid ? (definition.weaponUse ? "UNLOAD FIXED FEED (3 SEC)" : "UNLOAD MAGAZINE (3 SEC)")
                       : "UNLOAD ALL TO STASH"});
            break;
        case ProfileContextActionKind::ChamberWeapon:
            result.push_back({UiItemAction::ChamberRound, "CHAMBER ROUND"});
            break;
        case ProfileContextActionKind::UseMedkit: {
            const auto plan = queryMedicalUse(profile, content, id,
                inRaid ? MedicalAccess::CarriedOnly : medicalAccess);
            if (!plan.canCommit) break;
            const char *label = "USE MEDKIT";
            switch (plan.effect) {
            case MedicalUseEffect::RestoreHealth:
                label = inRaid ? "USE MEDKIT (5 SEC)" : "USE MEDKIT"; break;
            case MedicalUseEffect::StopLightBleeding:
                label = inRaid ? "APPLY BANDAGE (2 SEC)" : "APPLY BANDAGE"; break;
            case MedicalUseEffect::StopAnyBleeding:
                label = inRaid ? "APPLY TOURNIQUET (4 SEC)" : "APPLY TOURNIQUET"; break;
            case MedicalUseEffect::SuppressPain:
                label = inRaid ? "TAKE PAINKILLER (2 SEC)" : "TAKE PAINKILLER"; break;
            case MedicalUseEffect::StabilizeFracture:
                label = inRaid ? "APPLY FIELD SPLINT (4 SEC)" : "APPLY FIELD SPLINT"; break;
            }
            result.push_back({UiItemAction::UseMedical, label});
            break;
        }
        }
    }
    return result;
}

std::vector<std::string> projectUiItemSummary(
    const AssetRecord &asset, const ItemDefinition &definition) {
    const auto footprint = inventoryFootprint(definition, asset.orientation);
    std::vector<std::string> lines{
        fmt::format("ITEM SIZE {} x {} | QUANTITY {}", footprint.width,
                    footprint.height, asset.quantity),
        fmt::format("WEIGHT {:.2f} KG", definition.unitWeightGrams / 1000.0)};
    if(definition.weaponUse && asset.fireMode)
        lines.push_back("FIRE MODE: "+std::string(uiWeaponFireModeName(*asset.fireMode,UiLanguage::English)));
    if (definition.armorProtection) {
        const auto &armor = *definition.armorProtection;
        lines.push_back(fmt::format("PROTECTION {} | {}", armor.protectionRequirement,
            armor.material == ArmorMaterial::Soft ? "SOFT" :
            armor.material == ArmorMaterial::Composite ? "COMPOSITE" : "METAL"));
    }
    if (asset.currentMaximumDurability) {
        if (definition.weaponCondition || definition.meleeUse)
            lines.push_back(fmt::format("DURABILITY {:.2f}/{:.2f}",
                asset.currentDurability / 100.0, asset.currentMaximumDurability / 100.0));
        else
            lines.push_back(fmt::format("DURABILITY {}/{}", asset.currentDurability,
                                       asset.currentMaximumDurability));
    }
    if (!definition.containerCompartments.empty()) {
        std::uint32_t cells{};
        std::size_t magazine{}, general{};
        for (const auto &pocket : definition.containerCompartments) {
            cells += static_cast<std::uint32_t>(pocket.width * pocket.height);
            if (pocket.pocketKind == ContainerPocketKind::MagazineOnly) ++magazine;
            else ++general;
        }
        lines.push_back(fmt::format("CAPACITY {} CELLS", cells));
        if(magazine) lines.push_back(fmt::format("POCKETS {} MAG / {} UTIL", magazine, general));
    }
    if (definition.medicalUse)
        lines.push_back(fmt::format("REMAINING USES {}", asset.remainingCharges));
    if (definition.weaponComponent &&
        definition.weaponComponent->acoustics.noiseRadiusMultiplier < 1.0F) {
        lines.push_back(fmt::format("SHOT NOISE RANGE {:.0f}%",
            definition.weaponComponent->acoustics.noiseRadiusMultiplier * 100.0F));
        lines.push_back(fmt::format("HANDLING {:+}", definition.weaponComponent->handlingSpeed));
        if (definition.weaponComponent->mounts.empty() && definition.weaponComponent->weaponDefinitionId.value() == "item.weapon.rifle_5_45_service")
            lines.emplace_back("5.45 SERVICE RIFLE ONLY");
    }
    if (definition.weaponComponent && definition.weaponComponent->optic != WeaponOpticMode::None) {
        lines.emplace_back(uiWeaponOpticBehaviorText(definition.weaponComponent->optic));
        if (definition.weaponComponent->mounts.empty() && definition.weaponComponent->weaponDefinitionId.value() == "item.weapon.rifle_5_45_service")
            lines.emplace_back("5.45 SERVICE RIFLE ONLY");
    }
    if (definition.weaponComponent && definition.weaponComponent->unassigned)
        lines.emplace_back("NO LINKED WEAPON IN THIS BATCH");
    if (definition.weaponComponent && definition.weaponComponent->slot == WeaponComponentSlot::Magazine)
        lines.emplace_back("MAGAZINE APPEARANCE | USE A FEED MAGAZINE TO RELOAD");
    if (definition.definitionId == kFreightCrateKeyId)
        lines.emplace_back("FRONTIER EXCHANGE | FREIGHT SERVICE BAY");
    return lines;
}

namespace {
constexpr float padding = 16.0F;
float heightFor(std::string_view text, float width, int size,
                UiLanguage language, const UiItemMeasure &measure) {
    const auto localized = localizeUiText(language, text);
    const auto lines = wrapUiText(localized, width, 0,
        [&](auto value) { return measure(value, size); });
    return std::ceil(std::max(std::size_t{1}, lines.size()) * size * 1.4F) + 1;
}
void translate(SDL_FRect &rect, float x, float y) {
    rect.x += x; rect.y += y;
}
}

std::optional<std::size_t> UiItemContextLayout::rowAt(Vec2 point) const noexcept {
    for (std::size_t i = 0; i < rows.size(); ++i)
        if (uiContains(rows[i].bounds, point)) return i;
    return std::nullopt;
}
UiItemContextLayout layoutUiItemContext(
    Vec2 anchor, std::string_view title,
    const std::vector<UiItemActionEntry> &actions, UiLanguage language,
    const UiItemMeasure &measure) {
    float width = 280;
    for (const auto &action : actions)
        width = std::max(width, measure(localizeUiText(language, action.label), 18) + 32);
    width = std::clamp(width, 280.0F, 360.0F);
    UiItemContextLayout layout;
    const float titleHeight = heightFor(title, width - 32, 18, language, measure);
    layout.title = {{16, 12, width - 32, titleHeight}, std::string(title), 18};
    float y = titleHeight + 24;
    for (const auto &action : actions) {
        const float height = std::max(44.0F,
            std::ceil(heightFor(action.label, (width - 40) / 1.025F,
                                18, language, measure) * 1.025F) + 16);
        layout.rows.push_back({{8, y, width - 16, height}, action.label, 18});
        y += height;
    }
    layout.panel = {std::clamp(anchor.x, padding, 1280 - padding - width),
                    std::clamp(anchor.y, padding, std::max(padding, 720 - padding - y - 8)),
                    width, y + 8};
    translate(layout.title.bounds, layout.panel.x, layout.panel.y);
    for (auto &row : layout.rows) translate(row.bounds, layout.panel.x, layout.panel.y);
    return layout;
}

UiItemCardLayout layoutUiItemCard(
    SDL_FRect target, std::string_view title,
    const std::vector<std::string> &summary, const std::vector<std::string> &supply,
    UiLanguage language, const UiItemMeasure &measure) {
    UiItemCardLayout layout;
    // Widen before clipping: all current supply facts remain in one card.
    const std::vector<float> widths = supply.empty()
        ? std::vector<float>{360, 440, 520, 680, 840, 1000, 1248}
        : std::vector<float>{640, 720, 800, 880, 1000, 1248};
    for (const float width : widths) {
        layout = {};
        const auto add = [&](const std::string &value, float x, float y,
                             float w, int size) {
            const float h = heightFor(value, w, size, language, measure);
            layout.text.push_back({{x, y, w, h}, value, size});
            return h;
        };
        float y = padding;
        y += add(std::string(title), padding, y, width - 32, 18) + 10;
        const float left = supply.empty() ? width - 32 : 224;
        layout.image = {padding, y, left, 72};
        float leftY = y + 82;
        for (const auto &line : summary)
            leftY += add(line, padding, leftY, left, 16) + 4;
        float rightY = y;
        if (!supply.empty()) {
            const float x = left + 32;
            for (const auto &line : supply)
                rightY += add(line, x, rightY, width - x - padding, 16) + 6;
        }
        layout.panel = {0, 0, width, std::max(leftY, rightY) + 12};
        if (layout.panel.h <= 688) break;
    }
    const float width = layout.panel.w, height = layout.panel.h;
    float x = target.x + target.w + 16;
    if (x + width > 1264) x = target.x - width - 16;
    x = std::clamp(x, padding, 1280 - padding - width);
    const float y = std::clamp(target.y, padding, std::max(padding, 720 - padding - height));
    layout.panel.x = x; layout.panel.y = y;
    translate(layout.image, x, y);
    for (auto &block : layout.text) translate(block.bounds, x, y);
    return layout;
}

void UiItemHoverState::update(AssetInstanceId id, SDL_FRect bounds, float seconds) noexcept {
    if (!id) { *this = {}; return; }
    if (id != instanceId) { instanceId = id; elapsed = 0; anchor = bounds; }
    elapsed += std::max(0.0F, seconds);
}
bool UiItemHoverState::visible() const noexcept { return instanceId && elapsed >= 0.4F; }
float UiItemHoverState::fade() const noexcept { return uiHoverAmount(elapsed - 0.4F); }
void UiItemMenuPress::down(std::optional<UiItemAction> id) noexcept {
    if (held) return;
    held = true; action = id;
}
std::optional<UiItemAction> UiItemMenuPress::up(std::optional<UiItemAction> id) noexcept {
    const auto result = held && id == action ? action : std::nullopt;
    *this = {};
    return result;
}

std::vector<std::string> projectUiWeaponSupplyLines(
    const WeaponSupplyReadiness &weapon, const WeaponSupplyProjection &supply,
    bool inRaid, EquipmentSlotKind activeSlot) {
  std::vector<std::string> lines;
  if (!weapon.definitionKnown)
    lines.emplace_back("UNKNOWN WEAPON DEFINITION - CHECK CONTENT");
  else if (weapon.canFireNow)
    lines.emplace_back("FIRE READY NOW | NEXT SHOT USES THE CHAMBERED ROUND");
  else if (weapon.fireResult == WeaponAmmoResult::Broken)
    lines.emplace_back("CANNOT FIRE: BROKEN WEAPON | MAINTENANCE REQUIRED");
  else if (weapon.fireResult == WeaponAmmoResult::BlockedByMalfunction)
    lines.emplace_back("CANNOT FIRE: JAMMED | CLEAR THE MALFUNCTION");
  else if (weapon.fireResult == WeaponAmmoResult::Chambered || weapon.fireResult == WeaponAmmoResult::NeedsChamber)
    lines.emplace_back("CHAMBER EMPTY | PRESS R TO CHAMBER");
  else
    lines.emplace_back(
        "CANNOT FIRE: NO FEED | LOOSE OR SPARE AMMO IS NOT LOADED");
  if (weapon.fixedCapacity) {
    const auto loaded = weapon.chamberedRounds + weapon.installedMagazineRounds;
    lines.push_back(fmt::format("FIXED FEED {} / {} | CARRIED LOOSE {}",
                                loaded, weapon.fixedCapacity, weapon.carriedLooseRounds));
    if (loaded < weapon.fixedCapacity)
      lines.emplace_back("PRESS R TO LOAD CARRIED ROUNDS ONE AT A TIME");
  } else {
    lines.push_back(
        fmt::format("CURRENT CHAMBER {} | INSTALLED MAG {} | CARRIED LOOSE {}",
                    weapon.chamberedRounds, weapon.installedMagazineRounds,
                    weapon.carriedLooseRounds));
    lines.push_back(
        weapon.quickReloadMagazineId
            ? fmt::format(
                  "R CANDIDATE: {} ROUNDS | {}", weapon.quickReloadMagazineRounds,
                  weapon.quickReloadCanInstall ? "CAN RELOAD" : "CANNOT INSTALL")
            : "R CANDIDATE: NONE | USE WORN CHEST RIG");
    lines.push_back(
        fmt::format("OTHER LOADED SPARES {} / {} ROUNDS | NOT R-READY",
                    weapon.otherLoadedSpareMagazineCount,
                    weapon.otherLoadedSpareMagazineRounds));
  }
  if (inRaid && activeSlot != weapon.slot)
    lines.emplace_back(
        "CLOSE TAB; SELECT THIS WEAPON BEFORE RELOADING OR CLEARING");
  for (const auto &suggestion : weapon.suggestions) {
    switch (suggestion.kind) {
    case WeaponSupplySuggestionKind::LoadMagazine:
      if (!weapon.fixedCapacity)
        lines.emplace_back("DRAG COMPATIBLE AMMO TO A MAGAZINE TO LOAD IT");
      break;
    case WeaponSupplySuggestionKind::InstallMagazine:
      lines.emplace_back(
          "DRAG THE MAGAZINE TO THE WEAPON TO INSTALL AND CHAMBER");
      break;
    case WeaponSupplySuggestionKind::ChamberWeapon:
      lines.emplace_back(
          inRaid ? "CLOSE TAB; PRESS R TO CHAMBER"
                 : "RIGHT-CLICK THE WEAPON AND CHOOSE CHAMBER");
      break;
    case WeaponSupplySuggestionKind::MoveSpareToChestRig:
      lines.emplace_back("MOVE A LOADED SPARE TO THE CHEST RIG");
      break;
    case WeaponSupplySuggestionKind::ClearMalfunction:
      lines.emplace_back("CLOSE TAB; TRY FIRE, THEN SHAKE THE MOUSE TO CLEAR");
      break;
    case WeaponSupplySuggestionKind::MaintainWeapon:
      lines.emplace_back("USE A MAINTENANCE KIT OR THE BASE GUNSMITH");
      break;
    }
  }
  if (!supply.hasCarriedMedical)
    lines.emplace_back(
        "OPTIONAL: CARRY MEDICINE; RIG MEDICINE IS AVAILABLE ON 5");
  if (!supply.hasBodyArmor)
    lines.emplace_back(
        "OPTIONAL: EQUIP BODY ARMOR; THIS DOES NOT BLOCK DEPLOY");
  return lines;
}
