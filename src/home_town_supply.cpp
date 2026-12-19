#include "home_town_supply.h"

#include "home_town_progress.h"
#include "home_town_rooms.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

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
    {"item.loot.cleaning_supplies", "清洁用品"}, {},
    {"item.loot.canned_meal","罐装餐食"}, {"item.loot.book_basic","书籍"},
    {"item.loot.industrial_fasteners","工业紧固件"},
    {"item.container.backpack_small","小型背包"}, {"item.loot.compact_game_set","便携游戏套装"},
}};

bool validIndex(int index) {
    return index>=0 && index!=6 && index<static_cast<int>(items.size());
}

// These slots contain only ordinary, stateless loot. Never absorb relief
// supplies into a public slot, or merge a new item into a restricted stack.
bool transferUnit(ProfileState &profile, const ContentRegistry &content,
                  const ItemDefinition &item, bool take, AssetInstanceId source,
                  const std::optional<StoredAssetLocation> &destination) {
    if ((take && source) || (!take && destination)) return false;
    if (destination) {
        const auto &slot=destination->container;
        if (slot.kind!=ProfileContainerKind::AssetCompartment || !slot.ownerAssetId ||
            (equippedAsset(profile,EquipmentSlotKind::Backpack)!=slot.ownerAssetId &&
             equippedAsset(profile,EquipmentSlotKind::ChestRig)!=slot.ownerAssetId)) return false;
        const auto *bag=profile.assets.find(slot.ownerAssetId);
        if (!bag || slot.compartmentIndex>=content.item(bag->definitionId).containerCompartments.size()) return false;
        const auto at=profileAssetAtCell(profile,content,slot,destination->origin);
        if (at) {
            auto *stack=profile.assets.findMutable(*at);
            if (!stack || stack->definitionId!=item.definitionId || stack->reliefBatchId ||
                stack->quantity>=item.maxStackSize) return false;
            ++stack->quantity;
            return true;
        }
        if (profile.assets.nextAssetId()==std::numeric_limits<AssetInstanceId>::max() ||
            !profilePlacementFits(profile,content,slot,destination->origin,item,ItemOrientation::Degrees0))
            return false;
        static_cast<void>(profile.assets.create(item,*destination,1));
        return true;
    }
    for (const auto id : carriedAssetIds(profile)) {
        if (source && source!=id) continue;
        auto *asset=profile.assets.findMutable(id);
        if (asset->definitionId!=item.definitionId || asset->reliefBatchId ||
            !std::holds_alternative<StoredAssetLocation>(asset->location)) continue;
        if (take) {
            if (asset->quantity==item.maxStackSize) continue;
            ++asset->quantity;
        } else if (asset->quantity>1) {
            --asset->quantity;
        } else {
            if (!item.containerCompartments.empty()) {
                for (const auto &entry : profile.assets.records()) {
                    const auto *inside=std::get_if<StoredAssetLocation>(&entry.second.location);
                    if (inside && inside->container.ownerAssetId==id) return false;
                }
            }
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

InventoryGridSize townSupplySize(int index) {
    if (!validIndex(index)) return {};
    if (index==3 || index==8) return {4,3}; // CT11, CT03
    if (index==10) return {8,6}; // CT09
    return {6,4}; // CT07, CT08, CT12, CT02, CT15
}

std::vector<TownDeposit> townSupplyStacks(const HomeTownSupply &s,int i) {
    if (!validIndex(i) || !s.known[i]) return {};
    auto stacks=s.deposits[i];
    if(s.remaining[i]) stacks.insert(stacks.begin(),TownDeposit{std::string{items[i].id}});
    return stacks;
}

namespace {
const ItemDefinition *plainItem(const ContentRegistry &content,std::string_view id) {
    // A public shelf has no representation for a magazine, condition, nested
    // contents or an entitlement. Never reconstruct these as a fresh asset.
    const auto &all=content.items();
    const auto it=std::ranges::find_if(all,[&](const auto &d){return d.definitionId.value()==id;});
    // Town provisions use the dedicated survival icon set, independently
    // of the legacy generic texture flag. Restrict exceptions to real drops.
    const bool native=std::ranges::any_of(items,[&](const auto &item){return item.id==id;});
    if(it==all.end() || (!it->visualAssetsPublished && !native) || it->maximumCharges || it->weaponCondition ||
       it->armorProtection || it->magazineCapacity || it->magazineUse) return nullptr;
    return id.starts_with("item.loot.") || id=="item.container.backpack_small" ? &*it : nullptr;
}
bool fits(const HomeTownSupply &s,int i,const ContentRegistry &content) {
    const auto size=townSupplySize(i);
    std::array<bool,48> used{};
    for(const auto &p:townSupplyStacks(s,i)) {
        const auto *d=plainItem(content,p.item);
        if(!d || !p.quantity || p.quantity>d->maxStackSize || p.x<0 || p.y<0 ||
           p.x>size.width-d->inventoryWidthCells || p.y>size.height-d->inventoryHeightCells) return false;
        for(int y=p.y;y<p.y+d->inventoryHeightCells;++y)
            for(int x=p.x;x<p.x+d->inventoryWidthCells;++x)
                if(std::exchange(used[y*size.width+x],true)) return false;
    }
    return true;
}
bool deposit(HomeTownSupply &s,int i,GridPosition at,const AssetRecord &asset,const ContentRegistry &content) {
    const auto id=asset.definitionId.value();
    const auto *def=plainItem(content,id);
    if(!validIndex(i) || !s.known[i] || !def || asset.reliefBatchId || asset.remainingCharges ||
       asset.currentMaximumDurability || asset.currentDurability || asset.deviceState || asset.fireMode ||
       !asset.magazineRounds.empty() || asset.chamberedRound ||
       !std::holds_alternative<StoredAssetLocation>(asset.location)) return false;
    auto &list=s.deposits[i];
    auto it=std::ranges::find_if(list,[&](const auto &p){return p.x==at.x && p.y==at.y;});
    if(it!=list.end()) {
        if(it->item!=id || it->quantity>=def->maxStackSize) return false;
        ++it->quantity;
    } else if(at==GridPosition{} && id==items[i].id) {
        if(!s.remaining[i]) s.remaining[i]=1;
        else {
            if(def->maxStackSize<2) return false;
            s.remaining[i]=0;
            list.push_back({std::string{id},0,0,2});
        }
    } else list.push_back({std::string{id},at.x,at.y,1});
    return fits(s,i,content);
}
}
bool townCanDeposit(const HomeTownSupply &s,int i,GridPosition at,const AssetRecord &a,const ContentRegistry &c){
    auto copy=s;
    return deposit(copy,i,at,a,c);
}

bool validTownSupply(const HomeTownSupply &supply) {
    if (supply.doorDamage<0 || supply.doorDamage>kTownSupplyDoorHealth ||
        supply.doorBroken!=(supply.doorDamage==kTownSupplyDoorHealth) ||
        (supply.doorBroken && !supply.doorOpen) ||
        (supply.doorOpen && !supply.doorBroken && !supply.attempts)) return false;
    for (std::size_t i=0; i<items.size(); ++i) {
        if(!supply.deposits[i].empty() && (i==6 || !supply.known[i] ||
           supply.deposits[i].size()>48 || !fits(supply,static_cast<int>(i),publishedContentRegistry()))) return false;
        if (i==6) {
            if (supply.opened[i] || supply.known[i] || supply.remaining[i]) return false;
            continue;
        }
        if (supply.remaining[i]<0 || supply.remaining[i]>1 ||
            (supply.known[i] && !supply.opened[i]) ||
            (!supply.remaining[i] && !supply.known[i]) ||
            (i>=4 && i<6 && supply.opened[i] && !supply.doorOpen)) return false;
    }
    return true;
}

HomeTownActionResult operateHomeTownSupply(ProfileState &profile, const ContentRegistry &content,
                                           int index, std::string_view action, Vec2 center, int damage,
        AssetInstanceId source, std::optional<StoredAssetLocation> destination, std::optional<GridPosition> cell) {
    auto &town=profile.homeFounding.town;
    auto &supply=town.supply;
    const bool door=index==6;
    // A shot has already been traced to the door blocker. Its reach comes
    // from that hit, not the short interaction radius used by a lockpick.
    const bool melee=door && action=="melee";
    const bool impact=door && (action=="hit" || melee);
    if (profile.pendingRaid || profile.homeFounding.layoutVersion!=kFixedHomeTownLayout ||
        !town.hasPlayerPosition || !validTownSupply(supply) ||
        center.x!=town.playerPosition.x || center.y!=town.playerPosition.y ||
        (!door && !validIndex(index)) ||
        (town.roomId=="food" ? !townSupplyPositionValid(center,supply.doorOpen) ||
        (impact ? townSupplyInStock(center) : !townSupplyReachable(center,index,supply.doorOpen)) :
         !survivalReachable(town.roomId,center,index)))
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
    auto next=supply;
    auto id=std::string{items[index].id};
    auto &list=next.deposits[index];
    if(take) {
        const auto at=cell.value_or(GridPosition{});
        if(at==GridPosition{} && next.remaining[index]) next.remaining[index]=0;
        else {
            const auto it=std::ranges::find_if(list,[&](const auto &p){return p.x==at.x && p.y==at.y;});
            if(it==list.end()) return {false,"已空"};
            id=it->item;
            if(!--it->quantity) list.erase(it);
        }
    } else if(cell) {
        const auto *asset=profile.assets.find(source);
        if(!asset || !assetIsCarried(profile,source) || !deposit(next,index,*cell,*asset,content))
            return {false,"该位置或物品不可用"};
        id=asset->definitionId.value();
    } else {
        // Old callers can only return the original type to the original slot.
        if(!supply.empty(index)) return {false,"容器内还有物品"};
        next.remaining[index]=1;
    }
    const auto &item=content.item(ItemDefinitionId{id});
    if (!transferUnit(profile,content,item,take,source,destination))
        return {false,destination ? "该位置不可用，物品仍在原处" :
            take ? "随身空间不足，物品仍在原处" : "无法放入该物品"};
    supply=std::move(next);
    ++profile.revision;
    return {true,std::string{take ? "已拿取" : "已放回"}+item.displayName};
}
