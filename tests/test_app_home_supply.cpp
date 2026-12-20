#include "app.h"
#include "town_scene.h"
#include "ui_town_actor_visibility.h"
#include "home_town_spatial.h"
#include <numeric>
#include "collision.h"
#include "ui_field_canvas.h"
#include "ui_pixel_font.h"
#include "town_survival_art.h"
#include "ui_town_survival.h"
#include "vfx_town_survival.h"
#include "base_emergency_power_domain.h"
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
static bool loadEnemySheet(App &app,SDL_Renderer *r) {
        const auto root=std::filesystem::path{__FILE__}.parent_path().parent_path()/"assets";
        const auto path=(root/"characters/enemy/default/enemy_default_move_horizontal_6f_1536x640.png").u8string();
        app.enemyMoveHorizontalTexture_=Texture{IMG_LoadTexture(r,reinterpret_cast<const char*>(path.c_str()))};
        return app.enemyMoveHorizontalTexture_.valid() &&
            SDL_SetTextureScaleMode(app.enemyMoveHorizontalTexture_.get(),SDL_SCALEMODE_NEAREST);
    }

    static void streetFrames(App &app,SDL_Renderer *r,const std::filesystem::path &dir,bool d3d) {
        app.renderer_=r;
        app.settingsPath_=dir/"settings.json";
        ASSERT_TRUE(app.uiTextRenderer_.initialize(r));
        app.uiTextRenderer_.setRasterScale(1);
        if(d3d) {
            ASSERT_TRUE(app.ensureIndoorObservationTargets());
            ASSERT_TRUE(app.loadTextures()) << SDL_GetError();
        } else {
            const auto root=std::filesystem::path{__FILE__}.parent_path().parent_path()/"assets";
            app.survivalArt_=std::make_shared<TownSurvivalArt>();
            ASSERT_TRUE(app.survivalArt_->load(r,root/"maps/town_survival/v1/art"));
            ASSERT_TRUE(app.playerWeaponLayer_.load(r,root));
        }
        const auto &registry=publishedContentRegistry();
        auto p=makeNewHomeProfile("street-visibility",registry,kFixedHomeTownLayout);
        ASSERT_TRUE(SaveRepository{dir}.save(p,registry.contentVersion()).succeeded);
        app.gameFlow_.configurePersistence(dir);
        ASSERT_TRUE(app.gameFlow_.continueGame());
        auto &world=app.gameFlow_.baseWorld();
        const auto size=world.playerSize();
        struct Case { const char *label; Vec2 eye; bool blocked; };
        for(const Case c: {Case{"west",{10788,2950},true},Case{"east",{11764,2950},true},
            Case{"car",{11316,3284},true},Case{"road",{11316,3400},false},
            Case{"near",{10788,3124},false},Case{"clear",{11764,3124},false},
            // Inside the PNG rectangles but clear of opaque foliage and metal.
            Case{"branches-gap",{10712,3026},false},Case{"hood-gap",{11228,3266},false}}) {
            SCOPED_TRACE(c.label);
            const auto eye=c.eye;
            ASSERT_TRUE(world.restorePlayerBody({eye.x-size.x*.5F,eye.y-size.y*.5F},{1,0},0,0));
            app.townFade_={};
            const auto render=[&](WeaponOpticMode mode,float weight,const std::string &label) {
                ASSERT_TRUE(SDL_SetRenderDrawColor(r,10,14,16,255));
                ASSERT_TRUE(SDL_RenderClear(r));
                if(mode==WeaponOpticMode::None) app.renderBaseWorld();
                else {
                    const auto view=weaponOpticProjection(mode,eye,world.worldSize(),{1280,720},{640,360},weight);
                    ASSERT_TRUE(app.renderWeaponOpticWorld(view,true,eye));
                }
                traceFrame(r,label.c_str());
            };
            render(WeaponOpticMode::None,1,c.label);
            const auto &fade=app.townFade_;
            EXPECT_EQ(fade.touching,c.blocked);
            EXPECT_EQ(!fade.holes.empty(),c.blocked);
            const auto count=fade.holes.size();
            for(const auto &h:fade.holes) {
                EXPECT_EQ((h.x|h.y|h.w)&1,0);
                EXPECT_EQ(h.h,2);
                EXPECT_LE(std::abs(h.x-int(eye.x)),66);
                EXPECT_LE(std::abs(h.y-int(eye.y)),58);
            }
            // Disable only street masks for the control. A nonzero fade state alone
            // would not catch a player or canopy redrawn opaque in a later pass.
            SDL_Rect box{576,306,128,108};
            using Pixels=std::unique_ptr<SDL_Surface,decltype(&SDL_DestroySurface)>;
            Pixels actual{SDL_RenderReadPixels(r,&box),SDL_DestroySurface};
            ASSERT_TRUE(actual);
            auto &masks=app.survivalArt_->streetMasks_;
            auto saved=std::move(masks);
            masks.clear();
            render(WeaponOpticMode::None,1,std::string(c.label)+"-control");
            masks=std::move(saved);
            Pixels control{SDL_RenderReadPixels(r,&box),SDL_DestroySurface};
            ASSERT_TRUE(control);
            ASSERT_EQ(actual->pitch,control->pitch);
            const auto *a=static_cast<const Uint8 *>(actual->pixels);
            const auto *b=static_cast<const Uint8 *>(control->pixels);
            const int difference=std::inner_product(a,a+actual->pitch*actual->h,b,0,
                std::plus<>{},std::not_equal_to<>{});
            if(c.blocked) EXPECT_GT(difference,500);
            else EXPECT_EQ(difference,0);
            if(!d3d || !c.blocked) continue;
            for(auto mode:{WeaponOpticMode::Low,WeaponOpticMode::High}) {
                int i=0;
                for(float w:{.25F,.5F,1.F,.5F,.25F}) {
                    render(mode,w,std::string(c.label)+(mode==WeaponOpticMode::Low?"-low":"-high")+std::to_string(i++));
                    EXPECT_EQ(fade.holes.size(),count);
                    EXPECT_FLOAT_EQ(fade.level,1);
                }
            }
        }
        if(!d3d) return;
        // Approach and back away from the same car. No reset between frames.
        // Redrawing a frame cannot consume simulation time a second time.
        app.townFade_={};
        int stepsIn=0,stepsOut=0;
        for(int i=0;i<=32;++i) {
            const float y=3220.F+4.F*(16-std::abs(16-i));
            ASSERT_TRUE(world.restorePlayerBody({11316-size.x*.5F,y-size.y*.5F},
                {i<16?1.F:-1.F,0},0,0));
            auto &fade=app.townFade_;
            const float last=fade.level;
            fade.tick(1.F/60);
            ASSERT_TRUE(SDL_RenderClear(r));
            app.renderBaseWorld();
            traceFrame(r,("walk-"+std::to_string(i)).c_str());
            if(fade.touching && last<.999F) ++stepsIn;
            if(!fade.touching && last>.001F) ++stepsOut;
            EXPECT_NEAR(fade.level,std::clamp(last+(fade.touching?1.F/6:-1.F/9),0.F,1.F),.0001F);
            if(i==16) EXPECT_NEAR(fade.level,1.F,.0001F);
        }
        EXPECT_EQ(stepsIn,6);
        EXPECT_EQ(stepsOut,9);
        EXPECT_FLOAT_EQ(app.townFade_.level,0);
        EXPECT_TRUE(app.townFade_.holes.empty());
    }
    static void actorFrames(App &app,SDL_Renderer *r,const std::filesystem::path &dir) {
        app.renderer_=r;
        app.settingsPath_=dir/"settings.json";
        const auto root=std::filesystem::path{__FILE__}.parent_path().parent_path()/"assets";
        ASSERT_TRUE(app.uiTextRenderer_.initialize(r));
        app.uiTextRenderer_.setRasterScale(1);
        ASSERT_TRUE(app.frontierSurfaceArt_.load(r,root.string()+"/"));
        app.survivalArt_=std::make_shared<TownSurvivalArt>();
        ASSERT_TRUE(app.survivalArt_->load(r,root/"maps/town_survival/v1/art"));
        ASSERT_TRUE(loadEnemySheet(app,r));
        app.playerAtlas_=loadPlayerAtlas(r,root);
        ASSERT_TRUE(app.playerAtlas_.valid());
        const auto &registry=publishedContentRegistry();
        const auto profile=makeNewHomeProfile("actor-visibility",registry,kFixedHomeTownLayout);
        ASSERT_TRUE(SaveRepository{dir/"actor"}.save(profile,registry.contentVersion()).succeeded);
        app.gameFlow_.configurePersistence(dir/"actor");
        ASSERT_TRUE(app.gameFlow_.continueGame());
        auto &world=app.gameFlow_.baseWorld();
        const Vec2 eye{524,475},target{394,475};
        ASSERT_TRUE(world.setTownRoom("police",eye));
        ASSERT_EQ(world.perimeterEnemies().size(),2U);
        const auto &live=world.perimeterEnemies().back();
        ASSERT_TRUE(isLowLungeEnemyVariant(live.variant()));
        const auto size=world.playerSize();
        for (const bool facing : {true,false}) {
            ASSERT_TRUE(world.restorePlayerBody({eye.x-size.x/2,eye.y-size.y/2},{facing?-1.F:1.F,0},0,0));
            ASSERT_EQ(world.enemyObservable(live.combatTargetId()),facing);
            for (const auto mode : {WeaponOpticMode::None,WeaponOpticMode::Low,WeaponOpticMode::High}) {
                const auto tag=std::string(facing?"actor-front-":"actor-rear-")+
                    (mode==WeaponOpticMode::None?"normal":mode==WeaponOpticMode::Low?"low":"high");
                SCOPED_TRACE(tag);
                const auto projection=weaponOpticProjection(mode,eye,world.worldSize(),{1280,720},{440,360});
                const auto point=projection.worldToScreen(target);
                SDL_Rect region{int(point.x)-36,int(point.y)-42,72,84};
                std::vector<Uint8> pixels;
                // Same actor, same optical projection. Only suppress the texture
                // on the control frame, so an alert outline cannot pass the test.
                for (const bool show : {false,true}) {
                    ASSERT_TRUE(SDL_SetTextureAlphaMod(app.enemyMoveHorizontalTexture_.get(),show?255:0));
                    SDL_SetRenderDrawColor(r,10,14,16,255);
                    ASSERT_TRUE(SDL_RenderClear(r));
                    if (mode==WeaponOpticMode::None) app.renderBaseWorld();
                    else ASSERT_TRUE(app.renderWeaponOpticWorld(projection,true,target));
                    if (show) traceFrame(r,tag.c_str());
                    std::unique_ptr<SDL_Surface,decltype(&SDL_DestroySurface)> frame{
                        SDL_RenderReadPixels(r,&region),SDL_DestroySurface};
                    ASSERT_TRUE(frame)<<SDL_GetError();
                    const auto *data=static_cast<const Uint8*>(frame->pixels);
                    if (!show) pixels.assign(data,data+frame->h*frame->pitch);
                    else {
                        ASSERT_EQ(pixels.size(),std::size_t(frame->h*frame->pitch));
                        const auto delta=std::inner_product(pixels.begin(),pixels.end(),data,0,
                            std::plus<>{},std::not_equal_to<>{});
                        if (facing) EXPECT_GT(delta,120);
                        else EXPECT_EQ(delta,0);
                    }
                }
            }
        }
    }
    static void traceFrame(SDL_Renderer *renderer,const char *name,bool legacy=false) {
        const char *out=SDL_getenv("RAIDLINE_TRACE_FRAMES");
        if ((!out || !*out) && legacy) out=SDL_getenv("RAIDLINE_TOWN_SUPPLY_CAPTURE");
        if (!out || !*out) return;
        const auto dir=std::filesystem::u8path(out);
        std::filesystem::create_directories(dir);
        const auto path=(dir/(std::string(name)+".png")).u8string();
        std::unique_ptr<SDL_Surface,decltype(&SDL_DestroySurface)> pixels{
            SDL_RenderReadPixels(renderer,nullptr),SDL_DestroySurface};
        ASSERT_TRUE(pixels)<<SDL_GetError();
        ASSERT_TRUE(IMG_SavePNG(pixels.get(),reinterpret_cast<const char *>(path.c_str())))<<SDL_GetError();
    }
    static void loadCandidate(App &app,SDL_Renderer *renderer,const std::filesystem::path &temporary) {
        const auto *path=SDL_getenv("RAIDLINE_VERIFY_SURVIVAL_SAVE");
        if (!path || !*path) return;
        app.renderer_=renderer;
        ASSERT_TRUE(app.loadTextures())<<SDL_GetError();
        ASSERT_TRUE(app.inventoryIconFor(ItemDefinitionId{"item.loot.canned_meal"})->valid());
        for (const auto file:{"profile.json","profile.backup.json"}) {
            const auto input=std::filesystem::u8path(path)/file;
            const auto dest=temporary/file;
            std::filesystem::create_directories(dest);
            std::filesystem::copy_file(input,dest/"profile.json");
            GameFlow copy;
            copy.configurePersistence(dest);
            ASSERT_TRUE(copy.continueGame())<<file<<copy.gameSession().persistenceMessage();
            const auto previous=copy.gameSession().profile().homeFounding.town.supply;
            ASSERT_TRUE(copy.returnToMainMenu());
            ASSERT_TRUE(copy.continueGame());
            EXPECT_EQ(previous,copy.gameSession().profile().homeFounding.town.supply);
        }
    }
    static void release(App &app) {
        app.releaseRenderResources();
        app.renderer_=nullptr;
    }
    static void verifyClock(App &app,SDL_Renderer *renderer,const std::filesystem::path &dir) {
        const auto *root=SDL_getenv("RAIDLINE_TOWN_SUPPLY_ROOT");
        const auto bundle=root && *root ? std::filesystem::u8path(root)
            : std::filesystem::path{__FILE__}.parent_path().parent_path()/"assets/maps/town_supply/v1";
        app.renderer_=renderer;
        app.settingsPath_=dir/"settings.json";
        ASSERT_TRUE(app.townSupplyArt_.load(renderer,bundle/"art"));
        ASSERT_TRUE(app.townSupplyWeather_.load(renderer,bundle));
        const auto &content=publishedContentRegistry();
        auto profile=makeNewHomeProfile("supply-aged",content,kFixedHomeTownLayout);
        const auto &plot=homePlotDefinitions(kFixedHomeTownLayout).front();
        ASSERT_TRUE(executeHomeFounding(profile,content,plot.id,kFoundingRegion,plot.corePosition,
                                       {profile.revision,"choose-home"}).succeeded);
        const auto time=advanceWorldClock(profile.worldClock,59*kWorldMinutesPerDay+66);
        static_cast<void>(synchronizeBaseWorkThrough(profile,content,time.minutesApplied));
        profile.homeFounding.town.roomId="food";
        profile.homeFounding.town.hasPlayerPosition=true;
        profile.homeFounding.town.playerPosition=townSupplyPoint(0);
        const auto check=validateProfileState(profile,content);
        ASSERT_TRUE(check.valid)<<check.message;
        ASSERT_TRUE(SaveRepository{dir/"aged"}.save(profile,content.contentVersion()).succeeded);
        app.gameFlow_.configurePersistence(dir/"aged");
        ASSERT_TRUE(app.gameFlow_.continueGame());
        const auto &stored=app.gameSession_.profile();
        ASSERT_EQ(projectWorldClock(stored.worldClock).day,60U);
        const auto &shop=*findHomeTownRoom("food");
        // Matched material control, without changing the restored clock or the
        // live weather. Native room layers only, before player and scene lighting.
        const auto *trace=SDL_getenv("RAIDLINE_TRACE_FRAMES");
        if (trace && *trace) {
            TownSupplyWeather fresh;
            ASSERT_TRUE(fresh.load(renderer,bundle));
            fresh.advance(1.F,66,true);
            ASSERT_TRUE(SDL_SetRenderDrawColor(renderer,10,14,16,255));
            ASSERT_TRUE(SDL_RenderClear(renderer));
            ASSERT_TRUE(app.townSupplyArt_.drawInterior(renderer,stored.homeFounding.town.supply,townSupplyPoint(0)));
            fresh.drawIndoor(renderer);
            traceFrame(renderer,"interior-day01-control");
            ASSERT_TRUE(SDL_RenderClear(renderer));
        }
        app.townSupplyWeather_.advance(1.F,stored.worldClock.elapsedWorldMinutes,true);
        ASSERT_LT(app.townSupplyWeather_.glassTransmission(0),1.F);
        const auto capture=[&] {
            SDL_RenderPresent(renderer);
            const SDL_Rect area{40,162,216,50}; // wall above the coolers, outside the glass
            std::unique_ptr<SDL_Surface,decltype(&SDL_DestroySurface)> frame{
                SDL_RenderReadPixels(renderer,&area),SDL_DestroySurface};
            if (!frame) return std::vector<Uint8>{};
            const auto *p=static_cast<const Uint8 *>(frame->pixels);
            return std::vector<Uint8>(p,p+frame->h*frame->pitch);
        };
        app.renderHomeTownInterior(shop);
        traceFrame(renderer,"interior-day60-restored");
        const auto aged=capture();
        ASSERT_FALSE(aged.empty());
        ASSERT_TRUE(app.townSupplyArt_.drawInterior(renderer,stored.homeFounding.town.supply,{292,274}));
        EXPECT_TRUE(aged!=capture());
        app.renderHomeTownInterior(shop);
        EXPECT_TRUE(aged==capture());
        EXPECT_EQ(stored.homeFounding.town.supply,profile.homeFounding.town.supply);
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
        ASSERT_TRUE(loadEnemySheet(app,renderer));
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
        const auto *custom=SDL_getenv("RAIDLINE_SURVIVAL_ASSETS");
        const auto assetRoot=custom && *custom ? std::filesystem::u8path(custom) : assets;
        ASSERT_TRUE(app.playerWeaponLayer_.load(renderer,assetRoot));
        app.fieldKit_=UiFieldCanvas::create(renderer,assetRoot);
        ASSERT_TRUE(app.fieldKit_);
        ASSERT_TRUE(app.uiTextRenderer_.loadPixelFont(assetRoot/UiPixelFont::asset));
        app.fieldKitReducedMotion_=true;
        const auto survival=assetRoot/"maps/town_survival/v1";
        app.survivalArt_=std::make_shared<TownSurvivalArt>();
        app.survivalVfx_=std::make_shared<VfxTownSurvival>();
        ASSERT_TRUE(app.survivalArt_->load(renderer,survival/"art"));
        ASSERT_TRUE(app.gameAudio_.survival().load(survival/"audio"));
        testing::Test::RecordProperty("modSound",1);
        ASSERT_TRUE(ui_town_survival::loadInventoryIcons(renderer,assetRoot,app.catalogWeaponIcons_));
        testing::Test::RecordProperty("modIcons",1);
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
        const auto marker=[&](Vec2 p){
            return profile.assets.create(content.item(ItemDefinitionId{"item.loot.canned_meal"}),
                BaseGroundAssetLocation{kFoundingRegion,p,"food"});
        };
        const auto side=marker({258,406}),hidden=marker({182,160});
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
        // Same camera and simulation step. Replace private fixtures with
        // different art, then remove them and the private dropped item.
        // Test the final target including the lens, not a pre-lighting copy.
        const auto verifyPrivate=[&](const char *name,auto render) {
            const auto *room=world.townRoom();
            if(!room || townPartitions(room->id).empty()) return;
            auto &layers=app.survivalArt_->rooms_.at(std::string(room->id)).layers;
            const auto original=layers;
            const auto savedFade=app.townFade_;
            const auto capture=[&]{
                app.townFade_=savedFade;
                SDL_SetRenderDrawColor(renderer,10,14,16,255);
                SDL_RenderClear(renderer);
                render();
                std::unique_ptr<SDL_Surface,decltype(&SDL_DestroySurface)> pixels{
                    SDL_RenderReadPixels(renderer,nullptr),SDL_DestroySurface};
                if(!pixels) return std::vector<Uint8>{};
                const auto *first=static_cast<const Uint8 *>(pixels->pixels);
                return std::vector<Uint8>(first,first+pixels->pitch*pixels->h);
            };
            auto &assets=const_cast<ProfileState&>(flow.gameSession().profile()).assets;
            auto &drop=std::get<BaseGroundAssetLocation>(assets.findMutable(hidden)->location);
            const auto savedDrop=drop;
            drop.townRoomId=room->id;
            const auto &zone=townPartitions(room->id).back();
            drop.position={float(zone.left+48),float(zone.back-25)};
            auto behind=[&](const auto &layer) {
                return layer.depth && layer.depth<=zone.back &&
                       layer.bounds.x>=townPartitions(room->id).front().left;
            };
            const auto normal=capture();
            EXPECT_FALSE(normal.empty());
            int changed=0;
            for(auto &layer:layers) if(behind(layer)) {
                layer.image=original.front().image;
                layer.mask.clear();
                ++changed;
            }
            EXPECT_GT(changed,0);
            const auto different=capture();
            std::erase_if(layers,behind);
            drop=savedDrop;
            const auto empty=capture();
            layers=original;
            app.townFade_=savedFade;
            EXPECT_TRUE(normal==different)<<name;
            EXPECT_TRUE(normal==empty)<<name;
            testing::Test::RecordProperty(std::string("partition_")+name,
                normal==different && normal==empty && !normal.empty() ? "equal" : "changed");
        };
        const auto snapshot=[&](const char *name, WeaponOpticMode optic=WeaponOpticMode::None){
            SDL_SetRenderDrawColor(renderer,10,14,16,255);
            ASSERT_TRUE(SDL_RenderClear(renderer));
            if (optic==WeaponOpticMode::None) {
                if(std::string_view(name).ends_with("-entry"))
                    verifyPrivate(name,[&]{app.renderBaseWorld();});
                SDL_SetRenderDrawColor(renderer,10,14,16,255);
                SDL_RenderClear(renderer);
                app.renderBaseWorld();
                if(app.inventoryOverlayState_.isOpen()){
                    app.updateFieldKitMotion(0);
                    app.renderProfileInventory(false,false,std::nullopt);
                }
            }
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
                const auto mid=view.worldToScreen({world.worldSize().x*.5F,world.worldSize().y*.5F});
                EXPECT_NEAR(mid.x,640.F,1.F);
                EXPECT_NEAR(mid.y,360.F,1.F);
                const auto before=app.townSupplyWeather_.frame();
                verifyPrivate(name,[&]{ ASSERT_TRUE(app.renderWeaponOpticWorld(view,true,world.weaponAimWorldPosition())); });
                SDL_SetRenderDrawColor(renderer,10,14,16,255);
                SDL_RenderClear(renderer);
                ASSERT_TRUE(app.renderWeaponOpticWorld(view,true,world.weaponAimWorldPosition()));
                EXPECT_EQ(before,app.townSupplyWeather_.frame());
                aim.aimDownSights=false;
                for (int i=0;i<24;++i) flow.updateBase(aim,.05F);
            }
            // Inspect the fully composited buffer. A correct room fill before
            // lighting does not guarantee the veil cannot reveal furniture.
            if (std::string_view{name}=="clothes-entry" || std::string_view{name}=="house-entry") {
                const auto camera=app.baseWorldCameraOffset();
                const bool home=std::string_view{name}=="house-entry";
                const SDL_Rect privacy{(home?368:436)-int(camera.x),-int(camera.y),home?400:204,home?204:158};
                auto *shot=SDL_RenderReadPixels(renderer,&privacy);
                ASSERT_NE(shot,nullptr);
                auto *rgba=SDL_ConvertSurface(shot,SDL_PIXELFORMAT_RGBA32);
                SDL_DestroySurface(shot);
                ASSERT_NE(rgba,nullptr);
                const auto *base=static_cast<const Uint8 *>(rgba->pixels);
                int leak=0;
                for(int y=0;y<rgba->h;++y) for(int x=0;x<rgba->w;++x){
                    const auto *p=base+y*rgba->pitch+x*4;
                    leak+=p[0]!=base[0] || p[1]!=base[1] || p[2]!=base[2];
                }
                SDL_DestroySurface(rgba);
                EXPECT_EQ(leak,0)<<name;
            }
            traceFrame(renderer,name,true);
            ASSERT_TRUE(SDL_RenderPresent(renderer));
        };
        const auto &shop=*findHomeTownRoom("food");
        const auto street=shop.doors.front().outdoorPoint;
        stand({street.x-320,street.y-237});
        step();
        snapshot("store-overview");
        stand(shop.doors.front().outdoorPoint);
        step();
        snapshot("native-street");
        tap(SDL_SCANCODE_E);
        ASSERT_EQ(world.townRoom(),nullptr);
        tap(SDL_SCANCODE_F);
        ASSERT_EQ(world.townRoom(),&shop);
#ifndef NDEBUG
        const auto toggle=[&] {
            SDL_Event event{};
            event.type=SDL_EVENT_KEY_DOWN;
            event.key.scancode=SDL_SCANCODE_F7;
            event.key.down=true;
            ASSERT_TRUE(SDL_PushEvent(&event));
            app.processEvents();
            event.type=SDL_EVENT_KEY_UP;
            event.key.down=false;
            ASSERT_TRUE(SDL_PushEvent(&event));
            app.processEvents();
        };
        toggle();
        ASSERT_TRUE(app.townContactsOpen_);
        for (const auto &[name,pos]:std::array<std::pair<const char*,Vec2>,5>{{
            {"island-near",{164,417}},{"island-far",{164,331}},{"east-far",{286,331}},
            {"island-left",{138,385}},{"island-right",{190,385}}}}) {
            stand(pos);
            snapshot(name);
        }
        toggle();
        ASSERT_FALSE(app.townContactsOpen_);
#endif
        const auto camera=app.baseWorldCameraOffset();
        EXPECT_FLOAT_EQ(camera.x,-306.F);
        EXPECT_FLOAT_EQ(camera.y,-87.F);
        const auto aim=app.baseScreenToWorld({640,360});
        EXPECT_FLOAT_EQ(aim.x,334.F);
        EXPECT_FLOAT_EQ(aim.y,273.F);
        // Toggle one real dropped item per frame pair in this isolated
        // fixture. No timer, camera or animation advances between draws.
        if(SDL_getenv("RAIDLINE_WORLD_REPLAY")) {
            for(int i=0;i<60;++i){
                stand({132.F+float(i)*1.4F,330});
                BaseInput look;
                look.aimWorldPosition=Vec2{i<30?494.F:54.F,350};
                look.aimViewport=Rect{camera,{1280,720}};
                flow.updateBase(look,1.F/60);
                app.samplePlayerWeaponPose(look,1.F/60);
                app.townFade_.tick(1.F/60);
                snapshot(("sweep-"+std::to_string(100+i)).c_str());
            }
        }
        stand({102,406});
        BaseInput sight;
        sight.aimWorldPosition=Vec2{185,282};
        sight.aimViewport=Rect{camera,{1280,720}};
        auto &records=const_cast<ProfileState&>(flow.gameSession().profile()).assets;
        const auto probe=[&](const char *name,bool scope) {
            SCOPED_TRACE(name);
            ASSERT_EQ(world.weaponOpticView().has_value(),scope);
            const auto draw=[&](std::vector<Uint32> &pixels) {
                SDL_SetRenderDrawColor(renderer,10,14,16,255);
                ASSERT_TRUE(SDL_RenderClear(renderer));
                if(scope) ASSERT_TRUE(app.renderWeaponOpticWorld(*world.weaponOpticView(),true,
                                             world.weaponAimWorldPosition()));
                else app.renderBaseWorld();
                std::unique_ptr<SDL_Surface,decltype(&SDL_DestroySurface)> img{
                    SDL_RenderReadPixels(renderer,nullptr),SDL_DestroySurface};
                ASSERT_TRUE(img);
                ASSERT_EQ(img->pitch,img->w*4);
                const auto *begin=static_cast<const Uint32*>(img->pixels);
                pixels.assign(begin,begin+img->w*img->h);
            };
            auto mask=[&](auto id){std::get<BaseGroundAssetLocation>(
                records.findMutable(id)->location).townRoomId="tools";};
            std::vector<Uint32> both,one,none;
            draw(both);
            traceFrame(renderer,name);
            EXPECT_TRUE(app.raidVisibilityV6_.visiblePoint({258,406}));
            EXPECT_FALSE(app.raidVisibilityV6_.visiblePoint({202,406}));
            EXPECT_FALSE(app.raidVisibilityV6_.visiblePoint({330,406}));
            EXPECT_TRUE(app.raidVisibilityV6_.visiblePoint({402,406}));
            EXPECT_FALSE(app.raidVisibilityV6_.visiblePoint({182,160}));
            EXPECT_FALSE(world.playerEffectsGeometry().hasLineOfSight({102,406},{258,406}));
            mask(hidden);
            draw(one);
            mask(side);
            draw(none);
            for(auto id:{side,hidden}) std::get<BaseGroundAssetLocation>(
                records.findMutable(id)->location).townRoomId="food";
            ASSERT_EQ(both.size(),one.size());
            ASSERT_EQ(one.size(),none.size());
            unsigned a=0,b=0;
            for(std::size_t i=0;i<one.size();++i) {
                a+=one[i]!=none[i];
                b+=one[i]!=both[i];
            }
            ::testing::Test::RecordProperty(name,std::to_string(a)+","+std::to_string(b));
            EXPECT_GT(a,0U);
            EXPECT_EQ(b,0U);
        };
        for(int i=0;i<20;++i) flow.updateBase(sight,.05F);
        probe("plain",false);
        for(bool high:{false,true}) {
            sight.weaponSlotJustPressed=high?EquipmentSlotKind::SecondaryWeapon:EquipmentSlotKind::PrimaryWeapon;
            flow.updateBase(sight,.05F);
            sight.weaponSlotJustPressed.reset();
            for(int i=0;i<40;++i) flow.updateBase(sight,.05F);
            sight.aimDownSights=true;
            for(int i=0;i<40 && !world.weaponOpticView();++i) flow.updateBase(sight,.01F);
            probe(high?"highOpen":"lowOpen",true);
            for(int i=0;i<30;++i) flow.updateBase(sight,.05F);
            ASSERT_EQ(world.activeWeaponOptic(),high?WeaponOpticMode::High:WeaponOpticMode::Low);
            probe(high?"high":"low",true);
            sight.aimDownSights=false;
            flow.updateBase(sight,.02F);
            probe(high?"highClose":"lowClose",true);
            for(int i=0;i<24;++i) flow.updateBase(sight,.05F);
        }
        for(auto id:{side,hidden}) std::get<BaseGroundAssetLocation>(
                records.findMutable(id)->location).townRoomId="repair";
        stand(townSupplyPoint(0));
        ASSERT_EQ(flow.townSupplyTarget(),0);
        const auto item=[&] { return flow.gameSession().profile().homeFounding.town.supply; };
        tap(SDL_SCANCODE_E);
        EXPECT_FALSE(item().opened[0]);
        tap(SDL_SCANCODE_F);
        ASSERT_TRUE(item().opened[0]);
        ASSERT_FALSE(item().known[0]);
        ASSERT_TRUE(app.inventoryOverlayState_.isOpen());
        ASSERT_FALSE(app.townSupplyCell());
        snapshot("native-search");
        app.closeInventory();
        EXPECT_EQ(flow.townSupplyProgress(),0.F);
        tap(SDL_SCANCODE_F);
        for (int i=0;i<17;++i) step();
        ASSERT_TRUE(item().known[0]);
        ASSERT_EQ(item().remaining[0],1);
        key(SDL_SCANCODE_F,true);
        for (int i=0;i<20;++i) step();
        ASSERT_EQ(item().remaining[0],1);
        const auto take=[&]{
            auto cell=app.townSupplyCell();
            ASSERT_TRUE(cell && cell->stocked);
            MousePosition p{cell->bounds.x+12,cell->bounds.y+12};
            for(auto type:{InventoryPointerEventType::LeftButtonDown,InventoryPointerEventType::LeftButtonUp})
                app.handleProfileInventoryUiEvent(InventoryPointerEvent{type,p},false);
        };
        const auto put=[&](int i) {
            const auto p=world.playerPosition(),size=world.playerSize();
            ASSERT_TRUE(flow.gameSession().operateTownSupply(i,"put",{p.x+size.x/2,p.y+size.y/2}).succeeded);
        };
        snapshot("native-found");
        take();
        ASSERT_EQ(item().remaining[0],0);
        snapshot("native-empty");
        key(SDL_SCANCODE_F,false);
        tap(SDL_SCANCODE_F);
        ASSERT_EQ(item().remaining[0],0);
        put(0);
        ASSERT_EQ(item().remaining[0],1);
        ASSERT_EQ(item().remaining[1],1);
        snapshot("native-replaced");
        // Deposit a different provision at the far edge. Click the exact
        // same cell through the real inventory event route to take it back.
        {
            const auto bag=equippedAsset(flow.gameSession().profile(),EquipmentSlotKind::Backpack);
            ASSERT_TRUE(bag);
            const auto &water=content.item(ItemDefinitionId{"item.loot.sealed_water"});
            auto &active=const_cast<ProfileState&>(flow.gameSession().profile());
            const auto dest=ProfileContainerId::compartment(*bag,0);
            const auto pos=findFirstProfileFit(active,content,dest,water,ItemOrientation::Degrees0);
            ASSERT_TRUE(pos);
            const auto id=active.assets.create(water,StoredAssetLocation{dest,*pos},2);
            const auto body=world.playerPosition(),size=world.playerSize();
            ASSERT_TRUE(flow.gameSession().operateTownSupply(0,"put",{body.x+size.x/2,body.y+size.y/2},
                0,id,std::nullopt,GridPosition{5,3}).succeeded);
            ASSERT_TRUE(flow.gameSession().operateTownSupply(0,"put",{body.x+size.x/2,body.y+size.y/2},
                0,id,std::nullopt,GridPosition{5,3}).succeeded);
            snapshot("grid-two-items");
            const auto box=app.townSupplyGrid(0);
            const MousePosition corner{box.x+box.w-14,box.y+box.h-14};
            auto target=app.townSupplyCell(corner);
            ASSERT_TRUE(target && target->item && target->item->definitionId==water.definitionId);
            for(auto type:{InventoryPointerEventType::LeftButtonDown,InventoryPointerEventType::LeftButtonUp})
                app.handleProfileInventoryUiEvent(InventoryPointerEvent{type,corner},false);
            ASSERT_EQ(item().deposits[0].size(),1U);
            EXPECT_EQ(item().deposits[0].front().quantity,1u);
            for(auto type:{InventoryPointerEventType::LeftButtonDown,InventoryPointerEventType::LeftButtonUp})
                app.handleProfileInventoryUiEvent(InventoryPointerEvent{type,corner},false);
            ASSERT_TRUE(item().deposits[0].empty());
            ASSERT_EQ(item().remaining[0],1);
        }
        app.closeInventory();
        stand(townSupplyPoint(3));
        tap(SDL_SCANCODE_F);
        for (int i=0;i<17;++i) step();
        tap(SDL_SCANCODE_F);
        take();
        app.closeInventory();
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
        if(SDL_getenv("RAIDLINE_D3D11_REPLAY")){
            const auto saved=world.playerPosition();
            for(int x=60;x<=310;x+=4) {
                const Vec2 pt{float(x),160};
                if(!townSupplyPositionValid(pt,true)) continue;
                stand(pt);
                app.townFade_.tick(1.F/60);
                snapshot(("stock-run-"+std::to_string(100+x)).c_str());
            }
            // Crossing the threshold and moving under the lintel exercise
            // separate depth layers. Record every step on both traversals.
            for(int i=0;i<=144;++i) {
                const Vec2 pt{292.F,158.F+2.F*(72-std::abs(i-72))};
                ASSERT_TRUE(townSupplyPositionValid(pt,true));
                stand(pt);
                app.townFade_.tick(1.F/60);
                snapshot(("lintel-"+std::to_string(100+i)).c_str());
                if(pt.y>=274) EXPECT_FALSE(townSupplyInStock(pt));
            }
            stand({saved.x+world.playerSize().x*.5F,saved.y+world.playerSize().y*.5F});
        }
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
        // Inventory inspection pauses the world. Wait for the first scheduled storm.
        for (int i=0;i<200 && app.townSupplyWeather_.rain()<.45F;++i) step();
        ASSERT_GT(app.townSupplyWeather_.rain(),0.F);
        snapshot("native-rain");
        if (const auto gun=equippedAsset(flow.gameSession().profile(),EquipmentSlotKind::PrimaryWeapon)) {
            ASSERT_TRUE(app.openWeaponComponentsUi(*gun));
            ASSERT_EQ(app.componentWeapon_,*gun);
            app.resetWeaponComponentsUi();
        } else FAIL()<<"missing gun";
        for (const auto id:{"house","tools","clothes"}) {
            SCOPED_TRACE(id);
            const auto &room=*findHomeTownRoom(id);
            const auto &door=room.doors.front();
            stand(door.outdoorPoint);
            step();
            ASSERT_TRUE(flow.townSupplyContext());
            snapshot((std::string(id)+"-street").c_str());
            tap(SDL_SCANCODE_F);
            ASSERT_EQ(world.townRoom(),&room);
            EXPECT_EQ(app.baseWorldCameraOffset().x,(room.size.x-1280)*.5F);
            EXPECT_EQ(app.baseWorldCameraOffset().y,(room.size.y-720)*.5F);
#ifndef NDEBUG
            toggle();
            if (room.id=="house") stand({146,399});
            snapshot((std::string(id)+"-contacts").c_str());
            toggle();
            stand(door.insidePoint);
#endif
            if (room.id=="house") {
                EXPECT_TRUE(world.perimeterEnemies().empty());
                snapshot("house-low",WeaponOpticMode::Low);
                snapshot("house-high",WeaponOpticMode::High);
            } else if(room.id=="clothes") {
                snapshot("staff-low",WeaponOpticMode::Low);
                snapshot("staff-high",WeaponOpticMode::High);
            }
            for (const auto &enemy:world.perimeterEnemies())
                for (const auto wall:room.walls) EXPECT_FALSE(isCollision(enemy.bounds(),wall));
            snapshot((std::string(id)+"-entry").c_str());
            if (SDL_getenv("RAIDLINE_D3D11_REPLAY") && !townPartitions(room.id).empty()) {
                const auto parts=townPartitions(room.id);
                int partIndex=0;
                for(const auto &part:parts) {
                    const float x=room.id=="house" ? (partIndex==0?456.F:596.F) : 572.F;
                    for(int n=0;n<=32;++n) {
                        const Vec2 at{x,float(part.front+32-4*std::min(n,32-n))};
                        if (!townBodyClear(room,{{at.x-20,at.y-26},{40,52}})) continue;
                        stand(at);
                        app.townFade_.tick(1.F/60);
                        snapshot((std::string(id)+"-pass"+std::to_string(partIndex)+"-"+std::to_string(100+n)).c_str());
                    }
                    ++partIndex;
                }
                stand(door.insidePoint);
            }
            ASSERT_TRUE(app.survivalVfx_);
            app.survivalVfx_->update(0.F,flow.gameSession().profile().homeFounding.town.survival);
            testing::Test::RecordProperty("modFx",1);
            ASSERT_TRUE(app.survivalArt_->interior(renderer,room.id,door.insidePoint));
            testing::Test::RecordProperty("modArt",1);
            for (int i=7; i<=11; ++i) {
                if (room.id!=(i<9?"house":i==9?"tools":"clothes")) continue;
                stand(townSupplyPoint(i));
                ASSERT_EQ(flow.townSupplyTarget(),i);
                tap(SDL_SCANCODE_F);
                ASSERT_TRUE(item().opened[i])<<i;
                for (int tick=0;tick<34 && !item().known[i];++tick) step();
                ASSERT_TRUE(item().known[i])<<i;
                snapshot(("slot-"+std::to_string(i)).c_str());
                if (i==7) {
                    take();
                    EXPECT_EQ(item().remaining[i],0);
                    put(i);
                    EXPECT_EQ(item().remaining[i],1);
                }
                app.closeInventory();
            }
            stand(door.insidePoint);
            tap(SDL_SCANCODE_F);
            ASSERT_EQ(world.townRoom(),nullptr);
        }
    }
};

TEST(AppTownSupplyTest, StreetCanopiesAndPatrolCarUseThePlayerReveal) {
    const bool d3d=SDL_getenv("RAIDLINE_VERIFY_STREET_D3D11")!=nullptr;
    raidline::test::TemporaryDirectory dir{"raidline-street-"};
    SDL_Window *w{};
    SDL_Renderer *r{};
    SDL_Surface *s{};
    if(d3d) {
        ASSERT_TRUE(SDL_Init(SDL_INIT_VIDEO));
        w=SDL_CreateWindow("Street",1280,720,SDL_WINDOW_HIDDEN);
        ASSERT_TRUE(w);
        r=SDL_CreateRenderer(w,"direct3d11");
        ASSERT_TRUE(r)<<SDL_GetError();
        ASSERT_STREQ(SDL_GetRendererName(r),"direct3d11");
        ASSERT_TRUE(SDL_SetRenderLogicalPresentation(r,1280,720,SDL_LOGICAL_PRESENTATION_LETTERBOX));
    } else {
        ASSERT_TRUE(SDL_Init(SDL_INIT_EVENTS));
        ASSERT_TRUE(raidline::test::createSoftwareRenderTarget(s,r,1280,720));
    }
    auto app=std::make_unique<App>();
    AppTownSupplyTestAccess::streetFrames(*app,r,dir.path(),d3d);
    AppTownSupplyTestAccess::release(*app);
    app.reset();
    SDL_DestroyRenderer(r);
    if(s) SDL_DestroySurface(s);
    if(w) SDL_DestroyWindow(w);
    SDL_Quit();
}

TEST(AppTownSupplyTest, RestoredWorldDayDrivesTheInteriorWithoutChangingContainerState) {
    ASSERT_TRUE(SDL_Init(SDL_INIT_EVENTS));
    raidline::test::TemporaryDirectory dir{"raidline-aged-supply-"};
    SDL_Renderer *renderer{};
    SDL_Surface *surface{};
    ASSERT_TRUE(raidline::test::createSoftwareRenderTarget(surface,renderer,1280,720));
    auto app=std::make_unique<App>();
    AppTownSupplyTestAccess::verifyClock(*app,renderer,dir.path());
    AppTownSupplyTestAccess::release(*app);
    app.reset();
    SDL_DestroyRenderer(renderer);
    SDL_DestroySurface(surface);
    SDL_Quit();
}

TEST(AppTownSupplyTest, IsolatedBaseRoutesPhysicalFOnlyAndHoldingCannotReturnTheItem) {
    const bool gpu=SDL_getenv("RAIDLINE_D3D11_REPLAY")!=nullptr;
    ASSERT_TRUE(SDL_Init(gpu?SDL_INIT_VIDEO:SDL_INIT_EVENTS));
    raidline::test::TemporaryDirectory dir{"raidline-native-supply-"};
    SDL_Renderer *renderer{};
    SDL_Surface *surface{};
    SDL_Window *window{};
    if(gpu) {
        window=SDL_CreateWindow("Town replay",1280,720,SDL_WINDOW_HIDDEN);
        ASSERT_TRUE(window);
        renderer=SDL_CreateRenderer(window,"direct3d11");
        ASSERT_TRUE(renderer);
        ASSERT_STREQ(SDL_GetRendererName(renderer),"direct3d11");
        RecordProperty("renderer",SDL_GetRendererName(renderer));
    } else ASSERT_TRUE(raidline::test::createSoftwareRenderTarget(surface,renderer,1280,720));
    auto app=std::make_unique<App>();
    AppTownSupplyTestAccess::loadCandidate(*app,renderer,dir.path());
    if (!::testing::Test::HasFatalFailure()) {
        AppTownSupplyTestAccess::release(*app);
        app=std::make_unique<App>();
        AppTownSupplyTestAccess::verify(*app,renderer,dir.path());
    }
    AppTownSupplyTestAccess::release(*app);
    app.reset();
    SDL_DestroyRenderer(renderer);
    SDL_DestroySurface(surface);
    if(window) SDL_DestroyWindow(window);
    SDL_Quit();
}

TEST(AppTownSupplyTest, OnlyObservedDetachedWoodSurvivesATurnAndWallsStillClip)
{
    ASSERT_TRUE(SDL_Init(SDL_INIT_EVENTS));
    SDL_Renderer *r{};
    SDL_Surface *s{};
    ASSERT_TRUE(raidline::test::createSoftwareRenderTarget(s,r,320,240));
    FieldPixelEffects fx;
    const auto walls=RaidSpaceBlockerIndex::build({320,240},{});
    ASSERT_TRUE(walls);
    HitResult hit;
    hit.shotId=8;
    hit.sceneMaterialImpact=SceneMaterialImpact{SceneImpactMaterial::WoodPallet,{152,122},{1,0},{-1,0}};
    fx.impact(hit,*walls);
    fx.advance(.1F,*walls);
    const auto count=[&](bool seen,bool clear){
        SDL_SetRenderDrawColor(r,0,0,0,255);SDL_RenderClear(r);
        fx.drawAir(r,[&](Vec2){return seen;},[&](Vec2){return clear;});
        SDL_FlushRenderer(r);
        const auto *buf=static_cast<const Uint32*>(s->pixels);
        return std::count_if(buf,buf+s->w*s->h,[&](Uint32 c){return c!=*buf;});
    };
    EXPECT_EQ(count(false,true),0);
    const auto n=count(true,true);
    EXPECT_GT(n,0);
    EXPECT_EQ(count(false,true),n);
    EXPECT_EQ(count(false,false),0);
    fx.clear();
    EXPECT_EQ(count(false,true),0);
    SDL_DestroyRenderer(r);SDL_DestroySurface(s);SDL_Quit();
}

TEST(AppTownSupplyTest, YoungPoseUsesOneGridPhaseAndLowTargetsRecoverBeyondShelves)
{
    const auto start=playerAvatarBounds({225,210},{40,52});
    for(int n=0;n<64;++n){
        const auto b=playerAvatarBounds({225.F+n,210.F+n},{40,52});
        EXPECT_FLOAT_EQ(std::fmod(b.x-start.x,2.F),0.F);
        EXPECT_FLOAT_EQ(std::fmod(b.y-start.y,2.F),0.F);
    }
    const auto &room=*findHomeTownRoom("food");
    std::vector<BallisticBlocker> boxes;
    for(auto box:room.walls) boxes.push_back({boxes.size()+1,box});
    auto walls=RaidSpaceBlockerIndex::build(room.size,boxes);
    ASSERT_TRUE(walls);
    UiRaidVisibilityV6 vis;
    const Vec2 eye{216,387};
    const auto field=makeUiVisibilityField(eye,{-1,0},1.F,3.F,eye,0,0);
    vis.prepare(field,*walls,{},.5F,{{0,0},room.size},1,"food",&room);
    EXPECT_TRUE(vis.actorSampleVisible({146,387},58));
    EXPECT_FALSE(vis.actorSampleVisible({146,387},24));
    EXPECT_TRUE(vis.actorSampleVisible({130,387},24));
    EXPECT_FALSE(vis.actorSampleVisible({130,387},9));
    EXPECT_TRUE(vis.actorSampleVisible({95,387},9));
}

TEST(AppTownSupplyTest, VeilUsesWholeWorldCellsAcrossOddCameraOffsets)
{
    ASSERT_TRUE(SDL_Init(SDL_INIT_EVENTS));
    SDL_Renderer *renderer{};
    SDL_Surface *surface{};
    ASSERT_TRUE(raidline::test::createSoftwareRenderTarget(surface,renderer,640,520));
    {
        const auto &room=*findHomeTownRoom("food");
        std::vector<BallisticBlocker> blockers;
        for (auto wall:room.walls) blockers.push_back({blockers.size()+1,wall});
        auto walls=RaidSpaceBlockerIndex::build(room.size,blockers);
        ASSERT_TRUE(walls);
        UiRaidVisibilityV6 veil;
        const auto sample=[&](int offset,std::vector<Uint32> &out) {
            SDL_SetRenderDrawColor(renderer,255,255,255,255);
            ASSERT_TRUE(SDL_RenderClear(renderer));
            const SDL_Rect view{-offset,-offset,668,546};
            ASSERT_TRUE(SDL_SetRenderViewport(renderer,&view));
            const Vec2 eye{106,382};
            const auto field=makeUiVisibilityField(eye,{1,0},1.F,3.F,eye,0,0);
            veil.prepare(field,*walls,{},0.F,{{float(offset),float(offset)},{640,520}},1,"food",&room);
            veil.drawVeil(renderer);
            SDL_Rect restored{};
            ASSERT_TRUE(SDL_GetRenderViewport(renderer,&restored));
            ASSERT_EQ(restored.x,-offset);
            ASSERT_TRUE(SDL_SetRenderViewport(renderer,nullptr));
            std::unique_ptr<SDL_Surface,decltype(&SDL_DestroySurface)> pic{
                SDL_RenderReadPixels(renderer,nullptr),SDL_DestroySurface};
            ASSERT_TRUE(pic);
            ASSERT_EQ(pic->pitch,640*4);
            const auto *data=static_cast<const Uint32*>(pic->pixels);
            const auto at=[&](int x,int y){return data[(y-offset)*640+x-offset];};
            unsigned split=0, shaded=0;
            for(int y=122;y<500;y+=2) for(int x=54;x<620;x+=2) {
                const auto p=at(x,y);
                split+=p!=at(x+1,y) || p!=at(x,y+1) || p!=at(x+1,y+1);
                shaded+=p!=at(118,382);
                out.push_back(p);
            }
            EXPECT_EQ(split,0U);
            EXPECT_GT(shaded,500U);
            EXPECT_NE(at(200,412),at(258,412));
            RecordProperty("split"+std::to_string(offset),int(split));
            AppTownSupplyTestAccess::traceFrame(renderer,offset ? "panned-grid" : "world-grid");
        };
        std::vector<Uint32> start,pan;
        sample(0,start);
        sample(3,pan);
        ASSERT_FALSE(start.empty());
        ASSERT_EQ(start.size(),pan.size());
        unsigned drift=0;
        for (std::size_t i=0;i<pan.size();++i) drift+=pan[i]!=start[i];
        EXPECT_EQ(drift,0U);
        RecordProperty("drift",int(drift));
    }
    SDL_DestroyRenderer(renderer);
    SDL_DestroySurface(surface);
    SDL_Quit();
}

TEST(AppTownSupplyTest, LiveLowLungeAndRunnerOcclusionUsesRealVariantsAndNativeColumns) {
    using namespace raidline::view;
    BaseWorld world;
    world.configureSite(kFoundingRegion.value(),{}, "survey",kFixedHomeTownLayout);
    ASSERT_TRUE(world.setTownRoom("police",{524,475}));
    ASSERT_EQ(world.perimeterEnemies().size(),2U);
    auto runner=world.perimeterEnemies().front();
    auto low=world.perimeterEnemies().back();
    ASSERT_TRUE(isRunnerEnemyVariant(runner.variant()));
    ASSERT_TRUE(isLowLungeEnemyVariant(low.variant()));
    ASSERT_EQ(low.size().x,runner.size().x);
    ASSERT_EQ(low.size().y,runner.size().y);

    // High-risk rooms do not spawn low lungers in the shop. Probe copies
    // against actual furniture without changing the live roster or saves.
    const auto &room=*findHomeTownRoom("food");
    std::vector<BallisticBlocker> boxes;
    for(auto box:room.walls) boxes.push_back({boxes.size()+1,box});
    auto walls=RaidSpaceBlockerIndex::build(room.size,boxes);
    ASSERT_TRUE(walls);
    UiRaidVisibilityV6 vis;
    const Vec2 eye{216,387};
    const auto prepare=[&](Vec2 facing){
        const auto field=makeUiVisibilityField(eye,facing,1.F,3.F,eye,0,0);
        vis.prepare(field,*walls,{},.5F,{{0,0},room.size},1,"food",&room);
    };
    prepare({-1,0});
    bool differentiated=false;
    for (int x=146;x>=115;--x) {
        const Vec2 p{float(x)-20,362};
        ASSERT_TRUE(low.setPosition(p));
        ASSERT_TRUE(runner.setPosition(p));
        const auto mask=townActorMask(runner,vis);
        if (!townActorMask(low,vis).empty() || mask.empty() || mask.full()) continue;
        EXPECT_TRUE(std::ranges::any_of(mask.rows,[](int n){return n>0 && n<TownActorMask::height;}));
        EXPECT_TRUE(std::ranges::all_of(mask.rows,[](int n){return n%2==0;}));
        differentiated=true;
        break;
    }
    EXPECT_TRUE(differentiated);
    ASSERT_TRUE(low.setPosition({80,362}));
    EXPECT_FALSE(townActorMask(low,vis).empty());
    ASSERT_TRUE(low.setPosition({174,362}));
    EXPECT_FALSE(townActorMask(low,vis).empty());
    for (int turn=0;turn<10;++turn) {
        prepare({1,0});
        EXPECT_TRUE(townActorMask(low,vis).empty());
        prepare({-1,0});
        EXPECT_FALSE(townActorMask(low,vis).empty());
    }
    ASSERT_TRUE(low.setPosition({160,135})); // Stock partition even with a clear doorway.
    EXPECT_TRUE(townActorMask(low,vis).empty());
}

TEST(AppTownSupplyTest, LiveLowLungeFinalPixelsRespectNormalAndBothLensPermissions) {
    ASSERT_TRUE(SDL_Init(SDL_INIT_EVENTS));
    raidline::test::TemporaryDirectory dir{"raidline-low-lunge-"};
    SDL_Renderer *r{};
    SDL_Surface *surface{};
    ASSERT_TRUE(raidline::test::createSoftwareRenderTarget(surface,r,1280,720));
    auto app=std::make_unique<App>();
    AppTownSupplyTestAccess::actorFrames(*app,r,dir.path());
    AppTownSupplyTestAccess::release(*app);
    app.reset();
    SDL_DestroyRenderer(r);
    SDL_DestroySurface(surface);
    SDL_Quit();
}

TEST(AppTownSupplyTest, ProjectedBoxesKeepTheirOwnFacesAndMovingShadows)
{
    auto room=*findHomeTownRoom("food");
    const auto boxes=townFurnitureIndex(room,"boxes");
    const auto left=townFurnitureIndex(room,"left");
    const auto right=townFurnitureIndex(room,"right");
    ASSERT_LT(std::max({boxes,left,right}),room.walls.size());
    // Relocate the authored props and their blockers together. The old
    // fixture implicitly treated any wall at index 7 as a box.
    for(auto &prop:room.furniture) {
        const auto n=townFurnitureIndex(room,prop.key);
        ASSERT_LT(n,room.walls.size());
        if(n==boxes) prop.bounds={{220,350},{44,46}};
        else if(n==left) prop.bounds={{270,354},{40,42}};
        else if(n==right) prop.bounds={{320,354},{40,42}};
        else prop.bounds={{float(n*25+10),20},{24,24}};
        room.walls[n]=prop.bounds;
    }
    for(std::size_t n=0;n<room.walls.size();++n)
        if(townOcclusion(room,n)==TownOcclusion::Solid)
            room.walls[n]={{float(n*25+10),20},{24,24}};
    ASSERT_EQ(townOcclusion(room,boxes),TownOcclusion::Narrow);
    ASSERT_EQ(townOcclusion(room,left),TownOcclusion::Narrow);
    ASSERT_EQ(townOcclusion(room,right),TownOcclusion::Narrow);
    std::vector<BallisticBlocker> list;
    for(auto b:room.walls) list.push_back({list.size()+1,b});
    auto geometry=RaidSpaceBlockerIndex::build(room.size,list);
    ASSERT_TRUE(geometry);
    std::unique_ptr<SDL_Surface,decltype(&SDL_DestroySurface)> canvas{
        SDL_CreateSurface(668,546,SDL_PIXELFORMAT_RGBA32),SDL_DestroySurface};
    ASSERT_TRUE(canvas);
    std::unique_ptr<SDL_Renderer,decltype(&SDL_DestroyRenderer)> renderer{
        SDL_CreateSoftwareRenderer(canvas.get()),SDL_DestroyRenderer};
    ASSERT_TRUE(renderer);
    UiRaidVisibilityV6 view;
    const SDL_Rect masks[]{{224,338,36,58},{272,342,36,52},{322,342,36,52}};
    auto red=[&](int x,int y) {
        return static_cast<Uint8*>(canvas->pixels)[y*canvas->pitch+x*4];
    };
    for(int k:{0,46,47,69,70}) {
        const Vec2 eye{154,285+1.6F*k};
        const auto field=makeUiVisibilityField(eye,{1,0},1.F,3.F,eye,0,0);
        view.prepare(field,*geometry,{},.5F,{{0,0},room.size},1,"food",&room);
        view.receiver(boxes,{masks,1});
        view.receiver(left,{masks+1,1});
        view.receiver(right,{masks+2,1});
        SDL_SetRenderDrawColor(renderer.get(),168,169,152,255);
        SDL_RenderClear(renderer.get());
        view.drawVeil(renderer.get());
        ASSERT_TRUE(SDL_FlushRenderer(renderer.get()));
        int below=0;
        for(int y=397;y<444;y+=2) for(int x=225;x<260;x+=2) below+=red(x,y)<168;
        if(k==46 || k==47) EXPECT_EQ(below,k==46?84:80);
        for(int y=339;y<396;y+=2) for(int x=225;x<260;x+=2) ASSERT_EQ(red(x,y),168);
        if(!k) {
            EXPECT_LT(red(269,409),120);
            EXPECT_NEAR(int(red(269,409)),int(red(271,409)),8);
            EXPECT_EQ(red(269,409),red(268,408));
        }
    }
}
