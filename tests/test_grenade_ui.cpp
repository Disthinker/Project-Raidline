#include "test_software_render_target.h"
#include "app.h"
#include "grenade_domain.h"
#include "noise_decoy_fixture.h"
#include "raid_camera.h"
#include "save_repository.h"
#include "ui_localization.h"
#include "ui_raid_illumination.h"

#include <gtest/gtest.h>
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <memory>

// Reuse the existing narrow App test access entry; no production-only test UI.
struct NoiseDecoyUiTestAccess
{
    static auto &flow(App &a) { return a.gameFlow_; }
    static auto &session(App &a) { return a.gameSession_; }
    static void frame(App &a, float seconds=0) { a.windowHasInputFocus_=true; a.processEvents(); a.update(seconds); a.input_.endFrame(); }
    static bool wheel(const App &a) { return a.throwableWheelOpen_; }
    static auto aiming(const App &a) { return a.selectedThrowable_; }
    static bool paused(const App &a) { return a.pauseMenu_.isOpen(); }
    static auto &message(App &a) { return a.uiMessage_; }
    static bool capture(const App &a) { return a.shouldCaptureWorldPointer(); }
    static void sector(App &a, std::size_t sector) { a.throwableWheelSelected_=sector; }
    static void attach(App &a, SDL_Renderer *renderer) { a.renderer_=renderer; EXPECT_TRUE(a.uiTextRenderer_.initialize(renderer)); }
    static void detach(App &a) {
        a.releaseRenderResources();
        a.renderer_=nullptr;
    }
    static void aim(App &a) {
        GameplayInput input; input.aimWorldPosition={550,160}; a.gameSession_.world().update(input,0);
        a.worldAimPointerAnchor_=raidWorldToScreen(a.gameSession_.world().weaponAimWorldPosition(),a.raidWorldCameraOffset());
    }
    static void details(App &a, AssetInstanceId id) { a.profileDetailsAsset_=id; a.renderProfileWeaponDetails(); }
    static void drawWorld(App &a) { EXPECT_TRUE(a.renderIndoorInformationLayer({0,0,1280,720})) << SDL_GetError(); }
    static void installTerrain(App &a) {
        // This fixture bypasses App::init. Supply the same opaque ground to
        // both render passes and recreate it for each SDL renderer.
        auto *ground = SDL_CreateSurface(8, 8, SDL_PIXELFORMAT_RGBA32);
        ASSERT_NE(ground, nullptr);
        EXPECT_TRUE(SDL_FillSurfaceRect(ground, nullptr, SDL_MapSurfaceRGB(ground, 54, 60, 48)));
        a.backgroundTexture_ = Texture{SDL_CreateTextureFromSurface(a.renderer_, ground)};
        SDL_DestroySurface(ground);
        ASSERT_TRUE(a.backgroundTexture_.valid());
    }
    static void drawLitScene(App &a) { a.renderUnscopedRaidWorld(); }
    static void sampleScene(App &a, float dt) { a.samplePlayerWeaponPose(GameplayInput{}, dt); }
    static bool activeFlare(const App &a) { return a.flare_.active(); }
    static float flarePower(const App &a) { return a.flareLightPower(); }
    static void drawTerrain(App &a) { a.renderRaidTerrainLighting({{0,0},{1280,720}}); }
    static void visibilityWorld(App &a, bool withWall = false) {
        RaidWorldConfig config; config.noiseDecoyEnabled=true; config.grenadeEnabled=true;
        config.lightConeObservationEnabled=true; config.worldSize={1280,720};config.playerSpawn={375,165};
        config.extractionPoint={{1100,600},{100,100}};
        if (withWall)
            config.ballisticBlockers.push_back({1, {{910, 205}, {26, 165}}});
        a.gameSession_.world_=std::make_unique<GameplayWorld>(config);
        a.gameSession_.world().setRaidDaylight(!withWall);
        GameplayInput input; input.aimWorldPosition={650,181}; a.gameSession_.world().update(input,0);
    }
    static void fuse(App &a, Vec2 point) {
        const auto &world=a.gameSession_.world();
        const auto &use=*publishedContentRegistry().item(ItemDefinitionId{"item.throwable.frag_grenade_basic"}).grenadeUse;
        const auto landing=world.previewGrenade(point,use); ASSERT_TRUE(landing);
        RaidGrenadeRuntime runtime; ASSERT_TRUE(runtime.start(*landing));
        runtime.advance(world.activeRaidSpaceId(),use.flightSeconds);
        a.gameSession_.world().commitGrenade(std::move(runtime));
    }
};

namespace
{
using Access=NoiseDecoyUiTestAccess;
const ItemDefinitionId grenade{"item.throwable.frag_grenade_basic"};
void key(SDL_Scancode code, bool down) {
    SDL_Event event{}; event.type=down?SDL_EVENT_KEY_DOWN:SDL_EVENT_KEY_UP;
    event.key.scancode=code; event.key.down=down; ASSERT_TRUE(SDL_PushEvent(&event));
}
void mouse(Uint8 button, bool down) {
    SDL_Event event{}; event.type=down?SDL_EVENT_MOUSE_BUTTON_DOWN:SDL_EVENT_MOUSE_BUTTON_UP;
    event.button.button=button; event.button.down=down; event.button.x=550; event.button.y=160;
    ASSERT_TRUE(SDL_PushEvent(&event));
}
AssetInstanceId addRigItem(ProfileState &profile, const ItemDefinitionId &id, std::uint32_t quantity) {
    const auto &content=publishedContentRegistry();
    const auto rig=equippedAsset(profile,EquipmentSlotKind::ChestRig);
    if(!rig)return 0;
    const auto &definition=content.item(id);
    const auto &pockets=content.item(profile.assets.find(*rig)->definitionId).containerCompartments;
    for(std::uint32_t index{}; index<pockets.size(); ++index)
        if(pockets[index].pocketKind==ContainerPocketKind::General) {
            const auto container=ProfileContainerId::compartment(*rig,index);
            if(const auto fit=findFirstProfileFit(profile,content,container,definition,ItemOrientation::Degrees0))
                return profile.assets.create(definition,StoredAssetLocation{container,*fit},quantity);
        }
    return 0;
}
class GrenadeUiTest : public testing::Test
{
protected:
    std::unique_ptr<App> app;
    SDL_Surface *surface{};
    SDL_Renderer *renderer{};
    AssetInstanceId grenadeId{}, secondGrenadeId{}, decoyId{};
    std::filesystem::path path=std::filesystem::temp_directory_path()/
        ("raidline-grenade-ui-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    void SetUp() override {
        ASSERT_TRUE(SDL_Init(SDL_INIT_EVENTS));
        const auto &content=publishedContentRegistry();
        auto profile=makeNewPublishedProfile("grenade-ui",content);
        profile.tutorial=TutorialProgress::Complete; profile.homeFounding.hintsDismissed=true;
        equipDecoyTestRig(profile,content); equipDecoyTestGun(profile,content);
        grenadeId=addRigItem(profile,grenade,2); secondGrenadeId=addRigItem(profile,grenade,1);
        decoyId=addRigItem(profile,alpha_content::noiseDecoy,3);
        ASSERT_NE(grenadeId,0U);ASSERT_NE(secondGrenadeId,0U);ASSERT_NE(decoyId,0U);
        ASSERT_TRUE(SaveRepository(path).save(profile,content.contentVersion()).succeeded);
        app=std::make_unique<App>(); Access::flow(*app).configurePersistence(path);
        ASSERT_TRUE(Access::flow(*app).continueGame()); ASSERT_TRUE(Access::flow(*app).deploy());
        Access::frame(*app);Access::aim(*app);
        ASSERT_TRUE(raidline::test::createSoftwareRenderTarget(surface, renderer, 1280, 720)) << SDL_GetError();
        Access::attach(*app,renderer);
    }
    void TearDown() override {
        if(app)Access::detach(*app);
        raidline::test::destroySoftwareRenderTarget(surface, renderer);app.reset();SDL_Quit();
        std::error_code error;std::filesystem::remove_all(path,error);
    }
    auto &session() { return Access::session(*app); }
    void choose(std::size_t sector=0) {
        key(SDL_SCANCODE_4,true);Access::frame(*app);ASSERT_TRUE(Access::wheel(*app));
        Access::sector(*app,sector);key(SDL_SCANCODE_4,false);Access::frame(*app);
        ASSERT_TRUE(Access::aiming(*app));
    }
    void clear() { SDL_SetRenderDrawColor(renderer,24,29,30,255);SDL_RenderClear(renderer); }
};
}

TEST_F(GrenadeUiTest, WheelMergesGrenadeStacksWithoutMergingDecoyCapability)
{
    const auto &profile=session().profile();const auto &content=publishedContentRegistry();
    const auto ids=quickWheelCandidates(profile,content,UiQuickWheelKind::Throwable);
    ASSERT_EQ(ids.size(),2U);
    const auto entries=projectUiQuickWheel(profile,content,ids,UiQuickWheelKind::Throwable);
    ASSERT_EQ(entries.size(),2U);
    EXPECT_EQ(entries[0].definitionId,grenade);EXPECT_EQ(entries[0].quantity,3U);EXPECT_TRUE(entries[0].usable);
    EXPECT_EQ(entries[1].definitionId,alpha_content::noiseDecoy);EXPECT_EQ(entries[1].quantity,3U);EXPECT_TRUE(entries[1].usable);
    EXPECT_EQ(compactUiItemName(content.item(grenade),UiLanguage::SimplifiedChinese),"破片");
    EXPECT_EQ(localizeUiText(UiLanguage::SimplifiedChinese,content.item(grenade).displayName),"基础破片手雷");
}

TEST_F(GrenadeUiTest, GrenadeDetailsUseChineseWarningAndNoWeaponModificationAction)
{
    const auto &content=publishedContentRegistry();const auto &profile=session().profile();
    const auto model=projectUiItemDetails(profile,content,grenadeId,UiLanguage::SimplifiedChinese);
    ASSERT_TRUE(model);EXPECT_EQ(model->kind,UiItemDetailsKind::Grenade);
    EXPECT_EQ(model->name,"基础破片手雷");EXPECT_TRUE(model->warning);EXPECT_EQ(model->metrics.size(),6U);
    EXPECT_NE(model->status.find("伤及自己"),std::string::npos);
    const auto actions=projectUiItemActions(profile,content,grenadeId,true);
    ASSERT_EQ(actions.size(),1U);EXPECT_EQ(actions[0].label,"GRENADE DETAILS");
    clear();Access::details(*app,grenadeId);EXPECT_TRUE(SDL_RenderPresent(renderer));
}

TEST_F(GrenadeUiTest, Release4OnlySelectsAndPreservesWindowCrosshair)
{
    const auto before=session().world().weaponAimWorldPosition();choose();
    EXPECT_EQ(*Access::aiming(*app),grenadeId);EXPECT_FALSE(Access::wheel(*app));EXPECT_TRUE(Access::capture(*app));
    EXPECT_EQ(session().profile().assets.find(grenadeId)->quantity,2U);
    EXPECT_FLOAT_EQ(session().world().weaponAimWorldPosition().x,before.x);
    EXPECT_FLOAT_EQ(session().world().weaponAimWorldPosition().y,before.y);
    EXPECT_FALSE(session().world().grenade().active());
}

TEST_F(GrenadeUiTest, RightClickAndEscapeCancelWithoutConsumptionShotOrQuit)
{
    choose();mouse(SDL_BUTTON_RIGHT,true);Access::frame(*app);
    EXPECT_FALSE(Access::aiming(*app));EXPECT_EQ(session().profile().assets.find(grenadeId)->quantity,2U);
    EXPECT_FALSE(session().world().shotFiredLastUpdate());
    mouse(SDL_BUTTON_RIGHT,false);Access::frame(*app);choose();key(SDL_SCANCODE_ESCAPE,true);Access::frame(*app);
    EXPECT_FALSE(Access::aiming(*app));EXPECT_FALSE(Access::paused(*app));
    EXPECT_EQ(Access::flow(*app).state(),GameFlowState::Raid);
    EXPECT_EQ(session().profile().assets.find(grenadeId)->quantity,2U);
}

TEST_F(GrenadeUiTest, FreshClickThrowsExactlyOneAndHeldClickCannotFireOrRepeat)
{
    choose();mouse(SDL_BUTTON_LEFT,true);Access::frame(*app);
    EXPECT_FALSE(Access::aiming(*app));EXPECT_TRUE(session().world().grenade().flight());
    EXPECT_FALSE(session().world().noiseDecoy().flight());EXPECT_FALSE(session().world().shotFiredLastUpdate());
    EXPECT_EQ(session().profile().assets.find(grenadeId)->quantity,1U);
    Access::frame(*app,.1F);
    EXPECT_EQ(session().profile().assets.find(grenadeId)->quantity,1U);
    EXPECT_FALSE(session().world().shotFiredLastUpdate());
}

TEST_F(GrenadeUiTest, FuseRejectsOpeningAnotherWheelButDoesNotConsumeAnotherStack)
{
    choose();mouse(SDL_BUTTON_LEFT,true);Access::frame(*app);
    mouse(SDL_BUTTON_LEFT,false);Access::frame(*app,.5F);ASSERT_TRUE(session().world().grenade().fuse());
    key(SDL_SCANCODE_4,true);Access::frame(*app);
    EXPECT_FALSE(Access::wheel(*app));EXPECT_FALSE(Access::aiming(*app));
    EXPECT_EQ(session().profile().assets.find(grenadeId)->quantity,1U);
    EXPECT_EQ(session().profile().assets.find(secondGrenadeId)->quantity,1U);
    EXPECT_EQ(Access::message(*app),"LIVE GRENADE | WAIT FOR EXPLOSION");
}

TEST_F(GrenadeUiTest, DecoySelectionStillUsesOriginalRuntimeAndInventory)
{
    choose(1);EXPECT_EQ(*Access::aiming(*app),decoyId);
    mouse(SDL_BUTTON_LEFT,true);Access::frame(*app);
    EXPECT_TRUE(session().world().noiseDecoy().flight());EXPECT_FALSE(session().world().grenade().active());
    EXPECT_EQ(session().profile().assets.find(decoyId)->quantity,2U);
    EXPECT_EQ(session().profile().assets.find(grenadeId)->quantity,2U);
}

TEST_F(GrenadeUiTest, IlluminationUsesTheExistingWheelAndOnlyConsumesOnClick)
{
    auto &profile = const_cast<ProfileState &>(session().profile());
    const auto flare = addRigItem(profile, kThrownIlluminationItemId, 2);
    ASSERT_NE(flare, 0U);
    ++profile.revision;
    const auto &content = publishedContentRegistry();
    const auto model = projectUiItemDetails(profile, content, flare, UiLanguage::SimplifiedChinese);
    ASSERT_TRUE(model);
    EXPECT_EQ(model->name, "照明弹");
    EXPECT_EQ(model->title, "照明弹详情");
    clear();
    Access::details(*app, flare);
    EXPECT_TRUE(SDL_RenderPresent(renderer));

    choose();
    ASSERT_EQ(Access::aiming(*app), flare);
    mouse(SDL_BUTTON_RIGHT, true);
    Access::frame(*app);
    EXPECT_FALSE(Access::aiming(*app));
    EXPECT_EQ(profile.assets.find(flare)->quantity, 2U);
    EXPECT_EQ(Access::message(*app), "ILLUMINATION CANCELLED");
    mouse(SDL_BUTTON_RIGHT, false);
    Access::frame(*app);

    choose();
    mouse(SDL_BUTTON_LEFT, true);
    Access::frame(*app);
    EXPECT_TRUE(session().world().thrownIllumination().flight());
    ASSERT_NE(profile.assets.find(flare), nullptr);
    EXPECT_EQ(profile.assets.find(flare)->quantity, 1U);
    EXPECT_EQ(Access::message(*app), "ILLUMINATION THROWN");
    EXPECT_FALSE(session().world().shotFiredLastUpdate());
}

TEST_F(GrenadeUiTest, IlluminationCompositingIntersectsPlayerAndSourceFans)
{
    const Rect screen{{0, 0}, {1280, 720}};
    const auto fan = [](Vec2 center, std::vector<Vec2> boundary) {
        RaidVisibilityProjection view;
        view.valid = true;
        view.observer = center;
        view.boundary = std::move(boundary);
        view.maximumDistance = 300.0F;
        return view;
    };
    const auto observer = fan({200, 260}, {{200, 200}, {520, 200}, {520, 320}, {200, 320}});
    auto source = std::make_shared<RaidIlluminationCoverage>();
    source->fans[0] = fan({450, 275}, {{370, 220}, {650, 220}, {650, 340}, {370, 340}});
    auto view = observer;
    view.illumination = std::make_shared<RaidIlluminatedObservation>(
        observer, RaidIlluminationObservationKey{source});
    const auto triangles = clipUiIlluminatedObservation(view, screen);
    ASSERT_FALSE(triangles.empty());
    for (const auto &triangle : triangles)
        for (const auto p : triangle) {
            EXPECT_GE(p.x, 369.99F);
            EXPECT_LE(p.x, 520.01F);
            EXPECT_GE(p.y, 219.99F);
            EXPECT_LE(p.y, 320.01F);
        }

    clear();
    drawUiThrownIllumination(renderer, source->fans, screen);
    ASSERT_TRUE(SDL_RenderPresent(renderer));
    Uint8 outside{}, outsideG{}, outsideB{}, outsideA{};
    Uint8 center{}, centerG{}, centerB{}, centerA{};
    ASSERT_TRUE(SDL_ReadSurfacePixel(surface, 449, 275, &center, &centerG, &centerB, &centerA));
    ASSERT_TRUE(SDL_ReadSurfacePixel(surface, 700, 275, &outside, &outsideG, &outsideB, &outsideA));
    EXPECT_GT(center, outside + 35);
    EXPECT_GT(centerG, outsideG + 20);
}

TEST_F(GrenadeUiTest, RegularRaidFlareUsesOneLightAndDoesNotNeedAHeldSprite)
{
    // No F8 preset or weapon art in this normal night raid fixture.
    Access::visibilityWorld(*app, true);
    auto &world = session().world();
    const auto &use = *publishedContentRegistry().item(kThrownIlluminationItemId).thrownIlluminationUse;
    auto landing = world.previewThrownIllumination({835,181}, use);
    ASSERT_TRUE(landing);
    landing->effectIdentity = "night-raid-flare";
    ThrownIlluminationRuntime runtime;
    ASSERT_TRUE(runtime.start(*landing));
    runtime.advance(use.flightSeconds);
    ASSERT_TRUE(runtime.source());
    world.commitThrownIllumination(runtime);
    const Rect lit{{1076,176},{8,8}}, behindWall{{1046,276},{8,8}};
    const auto red = [&] {
        clear();
        Access::drawTerrain(*app);
        EXPECT_TRUE(SDL_RenderPresent(renderer));
        Uint8 r{}, g{}, b{}, a{};
        EXPECT_TRUE(SDL_ReadSurfacePixel(surface, 820, 184, &r, &g, &b, &a));
        return r;
    };
    Access::sampleScene(*app,0.F);
    ASSERT_TRUE(Access::activeFlare(*app));
    EXPECT_FLOAT_EQ(Access::flarePower(*app),0.F);
    const auto landingRed = red();
    EXPECT_TRUE(world.raidBoundsObservable(lit));
    EXPECT_FALSE(world.raidBoundsObservable(behindWall));
    runtime.advance(.5F);
    world.commitThrownIllumination(runtime);
    Access::sampleScene(*app,.5F);
    const auto burningRed = red();
    EXPECT_GT(burningRed,landingRed + 30);
    EXPECT_LT(burningRed,landingRed + 135);
    EXPECT_EQ(red(),burningRed);
    const auto advance = [&](float seconds) {
        runtime.advance(seconds);
        world.commitThrownIllumination(runtime);
        Access::sampleScene(*app,seconds);
    };
    advance(use.durationSeconds - .5F - .08F);
    ASSERT_TRUE(runtime.source());
    EXPECT_LT(red(),burningRed);
    EXPECT_TRUE(world.raidBoundsObservable(lit));
    EXPECT_FALSE(world.raidBoundsObservable(behindWall));
    advance(.1F);
    EXPECT_FALSE(runtime.source());
    EXPECT_TRUE(Access::activeFlare(*app));
    EXPECT_EQ(red(),landingRed);
    EXPECT_FALSE(world.raidBoundsObservable(lit));
    advance(2.7F);
    EXPECT_FALSE(Access::activeFlare(*app));
}

TEST_F(GrenadeUiTest, IlluminationWorldShowsTheLitOpeningAcrossWindowSizes)
{
    Access::visibilityWorld(*app, true);
    auto &world = session().world();
    ASSERT_FLOAT_EQ(world.raidObservation().maximumDistance, 600);
    const Rect lit{{1076, 176}, {8, 8}};
    const Rect blocked{{1046, 276}, {8, 8}};
    ASSERT_FALSE(world.raidBoundsObservable(lit));
    ASSERT_FALSE(world.raidBoundsObservable(blocked));
    const auto &use = *publishedContentRegistry().item(kThrownIlluminationItemId).thrownIlluminationUse;
    auto landing = world.previewThrownIllumination({835, 181}, use);
    ASSERT_TRUE(landing);
    landing->effectIdentity = "offscreen-flare";
    ThrownIlluminationRuntime runtime;
    ASSERT_TRUE(runtime.start(*landing));
    runtime.advance(use.flightSeconds);
    // The source grants observation on landing, before its visual ignition ramp.
    world.commitThrownIllumination(runtime);
    ASSERT_TRUE(world.raidBoundsObservable(lit));
    ASSERT_FALSE(world.raidBoundsObservable(blocked));
    ASSERT_FLOAT_EQ(Access::flarePower(*app), 0.F);
    runtime.advance(.5F);
    world.commitThrownIllumination(std::move(runtime));
    ASSERT_GT(Access::flarePower(*app), .8F);
    EXPECT_TRUE(world.raidBoundsObservable(lit));
    EXPECT_FALSE(world.raidBoundsObservable(blocked));

    for (const auto size : kUiWindowSizes)
    {
        Access::detach(*app);
        SDL_DestroyRenderer(renderer);
        renderer = nullptr;
        SDL_DestroySurface(surface);
        surface = SDL_CreateSurface(size.width, size.height, SDL_PIXELFORMAT_RGBA32);
        ASSERT_NE(surface, nullptr);
        renderer = SDL_CreateSoftwareRenderer(surface);
        ASSERT_NE(renderer, nullptr);
        ASSERT_TRUE(SDL_SetRenderLogicalPresentation(renderer, 1280, 720, SDL_LOGICAL_PRESENTATION_LETTERBOX));
        Access::attach(*app, renderer);
        clear();
        Access::installTerrain(*app);
        // Compare the lit opening with the actual terrain behind the wall.
        // Drawing just the information layer leaves the clear color under that wall.
        Access::drawLitScene(*app);
        ASSERT_TRUE(SDL_RenderPresent(renderer));
        const auto readRed = [&](int x, int y) {
            Uint8 red{}, green{}, blue{}, alpha{};
            EXPECT_TRUE(SDL_ReadSurfacePixel(surface, x * size.width / 1280,
                y * size.height / 720, &red, &green, &blue, &alpha));
            EXPECT_GE(alpha, 248) << size.width << " px, at " << x << "," << y;
            return red;
        };
        EXPECT_GT(readRed(1080, 180), readRed(1050, 280));
        if (const char *folder = std::getenv("RAIDLINE_FLARE_PREVIEW_DIR"))
        {
            const std::filesystem::path output{folder};
            ASSERT_TRUE(output.filename().string().starts_with("raidline-flare-review-"));
            std::filesystem::create_directories(output);
            const auto image = output / ("world-" + std::to_string(size.width) + ".bmp");
            EXPECT_TRUE(SDL_SaveBMP(surface, image.string().c_str()));
        }
    }
}

TEST_F(GrenadeUiTest, HiddenGrenadeFuseDoesNotRevealPixelsOutsideTheExistingCone)
{
    Access::visibilityWorld(*app);clear();Access::drawWorld(*app);ASSERT_TRUE(SDL_RenderPresent(renderer));
    const auto capture=[&] {
        std::vector<Uint32> pixels;
        for(int y=150;y<215;++y)for(int x=60;x<140;++x) {
            Uint8 r{},g{},b{},a{};EXPECT_TRUE(SDL_ReadSurfacePixel(surface,x,y,&r,&g,&b,&a));
            pixels.push_back((r<<24)|(g<<16)|(b<<8)|a);
        }
        return pixels;
    };
    const auto before=capture();ASSERT_FALSE(session().world().raidBoundsObservable({{94,175},{12,12}}));
    Access::fuse(*app,{100,181});clear();Access::drawWorld(*app);ASSERT_TRUE(SDL_RenderPresent(renderer));
    EXPECT_EQ(capture(),before);
    session().world().commitGrenade({}); // The visible control is an independent prepared scene.
    Access::fuse(*app,{650,181});clear();Access::drawWorld(*app);ASSERT_TRUE(SDL_RenderPresent(renderer));
    int visible{};
    for(int y=165;y<198;++y)for(int x=634;x<668;++x) {
        Uint8 r{},g{},b{},a{};SDL_ReadSurfacePixel(surface,x,y,&r,&g,&b,&a);
        if(r>170 && g>120 && b<160)++visible;
    }
    EXPECT_GT(visible,10);
}

namespace
{
class WeaponLightPixels : public testing::Test
{
  protected:
    SDL_Window *window{};
    SDL_Surface *surface{};
    SDL_Renderer *renderer{};
    UiWeaponFlashlight light;
    const Vec2 player{280, 270};

    void SetUp() override
    {
        if (const char *driver = std::getenv("RAIDLINE_LIGHT_V5_RENDERER"); driver && *driver)
        {
            ASSERT_TRUE(SDL_Init(SDL_INIT_VIDEO)) << SDL_GetError();
            window = SDL_CreateWindow("Light pixel regression", 1280, 720, SDL_WINDOW_HIDDEN);
            ASSERT_NE(window, nullptr);
            renderer = SDL_CreateRenderer(window, driver);
        }
        else
        {
            surface = SDL_CreateSurface(1280, 720, SDL_PIXELFORMAT_RGBA32);
            ASSERT_NE(surface, nullptr);
            renderer = SDL_CreateSoftwareRenderer(surface);
        }
        ASSERT_NE(renderer, nullptr) << SDL_GetError();
    }

    void TearDown() override
    {
        SDL_DestroyRenderer(renderer);
        SDL_DestroySurface(surface);
        SDL_DestroyWindow(window);
        if (window)
            SDL_QuitSubSystem(SDL_INIT_VIDEO);
    }

    void paint(Vec2 aim, std::span<const Rect> walls = {}, int albedo = 68)
    {
        SDL_SetRenderDrawColor(renderer, Uint8(albedo), Uint8(albedo), Uint8(albedo), 255);
        ASSERT_TRUE(SDL_RenderClear(renderer));
        light.draw(renderer, player, aim, {1, 0}, 900, walls);
        if (window)
        {
            SDL_DestroySurface(surface);
            surface = SDL_RenderReadPixels(renderer, nullptr);
            ASSERT_NE(surface, nullptr);
        }
        else
            ASSERT_TRUE(SDL_RenderPresent(renderer));
    }

    int green(int x, int y) const
    {
        Uint8 r{}, g{}, b{}, a{};
        SDL_ReadSurfacePixel(surface, x, y, &r, &g, &b, &a);
        return g;
    }

    Vec2 brightCenter(Vec2 aim)
    {
        paint(aim);
        // Same peak-relative centroid used in the accepted offline preview.
        const int left = int(aim.x) - 90, top = int(aim.y) - 90;
        int maximum = 0;
        for (int y = top; y < top + 180; ++y)
            for (int x = left; x < left + 180; ++x)
                maximum = std::max(maximum, green(x, y) - 68);
        double mass = 0, xsum = 0, ysum = 0;
        for (int y = top; y < top + 180; ++y)
            for (int x = left; x < left + 180; ++x)
            {
                const int gain = green(x, y) - 68;
                if (gain < maximum * .91)
                    continue;
                mass += gain;
                xsum += gain * x;
                ysum += gain * y;
            }
        EXPECT_GT(maximum, 50);
        EXPECT_GT(mass, 0);
        return mass > 0 ? Vec2{float(xsum / mass), float(ysum / mass)} : Vec2{};
    }
};
} // namespace

TEST_F(WeaponLightPixels, GroundCoreTracksHorizontalVerticalAndDiagonalCursorTravel)
{
    const Vec2 initial{470, 340};
    const auto first = brightCenter(initial);
    for (const Vec2 movement : {Vec2{100, 0}, Vec2{0, 100}, Vec2{70.71F, 70.71F}})
    {
        const auto next = brightCenter({initial.x + movement.x, initial.y + movement.y});
        EXPECT_NEAR(next.x - first.x, movement.x, 7);
        EXPECT_NEAR(next.y - first.y, movement.y, 7);
    }
    paint({610, 270});
    const int mid = green(610, 270);
    paint({1010, 270});
    EXPECT_LT(green(1010, 270), mid - 30);
    EXPECT_EQ(green(1225, 270), 68);
}

TEST_F(WeaponLightPixels, DoorAndWallReceiveTheSameBeamAndRetainMaterialContrast)
{
    const Vec2 aim{640, 270};
    const std::array<Rect, 3> geometry{
        {{{550, 100}, {22, 132}}, {{550, 311}, {22, 140}}, {{550, 232}, {22, 79}}}};
    const auto open = std::span{geometry}.first(2);
    paint(aim, open);
    EXPECT_GT(green(640, 270), 110);
    paint(aim, geometry);
    EXPECT_GT(green(553, 270), 115);
    EXPECT_EQ(green(600, 270), 68);
    EXPECT_EQ(green(640, 270), 68);
    // The door can close and reopen at identical aim, including a reused mesh.
    paint(aim, open);
    const int grey = green(640, 270);
    paint(aim, open, 115);
    EXPECT_GT(green(640, 270), grey + 10);
    EXPECT_LT(green(640, 270), 250);
}

TEST_F(WeaponLightPixels, VisibilityV6RevealsTheNearSideThenSharpensAndObeysDoor)
{
    UiRaidVisibilityV6 presentation;
    const Rect visible{{0,0},{1280,720}};
    const Rect box{{466,250},{54,40}};
    const Vec2 anchor{493,270};
    auto open = RaidSpaceBlockerIndex::build(visible.size,{});
    const std::array<BallisticBlocker,1> door{{{1,{{400,224},{12,92}}}}};
    auto closed = RaidSpaceBlockerIndex::build(visible.size,door);
    ASSERT_TRUE(open && closed);
    const auto render = [&](const RaidSpaceBlockerIndex &walls,float aim,float lampReach) {
        SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_NONE);
        SDL_SetRenderDrawColor(renderer,20,20,20,255);
        ASSERT_TRUE(SDL_RenderClear(renderer));
        const auto field = makeUiVisibilityField(player,{1,0},0.25F,1.0F,{288,270},aim,lampReach);
        presentation.prepare(field,walls,{},0.25F,visible,1,"space.test.visibility");
        static_cast<void>(presentation.drawItem(renderer,box,[&](const SDL_FRect &body) {
            SDL_SetRenderDrawColor(renderer,245,245,195,255);
            SDL_RenderFillRect(renderer,&body);
            SDL_SetRenderDrawColor(renderer,80,80,65,255);
            SDL_RenderLine(renderer,body.x,body.y+10,body.x+body.w,body.y+10);
        }));
        if (window) {
            SDL_DestroySurface(surface);
            surface=SDL_RenderReadPixels(renderer,nullptr);
            ASSERT_NE(surface,nullptr);
        } else ASSERT_TRUE(SDL_RenderPresent(renderer));
    };
    render(*open,30,292);
    const auto near = presentation.exposure(anchor);
    EXPECT_NEAR(near.coverage,0.161F,0.004F);
    EXPECT_NEAR(near.sharpness,0.244F,0.016F);
    EXPECT_GT(green(469,270),20);
    EXPECT_EQ(green(503,270),20);
    render(*open,218,292);
    const auto far = presentation.exposure(anchor);
    EXPECT_GT(far.coverage,0.62F);
    EXPECT_FLOAT_EQ(far.sharpness,1.0F);
    EXPECT_GT(green(492,270),120);
    EXPECT_EQ(green(512,270),20);
    render(*closed,218,292);
    EXPECT_EQ(presentation.exposure(anchor).coverage,0.0F);
    EXPECT_EQ(green(469,270),20);
    EXPECT_EQ(green(492,270),20);
    render(*open,218,292);
    EXPECT_NEAR(presentation.exposure(anchor).coverage,far.coverage,0.001F);
}
