#include <gtest/gtest.h>

#include "raid_urban_wildlife_runtime.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace
{
constexpr Vec2 site{500.0F, 500.0F}, spectator{810.0F, 550.0F};
constexpr Rect localView{{0, 0}, {1000, 800}}, distantView{{2100, 100}, {1000, 800}};
constexpr Vec2 distant{2450, 500}, approaching{1850, 500};
constexpr Rect approachingView{{1500, 100}, {1000, 800}};

RaidUrbanWildlifeFlock flock(std::uint64_t seed = 7001)
{
    return {seed, site, {{1001, RaidUrbanBirdSpecies::Crow, {475, 503}, false},
                         {1002, RaidUrbanBirdSpecies::Sparrow, {520, 490}, true}}};
}

void frightenAndRetire(RaidUrbanWildlifeRuntime &runtime)
{
    runtime.noticeGunshot({350, 500});
    runtime.advance(4.0F, spectator, localView);
    ASSERT_TRUE(runtime.projections().empty());
}

std::uint64_t revisitSeed(bool succeeds)
{
    for (std::uint64_t seed = 1; ; ++seed)
    {
        Pcg32 random{seed, 0x72657669736974ULL};
        if ((random.bounded(3U) == 0U) == succeeds) return seed;
    }
}
}

TEST(RaidUrbanWildlifeRuntimeTest, InvalidSitesCannotReplaceLiveBirds)
{
    RaidUrbanWildlifeRuntime runtime;
    ASSERT_TRUE(runtime.configure(flock()));
    auto invalid = flock();
    invalid.birds.push_back(invalid.birds.front());
    EXPECT_FALSE(runtime.configure(invalid));
    invalid = flock();
    invalid.birds[1].id = invalid.birds[0].id;
    EXPECT_FALSE(runtime.configure(invalid));
    invalid = flock();
    invalid.feedingPoint.x = std::numeric_limits<float>::infinity();
    EXPECT_FALSE(runtime.configure(invalid));
    ASSERT_EQ(runtime.projections().size(), 2U);
    EXPECT_EQ(runtime.projections()[1].id, 1002U);
}

TEST(RaidUrbanWildlifeRuntimeTest, IndividualsPeckLookBothWaysAndHopAroundTheFeedingPoint)
{
    RaidUrbanWildlifeRuntime runtime;
    ASSERT_TRUE(runtime.configure(flock()));
    bool left{}, right{}, peckAfterAlert{}, hopWithMotion{}, independent{};
    auto prev = runtime.projections()[0];
    for (int i = 0; i < 1800; ++i)
    {
        runtime.advance(0.025F, spectator, localView);
        ASSERT_EQ(runtime.projections().size(), 2U);
        const auto bird = runtime.projections()[0];
        ASSERT_TRUE(bird.grounded);
        if (bird.state == RaidUrbanBirdState::Alert) (bird.facingLeft ? left : right) = true;
        peckAfterAlert |= prev.state == RaidUrbanBirdState::Alert && bird.state == RaidUrbanBirdState::Pecking;
        hopWithMotion |= bird.state == RaidUrbanBirdState::Hop &&
            (bird.position.x != prev.position.x || bird.position.y != prev.position.y);
        independent |= bird.state != runtime.projections()[1].state;
        EXPECT_LT(std::hypot(bird.position.x - site.x, bird.position.y - site.y), 40.0F);
        prev = bird;
    }
    EXPECT_TRUE(left && right);
    EXPECT_TRUE(peckAfterAlert && hopWithMotion);
    EXPECT_TRUE(independent);
}

TEST(RaidUrbanWildlifeRuntimeTest, ScaredBirdsContinuePastOldWorldEdgeUntilOutsideTheMovingView)
{
    RaidUrbanWildlifeRuntime runtime;
    ASSERT_TRUE(runtime.configure(flock()));
    runtime.advance(0.05F, {400, 500}, localView);
    for (auto &bird : runtime.projections()) EXPECT_EQ(bird.state, RaidUrbanBirdState::Takeoff);
    for (int i = 0; i < 35; ++i)
    {
        Rect following{{static_cast<float>(i * 19), 0}, {1500, 900}};
        runtime.noticeGunshot({900, 500});
        runtime.advance(0.05F, spectator, following);
        ASSERT_EQ(runtime.projections().size(), 2U);
    }
    for (auto &bird : runtime.projections())
    {
        EXPECT_EQ(bird.state, RaidUrbanBirdState::Flight);
        EXPECT_GT(bird.position.x, 1000.0F);
        EXPECT_FALSE(bird.facingLeft);
    }
    runtime.advance(4.0F, spectator, localView);
    EXPECT_TRUE(runtime.projections().empty());
    runtime.advance(80.0F, spectator, localView);
    EXPECT_TRUE(runtime.projections().empty());
}

TEST(RaidUrbanWildlifeRuntimeTest, CrossingThrowOrNearbyShotScaresWholeFlockOnce)
{
    for (bool shot : {false, true})
    {
        RaidUrbanWildlifeRuntime runtime;
        ASSERT_TRUE(runtime.configure(flock()));
        runtime.noticeThrow({0, 800}, {1000, 800});
        runtime.noticeGunshot({1120, 500});
        runtime.advance(0.1F, spectator, localView);
        EXPECT_TRUE(runtime.projections().front().grounded);
        if (shot) runtime.noticeGunshot({100, 490});
        else runtime.noticeThrow({200, 525}, {850, 525});
        runtime.advance(0.02F, spectator, localView);
        for (const auto &bird : runtime.projections())
            EXPECT_EQ(bird.state, RaidUrbanBirdState::Takeoff);
        runtime.noticeGunshot({500, 500});
        runtime.advance(0.09F, spectator, localView);
        EXPECT_NEAR(runtime.projections()[0].stateSeconds, 0.11F, 0.0001F);
    }
}

TEST(RaidUrbanWildlifeRuntimeTest, AwayTimeMustBeContinuousAndRevisitPopulatesNewIndividualsOffscreen)
{
    RaidUrbanWildlifeRuntime runtime;
    ASSERT_TRUE(runtime.configure(flock(revisitSeed(true))));
    frightenAndRetire(runtime);
    runtime.advance(59.0F, distant, distantView);
    runtime.advance(0.1F, approaching, approachingView);
    runtime.advance(59.0F, distant, distantView);
    runtime.advance(80.0F, distant, distantView, false);
    runtime.advance(0.1F, approaching, approachingView);
    EXPECT_TRUE(runtime.projections().empty());
    runtime.advance(61.0F, distant, distantView);
    EXPECT_TRUE(runtime.projections().empty());
    runtime.advance(0.1F, approaching, approachingView);
    ASSERT_EQ(runtime.projections().size(), 2U);
    EXPECT_NE(runtime.projections()[0].id, 1001U);
    EXPECT_NE(runtime.projections()[1].id, 1002U);
    EXPECT_TRUE(runtime.projections()[0].grounded);
}

TEST(RaidUrbanWildlifeRuntimeTest, FailedOrAlreadyVisibleRevisitCannotRerollByCampingOrPanning)
{
    for (bool visible : {false, true})
    {
        RaidUrbanWildlifeRuntime runtime;
        ASSERT_TRUE(runtime.configure(flock(revisitSeed(visible))));
        frightenAndRetire(runtime);
        runtime.advance(60.0F, distant, distantView);
        runtime.advance(0.1F, approaching, visible ? localView : approachingView);
        for (int i = 0; i < 600; ++i)
            runtime.advance(0.25F, approaching, i % 2 ? approachingView : localView);
        EXPECT_TRUE(runtime.projections().empty());
    }
}

TEST(RaidUrbanWildlifeRuntimeTest, MenuOrInactiveSpaceDiscardsEventsAndFreezesBirds)
{
    RaidUrbanWildlifeRuntime runtime;
    ASSERT_TRUE(runtime.configure(flock()));
    runtime.noticeGunshot(site);
    runtime.advance(10.0F, site, localView, false);
    runtime.advance(0.1F, spectator, localView);
    ASSERT_EQ(runtime.projections().size(), 2U);
    for (auto &bird : runtime.projections())
    {
        EXPECT_EQ(bird.state, RaidUrbanBirdState::Pecking);
        EXPECT_FLOAT_EQ(bird.stateSeconds, 0.1F);
    }
}


TEST(RaidUrbanWildlifeRuntimeTest, SeparateSitesFreezeDistantPosesAndReactOnlyToLocalStimuli)
{
    RaidUrbanWildlifePopulation birds;
    const RaidUrbanWildlifeFlock eastern{401, {3420, 470},
        {{1800, RaidUrbanBirdSpecies::Sparrow, {3410, 478}, true}}};
    ASSERT_TRUE(birds.addFlock(eastern));  // Deliberately not sorted by world X.
    ASSERT_TRUE(birds.addFlock(flock()));
    EXPECT_FALSE(birds.addFlock(eastern));
    ASSERT_EQ(birds.projections().size(), 3U);

    birds.advance(0.12F, spectator, localView, true);
    EXPECT_EQ(birds.projections()[0].flockId, 401U);
    EXPECT_FLOAT_EQ(birds.projections()[0].stateSeconds, 0.0F);
    EXPECT_FLOAT_EQ(birds.projections()[1].stateSeconds, 0.12F);
    EXPECT_EQ(birds.projections()[1].flockId, 7001U);
    const Rect scope{{3100, 200}, {650, 540}};
    birds.advance(0.10F, spectator, scope, true);
    EXPECT_FLOAT_EQ(birds.projections()[0].stateSeconds, 0.10F);
    EXPECT_FLOAT_EQ(birds.projections()[1].stateSeconds, 0.12F);

    birds.noticeGunshot({700, 500});
    birds.advance(0.1F, spectator, localView, true);
    EXPECT_TRUE(birds.projections()[0].grounded);
    EXPECT_FALSE(birds.projections()[1].grounded);
    EXPECT_FALSE(birds.projections()[2].grounded);

    birds.advance(5.0F, spectator, localView, true);
    ASSERT_EQ(birds.projections().size(), 1U);
    EXPECT_EQ(birds.projections().front().flockId, eastern.id);
    // An actual swept projectile can frighten the offscreen flock without a
    // camera cut waking up or resetting the departed western flock.
    birds.noticeThrow({3000, 478}, {3600, 478});
    birds.advance(1.0F, spectator, localView, true);
    EXPECT_TRUE(birds.projections().empty());
}

TEST(RaidUrbanWildlifeRuntimeTest, SiteRepopulationStaysIndependentAfterWorldCopy)
{
    RaidUrbanWildlifePopulation birds;
    const auto western = flock(revisitSeed(true));
    ASSERT_TRUE(birds.addFlock(western));
    ASSERT_TRUE(birds.addFlock({9401, {4500, 3500},
        {{9402, RaidUrbanBirdSpecies::Crow, {4500, 3500}, true}}}));
    birds.noticeGunshot(site);
    birds.advance(5.0F, spectator, localView, true);
    ASSERT_EQ(birds.projections().size(), 1U);

    auto copy = birds;
    copy.advance(61.0F, distant, distantView, true);
    copy.advance(0.1F, approaching, approachingView, true);
    ASSERT_EQ(copy.projections().size(), 3U);
    EXPECT_EQ(copy.projections()[0].flockId, western.id);
    EXPECT_NE(copy.projections()[0].id, western.birds.front().id);
    EXPECT_EQ(copy.projections().back().id, 9402U);
    EXPECT_TRUE(copy.projections().back().grounded);
    ASSERT_EQ(birds.projections().size(), 1U);
    EXPECT_EQ(birds.projections().front().id, 9402U);
}
