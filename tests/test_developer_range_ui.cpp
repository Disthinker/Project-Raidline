#include "app.h"
#include "developer_range_panel.h"
#include "developer_test_range.h"
#include "test_temp_directory.h"
#include "ui_app_persistence_wait.h"
#include <cstdlib>
#include <gtest/gtest.h>
#include <memory>

struct DeveloperRangeUiTestAccess {
    static void verifyPackagedStartup() {
        App app;
        ASSERT_TRUE(app.initialize("lighting-console-v6"));
        EXPECT_TRUE(app.lightingConsoleEnabled_);
        EXPECT_EQ(app.gameFlow_.state(), GameFlowState::MainMenu);
        app.shutdown();
    }
    static void lightingTrial(App &app, const std::filesystem::path &path) {
        app.gameFlow_.configurePersistence(path);
        app.lightingConsoleEnabled_ = true;
        app.windowHasInputFocus_ = true;
    }
    static float ambient(const App &app) { return app.lightingConsoleAmbient_; }
    static bool diagnostics(const App &app) { return app.lightingConsoleObservation_ && app.lightingConsoleBlockers_; }
    static UiItemExposure probe(App &app) {
        app.prepareRaidVisibilityV6({{0,0},{1280,720}});
        return app.raidVisibilityV6_.exposure(kDeveloperVisibilityProbe);
    }
    static void tapLamp(App &app) {
        SDL_Event e{};
        e.key.scancode = SDL_SCANCODE_U;
        for (const auto type : {SDL_EVENT_KEY_DOWN, SDL_EVENT_KEY_UP}) {
            e.type = type;
            e.key.down = type == SDL_EVENT_KEY_DOWN;
            ASSERT_TRUE(SDL_PushEvent(&e));
            app.processEvents();
            app.update(1.0F / 60.0F);
            app.input_.endFrame();
        }
    }
    static bool attachLightingRenderer(App &app, SDL_Renderer *renderer) {
        app.renderer_ = renderer;
        if (!app.uiTextRenderer_.initialize(renderer)) return false;
        app.uiTextRenderer_.setLanguage(UiLanguage::SimplifiedChinese);
        return app.loadTextures() && app.ensureIndoorObservationTargets();
    }
    static void snapshot(App &app, SDL_Surface *surface, const char *name) {
        if (!surface) return;
        app.render();
        const auto path = std::filesystem::path{std::getenv("RAIDLINE_LIGHTING_QA_DIR")} /
            (std::string{name} + "-" + std::to_string(surface->w) + ".bmp");
        EXPECT_TRUE(SDL_SaveBMP(surface, path.string().c_str()));
    }
    static void verifyProbeInLowOptic(App &app, SDL_Surface *surface, UiItemExposure ordinary) {
        const auto &world = app.gameSession_.world();
        const auto p = world.player().position();
        const float half = world.player().size()*0.5F;
        const Vec2 center{p.x+half,p.y+half};
        const auto aim = world.weaponAimWorldPosition();
        const auto optic = weaponOpticProjection(WeaponOpticMode::Low,center,
            world.raidSpaceWorldSize(),{1280,720},raidWorldToScreen(aim,app.raidWorldCameraOffset()));
        if (!surface) return;
        ASSERT_TRUE(app.renderWeaponOpticWorld(optic,false,aim));
        ASSERT_TRUE(SDL_RenderPresent(app.renderer_));
        const auto scoped = app.raidVisibilityV6_.exposure(kDeveloperVisibilityProbe);
        EXPECT_FLOAT_EQ(scoped.coverage,ordinary.coverage);
        EXPECT_FLOAT_EQ(scoped.sharpness,ordinary.sharpness);
        const auto pixel = optic.worldToScreen({kDeveloperVisibilityProbe.x-14,kDeveloperVisibilityProbe.y+9});
        Uint8 r{},g{},b{},a{};
        ASSERT_TRUE(SDL_ReadSurfacePixel(surface,static_cast<int>(pixel.x*surface->w/1280.0F),
            static_cast<int>(pixel.y*surface->h/720.0F),&r,&g,&b,&a));
        EXPECT_GT(int(g)-int(b),12);
    }
    static GameFlow &flow(App &app) { return app.gameFlow_; }
    static void enter(App &app) {
        app.windowHasInputFocus_ = true;
        app.developerWeaponPanelOpen_ = true;
        app.handleDeveloperPanelClick({680, 120});
    }
    static bool capture(const App &app) { return app.shouldCaptureWorldPointer(); }
    static bool open(const App &app) { return app.developerRangePanelOpen_; }
    static void events(App &app) {
        app.processEvents(); app.update(0); app.input_.endFrame();
        ASSERT_TRUE(raidline::test::waitForUiAppPersistence(app.gameSession_,
            [&] { return app.profileUiBusy() || bool(app.pendingInventoryBarrierAction_); },
            [&] { app.processEvents(); app.update(0); app.input_.endFrame(); }));
    }
    static bool renderer(App &app, SDL_Renderer *renderer) {
        app.renderer_ = renderer;
        return app.uiTextRenderer_.initialize(renderer);
    }
    static void paint(App &app, UiLanguage language) {
        app.uiTextRenderer_.setLanguage(language);
        app.renderDeveloperRangePanel();
    }
    static void detach(App &app) {
        app.raidVisibilityV6_.reset();
        app.uiTextRenderer_.shutdown();
        app.renderer_ = nullptr;
    }
};

namespace {
using Access = DeveloperRangeUiTestAccess;
void key(SDL_Scancode code) {
    SDL_Event event{};
    event.type = SDL_EVENT_KEY_DOWN;
    event.key.scancode = code;
    event.key.down = true;
    ASSERT_TRUE(SDL_PushEvent(&event));
    event.type = SDL_EVENT_KEY_UP;
    event.key.down = false;
    ASSERT_TRUE(SDL_PushEvent(&event));
}
class DeveloperRangeUiTest : public testing::Test {
protected:
    std::unique_ptr<App> app;
    SDL_Surface *surface{};
    SDL_Renderer *renderer{};
    void SetUp() override {
        ASSERT_TRUE(SDL_Init(SDL_INIT_EVENTS));
        app = std::make_unique<App>();
        ASSERT_TRUE(Access::flow(*app).startNewGame("range-ui-test"));
        Access::events(*app);
        Access::enter(*app);
        Access::events(*app);
        ASSERT_TRUE(Access::open(*app));
    }
    void TearDown() override {
        Access::detach(*app);
        SDL_DestroyRenderer(renderer);
        SDL_DestroySurface(surface);
        app.reset();
        SDL_Quit();
    }
    std::size_t brightPixels(SDL_Rect rect) {
        std::size_t count{};
        for (int y = rect.y; y < rect.y + rect.h; ++y)
            for (int x = rect.x; x < rect.x + rect.w; ++x) {
                Uint8 r{}, g{}, b{}, a{};
                if (SDL_ReadSurfacePixel(surface, x, y, &r, &g, &b, &a) && r > 150 && g > 150 && b > 150)
                    ++count;
            }
        return count;
    }
};
}

TEST_F(DeveloperRangeUiTest, ActualPanelTextContrastsWithBackgroundAndButtons)
{
    surface = SDL_CreateSurface(1280, 720, SDL_PIXELFORMAT_RGBA32);
    ASSERT_NE(surface, nullptr);
    renderer = SDL_CreateSoftwareRenderer(surface);
    ASSERT_NE(renderer, nullptr);
    ASSERT_TRUE(Access::renderer(*app, renderer));
    for (auto language : {UiLanguage::English, UiLanguage::SimplifiedChinese}) {
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
        ASSERT_TRUE(SDL_RenderClear(renderer));
        Access::paint(*app, language);
        ASSERT_TRUE(SDL_RenderPresent(renderer));
        EXPECT_GT(brightPixels({130, 55, 800, 20}), 30U);  // title
        EXPECT_GT(brightPixels({130, 118, 800, 20}), 30U); // selected weapon
        EXPECT_GT(brightPixels({138, 520, 280, 20}), 30U); // grant button
        EXPECT_GT(brightPixels({130, 560, 850, 20}), 30U); // feedback
    }
}

#ifndef NDEBUG
TEST(LightingConsoleUiTest, ColdMenuF8SwitchesScenesResetsDoorAndLeavesProfileEmpty)
{
    // Opt-in packaging probe runs with dummy video from an isolated copy of the candidate.
    if (std::getenv("RAIDLINE_VERIFY_LIGHTING_STARTUP")) {
        ASSERT_NO_FATAL_FAILURE(Access::verifyPackagedStartup());
    }
    ASSERT_TRUE(SDL_Init(SDL_INIT_EVENTS));
    struct SdlLifetime { ~SdlLifetime() { SDL_Quit(); } } sdl;
    raidline::test::TemporaryDirectory temp;
    temp.claim("raidline-lighting-ui-", "cold-menu");
    const auto profile = temp.path() / "test-profiles" / "lighting-console-v6";
    std::filesystem::create_directories(profile);

    const bool capture = std::getenv("RAIDLINE_LIGHTING_QA_DIR") != nullptr;
    for (int width : {1280, 1920}) {
        if (!capture && width != 1280) break;
        std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> surface{nullptr, SDL_DestroySurface};
        std::unique_ptr<SDL_Renderer, decltype(&SDL_DestroyRenderer)> renderer{nullptr, SDL_DestroyRenderer};
        auto app = std::make_unique<App>();
        if (capture) {
            surface.reset(SDL_CreateSurface(width, width * 9 / 16, SDL_PIXELFORMAT_RGBA32));
            ASSERT_TRUE(surface);
            renderer.reset(SDL_CreateSoftwareRenderer(surface.get()));
            ASSERT_TRUE(renderer);
            ASSERT_TRUE(SDL_SetRenderLogicalPresentation(renderer.get(), 1280, 720, SDL_LOGICAL_PRESENTATION_LETTERBOX));
            ASSERT_TRUE(Access::attachLightingRenderer(*app, renderer.get()));
        }
        auto f8 = [&] { key(SDL_SCANCODE_F8); Access::events(*app); };
        auto click = [&](LightingConsoleAction action) {
            const auto r = lightingConsoleButton(action);
            SDL_Event event{};
            event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
            event.button.button = SDL_BUTTON_LEFT;
            event.button.down = true;
            event.button.x = r.x + r.width / 2;
            event.button.y = r.y + r.height / 2;
            ASSERT_TRUE(SDL_PushEvent(&event));
            event.type = SDL_EVENT_MOUSE_BUTTON_UP;
            event.button.down = false;
            ASSERT_TRUE(SDL_PushEvent(&event));
            Access::events(*app);
        };
        f8();
        ASSERT_FALSE(Access::open(*app));
        Access::lightingTrial(*app, profile);
        f8();
        ASSERT_TRUE(Access::open(*app));
        Access::snapshot(*app, surface.get(), "presets");
        auto &flow = Access::flow(*app);
        for (auto preset : {DeveloperLightingPreset::Day, DeveloperLightingPreset::Night, DeveloperLightingPreset::DarkRoom}) {
            using Action = LightingConsoleAction;
            const bool day = preset == DeveloperLightingPreset::Day, night = preset == DeveloperLightingPreset::Night;
            click(day ? Action::Day : night ? Action::Night : Action::DarkRoom);
            ASSERT_EQ(flow.state(), GameFlowState::Raid);
            ASSERT_EQ(flow.gameSession().developerLightingPreset(), preset);
            ASSERT_FALSE(Access::open(*app));
            Access::snapshot(*app, surface.get(), day ? "day" : night ? "night" : "room");
            Access::tapLamp(*app);
            EXPECT_TRUE(flow.gameSession().activeWeaponLight().output);
            Access::snapshot(*app, surface.get(), day ? "day-lit" : night ? "night-lit" : "room-lit");
            f8();
            ASSERT_TRUE(Access::open(*app));
        }
        using Action = LightingConsoleAction;
        const float initialAmbient = Access::ambient(*app);
        click(Action::Brighten);
        EXPECT_GT(Access::ambient(*app), initialAmbient);
        click(Action::Observation);
        click(Action::Blockers);
        EXPECT_TRUE(Access::diagnostics(*app));
        EXPECT_TRUE(flow.gameSession().developerLightingDoorOpen());
        click(Action::Door);
        EXPECT_FALSE(flow.gameSession().developerLightingDoorOpen());
        click(Action::Close);
        ASSERT_FALSE(Access::open(*app));
        Access::snapshot(*app, surface.get(), "room-closed-diagnostics");
        f8();
        click(Action::Reset);
        EXPECT_TRUE(flow.gameSession().developerLightingDoorOpen());
        EXPECT_FLOAT_EQ(Access::ambient(*app), initialAmbient);
        if (!Access::open(*app)) f8();
        click(Action::Night);
        ASSERT_EQ(flow.gameSession().developerLightingPreset(),DeveloperLightingPreset::Night);
        GameplayInput aim;
        aim.aimWorldPosition = {645,640};
        flow.update(aim,0.016F);
        const auto off = Access::probe(*app);
        EXPECT_GT(off.coverage,0.14F);
        EXPECT_LT(off.coverage,0.19F);
        EXPECT_LT(off.sharpness,0.30F);
        Access::snapshot(*app,surface.get(),"night-probe-off");
        Access::tapLamp(*app);
        flow.update(aim,0.016F);
        const auto near = Access::probe(*app);
        aim.aimWorldPosition = {1245,640};
        flow.update(aim,0.016F);
        const auto far = Access::probe(*app);
        EXPECT_GT(far.coverage,near.coverage+0.30F);
        EXPECT_FLOAT_EQ(far.sharpness,1.0F);
        RecordProperty("probe_near_coverage",std::to_string(near.coverage));
        RecordProperty("probe_near_sharpness",std::to_string(near.sharpness));
        RecordProperty("probe_far_coverage",std::to_string(far.coverage));
        RecordProperty("probe_far_sharpness",std::to_string(far.sharpness));
        Access::snapshot(*app,surface.get(),"night-probe-far");
        Access::verifyProbeInLowOptic(*app,surface.get(),far);
        flow.update(aim,0.016F);
        EXPECT_FLOAT_EQ(Access::probe(*app).coverage,far.coverage);
        f8();
        Access::snapshot(*app,surface.get(),"night-probe-readout");
        click(Action::Door);
        EXPECT_FLOAT_EQ(Access::probe(*app).coverage,0.0F);
        click(Action::Close);
        Access::snapshot(*app,surface.get(),"night-probe-closed");
        f8();
        click(Action::Reset);
        aim.aimWorldPosition = {1245,640};
        aim.moveRight = true;
        float last = 0.0F;
        for (int step = 0; step < 35; ++step) {
            flow.update(aim,0.016F);
            const auto walking = Access::probe(*app);
            EXPECT_GE(walking.coverage,last);
            last = walking.coverage;
        }
        const auto walked = Access::probe(*app);
        EXPECT_GT(walked.coverage,off.coverage+0.22F);
        RecordProperty("probe_walked_coverage",std::to_string(walked.coverage));
        aim.moveRight = false;
        flow.update(aim,0.05F);
        EXPECT_FLOAT_EQ(Access::probe(*app).coverage,walked.coverage);
        if (!Access::open(*app)) f8();
        click(Action::Exit);
        EXPECT_EQ(flow.state(), GameFlowState::MainMenu);
        EXPECT_FALSE(flow.gameSession().developerLightingPreset());
        EXPECT_TRUE(std::filesystem::is_empty(profile));
        if (renderer) Access::detach(*app);
    }
}
#endif

TEST_F(DeveloperRangeUiTest, EntryEscapeAndF8UseTheSamePointerCapturePolicy)
{
    EXPECT_FALSE(Access::capture(*app));
    key(SDL_SCANCODE_ESCAPE);
    Access::events(*app);
    ASSERT_FALSE(Access::open(*app));
    EXPECT_TRUE(Access::capture(*app));
    key(SDL_SCANCODE_F8);
    Access::events(*app);
    ASSERT_TRUE(Access::open(*app));
    EXPECT_FALSE(Access::capture(*app));
    // Click the real close button while the pointer is available.
    SDL_Event event{};
    event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    event.button.button = SDL_BUTTON_LEFT;
    event.button.x = 950;
    event.button.y = 640;
    ASSERT_TRUE(SDL_PushEvent(&event));
    event.type = SDL_EVENT_MOUSE_BUTTON_UP;
    ASSERT_TRUE(SDL_PushEvent(&event));
    Access::events(*app);
    EXPECT_FALSE(Access::open(*app));
    EXPECT_TRUE(Access::capture(*app));
}
