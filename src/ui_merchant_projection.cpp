#include "economy_domain.h"
#include "ui_merchant_projection.h"

#include <algorithm>
#include <map>
#include <string_view>

namespace {
using Group = UiMerchantGroup;

Group merchantGroup(const ItemDefinition &d) {
    switch (d.category) {
    case ItemCategory::Medical:
        return Group::Medical;
    case ItemCategory::Ammunition:
    case ItemCategory::Magazine:
        return Group::Ammo;
    case ItemCategory::WeaponComponent:
        return Group::Parts;
    case ItemCategory::Container:
    case ItemCategory::ProtectiveGear:
    case ItemCategory::Weapon:
    case ItemCategory::MeleeWeapon:
        return Group::Gear;
    default:
        return Group::Tools;
    }
}

// Presentation partition only. No additions to the published supply list, no
// changes to prices and no seller-specific resale policy.
std::size_t storefront(const ItemDefinition &d) {
    const auto id = d.definitionId.value();
    switch (d.category) {
    case ItemCategory::WeaponComponent:
        return id != "item.component.weapon_flashlight_basic" && id != "item.component.service_vertical_grip";
    case ItemCategory::Weapon:
        return id != "item.weapon.g17" && id != "item.weapon.pistol_basic";
    case ItemCategory::Ammunition:
    case ItemCategory::Magazine:
        return !id.starts_with("item.ammunition.9mm_") && !id.starts_with("item.magazine.9mm_");
    default:
        return id == "item.throwable.frag_grenade_basic" || id == "item.protective_gear.helmet_scout" ||
               id == "item.protective_gear.body_armor_light";
    }
}

UiMerchantItem describe(const ItemDefinition &d, UiLanguage language,
                        ItemOrientation orientation = ItemOrientation::Degrees0) {
    const bool zh = language == UiLanguage::SimplifiedChinese;
    const auto shape = inventoryFootprint(d, orientation);
    UiMerchantItem row;
    row.definition = d.definitionId;
    row.group = merchantGroup(d);
    row.name = localizeUiText(language, d.displayName);
    row.w = shape.width;
    row.h = shape.height;
    row.orientation = orientation;
    if (!d.containerCompartments.empty()) {
        int capacity = 0;
        for (const auto &part : d.containerCompartments)
            capacity += part.width * part.height;
        row.description = std::to_string(capacity) + (zh ? " 格收纳空间" : " storage cells");
    } else if (d.maxStackSize > 1) {
        row.description = (zh ? "每组最多 " : "Stack limit ") + std::to_string(d.maxStackSize);
    } else {
        row.description =
            (zh ? "重量 " : "Weight ") + std::to_string(d.unitWeightGrams) + (zh ? " 克" : " g");
    }
    return row;
}

// Collect the visible basis of the quote once per projection. A host may own
// an attached device whose battery is a separate asset. Nothing installed or
// nested is exposed as a second sellable row. The domain still validates
// the actual transaction (including quantity and wallet capacity).
struct Attached {
    std::uint64_t value{};
    bool protectedAsset{};
    unsigned components{}, batteries{};
    bool occupied{};
};
using AttachmentIndex = std::map<AssetInstanceId, Attached>;

AttachmentIndex attachments(const ProfileState &p, const ContentRegistry &c) {
    AttachmentIndex result;
    for (const auto &[id, child] : p.assets.records()) {
        const auto &loc = child.location;
        AssetInstanceId owner{};
        if (const auto *component = std::get_if<InstalledWeaponComponentLocation>(&loc)) {
            owner = component->weaponAssetId;
        } else if (const auto *battery = std::get_if<InstalledDeviceBatteryLocation>(&loc)) {
            owner = battery->deviceAssetId;
            const auto *device = p.assets.find(owner);
            if (device) {
                if (const auto *mount = std::get_if<InstalledWeaponComponentLocation>(&device->location))
                    owner = mount->weaponAssetId;
            }
        } else if (const auto *stored = std::get_if<StoredAssetLocation>(&loc)) {
            if (stored->container.kind == ProfileContainerKind::AssetCompartment)
                result[stored->container.ownerAssetId].occupied = true;
        } else if (const auto *helmet = std::get_if<InstalledHelmetDeviceLocation>(&loc)) {
            result[helmet->helmetAssetId].occupied = true;
        } else if (const auto *mag = std::get_if<InstalledMagazineLocation>(&loc)) {
            result[mag->weaponAssetId].occupied = true;
        }
        if (owner) {
            auto &info = result[owner];
            if (std::holds_alternative<InstalledDeviceBatteryLocation>(loc)) ++info.batteries;
            else ++info.components;
            info.value += c.item(child.definitionId).marketRecyclePrice;
            if (child.reliefBatchId)
                info.protectedAsset = true;
        }
    }
    return result;
}

void projectPocket(UiMerchantPocket &out, const ProfileState &p, const ContentRegistry &c,
                   ProfileContainerId container, const AttachmentIndex &index, UiLanguage language) {
    const bool zh = language == UiLanguage::SimplifiedChinese;
    const auto size = profileContainerSize(p, c, container);
    out.owner = container.ownerAssetId;
    out.cols = size.width;
    out.rows = size.height;
    for (const auto *asset : assetsInContainer(p, container)) {
        const auto &d = c.item(asset->definitionId);
        const auto origin = std::get<StoredAssetLocation>(asset->location).origin;
        auto item = describe(d, language, asset->orientation);
        item.x = origin.x;
        item.y = origin.y;
        item.instance = asset->instanceId;
        item.count = asset->quantity;
        const auto it = index.find(item.instance);
        const auto extra = it == index.end() ? Attached{} : it->second;
        item.attachments = extra.components;
        item.batteries = extra.batteries;
        if (asset->reliefBatchId || extra.protectedAsset) {
            item.blocked = zh ? "救济物品不可出售" : "Relief item";
        } else if (!d.marketRecyclePrice || isMedicalReserveAsset(*asset)) {
            item.blocked = zh ? "不可出售" : "Not for sale";
        } else if (hasStoredAmmunition(*asset)) {
            if (asset->chamberedRound)
                item.blocked = zh ? "枪膛有弹，不可出售" : "Round in chamber";
            else
                item.blocked = zh ? "请先卸出弹药" : "Unload rounds first";
        } else if (extra.occupied) {
            item.blocked = zh ? "内含物品，不可出售" : "Contains items";
        } else {
            item.price = d.marketRecyclePrice + extra.value;
        }
        out.used += item.w * item.h;
        out.items.push_back(std::move(item));
    }
}
} // namespace

UiMerchantItem describeMerchantItem(const ItemDefinition &d, UiLanguage language, ItemOrientation orientation) {
    return describe(d,language,orientation);
}

UiMerchantProjection projectUiMerchant(const ProfileState &profile, const ContentRegistry &content,
                                       UiLanguage language) {
    UiMerchantProjection out;
    out.profile = profile.profileId;
    out.language = language;
    out.revision = profile.revision;
    out.cash = profile.currency;
    const bool zh = language == UiLanguage::SimplifiedChinese;
    for (const auto &id : content.fixedSupplyItemIds()) {
        const auto &d = content.item(id);
        if (!d.marketBuyPrice)
            continue;
        auto item = describe(d, language);
        item.price = d.marketBuyPrice;
        out.stock[storefront(d)].push_back(std::move(item));
    }
    for (auto &stock : out.stock)
        std::stable_sort(stock.begin(), stock.end(),
                         [](const auto &a, const auto &b) { return a.group < b.group; });

    const auto index = attachments(profile, content);
    auto &pack = out.pockets[0];
    pack.name = zh ? "未装备背包" : "No backpack equipped";
    if (const auto owner = equippedAsset(profile, EquipmentSlotKind::Backpack)) {
        const auto &d = content.item(profile.assets.find(*owner)->definitionId);
        if (d.containerCompartments.size() == 1) {
            pack.name = localizeUiText(language, d.displayName);
            projectPocket(pack, profile, content, ProfileContainerId::compartment(*owner, 0), index,
                          language);
        }
    }
    auto &stash = out.pockets[1];
    stash.name = zh ? "仓库" : "Stash";
    projectPocket(stash, profile, content, ProfileContainerId::stash(), index, language);
    return out;
}
