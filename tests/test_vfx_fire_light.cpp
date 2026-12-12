#include "vfx_fire_light.h"

#include "raid_space_spatial_index.h"
#include "test_software_render_target.h"
#include "ui_raid_visibility_v6.h"
#include <gtest/gtest.h>
#include <array>
#include <vector>

namespace
{
constexpr Rect area{{0, 0}, {280, 180}};
constexpr Vec2 flame{100, 90};
class VfxFireLightTest : public testing::Test
{
  protected:
    SDL_Surface *surface{};
    SDL_Renderer *renderer{};
    const auto &walls(bool shut) const { return shut ? *closed : *open; }
    const std::array<BallisticBlocker, 3> wall{
        {{1, {{166, 0}, {9, 70}}}, {2, {{166, 110}, {9, 70}}}, {3, {{166, 70}, {9, 40}}}}};
    const std::optional<RaidSpaceBlockerIndex> open =
        RaidSpaceBlockerIndex::build(area.size, std::span<const BallisticBlocker>(wall).first(2));
    const std::optional<RaidSpaceBlockerIndex> closed = RaidSpaceBlockerIndex::build(area.size, wall);

    void SetUp() override
    {
        ASSERT_TRUE(open && closed);
        ASSERT_TRUE(raidline::test::createSoftwareRenderTarget(surface, renderer, 280, 180));
    }
    void TearDown() override { raidline::test::destroySoftwareRenderTarget(surface, renderer); }

    void paint(const VfxFireLight &light)
    {
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
        SDL_RenderClear(renderer);
        light.draw(renderer);
        SDL_BlendMode blend{};
        EXPECT_TRUE(SDL_GetRenderDrawBlendMode(renderer, &blend));
        EXPECT_EQ(blend, SDL_BLENDMODE_BLEND);
        ASSERT_TRUE(SDL_FlushRenderer(renderer));
    }

    int channel(int x, int y, int c = 0) const
    {
        return static_cast<Uint8 *>(surface->pixels)[surface->pitch * y + 4 * x + c];
    }
    int lightAcrossWall() const
    {
        int sum = 0;
        for (int y = 0; y < 180; ++y)
            for (int x = 175; x < 280; ++x)
                sum += channel(x, y);
        return sum;
    }
};

TEST_F(VfxFireLightTest, WhitePulseIsTenFramesWarmBarrelContinuesIntoFire)
{
    int initial = 0;
    for (int i : {0, 4, 9, 10})
    {
        VfxFireLight lights(area, .07F, *open, nullptr);
        lights.grenade(flame, i / 60.F);
        paint(lights);
        const int red = channel(110, 89);
        if (!i)
        {
            initial = red;
            EXPECT_GT(channel(110, 89, 2), 90);
        }
        else if (i < 10)
        {
            EXPECT_GT(red, 0);
            EXPECT_LT(red, initial);
        }
        else
            EXPECT_EQ(lights.size(), 0u);
    }
    struct Patch
    {
        Vec2 offset;
        float start, end, ignition, release, bias;
        int cycles, tile;
    };
    constexpr std::array<Patch, 1> patches{{{{3, 4}, .2F, 5.F, .68F, .84F, 0, 2, 1}}};
    for (float t : {0.F, .6F, 1.5F, 6.F})
    {
        VfxFireLight lights(area, .07F, *open, nullptr);
        lights.barrel(flame, t, patches);
        paint(lights);
        if (t < 5)
            EXPECT_GT(channel(110, 89), channel(110, 89, 2));
        else
            EXPECT_EQ(lights.size(), 0u);
    }
}

TEST_F(VfxFireLightTest, DoorChangesWithoutAdvancingClockAndWallFaceCatchesLight)
{
    for (bool shut : {false, true, false})
    {
        VfxFireLight lights(area, .07F, walls(shut), nullptr);
        lights.bottle(flame, 2, 4, 90);
        paint(lights);
        const int sum = lightAcrossWall();
        if (shut)
        {
            EXPECT_EQ(sum, 0);
            EXPECT_GT(channel(166, 90), channel(170, 90));
        }
        else
        {
            EXPECT_GT(channel(202, 90), 0);
            EXPECT_EQ(channel(202, 14), 0);
            EXPECT_GT(sum, 0);
        }
        paint(lights);
        EXPECT_EQ(lightAcrossWall(), sum);
    }
}

TEST_F(VfxFireLightTest, AdjacentSourcesCannotJumpWallAndOverlapsDoNotDouble)
{
    VfxFireLight lights(area, .07F, *closed, nullptr);
    lights.bottle({154, 84}, 2, 4, 90);
    paint(lights);
    EXPECT_EQ(lightAcrossWall(), 0);
    const int red = channel(146, 84);
    EXPECT_GT(red, 0);
    lights.bottle({154, 84}, 2, 4, 90);
    paint(lights);
    EXPECT_EQ(channel(146, 84), red);
    EXPECT_EQ(lightAcrossWall(), 0);
}

TEST_F(VfxFireLightTest, TangentDetonationCannotIlluminateTheFarSide)
{
    for (float x : {165.9F, 166.F})
    {
        VfxFireLight lights(area, .07F, *closed, nullptr);
        lights.grenade({x, 90}, 0);
        paint(lights);
        EXPECT_GT(channel(142, 90), 0);
        EXPECT_EQ(lightAcrossWall(), 0) << x;
    }
}

TEST_F(VfxFireLightTest, SameEmitterUsesCurrentObserverCoverage)
{
    UiRaidVisibilityV6 view;
    VfxFireLight lights(area, .07F, *open, &view);
    lights.bottle(flame, 2, 4, 90);
    int initial = 0;
    for (int i = 0; i < 3; ++i)
    {
        const Vec2 observer{i == 1 ? 960.F : 48.F, 90.F};
        const auto field = makeUiVisibilityField(observer, {1, 0}, .07F, 1, observer, 0, 0);
        view.prepare(field, *open, {}, .07F, area, 1, "raid_space.test.light");
        paint(lights);
        if (!i)
        {
            initial = channel(110, 90);
            EXPECT_GT(initial, 0);
        }
        else if (i == 1)
            EXPECT_EQ(channel(110, 90), 0);
        else
            EXPECT_EQ(channel(110, 90), initial);
    }
}

TEST_F(VfxFireLightTest, HiddenNeighbourDoesNotDimTheVisibleRoom)
{
    VfxFireLight lights(area, .07F, *closed, nullptr);
    lights.bottle({144, 90}, 1, 5, 90);
    paint(lights);
    const int before = channel(130, 90);
    EXPECT_GT(before, 0);
    lights.bottle({196, 90}, 1, 5, 90);
    lights.grenade({206, 90}, 0);
    paint(lights);
    EXPECT_EQ(channel(130, 90), before);
    EXPECT_GT(lightAcrossWall(), 0);
}

TEST_F(VfxFireLightTest, DayAttenuationVisibilityAndColdFrames)
{
    int night = 0;
    for (float ambient : {.07F, 1.F})
    {
        VfxFireLight lights(area, ambient, *open, nullptr);
        lights.bottle(flame, 1, 5, 90);
        paint(lights);
        if (ambient < .1F)
            night = channel(110, 90);
        else
            EXPECT_LT(channel(110, 90), night);
    }
    UiRaidVisibilityV6 hidden;
    VfxFireLight masked(area, 0, *open, &hidden);
    masked.grenade(flame, 0);
    paint(masked);
    EXPECT_EQ(channel(110, 90), 0);
    VfxFireLight cold(area, 0, *open, nullptr);
    cold.bottle(flame, 6, 0, 90);
    cold.bottle(flame, -.1F, 6, 90);
    cold.grenade({2000, 2000}, 0);
    EXPECT_EQ(cold.size(), 0u);
    for (int i = 0; i < 30; ++i)
        cold.grenade({float(i % 10) * 25 + 5, float(i / 10) * 40 + 14}, 0);
    EXPECT_EQ(cold.size(), VfxFireLight::kLimit);
}
} // namespace
