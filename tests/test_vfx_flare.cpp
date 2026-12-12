#include "vfx_flare.h"

#include "raid_space_spatial_index.h"
#include "test_software_render_target.h"
#include "throwable_types.h"
#include <gtest/gtest.h>
#include <algorithm>
#include <array>
#include <vector>

namespace
{
TEST(VfxFlareTiming, RealDurationAndThreeDecreasingPulses)
{
    EXPECT_FLOAT_EQ(VfxFlare::power(0, 20), 0);
    EXPECT_GT(VfxFlare::power(.21, 20), 1.2F);
    EXPECT_NEAR(VfxFlare::power(10, 20), 1.F, .07F);
    for (double ttl : {8.16, 20.})
    {
        const float a = VfxFlare::power(ttl - 1.4, ttl), b = VfxFlare::power(ttl - .97, ttl);
        const float c = VfxFlare::power(ttl - .38, ttl);
        EXPECT_GT(a, b);
        EXPECT_GT(b, c);
        EXPECT_GT(c, .13F);
        EXPECT_LT(VfxFlare::power(ttl - .66, ttl), c);
        EXPECT_FLOAT_EQ(VfxFlare::power(ttl, ttl), 0.F);
    }
}

class VfxFlareTest : public testing::Test
{
  protected:
    SDL_Renderer *r{};
    SDL_Surface *surface{};
    VfxFlare flare;
    ThrownIlluminationSource source{
        {{60, 150}, {148, 150}, RaidSpaceDefinitionId{"raid_space.test.flare"}, {}, "flare-probe"}};
    static constexpr Vec2 extent{300, 210};
    const auto &geometry() const { return *open; }
    const std::optional<RaidSpaceBlockerIndex> open = RaidSpaceBlockerIndex::build(extent, {});
    static bool visible(Vec2) { return true; }
    void SetUp() override
    {
        ASSERT_TRUE(open);
        ASSERT_TRUE(source.landing.valid());
        ASSERT_TRUE(raidline::test::createSoftwareRenderTarget(surface, r, 300, 210));
    }
    void TearDown() override
    {
        flare.clear();
        raidline::test::destroySoftwareRenderTarget(surface, r);
    }
    std::vector<Uint8> frame(const RaidSpaceBlockerIndex &walls, const VfxFlare::Visible &show = visible)
    {
        SDL_SetRenderDrawColor(r, 0, 0, 0, 255);
        SDL_RenderClear(r);
        SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_ADD);
        flare.draw(r, walls, show);
        EXPECT_TRUE(SDL_FlushRenderer(r));
        SDL_BlendMode mode{};
        SDL_GetRenderDrawBlendMode(r, &mode);
        EXPECT_EQ(mode, SDL_BLENDMODE_ADD);
        std::vector<Uint8> red(300 * 210);
        for (int y = 0; y < 210; ++y)
            for (int x = 0; x < 300; ++x)
                red[y * 300 + x] = static_cast<Uint8 *>(surface->pixels)[y * surface->pitch + 4 * x];
        return red;
    }
};

TEST_F(VfxFlareTest, StableWhenPausedAndScopeDrawDoesNotAdvance)
{
    source.elapsed = 2;
    flare.sync(&source, 1.F / 60, 15, geometry());
    const auto initial = frame(geometry());
    EXPECT_GT(std::count(initial.begin(), initial.end(), Uint8{255}), 5);
    EXPECT_EQ(frame(geometry()), initial);
    flare.sync(&source, 0, -56, geometry());
    EXPECT_EQ(frame(geometry()), initial);
    const auto hidden = frame(geometry(), [](Vec2) { return false; });
    EXPECT_EQ(*std::max_element(hidden.begin(), hidden.end()), 0);
    source.elapsed += .19;
    flare.sync(&source, .19F, 15, geometry());
    EXPECT_NE(frame(geometry()), initial);
    flare.clear();
    EXPECT_FALSE(flare.active());
}

TEST_F(VfxFlareTest, FixedStepHasSameResultAtThirtyAndSixtyHz)
{
    std::vector<Uint8> reference;
    for (int hz : {30, 60})
    {
        flare.clear();
        for (int i = 0; i <= hz; ++i)
        {
            source.elapsed = double(i) / hz;
            flare.sync(&source, 1.F / hz, 0, geometry());
        }
        if (hz == 30)
            reference = frame(geometry());
        else
            EXPECT_EQ(frame(geometry()), reference);
    }
}

TEST_F(VfxFlareTest, BarriersHideSparksAndSmokeWhenDoorCloses)
{
    source.elapsed = 2.25;
    flare.sync(&source, 1.F / 60, 48, geometry());
    const std::array<BallisticBlocker, 1> wall{{{1, {{161, 0}, {5, 210}}}}};
    const auto shut = RaidSpaceBlockerIndex::build(extent, wall);
    ASSERT_TRUE(shut);
    const auto behind = [](const auto &pixels) {
        int count = 0;
        for (int y = 0; y < 210; ++y)
            for (int x = 166; x < 300; ++x)
                count += pixels[y * 300 + x] > 0;
        return count;
    };
    EXPECT_GT(behind(frame(geometry())), 10);
    EXPECT_EQ(behind(frame(*shut)), 0);
    EXPECT_GT(behind(frame(geometry())), 10);
}

TEST_F(VfxFlareTest, SourceChangeClearsHistoryAndOnlyExpiryLeavesSmoke)
{
    source.elapsed = 1.;
    flare.sync(&source, 1.F / 60, 0, geometry());
    EXPECT_GT(flare.counts().smoke, 0u);
    flare.sync(nullptr, 1.F / 60, 0, geometry());
    EXPECT_FALSE(flare.active());
    source.elapsed = 19.99;
    flare.sync(&source, 1.F / 60, 0, geometry());
    flare.sync(nullptr, 1.F / 60, 0, geometry());
    EXPECT_TRUE(flare.active());
    EXPECT_EQ(flare.counts().knots, 0u);
    EXPECT_GT(flare.counts().smoke, 0u);
    flare.sync(nullptr, 3.F, 0, geometry());
    EXPECT_FALSE(flare.active());
    source.elapsed = 7;
    flare.sync(&source, 1.F / 60, 0, geometry());
    source.landing.effectIdentity = "different";
    source.elapsed = 0;
    flare.sync(&source, 1.F / 60, 0, geometry());
    EXPECT_EQ(flare.counts().smoke, 0u);
    EXPECT_EQ(flare.counts().sparks, 0u);
}

TEST_F(VfxFlareTest, ReentryBoundedAndFlightHasNoBurningSource)
{
    const ThrownIlluminationFlight flight{source.landing, .15};
    SDL_SetRenderDrawColor(r, 0, 0, 0, 255);
    SDL_RenderClear(r);
    VfxFlare::drawFlight(r, flight, geometry(), visible);
    ASSERT_TRUE(SDL_FlushRenderer(r));
    int painted = 0;
    for (int y = 0; y < 210; ++y)
        for (int x = 0; x < 300; ++x)
            painted += static_cast<Uint8 *>(surface->pixels)[y * surface->pitch + 4 * x] > 0;
    EXPECT_GT(painted, 12);
    EXPECT_FALSE(flare.active());
    for (double t : {.17, .3, .48, 2.8, 15., 19.7})
    {
        source.elapsed = t;
        flare.sync(&source, 1.F / 60, 0, geometry());
        const auto counts = flare.counts();
        EXPECT_LE(counts.sparks, VfxFlare::kSparks);
        EXPECT_LE(counts.knots, VfxFlare::kKnots);
        EXPECT_LE(counts.smoke, VfxFlare::kSmoke);
    }
}
} // namespace
