#include "game_flow.h"

#include "home_town_rooms.h"
#include "home_town_supply.h"
#include "melee_attack.h"
#include "stable_random.h"

#include <algorithm>
#include <array>
#include <limits>

namespace {
constexpr int kStockDoor = 6;
constexpr float kInspectSeconds = .7F;
constexpr float kPickSeconds = 4.F;
constexpr std::array<std::string_view, 6> kFixtures{
    "左侧货架", "右侧货架", "冷柜", "收银台", "纸箱", "仓储架"};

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

int GameFlow::townSupplyTarget() const
{
    if (!townSupplyContext() || !baseWorld_.townRoom() || baseWorld_.nearbyTownDoor() ||
        baseWorld_.playerControlled()) return -1;
    const auto center = playerCenter(baseWorld_);
    const bool open = gameSession_.profile().homeFounding.town.supply.doorOpen;
    int nearest = -1;
    float distance = std::numeric_limits<float>::max();
    for (int index = 0; index <= kStockDoor; ++index) {
        if (!townSupplyReachable(center, index, open)) continue;
        const auto point = townSupplyPoint(index);
        const float dx = center.x - point.x, dy = center.y - point.y;
        if (const float d = dx*dx + dy*dy; d < distance &&
            baseWorld_.playerEffectsGeometry().hasLineOfSight(center, point)) {
            distance = d;
            nearest = index;
        }
    }
    return nearest;
}

float GameFlow::townSupplyProgress() const
{
    if (supplyTarget_ < 0 || supplyTarget_ != townSupplyTarget()) return 0.F;
    return std::clamp(supplySeconds_ / (supplyTarget_ == kStockDoor ? kPickSeconds : kInspectSeconds), 0.F, 1.F);
}

std::string GameFlow::townSupplyPrompt() const
{
    const int index = townSupplyTarget();
    if (index < 0) return {};
    const auto &supply = gameSession_.profile().homeFounding.town.supply;
    if (supplyTarget_ == index) {
        const auto percent = static_cast<int>(townSupplyProgress() * 100.F);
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
    const std::string name{kFixtures[index]};
    if (!supply.known[index]) return "F 搜索" + name;
    if (supply.remaining[index] == 0) return name + " · 空 · F 放回" + std::string(townSupplyItemName(index));
    return "F 取出" + std::string(townSupplyItemName(index)) + " · " + name;
}

void GameFlow::cancelTownSupply() noexcept
{
    supplyTarget_ = -1;
    supplySeconds_ = 0.F;
}

void GameFlow::updateTownSupply(BaseInput &input, float seconds)
{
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
            supplyTarget_ = index;
            supplySeconds_ = 0.F;
        }
        supplySeconds_ += seconds;
        if (supplySeconds_ + .00001F < kPickSeconds) return;
        cancelTownSupply();
        const bool failed = pickFailed(gameSession_.profile());
        const auto result = gameSession_.operateTownSupply(index, failed ? "fail" : "unlock", center);
        townNotice_ = result.message;
        if (result.succeeded && !failed) baseWorld_.setTownSupplyDoor(true);
        return;
    }
    if (supplyTarget_ < 0) {
        const auto &supply = gameSession_.profile().homeFounding.town.supply;
        if (supply.known[index]) {
            townNotice_ = gameSession_.operateTownSupply(index,
                supply.remaining[index] > 0 ? "take" : "put", center).message;
            return;
        }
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
    if (supplySeconds_ + .00001F < kInspectSeconds) return;
    cancelTownSupply();
    townNotice_ = gameSession_.operateTownSupply(index, "identify", center).message;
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
