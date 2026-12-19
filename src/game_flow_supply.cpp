#include "game_flow.h"
#include "raid_search.h"

#include "home_town_rooms.h"
#include "home_town_supply.h"
#include "melee_attack.h"
#include "stable_random.h"

#include <algorithm>
#include <array>
#include <limits>

namespace {
constexpr int kStockDoor = 6;
float inspectSeconds(int slot)
{
    const auto &item=publishedContentRegistry().item(ItemDefinitionId{std::string{townSupplyItemId(slot)}});
    return RaidSearch::itemSeconds(item);
}
constexpr float kPickSeconds = 4.F;
constexpr float kSafeUnlockSeconds = 2.5F;
// Only physical fixtures can be targeted. The magazine and ammunition
// are separate identification records in the same fourth safe.
constexpr std::array<std::string_view, kTownPoliceGun+1> kFixtures{
    "左侧货架", "右侧货架", "冷柜", "收银台", "纸箱", "仓储架","仓门","厨房柜","床头柜","五金架","衣架","员工柜",
    "文件柜","枪柜"};

bool lockedSafe(int index, const HomeTownSupply &supply)
{
    return index == kTownPoliceGun && !supply.opened[index];
}

Vec2 playerCenter(const BaseWorld &world)
{
    const auto p = world.playerPosition(), size = world.playerSize();
    return {p.x + size.x * .5F, p.y + size.y * .5F};
}

bool pickFailed(const ProfileState &profile)
{
    // A completed attempt advances this lock's persisted stream, independent
    // of interruptions, time spent in a menu and other random decisions.
    std::uint64_t seed = 1469598103934665603ULL;
    for (const unsigned char byte : profile.profileId)
        seed = (seed ^ byte) * 1099511628211ULL;
    Pcg32 random{seed, 0x666f6f6400000000ULL + profile.homeFounding.town.supply.attempts};
    return random.bounded(3U) == 0U;
}

int doorStrikeDamage(const WorldMeleeRuntime &melee, const ProfileState &profile)
{
    const auto &swing = melee.result();
    if (swing.broken || swing.contact ||
        equippedAsset(profile, EquipmentSlotKind::QuickMelee) != swing.equipmentAssetId) return 0;
    const auto *asset = profile.assets.find(swing.equipmentAssetId);
    if (!asset || !asset->currentDurability) return 0;
    auto use = publishedContentRegistry().item(asset->definitionId).meleeUse;
    if (!use) return 0;
    if (melee.heavySwing()) use->damage += std::min(use->damage, std::numeric_limits<int>::max()-use->damage);
    // Resolve the front edge of this leaf using the committed swing, without
    // faking a target in the enemy roster or applying wear on a missed arc.
    const Rect door = townSupplyDoorBounds();
    const Vec2 edge{std::clamp(swing.origin.x, door.position.x, door.position.x+door.size.x),
                    door.position.y+door.size.y};
    if (!townSupplyLineOfSight(swing.origin, edge, false)) return 0;
    const std::array target{MeleeTargetSnapshot{kTownSupplyDoorBlockerId, edge,
        kTownSupplyDoorHealth-profile.homeFounding.town.supply.doorDamage, std::nullopt}};
    const auto impact = resolveMeleeAttack(swing.origin, swing.direction, *use, target);
    return impact.contact ? impact.damage.damageApplied : 0;
}
}

std::vector<int> GameFlow::townSupplyTargets() const
{
    std::vector<int> result;
    if (!townSupplyContext() || !baseWorld_.townRoom() || baseWorld_.nearbyTownDoor() ||
        baseWorld_.playerControlled()) return result;
    const auto center = playerCenter(baseWorld_);
    const bool open = gameSession_.profile().homeFounding.town.supply.doorOpen;
    for (int i=0; i<static_cast<int>(kFixtures.size()); ++i)
        if ((baseWorld_.townRoom()->id=="food" ? townSupplyReachable(center,i,open)
             : survivalReachable(baseWorld_.townRoom()->id,center,i)) &&
            baseWorld_.playerEffectsGeometry().hasLineOfSight(center,townSupplyPoint(i)))
            result.push_back(i);
    const auto distance=[&](int i) {
        const auto pt=townSupplyPoint(i);
        return (pt.x-center.x)*(pt.x-center.x)+(pt.y-center.y)*(pt.y-center.y);
    };
    std::ranges::sort(result,[&](int a,int b){
        const auto da=distance(a),db=distance(b);
        return da==db?a<b:da<db;
    });
    return result;
}

int GameFlow::townSupplyTarget() const
{
    const auto options=townSupplyTargets();
    if (options.empty()) return -1;
    return std::ranges::find(options,supplyPreferred_)!=options.end()?supplyPreferred_:options.front();
}

bool GameFlow::cycleTownSupply(int direction)
{
    const auto options=townSupplyTargets();
    if (options.size()<2 || !direction) return false;
    const auto it=std::ranges::find(options,supplyPreferred_);
    const auto start=it==options.end()?0U:static_cast<std::size_t>(it-options.begin());
    cancelTownSupply();
    supplyPreferred_=options[(start+(direction>0?1:options.size()-1))%options.size()];
    return true;
}

float GameFlow::townSupplyProgress() const
{
    if (supplyTarget_ < 0 || supplyTarget_ != townSupplyTarget()) return 0.F;
    const auto &supply=gameSession_.profile().homeFounding.town.supply;
    if (supplyTarget_==kStockDoor) return std::clamp(supplySeconds_/kPickSeconds,0.F,1.F);
    if (lockedSafe(supplyTarget_,supply)) return std::clamp(supplySeconds_/kSafeUnlockSeconds,0.F,1.F);
    const int next=townSupplyNextUnknown(supply,supplyTarget_);
    return next<0 ? 0.F : std::clamp(supplySeconds_/inspectSeconds(next),0.F,1.F);
}

std::string GameFlow::townSupplyPrompt() const
{
    const int index = townSupplyTarget();
    if (index < 0) return {};
    const auto &supply = gameSession_.profile().homeFounding.town.supply;
    if (supplyTarget_ == index) {
        const auto percent = static_cast<int>(townSupplyProgress() * 100.F);
        if (lockedSafe(index,supply)) return "按住 F 开锁 "+std::to_string(percent)+"%";
        return std::string(index == kStockDoor ? "按住 F 撬锁 " : "正在搜索 ") + std::to_string(percent) + "%";
    }
    if (index == kStockDoor) {
        std::string prompt = gameSession_.raidLockpickCarried()
            ? "按住 F 撬开仓门" : "仓门上锁 · 需要撬锁工具";
        prompt += " · 可近战或射击破坏";
        if (supply.doorDamage > 0)
            prompt += " · 耐久 " + std::to_string(kTownSupplyDoorHealth - supply.doorDamage);
        return prompt;
    }
    if (lockedSafe(index,supply)) return "按住 F 打开枪柜";
    const std::string name{kFixtures[index]};
    return "F 搜索" + name + (townSupplyNextUnknown(supply,index)<0 && supply.empty(index) ? " · 空" : "");
}

void GameFlow::cancelTownSupply() noexcept
{
    supplyTarget_ = -1;
    supplyFailure_ = 0.F;
    supplySeconds_ = 0.F;
}

void GameFlow::updateTownSupply(BaseInput &input, float seconds)
{
    supplyFailure_=std::max(0.F,supplyFailure_-seconds);
    if (input.moveUp || input.moveDown || input.moveLeft || input.moveRight ||
        (supplyPreferred_>=0 && townSupplyTarget()!=supplyPreferred_)) supplyPreferred_=-1;
    const bool pressed = input.interactJustPressed;
    const bool held = input.interactPressed;
    const bool blocked = input.inventoryOpen || input.throwableModal || input.freezeObservationDirection ||
        input.firePressed || input.fireJustPressed || input.meleePressed || input.meleeJustPressed ||
        input.meleeHeavyHeld || input.meleeHeavyJustPressed || input.healJustPressed || input.reloadJustPressed ||
        input.reloadGestureJustPressed || !input.raidReloadIntents.empty() || input.weaponSlotJustPressed ||
        baseWorld_.playerControlled() || gameSession_.playerActionState().active() ||
        gameSession_.blocksInteractionForOptics(input, seconds);
    // This gesture can never also open a facility, leave the store or
    // automatically take the item that just finished processing.
    input.interactPressed = input.interactJustPressed = false;
    if (blocked) {
        cancelTownSupply();
        return;
    }
    if (!pressed && supplyTarget_ < 0) return;
    if (baseWorld_.nearbyTownDoor() || !baseWorld_.townRoom()) {
        cancelTownSupply();
        if (!pressed) return;
        if (baseWorld_.nearbyTownDoor()) switchTownDoor();
        else townNotice_ = gameSession_.deliverHomeTownFood().message;
        return;
    }

    const int index = townSupplyTarget();
    const bool moving = input.moveUp || input.moveDown || input.moveLeft || input.moveRight;
    if (index < 0 || moving || (supplyTarget_ >= 0 && supplyTarget_ != index)) {
        cancelTownSupply();
        return;
    }
    const auto center = playerCenter(baseWorld_);
    if (index == kStockDoor) {
        if (!held || !gameSession_.raidLockpickCarried()) {
            if (pressed && !gameSession_.raidLockpickCarried()) townNotice_ = "需要随身携带撬锁工具";
            cancelTownSupply();
            return;
        }
        if (pressed) {
            supplyFailure_=0.F;
            supplyTarget_ = index;
            supplySeconds_ = 0.F;
        }
        supplySeconds_ += seconds;
        if (supplySeconds_ + .00001F < kPickSeconds) return;
        cancelTownSupply();
        const bool failed = pickFailed(gameSession_.profile());
        const auto result = gameSession_.operateTownSupply(index, failed ? "fail" : "unlock", center);
        townNotice_ = result.message;
        if (result.succeeded && failed) supplyFailure_=.55F;
        if (result.succeeded && !failed) baseWorld_.setTownSupplyDoor(true);
        return;
    }
    if (lockedSafe(index,gameSession_.profile().homeFounding.town.supply)) {
        if (!held) {
            cancelTownSupply();
            return;
        }
        if (pressed) {
            supplyTarget_ = index;
            supplySeconds_ = 0.F;
        }
        supplySeconds_ += seconds;
        if (supplySeconds_ + .00001F < kSafeUnlockSeconds) return;
        const auto result=gameSession_.operateTownSupply(index,"open",center);
        if (!result.succeeded) {
            townNotice_=result.message;
            cancelTownSupply();
            return;
        }
        // Do not count time spent opening the door as identification.
        seconds=std::max(0.F,supplySeconds_-kSafeUnlockSeconds);
        supplySeconds_=0.F;
    }
    if (supplyTarget_ < 0) {
        const auto &supply = gameSession_.profile().homeFounding.town.supply;
        // F never transfers items. The inventory gesture commits a transfer.
        if (townSupplyNextUnknown(supply,index)<0) return;
        if (!supply.opened[index]) {
            const auto result = gameSession_.operateTownSupply(index, "open", center);
            if (!result.succeeded) {
                townNotice_ = result.message;
                return;
            }
        }
        supplyTarget_ = index;
    }
    // Opening starts automatic identification. A movement, action or modal
    // interruption clears only the current item's unfinished progress.
    supplySeconds_ += seconds;
    // An identification commits a new profile. Resolve the next stack from
    // that profile, retaining only the unused fraction of this simulation step.
    for (;;) {
        const int next=townSupplyNextUnknown(gameSession_.profile().homeFounding.town.supply,index);
        if (next<0) break;
        const auto duration=inspectSeconds(next);
        if (supplySeconds_ + .00001F < duration) return;
        const auto result=gameSession_.operateTownSupply(next,"identify",center);
        townNotice_=result.message;
        if (!result.succeeded) break;
        supplySeconds_=std::max(0.F,supplySeconds_-duration);
    }
    cancelTownSupply();
}

void GameFlow::syncTownSupplyHits()
{
    const auto *room = baseWorld_.townRoom();
    const auto &hits = baseWorld_.hitResultsLastUpdate();
    if (!room || room->id != "food" ||
        gameSession_.profile().homeFounding.town.supply.doorOpen) {
        supplyResolvedShots_.clear();
        supplySwingResolved_ = false;
        return;
    }
    // updateBaseWorld may decline to advance while a save is pending. Do not
    // consume the last simulated frame again, even if a write was rejected.
    int damage = 0;
    std::vector<ShotId> current;
    for (const auto &hit : hits) {
        if (hit.targetKind != HitTargetKind::Obstacle || hit.obstacleId != kTownSupplyDoorBlockerId ||
            hit.shotId == kInvalidShotId || hit.obstacleDamage <= 0 ||
            std::ranges::find(current, hit.shotId) != current.end()) continue;
        current.push_back(hit.shotId);
        if (std::ranges::find(supplyResolvedShots_, hit.shotId) == supplyResolvedShots_.end())
            damage += std::min(kTownSupplyDoorHealth - damage, hit.obstacleDamage);
    }
    supplyResolvedShots_.swap(current);
    const auto &swing = baseWorld_.melee().result();
    const bool newSwing = swing.attempted && swing.committed && !supplySwingResolved_;
    supplySwingResolved_ = swing.attempted && swing.committed;
    const auto hitDoor = [&](std::string_view action, int amount) {
        if (amount <= 0) return;
        cancelTownSupply();
        const auto result = gameSession_.operateTownSupply(kStockDoor, action, playerCenter(baseWorld_), amount);
        townNotice_ = result.message;
        if (result.succeeded && gameSession_.profile().homeFounding.town.supply.doorOpen)
            baseWorld_.setTownSupplyDoor(true);
    };
    hitDoor("hit", damage);
    if (newSwing && !gameSession_.profile().homeFounding.town.supply.doorOpen)
        hitDoor("melee", doorStrikeDamage(baseWorld_.melee(), gameSession_.profile()));
}
