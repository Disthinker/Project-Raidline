#include "vfx_motes.h"

#include "raid_space_spatial_index.h"
#include "test_software_render_target.h"
#include <gtest/gtest.h>
#include <algorithm>
#include <array>
#include <limits>
#include <optional>
#include <vector>

namespace
{
constexpr int width = 344, height = 232;
constexpr Rect room{{}, {width, height}};
constexpr VfxMotes::Aperture opening{{85, 78.5F}, {150, 78.5F}, {.83F, 1}, 156, 1};
constexpr std::array door{opening};
constexpr VfxMotes::Lamp east{{172, 134}, {1, 0}, 110, 292};
constexpr VfxMotes::Lamp west{{172, 134}, {-1, 0}, 110, 292};
using Frame = std::vector<Uint8>;

int lit(const Frame &f, int left = 0, int right = width, int top = 0, int bottom = height, int floor = 0)
{
    int n = 0;
    for (int y = top; y < bottom; ++y)
        for (int x = left; x < right; ++x)
            n += f[y * width + x] > floor;
    return n;
}

class VfxMotesTest : public testing::Test
{
  protected:
    SDL_Surface *surface{};
    SDL_Renderer *renderer{};
    VfxMotes motes;
    std::optional<RaidSpaceBlockerIndex> walls = RaidSpaceBlockerIndex::build(room.size, {});

    void SetUp() override
    {
        ASSERT_TRUE(walls);
        ASSERT_TRUE(raidline::test::createSoftwareRenderTarget(surface, renderer, width, height));
        motes.advance("indoor.study", 0.F);
    }
    void TearDown() override { raidline::test::destroySoftwareRenderTarget(surface, renderer); }

    Frame capture(std::span<const VfxMotes::Aperture> apertures = {}, VfxMotes::Lamp lamp = {}, float zoom = 1,
                  VfxMotes::Visible visible = {}, Rect view = room)
    {
        EXPECT_TRUE(SDL_SetRenderScale(renderer, zoom, zoom));
        EXPECT_TRUE(SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255));
        EXPECT_TRUE(SDL_RenderClear(renderer));
        EXPECT_TRUE(SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_ADD));
        motes.draw(renderer, view, *walls, visible, apertures, lamp);
        EXPECT_TRUE(SDL_FlushRenderer(renderer));
        SDL_BlendMode mode{};
        EXPECT_TRUE(SDL_GetRenderDrawBlendMode(renderer, &mode));
        EXPECT_EQ(mode, SDL_BLENDMODE_ADD);
        float sx{}, sy{};
        EXPECT_TRUE(SDL_GetRenderScale(renderer, &sx, &sy));
        EXPECT_FLOAT_EQ(sx, zoom);
        EXPECT_FLOAT_EQ(sy, zoom);
        Frame f(width * height);
        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x)
                f[y * width + x] = static_cast<Uint8 *>(surface->pixels)[surface->pitch * y + 4 * x];
        return f;
    }
};

TEST_F(VfxMotesTest, NarrowGapOpensToFullShaftAndClosingCutsLightImmediately)
{
    auto gap = door;
    gap[0].end.x = gap[0].start.x + 10;
    const auto narrow = capture(gap);
    const auto full = capture(door);
    EXPECT_GT(lit(narrow), 100);
    EXPECT_GT(lit(full), 3 * lit(narrow));
    gap[0].power = 0;
    EXPECT_EQ(lit(capture(gap)), 0);
    EXPECT_EQ(lit(capture()), 0);
    EXPECT_EQ(capture(door), full);
}

TEST_F(VfxMotesTest, GeometryChangesCutBothShaftAndGlintsBeforeTheFarSide)
{
    const VfxMotes::Lamp down{{122, 81}, {0, 1}, 110, 292};
    const auto daylight = capture(door);
    const auto torch = capture({}, down);
    EXPECT_GT(lit(daylight, 0, width, 120), 0);
    EXPECT_GT(lit(torch, 0, width, 120), 0);
    const std::array<BallisticBlocker, 1> wall{{{1, {{0, 118}, {width, 1}}}}};
    walls = RaidSpaceBlockerIndex::build(room.size, wall);
    ASSERT_TRUE(walls);
    const auto interrupted = capture(door, down);
    EXPECT_GT(lit(interrupted, 0, width, 85, 112), 0);
    EXPECT_EQ(lit(interrupted, 0, width, 118), 0);
    walls = RaidSpaceBlockerIndex::build(room.size, {});
    ASSERT_TRUE(walls);
    EXPECT_EQ(capture({}, down), torch);
    EXPECT_EQ(capture(door), daylight);
}

TEST_F(VfxMotesTest, DistantGeometryPreservesPixelsAndLocalDividerStopsOnlyTheNearBeam)
{
    const auto both = capture(door, west);
    const std::array farWall{BallisticBlocker{1, {{327, 8}, {1, 201}}}};
    walls = RaidSpaceBlockerIndex::build(room.size, farWall);
    ASSERT_TRUE(walls);
    EXPECT_EQ(capture(door, west), both);
    EXPECT_EQ(lit(capture(door, west, 1, [](Vec2) { return false; })), 0);
    const auto sunlight = capture(door);
    const std::array divider{farWall[0], BallisticBlocker{2, {{59, 0}, {1, height}}}};
    walls = RaidSpaceBlockerIndex::build(room.size, divider);
    ASSERT_TRUE(walls);
    EXPECT_GT(lit(both, 0, 59), 0);
    EXPECT_EQ(lit(capture(door, west), 0, 59), 0);
    EXPECT_EQ(capture(door), sunlight);
}

TEST_F(VfxMotesTest, TorchSweepChangesIlluminationWithoutSeedingOrAdvancingTheDust)
{
    const auto first = capture({}, east);
    EXPECT_GT(lit(first, 172, width, 0, height, 40), 0);
    EXPECT_EQ(lit(first, 0, 171), 0);
    EXPECT_EQ(lit(capture()), 0);
    const auto reverse = capture({}, west);
    EXPECT_GT(lit(reverse, 0, 172, 0, height, 40), 0);
    EXPECT_EQ(lit(reverse, 174), 0);
    EXPECT_EQ(capture({}, east), first);
    motes.advance("indoor.study", .6F);
    EXPECT_NE(capture({}, east), first);
}

TEST_F(VfxMotesTest, ScopeAndPartialViewsRespectMasksAndDoNotConsumeState)
{
    const auto first = capture(door, east);
    for (float zoom : {1.F, .8F, .9F})
    {
        EXPECT_GT(lit(capture({}, east, zoom), 0, width, 0, height, 40), 0);
        EXPECT_EQ(lit(capture(door, east, zoom, [](Vec2) { return false; })), 0);
        const auto left = capture(door, east, zoom, [](Vec2 p) { return p.x < 170; }, {{0, 0}, {210, 136}});
        EXPECT_GT(lit(left), 0);
        EXPECT_EQ(lit(left, int(170 * zoom) + 1), 0);
        EXPECT_EQ(lit(left, 0, width, int(136 * zoom) + 1), 0);
    }
    motes.advance("indoor.study", 0);
    EXPECT_EQ(capture(door, east), first);
}

TEST_F(VfxMotesTest, ClockIsIndependentOfFrameRateAndChangingSpaceClearsThePopulation)
{
    for (int i = 0; i < 60; ++i)
        motes.advance("indoor.study", 1.F / 60);
    const auto previous = capture(door, west);
    motes.advance("indoor.store", 0);
    EXPECT_NE(capture(door, west), previous);
    motes.advance("indoor.study", 1);
    EXPECT_EQ(capture(door, west), previous);
    motes.clear();
    EXPECT_EQ(lit(capture(door, west)), 0);
    motes.advance("", 1);
    EXPECT_EQ(lit(capture(door)), 0);
}

TEST_F(VfxMotesTest, RejectsInvalidInputAndBoundsTheActiveSourceList)
{
    auto bad = door;
    bad[0].power = std::numeric_limits<float>::quiet_NaN();
    auto lamp = east;
    lamp.direction = {};
    EXPECT_EQ(lit(capture(bad, lamp)), 0);
    std::array<VfxMotes::Aperture, VfxMotes::kMaxOpenings + 1> many{};
    many.fill(opening);
    const auto reference = capture(many);
    many.back().start = {8, 30};
    many.back().end = {40, 30};
    EXPECT_EQ(capture(many), reference);
    motes.advance("indoor.study", std::numeric_limits<float>::infinity());
    EXPECT_EQ(capture(many), reference);
}
} // namespace
