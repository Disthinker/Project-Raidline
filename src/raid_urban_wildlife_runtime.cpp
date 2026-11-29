#include "raid_urban_wildlife_runtime.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace
{
constexpr Vec2 kHopEllipse{26.0F, 18.0F};
constexpr float kApproachRadius = 152.0F;
constexpr float kShotRadius = 520.0F;
// With the logical 1280x720 viewport, this band begins outside the normal
// field of view. Fully visible sites (e.g. at an optic's edge) always skip.
constexpr float kDepartureRadius = 1620.0F;
constexpr float kRevisitRadius = 1460.0F;
constexpr float kRevisitAwaySeconds = 60.0F;
constexpr float kSpriteMargin = 56.0F;

bool finite(Vec2 point) noexcept
{
    return std::isfinite(point.x) && std::isfinite(point.y);
}

float separationSquared(Vec2 a, Vec2 b) noexcept
{
    const float dx = a.x - b.x, dy = a.y - b.y;
    return dx * dx + dy * dy;
}

bool inView(Vec2 point, Rect view, float margin) noexcept
{
    return point.x >= view.position.x - margin && point.y >= view.position.y - margin &&
        point.x <= view.position.x + view.size.x + margin &&
        point.y <= view.position.y + view.size.y + margin;
}

float stagger(Pcg32 &random, float low, float high) noexcept
{
    return std::lerp(low, high, static_cast<float>(random.bounded(1000U)) / 999.0F);
}
}

bool RaidUrbanWildlifeRuntime::configure(const RaidUrbanWildlifeFlock &flock)
{
    if (!flock.id || !finite(flock.feedingPoint) || flock.birds.empty() ||
        flock.birds.size() > birds_.size())
        return false;
    for (const auto &bird : flock.birds)
        if (!bird.id || !finite(bird.home) ||
            (bird.species != RaidUrbanBirdSpecies::Crow && bird.species != RaidUrbanBirdSpecies::Sparrow))
            return false;
    if (flock.birds.size() == 2 && flock.birds[0].id == flock.birds[1].id)
        return false;

    count_ = flock.birds.size();
    id_ = flock.id;
    feedingPoint_ = flock.feedingPoint;
    groundRadius_ = kHopEllipse.x;
    for (const auto &bird : flock.birds)
        groundRadius_ = std::max({groundRadius_, std::abs(bird.home.x - feedingPoint_.x),
            std::abs(bird.home.y - feedingPoint_.y)});
    revisitRandom_ = Pcg32{flock.id, 0x72657669736974ULL};
    generation_ = 0;
    for (std::size_t i{}; i < count_; ++i)
        birds_[i].spawn = flock.birds[i];
    populate();
    return true;
}

void RaidUrbanWildlifeRuntime::populate() noexcept
{
    ++generation_;
    for (std::size_t i{}; i < count_; ++i)
    {
        auto &bird = birds_[i];
        // Preserve the initial authored IDs. A fresh generation has distinct
        // identities; idle animation cannot consume the revisit random stream.
        const auto id = bird.spawn.id + (generation_ - 1U) * 0x9e3779b97f4a7c15ULL;
        bird.pose = {id, bird.spawn.species, RaidUrbanBirdState::Pecking,
            bird.spawn.home, bird.spawn.facingLeft, true, 0.0F, id_};
        bird.random = Pcg32{id, 0x67726f756e64ULL};
        bird.duration = stagger(bird.random, 0.8F, 2.4F);
        bird.pecksBeforeHop = 2U + bird.random.bounded(3U);
        bird.retired = false;
    }
    awaySeconds_ = 0;
    revisitArmed_ = false;
    threat_.reset();
    publish();
}

bool RaidUrbanWildlifeRuntime::needsStimuli(Vec2 player) const noexcept
{
    // All members panic together. Airborne birds cannot be scared twice,
    // and an empty site only needs local safety checks on its next visit.
    if (visibleCount_ != 0) return projections_[0].grounded;
    return revisitArmed_ && separationSquared(player, feedingPoint_) <= kRevisitRadius * kRevisitRadius;
}

void RaidUrbanWildlifeRuntime::notice(Vec2 point, float radius) noexcept
{
    if (!active() || threat_ || !finite(point)) return;
    for (std::size_t i{}; i < count_; ++i)
    {
        const auto &bird = birds_[i];
        const Vec2 location = bird.retired ? bird.spawn.home : bird.pose.position;
        if ((bird.retired || bird.pose.grounded) &&
            separationSquared(point, location) <= radius * radius)
        {
            threat_ = point;
            return;
        }
    }
}

void RaidUrbanWildlifeRuntime::noticeActor(Vec2 position) noexcept
{
    notice(position, kApproachRadius);
}

void RaidUrbanWildlifeRuntime::noticeGunshot(Vec2 origin) noexcept
{
    notice(origin, kShotRadius);
}

void RaidUrbanWildlifeRuntime::noticeThrow(Vec2 previous, Vec2 current) noexcept
{
    if (!finite(previous) || !finite(current)) return;
    const float dx = current.x - previous.x, dy = current.y - previous.y;
    const float lengthSquared = dx * dx + dy * dy;
    if (lengthSquared <= 0.0F) return;
    for (std::size_t i = 0; i < count_ && !threat_; ++i)
    {
        const auto &bird = birds_[i];
        if (!bird.retired && !bird.pose.grounded) continue;
        const auto point = bird.retired ? bird.spawn.home : bird.pose.position;
        const float t = std::clamp(((point.x - previous.x) * dx +
            (point.y - previous.y) * dy) / lengthSquared, 0.0F, 1.0F);
        const Vec2 closest{std::lerp(previous.x, current.x, t), std::lerp(previous.y, current.y, t)};
        if (separationSquared(point, closest) <= kApproachRadius * kApproachRadius) threat_ = closest;
    }
}

void RaidUrbanWildlifeRuntime::nextGroundAction(Bird &bird) noexcept
{
    auto &pose = bird.pose;
    pose.stateSeconds = 0.0F;
    if (pose.state == RaidUrbanBirdState::Pecking)
    {
        if (--bird.pecksBeforeHop > 0U)
        {
            pose.state = RaidUrbanBirdState::Alert;
            pose.facingLeft = bird.random.bounded(2) != 0U;
            bird.duration = stagger(bird.random, 0.65F, 1.20F);
        }
        else
        {
            pose.state = RaidUrbanBirdState::Hop;
            bird.from = pose.position;
            const float angle = std::atan2(pose.position.y - feedingPoint_.y,
                pose.position.x - feedingPoint_.x) +
                stagger(bird.random, 0.55F, 1.25F) * (pose.facingLeft ? 1.0F : -1.0F);
            bird.to = {feedingPoint_.x + kHopEllipse.x * std::cos(angle),
                       feedingPoint_.y + kHopEllipse.y * std::sin(angle)};
            pose.facingLeft = bird.to.x < bird.from.x;
            bird.duration = pose.species == RaidUrbanBirdSpecies::Crow ? 0.36F : 0.285F;
            bird.pecksBeforeHop = 2U + bird.random.bounded(3U);
        }
        return;
    }
    pose.state = RaidUrbanBirdState::Pecking;
    pose.facingLeft = feedingPoint_.x < pose.position.x;
    bird.duration = stagger(bird.random, 1.0F, 2.7F);
}

void RaidUrbanWildlifeRuntime::takeFlight(Bird &bird, Vec2 threat) noexcept
{
    auto &pose = bird.pose;
    float dx = pose.position.x - threat.x, dy = pose.position.y - threat.y;
    float length = std::hypot(dx, dy);
    if (length < 0.01F) { dx = pose.facingLeft ? -1.0F : 1.0F; dy = -0.3F; length = std::hypot(dx, dy); }
    const float speed = stagger(bird.random, 490.0F, 565.0F);
    bird.velocity = {dx * speed / length, dy * speed / length};
    pose.state = RaidUrbanBirdState::Takeoff;
    pose.stateSeconds = 0;
    pose.grounded = false;
    if (std::abs(dx) > 0.01F) pose.facingLeft = dx < 0;
    bird.duration = pose.species == RaidUrbanBirdSpecies::Crow ? 0.34F : 0.245F;
}

void RaidUrbanWildlifeRuntime::advance(float seconds, Vec2 player, Rect viewport, bool observing) noexcept
{
    if (!observing || !std::isfinite(seconds) || seconds <= 0.0F || !finite(player) ||
        !finite(viewport.position) || !finite(viewport.size) || viewport.size.x <= 0 || viewport.size.y <= 0)
    {
        threat_.reset();
        return;
    }
    if (!active()) return;
    noticeActor(player);
    const auto threat = std::exchange(threat_, std::nullopt);

    // Keep the flock's ground pose while outside the active world view. An
    // actual offscreen scare still takes effect; an empty site still accounts
    // for the player's absence and makes its own single return roll.
    if (visibleCount_ && projections_[0].grounded && !threat &&
        !inView(feedingPoint_, viewport, groundRadius_ + kSpriteMargin)) return;

    if (visibleCount_ == 0)
    {
        const float distance = separationSquared(feedingPoint_, player);
        if (distance >= kDepartureRadius * kDepartureRadius &&
            !inView(feedingPoint_, viewport, kSpriteMargin))
        {
            awaySeconds_ = std::min(kRevisitAwaySeconds, awaySeconds_ + seconds);
            if (awaySeconds_ >= kRevisitAwaySeconds) revisitArmed_ = true;
        }
        else
        {
            awaySeconds_ = 0;
            if (revisitArmed_ && distance <= kRevisitRadius * kRevisitRadius)
            {
                // Consume this visit even if a far-reaching scope sees the site.
                revisitArmed_ = false;
                if (!threat && !inView(feedingPoint_, viewport, kSpriteMargin * 2.0F) &&
                    revisitRandom_.bounded(3U) == 0U)
                    populate();
            }
        }
        return;
    }

    for (std::size_t i{}; i < count_; ++i)
    {
        auto &bird = birds_[i];
        if (bird.retired) continue;
        auto &pose = bird.pose;
        if (pose.grounded && threat) takeFlight(bird, *threat);
        // A large simulation step may contain both the takeoff and the flight.
        float remaining = seconds;
        for (unsigned transitions{}; remaining > 0 && transitions < 128; ++transitions)
        {
            if (pose.state == RaidUrbanBirdState::Flight)
            {
                pose.position.x += bird.velocity.x * remaining;
                pose.position.y += bird.velocity.y * remaining;
                pose.stateSeconds += remaining;
                bird.retired = !inView(pose.position, viewport, kSpriteMargin);
                break;
            }
            const float previous = pose.stateSeconds;
            const float consumed = std::min(remaining, bird.duration - previous);
            pose.stateSeconds += consumed;
            remaining -= consumed;
            if (pose.state == RaidUrbanBirdState::Hop)
            {
                const float t = pose.stateSeconds / bird.duration;
                pose.position = {std::lerp(bird.from.x, bird.to.x, t),
                    std::lerp(bird.from.y, bird.to.y, t) - 4.0F * (4.0F * t * (1.0F - t))};
            }
            else if (pose.state == RaidUrbanBirdState::Alert &&
                previous < bird.duration * 0.5F && pose.stateSeconds >= bird.duration * 0.5F)
                pose.facingLeft = !pose.facingLeft;
            if (pose.stateSeconds < bird.duration) break;
            if (pose.state == RaidUrbanBirdState::Takeoff)
            {
                pose.state = RaidUrbanBirdState::Flight;
                pose.stateSeconds = 0.0F;
            }
            else
                nextGroundAction(bird);
        }
    }
    publish();
}

void RaidUrbanWildlifeRuntime::publish() noexcept
{
    visibleCount_ = 0;
    for (std::size_t i{}; i < count_; ++i)
        if (!birds_[i].retired)
            projections_[visibleCount_++] = birds_[i].pose;
}

bool RaidUrbanWildlifePopulation::addFlock(const RaidUrbanWildlifeFlock &flock)
{
    if (std::any_of(flocks_.begin(), flocks_.end(), [&](const auto &site) { return site.id() == flock.id; }))
        return false;

    RaidUrbanWildlifeRuntime site;
    if (!site.configure(flock)) return false;
    const auto insertAt = std::lower_bound(sitesByX_.begin(), sitesByX_.end(), flock.feedingPoint.x,
        [&](std::size_t i, float x) { return flocks_[i].feedingPoint().x < x; });
    sitesByX_.insert(insertAt, flocks_.size());
    largestGroundRadius_ = std::max(largestGroundRadius_, site.groundRadius());
    flocks_.push_back(std::move(site));

    const auto birds = flocks_.back().projections();
    // Size for the entire starting population, including after copying a world
    // in which some flocks have fled. Publishing a return never reallocates.
    projections_.resize(projections_.size() + birds.size());
    std::copy(birds.begin(), birds.end(), projections_.begin() + publishedCount_);
    publishedCount_ += birds.size();
    return true;
}

bool RaidUrbanWildlifePopulation::needsStimuli(Vec2 player) const noexcept
{
    return std::any_of(flocks_.begin(), flocks_.end(),
        [player](const auto &flock) { return flock.needsStimuli(player); });
}

template<class Visitor>
void RaidUrbanWildlifePopulation::forNearby(Vec2 minimum, Vec2 maximum, float radius, Visitor visit) noexcept
{
    if (!finite(minimum) || !finite(maximum)) return;
    const float padding = radius + largestGroundRadius_;
    auto it = std::lower_bound(sitesByX_.begin(), sitesByX_.end(), minimum.x - padding,
        [&](std::size_t i, float x) { return flocks_[i].feedingPoint().x < x; });
    for (; it != sitesByX_.end(); ++it)
    {
        auto &flock = flocks_[*it];
        const Vec2 site = flock.feedingPoint();
        if (site.x > maximum.x + padding) break;
        if (site.y >= minimum.y - padding && site.y <= maximum.y + padding) visit(flock);
    }
}

void RaidUrbanWildlifePopulation::noticeActor(Vec2 position) noexcept
{
    forNearby(position, position, kApproachRadius, [&](auto &flock) { flock.noticeActor(position); });
}

void RaidUrbanWildlifePopulation::noticeGunshot(Vec2 origin) noexcept
{
    forNearby(origin, origin, kShotRadius, [&](auto &flock) { flock.noticeGunshot(origin); });
}

void RaidUrbanWildlifePopulation::noticeThrow(Vec2 previous, Vec2 current) noexcept
{
    if (!finite(previous) || !finite(current)) return;
    const Vec2 minimum{std::min(previous.x, current.x), std::min(previous.y, current.y)};
    const Vec2 maximum{std::max(previous.x, current.x), std::max(previous.y, current.y)};
    forNearby(minimum, maximum, kApproachRadius, [&](auto &flock) { flock.noticeThrow(previous, current); });
}

void RaidUrbanWildlifePopulation::advance(float seconds, Vec2 player, Rect viewport, bool observing) noexcept
{
    publishedCount_ = 0;
    for (auto &flock : flocks_)
    {
        flock.advance(seconds, player, viewport, observing);
        const auto birds = flock.projections();
        std::copy(birds.begin(), birds.end(), projections_.begin() + publishedCount_);
        publishedCount_ += birds.size();
    }
}
