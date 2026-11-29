#pragma once

#include "rect.h"
#include "stable_random.h"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

enum class RaidUrbanBirdSpecies : std::uint8_t { Crow, Sparrow };
enum class RaidUrbanBirdState : std::uint8_t { Pecking, Alert, Hop, Takeoff, Flight };

struct RaidUrbanBirdSpawn
{
    std::uint64_t id{};
    RaidUrbanBirdSpecies species{RaidUrbanBirdSpecies::Crow};
    Vec2 home{};
    bool facingLeft{};
};

struct RaidUrbanWildlifeFlock
{
    std::uint64_t id{};
    Vec2 feedingPoint{};
    std::vector<RaidUrbanBirdSpawn> birds;
};

struct RaidUrbanBirdProjection
{
    std::uint64_t id{};
    RaidUrbanBirdSpecies species{RaidUrbanBirdSpecies::Crow};
    RaidUrbanBirdState state{RaidUrbanBirdState::Pecking};
    Vec2 position{};
    bool facingLeft{};
    bool grounded{true};
    float stateSeconds{};
    std::uint64_t flockId{};
};

class RaidUrbanWildlifeRuntime
{
public:
    [[nodiscard]] bool configure(const RaidUrbanWildlifeFlock &);
    // Only queue observations for the current active outdoor simulation frame.
    [[nodiscard]] bool needsStimuli(Vec2 player) const noexcept;
    void noticeActor(Vec2 position) noexcept;
    void noticeGunshot(Vec2 origin) noexcept;
    void noticeThrow(Vec2 previous, Vec2 current) noexcept;
    void advance(float seconds, Vec2 player, Rect viewport, bool observing = true) noexcept;
    [[nodiscard]] bool active() const noexcept { return count_ > 0; }
    [[nodiscard]] std::uint64_t id() const noexcept { return id_; }
    [[nodiscard]] Vec2 feedingPoint() const noexcept { return feedingPoint_; }
    [[nodiscard]] float groundRadius() const noexcept { return groundRadius_; }
    [[nodiscard]] std::span<const RaidUrbanBirdProjection> projections() const noexcept
    { return {projections_.data(), visibleCount_}; }

private:
    struct Bird
    {
        RaidUrbanBirdSpawn spawn;
        RaidUrbanBirdProjection pose;
        Pcg32 random{0};
        float duration{};
        unsigned pecksBeforeHop{};
        Vec2 from{}, to{}, velocity{};
        bool retired{};
    };

    std::array<Bird, 2> birds_{};
    std::array<RaidUrbanBirdProjection, 2> projections_{};
    std::size_t count_{}, visibleCount_{};
    std::uint64_t id_{};
    Vec2 feedingPoint_{};
    float groundRadius_{};
    std::optional<Vec2> threat_;
    Pcg32 revisitRandom_{0};
    std::uint64_t generation_{};
    float awaySeconds_{};
    bool revisitArmed_{};

    void populate() noexcept;
    void nextGroundAction(Bird &) noexcept;
    void takeFlight(Bird &, Vec2 threat) noexcept;
    void notice(Vec2, float radius) noexcept;
    void publish() noexcept;
};

// Static feeding sites are indexed once when an ordinary raid starts. Each
// bird keeps its own flock's scare, flight and return clock across camera cuts.
class RaidUrbanWildlifePopulation
{
public:
    [[nodiscard]] bool addFlock(const RaidUrbanWildlifeFlock &flock);
    [[nodiscard]] bool active() const noexcept { return !flocks_.empty(); }
    [[nodiscard]] bool needsStimuli(Vec2 player) const noexcept;
    void noticeActor(Vec2 position) noexcept;
    void noticeGunshot(Vec2 origin) noexcept;
    void noticeThrow(Vec2 previous, Vec2 current) noexcept;
    void advance(float seconds, Vec2 player, Rect viewport, bool observing) noexcept;
    [[nodiscard]] std::span<const RaidUrbanBirdProjection> projections() const noexcept
    { return {projections_.data(), publishedCount_}; }

private:
    std::vector<RaidUrbanWildlifeRuntime> flocks_;
    std::vector<std::size_t> sitesByX_;
    std::vector<RaidUrbanBirdProjection> projections_;
    std::size_t publishedCount_{};
    float largestGroundRadius_{};

    template<class Visitor>
    void forNearby(Vec2 minimum, Vec2 maximum, float radius, Visitor visit) noexcept;
};
