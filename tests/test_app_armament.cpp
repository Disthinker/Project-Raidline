#include "app.h"
#include "home_founding_domain.h"
#include "home_town_rooms.h"
#include "home_town_supply.h"
#include "save_repository.h"
#include "test_temp_directory.h"
#include "test_software_render_target.h"

#include <SDL3_image/SDL_image.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <memory>

namespace {
const auto &registry() { return publishedContentRegistry(); }

void startingProfile(const std::filesystem::path &folder) {
    const auto &plot=homePlotDefinitions(kFixedHomeTownLayout).front();
    auto p=makeNewHomeProfile("town-armament-v1",registry(),kFixedHomeTownLayout);
    ASSERT_TRUE(executeHomeFounding(p,registry(),plot.id,kFoundingRegion,plot.corePosition,
        {p.revision,"armament-trial-home"}).succeeded);
    auto &town=p.homeFounding.town;
    town.hasPlayerPosition=true;
    town.playerPosition=findHomeTownRoom("police")->doors.at(1).outdoorPoint;
    const SaveRepository repo{folder};
    ASSERT_TRUE(repo.save(p,registry().contentVersion()).succeeded);
    ++p.revision;
    ASSERT_TRUE(repo.save(p,registry().contentVersion()).succeeded);
    const auto result=repo.load(registry());
    ASSERT_EQ(result.status,SaveLoadStatus::LoadedPrimary) << result.message;
    EXPECT_FALSE(result.profile->homeFounding.town.supply.radioContact);
    EXPECT_FALSE(result.profile->homeFounding.town.depletedRooms.contains("police"));
}

void stand(BaseWorld &world,Vec2 center,Vec2 face={0,-1}) {
    const auto size=world.playerSize();
    ASSERT_TRUE(world.restorePlayerBody({center.x-size.x/2,center.y-size.y/2},face,0,0));
}

void capture(SDL_Renderer *r,const std::filesystem::path &out,const char *stage) {
    if (out.empty()) return;
    std::unique_ptr<SDL_Surface,decltype(&SDL_DestroySurface)> pixels{SDL_RenderReadPixels(r,nullptr),SDL_DestroySurface};
    ASSERT_TRUE(pixels) << SDL_GetError();
    auto path=(out/(std::string{stage}+".png")).u8string();
    ASSERT_TRUE(IMG_SavePNG(pixels.get(),reinterpret_cast<const char *>(path.c_str())));
}
}

struct AppArmamentTestAccess {
    static void run(App &a,SDL_Renderer *r,const std::filesystem::path &dir,const std::filesystem::path &out) {
        a.renderer_=r;
        a.settingsPath_=dir/"settings.json";
        ASSERT_TRUE(a.uiTextRenderer_.initialize(r));
        a.uiTextRenderer_.setRasterScale(1);
        const auto assets=std::filesystem::path{__FILE__}.parent_path().parent_path()/"assets/maps";
        auto &sound=a.gameAudio_.survival();
        ASSERT_TRUE(sound.load(assets/"town_survival/v1/audio"));
        ASSERT_TRUE(sound.loadRadio(assets/"town_armament/v1/audio"));
        if (!out.empty()) {
            ASSERT_TRUE(a.ensureIndoorObservationTargets());
            ASSERT_TRUE(a.loadTextures()) << SDL_GetError();
            a.merchantReady_=a.merchant_.init(r,a.assetRoot_);
            ASSERT_TRUE(a.merchantReady_);
        }
        auto &flow=a.gameFlow_;
        flow.configurePersistence(dir);
        ASSERT_TRUE(flow.continueGame()) << flow.gameSession().persistenceMessage();
        auto &world=flow.baseWorld();
        const auto &police=*findHomeTownRoom("police");
        const auto view=[&](const char *name) {
            if (out.empty()) return;
            SDL_SetRenderDrawColor(r,0,0,0,255);
            SDL_RenderClear(r);
            a.renderBase();
            if (flow.townRadioStep()>=0) a.renderTownRadio();
            capture(r,out,name);
        };
        ASSERT_TRUE(world.nearbyTownDoor());
        ASSERT_FALSE(flow.merchantAvailable());
        view("side-street");
        ASSERT_FALSE(flow.openBaseFacilityForManagement(BaseFacilityKind::Supply));
        BaseInput edge{};
        edge.interactJustPressed=edge.interactPressed=true;
        flow.updateBase(edge,.05F);
        ASSERT_EQ(world.townRoom(),&police);
        EXPECT_EQ(world.perimeterEnemies().size(),2U);
        view("side-entry");
        stand(world,{1056,246});
        view("at-safe");
        for(int n=0;n<50;++n) {
            auto f=edge;
            f.interactJustPressed=n==0;
            flow.updateBase(f,.05F);
        }
        const auto &town=flow.gameSession().profile().homeFounding.town;
        ASSERT_TRUE(town.supply.opened[kTownPoliceGun]) << flow.takeTownNotice();
        BaseInput none{};
        for (int i=0;i<128 && !town.supply.known[kTownPoliceAmmo];++i)
            flow.updateTownSupply(none,.05F);
        ASSERT_TRUE(town.supply.known[kTownPoliceAmmo]);
        ASSERT_TRUE(flow.gameSession().operateTownSupply(kTownPoliceGun,"take",police.searchPoint,
            0,{},std::nullopt,GridPosition{0,0}).succeeded);
        ASSERT_TRUE(town.depletedRooms.contains("police"));
        ASSERT_FALSE(flow.merchantAvailable());
        EXPECT_EQ(town.supply.remaining[kTownPoliceMagazine],1);
        view("after-gun");
        for (int slot : {kTownPoliceMagazine,kTownPoliceAmmo})
            ASSERT_TRUE(flow.gameSession().operateTownSupply(kTownPoliceGun,"take",police.searchPoint,
                  0,{},std::nullopt,townSupplyOrigin(slot)).succeeded);
        EXPECT_TRUE(town.supply.empty(kTownPoliceGun));
        view("emptied");
        stand(world,police.doors[0].insidePoint);
        flow.updateBase(edge,.05F);
        ASSERT_EQ(world.townRoom(),nullptr);
        view("front-exit");
        stand(world,{11520,3450});
        view("front-street");
        stand(world,{6400,960});
        ASSERT_TRUE(flow.townRadioReady()) << flow.townInteractionPrompt();
        const auto radio=[&] {
            SDL_Event key{};
            key.type=SDL_EVENT_KEY_DOWN;
            key.key.scancode=SDL_SCANCODE_F;
            key.key.key=SDLK_F;
            key.key.down=true;
            a.input_.handleEvent(key);
            a.updateBase(.05F);
            a.input_.endFrame();
            key.type=SDL_EVENT_KEY_UP;
            key.key.down=false;
            a.input_.handleEvent(key);
            ASSERT_EQ(flow.townRadioStep(),0);
        };
        const auto press=[&](SDL_Keycode code,bool repeat=false) {
            SDL_Event e{};
            e.type=SDL_EVENT_KEY_DOWN;
            e.key.key=code; e.key.repeat=repeat;
            ASSERT_TRUE(a.routeTownRadio(e));
            a.updateTownRadio();
        };
        const auto click=[&](float x,float y) {
            SDL_Event e{};
            e.button.button=SDL_BUTTON_LEFT;
            e.button.x=x; e.button.y=y;
            e.type=SDL_EVENT_MOUSE_BUTTON_DOWN;
            ASSERT_TRUE(a.routeTownRadio(e));
            e.type=SDL_EVENT_MOUSE_BUTTON_UP;
            ASSERT_TRUE(a.routeTownRadio(e));
            a.updateTownRadio();
        };
        const auto audible=[&] {
            std::array<float,9600> pcm{};
            sound.mix(pcm,1.F);
            return std::any_of(pcm.begin(),pcm.end(),[](float n){return n>.001F;});
        };
        ASSERT_NO_FATAL_FAILURE(radio());
        EXPECT_TRUE(audible());
        const auto rev=flow.gameSession().profile().revision;
        press(SDLK_F,true);
        EXPECT_EQ(flow.townRadioStep(),0);
        press(SDLK_F);
        click(406,610);
        EXPECT_EQ(flow.townRadioStep(),-1);
        EXPECT_EQ(flow.gameSession().profile().revision,rev);
        EXPECT_FALSE(town.supply.radioContact);
        ASSERT_NO_FATAL_FAILURE(radio());
        view("radio-open");
        click(866,610);
        press(SDLK_RETURN);
        press(SDLK_F);
        ASSERT_EQ(flow.townRadioStep(),3);
        view("radio-confirm");
        ASSERT_FALSE(flow.merchantAvailable());
        click(862,610);
        ASSERT_EQ(flow.townRadioStep(),4) << a.uiMessage_;
        EXPECT_TRUE(audible());
        EXPECT_TRUE(flow.merchantAvailable());
        EXPECT_EQ(flow.gameSession().profile().revision,rev+1);
        view("radio-done");
        click(850,567);
        EXPECT_EQ(flow.townRadioStep(),-1);
        EXPECT_FALSE(flow.townRadioReady());
        ASSERT_TRUE(flow.returnToMainMenu());
        ASSERT_TRUE(flow.continueGame());
        EXPECT_TRUE(flow.merchantAvailable());
        EXPECT_TRUE(flow.gameSession().profile().homeFounding.town.supply.radioContact);
        EXPECT_EQ(flow.gameSession().profile().homeFounding.town.supply.remaining[kTownPoliceGun],0);
        ASSERT_TRUE(flow.openBaseFacilityForManagement(BaseFacilityKind::Supply));
        view("merchant-after-reload");
        flow.closeBaseFacility();
        const auto &facilities=world.facilities();
        const auto counter=std::ranges::find(facilities,BaseFacilityKind::Supply,
            [](const auto &item){return item.kind;});
        ASSERT_NE(counter,facilities.end());
        const auto &box=counter->bounds;
        stand(world,{box.position.x+box.size.x/2,box.position.y+box.size.y+45});
        flow.updateBase(edge,.016F);
        EXPECT_EQ(flow.activeBaseFacility(),BaseFacilityKind::Supply);
        if (!out.empty() && std::filesystem::exists(out/"legacy")) {
            for (const auto *name:{"profile.json","profile.backup.json"}) {
                const auto copy=dir/"upgrade"/name;
                std::filesystem::create_directories(copy);
                std::filesystem::copy_file(out/"legacy"/name,copy/"profile.json");
                SaveRepository past{copy};
                const auto first=past.load(registry());
                ASSERT_EQ(first.status,SaveLoadStatus::LoadedPrimary) << first.message;
                ASSERT_TRUE(past.save(*first.profile,registry().contentVersion()).succeeded);
                const auto again=past.load(registry());
                ASSERT_EQ(again.status,SaveLoadStatus::LoadedPrimary);
                EXPECT_EQ(first.profile->assets.records().size(),again.profile->assets.records().size());
                EXPECT_EQ(first.profile->homeFounding.town.supply,again.profile->homeFounding.town.supply);
                EXPECT_EQ(first.profile->currency,again.profile->currency);
            }
        }
    }
    static void detach(App &a) {
        a.releaseRenderResources();
        a.renderer_=nullptr;
    }
};

TEST(TownArmamentTest, ActualPickupRadioCancelConfirmAndReload)
{
    raidline::test::TemporaryDirectory dir{"raidline-armament-"};
    ASSERT_NO_FATAL_FAILURE(startingProfile(dir.path()));
    const auto *arg=SDL_getenv("RAIDLINE_ARMAMENT_PROOF");
    const auto out=arg && *arg ? std::filesystem::u8path(arg) : std::filesystem::path{};
    SDL_Window *w{};
    SDL_Renderer *r{};
    SDL_Surface *s{};
    if (!out.empty()) {
        std::filesystem::create_directories(out/"start");
        for (const auto *name:{"profile.json","profile.backup.json"})
            std::filesystem::copy_file(dir.path()/name,out/"start"/name);
        ASSERT_TRUE(SDL_Init(SDL_INIT_VIDEO));
        w=SDL_CreateWindow("Raidline test",1280,720,SDL_WINDOW_HIDDEN);
        ASSERT_TRUE(w);
        r=SDL_CreateRenderer(w,"direct3d11");
        ASSERT_TRUE(r) << SDL_GetError();
        ASSERT_STREQ(SDL_GetRendererName(r),"direct3d11");
        ASSERT_TRUE(SDL_SetRenderLogicalPresentation(r,1280,720,SDL_LOGICAL_PRESENTATION_LETTERBOX));
    } else {
        ASSERT_TRUE(SDL_Init(SDL_INIT_EVENTS));
        ASSERT_TRUE(raidline::test::createSoftwareRenderTarget(s,r,1280,720));
    }
    auto a=std::make_unique<App>();
    AppArmamentTestAccess::run(*a,r,dir.path(),out);
    AppArmamentTestAccess::detach(*a);
    a.reset();
    SDL_DestroyRenderer(r);
    if (s) SDL_DestroySurface(s);
    if (w) SDL_DestroyWindow(w);
    SDL_Quit();
}
