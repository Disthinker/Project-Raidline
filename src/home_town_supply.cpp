#include "home_town_supply.h"

#include "home_town_progress.h"
#include "home_town_rooms.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace {
struct SupplyItem {
    std::string_view id;
    std::string_view name;
};

constexpr std::array<SupplyItem, kTownSupplyKeys.size()> items{{
    {"item.loot.canned_meal", "罐装餐食"},
    {"item.loot.canned_meal", "罐装餐食"},
    {"item.loot.sealed_water", "密封饮用水"},
    {"item.loot.lockpick", "撬锁工具"},
    {"item.loot.cola_basic", "可乐"},
    {"item.loot.cleaning_supplies", "清洁用品"},
}};

bool validIndex(int index) {
    return index>=0 && index<static_cast<int>(items.size());
}

// These six slots contain only ordinary, stateless loot. Never absorb relief
// supplies into a public slot, or merge a new item into a restricted stack.
bool transferUnit(ProfileState &profile, const ContentRegistry &content,
                  const ItemDefinition &item, bool take) {
    for (const auto id : carriedAssetIds(profile)) {
        auto *asset=profile.assets.findMutable(id);
        if (asset->definitionId!=item.definitionId || asset->reliefBatchId ||
            !std::holds_alternative<StoredAssetLocation>(asset->location)) continue;
        if (take) {
            if (asset->quantity==item.maxStackSize) continue;
            ++asset->quantity;
        } else if (asset->quantity>1) {
            --asset->quantity;
        } else {
            return profile.assets.erase(id);
        }
        return true;
    }
    return take && storeTownLoot(profile,content,item,1);
}

HomeTownActionResult operateDoor(ProfileState &profile, std::string_view action, int damage) {
    auto &supply=profile.homeFounding.town.supply;
    if (supply.doorOpen) return {false,"后仓门已开"};
    if (action=="hit") {
        if (damage<=0) return {false,"没有命中后仓门"};
        supply.doorDamage+=std::min(damage,kTownSupplyDoorHealth-supply.doorDamage);
        supply.doorBroken=supply.doorDamage==kTownSupplyDoorHealth;
        supply.doorOpen=supply.doorBroken;
        return {true,supply.doorBroken ? "后仓门已破坏" : "后仓门受损"};
    }
    if (action!="unlock" && action!="fail") return {false,"无效的仓门操作"};
    if (!std::ranges::any_of(profile.assets.records(),[&](const auto &entry) {
        return entry.second.definitionId==kRaidLockpickId && assetIsCarried(profile,entry.first);
    })) return {false,"需要随身携带撬锁工具"};
    if (supply.attempts==std::numeric_limits<std::uint32_t>::max())
        return {false,"尝试次数已满"};
    ++supply.attempts;
    supply.doorOpen=action=="unlock";
    // Failure is itself a committed lock attempt, so a reload cannot reroll it.
    return {true,supply.doorOpen ? "后仓门已打开" : "撬锁失败，请重新尝试"};
}
} // namespace

std::string_view townSupplyItemId(int index) {
    return validIndex(index) ? items[index].id : std::string_view{};
}

std::string_view townSupplyItemName(int index) {
    return validIndex(index) ? items[index].name : std::string_view{};
}

bool validTownSupply(const HomeTownSupply &supply) {
    if (supply.doorDamage<0 || supply.doorDamage>kTownSupplyDoorHealth ||
        supply.doorBroken!=(supply.doorDamage==kTownSupplyDoorHealth) ||
        (supply.doorBroken && !supply.doorOpen) ||
        (supply.doorOpen && !supply.doorBroken && !supply.attempts)) return false;
    for (std::size_t i=0; i<items.size(); ++i) {
        if (supply.remaining[i]<0 || supply.remaining[i]>1 ||
            (supply.known[i] && !supply.opened[i]) ||
            (!supply.remaining[i] && !supply.known[i]) ||
            (i>=4 && supply.opened[i] && !supply.doorOpen)) return false;
    }
    return true;
}

HomeTownActionResult operateHomeTownSupply(ProfileState &profile, const ContentRegistry &content,
                                           int index, std::string_view action, Vec2 center, int damage) {
    auto &town=profile.homeFounding.town;
    auto &supply=town.supply;
    const bool door=index==static_cast<int>(items.size());
    // A shot has already been traced to the door blocker. Its reach comes
    // from that hit, not the short interaction radius used by a lockpick.
    const bool melee=door && action=="melee";
    const bool impact=door && (action=="hit" || melee);
    if (profile.pendingRaid || profile.homeFounding.layoutVersion!=kFixedHomeTownLayout ||
        town.roomId!="food" || !town.hasPlayerPosition || !validTownSupply(supply) ||
        center.x!=town.playerPosition.x || center.y!=town.playerPosition.y ||
        (!door && !validIndex(index)) || !townSupplyPositionValid(center,supply.doorOpen) ||
        (impact ? townSupplyInStock(center) : !townSupplyReachable(center,index,supply.doorOpen)))
        return {false,"无法在当前位置操作"};
    if (profile.revision==std::numeric_limits<ProfileRevision>::max()) return {false,"存档版本已满"};
    if (door) {
        AssetRecord *weapon{};
        std::uint32_t wear{};
        if (melee) {
            const auto id=equippedAsset(profile,EquipmentSlotKind::QuickMelee);
            weapon=id ? profile.assets.findMutable(*id) : nullptr;
            if (!weapon || !weapon->currentDurability) return {false,"没有可用近战武器"};
            const auto &use=content.item(weapon->definitionId).meleeUse;
            const auto leaf=townSupplyDoorBounds();
            const auto x=std::clamp(center.x,leaf.position.x,leaf.position.x+leaf.size.x);
            const auto y=std::clamp(center.y,leaf.position.y,leaf.position.y+leaf.size.y);
            if (!use || std::hypot(center.x-x,center.y-y)>use->range+.0001F)
                return {false,"仓门不在挥击范围内"};
            wear=std::min(weapon->currentDurability,use->wearPerHitCenti);
        }
        auto result=operateDoor(profile,melee ? "hit" : action,damage);
        if (result.succeeded) {
            if (weapon) weapon->currentDurability-=wear;
            ++profile.revision;
        }
        return result;
    }
    if (action=="open") {
        if (!supply.opened[index]) {
            supply.opened[index]=true;
            ++profile.revision;
        }
        return {true,{}};
    }
    if (!supply.opened[index]) return {false,"请先打开容器"};
    if (action=="identify") {
        if (!supply.known[index]) {
            supply.known[index]=true;
            ++profile.revision;
        }
        return {true,{}};
    }
    if (!supply.known[index]) return {false,"请先完成搜索"};
    const bool take=action=="take";
    if (!take && action!="put") return {false,"无效的容器操作"};
    if (take && !supply.remaining[index]) return {false,"已空"};
    if (!take && supply.remaining[index]) return {false,"容器内还有物品"};
    const auto &item=content.item(ItemDefinitionId{std::string{items[index].id}});
    if (!transferUnit(profile,content,item,take))
        return {false,take ? "随身空间不足，物品仍在原处" : "随身没有可放回的同类物品"};
    supply.remaining[index]=take ? 0 : 1;
    ++profile.revision;
    return {true,std::string{take ? "已拿取" : "已放回"}+std::string{items[index].name}};
}
