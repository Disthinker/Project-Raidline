#pragma once

#include "rect.h"
#include <optional>
#include <span>
#include <vector>

struct ContentRect;
class Player;
class Enemy;
class RaidSpaceBlockerIndex;

namespace raidline::world_detail {
inline constexpr Vec2 kLostWeaponCorpseHalfSize{26.0F, 18.0F};
bool pointInside(
    ContentRect rect,
    Vec2 point) noexcept;
Vec2 nearestPointOnRect(const ContentRect &bounds, Vec2 point) noexcept;
Rect centeredBounds(Vec2 center, Vec2 halfSize) noexcept;
bool lostWeaponCorpseFits(Vec2 center, const RaidSpaceBlockerIndex &blockers) noexcept;
Rect playerBounds(
    const Player &player);
Vec2 resolveMovementAgainstBlockers(
    Vec2 currentPosition,
    Vec2 actorSize,
    Vec2 requestedPosition,
    const RaidSpaceBlockerIndex &blockerIndex,
    std::vector<std::size_t> &queryScratch,
    std::size_t *blockersExamined) noexcept;
Vec2 playerCenter(
    const Player &player);
Vec2 enemyCenter(
    const Enemy &enemy);
float distanceSquared(
    Vec2 first,
    Vec2 second);
bool fireSupportCanPass(Vec2 from, Vec2 to, const RaidSpaceBlockerIndex &walls);
std::optional<Vec2> fireSupportLanding(Rect player, const RaidSpaceBlockerIndex &blockers,
    std::span<const Enemy> enemies, bool atPortal, std::span<const Rect> companions = {});
} // namespace raidline::world_detail
