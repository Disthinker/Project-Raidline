#include "home_town_progress.h"
#include "home_town_spatial.h"
#include "alpha_content_ids.h"
#include "home_town_rooms.h"
#include "home_town_supply.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace {
struct Supply { const char* id; unsigned quantity; };
struct Cache { std::string_view room; std::array<Supply,3> supplies; };
constexpr Cache caches[] = {
    {"repair", {{{"item.loot.machine_tool_set",1},{"item.loot.scrap_parts",1},{}}}},
    {"electronics", {{{"item.battery.universal",1},{"item.loot.copper_wire_spool",1},{}}}},
    {"pharmacy", {{{"item.medical.bandage_basic",1},{"item.medical.painkiller_basic",1},{}}}},
    {"school", {{{"item.loot.book_basic",1},{},{}}}},
    {"clinic", {{{"item.medical.bandage_basic",1},{},{}}}},
    {"market", {{{"item.loot.cola_basic",1},{"item.loot.sealed_water",1},{}}}},
    {"apartments", {{{"item.loot.sealed_water",1},{},{}}}},
    {"factory", {{{"item.loot.industrial_fasteners",1},{"item.loot.scrap_parts",1},{}}}},
};

}

bool townProvisionAvailable(const ProfileState &p,AssetInstanceId id) {
    if (p.pendingRaid || p.activeBaseDefense || p.currentHealth<=0 ||
        p.homeFounding.layoutVersion!=kFixedHomeTownLayout ||
        (p.homeFounding.established &&
         p.regionalOperations.technologyCore.baseSiteDefinitionId!=kFoundingRegion)) return false;
    const auto *a=p.assets.find(id);
    return a && a->quantity && std::holds_alternative<StoredAssetLocation>(a->location) &&
        (p.homeFounding.town.returnedFood || a->reliefBatchId!="town.emergency") &&
        assetIsCarried(p,id) && townNutrition(a->definitionId.value()).usable();
}

InventoryReceipt consumeTownProvision(ProfileState &p,AssetInstanceId id,const CommandContext &ctx) {
    const auto fail=[&](DomainErrorCode code,const char *reason) {
        return InventoryReceipt{false,false,code,reason,p.revision};
    };
    if (ctx.transactionId.empty()) return fail(DomainErrorCode::InvalidTransaction,"缺少操作编号");
    if (p.committedTransactions.contains(ctx.transactionId))
        return {true,true,DomainErrorCode::None,{},p.revision};
    if (p.revision!=ctx.expectedRevision) return fail(DomainErrorCode::StaleRevision,"物品已变化");
    if (p.revision==std::numeric_limits<ProfileRevision>::max())
        return fail(DomainErrorCode::RevisionOverflow,"存档版本已满");
    if (!townProvisionAvailable(p,id)) return fail(DomainErrorCode::IllegalDestination,"请先将食品放入随身装备");
    auto *a=p.assets.findMutable(id);
    const auto effect=townNutrition(a->definitionId.value());
    const bool drinkAction=townProvisionIsDrink(a->definitionId.value());
    auto &s=p.homeFounding.town.survival;
    const auto food=std::min(100.0,s.satiety+effect.food);
    const auto drink=std::min(100.0,s.water+effect.water);
    if (food==s.satiety && drink==s.water)
        return fail(DomainErrorCode::InvalidQuantity,"当前无需补充");
    if (a->quantity>1) --a->quantity;
    else if (!p.assets.erase(id)) return fail(DomainErrorCode::MissingAsset,"物品已变化");
    applyTownNutrition(s,food,drink);
    p.committedTransactions.insert(ctx.transactionId);
    ++p.revision;
    return {true,false,DomainErrorCode::None,drinkAction ? "已饮用" : "已食用",p.revision};
}

bool storeTownLoot(ProfileState &profile, const ContentRegistry &content, const ItemDefinition &item,
                   unsigned count, bool allowEquip) {
    if (profile.assets.nextAssetId()==std::numeric_limits<AssetInstanceId>::max()) return false;
    // A new gun or pack may be too big for a free pocket. Use its empty equipment slot first.
    if (allowEquip && count==1 && item.equipmentSlot && !equippedAsset(profile,*item.equipmentSlot)) {
        static_cast<void>(profile.assets.create(item,EquippedAssetLocation{*item.equipmentSlot}));
        return true;
    }
    for (auto slot : {EquipmentSlotKind::Backpack,EquipmentSlotKind::ChestRig}) {
        const auto owner=equippedAsset(profile,slot);
        if (!owner) continue;
        const auto &container=content.item(profile.assets.find(*owner)->definitionId);
        for (std::uint32_t part=0; part<container.containerCompartments.size(); ++part) {
            const auto destination=ProfileContainerId::compartment(*owner,part);
            for (auto orientation : {ItemOrientation::Degrees0,ItemOrientation::Degrees90}) {
                if (orientation==ItemOrientation::Degrees90 && !item.canRotate) continue;
                const auto pos=findFirstProfileFit(profile,content,destination,item,orientation);
                if (!pos) continue;
                const auto id=profile.assets.create(item,StoredAssetLocation{destination,*pos},count);
                profile.assets.findMutable(id)->orientation=orientation;
                return true;
            }
        }
    }
    return false;
}

namespace {
const Vec2 townExtent = HomeRegionLayout{}.worldSize;

bool withinMap(Vec2 pos, Vec2 extent = townExtent) {
    return std::isfinite(pos.x) && std::isfinite(pos.y) && pos.x>=0 && pos.y>=0 &&
        pos.x<=extent.x && pos.y<=extent.y;
}
}

bool homeTownRoomKnown(std::string_view id) {
    return findHomeTownRoom(id) != nullptr;
}

bool validHomeTownArrival(std::string_view roomId, Vec2 center, Vec2 playerSize, Vec2 outdoorSize) {
    const auto *room = roomId.empty() ? nullptr : findHomeTownRoom(roomId);
    if (!roomId.empty() && !room) return false;
    const Vec2 extent = room ? room->size : outdoorSize;
    const Vec2 min{center.x - playerSize.x / 2, center.y - playerSize.y / 2};
    const Vec2 max{min.x + playerSize.x, min.y + playerSize.y};
    if (!withinMap(min, extent) || !withinMap(max, extent)) return false;
    // A valid center alone can still leave part of the body inside a partition.
    return !room || townBodyClear(*room,{min,playerSize});
}

bool homeTownExpeditionReady(const ProfileState &p) {
    return p.homeFounding.layoutVersion!=kFixedHomeTownLayout ||
        (p.homeFounding.established && p.homeFounding.town.returnedFood &&
         p.homeFounding.town.clearanceSeconds>=kHomeTownClearTotalSeconds);
}

bool validHomeTownProgress(const HomeFoundingState &f) {
    const auto &t=f.town;
    if (f.layoutVersion!=kFixedHomeTownLayout) return t==HomeTownProgress{};
    if (!validPlayerSurvival(t.survival) || !validTownSupply(t.supply) || t.depletedRooms.contains("food")) return false;
    // The legacy marker records acquisition, even after loss, sale or a later raid.
    if (t.depletedRooms.contains("police") != (t.supply.remaining[kTownPoliceGun]==0) ||
        (t.supply.radioContact && !f.established)) return false;
    if (t.hasPlayerPosition) {
        if (!validHomeTownArrival(t.roomId, t.playerPosition, kHomePlayerSize, townExtent)) return false;
        if (t.roomId=="food" && !townSupplyPositionValid(t.playerPosition,t.supply.doorOpen)) return false;
    } else if (!t.roomId.empty() || !withinMap(t.playerPosition)) return false;
    if (!withinMap(t.devicePosition) || !std::isfinite(t.clearanceSeconds) ||
        t.clearanceSeconds<0 || t.clearanceSeconds>kHomeTownClearTotalSeconds ||
        (!t.deviceRepaired && t.clearanceSeconds>0) ||
        ((t.returnedFood || t.emergencyMealIssued) && !f.established) ||
        t.openedDoors.size()>64 || t.roomEnemies.size()>16) return false;
    if (t.freightRoomRestored && (!f.plots.contains(kFoundingRegion) || f.plots.at(kFoundingRegion)!="home_plot.town_b")) return false;
    for (const auto &id:t.depletedRooms) if (id!="market" && !homeTownRoomKnown(id)) return false;
    for (const auto &[id,enemies]:t.roomEnemies) {
        const auto *room = findHomeTownRoom(id);
        if ((!room && id!="street") || enemies.size()>24) return false;
        std::set<std::uint32_t> unique;
        for (const auto &enemy:enemies)
            if (!unique.insert(enemy.localId).second ||
                !withinMap(enemy.position, room ? room->size : townExtent) || enemy.health<0) return false;
    }
    return true;
}

HomeTownActionResult homeTownSearch(ProfileState &profile,const ContentRegistry &content,std::string_view room) {
    const auto &f=profile.homeFounding;
    if (profile.pendingRaid || f.layoutVersion!=kFixedHomeTownLayout || room.empty() ||
        (room=="market" ? !f.town.roomId.empty() : room!=f.town.roomId))
        return {false,"请进入建筑后搜寻"};
    const auto cache=std::find_if(std::begin(caches),std::end(caches),[&](const Cache &s){return s.room==room;});
    if (cache==std::end(caches)) return {false,"这里没有公共物资"};
    if (f.town.depletedRooms.contains(std::string(room))) return {false,"物资已取走"};
    if (profile.revision==std::numeric_limits<ProfileRevision>::max()) return {false,"存档版本已满"};
    ProfileState candidate=profile;
    for (const auto &s:cache->supplies) {
        if (!s.id) continue;
        const auto &item=content.item(ItemDefinitionId{s.id});
        unsigned remaining=s.quantity;
        while (remaining) {
            const unsigned count=std::min(remaining,item.maxStackSize);
            if (!count || !storeTownLoot(candidate,content,item,count)) return {false,"随身空间不足，物资仍在原处"};
            remaining-=count;
        }
    }
    candidate.homeFounding.town.depletedRooms.emplace(room);
    ++candidate.revision;
    profile=std::move(candidate);
    return {true,"物资已装入随身装备"};
}

bool needsTownEmergencyMeal(const ProfileState &p) {
    const auto &town=p.homeFounding.town;
    if (p.homeFounding.layoutVersion!=kFixedHomeTownLayout || !p.homeFounding.established ||
        town.returnedFood || town.emergencyMealIssued || town.supply.remaining[7] ||
        town.supply.remaining[0] || town.supply.remaining[1]) return false;
    for(const auto &grid:town.supply.deposits)
        for(const auto &stack:grid) if(stack.item==townSupplyItemId(0)) return false;
    // A dropped pack can still contain the last meal. Only recoverable roots
    // count here, never service-held, lost or pending raid items.
    for (const auto &[id,a]:p.assets.records()) {
        if (a.definitionId.value()!=townSupplyItemId(0)) continue;
        if (assetIsBaseAccessible(p,id)) return false;
        const auto *root=&a;
        for (std::size_t depth=0; root && depth<=p.assets.records().size(); ++depth) {
            if (const auto *ground=std::get_if<BaseGroundAssetLocation>(&root->location)) {
                if (ground->baseSiteDefinitionId==kFoundingRegion) return false;
                break;
            }
            const auto *slot=std::get_if<StoredAssetLocation>(&root->location);
            if (!slot || slot->container.kind!=ProfileContainerKind::AssetCompartment) break;
            root=p.assets.find(slot->container.ownerAssetId);
        }
    }
    return true;
}

HomeTownActionResult homeTownDeliverFood(ProfileState &profile,const ContentRegistry &content) {
    const auto &f=profile.homeFounding;
    if (profile.pendingRaid || f.layoutVersion!=kFixedHomeTownLayout || !f.established ||
        !f.plots.contains(kFoundingRegion) || !f.town.roomId.empty()) return {false,"先到已选家址交粮"};
    const auto *plot=homePlotDefinition(f.plots.at(kFoundingRegion),f.layoutVersion);
    const auto center=f.town.playerPosition;
    if (!plot || !f.town.hasPlayerPosition || !withinMap(center) ||
        std::hypot(center.x-plot->corePosition.x,center.y-plot->corePosition.y)>140.F)
        return {false,"请回到已选家址交粮"};
    if (f.town.returnedFood) return {false,"首批口粮已入库"};
    if (profile.revision==std::numeric_limits<ProfileRevision>::max()) return {false,"存档版本已满"};
    const auto &food=content.item(ItemDefinitionId{"item.loot.canned_meal"});
    const auto ids=carriedAssetIds(profile);
    for (const auto id:ids) {
        const auto *record=profile.assets.find(id);
        if (record->definitionId!=food.definitionId) continue;
        const auto destination=ProfileContainerId::stash();
        const auto stack=std::ranges::find_if(profile.assets.records(),[&](const auto &entry) {
            const auto &asset=entry.second;
            const auto *stored=std::get_if<StoredAssetLocation>(&asset.location);
            return stored && stored->container==destination && asset.definitionId==food.definitionId &&
                   asset.quantity<food.maxStackSize && asset.reliefBatchId==record->reliefBatchId;
        });
        if (stack!=profile.assets.records().end()) {
            ++profile.assets.findMutable(stack->first)->quantity;
            if (record->quantity>1) --profile.assets.findMutable(id)->quantity;
            else static_cast<void>(profile.assets.erase(id));
        } else {
            const auto pos=findFirstProfileFit(profile,content,destination,food,ItemOrientation::Degrees0);
            if (!pos) return {false,"仓库空间不足，请先腾出一格"};
            if (record->quantity>1) {
                if (profile.assets.nextAssetId()==std::numeric_limits<AssetInstanceId>::max())
                    return {false,"物品编号已满"};
                static_cast<void>(profile.assets.create(food,StoredAssetLocation{destination,*pos},1,record->reliefBatchId));
                --profile.assets.findMutable(id)->quantity;
            } else {
                auto *transfer=profile.assets.findMutable(id);
                transfer->location=StoredAssetLocation{destination,*pos};
                transfer->orientation=ItemOrientation::Degrees0;
            }
        }
        profile.homeFounding.town.returnedFood=true;
        ++profile.revision;
        return {true,"一份罐装餐食已送入家中仓库"};
    }
    // Relief and hand-in are separate committed actions. Never grant credit
    // before a real carried unit has been transferred to the home stash.
    if (needsTownEmergencyMeal(profile)) {
        const auto stash=ProfileContainerId::stash();
        const auto pos=findFirstProfileFit(profile,content,stash,food,ItemOrientation::Degrees0);
        if (!pos) return {false,"仓库空间不足，请先腾出一格"};
        if (profile.assets.nextAssetId()==std::numeric_limits<AssetInstanceId>::max())
            return {false,"物品编号已满"};
        const auto id=profile.assets.nextAssetId();
        if (!storeTownLoot(profile,content,food,1))
            return {false,"随身空间不足，请先腾出一格"};
        profile.assets.findMutable(id)->reliefBatchId="town.emergency";
        profile.homeFounding.town.emergencyMealIssued=true;
        ++profile.revision;
        return {true,"已领取应急口粮，请按 F 交粮"};
    }
    return {false,"随身需要至少一份罐头"};
}
