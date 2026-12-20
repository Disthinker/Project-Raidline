#include "app.h"
#include "developer_range_panel.h"
#include "developer_test_range.h"
#include "test_temp_directory.h"
#include "ui_app_persistence_wait.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <gtest/gtest.h>
#include <memory>
#include <string>
#include <utility>
#include <vector>

struct DeveloperRangeUiTestAccess {
    static void primeDamageAndPose(App &app) {
        app.playerDamageFeedbackRemaining_ = .28F;
        app.lastIncomingDamageReducedByArmor_ = true;
        AuthoredWeaponPoseInput idle;
        idle.active = {71, AuthoredGunKind::Rifle};
        app.playerWeaponPose_.update(idle, .6F);
        ASSERT_EQ(app.playerWeaponPose_.frame().bodyIndex, 2U);
    }
    static void expectFeedback(const App &app, bool retained) {
        EXPECT_FLOAT_EQ(app.playerDamageFeedbackRemaining_, retained ? .28F : 0.F);
        EXPECT_EQ(app.lastIncomingDamageReducedByArmor_, retained);
        EXPECT_EQ(app.playerWeaponPose_.frame().bodyIndex, retained ? 2U : 0U);
    }
    static void menu(App &app, MainMenuCommand command) {
        app.handleMainMenuCommand(command);
    }
    static TownSupplyWeather &weather(App &app) { return app.townSupplyWeather_; }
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
#ifndef NDEBUG
    static void frames(App &app, int count) {
        for (int i = 0; i < count; ++i) {
            app.processEvents();
            app.update(1.F / 60.F);
            app.input_.endFrame();
        }
    }
    static bool ignitionMenu(const App &app) { return app.lightingIgnitionMenu_; }
    static const VfxFlare &flare(const App &app) { return app.flare_; }
    static void saveB2Frame(App &app, SDL_Surface *surface, const std::string &name, bool rendered = false) {
        if (const auto *dir = std::getenv("RAIDLINE_B2_REVIEW_DIR")) {
            if (!rendered) app.render();
            const auto path = std::filesystem::path{dir} / (name + ".bmp");
            std::filesystem::create_directories(path.parent_path());
            EXPECT_TRUE(SDL_SaveBMP(surface, path.string().c_str())) << SDL_GetError();
        }
    }
    static void lightViews(App &app, SDL_Surface *surface, const std::string &name) {
        const auto &world = app.gameSession_.world();
        const auto aim = world.weaponAimWorldPosition();
        const auto screen = raidWorldToScreen(aim, app.raidWorldCameraOffset());
        const auto before = app.flare_.counts();
        app.render();
        saveB2Frame(app, surface, name + "_ordinary", true);
        for (auto mode : {WeaponOpticMode::Low, WeaponOpticMode::High}) {
            const auto view = weaponOpticProjection(mode, world.raidObservation().observer,
                world.raidSpaceWorldSize(), {1280, 720}, screen);
            ASSERT_TRUE(app.renderWeaponOpticWorld(view, false, aim));
            ASSERT_TRUE(SDL_RenderPresent(app.renderer_));
            saveB2Frame(app, surface, name + (mode == WeaponOpticMode::Low ? "_low" : "_high"), true);
        }
        EXPECT_EQ(app.flare_.counts().smoke, before.smoke);
        EXPECT_EQ(app.flare_.counts().sparks, before.sparks);
        EXPECT_EQ(app.flare_.counts().knots, before.knots);
    }
    // Use a black receiver in world coordinates. The real terrain pass includes
    // ambient, flame / flare lighting and the visibility veil but no bright sprites.
    static std::array<int, 3> lightProbe(App &app, SDL_Surface *surface, const std::string &name = {}) {
        auto *r = app.renderer_;
        EXPECT_TRUE(SDL_SetRenderTarget(r, nullptr));
        EXPECT_TRUE(SDL_SetRenderScale(r, 1.F, 1.F));
        EXPECT_TRUE(SDL_SetRenderViewport(r, nullptr));
        EXPECT_TRUE(SDL_SetRenderClipRect(r, nullptr));
        EXPECT_TRUE(SDL_SetRenderDrawColor(r, 0, 0, 0, 255));
        EXPECT_TRUE(SDL_RenderClear(r));
        EXPECT_TRUE(SDL_FlushRenderer(r));
        const auto start = std::chrono::steady_clock::now();
        app.renderRaidTerrainLighting({{0, 0}, {1280, 720}});
        EXPECT_TRUE(SDL_FlushRenderer(r));
        const auto elapsed = std::chrono::steady_clock::now() - start;
        const auto band = [&](int x0, int x1) {
            int red = 0;
            for (int y = 635; y < 646; ++y)
                for (int x = x0; x < x1; ++x) {
                    Uint8 rr{}, g{}, b{}, a{};
                    EXPECT_TRUE(SDL_ReadSurfacePixel(surface, x, y, &rr, &g, &b, &a));
                    red += rr;
                }
            return red;
        };
        const std::array levels{band(780, 800), band(865, 868), band(886, 906)};
        if (!name.empty()) {
            testing::Test::RecordProperty(name + "_terrain_software_us",
                int(std::chrono::duration_cast<std::chrono::microseconds>(elapsed).count()));
            testing::Test::RecordProperty(name + "_near", levels[0]);
            testing::Test::RecordProperty(name + "_door", levels[1]);
            testing::Test::RecordProperty(name + "_far", levels[2]);
        }
        return levels;
    }
    static void expectEffects(const App &app, unsigned ignition, unsigned smoke, unsigned groundFire) {
        EXPECT_EQ(app.ignition_.activeCount(), ignition);
        EXPECT_EQ(app.explosionSmoke_.activeCount(), smoke);
        EXPECT_EQ(app.hybridGroundFire_.activeCount(), groundFire);
    }
    static void saveReviewFrame(App &app, SDL_Surface *surface, const std::string &name, bool rendered = false) {
        if (const auto *dir = std::getenv("RAIDLINE_B1_REVIEW_DIR")) {
            if (!rendered) app.render();
            const auto path = std::filesystem::path{dir} / (name + ".bmp");
            std::filesystem::create_directories(path.parent_path());
            EXPECT_TRUE(SDL_SaveBMP(surface, path.string().c_str())) << SDL_GetError();
        }
    }
    // Compare the final screen with and without the flame sprites, without
    // changing fire coverage, illumination, camera or the simulation clock.
    static std::vector<int> doorSignal(App &app, SDL_Surface *surface, WeaponOpticMode mode,
                                       const std::string &label, int &upper, int &lower) {
        const auto &world = app.gameSession_.world();
        const auto eye = world.raidObservation().observer;
        const auto aim = world.weaponAimWorldPosition();
        const auto view = weaponOpticProjection(mode, eye, world.raidSpaceWorldSize(),
            {1280, 720}, raidWorldToScreen(aim, app.raidWorldCameraOffset()));
        const auto render = [&] {
            if (mode == WeaponOpticMode::None) app.render();
            else {
                ASSERT_TRUE(app.renderWeaponOpticWorld(view, false, aim));
                ASSERT_TRUE(SDL_RenderPresent(app.renderer_));
            }
        };
        const auto sample = [&] {
            std::vector<int> values;
            for (int y = 560; y < 720; ++y) {
                for (int x = 875; x <= 910; ++x) {
                    const auto p = view.worldToScreen({x + .5F, y + .5F});
                    Uint8 r{}, g{}, b{}, a{};
                    EXPECT_TRUE(SDL_ReadSurfacePixel(surface, int(p.x), int(p.y), &r, &g, &b, &a));
                    values.push_back((r << 16) | (g << 8) | b);
                }
            }
            return values;
        };
        HybridGroundFire hidden;
        std::swap(hidden, app.hybridGroundFire_);
        render();
        const auto background = sample();
        std::swap(hidden, app.hybridGroundFire_);
        render();
        auto signal = sample();
        if (const auto *dir = std::getenv("RAIDLINE_B11_REVIEW_DIR")) {
            const auto path = std::filesystem::path{dir} / (label + ".bmp");
            std::filesystem::create_directories(path.parent_path());
            EXPECT_TRUE(SDL_SaveBMP(surface, path.string().c_str())) << SDL_GetError();
        }
        upper = lower = 0;
        for (std::size_t i = 0; i < signal.size(); ++i) {
            signal[i] -= background[i];
            if (!signal[i]) continue;
            const int y = 560 + int(i / 36);
            if (y < 621) ++upper;
            if (y >= 661) ++lower;
        }
        testing::Test::RecordProperty(label + "_upper", upper);
        testing::Test::RecordProperty(label + "_lower", lower);
        return signal;
    }
    static void verifyEffectViews(App &app, SDL_Surface *surface, Vec2 origin, const std::string &label) {
        // Sample the projected contact area, well away from the HUD. A successful
        // effect update alone would not catch a missing draw in either view.
        const auto inspect = [&](Vec2 pixel, const char *view) {
            const std::string name = label + view;
            saveReviewFrame(app, surface, name, true);
            unsigned warm{};
            for (int y = -55; y < 15; ++y)
                for (int x = -32; x < 32; ++x) {
                    Uint8 r{}, g{}, b{}, a{};
                    if (SDL_ReadSurfacePixel(surface, int(pixel.x) + x, int(pixel.y) + y, &r, &g, &b, &a)
                        && r > 150 && r > g + 20 && g > b + 10) ++warm;
                }
            testing::Test::RecordProperty(name, static_cast<int>(warm));
            EXPECT_GT(warm, 5U) << name;
        };
        const auto &world = app.gameSession_.world();
        const auto p = world.player().position();
        const float half = world.player().size() * .5F;
        const auto camera = app.raidWorldCameraOffset();
        const auto aim = world.weaponAimWorldPosition();
        const auto optic = weaponOpticProjection(WeaponOpticMode::Low, {p.x + half, p.y + half},
            world.raidSpaceWorldSize(), {1280, 720}, raidWorldToScreen(aim, camera));
        app.render();
        inspect(raidWorldToScreen(origin, camera), "_ordinary");
        ASSERT_TRUE(app.renderWeaponOpticWorld(optic, false, aim));
        ASSERT_TRUE(SDL_RenderPresent(app.renderer_));
        inspect(optic.worldToScreen(origin), "_optic");
    }
#endif
    static bool renderer(App &app, SDL_Renderer *renderer) {
        app.renderer_ = renderer;
        return app.uiTextRenderer_.initialize(renderer);
    }
    static void paint(App &app, UiLanguage language) {
        app.uiTextRenderer_.setLanguage(language);
        app.renderDeveloperRangePanel();
    }
    static void detach(App &app) {
        app.releaseRenderResources();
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

TEST(AppProfileLifecycleTest, ReloadAndNewGameReanchorShopWeatherAtTheSameSurveyMinute)
{
    raidline::test::TemporaryDirectory temp;
    temp.claim("raidline-profile-weather-", "same-minute");
    auto app = std::make_unique<App>();
    auto &flow = Access::flow(*app);
    flow.configurePersistence(temp.path());
    Access::menu(*app, MainMenuCommand::NewGame);
    ASSERT_EQ(flow.state(), GameFlowState::Base);
    const auto minute = flow.gameSession().profile().worldClock.elapsedWorldMinutes;
    auto &weather = Access::weather(*app);
    for (const auto command : {MainMenuCommand::Continue, MainMenuCommand::NewGame}) {
        // During the founding survey world minutes are frozen, but weather runs.
        weather.advance(20.F, minute, true);
        ASSERT_GT(weather.rain(), 0.F);
        ASSERT_EQ(weather.frame(), -1);
        const float wet = weather.rain();
        ASSERT_TRUE(flow.returnToMainMenu());
        if (command == MainMenuCommand::NewGame) {
            Access::menu(*app, command);
            ASSERT_EQ(flow.state(), GameFlowState::MainMenu);
            EXPECT_FLOAT_EQ(weather.rain(), wet); // No replacement on the overwrite prompt.
        }
        Access::menu(*app, command);
        ASSERT_EQ(flow.state(), GameFlowState::Base);
        ASSERT_EQ(flow.gameSession().profile().worldClock.elapsedWorldMinutes, minute);
        EXPECT_FLOAT_EQ(weather.rain(), 0.F);
        TownSupplyWeather fresh;
        for (const bool inHall : {true, false, true}) {
            const auto actual = weather.advance(.25F, minute, inHall);
            const auto expected = fresh.advance(.25F, minute, inHall);
            EXPECT_EQ(actual.id, expected.id);
            EXPECT_EQ(weather.frame(), fresh.frame());
            EXPECT_FLOAT_EQ(weather.rain(), fresh.rain());
        }
    }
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
namespace {
void clickLighting(App &app, LightingConsoleAction action)
{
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
    Access::events(app);
}
}

TEST(LightingConsoleUiTest, NewRaidAndInPlaceResetDiscardOldFeedbackButOpeningPanelDoesNot)
{
    ASSERT_TRUE(SDL_Init(SDL_INIT_EVENTS));
    struct SdlLifetime { ~SdlLifetime() { SDL_Quit(); } } sdl;
    raidline::test::TemporaryDirectory temp;
    temp.claim("raidline-lighting-ui-", "feedback-lifetime");
    const auto profile = temp.path() / "test-profiles" / "lighting-console-v6";
    std::filesystem::create_directories(profile);
    auto app = std::make_unique<App>();
    Access::lightingTrial(*app, profile);
    const auto openPanel = [&] {
        key(SDL_SCANCODE_F8);
        Access::events(*app);
        ASSERT_TRUE(Access::open(*app));
    };
    // Old feedback can survive a terminal hit while outside the Raid update loop.
    Access::primeDamageAndPose(*app);
    openPanel();
    clickLighting(*app, LightingConsoleAction::Night);
    ASSERT_EQ(Access::flow(*app).state(), GameFlowState::Raid);
    Access::expectFeedback(*app, false);
    Access::primeDamageAndPose(*app);
    openPanel();
    Access::expectFeedback(*app, true);
    clickLighting(*app, LightingConsoleAction::Reset);
    ASSERT_EQ(Access::flow(*app).state(), GameFlowState::Raid);
    ASSERT_FALSE(Access::open(*app));
    Access::expectFeedback(*app, false);
}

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
        auto click = [&](LightingConsoleAction action) { clickLighting(*app, action); };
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

TEST(LightingConsoleUiTest, IgnitionSubmenuReplaysOneEventAndSharesBothViews)
{
    using A = LightingConsoleAction;
    using P = DeveloperLightingPreset;
    ASSERT_TRUE(SDL_Init(SDL_INIT_EVENTS));
    struct SdlLifetime { ~SdlLifetime() { SDL_Quit(); } } sdl;
    raidline::test::TemporaryDirectory temp;
    temp.claim("raidline-ignition-ui-", "cold-menu");
    const auto profile = temp.path() / "test-profiles" / "lighting-console-v6";
    std::filesystem::create_directories(profile);
    std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> surface{
        SDL_CreateSurface(1280, 720, SDL_PIXELFORMAT_RGBA32), SDL_DestroySurface};
    ASSERT_TRUE(surface);
    std::unique_ptr<SDL_Renderer, decltype(&SDL_DestroyRenderer)> renderer{
        SDL_CreateSoftwareRenderer(surface.get()), SDL_DestroyRenderer};
    ASSERT_TRUE(renderer);
    auto app = std::make_unique<App>();
    ASSERT_TRUE(Access::attachLightingRenderer(*app, renderer.get()));
    Access::lightingTrial(*app, profile);
    auto &flow = Access::flow(*app);
    auto &session = flow.gameSession();
    auto f8 = [&] { key(SDL_SCANCODE_F8); Access::events(*app); };
    auto click = [&](A action) { clickLighting(*app, action); };
    f8();
    ASSERT_TRUE(Access::open(*app));
    Access::saveReviewFrame(*app, surface.get(), "console");
    click(A::IgnitionMenu);
    ASSERT_TRUE(Access::ignitionMenu(*app));
    Access::saveReviewFrame(*app, surface.get(), "presets");
    click(A::IgnitionBack);
    ASSERT_FALSE(Access::ignitionMenu(*app));
    ASSERT_EQ(flow.state(), GameFlowState::MainMenu);

    struct Scene { A button; P preset; const char *name; };
    constexpr Scene scenes[] = {
        {A::IgnitionGrenade, P::IgnitionGrenade, "grenade"},
        {A::IgnitionBarrel, P::IgnitionBarrel, "barrel"},
        {A::BottleOpen, P::BottleOpen, "open"},
        {A::BottleCorner, P::BottleCorner, "corner"},
        {A::BottleDoor, P::BottleDoor, "door"},
        {A::BottleOverlap, P::BottleOverlap, "overlap"},
    };
    for (const auto &[button, preset, name] : scenes) {
        SCOPED_TRACE(name);
        click(A::IgnitionMenu);
        ASSERT_TRUE(Access::ignitionMenu(*app));
        click(button);
        ASSERT_EQ(flow.state(), GameFlowState::Raid);
        ASSERT_EQ(session.developerLightingPreset(), preset);
        ASSERT_FALSE(Access::open(*app));
        Access::expectEffects(*app, 0, 0, 0);
        const auto &world = session.world();
        ASSERT_TRUE(world.fireZones().zones().empty());
        const bool barrel = preset == P::IgnitionBarrel;
        const bool blast = barrel || preset == P::IgnitionGrenade;
        const bool overlap = preset == P::BottleOverlap;
        // Run the live simulation to the first committed event, without injecting
        // any presentation snapshots or advancing a separate effects clock.
        int ticks = 0;
        do {
            Access::frames(*app, 1);
            ++ticks;
        } while (ticks < 240 && world.explosionsLastUpdate().empty() && world.fireZones().zones().empty());
        RecordProperty(std::string(name) + "_tick", ticks);
        ASSERT_EQ(world.explosionsLastUpdate().size(), blast ? 1U : 0U);
        ASSERT_EQ(world.fireZones().zones().size(), blast ? 0U : 1U);
        if (blast) EXPECT_EQ(world.explosionsLastUpdate().front().volatileBarrel, barrel);
        const auto origin = blast ? world.explosionsLastUpdate().front().point : world.fireZones().zones().front().point;
        EXPECT_NEAR(origin.x, kDeveloperIgnitionTarget.x, 1.F);
        EXPECT_NEAR(origin.y, kDeveloperIgnitionTarget.y, 1.F);
        Access::expectEffects(*app, blast, blast, barrel);
        Access::frames(*app, 2);
        ASSERT_TRUE(world.explosionsLastUpdate().empty());
        if (blast) Access::verifyEffectViews(*app, surface.get(), origin, name);
        else Access::saveReviewFrame(*app, surface.get(), std::string(name) + "_impact");

        // Holding the console open beyond the whole flash must not age it.
        const double remaining = blast ? 0.0 : world.fireZones().zones().front().remainingSeconds;
        f8();
        ASSERT_TRUE(Access::open(*app));
        ASSERT_FALSE(Access::ignitionMenu(*app));
        Access::frames(*app, 40);
        Access::expectEffects(*app, blast, blast, barrel);
        if (!blast) {
            ASSERT_EQ(world.fireZones().zones().size(), 1U);
            EXPECT_DOUBLE_EQ(world.fireZones().zones().front().remainingSeconds, remaining);
        }
        click(A::Close);
        Access::frames(*app, 60);
        Access::expectEffects(*app, 0, blast, barrel);
        if (blast) {
            Access::saveReviewFrame(*app, surface.get(), std::string(name) + "_tail");
            f8();
            click(A::Reset);
            ASSERT_EQ(session.developerLightingPreset(), preset);
            Access::expectEffects(*app, 0, 0, 0);
            Access::frames(*app, ticks);
            ASSERT_EQ(session.world().explosionsLastUpdate().size(), 1U);
            Access::expectEffects(*app, 1, 1, barrel);
        } else {
            const auto zones = world.fireZones().zones();
            ASSERT_EQ(zones.size(), overlap ? 2U : 1U);
            const double before = zones.front().remainingSeconds;
            Access::verifyEffectViews(*app, surface.get(), origin, name);
            EXPECT_DOUBLE_EQ(world.fireZones().zones().front().remainingSeconds, before);
            EXPECT_EQ(world.fireZoneReaches(zones.front(), {895, 640}), preset != P::BottleCorner);
            if (preset == P::BottleDoor) {
                f8();
                click(A::Door);
                EXPECT_FALSE(session.developerLightingDoorOpen());
                click(A::Close);
                Access::frames(*app, 1);
                EXPECT_FALSE(world.fireZoneReaches(world.fireZones().zones().front(), {895, 640}));
                Access::saveReviewFrame(*app, surface.get(), "door_closed");
            }
            if (overlap) {
                EXPECT_GT(zones.back().remainingSeconds, before);
                Access::frames(*app, static_cast<int>(before * 60) + 1);
                ASSERT_EQ(world.fireZones().zones().size(), 1U);
                EXPECT_FLOAT_EQ(world.fireZones().zones().front().point.x, kDeveloperIgnitionOverlapTarget.x);
                Access::saveReviewFrame(*app, surface.get(), "overlap_last");
                Access::frames(*app, 90);
                EXPECT_TRUE(world.fireZones().zones().empty());
            }
        }
        f8();
        ASSERT_TRUE(Access::open(*app));
    }
    click(A::Exit);
    EXPECT_EQ(flow.state(), GameFlowState::MainMenu);
    EXPECT_FALSE(session.developerLightingPreset());
    Access::expectEffects(*app, 0, 0, 0);
    EXPECT_TRUE(std::filesystem::is_empty(profile));
    Access::detach(*app);
}

TEST(LightingConsoleUiTest, DoorFireTracksViewAtFixedPhase)
{
    using A = LightingConsoleAction;
    ASSERT_TRUE(SDL_Init(SDL_INIT_EVENTS));
    struct SdlLifetime { ~SdlLifetime() { SDL_Quit(); } } sdl;
    raidline::test::TemporaryDirectory temp;
    temp.claim("raidline-ignition-ui-", "door-view");
    const auto profile = temp.path() / "test-profiles" / "lighting-console-v6";
    std::filesystem::create_directories(profile);
    std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> surface{
        SDL_CreateSurface(1280, 720, SDL_PIXELFORMAT_RGBA32), SDL_DestroySurface};
    ASSERT_TRUE(surface);
    std::unique_ptr<SDL_Renderer, decltype(&SDL_DestroyRenderer)> renderer{
        SDL_CreateSoftwareRenderer(surface.get()), SDL_DestroyRenderer};
    ASSERT_TRUE(renderer);
    auto app = std::make_unique<App>();
    ASSERT_TRUE(Access::attachLightingRenderer(*app, renderer.get()));
    Access::lightingTrial(*app, profile);
    auto &session = Access::flow(*app).gameSession();
    key(SDL_SCANCODE_F8);
    Access::events(*app);
    clickLighting(*app, A::IgnitionMenu);
    clickLighting(*app, A::BottleDoor);
    ASSERT_EQ(session.developerLightingPreset(), DeveloperLightingPreset::BottleDoor);
    ASSERT_TRUE(session.developerLightingDoorOpen());
    auto &world = session.world();
    Access::frames(*app, 129);
    ASSERT_EQ(world.fireZones().zones().size(), 1U);
    const double remaining = world.fireZones().zones().front().remainingSeconds;
    ASSERT_NEAR(remaining, 4.58333, .018);

    using M = WeaponOpticMode;
    const std::array modes{M::None, M::Low, M::High};
    constexpr const char *names[]{"ordinary", "low", "high"};
    std::array<std::vector<int>, 3> reference;
    const auto measure = [&](float y, const char *position, bool closed, bool returning) {
        const float half = world.player().size() * .5F;
        ASSERT_TRUE(const_cast<Player &>(world.player()).setPosition({765.F - half, y - half}));
        GameplayInput input{};
        input.aimWorldPosition = Vec2{900, 640};
        world.update(input, 0.F);
        ASSERT_TRUE(world.raidObservation().valid);
        ASSERT_FLOAT_EQ(world.raidObservation().observer.y, y);
        ASSERT_EQ(world.fireZones().zones().size(), 1U);
        EXPECT_EQ(world.fireZoneReaches(world.fireZones().zones().front(), {895, 640}), !closed);
        for (std::size_t i = 0; i < modes.size(); ++i) {
            const auto label = std::string{position} + "_" + names[i];
            SCOPED_TRACE(label);
            int upper{}, lower{};
            auto signal = Access::doorSignal(*app, surface.get(), modes[i], label, upper, lower);
            if (closed) {
                EXPECT_TRUE(std::all_of(signal.begin(), signal.end(), [](int value) { return value == 0; }));
            } else {
                // From above the gap the bottom strip is exposed, and vice versa.
                EXPECT_EQ(y < 640 ? upper : lower, 0);
                EXPECT_GT(y < 640 ? lower : upper, 0);
                if (returning) EXPECT_TRUE(signal == reference[i]);
                else if (y < 640) reference[i] = std::move(signal);
            }
            EXPECT_DOUBLE_EQ(world.fireZones().zones().front().remainingSeconds, remaining);
        }
    };
    measure(568, "above", false, false);
    measure(712, "below", false, false);
    measure(568, "return", false, true);
    for (const bool closed : {true, false}) {
        key(SDL_SCANCODE_F8);
        Access::events(*app);
        clickLighting(*app, A::Door);
        ASSERT_EQ(session.developerLightingDoorOpen(), !closed);
        clickLighting(*app, A::Close);
        measure(568, closed ? "closed" : "reopened", closed, !closed);
    }
    Access::detach(*app);
}

TEST(LightingConsoleUiTest, DarkRoomReplaysLightsWithDoorAndFlareAfterglow)
{
    using A = LightingConsoleAction;
    using P = DeveloperLightingPreset;
    ASSERT_TRUE(SDL_Init(SDL_INIT_EVENTS));
    struct SdlLifetime { ~SdlLifetime() { SDL_Quit(); } } sdl;
    raidline::test::TemporaryDirectory temp;
    temp.claim("raidline-lighting-ui-", "dark-replay");
    const auto profile = temp.path() / "test-profiles" / "lighting-console-v6";
    std::filesystem::create_directories(profile);
    std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> surface{
        SDL_CreateSurface(1280, 720, SDL_PIXELFORMAT_RGBA32), SDL_DestroySurface};
    ASSERT_TRUE(surface);
    std::unique_ptr<SDL_Renderer, decltype(&SDL_DestroyRenderer)> renderer{
        SDL_CreateSoftwareRenderer(surface.get()), SDL_DestroyRenderer};
    ASSERT_TRUE(renderer);
    auto app = std::make_unique<App>();
    ASSERT_TRUE(Access::attachLightingRenderer(*app, renderer.get()));
    Access::lightingTrial(*app, profile);
    auto &flow = Access::flow(*app);
    auto &session = flow.gameSession();
    const auto f8 = [&] { key(SDL_SCANCODE_F8); Access::events(*app); };
    const auto click = [&](A action) { clickLighting(*app, action); };
    f8();
    Access::saveB2Frame(*app, surface.get(), "console");
    click(A::LightMenu);
    Access::saveB2Frame(*app, surface.get(), "presets");
    click(A::LightBack);
    ASSERT_EQ(flow.state(), GameFlowState::MainMenu);

    struct Scene { A button; P preset; const char *name; };
    constexpr Scene scenes[] = {
        {A::LightGrenade, P::LightGrenade, "grenade"},
        {A::LightBarrel, P::LightBarrel, "barrel"},
        {A::LightBottle, P::LightBottle, "bottle"},
        {A::LightFlare, P::LightFlare, "flare"},
    };
    for (const auto &[button, preset, name] : scenes) {
        click(A::LightMenu);
        click(button);
        const bool flare = preset == P::LightFlare;
        for (const bool closed : {false, true}) {
            const auto label = std::string{name} + (closed ? "_closed" : "_open");
            SCOPED_TRACE(label);
            if (closed) {
                f8();
                click(A::Door);
                click(A::Reset);
            }
            ASSERT_FALSE(Access::open(*app));
            ASSERT_EQ(session.developerLightingPreset(), preset);
            ASSERT_EQ(session.developerLightingDoorOpen(), !closed);
            const auto &world = session.world();
            EXPECT_LE(world.weaponLightReach(), 0.F);
            Access::expectEffects(*app, 0, 0, 0);
            EXPECT_FALSE(Access::flare(*app).active());
            const auto dark = Access::lightProbe(*app, surface.get(), label + "_before");
            int ticks = 0;
            while (ticks < 240 && world.explosionsLastUpdate().empty() &&
                   world.fireZones().zones().empty() && !world.thrownIllumination().source()) {
                Access::frames(*app, 1);
                ++ticks;
            }
            ASSERT_LT(ticks, 240);
            RecordProperty(label + "_tick", ticks);
            const bool barrel = preset == P::LightBarrel;
            const bool blast = barrel || preset == P::LightGrenade;
            Access::expectEffects(*app, blast, blast, barrel);
            ASSERT_EQ(world.fireZones().zones().size(), preset == P::LightBottle ? 1U : 0U);
            ASSERT_EQ(world.thrownIllumination().source().has_value(), flare);
            if (barrel) {
                Access::frames(*app, 2);
                EXPECT_GT(Access::lightProbe(*app, surface.get(), label + "_flash")[0], dark[0]);
            }
            // At one second the barrel flash has decayed, leaving only its live fire.
            Access::frames(*app, preset == P::LightGrenade ? 2 : 60);
            const auto lit = Access::lightProbe(*app, surface.get(), label);
            EXPECT_GT(lit[0], dark[0]);
            if (closed) {
                EXPECT_EQ(lit[2], dark[2]);
                if (!flare) EXPECT_GT(lit[1], dark[1]);
            } else EXPECT_GT(lit[2], dark[2]);
            Access::lightViews(*app, surface.get(), label);
            f8();
            ASSERT_TRUE(Access::open(*app));
            Access::frames(*app, 30);
            click(A::Close);
            EXPECT_EQ(Access::lightProbe(*app, surface.get()), lit);
            if (preset == P::LightGrenade) {
                Access::frames(*app, 14);
                EXPECT_EQ(Access::lightProbe(*app, surface.get()), dark);
            }
            if (!flare || !closed) continue;
            const auto &source = world.thrownIllumination().source();
            ASSERT_TRUE(source);
            EXPECT_GT(Access::flare(*app).counts().smoke, 0U);
            // Sample actual ground illumination through each trough and pulse.
            int frame = 0, trough = 0;
            for (const double remaining : {1.66, 1.40, 1.16, .97, .68, .38, 0.}) {
                while (frame < 1300 && source && source->landing.use.durationSeconds - source->elapsed >
                        (remaining > 0. ? remaining + 1. / 120. : 0.)) {
                    Access::frames(*app, 1);
                    ++frame;
                }
                if (remaining == 0.) break;
                ASSERT_TRUE(source);
                const auto level = Access::lightProbe(*app, surface.get(),
                    "tail_" + std::to_string(int(remaining * 100 + .5)))[0];
                if (remaining == 1.40 || remaining == .97 || remaining == .38) EXPECT_GT(level, trough);
                else trough = level;
            }
            ASSERT_FALSE(source);
            EXPECT_EQ(Access::lightProbe(*app, surface.get()), dark);
            EXPECT_GT(Access::flare(*app).counts().smoke, 0U);
            Access::saveB2Frame(*app, surface.get(), "flare_afterglow");
            Access::frames(*app, 162);
            EXPECT_FALSE(Access::flare(*app).active());
        }
        f8();
        click(A::LightMenu);
        click(A::Door);
        ASSERT_TRUE(session.developerLightingDoorOpen());
        click(A::LightBack);
    }
    click(A::Exit);
    EXPECT_EQ(flow.state(), GameFlowState::MainMenu);
    EXPECT_FALSE(session.developerLightingPreset());
    EXPECT_FALSE(Access::flare(*app).active());
    Access::expectEffects(*app, 0, 0, 0);
    EXPECT_TRUE(std::filesystem::is_empty(profile));
    Access::detach(*app);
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
