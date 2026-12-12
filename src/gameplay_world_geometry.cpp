#include "gameplay_world_geometry.h"
#include "player.h"
#include "enemy.h"
#include "raid_space_spatial_index.h"
#include "gameplay_world.h"
#include "profile_state.h"
#include "enemy_attack_contact.h"
#include "navigation_refresh_selection.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <exception>
#include <limits>
#include <stdexcept>
#include <utility>
#include "collision.h"
#include "content_registry.h"
#include "raid_space_query.h"

namespace raidline::world_detail {
bool pointInside(
    ContentRect rect,
    Vec2 point) noexcept
{
    return point.x >= rect.position.x && point.y >= rect.position.y &&
           point.x <= rect.position.x + rect.size.x &&
           point.y <= rect.position.y + rect.size.y;
}

Vec2 nearestPointOnRect(const ContentRect &bounds, Vec2 point) noexcept
{
    return {
        std::clamp(point.x, bounds.position.x, bounds.position.x + bounds.size.x),
        std::clamp(point.y, bounds.position.y, bounds.position.y + bounds.size.y)};
}

Rect centeredBounds(Vec2 center, Vec2 halfSize) noexcept
{
    return {{center.x - halfSize.x, center.y - halfSize.y},
            {2.0F * halfSize.x, 2.0F * halfSize.y}};
}

bool lostWeaponCorpseFits(Vec2 center, const RaidSpaceBlockerIndex &blockers) noexcept
{
    const Rect bounds = centeredBounds(center, kLostWeaponCorpseHalfSize);
    const Vec2 worldSize = blockers.worldSize();
    return pointInside({{}, worldSize}, bounds.position) &&
        pointInside({{}, worldSize},
            {bounds.position.x + bounds.size.x, bounds.position.y + bounds.size.y}) &&
        std::none_of(blockers.allBlockerBounds().begin(), blockers.allBlockerBounds().end(),
            [&bounds](const Rect &wall) { return isCollision(bounds, wall); });
}

Rect playerBounds(
    const Player &player)
{
    const float size =
        player.size();

    return Rect{
        player.position(),
        Vec2{size, size}};
}

Vec2 resolveMovementAgainstBlockers(
    Vec2 currentPosition,
    Vec2 actorSize,
    Vec2 requestedPosition,
    const RaidSpaceBlockerIndex &blockerIndex,
    std::vector<std::size_t> &queryScratch,
    std::size_t *blockersExamined) noexcept
{
    const float minimumX = std::min(currentPosition.x, requestedPosition.x);
    const float minimumY = std::min(currentPosition.y, requestedPosition.y);
    const float maximumX = std::max(
        currentPosition.x + actorSize.x,
        requestedPosition.x + actorSize.x);
    const float maximumY = std::max(
        currentPosition.y + actorSize.y,
        requestedPosition.y + actorSize.y);
    const bool stationary = currentPosition.x == requestedPosition.x &&
        currentPosition.y == requestedPosition.y;
    const auto finitePosition = [](Vec2 position)
    {
        return std::isfinite(position.x) && std::isfinite(position.y);
    };
    std::optional<std::size_t> broadCount;
    if (!stationary && finitePosition(currentPosition) &&
        finitePosition(requestedPosition) && finitePosition(actorSize) &&
        actorSize.x > 0.0F && actorSize.y > 0.0F)
    {
        broadCount = blockerIndex.querySmallMovementCandidateIndices(
            {minimumX, minimumY}, {maximumX, maximumY}, queryScratch);
    }
    if (!broadCount.has_value())
    {
        blockerIndex.queryCandidateIndices(
            Rect{
                Vec2{minimumX, minimumY},
                Vec2{maximumX - minimumX, maximumY - minimumY}},
            queryScratch);
    }
    if (blockersExamined != nullptr)
    {
        *blockersExamined += broadCount.has_value() ? *broadCount : queryScratch.size();
    }

    if (stationary)
        return requestedPosition;
    const auto allBounds = blockerIndex.allBlockerBounds();
    const auto *const bounds = allBounds.data();
    if (!broadCount.has_value())
    {
        // General queries still use the original stable sweep filter.
        const auto candidates = queryScratch.size();
        auto *const indices = queryScratch.data();
        [[maybe_unused]] const auto boundCount = allBounds.size();
        std::size_t kept{};
        for (std::size_t i = 0; i < candidates; ++i)
        {
            const auto id = indices[i];
            assert(id < boundCount);
            const auto &wall = bounds[id];
            if (wall.position.x + wall.size.x < minimumX || wall.position.x > maximumX ||
                wall.position.y + wall.size.y < minimumY || wall.position.y > maximumY)
            {
                continue;
            }
            indices[kept++] = id;
        }
        queryScratch.resize(kept);
    }

    Rect resolvedBounds{currentPosition, actorSize};
    float resolvedX = requestedPosition.x;
    for (const std::size_t blocker : queryScratch)
    {
        resolvedX = resolveHorizontalCollision(
            resolvedBounds,
            resolvedX,
            bounds[blocker]);
    }
    resolvedBounds.position.x = resolvedX;

    float resolvedY = requestedPosition.y;
    for (const std::size_t blocker : queryScratch)
    {
        resolvedY = resolveVerticalCollision(
            resolvedBounds,
            resolvedY,
            bounds[blocker]);
    }
    return Vec2{resolvedX, resolvedY};
}

Vec2 playerCenter(
    const Player &player)
{
    const float halfSize =
        player.size() / 2.0f;

    const Vec2 position =
        player.position();

    return Vec2{
        position.x + halfSize,
        position.y + halfSize};
}

Vec2 enemyCenter(
    const Enemy &enemy)
{
    const Vec2 position = enemy.position();
    const Vec2 size = enemy.size();

    return Vec2{
        position.x + size.x / 2.0F,
        position.y + size.y / 2.0F};
}

float distanceSquared(
    Vec2 first,
    Vec2 second)
{
    const float deltaX =
        first.x - second.x;

    const float deltaY =
        first.y - second.y;

    return deltaX * deltaX +
           deltaY * deltaY;
}

// Door decisions are infrequent. Check the full body corridor so a sightline
// through a slit cannot move the follower across cover.

bool fireSupportCanPass(Vec2 from, Vec2 to, const RaidSpaceBlockerIndex &walls)
{
    constexpr Vec2 half{RaidFireSupportRuntime::kSize.x * 0.5F, RaidFireSupportRuntime::kSize.y * 0.5F};
    for (const Rect wall : walls.allBlockerBounds())
    {
        const Rect expanded{{wall.position.x - half.x, wall.position.y - half.y},
                            {wall.size.x + 2 * half.x, wall.size.y + 2 * half.y}};
        if (raidSpaceSegmentIntersectsBlockerInterior(from, to, expanded))
            return false;
    }
    return true;
}

// Never place a companion on the player or an occupied landing when passing a door.
// Only the original outdoor deployment permits the player's tile as a last resort.

std::optional<Vec2> fireSupportLanding(Rect player, const RaidSpaceBlockerIndex &blockers,
    std::span<const Enemy> enemies, bool atPortal, std::span<const Rect> companions)
{
    constexpr float offset = 56.0F;
    constexpr float diagonal = 40.0F;
    constexpr std::array<Vec2, 9> starts{{
        {offset, 0.0F}, {0.0F, offset}, {-offset, 0.0F}, {0.0F, -offset},
        {diagonal, diagonal}, {-diagonal, diagonal},
        {-diagonal, -diagonal}, {diagonal, -diagonal}, {}}};
    constexpr Vec2 half{
        RaidFireSupportRuntime::kSize.x * 0.5F,
        RaidFireSupportRuntime::kSize.y * 0.5F};
    const Vec2 playerOrigin{player.position.x + player.size.x * .5F, player.position.y + player.size.y * .5F};
    const ContentRect world{{}, blockers.worldSize()};
    const auto freeAt = [&](Vec2 displacement) -> std::optional<Vec2>
    {
        const Vec2 center{playerOrigin.x + displacement.x,
                          playerOrigin.y + displacement.y};
        const Rect initial = centeredBounds(center, half);
        // The shared navigation field needs two units of clearance from walls.
        const Rect navigable = atPortal ? centeredBounds(center, {half.x + 2, half.y + 2}) : initial;
        if (!pointInside(world, initial.position) ||
            !pointInside(world, {center.x + half.x, center.y + half.y}) ||
            !blockers.hasLineOfSight(playerOrigin, center) ||
            std::ranges::any_of(companions, [&](Rect actor) { return isCollision(initial, actor); }) ||
            (atPortal && (isCollision(initial, player) || !fireSupportCanPass(playerOrigin, center, blockers) ||
                std::ranges::any_of(enemies,
                [&](const Enemy &occupant) { return !occupant.isDead() && isCollision(initial, occupant.bounds()); }))) ||
            std::ranges::any_of(blockers.allBlockerBounds(),
                [&](Rect wall) { return isCollision(navigable, wall); }))
        {
            return std::nullopt;
        }
        return initial.position;
    };
    for (const auto offsetFromPlayer : starts)
        if (auto point = freeAt(offsetFromPlayer))
            return point;
    if (atPortal)
    {
        // For small rooms, try a tight shoulder-to-shoulder landing too.
        constexpr std::array<Vec2, 4> nearby{{{34, 0}, {0, 34}, {-34, 0}, {0, -34}}};
        for (const auto offsetFromPlayer : nearby)
            if (auto point = freeAt(offsetFromPlayer))
                return point;
    }
    return std::nullopt;
}

} // namespace raidline::world_detail
