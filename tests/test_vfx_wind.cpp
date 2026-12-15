#include "vfx_wind.h"
#include "raid_space_spatial_index.h"
#include "test_software_render_target.h"

#include <gtest/gtest.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <vector>

namespace
{
using Kind = VfxWind::Kind;
using Seed = VfxWind::Seed;
constexpr Rect frame{{0, 0}, {344, 232}};
constexpr float tick = 1.F / 60;
constexpr std::array group{Seed{Kind::Leaf, {90, 94}, 0}, Seed{Kind::Paper, {124, 128}, 0},
                           Seed{Kind::Bag, {112, 159}, 1}};
const auto street = *RaidSpaceBlockerIndex::build({1024, 512}, {});
const std::array divider{BallisticBlocker{7, {{202, 0}, {1, 512}}}};
const auto closed = *RaidSpaceBlockerIndex::build({1024, 512}, divider);

TEST(VfxWindTest, SharedUpstreamDriftThenPileAgainstOnePixelWallAndReleaseOnReversal)
{
    VfxWind open, corner;
    open.reset("street", group);
    corner.reset("street", group);
    bool lifted[3]{}, sawDust{};
    for (int i = 0; i < 360; ++i)
    {
        for (auto *fx : {&open, &corner})
            fx->advance("street", tick, 48, frame, fx == &open ? street : closed);
        ASSERT_EQ(corner.count(), group.size());
        ASSERT_EQ(open.count(), group.size());
        for (unsigned j = 0; j < group.size(); ++j)
        {
            const auto item = corner.sample(j);
            ASSERT_LT(item.ground.x, 202);
            if (i < 15)
            {
                EXPECT_FLOAT_EQ(item.ground.x, open.sample(j).ground.x);
                EXPECT_FLOAT_EQ(item.ground.y, open.sample(j).ground.y);
            }
            lifted[j] |= open.sample(j).height > .5F;
        }
        sawDust |= open.dustCount() != 0;
        EXPECT_LE(open.dustCount(), VfxWind::kDustLimit);
    }
    EXPECT_TRUE(sawDust);
    for (auto height : lifted)
        EXPECT_TRUE(height);
    for (unsigned j = 0; j < group.size(); ++j)
    {
        EXPECT_GT(open.sample(j).ground.x, 202);
        EXPECT_TRUE(corner.sample(j).caught);
    }
    for (int i = 0; i < 155; ++i)
        corner.advance("street", tick, 0, frame, closed);
    EXPECT_EQ(corner.dustCount(), 0U);
    for (unsigned j = 0; j < group.size(); ++j)
    {
        EXPECT_EQ(corner.sample(j).height, 0);
        EXPECT_TRUE(corner.sample(j).caught);
    }
    for (int i = 0; i < 85; ++i)
        corner.advance("street", tick, -48, frame, closed);
    for (unsigned j = 0; j < group.size(); ++j)
    {
        EXPECT_LT(corner.sample(j).ground.x, 180);
        EXPECT_FALSE(corner.sample(j).caught);
    }
}

TEST(VfxWindTest, OpeningTheBarrierReleasesTheSamePiecesWithoutAReversal)
{
    VfxWind wind;
    wind.reset("street", group);
    for (int i = 0; i < 300; ++i)
        wind.advance("street", tick, 48, frame, closed);
    ASSERT_TRUE(wind.sample(0).caught);
    for (int i = 0; i < 90; ++i)
        wind.advance("street", tick, 48, frame, street);
    ASSERT_EQ(wind.count(), group.size());
    for (unsigned j = 0; j < group.size(); ++j)
    {
        EXPECT_EQ(wind.sample(j).kind, group[j].kind);
        EXPECT_GT(wind.sample(j).ground.x, 202);
    }
}

TEST(VfxWindTest, CalmAndPausedAreDistinctAndStepSizeDoesNotChangeTheTrajectory)
{
    VfxWind a, b;
    a.reset("street", group);
    b.reset("street", group);
    for (int i = 0; i < 60; ++i)
    {
        a.advance("street", tick, 48, frame, street);
        b.advance("street", tick * .5F, 48, frame, street);
        b.advance("street", tick * .5F, 48, frame, street);
    }
    for (float invalid : {0.F, -1.F, std::numeric_limits<float>::quiet_NaN()})
        a.advance("street", invalid, -48, frame, street);
    for (unsigned j = 0; j < group.size(); ++j)
    {
        EXPECT_FLOAT_EQ(a.sample(j).ground.x, b.sample(j).ground.x);
        EXPECT_FLOAT_EQ(a.sample(j).height, b.sample(j).height);
    }
    const auto x = a.sample(0).ground.x;
    for (int i = 0; i < 150; ++i)
        a.advance("street", tick, 0, frame, street);
    EXPECT_GT(a.sample(0).ground.x, x);
    EXPECT_EQ(a.sample(0).height, 0);
    EXPECT_EQ(a.dustCount(), 0U);
    a.advance("room", 0, 48, frame, street);
    EXPECT_EQ(a.count(), 0U);
    EXPECT_EQ(a.dustCount(), 0U);
}

TEST(VfxWindTest, AutomaticPopulationIsBoundedAcrossLargeCameraChanges)
{
    const auto large = *RaidSpaceBlockerIndex::build({24000, 16000}, {});
    VfxWind wind;
    for (int i = 0; i < 40; ++i)
    {
        Rect view{{float(100 + i * 500), 100}, {1280, 720}};
        wind.advance("district", tick, 48, view, large);
        EXPECT_GT(wind.count(), 0U);
        EXPECT_LE(wind.count(), VfxWind::kLimit);
        EXPECT_LE(wind.dustCount(), VfxWind::kDustLimit);
    }
    wind.reset("street", std::vector<Seed>(100, group.front()));
    EXPECT_EQ(wind.count(), VfxWind::kLimit);
    wind.advance("", tick, 0, frame, street);
    EXPECT_EQ(wind.count(), 0U);
}

using Pixels = std::vector<Uint8>;
int lit(const Pixels &frameData, int fromX = 0, int toX = 344)
{
    int result = 0;
    for (int y = 0; y < 232; ++y)
        for (int x = fromX; x < toX; ++x)
        {
            const auto *p = frameData.data() + 4 * (y * 344 + x);
            if (p[0] || p[1] || p[2]) ++result;
        }
    return result;
}

class WindViewTest : public testing::Test
{
  protected:
    VfxWind wind;
    SDL_Renderer *r{};
    SDL_Surface *s{};
    void SetUp() override
    {
        ASSERT_TRUE(raidline::test::createSoftwareRenderTarget(s, r, 344, 232));
        ASSERT_EQ(s->pitch, 344 * 4);
        wind.reset("street", group);
    }
    void TearDown() override { raidline::test::destroySoftwareRenderTarget(s, r); }
    Pixels capture(float zoom, const RaidSpaceBlockerIndex &walls, Rect view = frame, bool show = true)
    {
        EXPECT_TRUE(SDL_SetRenderScale(r, zoom, zoom));
        EXPECT_TRUE(SDL_SetRenderDrawColor(r, 0, 0, 0, 255));
        EXPECT_TRUE(SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_NONE));
        EXPECT_TRUE(SDL_RenderClear(r));
        wind.draw(r, view, walls, [show](Vec2) { return show; });
        EXPECT_TRUE(SDL_RenderPresent(r));
        SDL_BlendMode mode{};
        EXPECT_TRUE(SDL_GetRenderDrawBlendMode(r, &mode));
        EXPECT_EQ(mode, SDL_BLENDMODE_NONE);
        const auto *a = static_cast<const Uint8 *>(s->pixels);
        return {a, a + s->pitch * 232};
    }
};

TEST_F(WindViewTest, ViewMaskThinWallScopeAndPauseUseOnePopulation)
{
    for (int i = 0; i < 94; ++i)
        wind.advance("street", tick, 48, frame, closed);
    const auto reference = capture(1, closed);
    for (float zoom : {1.F, .8F, .9F})
    {
        auto pixels = capture(zoom, closed);
        EXPECT_GT(lit(pixels), 0);
        EXPECT_EQ(lit(pixels, int(std::ceil(202 * zoom))), 0);
        EXPECT_EQ(lit(capture(zoom, closed, frame, false)), 0);
        EXPECT_EQ(lit(capture(zoom, closed, {{0, 0}, {185, 232}}), int(std::ceil(185 * zoom))), 0);
    }
    wind.advance("street", 0, -48, frame, street);
    EXPECT_EQ(capture(1, closed), reference);
    wind.clear();
    EXPECT_EQ(lit(capture(1, closed)), 0);
}

TEST_F(WindViewTest, ShutDoorMasksOldPixelsImmediatelyAndCannotPushDebrisThrough)
{
    const std::array onDoor{Seed{Kind::Bag, {202.5F, 101}, 1}};
    wind.reset("street", onDoor);
    EXPECT_GT(lit(capture(1, street)), 0);
    EXPECT_EQ(lit(capture(1, closed)), 0);
    wind.advance("street", tick, 48, frame, closed);
    EXPECT_EQ(wind.count(), 0U);
    EXPECT_EQ(lit(capture(1, street)), 0);
}
} // namespace
