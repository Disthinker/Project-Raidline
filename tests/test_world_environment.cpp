#include "app.h"
#include "frontier_scene_projection.h"
#include "test_software_render_target.h"

#include <algorithm>
#include <cstdint>
#include <gtest/gtest.h>
#include <memory>
#include <vector>

struct WorldEnvironmentTestAccess
{
    static GameFlow &flow(App &app) { return app.gameFlow_; }
    static const VfxWind &wind(const App &app) { return app.environmentWind_; }
    static void tick(App &app, float dt) { app.samplePlayerWeaponPose({}, dt); }
    static void clear(App &app) { app.clearRaidEnvironment(); }
    static void attach(App &app, SDL_Renderer *renderer)
    {
        app.renderer_ = renderer;
        ASSERT_TRUE(app.uiTextRenderer_.initialize(renderer));
    }
    static void detach(App &app)
    {
        app.uiTextRenderer_.shutdown();
        app.renderer_ = nullptr;
    }
    static void airOnly(App &app)
    {
        const Rect visible{{}, {1280, 720}};
        app.prepareRaidVisibilityV6(visible);
        app.drawRaidEnvironment(visible, true, true);
    }
    static void scene(App &app, WeaponOpticMode mode)
    {
        if (mode == WeaponOpticMode::None)
        {
            app.renderUnscopedRaidWorld();
            return;
        }
        const auto &world = app.gameSession_.world();
        const auto p = world.player().position();
        const float half = world.player().size() * .5F;
        const auto aim = world.weaponAimWorldPosition();
        const auto optic = weaponOpticProjection(mode, {p.x + half, p.y + half}, world.raidSpaceWorldSize(),
                                                {1280, 720}, raidWorldToScreen(aim, app.raidWorldCameraOffset()));
        ASSERT_TRUE(app.renderWeaponOpticWorld(optic, false, aim));
    }
};

namespace
{
using Access = WorldEnvironmentTestAccess;

class WorldEnvironmentTest : public testing::Test
{
protected:
    std::unique_ptr<App> app;
    SDL_Surface *surface{};
    SDL_Renderer *renderer{};
    GameFlow &flow() { return Access::flow(*app); }
    GameplayWorld &world() { return const_cast<GameplayWorld &>(flow().gameSession().world()); }

    void SetUp() override
    {
        ASSERT_TRUE(SDL_Init(SDL_INIT_EVENTS));
        app = std::make_unique<App>();
        ASSERT_TRUE(raidline::test::createSoftwareRenderTarget(surface, renderer, 1280, 720));
        ASSERT_NO_FATAL_FAILURE(Access::attach(*app, renderer));
        // No persistence directory or player files. Exercise the ordinary deployment.
        ASSERT_TRUE(flow().startNewGame("environment-b4"));
        ASSERT_TRUE(flow().deploy(kFreightCrateMapId));
        Access::tick(*app, 1.F / 60);
    }
    void TearDown() override
    {
        if (app) Access::detach(*app);
        app.reset();
        raidline::test::destroySoftwareRenderTarget(surface, renderer);
        SDL_Quit();
    }
    void position(Vec2 center)
    {
        const auto &player = world().player();
        const float half = player.size() * .5F;
        ASSERT_TRUE(const_cast<Player &>(player).setPosition({center.x - half, center.y - half}));
    }
    void enter(const RaidSpaceDefinitionId &id)
    {
        const auto &rooms = flow().gameSession().profile().pendingRaid->interiors;
        const auto room = std::ranges::find_if(rooms, [&](const auto &r) { return r.id == id; });
        ASSERT_NE(room, rooms.end());
        const auto door = room->exteriorEntrance;
        ASSERT_NO_FATAL_FAILURE(position({door.position.x + door.size.x / 2, door.position.y + door.size.y / 2}));
        GameplayInput input;
        input.interactJustPressed = true;
        flow().update(input, 0.F);
        ASSERT_EQ(world().activeRaidSpaceId(), id);
        Access::tick(*app, .02F);
    }
    void aim(Vec2 point)
    {
        GameplayInput input;
        input.aimWorldPosition = point;
        input.aimWorldBounds = Rect{{}, world().raidSpaceWorldSize()};
        world().update(input, 0.F);
        const auto previous = world().weaponAimWorldPosition();
        input.aimMotionDelta = Vec2{point.x - previous.x, point.y - previous.y};
        world().update(input, 0.F);
    }
    using Pixels = std::vector<std::uint32_t>;
    Pixels render(bool isolated, WeaponOpticMode mode = WeaponOpticMode::None)
    {
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
        EXPECT_TRUE(SDL_RenderClear(renderer));
        if (isolated) Access::airOnly(*app);
        else Access::scene(*app, mode);
        EXPECT_TRUE(SDL_RenderPresent(renderer));
        const auto *first = static_cast<const std::uint32_t *>(surface->pixels);
        return Pixels(first, first + surface->pitch / sizeof(*first) * surface->h);
    }
    int lit(const Pixels &image, int left, int right)
    {
        const auto black = SDL_MapSurfaceRGB(surface, 0, 0, 0);
        int count = 0;
        for (int y = 0; y < surface->h; ++y)
            for (int x = left; x < right; ++x)
                if (image[y * (surface->pitch / 4) + x] != black) ++count;
        return count;
    }
};

TEST_F(WorldEnvironmentTest, OrdinaryWindUsesOneSceneClockAndClearsOnInteriorEntry)
{
    const auto &wind = Access::wind(*app);
    ASSERT_GT(wind.count(), 0U);
    const auto count = wind.count();
    const auto first = wind.sample(0);
    Access::tick(*app, 0.F);
    EXPECT_EQ(wind.count(), count);
    EXPECT_FLOAT_EQ(wind.sample(0).ground.x, first.ground.x);
    EXPECT_FLOAT_EQ(wind.sample(0).ground.y, first.ground.y);
    ASSERT_NO_FATAL_FAILURE(enter(kRaidPickBoxOffice));
    EXPECT_EQ(wind.count(), 0U);
    ASSERT_NO_FATAL_FAILURE(position({130, 510}));
    aim({360, 510});
    const auto blank = render(true);
    EXPECT_EQ(lit(blank, 0, 960), 0);
    world().setWeaponLight(11, 12, 60, 600, 120);
    const auto litFrame = render(true);
    EXPECT_GT(lit(litFrame, 140, 470), 0);
    Access::tick(*app, 0.F);
    EXPECT_TRUE(render(true) == litFrame);
    world().setWeaponLight(0, 0, 0, 0, 0);
    EXPECT_TRUE(render(true) == blank);
}

TEST_F(WorldEnvironmentTest, FreightDoorRefreshesBlockersForSameStepAndBothLenses)
{
    ASSERT_NO_FATAL_FAILURE(enter(kFreightCrateSpaceId));
    ASSERT_NO_FATAL_FAILURE(position({640, 260}));
    aim({840, 260});
    world().setWeaponLight(11, 12, 60, 600, 120);
    const auto closed = render(true);
    EXPECT_GT(lit(closed, 640, 700), 0);
    EXPECT_EQ(lit(closed, 781, 1000), 0);
    // Commit the actual world geometry transition without advancing the air clock.
    ASSERT_TRUE(world().tryOpenFreightBreachDoor([] { return true; }));
    const auto open = render(true);
    EXPECT_GT(lit(open, 781, 910), 0);
    for (const auto mode : {WeaponOpticMode::None, WeaponOpticMode::Low, WeaponOpticMode::High})
    {
        SCOPED_TRACE(static_cast<int>(mode));
        const auto observed = render(false, mode);
        EXPECT_TRUE(render(true) == open);
        Access::clear(*app);
        EXPECT_TRUE(render(false, mode) != observed);
        Access::tick(*app, .02F);
        EXPECT_TRUE(render(true) == open);
    }
}
} // namespace
