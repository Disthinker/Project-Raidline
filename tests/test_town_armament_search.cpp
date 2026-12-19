#include "app.h"
#include "home_founding_domain.h"
#include "home_town_rooms.h"
#include "home_town_supply.h"
#include "raid_search.h"
#include "save_repository.h"
#include "test_software_render_target.h"
#include "test_temp_directory.h"
#include "ui_field_canvas.h"
#include "ui_pixel_font.h"

#include <SDL3_image/SDL_image.h>
#include <gtest/gtest.h>
#include <memory>

namespace {
ProfileState stationProfile(int at)
{
    auto p=makeNewHomeProfile("station-search",publishedContentRegistry(),kFixedHomeTownLayout);
    auto &t=p.homeFounding.town;
    t.roomId="police";
    t.hasPlayerPosition=true;
    t.playerPosition=townSupplyPoint(at);
    t.roomEnemies["police"]={};
    return p;
}
}

TEST(TownArmamentSearchTest, SixDoorsButOnlyOneTargetAndOneUnlock)
{
    raidline::test::TemporaryDirectory dir{"raidline-station-flow-"};
    ASSERT_TRUE(SaveRepository{dir.path()}.save(stationProfile(kTownPoliceGun),publishedContentRegistry().contentVersion()).succeeded);
    auto flow=std::make_unique<GameFlow>();
    flow->configurePersistence(dir.path());
    ASSERT_TRUE(flow->continueGame());
    auto &world=flow->baseWorld();
    const auto stand=[&](float x) {
        const auto size=world.playerSize();
        ASSERT_TRUE(world.restorePlayerBody({x-size.x/2,246-size.y/2},{0,-1},0,0));
    };
    for (float x : {942.f,980.f,1018.f,1056.f,1094.f,1132.f}) {
        stand(x);
        EXPECT_EQ(flow->townSupplyTarget(),x==1056 ? kTownPoliceGun : -1);
        EXPECT_FALSE(flow->cycleTownSupply(1));
    }
    stand(1056);
    EXPECT_NE(flow->townInteractionPrompt().find("按住 F"),std::string::npos);
    const auto supply=[&]{return flow->gameSession().profile().homeFounding.town.supply;};
    const auto hold=[&](int n) {
        for (int i=0;i<n;++i) {
            BaseInput f{};
            f.interactJustPressed=i==0;
            f.interactPressed=true;
            flow->updateBase(f,.05F);
        }
    };
    hold(49);
    EXPECT_GT(flow->townSupplyProgress(),.95F);
    EXPECT_FALSE(supply().opened[kTownPoliceGun]);
    flow->updateBase({},.05F);
    EXPECT_EQ(flow->townSupplyProgress(),0.f);
    hold(50);
    ASSERT_TRUE(supply().opened[kTownPoliceGun]);
    EXPECT_FALSE(supply().known[kTownPoliceGun]);
    EXPECT_FALSE(supply().opened[kTownPoliceNote]);
    EXPECT_FALSE(flow->gameSession().raidLockpickCarried());
    const auto &gun=publishedContentRegistry().item(ItemDefinitionId{std::string{townSupplyItemId(kTownPoliceGun)}});
    BaseInput reading{};
    flow->updateTownSupply(reading,RaidSearch::itemSeconds(gun)-.01F);
    ASSERT_FALSE(supply().known[kTownPoliceGun]);
    flow->updateTownSupply(reading,.03F);
    EXPECT_TRUE(supply().known[kTownPoliceGun]);
    EXPECT_NEAR(flow->townSupplyElapsed(),.02F,.0001F);
    EXPECT_EQ(supply().remaining[kTownPoliceGun],1);
    EXPECT_FALSE(supply().known[kTownPoliceMagazine]);
    reading.moveLeft=true;
    flow->updateTownSupply(reading,.1F);
    EXPECT_FLOAT_EQ(flow->townSupplyProgress(),0.F);
    EXPECT_EQ(townSupplyNextUnknown(supply(),kTownPoliceGun),kTownPoliceMagazine);
}

struct AppTownArmamentSearchTestAccess {
    static void verify(App &app,SDL_Renderer *renderer,const std::filesystem::path &dir) {
        app.renderer_=renderer;
        app.settingsPath_=dir/"settings.json";
        const auto assets=std::filesystem::path{__FILE__}.parent_path().parent_path()/"assets";
        ASSERT_TRUE(app.uiTextRenderer_.initialize(renderer));
        app.uiTextRenderer_.setRasterScale(1);
        ASSERT_TRUE(app.uiTextRenderer_.loadPixelFont(assets/UiPixelFont::asset));
        app.fieldKit_=UiFieldCanvas::create(renderer,assets);
        ASSERT_TRUE(app.fieldKit_);
        app.fieldKitReducedMotion_=true;
        for (int i=kTownPoliceNote;i<=kTownPoliceAmmo;++i) {
            const ItemDefinitionId id{std::string{townSupplyItemId(i)}};
            const auto file=i==kTownPoliceGun ? assets/"gunsmith/v1/inventory/g17.png" :
                assets/"items/town_economy_v1/inventory_r4"/(std::string{id.value()}+".png");
            auto icon=loadInventoryTexture(renderer,file);
            ASSERT_TRUE(icon.valid());
            app.catalogWeaponIcons_.insert_or_assign(id,std::move(icon));
        }
        auto &flow=app.gameFlow_;
        ASSERT_TRUE(SaveRepository{dir}.save(stationProfile(kTownPoliceGun),publishedContentRegistry().contentVersion()).succeeded);
        flow.configurePersistence(dir);
        ASSERT_TRUE(flow.continueGame());
        const auto supply=[&]{return flow.gameSession().profile().homeFounding.town.supply;};
        const auto frames=[&](int count) {
            for(int i=0;i<count;++i) {
                app.updateBase(.05F);
                app.input_.endFrame();
            }
        };
        const auto key=[&](bool down) {
            SDL_Event e{};
            e.type=down?SDL_EVENT_KEY_DOWN:SDL_EVENT_KEY_UP;
            e.key.scancode=SDL_SCANCODE_F;
            e.key.down=down;
            app.input_.handleEvent(e);
            frames(1);
        };
        const auto capture=[&](const char *stage) {
            SDL_SetRenderDrawColor(renderer,19,23,27,255);
            SDL_RenderClear(renderer);
            app.updateFieldKitMotion(.25F);
            ASSERT_TRUE(app.renderFieldKit(false));
            const auto *out=SDL_getenv("RAIDLINE_ARMAMENT_SEARCH_FRAMES");
            if (!out || !*out) return;
            const auto folder=std::filesystem::u8path(out);
            std::filesystem::create_directories(folder);
            const auto file=(folder/(std::string{stage}+".png")).u8string();
            std::unique_ptr<SDL_Surface,decltype(&SDL_DestroySurface)> pixels{
                SDL_RenderReadPixels(renderer,nullptr),SDL_DestroySurface};
            ASSERT_TRUE(pixels);
            ASSERT_TRUE(IMG_SavePNG(pixels.get(),reinterpret_cast<const char*>(file.c_str())));
        };
        const auto click=[&](int i) {
            const auto grid=app.townSupplyGrid(app.browsingTown_);
            const float unit=grid.w/townSupplySize(app.browsingTown_).width;
            const auto origin=townSupplyOrigin(i);
            const MousePosition pos{grid.x+(origin.x+.5F)*unit,grid.y+(origin.y+.5F)*unit};
            for (auto type : {InventoryPointerEventType::LeftButtonDown,InventoryPointerEventType::LeftButtonUp})
                app.handleProfileInventoryUiEvent(InventoryPointerEvent{type,pos},false);
        };
        key(true);
        frames(48);
        ASSERT_FALSE(app.inventoryOverlayState_.isOpen());
        frames(1);
        ASSERT_EQ(app.browsingTown_,kTownPoliceGun);
        key(false);
        ASSERT_FALSE(app.townSupplyCell());
        capture("locked-to-search");
        click(kTownPoliceGun);
        EXPECT_EQ(supply().remaining[kTownPoliceGun],1);
        for (int i=0;i<30 && !supply().known[kTownPoliceGun];++i) frames(1);
        ASSERT_TRUE(supply().known[kTownPoliceGun]);
        frames(5);
        ASSERT_FALSE(supply().known[kTownPoliceMagazine]);
        capture("first-known");
        click(kTownPoliceMagazine);
        EXPECT_EQ(supply().remaining[kTownPoliceMagazine],1);
        app.closeInventory();
        EXPECT_FLOAT_EQ(flow.townSupplyElapsed(),0.F);
        key(true);
        key(false);
        ASSERT_EQ(app.browsingTown_,kTownPoliceGun);
        frames(9);
        EXPECT_FALSE(supply().known[kTownPoliceMagazine]);
        frames(1);
        ASSERT_TRUE(supply().known[kTownPoliceMagazine]);
        const auto safeGrid=app.townSupplyGrid(kTownPoliceGun);
        app.profilePresentationPointer_={safeGrid.x+2.5F*safeGrid.w/8,safeGrid.y+safeGrid.h/12};
        app.uiPointerInside_=true;
        const auto mag=app.townSupplyCell(app.profilePresentationPointer_);
        ASSERT_TRUE(mag && mag->item);
        EXPECT_EQ(mag->item->magazineCapacity,15U);
        capture("magazine-known");
        click(kTownPoliceMagazine);
        EXPECT_EQ(supply().remaining[kTownPoliceMagazine],0);
        EXPECT_EQ(supply().remaining[kTownPoliceGun],1);
        frames(12);
        ASSERT_TRUE(supply().known[kTownPoliceAmmo]);
        capture("magazine-taken");
        click(kTownPoliceAmmo);
        EXPECT_EQ(supply().remaining[kTownPoliceAmmo],0);
        EXPECT_FALSE(supply().empty(kTownPoliceGun));
        EXPECT_FALSE(flow.gameSession().profile().homeFounding.town.depletedRooms.contains("police"));
        click(kTownPoliceGun);
        EXPECT_TRUE(supply().empty(kTownPoliceGun))<<app.uiMessage_;
        EXPECT_TRUE(flow.gameSession().profile().homeFounding.town.depletedRooms.contains("police"));
        capture("all-taken");
        app.closeInventory();
        EXPECT_NE(flow.townInteractionPrompt().find("空"),std::string::npos);
        auto &w=flow.baseWorld();
        const auto size=w.playerSize();
        ASSERT_TRUE(w.restorePlayerBody({740-size.x/2,258-size.y/2},{0,-1},0,0));
        ASSERT_EQ(flow.townSupplyTarget(),kTownPoliceNote);
        key(true);
        key(false);
        frames(15);
        ASSERT_TRUE(supply().known[kTownPoliceNote]);
        capture("duty-note");
        click(kTownPoliceNote);
        EXPECT_TRUE(supply().empty(kTownPoliceNote))<<app.uiMessage_;
        capture("duty-note-taken");
    }
    static void release(App &app) {
        app.releaseRenderResources();
        app.renderer_=nullptr;
    }
};

TEST(TownArmamentSearchTest, PhysicalFPartialSearchInterruptionAndManualTransfers)
{
    ASSERT_TRUE(SDL_Init(SDL_INIT_EVENTS));
    raidline::test::TemporaryDirectory dir{"raidline-station-ui-"};
    SDL_Renderer *renderer{};
    SDL_Surface *surface{};
    ASSERT_TRUE(raidline::test::createSoftwareRenderTarget(surface,renderer,1280,720));
    auto app=std::make_unique<App>();
    AppTownArmamentSearchTestAccess::verify(*app,renderer,dir.path());
    AppTownArmamentSearchTestAccess::release(*app);
    app.reset();
    SDL_DestroyRenderer(renderer);
    SDL_DestroySurface(surface);
    SDL_Quit();
}
