#include "app.h"
#include "home_founding_domain.h"
#include "save_repository.h"
#include "ui_weapon_optic_view.h"
#include "authored_player_sprite.h"
#include "test_software_render_target.h"
#include "test_temp_directory.h"
#include <gtest/gtest.h>
#include <SDL3_image/SDL_image.h>
#include <memory>

struct AppTownSupplyTestAccess {
    static void release(App &app) {
        app.releaseRenderResources();
        app.renderer_=nullptr;
    }
    static void verify(App &app, SDL_Renderer *renderer, const std::filesystem::path &dir) {
        auto &flow=app.gameFlow_;
        app.renderer_=renderer;
        app.settingsPath_=dir/"settings.json";
        ASSERT_TRUE(app.uiTextRenderer_.initialize(renderer));
        app.uiTextRenderer_.setRasterScale(1);
        app.playerAtlas_=loadPlayerAtlas(renderer,std::filesystem::path{__FILE__}.parent_path().parent_path()/"assets");
        ASSERT_TRUE(app.playerAtlas_.valid());
        const auto assets=std::filesystem::path{__FILE__}.parent_path().parent_path()/"assets";
        ASSERT_TRUE(app.frontierRoadArt_.load(renderer,assets.string()+"/"));
        ASSERT_TRUE(app.frontierSurfaceArt_.load(renderer,assets.string()+"/"));
        {
            const auto *root=SDL_getenv("RAIDLINE_TOWN_SUPPLY_ROOT");
            const auto source=root && *root ? std::filesystem::u8path(root)
                : std::filesystem::path{__FILE__}.parent_path().parent_path()/"assets/maps/town_supply/v1";
            ASSERT_TRUE(app.townSupplyArt_.load(renderer,source/"art"));
            ASSERT_TRUE(app.townSupplyWeather_.load(renderer,source));
            ASSERT_TRUE(app.gameAudio_.townSupply().load(source/"audio"));
        }
        // Install real, compatible optics in an isolated profile. Take the
        // lens transform from the simulation, including small-room centering.
        const auto &content=publishedContentRegistry();
        auto profile=makeNewHomeProfile("supply-1",content,kFixedHomeTownLayout);
        for (const auto slot : {EquipmentSlotKind::PrimaryWeapon,EquipmentSlotKind::SecondaryWeapon}) {
            const auto gun=profile.assets.create(content.item(ItemDefinitionId{"item.weapon.rifle_5_45_service"}),
                EquippedAssetLocation{slot});
            const auto id=slot==EquipmentSlotKind::PrimaryWeapon ? "item.component.optic_1_5x_5_45" : "item.component.optic_4x_5_45";
            static_cast<void>(profile.assets.create(content.item(ItemDefinitionId{id}),InstalledWeaponComponentLocation{gun}));
        }
        ASSERT_TRUE(SaveRepository{dir/"new"}.save(profile,content.contentVersion()).succeeded);
        flow.configurePersistence(dir/"new");
        ASSERT_TRUE(flow.continueGame());
        const auto &world=flow.baseWorld();
        const auto stand=[&](Vec2 center){
            const auto size=world.playerSize();
            ASSERT_TRUE(flow.baseWorld().restorePlayerBody(
                {center.x-size.x*.5F,center.y-size.y*.5F},{1,0},0,0));
        };
        const auto step=[&]{
            app.updateBase(.05F);
            app.input_.endFrame();
        };
        const auto key=[&](SDL_Scancode scan,bool down){
            SDL_Event e{};
            e.type=down?SDL_EVENT_KEY_DOWN:SDL_EVENT_KEY_UP;
            e.key.scancode=scan;
            e.key.down=down;
            app.input_.handleEvent(e);
            step();
        };
        const auto tap=[&](SDL_Scancode scan){
            key(scan,true);key(scan,false);
        };
        const auto snapshot=[&](const char *name, WeaponOpticMode optic=WeaponOpticMode::None){
            SDL_SetRenderDrawColor(renderer,10,14,16,255);
            ASSERT_TRUE(SDL_RenderClear(renderer));
            if (optic==WeaponOpticMode::None) app.renderBaseWorld();
            else {
                BaseInput aim;
                aim.aimWorldPosition=Vec2{292,171};
                aim.aimViewport=Rect{app.baseWorldCameraOffset(),{1280,720}};
                aim.weaponSlotJustPressed=optic==WeaponOpticMode::Low ?
                    EquipmentSlotKind::PrimaryWeapon : EquipmentSlotKind::SecondaryWeapon;
                flow.updateBase(aim,.05F);
                aim.weaponSlotJustPressed.reset();
                for (int i=0;i<40;++i) flow.updateBase(aim,.05F);
                aim.aimDownSights=true;
                for (int i=0;i<30;++i) flow.updateBase(aim,.05F);
                ASSERT_EQ(world.activeWeaponOptic(),optic);
                ASSERT_TRUE(world.weaponOpticView());
                const auto &view=*world.weaponOpticView();
                const auto mid=view.worldToScreen({334,273});
                EXPECT_NEAR(mid.x,640.F,1.F);
                EXPECT_NEAR(mid.y,360.F,1.F);
                const auto before=app.townSupplyWeather_.frame();
                ASSERT_TRUE(app.renderWeaponOpticWorld(view,true,world.weaponAimWorldPosition()));
                EXPECT_EQ(before,app.townSupplyWeather_.frame());
                aim.aimDownSights=false;
                for (int i=0;i<24;++i) flow.updateBase(aim,.05F);
            }
            ASSERT_TRUE(SDL_RenderPresent(renderer));
            if(const auto *p=SDL_getenv("RAIDLINE_TOWN_SUPPLY_CAPTURE")){
                std::unique_ptr<SDL_Surface,decltype(&SDL_DestroySurface)> pixels{
                    SDL_RenderReadPixels(renderer,nullptr),SDL_DestroySurface};
                ASSERT_TRUE(pixels);
                ASSERT_TRUE(IMG_SavePNG(pixels.get(),(std::string(p)+"/"+name+".png").c_str()));
            }
        };
        const auto &shop=*findHomeTownRoom("food");
        stand(shop.doors.front().outdoorPoint);
        step();
        snapshot("native-street");
        tap(SDL_SCANCODE_E);
        ASSERT_EQ(world.townRoom(),nullptr);
        tap(SDL_SCANCODE_F);
        ASSERT_EQ(world.townRoom(),&shop);
        const auto camera=app.baseWorldCameraOffset();
        EXPECT_FLOAT_EQ(camera.x,-306.F);
        EXPECT_FLOAT_EQ(camera.y,-87.F);
        const auto aim=app.baseScreenToWorld({640,360});
        EXPECT_FLOAT_EQ(aim.x,334.F);
        EXPECT_FLOAT_EQ(aim.y,273.F);
        stand(townSupplyPoint(0));
        ASSERT_EQ(flow.townSupplyTarget(),0);
        const auto item=[&] { return flow.gameSession().profile().homeFounding.town.supply; };
        tap(SDL_SCANCODE_E);
        EXPECT_FALSE(item().opened[0]);
        tap(SDL_SCANCODE_F);
        ASSERT_TRUE(item().opened[0]);
        ASSERT_FALSE(item().known[0]);
        snapshot("native-search");
        for (int i=0;i<17;++i) step();
        ASSERT_TRUE(item().known[0]);
        ASSERT_EQ(item().remaining[0],1);
        key(SDL_SCANCODE_F,true);
        for (int i=0;i<20;++i) step();
        ASSERT_EQ(item().remaining[0],0);
        snapshot("native-empty");
        key(SDL_SCANCODE_F,false);
        tap(SDL_SCANCODE_F);
        ASSERT_EQ(item().remaining[0],1);
        ASSERT_EQ(item().remaining[1],1);
        snapshot("native-replaced");
        stand(townSupplyPoint(3));
        tap(SDL_SCANCODE_F);
        for (int i=0;i<17;++i) step();
        tap(SDL_SCANCODE_F);
        ASSERT_TRUE(flow.gameSession().raidLockpickCarried());
        stand(townSupplyPoint(6));
        ASSERT_EQ(flow.townSupplyTarget(),6);
        key(SDL_SCANCODE_F,true);
        for (int i=0;i<82;++i) step();
        key(SDL_SCANCODE_F,false);
        ASSERT_TRUE(item().doorOpen);
        EXPECT_FALSE(item().doorBroken);
        EXPECT_EQ(flow.townSupplyTarget(),-1);
        snapshot("native-sill");
        snapshot("sill-low",WeaponOpticMode::Low);
        snapshot("sill-high",WeaponOpticMode::High);
        EXPECT_EQ(flow.townSupplyTarget(),-1);
        key(SDL_SCANCODE_W,true);
        for (int i=0;i<12;++i) step();
        key(SDL_SCANCODE_W,false);
        EXPECT_EQ(world.townRoom(),&shop);
        ASSERT_EQ(flow.townSupplyTarget(),5);
        snapshot("native-stock");
        snapshot("stock-low",WeaponOpticMode::Low);
        snapshot("stock-high",WeaponOpticMode::High);
        ASSERT_EQ(flow.townSupplyTarget(),5);
        stand({292,310});
        step();
        ASSERT_EQ(flow.townSupplyTarget(),-1);
        snapshot("native-back-in-hall");
        stand(shop.doors.front().insidePoint);
        tap(SDL_SCANCODE_F);
        ASSERT_EQ(world.townRoom(),nullptr);
        for (int i=0;i<45;++i) step();
        ASSERT_GT(app.townSupplyWeather_.rain(),0.F);
        snapshot("native-rain");
    }
};

TEST(AppTownSupplyTest, IsolatedBaseRoutesPhysicalFOnlyAndHoldingCannotReturnTheItem) {
    ASSERT_TRUE(SDL_Init(SDL_INIT_EVENTS));
    raidline::test::TemporaryDirectory dir{"raidline-native-supply-"};
    SDL_Renderer *renderer{};
    SDL_Surface *surface{};
    ASSERT_TRUE(raidline::test::createSoftwareRenderTarget(surface,renderer,1280,720));
    auto app=std::make_unique<App>();
    AppTownSupplyTestAccess::verify(*app,renderer,dir.path());
    AppTownSupplyTestAccess::release(*app);
    app.reset();
    SDL_DestroyRenderer(renderer);
    SDL_DestroySurface(surface);
    SDL_Quit();
}
