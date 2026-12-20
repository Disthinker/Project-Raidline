#include "test_world_frame_probe.h"
#include "app.h"
#include "home_town_rooms.h"
#include "home_town_spatial.h"
#include "home_founding_types.h"
#include "authored_player_sprite.h"
#include "weapon_ammo_domain.h"
#include "raid_camera.h"
#include "developer_test_range.h"
#include "player_transition.h"
#include "test_temp_directory.h"
#include "save_repository.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <iostream>
#include <map>
#include <memory>
#include <set>
#include <thread>
#include <utility>
#include <stdexcept>
#include <string>
#include <string_view>

struct RaidLightConeVisibilityUiTestAccess
{
    static bool loadMuzzleTrial(App &a) {
        a.lightingConsoleEnabled_=true;
        return a.loadTextures();
    }
    static void muzzleTick(App &a,const GameplayInput &input,float dt) {
        a.gameFlow_.update(input,dt);
        a.samplePlayerWeaponPose(input,dt);
    }
    static void muzzleConsole(App &a,MousePosition at) { a.handleLightingConsoleClick(at); }
    static RaidBloodVfx &blood(App &a) { return a.raidBloodVfx_; }
    static void revisitAtRest(App &a) {
        a.clearRaidSmokePresentation();
        a.raidBloodVfx_.enterSpace("previous-room");
        a.samplePlayerWeaponPose({},0.F);
        EXPECT_EQ(a.raidBloodVfx_.spaceId_,a.gameSession_.world().activeRaidSpaceId().value());
    }
    static std::size_t bloodAir(const RaidBloodVfx &fx) { return fx.air_.size(); }
    static auto swapBloodAir(RaidBloodVfx &fx, std::vector<RaidBloodVfx::Particle> air = {}) {
        return std::exchange(fx.air_,std::move(air));
    }
    static std::map<std::pair<int,int>,std::uint8_t> bloodPixels(const RaidBloodVfx &fx) {
        std::map<std::pair<int,int>,std::uint8_t> result;
        const int size=RaidBloodVfx::tileSize;
        if (fx.active_)
            for (const auto &[coord,tile] : fx.active_->ground)
                for (int y=tile.top;y<tile.bottom;++y) for (int x=tile.left;x<tile.right;++x)
                    if (const auto alpha=tile.coverage[y*size+x])
                        result.emplace(std::pair{coord.first*size+x,coord.second*size+y},alpha);
        return result;
    }
    static void lightReceivers(App &a, float ambient) {
        a.renderMuzzleLighting(ambient,a.gameSession_.world().weaponLightWalls(),&a.raidVisibilityV6_);
    }
    static PlayerMuzzleVfx exchangeShotEffects(App &a, PlayerMuzzleVfx replacement = {}) {
        return std::exchange(a.muzzleVfx_, std::move(replacement));
    }
    static void sampleMuzzleOnly(App &a,const GameplayInput &input) {a.samplePlayerWeaponPose(input,0);}
    static bool muzzleMarkersEnabled(const App &a) {return a.muzzleCross_ && a.lightingConsoleEnabled_;}
    static auto currentMuzzle(const App &a) {return a.currentMuzzle_;}
    static auto lastMuzzle(const App &a) {return a.muzzleVfx_.last();}
    static const PlayerMuzzleVfx &smoke(const App &a) {return a.muzzleVfx_;}
    static auto& decorativeSmoke(App &a) {return a.decorativeSmoke_;}
    static auto& explosionSmoke(App &a) {return a.explosionSmoke_;}
    static auto& smokeScreen(App &a) {return a.smokeScreenVfx_;}
    static auto& fieldEffects(App &a) {return a.fieldPixelEffects_;}
    static auto& groundFire(App &a) {return a.hybridGroundFire_;}
    static void fullFrame(App &a) {a.render();}
    static auto swapCasings(App &a,std::vector<FieldPixelEffects::Casing> replacement={}) {
        return std::exchange(a.fieldPixelEffects_.casings_,std::move(replacement));
    }
    static auto casingPose(App &a) {
        const auto &casing=a.fieldPixelEffects_.casings_.back();
        return casing.sample(casing.age);
    }
    static auto footMark(App &a) {
        const auto &marks=a.fieldPixelEffects_.marks_;
        const auto it=std::find_if(marks.rbegin(),marks.rend(),[](const auto &m) {
            return m.kind==FieldPixelEffects::Kind::Water ||
                (m.kind==FieldPixelEffects::Kind::Mud && (m.direction==1.F || m.direction==-1.F));
        });
        return it==marks.rend() ? std::optional<FieldPixelEffects::Mark>{} : std::optional{*it};
    }
    static std::array<FieldFootPose,2> feetOnScreen(App &a) {
        const auto &player=a.gameSession_.world().player();
        const auto bounds=playerAvatarBounds(player.position(),{player.size(),player.size()});
        std::array<FieldFootPose,2> feet{};
        for (std::size_t i=0;i<feet.size();++i) {
            const auto &p=a.playerWeaponDraw_.soles[i];
            feet[i]={{bounds.x+p.x*bounds.w/64.F,bounds.y+p.y*bounds.h/64.F},p.y>=61.F};
        }
        return feet;
    }
    static PlayerMotionFrame authoredMotion(App &a) {return a.playerWeaponPose_.frame().motion;}
    static AuthoredGunKind authoredGun(App &a) {return a.playerWeaponPose_.frame().gun;}
    static void unequipTrialLoadout(App &a) {
        a.gameSession_.profile_.assets=AssetRegistry{};
    }
    static void hideFootAir(App &a,const std::function<void()> &paint) {
        auto &fx=a.fieldPixelEffects_;
        auto flecks=std::exchange(fx.flecks_,{});
        auto flashes=std::exchange(fx.flashes_,{});
        paint();
        fx.flecks_=std::move(flecks);
        fx.flashes_=std::move(flashes);
    }
    static void hideFieldEffects(App &a,const std::function<void()> &paint) {
        auto &fx=a.fieldPixelEffects_;
        auto marks=std::exchange(fx.marks_,{});
        auto flecks=std::exchange(fx.flecks_,{});
        auto flashes=std::exchange(fx.flashes_,{});
        auto casings=std::exchange(fx.casings_,{});
        paint();
        fx.marks_=std::move(marks);
        fx.flecks_=std::move(flecks);
        fx.flashes_=std::move(flashes);
        fx.casings_=std::move(casings);
    }
    static void populateOutdoorSmoke(App &a,Vec2 source) {
        const std::array sources{source};
        for (int i=0;i<90;++i)
            a.smokeScreenVfx_.advance(1.F/60,sources,0.F,a.gameSession_.world().raidPresentationBlockers());
    }
    static void avatarReference(App &a) {a.renderPlayer(false);}
    static bool isPointVisible(App &a,Vec2 point) {return a.raidVisibilityV6_.visiblePoint(point);}
    static std::pair<std::size_t,std::size_t> settledInfected(const RaidBloodVfx &fx) {
        if (!fx.active_) return {};
        std::size_t normal=0,ruptured=0;
        for (const auto &[id,body]:fx.active_->headDeaths)
            if (fx.seconds_>=body.settlesAt)
                ++(body.ruptured ? ruptured : normal);
        return {normal,ruptured};
    }
    static FootfallSurface footfallSurface(App &a,Vec2 p) {return a.footfallSurface(p);}
    static std::size_t poolPixels(const RaidBloodVfx &fx) {
        std::size_t count=0;
        if (fx.active_) for (const auto &[coord,tile]:fx.active_->ground)
            count+=std::ranges::count_if(tile.poolCoverage,[](auto alpha){return alpha!=0;});
        return count;
    }
    static bool smokeSupply(const App &a) {return a.developerSmokeSeconds_.has_value();}
    static void paintLightingPanel(App &a) {a.renderLightingConsole();}
    static void seedSpaceSmoke(App &a,Vec2 at) {
        a.samplePlayerMuzzle(0.F);
        a.muzzleVfx_.accept({1,at,{1,0}},at,at,3,12,{});
    }
    static void syncMuzzleSpace(App &a) {a.samplePlayerMuzzle(0.F);}
    static auto smokeWind(const App &a) {return a.lightingConsoleSmokeWind_;}
    static auto recoil(const App &a, AssetInstanceId weapon) { return a.muzzleVfx_.recoilOffset(weapon); }
    static void rangePart(App &a, AssetInstanceId weapon, WeaponComponentSlot slot, AssetInstanceId part) {
        a.windowHasInputFocus_ = true;
        a.inventoryOverlayState_.openPlayerInventory();
        ASSERT_TRUE(a.openWeaponComponentsUi(weapon));
        a.inventoryWeaponComponentsOpen_ = true;
        const auto click = [&](SDL_FRect box) {
            const Vec2 at{box.x + box.w/2, box.y + box.h/2};
            a.handleWeaponComponentsEvent(UiComponentEventKind::Down, at);
            a.handleWeaponComponentsEvent(UiComponentEventKind::Up, at);
        };
        const auto index = static_cast<std::size_t>(slot);
        ASSERT_TRUE(a.componentRows_.supported[index]);
        click(uiComponentSlot(index,a.componentRows_));
        const auto &choices = a.componentRows_.choices;
        const auto found = std::find_if(choices.begin(),choices.end(),[&](const auto &row) {return row.id == part;});
        ASSERT_NE(found,choices.end());
        const auto i = static_cast<std::size_t>(found - choices.begin());
        ASSERT_LT(i,kUiComponentPageSize);
        click(uiComponentChoiceRow(i));
        ASSERT_TRUE(a.componentActionSelected_);
        ASSERT_TRUE(a.weaponComponentPreview().canCommit) << a.weaponComponentPreview().message;
        click(uiComponentControl(UiComponentControl::Confirm));
        a.consumeProfileUiCompletions();
        a.closeWeaponComponentsUi();
        a.closeInventory();
    }
    static void feedbackWorld(App &a)
    {
        RaidWorldConfig c;
        c.lightConeObservationEnabled = true;
        c.worldSize = {1280, 720};
        c.playerSpawn = {450, 289};
        c.extractionPoint = {{1100, 600}, {100, 100}};
        c.initialEnemies = {EnemySpawn{{600, 300}, {50, 50}, 4}};
        a.gameSession_.world_ = std::make_unique<GameplayWorld>(c);
    }
    static WeaponOpticMode optic(App &a) { return a.visibleWeaponOptic(); }
    static const WeaponOpticViewProjection *opticView(App &a) { return a.visibleWeaponOpticView(); }
    static void pointerGate(App &a, bool right, bool menuOpen)
    {
        if (menuOpen)
            a.inventoryOverlayState_.openPlayerInventory();
        else
            a.closeInventory();
        SDL_Event event{};
        event.type = right ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
        event.button.button = SDL_BUTTON_RIGHT;
        event.button.down = right;
        a.input_.handleEvent(event);
        a.updateWeaponOpticPointerGate();
    }
    static bool opticAllowed(App &a) { return a.makeGameplayControls().allowWeaponOptics; }
    static void clearRecoveryWorld(App &a, Vec2 cache)
    {
        RaidWorldConfig c;
        c.lightConeObservationEnabled = true;
        c.worldSize =
            publishedContentRegistry()
                .map(a.gameSession_.profile().pendingRaid->mapDefinitionId)
                .worldSize;
        c.playerSpawn = {cache.x - 85, cache.y - 25};
        c.extractionPoint = {{c.worldSize.x - 200, c.worldSize.y - 200},
                             {100, 100}};
        a.gameSession_.world_ = std::make_unique<GameplayWorld>(c);
    }
    static GameFlow &flow(App &a) { return a.gameFlow_; }
    static void pumpPersistence(App &a, float seconds) { a.updateInventoryUiPersistence(seconds); }
    static void frame(App &a)
    {
        a.windowHasInputFocus_ = true;
        a.processEvents();
        a.update(0);
        a.input_.endFrame();
    }
    static void outdoors(App &a, std::vector<BallisticBlocker> walls = {},
                         int count = 1, bool coneEnabled = true)
    {
        RaidWorldConfig c;
        c.lightConeObservationEnabled = coneEnabled;
        c.worldSize = coneEnabled ? Vec2{1280, 720} : Vec2{2400, 1440};
        c.playerSpawn = {375, 165};
        c.extractionPoint = {{1100, 600}, {100, 100}};
        c.initialEnemies = {EnemySpawn{{500, 140}, {50, 50}, 100}};
        for (int n = 1; n < count; ++n)
            c.initialEnemies.push_back(
                EnemySpawn{{500.0F + (n % 10) * 60, 100.0F + (n / 10) * 50},
                           {50, 50},
                           100});
        if (!coneEnabled && count > 1)
            c.initialEnemies.back().position = {1800, 300};
        c.ballisticBlockers = std::move(walls);
        a.gameSession_.world_ = std::make_unique<GameplayWorld>(c);
    }
    static void opticRange(App &a, bool withWall = false, bool withTransitionMarker = false,
                          bool sideBarrel = false)
    {
        RaidWorldConfig config;
        config.lightConeObservationEnabled = true;
        config.worldSize = {2800, 1600};
        config.playerSpawn = {1184, 704};
        config.extractionPoint = {{2650, 1450}, {100, 100}};
        config.initialEnemies = {EnemySpawn{{1920, 695}, {50, 50}, 100}};
        if (sideBarrel) config.volatileBarrels.push_back({1, {1200, 812}});
        config.outdoorLayout.layoutVersion = 4;
        config.outdoorColumns = 28;
        config.outdoorRows = 16;
        config.outdoorChunkSizeCells = 1;
        config.outdoorLayout.props.push_back(
            {1, RaidOutdoorPropKind::EngineeringEquipment, RaidOutdoorPropState::Intact,
             {{1910, 780}, {82, 50}}, 0, false});
        if (withTransitionMarker)
            config.outdoorLayout.props.push_back(
                {2, RaidOutdoorPropKind::EngineeringEquipment, RaidOutdoorPropState::Intact,
                 {{1460, 780}, {80, 70}}, 0, false});
        if (withWall)
            config.ballisticBlockers.push_back({1, {{1450, 570}, {10, 345}}});
        if (withWall && sideBarrel)
            config.ballisticBlockers.push_back({2, {{1150, 758}, {100, 8}}});
        a.gameSession_.world_ = std::make_unique<GameplayWorld>(config);
        a.gameSession_.world_->setRaidDaylight(true);
    }
    static void menu(App &a, bool open)
    {
        if (open)
            a.inventoryOverlayState_.openPlayerInventory();
        else
            a.closeInventory();
    }
    static void anchor(App &a)
    {
        a.worldAimPointerAnchor_ =
            raidWorldToScreen(a.gameSession_.world().weaponAimWorldPosition(),
                              a.raidWorldCameraOffset());
    }
    static void frameSeconds(App &a, float seconds)
    {
        a.windowHasInputFocus_ = true;
        a.processEvents();
        a.update(seconds);
        a.input_.endFrame();
    }
    static bool open(App &a) { return a.inventoryOverlayState_.isOpen(); }
    static bool drag(App &a)
    {
        return a.profileInventoryInteraction_.pointerGestureActive();
    }
    static bool capture(App &a) { return a.shouldCaptureWorldPointer(); }
    static bool attach(App &a, SDL_Renderer *r)
    {
        a.renderer_ = r;
        return a.uiTextRenderer_.initialize(r);
    }
    static bool layer(App &a, const SDL_Rect &viewport)
    {
        return a.renderIndoorInformationLayer(viewport);
    }
    static bool loadGround(App &a)
    {
        const auto assets = std::filesystem::path(__FILE__).parent_path().parent_path() / "assets";
        const auto root = assets.generic_string() + "/";
        return a.frontierRoadArt_.load(a.renderer_, root) && a.frontierSurfaceArt_.load(a.renderer_, root);
    }
    static bool loadEncounterAssets(App &a)
    {
        if (!a.loadTextures()) return false;
        a.urbanWildlifeArtLoadAttempted_ = true;
        return a.urbanWildlifeArt_.load(a.renderer_, a.assetRoot_);
    }
    static const RaidUrbanWildlifeArt &birds(const App &a) { return a.urbanWildlifeArt_; }
    static void sceneWithoutBirdPixels(App &a)
    {
        // Preserve every object and the current simulation frame; remove only
        // the bird textures for the control image. Production code still runs
        // the same outdoor lighting, occlusion and compositing passes.
        auto textures = std::move(a.urbanWildlifeArt_);
        a.renderRaidWorldForPresentation();
        a.urbanWildlifeArt_ = std::move(textures);
    }
    static void scene(App &a) { a.renderRaidWorldForPresentation(); }
    static int flareBatteryPixels(App &a, SDL_Surface *surface, Vec2 at)
    {
        // Same view, same light. Only the isolated profile's dropped battery
        // changes. Sample its interior, excluding labels, outlines and halo.
        auto &profile = a.gameSession_.profile_;
        const auto &world = a.gameSession_.world();
        const auto camera = a.raidWorldCameraOffset();
        const auto p = raidWorldToScreen(at, camera);
        const SDL_Rect viewport{-static_cast<int>(camera.x),-static_cast<int>(camera.y),
                                static_cast<int>(world.raidSpaceWorldSize().x),
                                static_cast<int>(world.raidSpaceWorldSize().y)};
        a.prepareRaidVisibilityV6({camera,{1280,720}});
        const auto sample = [&] {
            EXPECT_TRUE(SDL_SetRenderViewport(a.renderer_,&viewport));
            EXPECT_TRUE(SDL_SetRenderDrawColor(a.renderer_,0,0,0,255));
            EXPECT_TRUE(SDL_RenderClear(a.renderer_));
            a.renderAlphaRaidLoot(true);
            EXPECT_TRUE(SDL_RenderPresent(a.renderer_));
            EXPECT_TRUE(SDL_SetRenderViewport(a.renderer_,nullptr));
            std::vector<Uint32> result;
            for (int y=-4;y<=4;++y) for (int x=-7;x<=7;++x) {
                Uint8 r{},g{},b{},alpha{};
                EXPECT_TRUE(SDL_ReadSurfacePixel(surface,static_cast<int>(p.x)+x,
                    static_cast<int>(p.y)+y,&r,&g,&b,&alpha));
                result.push_back((Uint32{r}<<16)|(Uint32{g}<<8)|b);
            }
            return result;
        };
        const auto before=sample();
        const auto id=profile.assets.create(publishedContentRegistry().item(
            ItemDefinitionId{"item.battery.universal"}), RaidDroppedBatteryLocation{
                profile.pendingRaid->raidId,world.activeRaidSpaceId(),at});
        const auto after=sample();
        EXPECT_TRUE(profile.assets.erase(id));
        int count{};
        for (std::size_t n=0;n<before.size();++n) count+=before[n]!=after[n];
        return count;
    }
    static void reticle(App &a) { a.renderAimCrosshair(); }
    static bool mapOpen(App &a) { return a.tacticalMapOpen_; }
    static void paint(App &a) { a.renderRaidScreen(); }
    static bool paintOptic(App &a, const WeaponOpticViewProjection &view)
    {
        const auto &world = a.gameSession_.world();
        return a.renderWeaponOpticWorld(view, false, world.weaponAimWorldPosition());
    }
    static bool paintOpticCenteredOn(App &a,const WeaponOpticViewProjection &view,Vec2 point) {
        return a.renderWeaponOpticWorld(view,false,point);
    }
    static std::array<Vec2, 2> observationTargetScales(App &a)
    {
        const auto target = SDL_GetRenderTarget(a.renderer_);
        const std::array targets{a.indoorInformationLayer_.get(), a.indoorShadowMask_.get()};
        std::array<Vec2, 2> scales{};
        for (std::size_t i = 0; i < targets.size(); ++i)
        {
            EXPECT_NE(targets[i], nullptr);
            EXPECT_TRUE(SDL_SetRenderTarget(a.renderer_, targets[i]));
            EXPECT_TRUE(SDL_GetRenderScale(a.renderer_, &scales[i].x, &scales[i].y));
        }
        EXPECT_TRUE(SDL_SetRenderTarget(a.renderer_, target));
        return scales;
    }
    static void directPaint(App &a)
    {
        a.renderBackground();
        a.renderExtractionPoint();
        a.renderRaidSpacePortal();
        a.renderBallisticBlockers();
        a.renderAlphaRaidLoot();
        a.renderEnemyAttackTelegraphs();
        a.renderEnemies();
        a.renderPlayer();
        a.renderShotPresentations();
        a.renderShotFeedbackPresentations();
        a.renderParticles();
    }
    static void enemyAlpha(App &a, Uint8 alpha)
    {
        EXPECT_TRUE(
            SDL_SetTextureAlphaMod(a.enemyMoveHorizontalTexture_.get(), alpha));
    }
    static Vec2 camera(App &a) { return a.raidWorldCameraOffset(); }
    static void detach(App &a) {
        a.releaseRenderResources();
        a.renderer_ = nullptr;
    }
    static void sprites(App &a)
    {
        const auto make = [&](Uint32 color, int width, int height)
        {
            SDL_Texture *t =
                SDL_CreateTexture(a.renderer_, SDL_PIXELFORMAT_RGBA8888,
                                  SDL_TEXTUREACCESS_STATIC, width, height);
            EXPECT_NE(t, nullptr);
            std::vector<Uint32> pixels(static_cast<std::size_t>(width) * height, color);
            EXPECT_TRUE(SDL_UpdateTexture(t, nullptr, pixels.data(), width * 4));
            EXPECT_TRUE(SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND));
            return Texture{t};
        };
        a.enemyMoveHorizontalTexture_ = make(0xEA32D2FFU, 1536, 640);
        a.playerAtlas_ = make(0x18CB88FFU, 512, 768);
    }
    static void syntheticRoom(App &a, bool large = false, bool lightingDoor = false)
    {
        auto &session = a.gameSession_;
        const auto interior = session.profile().pendingRaid->interiors.front();
        RaidWorldConfig config;
        config.lightConeObservationEnabled = true;
        config.worldSize =
            publishedContentRegistry()
                .map(session.profile().pendingRaid->mapDefinitionId)
                .worldSize;
        config.extractionPoint = {{100, 100}, {100, 100}};
        config.playerSpawn = {interior.exteriorEntrance.position.x + 20,
                              interior.exteriorEntrance.position.y + 20};
        RaidInteriorWorldConfig room;
        room.id = interior.id;
        room.displayName = interior.displayName;
        room.worldSize = large ? Vec2{2400, 1440} : interior.worldSize;
        room.exteriorEntrance = interior.exteriorEntrance;
        room.exteriorReturn = interior.exteriorReturn;
        room.interiorExit = interior.interiorExit;
        room.interiorSpawn = {375, 165};
        room.initialEnemies = {EnemySpawn{
            large ? Vec2{1400, 300} : Vec2{500, 140}, {50, 50}, 100}};
        // Deliberately thin test wall near the existing box: both legal player
        // positions remain within 72 pixels, isolating sight from old range
        // checks.
        room.ballisticBlockers = {{1, {{440, 80}, {4, 180}}}};
        if (large)
            room.ballisticBlockers.clear();
        if (lightingDoor) config.developerRange = true;
        config.interiors.push_back(room);
        session.world_ = std::make_unique<GameplayWorld>(config);
        const float half = session.world().player().size() * 0.5F;
        const auto portal = interior.exteriorEntrance;
        ASSERT_TRUE(
            const_cast<Player &>(session.world().player())
                .setPosition({portal.position.x + portal.size.x / 2 - half,
                              portal.position.y + portal.size.y / 2 - half}));
        GameplayInput enter;
        enter.interactJustPressed = true;
        session.update(enter, 0);
        ASSERT_EQ(session.world().activeRaidSpaceId(), interior.id);
    }
    static void beginDrag(App &a, AssetInstanceId id)
    {
        const auto &p = a.gameSession_.profile();
        const auto *asset = p.assets.find(id);
        const auto pos = std::get<StoredAssetLocation>(asset->location).origin;
        const auto footprint = inventoryFootprint(
            publishedContentRegistry().item(asset->definitionId),
            asset->orientation);
        ASSERT_TRUE(a.profileInventoryInteraction_.beginPointerPress(
            {id, p.revision, asset->location, 0, asset->orientation}, pos, pos,
            {680, 140}, {asset->orientation, footprint, true, {0, 0}}));
        a.profileInventoryInteraction_.updatePointerPosition({230, 530},
                                                             std::nullopt);
    }
};

namespace
{
// CTest runs individual Google Tests in separate processes. A timestamp alone
// does not reserve a directory; claim ownership before any save or cleanup.
std::filesystem::path claimUiSaveDirectory(
    std::string_view testName, std::uint64_t seed)
{
    const auto root = std::filesystem::weakly_canonical(
        std::filesystem::temp_directory_path());
    const auto stem = "raidline-cone-ui-" + std::string{testName} + "-" +
        std::to_string(seed) + "-";
    for (unsigned attempt = 0; attempt < 128; ++attempt)
    {
        const auto candidate = root / (stem + std::to_string(attempt));
        std::error_code error;
        if (std::filesystem::create_directory(candidate, error))
            return candidate;
        if (error && error != std::errc::file_exists)
            throw std::filesystem::filesystem_error{
                "could not claim UI test save directory", candidate, error};
    }
    throw std::runtime_error{"UI test save directory attempts exhausted"};
}

void removeUiSaveDirectory(const std::filesystem::path &path)
{
    std::error_code error;
    const auto root = std::filesystem::weakly_canonical(
        std::filesystem::temp_directory_path(), error);
    if (error) return;
    const auto resolved = std::filesystem::weakly_canonical(path, error);
    if (error || resolved.parent_path() != root ||
        !resolved.filename().string().starts_with("raidline-cone-ui-"))
        return;
    std::filesystem::remove_all(resolved, error);
}

TEST(RaidLightConeVisibilityUiDirectoryTest, SameSeedClaimsIndependentOwnedDirectories)
{
    const auto seed = static_cast<std::uint64_t>(
        std::chrono::steady_clock::now().time_since_epoch().count());
    const auto first = claimUiSaveDirectory("same-seed", seed);
    const auto second = claimUiSaveDirectory("same-seed", seed);
    EXPECT_NE(first, second);
    EXPECT_TRUE(std::filesystem::is_directory(first));
    EXPECT_TRUE(std::filesystem::is_directory(second));
    const auto marker = second / "owner.txt";
    { std::ofstream output{marker}; output << "second owner"; }
    removeUiSaveDirectory(first);
    EXPECT_FALSE(std::filesystem::exists(first));
    EXPECT_TRUE(std::filesystem::is_directory(second));
    EXPECT_TRUE(std::filesystem::exists(marker));
    removeUiSaveDirectory(second);
}

using A = RaidLightConeVisibilityUiTestAccess;
class RaidLightConeVisibilityUiTest : public testing::Test
{
  protected:
    std::unique_ptr<App> app;
    SDL_Window *diagnosticWindow{};
    SDL_Surface *surface{};
    SDL_Renderer *renderer{};
    AssetInstanceId box{};
    std::filesystem::path path = claimUiSaveDirectory(
        testing::UnitTest::GetInstance()->current_test_info()->name(),
        static_cast<std::uint64_t>(
            std::chrono::steady_clock::now().time_since_epoch().count()));
    GameSession &session() { return A::flow(*app).gameSession(); }
    void position(Vec2 p)
    {
        const float half = session().world().player().size() * 0.5F;
        ASSERT_TRUE(const_cast<Player &>(session().world().player())
                        .setPosition({p.x - half, p.y - half}));
    }
    void SetUp() override
    {
        SCOPED_TRACE("isolated save directory: " + path.string());
        ASSERT_TRUE(SDL_Init(SDL_INIT_EVENTS));
        auto profile =
            makeNewAlphaProfile("visibility-ui", publishedContentRegistry());
        static_cast<void>(profile.assets.create(
            publishedContentRegistry().item(
                ItemDefinitionId{"item.container.backpack_expedition"}),
            EquippedAssetLocation{EquipmentSlotKind::Backpack}));
        const auto saved = SaveRepository{path}.save(
            profile, publishedContentRegistry().contentVersion());
        ASSERT_TRUE(saved.succeeded) << saved.message;
        app = std::make_unique<App>();
        A::flow(*app).configurePersistence(path);
        ASSERT_TRUE(A::flow(*app).continueGame())
            << A::flow(*app).gameSession().persistenceMessage();
        ASSERT_TRUE(A::flow(*app).deploy(
            MapDefinitionId{"map.raid.frontier_exchange"}));
        A::syntheticRoom(*app);
        position({400, 190});
        for (const auto &[id, asset] : session().profile().assets.records())
            if (const auto *loc = std::get_if<RaidSceneContainerAssetLocation>(
                    &asset.location);
                loc && loc->spaceId == session().world().activeRaidSpaceId() && !session().isRaidPickBox(id))
                box = id;
        ASSERT_NE(box, 0U);
        surface = SDL_CreateSurface(1280, 720, SDL_PIXELFORMAT_RGBA32);
        ASSERT_NE(surface, nullptr);
        renderer = SDL_CreateSoftwareRenderer(surface);
        ASSERT_NE(renderer, nullptr);
        ASSERT_TRUE(A::attach(*app, renderer));
        A::sprites(*app);
    }
    void TearDown() override
    {
        if (app)
            A::detach(*app);
        SDL_DestroyRenderer(renderer);
        SDL_DestroySurface(surface);
        app.reset();
        SDL_DestroyWindow(diagnosticWindow);
        SDL_Quit();
        removeUiSaveDirectory(path);
    }
    void resize(int width, int height)
    {
        A::detach(*app);
        SDL_DestroyRenderer(renderer);
        SDL_DestroySurface(surface);
        surface = SDL_CreateSurface(width, height, SDL_PIXELFORMAT_RGBA32);
        ASSERT_NE(surface, nullptr);
        renderer = SDL_CreateSoftwareRenderer(surface);
        ASSERT_NE(renderer, nullptr);
        ASSERT_TRUE(SDL_SetRenderLogicalPresentation(renderer, 1280, 720,
                                                     SDL_LOGICAL_PRESENTATION_LETTERBOX));
        ASSERT_TRUE(A::attach(*app, renderer));
        A::sprites(*app);
    }
    void useD3D11IfRequested()
    {
        if (!std::getenv("RAIDLINE_VERIFY_D3D11_VIEWPORT")) return;
        ASSERT_TRUE(SDL_InitSubSystem(SDL_INIT_VIDEO));
        diagnosticWindow = SDL_CreateWindow("Viewport regression", surface->w, surface->h, SDL_WINDOW_HIDDEN);
        ASSERT_NE(diagnosticWindow, nullptr);
        A::detach(*app);
        SDL_DestroyRenderer(renderer);
        renderer = SDL_CreateRenderer(diagnosticWindow, "direct3d11");
        ASSERT_NE(renderer, nullptr) << SDL_GetError();
        ASSERT_TRUE(SDL_SetRenderLogicalPresentation(renderer, 1280, 720,
                                                     SDL_LOGICAL_PRESENTATION_LETTERBOX));
        ASSERT_TRUE(A::attach(*app, renderer));
        A::sprites(*app);
    }
    void key(SDL_Scancode key)
    {
        SDL_Event e{};
        e.type = SDL_EVENT_KEY_DOWN;
        e.key.scancode = key;
        e.key.down = true;
        ASSERT_TRUE(SDL_PushEvent(&e));
        e.type = SDL_EVENT_KEY_UP;
        e.key.down = false;
        ASSERT_TRUE(SDL_PushEvent(&e));
        A::frame(*app);
    }
    bool enemyPixel(int x, int y)
    {
        Uint8 r{}, g{}, b{}, a{};
        EXPECT_TRUE(SDL_ReadSurfacePixel(surface, x, y, &r, &g, &b, &a));
        return r > 210 && g < 90 && b > 180;
    }
    std::array<Uint8, 4> logicalPixel(Vec2 pixel)
    {
        std::array<Uint8, 4> rgba{};
        const float scale = static_cast<float>(surface->w) / 1280.0F;
        EXPECT_TRUE(SDL_ReadSurfacePixel(surface,
            static_cast<int>(std::lround(pixel.x * scale)),
            static_cast<int>(std::lround(pixel.y * scale)),
            &rgba[0], &rgba[1], &rgba[2], &rgba[3]));
        return rgba;
    }
    bool projectedEnemyPixel(Vec2 pixel)
    {
        const auto rgba = logicalPixel(pixel);
        return rgba[0] > 210 && rgba[1] < 90 && rgba[2] > 180;
    }
    void expectOrdinaryObservationTargetScales()
    {
        const auto scales = A::observationTargetScales(*app);
        for (const auto scale : scales)
        {
            EXPECT_FLOAT_EQ(scale.x, 1.0F);
            EXPECT_FLOAT_EQ(scale.y, 1.0F);
        }
    }
    void paint()
    {
        SDL_SetRenderViewport(renderer, nullptr);
        SDL_SetRenderClipRect(renderer, nullptr);
        SDL_SetRenderDrawColor(renderer, 17, 20, 18, 255);
        ASSERT_TRUE(SDL_RenderClear(renderer));
        A::paint(*app);
        if (diagnosticWindow) {
            std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> frame{
                SDL_RenderReadPixels(renderer, nullptr), SDL_DestroySurface};
            ASSERT_NE(frame, nullptr);
            ASSERT_TRUE(SDL_BlitSurface(frame.get(), nullptr, surface, nullptr));
        }
        ASSERT_TRUE(SDL_RenderPresent(renderer));
    }
};

void face(GameSession &session, Vec2 target)
{
    GameplayInput i;
    i.aimWorldPosition = target;
    i.aimWorldBounds = Rect{{}, session.world().raidSpaceWorldSize()};
    const_cast<GameplayWorld &>(session.world()).update(i, 0);
    const auto actual = session.world().weaponAimWorldPosition();
    i.aimMotionDelta = Vec2{target.x - actual.x, target.y - actual.y};
    const_cast<GameplayWorld &>(session.world()).update(i, 0);
}
void saveConeImage(SDL_Surface *surface, const char *name)
{
    if (const char *dir = std::getenv("RAIDLINE_LIGHT_CONE_QA_DIR"))
    {
        std::filesystem::create_directories(dir);
        EXPECT_TRUE(SDL_SaveBMP(
            surface, (std::filesystem::path{dir} / name).string().c_str()));
    }
}
TEST_F(RaidLightConeVisibilityUiTest, StockThresholdOwnsEntireDropEvenWhenHaloStraddlesDoor)
{
    ASSERT_NO_FATAL_FAILURE(useD3D11IfRequested());
    BaseWorld base;
    base.configureSite(kFoundingRegion.value(), {}, "survey", kFixedHomeTownLayout);
    const auto *room = findHomeTownRoom("food");
    ASSERT_NE(room, nullptr);
    const Vec2 hall{292,327}, stock{292,220};
    ASSERT_TRUE(base.setTownRoom(room->id, hall));
    base.setTownSupplyDoor(true);
    const auto &walls = base.playerEffectsGeometry();
    UiRaidVisibilityV6 view;
    for (bool outside : {true, false}) {
        const auto from = outside ? hall : stock;
        const auto field = makeUiVisibilityField(from, {0, outside ? -1.F : 1.F},
            1.F, 1.F, from, 0.F, 0.F);
        view.prepare(field, walls, {}, 1.F, {{0,0},room->size},
            base.observationKey().geometryRevision, base.activeSpaceId().value(), room);
        for (const float y : {273.F, 274.F, 275.F}) {
            SCOPED_TRACE(::testing::Message() << "hall " << outside << " centre " << y);
            const bool sameRoom = townRoomVisible(room->id, from, {292, y});
            const auto draw = [&](float h) {
                const Rect icon{{271.F,y-h*.5F},{42.F,h}};
                EXPECT_TRUE(SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE));
                EXPECT_TRUE(SDL_SetRenderDrawColor(renderer, 0,0,0,255));
                EXPECT_TRUE(SDL_RenderClear(renderer));
                const bool full = view.drawItem(renderer, icon, [&](const SDL_FRect &area) {
                    EXPECT_TRUE(SDL_SetRenderDrawColor(renderer,255,191,71,255));
                    EXPECT_TRUE(SDL_RenderFillRect(renderer,&area));
                });
                EXPECT_FALSE(full); // A clipped label must remain hidden on either side.
                SDL_Rect clip{270,230,44,90};
                auto *image = SDL_RenderReadPixels(renderer, &clip);
                ASSERT_NE(image, nullptr);
                int lit{};
                for (int iy=0;iy<image->h;++iy) for (int ix=0;ix<image->w;++ix) {
                    Uint8 r{},g{},b{},a{};
                    if (!SDL_ReadSurfacePixel(image,ix,iy,&r,&g,&b,&a)) {
                        ADD_FAILURE() << SDL_GetError();
                        break;
                    }
                    lit += r>20;
                }
                SDL_DestroySurface(image);
                EXPECT_EQ(lit>0, sameRoom) << lit;
            };
            draw(42.F);  // can plus the 5px selection border
            draw(76.F);  // rotated tall loot
        }
    }
}

TEST_F(RaidLightConeVisibilityUiTest, OutdoorsUsesConeAndShowsEntireOwnAvatar)
{
    A::outdoors(*app);
    face(session(), {800, 190});
    paint();
    EXPECT_TRUE(enemyPixel(525, 165));
    saveConeImage(surface, "day-front.bmp");
    Uint8 r{}, g{}, b{}, a{};
    ASSERT_TRUE(SDL_ReadSurfacePixel(surface, 385, 190, &r, &g, &b, &a));
    EXPECT_GT(g, 150);
    face(session(), {100, 190});
    paint();
    EXPECT_FALSE(enemyPixel(525, 165));
    ASSERT_TRUE(SDL_ReadSurfacePixel(surface, 415, 190, &r, &g, &b, &a));
    EXPECT_GT(g, 150);
    ASSERT_TRUE(SDL_ReadSurfacePixel(surface, 600, 400, &r, &g, &b, &a));
    EXPECT_GT(r + g + b, 0);
    saveConeImage(surface, "day-back.bmp");
}
TEST_F(RaidLightConeVisibilityUiTest,
       NightRangeAndPartialSideEdgeAreClippedInPixels)
{
    A::outdoors(*app);
    face(session(), {800, 190});
    const_cast<GameplayWorld &>(session().world()).setRaidDaylight(false);
    GameplayInput i;
    i.aimWorldPosition = Vec2{800, 190};
    const_cast<GameplayWorld &>(session().world()).update(i, 0.5F);
    ASSERT_TRUE(const_cast<Enemy &>(session().world().enemies().front())
                    .setPosition({500, 140}));
    paint();
    EXPECT_TRUE(enemyPixel(525, 165));
    saveConeImage(surface, "night-front.bmp");
    // Apex to the right of the actor: a daytime half-plane must not render its
    // rear half.
    position({525, 300});
    face(session(), {900, 300});
    const_cast<GameplayWorld &>(session().world()).setRaidDaylight(true);
    i.aimWorldPosition = Vec2{900, 300};
    const_cast<GameplayWorld &>(session().world()).update(i, 0.5F);
    ASSERT_TRUE(const_cast<Enemy &>(session().world().enemies().front())
                    .setPosition({500, 140}));
    paint();
    EXPECT_FALSE(enemyPixel(510, 165));
    EXPECT_TRUE(enemyPixel(540, 165));
    saveConeImage(surface, "partial-sector.bmp");
}
TEST_F(RaidLightConeVisibilityUiTest, FlareExtendsDistantLootOnlyWithCurrentUnblockedLight)
{
    const auto &definition=publishedContentRegistry().item(kThrownIlluminationItemId);
    ASSERT_TRUE(definition.thrownIlluminationUse);
    const auto use=*definition.thrownIlluminationUse;
    for (bool indoor : {true,false}) {
        SCOPED_TRACE(indoor ? "weak interior" : "night exterior");
        if (indoor) {
            // Allow the real F8 leaf toggle, without overriding the scene ambient.
            ASSERT_NO_FATAL_FAILURE(A::syntheticRoom(*app,true,true));
        } else A::outdoors(*app);
        auto &world=const_cast<GameplayWorld &>(session().world());
        ASSERT_TRUE(session().profile().pendingRaid);
        const Vec2 eye{300,300}, target{indoor ? 880.F : 1010.F,300};
        position(eye);
        world.setRaidDaylight(false);
        if (!indoor) {
            // Complete the normal half-second day/night transition.
            for (int n=0;n<6;++n) world.update(GameplayInput{},.1F);
        }
        face(session(),target);
        ASSERT_EQ(world.spaceLightEnvironment(),indoor ? RaidLightEnvironment::WeakIndoor :
                                                       RaidLightEnvironment::NightOutdoor);
        ASSERT_EQ(world.weaponLightReach(),0.F);
        const auto check=[&](const char *phase,bool expected) {
            SCOPED_TRACE(phase);
            ASSERT_EQ(world.raidObservation().pointVisible(target),expected)
                << "The simulation must independently authorize the item";
            const int pixels=A::flareBatteryPixels(*app,surface,target);
            EXPECT_EQ(pixels>0,expected) << "changed battery pixels: " << pixels;
        };
        check("unlit",false);
        auto landing=queryThrownIlluminationLanding(eye,{745,300},world.activeRaidSpaceId(),
                                                    use,world.raidPresentationBlockers());
        ASSERT_TRUE(landing);
        landing->effectIdentity="visibility-armed-flare";
        ThrownIlluminationRuntime light;
        ASSERT_TRUE(light.start(*landing));
        world.commitThrownIllumination(light);
        check("flight",false);
        light.advance(use.flightSeconds+.01F);
        ASSERT_TRUE(light.source());
        world.commitThrownIllumination(light);
        check("lit",true);
        if (indoor) {
            const Rect door{{800,240},{12,120}};
            ASSERT_TRUE(world.toggleDeveloperLightingDoor(door));
            check("closed",false);
            ASSERT_TRUE(world.toggleDeveloperLightingDoor(door));
            check("reopened",true);
        }
        RaidSmokeRuntime smoke;
        const SmokeUseDefinition cloud{};
        ASSERT_TRUE(smoke.start({eye,{510,300},world.activeRaidSpaceId(),cloud}));
        smoke.advance(cloud.flightSeconds+.01F);
        world.commitSmoke(smoke);
        ASSERT_TRUE(world.smokeBlocksSight(eye,target));
        check("smoke",false);
        smoke.advance(cloud.durationSeconds);
        world.commitSmoke(smoke);
        light.advance(cloud.flightSeconds+.01F+cloud.durationSeconds);
        ASSERT_TRUE(light.source());
        world.commitThrownIllumination(light);
        check("smoke gone",true);
        light.advance(use.durationSeconds);
        ASSERT_TRUE(light.expiredLastAdvance());
        world.commitThrownIllumination(light);
        check("expired",false);
    }
}

TEST_F(RaidLightConeVisibilityUiTest, OutdoorWallHidesActorWithoutRemovingIt)
{
    A::outdoors(*app, {{1, {{440, 80}, {4, 180}}}});
    face(session(), {800, 190});
    paint();
    EXPECT_FALSE(enemyPixel(525, 165));
    EXPECT_EQ(session().world().enemies().size(), 1U);
    saveConeImage(surface, "outdoor-wall.bmp");
    position({470, 190});
    face(session(), {800, 190});
    paint();
    EXPECT_TRUE(enemyPixel(525, 165));
    saveConeImage(surface, "outdoor-revealed.bmp");
}
TEST_F(RaidLightConeVisibilityUiTest,
       ActualMenuMouseCannotScanWorldAndCloseKeepsReticle)
{
    A::outdoors(*app);
    face(session(), {800, 190});
    const auto before = session().world().raidObservationKey();
    const auto reticle = session().world().weaponAimWorldPosition();
    A::anchor(*app);
    key(SDL_SCANCODE_TAB);
    ASSERT_TRUE(A::open(*app));
    SDL_Event e{};
    e.type = SDL_EVENT_MOUSE_MOTION;
    e.motion.x = 100;
    e.motion.y = 650;
    e.motion.xrel = -600;
    e.motion.yrel = 500;
    ASSERT_TRUE(SDL_PushEvent(&e));
    A::frameSeconds(*app, 0.05F);
    const auto locked = session().world().raidObservationKey();
    EXPECT_FLOAT_EQ(locked.direction.x, before.direction.x);
    EXPECT_FLOAT_EQ(locked.direction.y, before.direction.y);
    EXPECT_FLOAT_EQ(session().world().weaponAimWorldPosition().x, reticle.x);
    key(SDL_SCANCODE_TAB);
    ASSERT_FALSE(A::open(*app));
    EXPECT_FLOAT_EQ(session().world().weaponAimWorldPosition().x, reticle.x);
    EXPECT_FALSE(session().world().shotFiredLastUpdate());
}
TEST_F(RaidLightConeVisibilityUiTest,
       ContainerFacingLossCancelsQueuedDragBeforeAnyMutation)
{
    position({400, 190});
    face(session(), {410, 190});
    ASSERT_TRUE(session().raidSceneContainerAvailable(box));
    key(SDL_SCANCODE_F);
    ASSERT_TRUE(A::open(*app));
    session().advanceRaidSearch(10.F);
    const auto item = assetsInContainer(session().profile(),
                                        ProfileContainerId::compartment(box, 0))
                          .front()
                          ->instanceId;
    A::beginDrag(*app, item);
    ASSERT_TRUE(A::drag(*app));
    const auto hash = profileStateFingerprint(session().profile());
    // Simulate the current runtime observation changing before queued release.
    position({380, 190});
    face(session(), {100, 190});
    SDL_Event e{};
    e.type = SDL_EVENT_MOUSE_BUTTON_UP;
    e.button.button = SDL_BUTTON_LEFT;
    e.button.x = 230;
    e.button.y = 530;
    ASSERT_TRUE(SDL_PushEvent(&e));
    A::frame(*app);
    EXPECT_FALSE(A::open(*app));
    EXPECT_FALSE(A::drag(*app));
    EXPECT_EQ(profileStateFingerprint(session().profile()), hash);
}

TEST_F(RaidLightConeVisibilityUiTest,
       LostCacheHoldStopsOnFacingLossAndFinalOpenRechecks)
{
    ASSERT_TRUE(session().activeQuitAlphaRaid());
    ASSERT_FALSE(session().profile().lostRaidRecords.empty());
    const auto record = session().profile().lostRaidRecords.begin()->first;
    ASSERT_TRUE(session().deployAlpha(
        9917, MapDefinitionId{"map.raid.frontier_exchange"}, {}, record));
    const auto recovery = *session().profile().pendingRaid->selfRecovery;
    ASSERT_GT(recovery.cachePosition.x, 85);
    A::clearRecoveryWorld(*app, recovery.cachePosition);
    GameplayInput i;
    i.aimWorldPosition = recovery.cachePosition;
    i.aimWorldBounds = Rect{{}, session().world().raidSpaceWorldSize()};
    i.interactPressed = true;
    session().update(i, 0);
    const auto current = session().world().raidObservationKey();
    ASSERT_TRUE(session().raidSelfRecoveryProjection()->interactionInRange)
        << "cache=" << recovery.cachePosition.x << ","
        << recovery.cachePosition.y << " observer=" << current.observer.x << ","
        << current.observer.y << " direction=" << current.direction.x << ","
        << current.direction.y
        << " health=" << session().world().player().health()
        << " geometry=" << session().world().raidObservation().validGeometry()
        << " valid=" << session().world().raidObservation().valid
        << " observed="
        << session().world().raidBoundsObservable(
               {{recovery.cachePosition.x - 30, recovery.cachePosition.y - 22},
                {60, 44}})
        << " params=" << current.angleDegrees << "," << current.maximumDistance
        << " active=" << session().world().raidSession().isActive();
    session().update(i, recovery.interactionDurationSeconds / 2);
    ASSERT_GT(session().raidSelfRecoveryProjection()->interactionProgress, 0);
    ASSERT_FALSE(session().profile().pendingRaid->selfRecovery->opened);
    i.aimWorldPosition =
        Vec2{recovery.cachePosition.x - 600, recovery.cachePosition.y};
    session().update(i, 0);
    EXPECT_FALSE(session().raidSelfRecoveryProjection()->interactionInRange);
    EXPECT_FLOAT_EQ(session().raidSelfRecoveryProjection()->interactionProgress,
                    0);
    EXPECT_FALSE(session().profile().pendingRaid->selfRecovery->opened);
    i.aimWorldPosition = recovery.cachePosition;
    session().update(i, recovery.interactionDurationSeconds + 0.01F);
    EXPECT_TRUE(session().profile().pendingRaid->selfRecovery->opened);
}
TEST_F(RaidLightConeVisibilityUiTest,
       ActualSoftwareDrawingWithThirtyTwoAndHundredActors)
{
    for (int count : {32, 100})
    {
        A::outdoors(*app, {}, count);
        face(session(), {900, 190});
        ASSERT_EQ(session().world().enemies().size(),
                  static_cast<std::size_t>(count));
        paint();
        const auto builds = session().world().indoorObservationBuildCount();
        std::vector<double> samples;
        const int frames = std::getenv("RAIDLINE_LIGHT_CONE_QA_DIR") ? 30 : 1;
        for (int n = 0; n < frames; ++n)
        {
            const auto start = std::chrono::steady_clock::now();
            paint();
            samples.push_back(std::chrono::duration<double, std::milli>(
                                  std::chrono::steady_clock::now() - start)
                                  .count());
        }
        EXPECT_EQ(session().world().indoorObservationBuildCount(), builds);
        if (const char *dir = std::getenv("RAIDLINE_LIGHT_CONE_QA_DIR"))
        {
            std::sort(samples.begin(), samples.end());
            std::ofstream metrics{std::filesystem::path{dir} /
                                      "software-draw-performance.csv",
                                  std::ios::app};
            metrics
                << count << ',' << frames << ','
                << samples[static_cast<std::size_t>(std::ceil(frames * 0.95)) -
                           1]
                << ',' << samples.back() << ',' << 0 << '\n';
            saveConeImage(surface,
                          count == 32 ? "actors-32.bmp" : "actors-100.bmp");
        }
    }
}
TEST_F(RaidLightConeVisibilityUiTest,
       ActualLethalHeadFeedbackPixelsStayVisibleThenHideWithSource)
{
    A::feedbackWorld(*app);
    auto &world = const_cast<GameplayWorld &>(session().world());
    auto weapon = *itemDefinition(ItemId::Rifle).weaponUse;
    weapon.baseDamage = 4;
    auto handling = deriveWeaponHandling(weapon);
    handling.minimumSpreadDegrees = handling.maximumSpreadDegrees = 0;
    world.configureWeaponFire(weapon, handling, false);
    GameplayInput i;
    i.aimWorldPosition = Vec2{625, 305};
    i.aimWorldBounds = Rect{{}, world.raidSpaceWorldSize()};
    world.update(i, 0);
    i.fireJustPressed = true;
    world.update(i, 0.001F);
    i.fireJustPressed = false;
    for (int n = 0; n < 100 && world.hitResultsLastUpdate().empty(); ++n)
        world.update(i, 0.001F);
    ASSERT_FALSE(world.hitResultsLastUpdate().empty());
    ASSERT_TRUE(world.hitResultsLastUpdate().front().targetKilled);
    ASSERT_EQ(world.hitResultsLastUpdate().front().semantic,
              HitSemantic::Headshot);
    const auto specialPixels = [&]
    {
        const auto point = world.weaponAimWorldPosition();
        int count{};
        for (int y = static_cast<int>(point.y) - 7;
             y <= static_cast<int>(point.y) + 7; ++y)
            for (int x = static_cast<int>(point.x) - 7;
                 x <= static_cast<int>(point.x) + 7; ++x)
            {
                Uint8 r{}, g{}, b{}, a{};
                EXPECT_TRUE(
                    SDL_ReadSurfacePixel(surface, x, y, &r, &g, &b, &a));
                if (r > 240 && g > 170 && g < 210 && b > 55 && b < 90)
                    ++count;
            }
        return count;
    };
    paint();
    EXPECT_GT(specialPixels(), 0);
    saveConeImage(surface, "visible-lethal-feedback.bmp");
    face(session(), {200, 305});
    paint();
    EXPECT_GT(world.hitFeedbackPresentation().remainingSeconds, 0);
    EXPECT_EQ(specialPixels(), 0);
    saveConeImage(surface, "hidden-feedback.bmp");
}
TEST_F(RaidLightConeVisibilityUiTest,
       UnscopedOutdoorRetainsFullObservationAndOriginalPresentation)
{
    A::outdoors(*app, {}, 2, false);
    face(session(), {100, 190});
    EXPECT_FALSE(session().world().lightConeObservationEnabled());
    EXPECT_FLOAT_EQ(session().world().raidObservationKey().angleDegrees, 360);
    paint();
    EXPECT_TRUE(enemyPixel(525, 165));
    const auto sample = [&]
    {
        std::vector<Uint32> pixels;
        for (int y = 68; y < 90; ++y)
            for (int x = 20; x < 550; ++x)
            {
                Uint8 r{}, g{}, b{}, a{};
                EXPECT_TRUE(
                    SDL_ReadSurfacePixel(surface, x, y, &r, &g, &b, &a));
                pixels.push_back((static_cast<Uint32>(r) << 24) |
                                 (static_cast<Uint32>(g) << 16) |
                                 (static_cast<Uint32>(b) << 8) | a);
            }
        return pixels;
    };
    const auto oldCounter = sample();
    auto &enemy = const_cast<Enemy &>(session().world().enemies().back());
    static_cast<void>(enemy.takeDamage(enemy.health()));
    paint();
    EXPECT_NE(oldCounter, sample()); // Out-of-scope diagnostics retain their
                                     // original total count.
}
TEST_F(RaidLightConeVisibilityUiTest,
       HiddenEnemyDoesNotLeakThroughRightHandAiDiagnostics)
{
    A::outdoors(*app);
    face(session(), {100, 190});
    const auto sample = [&]
    {
        std::vector<Uint32> pixels;
        for (int y = 68; y < 83; ++y)
            for (int x = 980; x < 1280; ++x)
            {
                Uint8 r{}, g{}, b{}, a{};
                EXPECT_TRUE(
                    SDL_ReadSurfacePixel(surface, x, y, &r, &g, &b, &a));
                pixels.push_back((static_cast<Uint32>(r) << 24) |
                                 (static_cast<Uint32>(g) << 16) |
                                 (static_cast<Uint32>(b) << 8) | a);
            }
        return pixels;
    };
    paint();
    const auto unseen = sample();
    auto &enemy = const_cast<Enemy &>(session().world().enemies().front());
    static_cast<void>(enemy.takeDamage(enemy.health()));
    paint();
    EXPECT_EQ(unseen, sample());
}
} // namespace


namespace
{
constexpr Vec2 kOpticTestWindow{1280, 720};
constexpr Vec2 kOpticRightAim{1130, 360};
constexpr Vec2 kFarEquipmentCenter{1951, 805};
constexpr std::array<Uint8, 4> kOpaqueBlack{0, 0, 0, 255};

Vec2 opticTestPlayerCenter(const GameplayWorld &world)
{
    const auto &player = world.player();
    return {player.position().x + player.size() * 0.5F,
            player.position().y + player.size() * 0.5F};
}

Vec2 ordinaryOpticTestCamera(const GameplayWorld &world)
{
    return raidCameraOffset(opticTestPlayerCenter(world),
                            world.raidSpaceWorldSize(), kOpticTestWindow);
}

GameplayInput opticTestInput(const GameplayWorld &world, Vec2 anchor)
{
    const Vec2 camera = ordinaryOpticTestCamera(world);
    GameplayInput input;
    input.aimDownSights = true;
    input.aimWorldPosition = raidScreenToWorld(anchor, camera);
    input.aimMotionDelta = Vec2{};
    input.aimWorldBounds = raidReticleWorldBounds(camera, kOpticTestWindow);
    input.aimViewport = Rect{camera, kOpticTestWindow};
    return input;
}

void prepareTestOptic(GameSession &session, WeaponOpticMode mode, Vec2 anchor)
{
    auto &world = const_cast<GameplayWorld &>(session.world());
    auto weapon = *publishedContentRegistry().item(
        ItemDefinitionId{"item.weapon.rifle_5_45_service"}).weaponUse;
    weapon.optic = mode;
    world.configureWeaponFire(weapon);
    face(session, raidScreenToWorld(anchor, ordinaryOpticTestCamera(world)));
}

void openTestOptic(GameSession &session, WeaponOpticMode mode, Vec2 anchor)
{
    prepareTestOptic(session, mode, anchor);
    auto &world = const_cast<GameplayWorld &>(session.world());
    const auto input = opticTestInput(world, anchor);
    for (int frame = 0; frame < 64; ++frame)
        world.update(input, 1.0F / 60.0F);
    ASSERT_EQ(world.activeWeaponOptic(), mode);
    ASSERT_TRUE(world.weaponOpticView());
}

Vec2 enemyCenter(const GameplayWorld &world)
{
    const auto bounds = world.enemies().front().bounds();
    return {bounds.position.x + bounds.size.x * 0.5F,
            bounds.position.y + bounds.size.y * 0.5F};
}

Vec2 opticTestEnemySample(const GameplayWorld &world)
{
    const auto center = enemyCenter(world);
    return {center.x, center.y - 14.0F};
}
}

TEST_F(RaidLightConeVisibilityUiTest, SideObjectsFollowVisibilityThroughBothOpticTransitions)
{
    ASSERT_NO_FATAL_FAILURE(useD3D11IfRequested());
    enum class Scene { OutdoorBarrel, BarrelBehindWall, IndoorCrate };
    for (auto scene : {Scene::OutdoorBarrel, Scene::BarrelBehindWall, Scene::IndoorCrate}) {
        SCOPED_TRACE(static_cast<int>(scene));
        for (const auto mode : {WeaponOpticMode::Low, WeaponOpticMode::High}) {
            const bool indoor = scene == Scene::IndoorCrate;
            Vec2 center;
            if (indoor) {
                A::syntheticRoom(*app, true);
                const auto &asset = *session().profile().assets.find(box);
                center = std::get<RaidSceneContainerAssetLocation>(asset.location).position;
                position({center.x, center.y - 92});
            } else {
                A::opticRange(*app, scene == Scene::BarrelBehindWall, false, true);
                center = session().world().volatileBarrels().front().center;
            }
            auto &world = const_cast<GameplayWorld &>(session().world());
            world.setRaidDaylight(false);
            const auto eye = opticTestPlayerCenter(world);
            const auto aim = raidWorldToScreen({eye.x + 26, eye.y}, ordinaryOpticTestCamera(world));
            const std::array<int, 3> body = indoor ? std::array{86, 76, 52} : std::array{157, 69, 46};
            const Vec2 sample{center.x + 5, center.y + 6};
            prepareTestOptic(session(), mode, aim);
            auto input = opticTestInput(world, aim);
            const auto checkPixel = [&] {
                const auto &view = world.weaponOpticView();
                const auto pixel = view ? view->worldToScreen(sample) :
                    raidWorldToScreen(sample, ordinaryOpticTestCamera(world));
                paint();
                const auto color = logicalPixel(pixel);
                const bool seesBody = std::abs(int(color[0]) - body[0]) <= 3 &&
                                      std::abs(int(color[1]) - body[1]) <= 3 &&
                                      std::abs(int(color[2]) - body[2]) <= 3;
                EXPECT_EQ(seesBody, scene != Scene::BarrelBehindWall)
                    << "pixel=" << int(color[0]) << "," << int(color[1]) << "," << int(color[2]);
            };
            checkPixel();
            for (const bool pressed : {true, false}) {
                A::pointerGate(*app, pressed, false);
                input.aimDownSights = pressed;
                bool intermediate = false;
                for (int frame = 0; frame < 64; ++frame) {
                    world.update(input, 1.0F / 60.0F);
                    const auto &view = world.weaponOpticView();
                    SCOPED_TRACE(::testing::Message() << static_cast<int>(mode) << " pressed=" << pressed << " frame=" << frame);
                    checkPixel();
                    intermediate |= view && view->transitionWeight > 0.0F && view->transitionWeight < 1.0F;
                    if (pressed && view && view->transitionWeight == 1.0F) break;
                    if (!pressed && !view) break;
                }
                EXPECT_TRUE(intermediate);
                const auto &finalView = world.weaponOpticView();
                EXPECT_TRUE(pressed ? (finalView && finalView->transitionWeight == 1.0F) : !finalView);
                EXPECT_EQ(world.activeWeaponOptic(), pressed ? mode : WeaponOpticMode::None);
                EXPECT_FALSE(world.raidObservation().pointVisible(center));
            }
        }
    }
}

TEST_F(RaidLightConeVisibilityUiTest, LowOpticWidensViewportAndFollowsAimWithoutMovingPlayer)
{
    for (const int width : {1024, 1920})
    {
        SCOPED_TRACE(width);
        resize(width, width * 9 / 16);
        A::opticRange(*app);
        auto &world = const_cast<GameplayWorld &>(session().world());
        const auto ordinaryCamera = ordinaryOpticTestCamera(world);
        const auto playerBefore = opticTestPlayerCenter(world);
        const auto ordinaryPlayer = raidWorldToScreen(playerBefore, ordinaryCamera);

        A::pointerGate(*app, true, false);
        prepareTestOptic(session(), WeaponOpticMode::Low, kOpticRightAim);
        auto input = opticTestInput(world, kOpticRightAim);
        world.update(input, 1.0F / 60.0F);
        ASSERT_TRUE(world.weaponOpticView());
        ASSERT_EQ(A::opticView(*app), &*world.weaponOpticView());
        EXPECT_EQ(A::optic(*app), WeaponOpticMode::None);
        EXPECT_GT(world.weaponOpticView()->scale, 0.80F);
        EXPECT_LT(world.weaponOpticView()->scale, 1.0F);
        EXPECT_LT(world.weaponOpticView()->worldToScreen(playerBefore).x, ordinaryPlayer.x);
        for (int frame = 1; frame < 64; ++frame)
            world.update(input, 1.0F / 60.0F);
        ASSERT_EQ(A::optic(*app), WeaponOpticMode::Low);
        const auto view = *world.weaponOpticView();
        EXPECT_FLOAT_EQ(view.scale, 0.80F);
        EXPECT_FLOAT_EQ(view.lensRadius, 0.0F);
        EXPECT_FLOAT_EQ(world.raidObservationKey().angleDegrees,
                        raidSightParameters(RaidLightEnvironment::DayOutdoor).angleDegrees);
        EXPECT_FLOAT_EQ(view.worldBounds().size.x, 1600.0F);
        EXPECT_FLOAT_EQ(view.worldBounds().size.y, 900.0F);
        EXPECT_FLOAT_EQ(opticTestPlayerCenter(world).x, playerBefore.x);
        EXPECT_FLOAT_EQ(opticTestPlayerCenter(world).y, playerBefore.y);
        const auto projectedPlayer = view.worldToScreen(playerBefore);
        EXPECT_LT(projectedPlayer.x, ordinaryPlayer.x - 25.0F);

        const auto enemy = opticTestEnemySample(world);
        ASSERT_GT(enemy.x - 40.0F, ordinaryCamera.x + kOpticTestWindow.x);
        ASSERT_TRUE(world.raidObservation().pointVisible(enemy));
        const auto projected = view.worldToScreen(enemy);
        ASSERT_GT(projected.x, 0.0F);
        ASSERT_LT(projected.x, kOpticTestWindow.x);
        const auto inverse = view.screenToWorld(projected);
        EXPECT_NEAR(inverse.x, enemy.x, 0.001F);
        EXPECT_NEAR(inverse.y, enemy.y, 0.001F);

        paint();
        EXPECT_TRUE(projectedEnemyPixel(projected));
        const auto equipment = logicalPixel(view.worldToScreen(kFarEquipmentCenter));
        EXPECT_GT(equipment[0], 90);
        EXPECT_GT(equipment[1], 70);
        EXPECT_LT(equipment[2], 70);
        const auto playerPixel = logicalPixel(view.worldToScreen(
            {playerBefore.x - 12.0F, playerBefore.y}));
        EXPECT_GT(playerPixel[1], 150);
        EXPECT_GT(playerPixel[2], 100);
        saveConeImage(surface, width == 1920 ? "optic-v2-low-1920.bmp" : "optic-v2-low-1024.bmp");

        const auto aim = world.weaponAimWorldPosition();
        for (int frame = 0; frame < 12; ++frame)
            world.update(input, 1.0F / 60.0F);
        ASSERT_TRUE(world.weaponOpticView());
        EXPECT_FLOAT_EQ(world.weaponOpticView()->camera.x, view.camera.x);
        EXPECT_FLOAT_EQ(world.weaponOpticView()->camera.y, view.camera.y);
        EXPECT_NEAR(world.weaponAimWorldPosition().x, aim.x, 0.01F);
        EXPECT_NEAR(world.weaponAimWorldPosition().y, aim.y, 0.01F);

        input.aimMotionDelta = Vec2{-810, 0};
        world.update(input, 1.0F / 60.0F);
        ASSERT_TRUE(world.weaponOpticView());
        const auto swept = *world.weaponOpticView();
        EXPECT_GT(swept.worldToScreen(playerBefore).x, ordinaryPlayer.x + 25.0F);
        EXPECT_FLOAT_EQ(opticTestPlayerCenter(world).x, playerBefore.x);
        const auto scoped = swept.worldToScreen(world.weaponAimWorldPosition());

        A::pointerGate(*app, false, false);
        input.aimDownSights = false;
        input.aimMotionDelta = Vec2{};
        world.update(input, 1.0F / 60.0F);
        EXPECT_EQ(A::optic(*app), WeaponOpticMode::None);
        ASSERT_TRUE(world.weaponOpticView());
        ASSERT_EQ(A::opticView(*app), &*world.weaponOpticView());
        EXPECT_GT(world.weaponOpticView()->scale, view.scale);
        EXPECT_LT(world.weaponOpticView()->scale, 1.0F);
        const auto lowering = world.weaponOpticView()->worldToScreen(world.weaponAimWorldPosition());
        EXPECT_NEAR(lowering.x, scoped.x, 1.0F);
        EXPECT_NEAR(lowering.y, scoped.y, 1.0F);
        paint();
        for (int frame = 0; frame < 64 && world.weaponOpticView(); ++frame)
            world.update(input, 1.0F / 60.0F);
        EXPECT_FALSE(world.weaponOpticView());
        EXPECT_EQ(A::opticView(*app), nullptr);
        const auto released = raidWorldToScreen(world.weaponAimWorldPosition(), ordinaryCamera);
        EXPECT_NEAR(released.x, scoped.x, 1.0F);
        EXPECT_NEAR(released.y, scoped.y, 1.0F);
        paint();
        expectOrdinaryObservationTargetScales();
        EXPECT_FALSE(projectedEnemyPixel(projected));
    }
}

TEST_F(RaidLightConeVisibilityUiTest, HighOpticSweepsBeyondOrdinaryViewportWithBlackPeriphery)
{
    for (const int width : {1024, 1920})
    {
        SCOPED_TRACE(width);
        resize(width, width * 9 / 16);
        A::opticRange(*app);
        A::pointerGate(*app, true, false);
        openTestOptic(session(), WeaponOpticMode::High, kOpticRightAim);
        auto &world = const_cast<GameplayWorld &>(session().world());
        ASSERT_EQ(A::optic(*app), WeaponOpticMode::High);
        const auto view = *world.weaponOpticView();
        EXPECT_FLOAT_EQ(view.scale, 0.90F);
        EXPECT_FLOAT_EQ(view.lensRadius, 720.0F * 0.27F);
        const auto ordinaryCamera = ordinaryOpticTestCamera(world);
        const auto enemy = opticTestEnemySample(world);
        ASSERT_GT(enemy.x - 40.0F, ordinaryCamera.x + kOpticTestWindow.x);
        ASSERT_TRUE(world.raidObservation().pointVisible(enemy));
        const auto projected = view.worldToScreen(enemy);
        const auto reticle = view.worldToScreen(world.weaponAimWorldPosition());
        ASSERT_GT(projected.x, 0.0F);
        ASSERT_LT(projected.x, kOpticTestWindow.x);
        ASSERT_LT(std::hypot(projected.x - reticle.x, projected.y - reticle.y), view.lensRadius);

        paint();
        EXPECT_TRUE(projectedEnemyPixel(projected));
        for (const auto pixel : {Vec2{300, 315}, Vec2{580, 410}})
            EXPECT_EQ(logicalPixel(pixel), kOpaqueBlack);
        saveConeImage(surface, width == 1920 ? "optic-v2-high-1920.bmp" : "optic-v2-high-1024.bmp");
        if (width == 1920 && std::getenv("RAIDLINE_LIGHT_CONE_QA_DIR"))
        {
            // Software rendering is timed separately from the simulation gate.
            std::array<double, 24> frames{};
            for (double &sample : frames)
            {
                const auto start = std::chrono::steady_clock::now();
                paint();
                sample = std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - start).count();
            }
            std::sort(frames.begin(), frames.end());
            RecordProperty("software_frame_p95_ms", std::to_string(frames[22]));
        }

        auto input = opticTestInput(world, kOpticRightAim);
        input.aimMotionDelta = Vec2{-310, 0};
        world.update(input, 1.0F / 60.0F);
        input.aimMotionDelta = Vec2{};
        for (int frame = 0; frame < 90; ++frame)
            world.update(input, 1.0F / 60.0F);
        ASSERT_TRUE(world.weaponOpticView());
        const auto swept = *world.weaponOpticView();
        EXPECT_LT(swept.camera.x, view.camera.x - 60.0F);
        const auto movedReticle = swept.worldToScreen(world.weaponAimWorldPosition());
        EXPECT_LT(movedReticle.x, reticle.x - 100.0F);
        const auto stillObservable = opticTestEnemySample(world);
        ASSERT_TRUE(world.raidObservation().pointVisible(stillObservable));
        const auto outsideLens = swept.worldToScreen(stillObservable);
        ASSERT_GT(outsideLens.x, 0.0F);
        ASSERT_LT(outsideLens.x, kOpticTestWindow.x);
        ASSERT_GT(std::hypot(outsideLens.x - movedReticle.x,
                             outsideLens.y - movedReticle.y), swept.lensRadius + 4.0F);
        paint();
        EXPECT_EQ(logicalPixel(outsideLens), kOpaqueBlack);
        saveConeImage(surface, width == 1920 ? "optic-v2-sweep-1920.bmp" : "optic-v2-sweep-1024.bmp");

        A::opticRange(*app, true);
        openTestOptic(session(), WeaponOpticMode::High, kOpticRightAim);
        const auto &blockedWorld = session().world();
        const auto blocked = opticTestEnemySample(blockedWorld);
        ASSERT_FALSE(blockedWorld.raidObservation().pointVisible(blocked));
        const auto blockedView = *blockedWorld.weaponOpticView();
        const auto blockedPixel = blockedView.worldToScreen(blocked);
        const auto blockedReticle = blockedView.worldToScreen(blockedWorld.weaponAimWorldPosition());
        ASSERT_LT(std::hypot(blockedPixel.x - blockedReticle.x,
                             blockedPixel.y - blockedReticle.y), blockedView.lensRadius);
        paint();
        EXPECT_FALSE(projectedEnemyPixel(blockedPixel));
        saveConeImage(surface, width == 1920 ? "optic-v2-wall-1920.bmp" : "optic-v2-wall-1024.bmp");

        A::opticRange(*app);
        auto &nightWorld = const_cast<GameplayWorld &>(session().world());
        nightWorld.setRaidDaylight(false);
        openTestOptic(session(), WeaponOpticMode::High, kOpticRightAim);
        const auto dark = opticTestEnemySample(nightWorld);
        ASSERT_FALSE(nightWorld.raidObservation().pointVisible(dark));
        const auto nightView = *nightWorld.weaponOpticView();
        const auto darkPixel = nightView.worldToScreen(dark);
        const auto nightReticle = nightView.worldToScreen(nightWorld.weaponAimWorldPosition());
        ASSERT_LT(std::hypot(darkPixel.x - nightReticle.x,
                             darkPixel.y - nightReticle.y), nightView.lensRadius);
        paint();
        EXPECT_FALSE(projectedEnemyPixel(darkPixel));
    }
}

TEST_F(RaidLightConeVisibilityUiTest, HighOpticRendersIntermediateFramesAndReverses)
{
    constexpr Vec2 marker{1495, 821};
    constexpr Vec2 healthBar{100, 611};
    constexpr float frameTime = 1.0F / 60.0F;
    for (const int width : {1024, 1920})
    {
        SCOPED_TRACE(width);
        resize(width, width * 9 / 16);
        A::opticRange(*app, false, true);
        auto &world = const_cast<GameplayWorld &>(session().world());
        A::pointerGate(*app, false, false);
        prepareTestOptic(session(), WeaponOpticMode::High, kOpticRightAim);
        const auto ordinaryCamera = ordinaryOpticTestCamera(world);
        const auto startAnchor = raidWorldToScreen(world.weaponAimWorldPosition(), ordinaryCamera);
        const auto expectAnchor = [&](const WeaponOpticViewProjection &view)
        {
            const auto anchor = view.worldToScreen(world.weaponAimWorldPosition());
            EXPECT_NEAR(anchor.x, startAnchor.x, 1.0F);
            EXPECT_NEAR(anchor.y, startAnchor.y, 1.0F);
        };
        const auto sampleMarker = [&](const WeaponOpticViewProjection &view)
        {
            const auto point = view.worldToScreen(marker);
            const auto reticle = view.worldToScreen(world.weaponAimWorldPosition());
            EXPECT_GT(std::hypot(point.x - reticle.x, point.y - reticle.y), view.lensRadius + 4.0F);
            return logicalPixel(point);
        };

        paint();
        const auto ordinaryMarker = logicalPixel(raidWorldToScreen(marker, ordinaryCamera));
        const auto ordinaryHud = logicalPixel(healthBar);
        EXPECT_GT(ordinaryMarker[0], 60);
        EXPECT_GT(ordinaryHud[1], 100);
        ASSERT_EQ(A::opticView(*app), nullptr);

        A::pointerGate(*app, true, false);
        auto input = opticTestInput(world, kOpticRightAim);
        world.update(input, frameTime);
        ASSERT_TRUE(world.weaponOpticView());
        const auto first = *world.weaponOpticView();
        ASSERT_EQ(A::opticView(*app), &*world.weaponOpticView());
        EXPECT_EQ(A::optic(*app), WeaponOpticMode::None);
        EXPECT_GT(first.transitionWeight, 0.0F);
        EXPECT_LT(first.transitionWeight, 1.0F);
        EXPECT_LT(first.scale, 1.0F);
        EXPECT_GT(first.scale, 0.90F);
        expectAnchor(first);
        paint();
        const auto openingMarker = sampleMarker(first);
        EXPECT_GT(openingMarker[0], 0);
        EXPECT_LE(openingMarker[0], ordinaryMarker[0]);
        EXPECT_EQ(logicalPixel(healthBar), ordinaryHud);

        for (int frame = 1; frame < 5; ++frame)
            world.update(input, frameTime);
        ASSERT_TRUE(world.weaponOpticView());
        const auto middle = *world.weaponOpticView();
        EXPECT_GT(middle.transitionWeight, first.transitionWeight);
        EXPECT_LT(middle.transitionWeight, 1.0F);
        EXPECT_LT(middle.scale, first.scale);
        expectAnchor(middle);
        const auto buildsBefore = world.indoorObservationBuildCount();
        paint();
        EXPECT_LE(world.indoorObservationBuildCount(), buildsBefore + 1);
        const auto middleMarker = sampleMarker(middle);
        EXPECT_GT(middleMarker[0], 0);
        EXPECT_LT(middleMarker[0], openingMarker[0]);
        EXPECT_EQ(logicalPixel(healthBar), ordinaryHud);
        saveConeImage(surface, width == 1920
            ? "optic-v3-high-opening-1920.bmp" : "optic-v3-high-opening-1024.bmp");
        if (width == 1920 && std::getenv("RAIDLINE_LIGHT_CONE_QA_DIR"))
        {
            // Time the same settled intermediate pose separately from simulation.
            std::array<double, 24> frames{};
            const auto built = world.indoorObservationBuildCount();
            for (double &sample : frames)
            {
                const auto start = std::chrono::steady_clock::now();
                paint();
                sample = std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - start).count();
            }
            EXPECT_EQ(world.indoorObservationBuildCount(), built);
            std::sort(frames.begin(), frames.end());
            RecordProperty("transition_software_frame_p95_ms", std::to_string(frames[22]));
        }

        A::pointerGate(*app, false, false);
        input.aimDownSights = false;
        world.update(input, frameTime);
        ASSERT_TRUE(world.weaponOpticView());
        const auto reversing = *world.weaponOpticView();
        ASSERT_EQ(A::opticView(*app), &*world.weaponOpticView());
        EXPECT_GT(reversing.transitionWeight, 0.0F);
        EXPECT_LT(reversing.transitionWeight, middle.transitionWeight);
        EXPECT_GT(reversing.scale, middle.scale);
        expectAnchor(reversing);
        paint();
        const auto reversingMarker = sampleMarker(reversing);
        EXPECT_GT(reversingMarker[0], middleMarker[0]);
        EXPECT_LT(reversingMarker[0], ordinaryMarker[0]);
        EXPECT_EQ(logicalPixel(healthBar), ordinaryHud);
        saveConeImage(surface, width == 1920
            ? "optic-v3-high-lowering-1920.bmp" : "optic-v3-high-lowering-1024.bmp");

        A::pointerGate(*app, true, false);
        input.aimDownSights = true;
        world.update(input, frameTime);
        ASSERT_TRUE(world.weaponOpticView());
        EXPECT_NEAR(world.weaponOpticView()->transitionWeight, middle.transitionWeight, 0.001F);
        expectAnchor(*world.weaponOpticView());
        for (int frame = 0; frame < 64 && A::optic(*app) == WeaponOpticMode::None; ++frame)
            world.update(input, frameTime);
        ASSERT_EQ(A::optic(*app), WeaponOpticMode::High);
        ASSERT_TRUE(world.weaponOpticView());
        EXPECT_FLOAT_EQ(world.weaponOpticView()->transitionWeight, 1.0F);
        expectAnchor(*world.weaponOpticView());
        paint();
        EXPECT_EQ(sampleMarker(*world.weaponOpticView()), kOpaqueBlack);
        EXPECT_EQ(logicalPixel(healthBar), ordinaryHud);

        A::pointerGate(*app, false, false);
        input.aimDownSights = false;
        world.update(input, frameTime);
        EXPECT_EQ(A::optic(*app), WeaponOpticMode::None);
        ASSERT_TRUE(world.weaponOpticView());
        ASSERT_EQ(A::opticView(*app), &*world.weaponOpticView());
        EXPECT_GT(world.weaponOpticView()->transitionWeight, 0.0F);
        EXPECT_LT(world.weaponOpticView()->transitionWeight, 1.0F);
        expectAnchor(*world.weaponOpticView());
        paint();

        // A menu cancels even while the camera is lowering. Its next ordinary
        // update consumes the previous projection without moving the pointer.
        A::pointerGate(*app, true, true);
        EXPECT_EQ(A::opticView(*app), nullptr);
        EXPECT_FALSE(A::opticAllowed(*app));
        input.aimDownSights = true;
        input.allowWeaponOptics = false;
        world.update(input, frameTime);
        EXPECT_FALSE(world.weaponOpticView());
        const auto resetAnchor = raidWorldToScreen(world.weaponAimWorldPosition(), ordinaryCamera);
        EXPECT_NEAR(resetAnchor.x, startAnchor.x, 1.0F);
        EXPECT_NEAR(resetAnchor.y, startAnchor.y, 1.0F);
        A::pointerGate(*app, false, false);
        paint();
        expectOrdinaryObservationTargetScales();
    }
}

TEST_F(RaidLightConeVisibilityUiTest, ConsumedRightButtonCannotReopenOpticThroughMenu)
{
    A::opticRange(*app);
    A::pointerGate(*app, true, false);
    openTestOptic(session(), WeaponOpticMode::High, kOpticRightAim);
    ASSERT_EQ(A::optic(*app), WeaponOpticMode::High);
    auto &world = const_cast<GameplayWorld &>(session().world());
    ASSERT_TRUE(world.weaponOpticView());
    const auto beforeMenu = world.weaponOpticView()->worldToScreen(world.weaponAimWorldPosition());
    A::pointerGate(*app, true, true);
    EXPECT_EQ(A::optic(*app), WeaponOpticMode::None);
    EXPECT_EQ(world.activeWeaponOptic(), WeaponOpticMode::None);
    A::pointerGate(*app, true, false);
    EXPECT_FALSE(A::opticAllowed(*app));
    A::pointerGate(*app, false, false);
    auto released = opticTestInput(world, kOpticRightAim);
    released.aimDownSights = false;
    world.update(released, 1.0F / 60.0F);
    EXPECT_FALSE(world.weaponOpticView());
    const auto afterMenu = raidWorldToScreen(world.weaponAimWorldPosition(),
                                             ordinaryOpticTestCamera(world));
    EXPECT_NEAR(afterMenu.x, beforeMenu.x, 1.0F);
    EXPECT_NEAR(afterMenu.y, beforeMenu.y, 1.0F);
    A::pointerGate(*app, true, false);
    EXPECT_TRUE(A::opticAllowed(*app));
}


TEST_F(RaidLightConeVisibilityUiTest, OrdinaryViewMatchesBeforeAndAfterOpticPasses)
{
    constexpr Vec2 healthBar{100.0F, 611.0F};
    for (const int width : {1280, 1920})
    {
        SCOPED_TRACE(width);
        resize(width, width * 9 / 16);
        A::opticRange(*app, false, true);
        face(session(), {1750.0F, 720.0F});
        const auto &world = session().world();

        // Hold all simulation and HUD state fixed. The only operation between
        // ordinary frames is a real scoped draw into the shared targets.
        paint();
        expectOrdinaryObservationTargetScales();
        const auto *pixels = static_cast<const Uint8 *>(surface->pixels);
        const auto byteCount = static_cast<std::size_t>(surface->pitch) * surface->h;
        const std::vector<Uint8> ordinary(pixels, pixels + byteCount);
        const auto healthBefore = logicalPixel(healthBar);
        ASSERT_GT(healthBefore[1], 100);

        for (const auto mode : {WeaponOpticMode::Low, WeaponOpticMode::High})
        {
            SCOPED_TRACE(static_cast<int>(mode));
            for (const float weight : {0.5F, 1.0F})
            {
                SCOPED_TRACE(weight);
                const auto scoped = weaponOpticProjection(mode, opticTestPlayerCenter(world),
                    world.raidSpaceWorldSize(), kOpticTestWindow, {1110.0F, 360.0F}, weight);
                ASSERT_TRUE(A::paintOptic(*app, scoped));
                const auto scopedScale = A::observationTargetScales(*app).front();
                ASSERT_FLOAT_EQ(scopedScale.x, scoped.scale);
                ASSERT_FLOAT_EQ(scopedScale.y, scoped.scale);

                paint();
                expectOrdinaryObservationTargetScales();
                EXPECT_EQ(logicalPixel(healthBar), healthBefore);
                EXPECT_TRUE(std::equal(ordinary.begin(), ordinary.end(),
                    static_cast<const Uint8 *>(surface->pixels)))
                    << "The ordinary frame must exactly match its pre-optic scene and HUD.";
            }
        }
    }
}

TEST_F(RaidLightConeVisibilityUiTest, DoorCancelsLowOpticAndRestoresOrdinaryObservationScale)
{
    for (const int width : {1280, 1920})
    {
        SCOPED_TRACE(width);
        resize(width, width * 9 / 16);
        A::syntheticRoom(*app, true);
        auto &world = const_cast<GameplayWorld &>(session().world());
        const auto portals = world.visibleRaidSpacePortals();
        ASSERT_EQ(portals.size(), 1U);
        ASSERT_TRUE(portals.front().returnsOutside);
        const auto door = portals.front().bounds;
        position({door.position.x + door.size.x / 2.0F,
                  door.position.y + door.size.y / 2.0F});
        ASSERT_TRUE(world.raidSpacePortalInteractionInRange());
        A::pointerGate(*app, true, false);
        openTestOptic(session(), WeaponOpticMode::Low, kOpticRightAim);
        ASSERT_TRUE(world.weaponOpticView());
        const auto before = world.weaponOpticView()->worldToScreen(world.weaponAimWorldPosition());
        A::seedSpaceSmoke(*app,opticTestPlayerCenter(world));
        ASSERT_GT(A::smoke(*app).particleCount(),0U);
        A::decorativeSmoke(*app).setTipEnabled(true);
        paint();

        auto input = opticTestInput(world, kOpticRightAim);
        input.interactJustPressed = true;
        world.update(input, 0.0F);
        ASSERT_TRUE(world.spaceTransitionedLastUpdate());
        ASSERT_TRUE(world.inOutdoorRaidSpace());
        A::syncMuzzleSpace(*app);
        EXPECT_EQ(A::smoke(*app).particleCount(),0U);
        EXPECT_FALSE(A::decorativeSmoke(*app).tipEnabled());
        EXPECT_FALSE(world.weaponOpticView());
        const auto after = raidWorldToScreen(world.weaponAimWorldPosition(),
                                             ordinaryOpticTestCamera(world));
        EXPECT_NEAR(after.x, before.x, 1.0F);
        EXPECT_NEAR(after.y, before.y, 1.0F);
        paint();
        expectOrdinaryObservationTargetScales();
        A::pointerGate(*app, false, false);
    }
}

TEST_F(RaidLightConeVisibilityUiTest, LargeMapRoundTripKeepsAvatarAndReticleAlignedAcrossMapAndAds)
{
    resize(1920, 1080);
    // Regular CI uses software; the same assertions also run against a real
    // scaled D3D11 backbuffer for local Windows candidate verification.
    ASSERT_NO_FATAL_FAILURE(useD3D11IfRequested());
    ASSERT_TRUE(A::loadGround(*app));
    A::clearRecoveryWorld(*app, {1085, 1225});
    auto &world = const_cast<GameplayWorld &>(session().world());
    ASSERT_GE(world.raidSpaceWorldSize().x, 25000);
    using Pixels = std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)>;
    const auto capture = [&] { return Pixels{SDL_RenderReadPixels(renderer, nullptr), SDL_DestroySurface}; };
    Texture reference{SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA8888,
        SDL_TEXTUREACCESS_TARGET, 1280, 720)};
    ASSERT_TRUE(reference.valid());
    auto inspect = [&](bool expectAvatar) {
        const auto *optic = A::opticView(*app);
        SCOPED_TRACE(::testing::Message() << "camera=" << A::camera(*app).x
            << " mode=" << int(world.activeWeaponOptic())
            << " weight=" << (optic ? optic->transitionWeight : 0.0F));
        ASSERT_TRUE(SDL_SetRenderTarget(renderer, reference.get()));
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
        ASSERT_TRUE(SDL_RenderClear(renderer));
        A::scene(*app);
        ASSERT_EQ(SDL_GetRenderTarget(renderer), reference.get());
        const auto native = capture();
        ASSERT_TRUE(native);
        ASSERT_TRUE(SDL_SetRenderTarget(renderer, nullptr));
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
        ASSERT_TRUE(SDL_RenderClear(renderer));
        A::scene(*app);
        ASSERT_EQ(SDL_GetRenderTarget(renderer), nullptr);
        const auto before = capture();
        ASSERT_TRUE(before);
        ASSERT_EQ(before->w, 1920);
        // Scene, terrain and observation must agree with the logical-resolution
        // reference all across the viewport, including away from the avatar.
        int differences{};
        for (int y = 12; y < 720; y += 30)
            for (int x = 12; x < 1280; x += 30)
            {
                Uint8 r{},g{},b{},a{},nr{},ng{},nb{},na{};
                ASSERT_TRUE(SDL_ReadSurfacePixel(before.get(), x*3/2, y*3/2, &r,&g,&b,&a));
                ASSERT_TRUE(SDL_ReadSurfacePixel(native.get(), x, y, &nr,&ng,&nb,&na));
                if (std::abs(int(r)-nr)>2 || std::abs(int(g)-ng)>2 || std::abs(int(b)-nb)>2) {
                    if (!differences) ADD_FAILURE() << "sample=" << x << "," << y << " output="
                        << int(r) << "," << int(g) << "," << int(b) << " reference="
                        << int(nr) << "," << int(ng) << "," << int(nb);
                    ++differences;
                }
            }
        EXPECT_EQ(differences,0);
        const auto project = [&](Vec2 p) {
            const auto *view = A::opticView(*app);
            return view ? view->worldToScreen(p) : raidWorldToScreen(p, A::camera(*app));
        };
        const auto player = project(opticTestPlayerCenter(world));
        if (expectAvatar)
        {
            int green{};
            for (int y = -18; y < 18; y += 2)
                for (int x = -12; x < 12; x += 2)
                {
                    Uint8 r{},g{},b{},a{};
                    ASSERT_TRUE(SDL_ReadSurfacePixel(before.get(), int(player.x*1.5F)+x,
                        int(player.y*1.5F)+y, &r,&g,&b,&a));
                    green += g > 150 && r < 80 && b > 80;
                }
            EXPECT_GT(green, 12) << "avatar must cover its projected position";
        }
        A::reticle(*app);
        const auto after = capture();
        ASSERT_TRUE(after);
        const auto aim = project(world.weaponAccuracyProjection().center);
        int changedLeft{}, changedRight{};
        for (int dx = -120; dx <= 120; ++dx)
        {
            const int x = int(std::lround(aim.x)*1.5F)+dx;
            const int y = int(std::lround(aim.y)*1.5F);
            Uint8 r1{},g1{},b1{},a1{},r2{},g2{},b2{},a2{};
            ASSERT_TRUE(SDL_ReadSurfacePixel(before.get(),x,y,&r1,&g1,&b1,&a1));
            ASSERT_TRUE(SDL_ReadSurfacePixel(after.get(),x,y,&r2,&g2,&b2,&a2));
            if (r1!=r2 || g1!=g2 || b1!=b2)
            {
                changedLeft += dx < -4;
                changedRight += dx > 4;
            }
        }
        EXPECT_GT(changedLeft, 3);
        EXPECT_GT(changedRight, 3);
    };
    const Vec2 anchor{840,360};
    for (float x : {860.0F, 4000.0F, 7200.0F, 24700.0F, 4000.0F, 860.0F})
    {
        SCOPED_TRACE(x);
        position({x, 1400});
        face(session(), raidScreenToWorld(anchor,A::camera(*app)));
        inspect(true);
    }
    for (const auto mode : {WeaponOpticMode::Low, WeaponOpticMode::High})
    {
        A::pointerGate(*app,true,false);
        prepareTestOptic(session(),mode,anchor);
        auto input = opticTestInput(world, anchor);
        for(int i=0;i<64;++i) world.update(input,1.0F/60);
        ASSERT_NE(A::opticView(*app),nullptr);
        inspect(mode==WeaponOpticMode::Low);
        input.aimDownSights=false;
        world.update(input,1.0F/60);
        ASSERT_NE(A::opticView(*app),nullptr);
        inspect(mode==WeaponOpticMode::Low);
        for(int i=0;i<64;++i) world.update(input,1.0F/60);
        A::pointerGate(*app,false,false);
        inspect(true);
    }
    key(SDL_SCANCODE_M);
    ASSERT_TRUE(A::mapOpen(*app));
    A::paint(*app);
    key(SDL_SCANCODE_M);
    ASSERT_FALSE(A::mapOpen(*app));
    face(session(), raidScreenToWorld(anchor,A::camera(*app)));
    inspect(true);
}

// Each route is determined by the terrain and its destination before seeing any
// bird positions. Two consecutive rendered samples are required for an encounter.
namespace
{
struct BirdWalkCase
{
    std::uint64_t seed;
    bool toLandmark;
};
// Stable CTest labels, independent of padding in the parameter struct.
void PrintTo(const BirdWalkCase &route, std::ostream *out)
{
    *out << route.seed << (route.toLandmark ? "-landmark" : "-road");
}
class BirdEncounterWalkTest : public testing::TestWithParam<BirdWalkCase>
{
protected:
    raidline::test::TemporaryDirectory scratch;
    std::unique_ptr<App> app;
    SDL_Renderer *renderer{};
    SDL_Surface *surface{};

    void SetUp() override
    {
        scratch.claim("raidline-birdwalk-", "walk");
        ASSERT_TRUE(SDL_Init(SDL_INIT_EVENTS));
        surface = SDL_CreateSurface(1280, 720, SDL_PIXELFORMAT_RGBA32);
        ASSERT_NE(surface, nullptr);
        renderer = SDL_CreateSoftwareRenderer(surface);
        ASSERT_NE(renderer, nullptr);
        app = std::make_unique<App>();
        ASSERT_TRUE(A::attach(*app, renderer));
        ASSERT_TRUE(A::loadEncounterAssets(*app)) << SDL_GetError();
        const char *optionalProfile = std::getenv("RAIDLINE_BIRD_WALK_PROFILE_DIR");
        const bool useProfile = optionalProfile && GetParam().seed == 4430206199210330501ULL;
        if (useProfile)
        {
            for (const char *slot : {"profile.json", "profile.backup.json"})
                std::filesystem::copy_file(std::filesystem::u8path(optionalProfile) / slot, scratch.path() / slot);
        }
        else
        {
            const auto profile = makeNewAlphaProfile("frontier-bird-walk", publishedContentRegistry());
            ASSERT_TRUE(SaveRepository{scratch.path()}.save(profile, publishedContentRegistry().contentVersion()).succeeded);
        }
        auto &flow = A::flow(*app);
        flow.configurePersistence(scratch.path());
        ASSERT_TRUE(flow.continueGame());
        auto &session = flow.gameSession();
        const auto submission = useProfile ? flow.requestDeploy(kFreightCrateMapId)
            : session.requestDeployAlpha({GetParam().seed, kFreightCrateMapId});
        ASSERT_TRUE(submission.accepted) << submission.message;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{30};
        while (flow.state() == GameFlowState::Base && std::chrono::steady_clock::now() < deadline)
        {
            session.updateInventoryPersistence(0);
            for (const auto &reply : session.takeProfileUiCompletions())
            {
                if (reply.requestId != submission.requestId) continue;
                ASSERT_TRUE(reply.succeeded) << reply.message;
                ASSERT_TRUE(flow.completeDeploy(reply.requestId));
            }
            if (flow.state() == GameFlowState::Base) std::this_thread::sleep_for(std::chrono::milliseconds{1});
        }
        ASSERT_EQ(flow.state(), GameFlowState::Raid);
        ASSERT_EQ(session.profile().pendingRaid->seed, GetParam().seed);
        ASSERT_TRUE(session.world().lightConeObservationEnabled());
    }
    void TearDown() override
    {
        if (app) A::detach(*app);
        app.reset();
        SDL_DestroyRenderer(renderer);
        SDL_DestroySurface(surface);
        SDL_Quit();
    }

    using OwnedPixels = std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)>;
    struct Candidate
    {
        std::uint64_t flock;
        SDL_Rect screen;
        OwnedPixels withBird{nullptr, SDL_DestroySurface};
    };

    void readVisibleFlocks(const std::set<std::uint64_t> &seen, std::set<std::uint64_t> &visible)
    {
        const auto &world = A::flow(*app).gameSession().world();
        const Vec2 camera = A::camera(*app);
        const SDL_Rect full{0, 0, 1280, 720};
        std::vector<Candidate> candidates;
        for (const auto &bird : world.urbanWildlife())
        {
            if (!bird.grounded || seen.contains(bird.flockId)) continue;
            const auto pose = A::birds(*app).project(bird);
            ASSERT_TRUE(pose);
            const auto &box = pose->destination;
            SDL_Rect screen{static_cast<int>(std::floor(box.x - camera.x)) - 1,
                static_cast<int>(std::floor(box.y - camera.y)) - 1,
                static_cast<int>(box.w) + 3, static_cast<int>(box.h) + 3};
            SDL_Rect intersection{};
            if (SDL_GetRectIntersection(&screen, &full, &intersection) &&
                world.raidBoundsObservable({{box.x, box.y}, {box.w, box.h}}))
                candidates.push_back({bird.flockId, intersection});
        }
        if (candidates.empty()) return;
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
        ASSERT_TRUE(SDL_RenderClear(renderer));
        A::scene(*app);
        for (auto &candidate : candidates)
        {
            candidate.withBird.reset(SDL_RenderReadPixels(renderer, &candidate.screen));
            ASSERT_TRUE(candidate.withBird) << SDL_GetError();
        }
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
        ASSERT_TRUE(SDL_RenderClear(renderer));
        A::sceneWithoutBirdPixels(*app);
        for (auto &candidate : candidates)
        {
            OwnedPixels control{SDL_RenderReadPixels(renderer, &candidate.screen), SDL_DestroySurface};
            ASSERT_TRUE(control) << SDL_GetError();
            int changed{};
            for (int y = 0; y < control->h && changed < 8; ++y)
            {
                for (int x = 0; x < control->w && changed < 8; ++x)
                {
                    Uint8 r{}, g{}, b{}, a{}, cr{}, cg{}, cb{}, ca{};
                    ASSERT_TRUE(SDL_ReadSurfacePixel(candidate.withBird.get(), x, y, &r, &g, &b, &a));
                    ASSERT_TRUE(SDL_ReadSurfacePixel(control.get(), x, y, &cr, &cg, &cb, &ca));
                    if (std::max({std::abs(int(r) - cr), std::abs(int(g) - cg), std::abs(int(b) - cb)}) >= 12)
                        ++changed;
                }
            }
            if (changed >= 8) visible.insert(candidate.flock);
        }
    }
};

TEST_P(BirdEncounterWalkTest, GroundedBirdsAreVisibleAlongOrdinaryWalkingRoute)
{
    auto &session = A::flow(*app).gameSession();
    const auto initialBirds = session.world().urbanWildlife();
    const auto birdCount = initialBirds.size();
    std::map<std::uint64_t, unsigned> flockSizes;
    for (const auto &bird : initialBirds)
        ++flockSizes[bird.flockId];
    ASSERT_GE(flockSizes.size(), 24U);
    ASSERT_LE(flockSizes.size(), 32U);
    for (const auto &[id, size] : flockSizes)
    {
        ASSERT_NE(id, 0U);
        ASSERT_GE(size, 1U);
        ASSERT_LE(size, 2U);
    }
    const auto &map = publishedContentRegistry().map(kFreightCrateMapId);
    const auto &raid = *session.profile().pendingRaid;
    const auto routesFrom = [&](Vec2 origin)
    {
        return raidWildlifeApproachRoutes(map.walkableBounds, origin, raid.extractionPoint,
            raid.spatialLayout, map.proceduralOutdoor.columns, map.proceduralOutdoor.rows);
    };
    auto routes = routesFrom(raid.playerSpawn);
    auto route = GetParam().toLandmark ? std::move(routes.landmark) : std::move(routes.extraction);
    ASSERT_FALSE(route.empty());
    const auto distance = [](Vec2 a, Vec2 b) { return std::hypot(a.x - b.x, a.y - b.y); };
    const Vec2 start = opticTestPlayerCenter(session.world());
    ASSERT_LT(distance(start, route.front()), 160.0F);
    // Having reached a nearby landmark, continue naturally towards extraction.
    if (GetParam().toLandmark)
    {
        const auto onward = routesFrom(route.back()).extraction;
        route.insert(route.end(), onward.begin(), onward.end());
    }
    constexpr float step = 1.0F / 30.0F;
    std::size_t waypoint = 1; // route.front() is the cell which already contains the player spawn
    std::set<std::uint64_t> seen, previous;
    std::vector<float> times;
    Vec2 firstLook{}, firstOffset{}, finish = start;
    unsigned elapsedFrames{};
    for (unsigned frame = 1; frame <= 5400 && times.size() < 3; ++frame)
    {
        elapsedFrames = frame;
        A::pumpPersistence(*app, step);
        const auto &world = session.world();
        const Vec2 player = opticTestPlayerCenter(world);
        while (waypoint < route.size() && std::abs(route[waypoint].x - player.x) <= 8 &&
               std::abs(route[waypoint].y - player.y) <= 8)
            ++waypoint;
        if (waypoint >= route.size() || !session.alphaRaidActive()) break;
        const Vec2 next = route[waypoint];
        const Vec2 look = route[std::min(route.size() - 1, waypoint + 2)];
        const float length = std::max(1.0F, distance(look, player));
        GameplayInput input;
        input.moveLeft = next.x < player.x - 6;
        input.moveRight = next.x > player.x + 6;
        input.moveUp = next.y < player.y - 6;
        input.moveDown = next.y > player.y + 6;
        input.aimWorldPosition = {player.x + (look.x - player.x) * 350.0F / length,
                                  player.y + (look.y - player.y) * 350.0F / length};
        input.aimViewport = Rect{A::camera(*app), {1280, 720}};
        A::flow(*app).update(input, step);
        ASSERT_NE(session.state(), GameSessionState::SettlementBlocked) << session.persistenceMessage();
        if (!session.alphaRaidActive()) break;
        finish = opticTestPlayerCenter(session.world());
        if (frame % 6 != 0) continue;
        std::set<std::uint64_t> visible;
        ASSERT_NO_FATAL_FAILURE(readVisibleFlocks(seen, visible));
        for (const auto flock : visible)
        {
            if (!previous.contains(flock) || !seen.insert(flock).second) continue;
            if (times.empty())
            {
                firstOffset = {finish.x - start.x, finish.y - start.y};
                firstLook = {look.x - player.x, look.y - player.y};
            }
            times.push_back(frame * step);
        }
        previous = std::move(visible);
    }
    const auto routeName = GetParam().toLandmark ? "landmark" : "extraction";
    std::cout << "Bird walk seed=" << GetParam().seed << " route=" << routeName
              << " flocks=" << flockSizes.size() << " birds=" << birdCount
              << " first observer from spawn=(" << firstOffset.x << "," << firstOffset.y
              << ") looking=(" << firstLook.x << "," << firstLook.y
              << ") elapsed=" << elapsedFrames * step << " waypoints=" << waypoint << "/" << route.size()
              << " displacement=(" << finish.x - start.x << "," << finish.y - start.y
              << ") grounded visible encounter seconds=" << testing::PrintToString(times) << '\n';
    ASSERT_GE(times.size(), 3U);
    EXPECT_LE(times[0], 30.0F);
    EXPECT_LE(times[2], 180.0F);
}

INSTANTIATE_TEST_SUITE_P(Frontier, BirdEncounterWalkTest, testing::Values(
    BirdWalkCase{4430206199210330501ULL, true}, BirdWalkCase{4430206199210330501ULL, false},
    BirdWalkCase{11560031984868847711ULL, true}, BirdWalkCase{11560031984868847711ULL, false},
    BirdWalkCase{319U, true}, BirdWalkCase{927U, false}));
} // namespace

#ifndef NDEBUG
class PlayerMuzzleConsoleIntegrationTest : public ::testing::Test {
protected:
    raidline::test::WorldFrameProbe probe;
    raidline::test::TemporaryDirectory temporary;
    std::filesystem::path path;
    std::unique_ptr<SDL_Surface,decltype(&SDL_DestroySurface)> target{nullptr,SDL_DestroySurface};
    std::unique_ptr<SDL_Renderer,decltype(&SDL_DestroyRenderer)> renderer{nullptr,SDL_DestroyRenderer};
    std::unique_ptr<App> app;
    void SetUp() override { setupTarget(false); }
    void setupTarget(bool readback) {
        temporary.claim("raidline-muzzle-console-", "app");
        path = temporary.path() / "test-profiles" / "lighting-console-v6";
        std::filesystem::create_directories(path);
        ASSERT_TRUE(SDL_Init(SDL_INIT_EVENTS));
        target.reset(SDL_CreateSurface(1280,720,SDL_PIXELFORMAT_RGBA32));
        ASSERT_TRUE(target);
        const auto *name = testing::UnitTest::GetInstance()->current_test_info()->name();
        renderer.reset(readback
            ? probe.create(target.get(),name) : SDL_CreateSoftwareRenderer(target.get()));
        ASSERT_TRUE(renderer) << SDL_GetError();
        if (readback) RecordProperty("renderer",SDL_GetRendererName(renderer.get()));
        app = std::make_unique<App>();
        ASSERT_TRUE(A::attach(*app,renderer.get()));
        ASSERT_TRUE(A::loadMuzzleTrial(*app)) << SDL_GetError();
        A::flow(*app).configurePersistence(path);
    }
    void TearDown() override {
        EXPECT_FALSE(std::filesystem::exists(path/"profile.json"));
        app.reset();
        renderer.reset();
        probe.close();
        target.reset();
        SDL_Quit();
    }
};

TEST_F(PlayerMuzzleConsoleIntegrationTest, F8PresetFreezesOnlyAcceptedShotsAndClearsBothMarkersOnReset)
{
    A::muzzleConsole(*app,{400,448}); // same buttons used by F8
    ASSERT_TRUE(A::muzzleMarkersEnabled(*app));
    A::muzzleConsole(*app,{820,220});
    ASSERT_TRUE(A::flow(*app).gameSession().developerLightingPreset()==DeveloperLightingPreset::DarkRoom);
    GameplayInput input;
    input.aimWorldPosition={1120,650};
    A::muzzleTick(*app,input,.016F);
    ASSERT_TRUE(A::currentMuzzle(*app));
    ASSERT_FALSE(A::lastMuzzle(*app));
    auto &session=A::flow(*app).gameSession();
    const auto weapon=*session.activeAlphaWeapon();
    const auto mag=*installedMagazine(session.profile(),weapon);
    const auto before=session.profile().assets.find(mag)->magazineRounds.size();
    input.fireJustPressed=true;
    A::muzzleTick(*app,input,.016F);
    ASSERT_LT(session.profile().assets.find(mag)->magazineRounds.size(),before);
    ASSERT_TRUE(A::lastMuzzle(*app));
    const auto frozen=*A::lastMuzzle(*app);
    EXPECT_FLOAT_EQ(frozen.muzzle.x,A::currentMuzzle(*app)->x);
    EXPECT_FLOAT_EQ(frozen.muzzle.y,A::currentMuzzle(*app)->y);
    input.fireJustPressed=false;
    input.aimWorldPosition={240,630};
    for (int i=0;i<30;++i) A::muzzleTick(*app,input,.016F);
    const auto live=*A::currentMuzzle(*app);
    EXPECT_GT(std::hypot(live.x-frozen.muzzle.x,live.y-frozen.muzzle.y),8.F);
    ASSERT_TRUE(A::lastMuzzle(*app));
    EXPECT_EQ(A::lastMuzzle(*app)->id,frozen.id);
    EXPECT_FLOAT_EQ(A::lastMuzzle(*app)->muzzle.x,frozen.muzzle.x);
    const auto hasMarker=[&](Vec2 pixel,bool current) {
        for (int dy=-4;dy<=4;++dy) for (int dx=-4;dx<=4;++dx) {
            Uint8 r{},g{},b{},alpha{};
            if (!SDL_ReadSurfacePixel(target.get(),int(std::round(pixel.x))+dx,int(std::round(pixel.y))+dy,&r,&g,&b,&alpha)) continue;
            if (current ? (r<130 && g>190 && b>170) : (r>205 && g>125 && g<220 && b<115)) return true;
        }
        return false;
    };
    A::scene(*app);
    ASSERT_TRUE(SDL_RenderPresent(renderer.get()));
    const Vec2 camera = ordinaryOpticTestCamera(session.world());
    EXPECT_TRUE(hasMarker(raidWorldToScreen(live, camera), true));
    EXPECT_TRUE(hasMarker(raidWorldToScreen(frozen.muzzle, camera), false));
    for (const auto mode : {WeaponOpticMode::Low,WeaponOpticMode::High}) {
        auto &world=const_cast<GameplayWorld&>(session.world());
        const auto center=opticTestPlayerCenter(world);
        const auto anchor=raidWorldToScreen({center.x-43,center.y},ordinaryOpticTestCamera(world));
        prepareTestOptic(session,mode,anchor);
        auto aim=opticTestInput(world,anchor);
        const auto check=[&] {
            ASSERT_TRUE(world.weaponOpticView());
            const auto &view=*world.weaponOpticView();
            A::sampleMuzzleOnly(*app,aim);
            ASSERT_TRUE(A::currentMuzzle(*app));
            ASSERT_TRUE(A::paintOptic(*app,view));
            SDL_RenderPresent(renderer.get());
            EXPECT_TRUE(hasMarker(view.worldToScreen(*A::currentMuzzle(*app)),true)) << static_cast<int>(mode);
            EXPECT_TRUE(hasMarker(view.worldToScreen(frozen.muzzle),false)) << static_cast<int>(mode);
            EXPECT_EQ(A::lastMuzzle(*app)->id,frozen.id);
        };
        for (int i=0;i<48;++i) {
            world.update(aim,1.F/60);
            if (i==4 || i==47) check();
        }
        aim.aimDownSights=false;
        for (int i=0;i<48;++i) {
            world.update(aim,1.F/60);
            if (i==3) check();
        }
    }
    A::muzzleConsole(*app,{620,570});
    ASSERT_FALSE(A::lastMuzzle(*app));
    for (int lane=0;lane<3;++lane) {
        A::muzzleConsole(*app,{620,570});
        auto &world=const_cast<GameplayWorld&>(session.world());
        if (lane==1) ASSERT_TRUE(session.toggleDeveloperLightingDoor());
        ASSERT_EQ(session.developerLightingDoorOpen(),lane!=1);
        const float y=lane==0 ? 500.F : 640.F;
        const float half=world.player().size()*.5F;
        ASSERT_TRUE(const_cast<Player&>(world.player()).setPosition({800-half,y-half}));
        GameplayInput shot;
        shot.aimWorldPosition={910,y};
        for (int i=0;i<35;++i) A::muzzleTick(*app,shot,1.F/60);
        shot.fireJustPressed=true;
        bool struck=false;
        for (int i=0;i<4;++i) {
            A::muzzleTick(*app,shot,1.F/60);
            shot.fireJustPressed=false;
            if (i == 0 && lane > 0) {
                ASSERT_TRUE(A::lastMuzzle(*app));
                EXPECT_FALSE(A::lastMuzzle(*app)->blocked);
                // Paired frames use identical terrain, camera, visibility and simulation time.
                // Probe the floor on both sides, the door face (floor when open),
                // and the fixed wall immediately above the opening.
                const std::array<Vec2,4> receivers{{{842,y+22},{866,y+21},{910,y+21},{866,574}}};
                const auto camera = ordinaryOpticTestCamera(world);
                for (auto mode : {WeaponOpticMode::None, WeaponOpticMode::Low, WeaponOpticMode::High}) {
                    const auto optics = weaponOpticProjection(mode,opticTestPlayerCenter(world),
                        world.raidSpaceWorldSize(),kOpticTestWindow,raidWorldToScreen(*shot.aimWorldPosition,camera));
                    const auto paint = [&] {
                        if (mode == WeaponOpticMode::None) A::scene(*app);
                        else EXPECT_TRUE(A::paintOptic(*app,optics));
                        EXPECT_TRUE(SDL_RenderPresent(renderer.get()));
                        const auto redAt = [&](Vec2 point) {
                            const auto pixel = mode == WeaponOpticMode::None ? raidWorldToScreen(point,camera)
                                                                             : optics.worldToScreen(point);
                            Uint8 r{},g{},b{},a{};
                            EXPECT_TRUE(SDL_ReadSurfacePixel(target.get(),int(pixel.x),int(pixel.y),&r,&g,&b,&a));
                            return int(r);
                        };
                        std::array<int,4> samples{};
                        for (std::size_t j=0; j<3; ++j) samples[j]=redAt(receivers[j]);
                        // The lit wall face occupies only a few texels. Average along
                        // the same interior column of that face in all projections.
                        for (int dy=-8; dy<=4; ++dy) samples[3]+=redAt({receivers[3].x,receivers[3].y+dy});
                        samples[3]/=13;
                        return samples;
                    };
                    const auto lit = paint();
                    auto saved = A::exchangeShotEffects(*app);
                    const auto unlit = paint();
                    A::exchangeShotEffects(*app,std::move(saved));
                    SCOPED_TRACE(std::to_string(lane)+" optic "+std::to_string(int(mode)));
                    EXPECT_GT(lit[0],unlit[0]+2);
                    EXPECT_GT(lit[1],unlit[1]+2);
                    EXPECT_GT(lit[3],unlit[3]+2);
                    const auto key = (lane == 1 ? std::string{"closed"} : std::string{"open"}) + "_view_" + std::to_string(int(mode));
                    RecordProperty(key, std::to_string(lit[0]-unlit[0]) + "," + std::to_string(lit[1]-unlit[1]) +
                        "," + std::to_string(lit[2]-unlit[2]) + "," + std::to_string(lit[3]-unlit[3]));
                    if (lane==1) EXPECT_EQ(lit[2],unlit[2]);
                    else EXPECT_GT(lit[2],unlit[2]+2);
                }
            }
            if (lane == 2 && i == 0) {
                const auto drawPulse = [&](float ambient) {
                    SDL_SetRenderDrawColor(renderer.get(),32,40,48,255);
                    SDL_RenderClear(renderer.get());
                    A::lightReceivers(*app,ambient);
                    SDL_FlushRenderer(renderer.get());
                    Uint8 red{},green{},blue{},alpha{};
                    SDL_ReadSurfacePixel(target.get(),842,662,&red,&green,&blue,&alpha);
                    return int(red);
                };
                const auto dark = drawPulse(.07F), day = drawPulse(.94F);
                EXPECT_GT(dark,day);
                EXPECT_GT(day,32);
                std::array<double,48> samples{};
                for (auto &ms : samples) {
                    const auto start = std::chrono::steady_clock::now();
                    A::lightReceivers(*app,.07F);
                    SDL_FlushRenderer(renderer.get());
                    ms = std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
                }
                std::sort(samples.begin(),samples.end());
                std::cout << "F8 muzzle pulse, software renderer, P95 ms " << samples[45]
                          << ", receiver red dark/day " << dark << "/" << day << "\n";
            }
            for (const auto &hit:world.hitResultsLastUpdate()) {
                if (hit.targetKind!=HitTargetKind::Obstacle) continue;
                struck=true;
                EXPECT_LE(hit.position.x,kDeveloperLightingDoor.position.x+1);
                ASSERT_TRUE(A::lastMuzzle(*app));
                EXPECT_EQ(hit.shotId,A::lastMuzzle(*app)->id);
            }
        }
        EXPECT_EQ(struck,lane!=2);
        if (lane == 2) {
            const auto receiverRed = [&] {
                SDL_SetRenderDrawColor(renderer.get(),32,40,48,255);
                SDL_RenderClear(renderer.get());
                A::lightReceivers(*app,.07F);
                SDL_FlushRenderer(renderer.get());
                Uint8 r{},g{},b{},a{};
                SDL_ReadSurfacePixel(target.get(),842,662,&r,&g,&b,&a);
                return int(r);
            };
            const auto fading = receiverRed(); // 50 ms after capture.
            EXPECT_GT(fading,32);
            A::muzzleTick(*app,shot,.020F);
            EXPECT_EQ(receiverRed(),32); // The same shot has fully decayed.
        }
    }
}

TEST_F(PlayerMuzzleConsoleIntegrationTest, F8WindChangesLiveSmokeAndKeepsBurstThroughOpticsAndPause)
{
    constexpr float dt=1.F/60;
    A::muzzleConsole(*app,{400,220});
    ASSERT_FALSE(A::smokeWind(*app));
    A::muzzleConsole(*app,{820,270});
    EXPECT_EQ(A::smokeWind(*app),0.F);
    A::muzzleConsole(*app,{820,270});
    EXPECT_EQ(A::smokeWind(*app),48.F);
    auto &world=A::flow(*app).gameSession().world();
    GameplayInput input;
    input.aimWorldPosition={780,650};
    for(int i=0;i<36;++i) A::muzzleTick(*app,input,dt);
    input.fireJustPressed=input.firePressed=true;
    for(int i=0;i<96;++i) {
        A::muzzleTick(*app,input,dt);
        input.fireJustPressed=false;
    }
    ASSERT_TRUE(A::lastMuzzle(*app));
    EXPECT_GT(A::lastMuzzle(*app)->id,4U);
    input.firePressed=false;
    input.aimWorldPosition={550,400};
    input.moveLeft=true;
    for(int i=0;i<22;++i) A::muzzleTick(*app,input,dt);
    const auto &smoke=A::smoke(*app);
    const auto count=smoke.particleCount();
    ASSERT_GT(smoke.trailingSmokeCount(),0U);
    A::muzzleConsole(*app,{820,270});
    EXPECT_FALSE(A::smokeWind(*app));
    EXPECT_EQ(smoke.particleCount(),count);
    const auto center=opticTestPlayerCenter(world);
    const auto clip=weaponOpticProjection(WeaponOpticMode::Low,center,world.raidSpaceWorldSize(),
                                             kOpticTestWindow,raidWorldToScreen(center,ordinaryOpticTestCamera(world)));
    ASSERT_TRUE(A::paintOptic(*app,clip));
    A::sampleMuzzleOnly(*app,input);
    EXPECT_EQ(smoke.particleCount(),count);
    A::muzzleConsole(*app,{820,220});
    EXPECT_EQ(smoke.particleCount(),0U);
    EXPECT_FALSE(A::lastMuzzle(*app));
}

TEST_F(PlayerMuzzleConsoleIntegrationTest, F8DecorativeSmokeUsesBothWorldViewsAndClearsOnReset)
{
    A::muzzleConsole(*app,{400,220});
    const auto pixels = [&] {
        EXPECT_TRUE(SDL_RenderPresent(renderer.get()));
        const auto* data=static_cast<const Uint8*>(target->pixels);
        return std::vector<Uint8>{data,data+target->pitch*target->h};
    };
    auto& smoke=A::decorativeSmoke(*app);
    for (const float x : {400.F,620.F,820.F}) {
        SCOPED_TRACE(x);
        A::muzzleConsole(*app,{620,570});
        auto& world=A::flow(*app).gameSession().world();
        const auto center=opticTestPlayerCenter(world);
        GameplayInput input;
        input.aimWorldPosition={center.x+190.F,center.y-16.F};
        A::muzzleTick(*app,input,1.F/60);
        A::muzzleConsole(*app,{x,490});
        EXPECT_EQ(smoke.tipEnabled(),x==400.F);
        for (int i=0;i<24;++i) A::muzzleTick(*app,input,1.F/60);
        A::scene(*app);
        const auto ordinary=pixels();
        const auto projection=weaponOpticProjection(WeaponOpticMode::Low,center,world.raidSpaceWorldSize(),
            kOpticTestWindow,raidWorldToScreen(center,ordinaryOpticTestCamera(world)));
        ASSERT_TRUE(A::paintOptic(*app,projection));
        const auto scoped=pixels();
        A::sampleMuzzleOnly(*app,input);
        ASSERT_TRUE(A::paintOptic(*app,projection));
        EXPECT_EQ(pixels(),scoped);

        smoke.clear();
        A::scene(*app);
        EXPECT_NE(pixels(),ordinary);
        ASSERT_TRUE(A::paintOptic(*app,projection));
        EXPECT_NE(pixels(),scoped);
    }
    A::muzzleConsole(*app,{400,490});
    ASSERT_TRUE(smoke.tipEnabled());
    A::muzzleConsole(*app,{820,220});
    EXPECT_FALSE(smoke.tipEnabled());
    if (const auto* output=std::getenv("RAIDLINE_DECORATIVE_SMOKE_FRAMES")) {
        A::scene(*app);
        A::paintLightingPanel(*app);
        ASSERT_TRUE(SDL_RenderPresent(renderer.get()));
        const auto screenshot=std::filesystem::path(output).parent_path()/"f8-controls.bmp";
        ASSERT_TRUE(SDL_SaveBMP(target.get(),screenshot.string().c_str()));
    }
}


TEST_F(PlayerMuzzleConsoleIntegrationTest, HybridFireFollowsBarrelReceiptAndSharesPausedOpticState)
{
    A::muzzleConsole(*app,{440,532});
    auto &session=A::flow(*app).gameSession();
    const auto &world=session.world();
    auto &fire=A::groundFire(*app);
    const auto &smoke=A::explosionSmoke(*app);
    ASSERT_EQ(session.developerLightingPreset(),DeveloperLightingPreset::HybridFireMelee);
    ASSERT_EQ(world.volatileBarrels().size(),8U);
    ASSERT_TRUE(equippedAsset(session.profile(),EquipmentSlotKind::QuickMelee));
    ASSERT_TRUE(fire.ready());
    GameplayInput input;
    input.aimWorldPosition=kDeveloperFireCenters.front();
    const auto tick=[&](int count) {
        while (count-- > 0) A::muzzleTick(*app,input,1.F/60.F);
    };
    tick(40);
    input.firePressed=input.fireJustPressed=true;
    tick(1);
    input.firePressed=input.fireJustPressed=false;
    tick(95);
    ASSERT_TRUE(world.volatileBarrels().front().spent);
    ASSERT_EQ(smoke.activeCount(),1U);
    ASSERT_EQ(fire.activeCount(),1U);
    EXPECT_TRUE(world.explosionsLastUpdate().empty());

    const auto capture=[&] {
        EXPECT_TRUE(SDL_RenderPresent(renderer.get()));
        const auto *p=static_cast<const Uint8 *>(target->pixels);
        return std::vector<Uint8>{p,p+target->pitch*target->h};
    };
    const auto save=[&](const char *name) {
        if (const auto *root=std::getenv("RAIDLINE_HYBRID_FIRE_EVIDENCE"))
            EXPECT_TRUE(SDL_SaveBMP(target.get(),(std::filesystem::path(root)/name).string().c_str()));
    };
    const auto center=opticTestPlayerCenter(world);
    A::fullFrame(*app);
    const auto ordinary=capture();
    save("hybrid-fire-world.bmp");
    const auto view=weaponOpticProjection(WeaponOpticMode::Low,center,world.raidSpaceWorldSize(),
        kOpticTestWindow,raidWorldToScreen(*input.aimWorldPosition,ordinaryOpticTestCamera(world)));
    ASSERT_TRUE(A::paintOptic(*app,view));
    const auto scoped=capture();
    save("hybrid-fire-optic.bmp");
    const auto highView=weaponOpticProjection(WeaponOpticMode::High,center,world.raidSpaceWorldSize(),
        kOpticTestWindow,raidWorldToScreen(*input.aimWorldPosition,ordinaryOpticTestCamera(world)));
    ASSERT_TRUE(A::paintOptic(*app,highView));
    const auto high=capture();
    A::sampleMuzzleOnly(*app,input);
    ASSERT_TRUE(A::paintOptic(*app,view));
    EXPECT_TRUE(capture()==scoped);
    fire.clear();
    ASSERT_TRUE(A::paintOptic(*app,view));
    EXPECT_TRUE(capture()!=scoped);
    ASSERT_TRUE(A::paintOptic(*app,highView));
    EXPECT_TRUE(capture()!=high);
    A::fullFrame(*app);
    EXPECT_TRUE(capture()!=ordinary);
    A::paintLightingPanel(*app);
    capture();
    save("hybrid-fire-f8.bmp");
    A::muzzleConsole(*app,{620,570});
    EXPECT_EQ(fire.activeCount(),0U);
    EXPECT_FALSE(session.world().volatileBarrels().front().spent);
}

TEST_F(PlayerMuzzleConsoleIntegrationTest, HybridMeleeDrawsARealMissAndUsesBothDirections)
{
    A::muzzleConsole(*app,{440,532});
    const auto &world=A::flow(*app).gameSession().world();
    const auto center=opticTestPlayerCenter(world);
    GameplayInput input;
    const auto tick=[&](int n) { while (n-- > 0) A::muzzleTick(*app,input,1.F/60.F); };
    const auto &melee=world.melee();
    const auto capture=[&] {
        A::fullFrame(*app);
        const auto *p=static_cast<const Uint8 *>(target->pixels);
        return std::vector<Uint8>{p,p+target->pitch*target->h};
    };
    for (const float direction : {1.F,-1.F}) {
        input.aimWorldPosition={center.x+185.F*direction,center.y};
        tick(50);
        input.meleeJustPressed=true;
        tick(1);
        EXPECT_TRUE(melee.result().attempted);
        EXPECT_FALSE(melee.result().contact);
        EXPECT_GT(direction*melee.swingDirection().x,.8F);
        input.meleeJustPressed=false;
        tick(4);
        ASSERT_GT(melee.swingSeconds(),0.F);
        const auto active=capture();
        if (const auto *root=std::getenv("RAIDLINE_HYBRID_FIRE_EVIDENCE")) {
            const auto path=std::filesystem::path(root)/(direction>0 ? "hybrid-melee-right.bmp" : "hybrid-melee-left.bmp");
            EXPECT_TRUE(SDL_SaveBMP(target.get(),path.string().c_str()));
        }
        const_cast<WorldMeleeRuntime &>(melee).clearSwingPresentation();
        EXPECT_TRUE(capture()!=active);
    }
    tick(50);
    input.meleeHeavyHeld=input.meleeHeavyJustPressed=true;
    tick(1);
    input.meleeHeavyJustPressed=false;
    tick(5);
    EXPECT_FALSE(melee.heavySwing());
    input.meleeHeavyHeld=false;
    tick(1);
    EXPECT_EQ(melee.swingSeconds(),0.F);
    input.meleeHeavyHeld=input.meleeHeavyJustPressed=true;
    tick(1);
    input.meleeHeavyJustPressed=false;
    tick(29);
    EXPECT_TRUE(melee.heavySwing());
}

TEST_F(PlayerMuzzleConsoleIntegrationTest, HybridFireBudgetFarAndWallOcclusion)
{
    auto &fire=A::groundFire(*app);
    const auto open=RaidSpaceBlockerIndex::build({1280,720},{});
    const std::array blockers{BallisticBlocker{1,{{656,0},{12,720}}}};
    const auto walled=RaidSpaceBlockerIndex::build({1280,720},blockers);
    ASSERT_TRUE(open && walled);
    constexpr Vec2 origin{635,440};
    fire.accept(1,origin);
    fire.accept(1,origin);
    EXPECT_EQ(fire.activeCount(),1U);
    // First rising stream is only promoted into the near-player budget.
    for (int i=0;i<90;++i) fire.advance(1.F/60.F,{10,10});
    EXPECT_EQ(fire.accentCount(),0U);
    std::size_t peak{};
    for (int i=0;i<120;++i) {
        fire.advance(1.F/60.F,origin);
        peak=std::max(peak,fire.accentCount());
    }
    EXPECT_GT(peak,0U);
    EXPECT_LE(peak,HybridGroundFire::kAccentLimit);
    const auto paint=[&](const RaidSpaceBlockerIndex &walls) {
        SDL_SetRenderDrawColor(renderer.get(),0,0,0,255);
        SDL_RenderClear(renderer.get());
        const auto visible=[](Vec2) { return true; };
        fire.drawGround(renderer.get(),walls,visible);
        fire.draw(renderer.get(),walls,visible,false);
        fire.draw(renderer.get(),walls,visible,true);
        EXPECT_TRUE(SDL_RenderPresent(renderer.get()));
        std::size_t count{};
        const auto *pixels=static_cast<const Uint8 *>(target->pixels);
        for (int y=390;y<490;++y) for(int x=656;x<730;++x) {
            const auto *pixel=pixels+y*target->pitch+x*4;
            count+=pixel[0]!=0 || pixel[1]!=0 || pixel[2]!=0;
        }
        return count;
    };
    EXPECT_GT(paint(*open),40U);
    EXPECT_EQ(paint(*walled),0U);
    fire.advance(5.F,origin);
    EXPECT_EQ(fire.activeCount(),0U);
    fire.accept(1,origin);
    EXPECT_EQ(fire.activeCount(),0U);
    fire.clear();
    fire.accept(1,origin);
    EXPECT_EQ(fire.activeCount(),1U);
}

TEST_F(PlayerMuzzleConsoleIntegrationTest, HybridFireMeasureZeroOneFourEight)
{
    const auto *root=std::getenv("RAIDLINE_HYBRID_FIRE_EVIDENCE");
    if (!root) return;
    A::muzzleConsole(*app,{440,532});
    const auto &world=A::flow(*app).gameSession().world();
    // Sample all eight fire sources at near-player distance, with the same
    // full App render (including HUD and software Present) across all loads.
    ASSERT_TRUE(const_cast<Player &>(world.player()).setPosition({940,585}));
    GameplayInput input;
    input.aimWorldPosition={1110,600};
    const auto tick=[&] { A::muzzleTick(*app,input,1.F/60.F); };
    const auto p95=[](std::array<double,120> values) {
        std::ranges::sort(values);
        return values[113];
    };
    const auto seconds=[](auto begin,auto end) {
        return std::chrono::duration<double,std::milli>(end-begin).count();
    };
    auto &fire=A::groundFire(*app);
    const auto &walls=world.raidPresentationBlockers();
    std::ofstream log(std::filesystem::path(root)/"fire-p95.csv");
    ASSERT_TRUE(log);
    log<<"count,fx_update_and_submit_ms_p95,full_software_frame_ms_p95,peak_accents\n";
    for (unsigned count : {0U,1U,4U,8U}) {
        if (count) A::muzzleConsole(*app,{620,532});
        ASSERT_EQ(fire.activeCount(),count);
        for (int i=0;i<63;++i) { tick(); A::fullFrame(*app); }
        std::array<double,120> measured{};
        std::size_t peak{};
        for (auto &duration : measured) {
            const auto begin=std::chrono::steady_clock::now();
            tick();
            A::fullFrame(*app);
            duration=seconds(begin,std::chrono::steady_clock::now());
            peak=std::max(peak,fire.accentCount());
        }
        const double full=p95(measured);
        fire.clear();
        for (unsigned i=0;i<count;++i) fire.accept((1ULL<<62)+i+1,kDeveloperFireCenters[i]);
        const auto observer=opticTestPlayerCenter(world);
        const auto visible=[](Vec2) { return true; };
        for (int i=0;i<63;++i) fire.advance(1.F/60.F,observer);
        for (auto &duration : measured) {
            SDL_RenderClear(renderer.get());
            const auto begin=std::chrono::steady_clock::now();
            fire.advance(1.F/60.F,observer);
            fire.drawGround(renderer.get(),walls,visible);
            fire.draw(renderer.get(),walls,visible,false);
            fire.draw(renderer.get(),walls,visible,true);
            duration=seconds(begin,std::chrono::steady_clock::now());
            ASSERT_TRUE(SDL_RenderPresent(renderer.get()));
        }
        log<<count<<','<<p95(measured)<<','<<full<<','<<peak<<'\n';
    }
}

TEST_F(PlayerMuzzleConsoleIntegrationTest, F8ExplosionUsesCommittedGrenadeInBothViewsAfterFlash)
{
    A::muzzleConsole(*app,{400,220});
    auto& world=A::flow(*app).gameSession().world();
    auto& smoke=A::explosionSmoke(*app);
    ASSERT_TRUE(smoke.ready());
    const auto center=opticTestPlayerCenter(world);
    GameplayInput input;
    input.aimWorldPosition={820,640};
    A::muzzleTick(*app,input,1.F/60);
    A::muzzleConsole(*app,{820,356});
    ASSERT_TRUE(world.grenade().flight());
    EXPECT_EQ(smoke.activeCount(),0U);
    for (int i=0;i<135;++i) A::muzzleTick(*app,input,1.F/60);
    ASSERT_EQ(smoke.activeCount(),1U);
    for (int i=0;i<60;++i) A::muzzleTick(*app,input,1.F/60);
    EXPECT_FALSE(world.lastGrenadeExplosion());
    EXPECT_TRUE(world.explosionsLastUpdate().empty());
    ASSERT_EQ(smoke.activeCount(),1U);
    const auto pixels=[&] {
        EXPECT_TRUE(SDL_RenderPresent(renderer.get()));
        const auto* data=static_cast<const Uint8*>(target->pixels);
        return std::vector<Uint8>{data,data+target->pitch*target->h};
    };
    A::scene(*app);
    const auto ordinary=pixels();
    const auto view=weaponOpticProjection(WeaponOpticMode::Low,center,world.raidSpaceWorldSize(),
        kOpticTestWindow,raidWorldToScreen(*input.aimWorldPosition,ordinaryOpticTestCamera(world)));
    ASSERT_TRUE(A::paintOptic(*app,view));
    const auto scope=pixels();
    A::sampleMuzzleOnly(*app,input);
    ASSERT_TRUE(A::paintOptic(*app,view));
    EXPECT_TRUE(pixels()==scope) << "Paused optic rendering advanced the smoke";
    if (const auto* output=std::getenv("RAIDLINE_EXPLOSION_C_FRAMES")) {
        A::scene(*app);
        A::paintLightingPanel(*app);
        ASSERT_TRUE(SDL_RenderPresent(renderer.get()));
        const auto path=std::filesystem::path(output).parent_path()/"f8-controls.bmp";
        ASSERT_TRUE(SDL_SaveBMP(target.get(),path.string().c_str()));
    }
    smoke.clear();
    A::scene(*app);
    EXPECT_TRUE(pixels()!=ordinary) << "Explosion smoke changed no ordinary-view pixels";
    ASSERT_TRUE(A::paintOptic(*app,view));
    EXPECT_TRUE(pixels()!=scope) << "Explosion smoke changed no optic-view pixels";
    A::muzzleConsole(*app,{620,570});
    EXPECT_EQ(smoke.activeCount(),0U);
}

class DoorSmokeFrameTest : public PlayerMuzzleConsoleIntegrationTest
{
    void SetUp() override { setupTarget(true); }
};

TEST_F(DoorSmokeFrameTest, F8ClosingDoorClipsResidualSmokeInEveryView)
{
    A::muzzleConsole(*app,{620,356});
    auto &session=A::flow(*app).gameSession();
    const auto &world=session.world();
    auto &smoke=A::smokeScreen(*app);
    ASSERT_EQ(session.developerLightingPreset(),DeveloperLightingPreset::SmokeRoom);
    ASSERT_FALSE(session.developerLightingDoorOpen());
    constexpr Vec2 aim{915,640};
    GameplayInput input;
    input.aimWorldPosition=aim;
    const auto tick=[&](int frames) {
        for (int i=0;i<frames;++i) A::muzzleTick(*app,input,1.F/60);
    };
    tick(1);
    A::muzzleConsole(*app,{620,356});
    tick(242);
    A::muzzleConsole(*app,{820,402});
    ASSERT_TRUE(session.developerLightingDoorOpen());
    tick(180);
    A::muzzleConsole(*app,{620,356});
    ASSERT_FALSE(A::smokeSupply(*app));
    A::muzzleConsole(*app,{820,402});
    ASSERT_FALSE(session.developerLightingDoorOpen());
    tick(15);
    ASSERT_TRUE(smoke.active());
    ASSERT_TRUE(world.smoke().clouds().empty()); // Isolate visual smoke from tactical denial.

    // Freeze the same plume on both sides of the door. Compare each region
    // to its own smoke-free image at the same projection and door position.
    using Patch=std::vector<Uint8>;
    constexpr std::array modes{WeaponOpticMode::None,WeaponOpticMode::Low,WeaponOpticMode::High};
    const auto capture=[&](bool open) {
        if (open!=session.developerLightingDoorOpen()) A::muzzleConsole(*app,{820,402});
        EXPECT_EQ(session.developerLightingDoorOpen(),open);
        EXPECT_EQ(world.raidObservation().pointVisible(aim),open);
        std::array<std::array<Patch,2>,3> images;
        for (std::size_t i=0;i<modes.size();++i) {
            const auto view=weaponOpticProjection(modes[i],opticTestPlayerCenter(world),
                world.raidSpaceWorldSize(),kOpticTestWindow,raidWorldToScreen(aim,ordinaryOpticTestCamera(world)));
            if (modes[i]==WeaponOpticMode::None) A::scene(*app);
            else EXPECT_TRUE(A::paintOpticCenteredOn(*app,view,aim));
            EXPECT_TRUE(probe.sample(renderer.get(),target.get())) << SDL_GetError();
            for (int side=0;side<2;++side) {
                const float left=side?880.F:816.F;
                const auto a=view.worldToScreen({left,628});
                const auto b=view.worldToScreen({left+38,652});
                if (a.x<0 || a.y<0 || b.x>target->w || b.y>target->h) {
                    ADD_FAILURE()<<"Probe outside render target";
                    continue;
                }
                auto &patch=images[i][side];
                for (int y=static_cast<int>(a.y);y<static_cast<int>(b.y);++y) {
                    const auto *row=static_cast<const Uint8 *>(target->pixels)+y*target->pitch;
                    patch.insert(patch.end(),row+4*static_cast<int>(a.x),row+4*static_cast<int>(b.x));
                }
            }
        }
        return images;
    };
    const auto closed=capture(false);
    const auto reopened=capture(true);
    smoke.clear();
    const auto clearOpen=capture(true);
    const auto clearClosed=capture(false);
    const auto changed=[](const Patch &a,const Patch &b) {
        EXPECT_EQ(a.size(),b.size());
        unsigned count{};
        for (std::size_t i=0;i+3<std::min(a.size(),b.size());i+=4)
            count+=a[i]!=b[i] || a[i+1]!=b[i+1] || a[i+2]!=b[i+2];
        return count;
    };
    for (std::size_t i=0;i<modes.size();++i) {
        SCOPED_TRACE(static_cast<int>(modes[i]));
        EXPECT_GT(changed(closed[i][0],clearClosed[i][0]),0U)<<"near-side smoke disappeared";
        EXPECT_GT(changed(reopened[i][1],clearOpen[i][1]),0U)<<"far-side smoke was discarded";
        EXPECT_EQ(changed(closed[i][1],clearClosed[i][1]),0U)<<"smoke visible through closed door";
    }
}

TEST_F(PlayerMuzzleConsoleIntegrationTest, F8SmokeRoomUsesRealDoorAndSharesPausedFieldWithOptics)
{
    A::muzzleConsole(*app,{620,356});
    auto &session = A::flow(*app).gameSession();
    auto &world = session.world();
    auto &smoke = A::smokeScreen(*app);
    ASSERT_EQ(session.developerLightingPreset(), DeveloperLightingPreset::SmokeRoom);
    ASSERT_FALSE(world.inOutdoorRaidSpace());
    ASSERT_FALSE(session.developerLightingDoorOpen());
    EXPECT_FALSE(world.raidPresentationBlockers().hasLineOfSight({833,640},{915,640}));

    GameplayInput input;
    input.aimWorldPosition = {915,640};
    const auto tick = [&] (int frames) {
        for (int i=0; i<frames; ++i) A::muzzleTick(*app,input,1.F/60);
    };
    const auto pixels = [&] {
        EXPECT_TRUE(SDL_RenderPresent(renderer.get()));
        const auto *data = static_cast<const Uint8*>(target->pixels);
        return std::vector<Uint8>{data,data+target->pitch*target->h};
    };
    const auto save = [&] (const char *name) {
        if (const auto *folder = std::getenv("RAIDLINE_SMOKE_SCREEN_EVIDENCE")) {
            ASSERT_TRUE(SDL_RenderPresent(renderer.get()));
            const auto path = std::filesystem::path(folder)/name;
            ASSERT_TRUE(SDL_SaveBMP(target.get(),path.string().c_str()));
        }
    };

    tick(1);
    A::muzzleConsole(*app,{620,356});
    ASSERT_TRUE(A::smokeSupply(*app));
    tick(20);
    EXPECT_FALSE(smoke.active());
    tick(222);
    ASSERT_TRUE(smoke.active());
    EXPECT_TRUE(world.smoke().clouds().empty());
    A::scene(*app);
    save("smoke-f8-closed.bmp");
    A::paintLightingPanel(*app);
    save("smoke-f8-controls.bmp");

    A::muzzleConsole(*app,{820,402});
    ASSERT_TRUE(session.developerLightingDoorOpen());
    EXPECT_TRUE(world.raidPresentationBlockers().hasLineOfSight({833,640},{915,640}));
    tick(150);
    A::muzzleConsole(*app,{620,356});
    ASSERT_FALSE(A::smokeSupply(*app));
    tick(36);
    ASSERT_TRUE(smoke.active()) << "Stopping supply must preserve the visible tail";

    A::scene(*app);
    const auto ordinary = pixels();
    save("smoke-f8-open-tail.bmp");
    const auto center = opticTestPlayerCenter(world);
    const auto view = weaponOpticProjection(WeaponOpticMode::Low,center,world.raidSpaceWorldSize(),
        kOpticTestWindow,raidWorldToScreen(*input.aimWorldPosition,ordinaryOpticTestCamera(world)));
    ASSERT_TRUE(A::paintOptic(*app,view));
    const auto scoped = pixels();
    save("smoke-f8-optic-tail.bmp");
    A::sampleMuzzleOnly(*app,input);
    ASSERT_TRUE(A::paintOptic(*app,view));
    EXPECT_TRUE(pixels()==scoped) << "A paused draw advanced the smoke";

    smoke.clear();
    A::scene(*app);
    EXPECT_TRUE(pixels()!=ordinary) << "The ordinary view omitted the field";
    ASSERT_TRUE(A::paintOptic(*app,view));
    EXPECT_TRUE(pixels()!=scoped) << "The optic view omitted the field";

    A::muzzleConsole(*app,{620,356});
    tick(66);
    ASSERT_TRUE(smoke.active());
    const auto portals = world.visibleRaidSpacePortals();
    ASSERT_EQ(portals.size(),1U);
    ASSERT_TRUE(portals.front().returnsOutside);
    const auto bounds = portals.front().bounds;
    const float half = world.player().size() * .5F;
    ASSERT_TRUE(const_cast<Player &>(world.player()).setPosition(
        {bounds.position.x+bounds.size.x*.5F-half,bounds.position.y+bounds.size.y*.5F-half}));
    ASSERT_TRUE(world.raidSpacePortalInteractionInRange());
    auto leave = input;
    leave.interactJustPressed = true;
    A::muzzleTick(*app,leave,1.F/60);
    EXPECT_TRUE(world.inOutdoorRaidSpace());
    EXPECT_FALSE(smoke.active());
    EXPECT_FALSE(A::smokeSupply(*app));
    A::muzzleConsole(*app,{620,356});
    EXPECT_FALSE(session.world().inOutdoorRaidSpace());
    EXPECT_FALSE(session.developerLightingDoorOpen());
}

TEST_F(PlayerMuzzleConsoleIntegrationTest, CommittedCanisterPresentsAfterLandingAndKeepsTailWhenTheZoneExpires)
{
    const auto &content = publishedContentRegistry();
    const auto &item = content.item(ItemDefinitionId{"item.throwable.smoke_canister"});
    ASSERT_TRUE(item.smokeUse);
    auto profile = makeNewAlphaProfile("smoke-screen-ordinary-raid",content);
    profile.tutorial = TutorialProgress::Complete;
    const auto &rig = content.item(ItemDefinitionId{"item.container.chest_rig_small"});
    const auto rigId = profile.assets.create(rig,EquippedAssetLocation{EquipmentSlotKind::ChestRig});
    const auto pocket = ProfileContainerId::compartment(rigId,0);
    const auto fit = findFirstProfileFit(profile,content,pocket,item,ItemOrientation::Degrees0);
    ASSERT_TRUE(fit);
    const auto smokeId = profile.assets.create(item,StoredAssetLocation{pocket,*fit},1);
    const auto saves = temporary.path()/"ordinary-raid";
    ASSERT_TRUE(SaveRepository{saves}.save(profile,content.contentVersion()).succeeded);
    auto &flow = A::flow(*app);
    flow.configurePersistence(saves);
    ASSERT_TRUE(flow.continueGame());
    ASSERT_TRUE(flow.deploy(MapDefinitionId{"map.v0.test"}));
    auto &session = flow.gameSession();
    auto &world = session.world();
    auto &smoke = A::smokeScreen(*app);
    const auto center = opticTestPlayerCenter(world);
    GameplayInput input;
    std::optional<SmokeLanding> landing;
    for (const auto step : {Vec2{180,0},Vec2{0,180},Vec2{-180,0},Vec2{0,-180}}) {
        input.aimWorldPosition = {center.x+step.x,center.y+step.y};
        landing = world.previewSmoke(*input.aimWorldPosition,*item.smokeUse);
        if (landing) break;
    }
    ASSERT_TRUE(landing);
    const auto point = landing->point;
    ASSERT_TRUE(session.beginThrowableSelection());
    const auto receipt = session.throwThrowable(smokeId,*input.aimWorldPosition,
        {session.profile().revision,"throw-ordinary-smoke-sdl"});
    ASSERT_TRUE(receipt.succeeded) << receipt.message;
    EXPECT_EQ(session.profile().assets.find(smokeId),nullptr);
    for (int i=0; i<24; ++i) A::muzzleTick(*app,input,1.F/60);
    EXPECT_TRUE(world.smoke().flight());
    EXPECT_FALSE(smoke.active());

    for (int i=0; i<270; ++i) A::muzzleTick(*app,input,1.F/60);
    ASSERT_EQ(world.smoke().clouds().size(),1U);
    EXPECT_EQ(world.smoke().clouds().front().point.x,point.x);
    EXPECT_EQ(world.smoke().clouds().front().point.y,point.y);
    EXPECT_TRUE(world.smokeBlocksSight({point.x-170,point.y},{point.x+170,point.y}));
    ASSERT_TRUE(smoke.active());

    const auto remaining = world.smoke().clouds().front().remainingSeconds;
    A::revisitAtRest(*app);
    ASSERT_TRUE(smoke.active());
    const auto restored = [&] {
        EXPECT_TRUE(SDL_SetRenderDrawColor(renderer.get(),0,0,0,255));
        EXPECT_TRUE(SDL_RenderClear(renderer.get()));
        smoke.draw(renderer.get(),{{point.x-128,point.y-128},{256,256}});
        EXPECT_TRUE(SDL_RenderPresent(renderer.get()));
        const auto *pixels = static_cast<const Uint8*>(target->pixels);
        return std::vector<Uint8>{pixels,pixels+target->pitch*target->h};
    };
    const auto first = restored();
    EXPECT_EQ(restored(),first);
    EXPECT_DOUBLE_EQ(world.smoke().clouds().front().remainingSeconds,remaining);
    smoke.clear();
    EXPECT_NE(first,restored());
    A::revisitAtRest(*app);

    for (int i=0; i<230; ++i) A::muzzleTick(*app,input,1.F/60);
    EXPECT_TRUE(world.smoke().clouds().empty());
    EXPECT_FALSE(world.smokeBlocksSight({point.x-170,point.y},{point.x+170,point.y}));
    ASSERT_TRUE(smoke.active());
    const auto capture = [&] {
        EXPECT_TRUE(SDL_RenderPresent(renderer.get()));
        const auto *pixels = static_cast<const Uint8*>(target->pixels);
        return std::vector<Uint8>{pixels,pixels+target->pitch*target->h};
    };
    A::scene(*app);
    const auto tail = capture();
    smoke.clear();
    A::scene(*app);
    EXPECT_TRUE(capture()!=tail) << "The ordinary view omitted the tail when gameplay cover stopped";
}

TEST_F(PlayerMuzzleConsoleIntegrationTest, F8FourEffectsUsesActualShotsAndResolvedFootsteps)
{
    constexpr float dt=1.F/60;
    A::muzzleConsole(*app,{440,356});
    auto &session=A::flow(*app).gameSession();
    auto &world=const_cast<GameplayWorld&>(session.world());
    auto &vfx=A::fieldEffects(*app);
    ASSERT_EQ(session.developerLightingPreset(),DeveloperLightingPreset::FourEffects);
    ASSERT_TRUE(session.activeAlphaWeapon());
    ASSERT_EQ(session.profile().assets.find(*session.activeAlphaWeapon())->definitionId.value(),"item.weapon.mp5");
    GameplayInput input;
    std::vector<HitResult> impacts;
    const auto tick=[&] {
        A::muzzleTick(*app,input,dt);
        const auto hits=world.hitResultsLastUpdate();
        impacts.insert(impacts.end(),hits.begin(),hits.end());
    };
    const auto fire=[&](Vec2 aim) {
        input.aimWorldPosition=aim;
        for (int i=0;i<40;++i) tick();
        input.fireJustPressed=input.firePressed=true;
        tick();
        input.fireJustPressed=input.firePressed=false;
        for (int i=0;i<30;++i) tick();
    };
    fire({858,472});
    ASSERT_EQ(vfx.impactCount(),1U);
    ASSERT_EQ(vfx.casingCount(),1U);
    input.cycleFireModeJustPressed=true;
    A::muzzleTick(*app,input,dt);
    input.cycleFireModeJustPressed=false;
    fire({858,742});
    EXPECT_EQ(vfx.impactCount(),4U);
    EXPECT_EQ(vfx.casingCount(),4U);
    A::sampleMuzzleOnly(*app,input);
    EXPECT_EQ(vfx.casingCount(),4U);

    input.cycleFireModeJustPressed=true; // burst -> auto
    A::muzzleTick(*app,input,dt);
    input.cycleFireModeJustPressed=false;
    A::muzzleTick(*app,input,dt);
    input.cycleFireModeJustPressed=true; // auto -> semi
    A::muzzleTick(*app,input,dt);
    input.cycleFireModeJustPressed=false;
    const auto weapon=session.equippedWeaponUse(*session.activeAlphaWeapon());
    auto handling=deriveWeaponHandling(weapon);
    handling.minimumSpreadDegrees=handling.maximumSpreadDegrees=0.F;
    handling.recoilInitialSpeed=0.F;
    world.configureWeaponFire(weapon,handling,false);
    ASSERT_EQ(world.enemies().size(),2U);
    input.aimDownSights=true;
    for (int shot=0;shot<10 && !world.enemies().empty();++shot) {
        const auto body=world.enemies().front().bounds();
        const Vec2 aim{body.position.x+12.F,body.position.y+7.F};
        input.aimWorldPosition=aim;
        for (int i=0;i<48;++i) tick();
        // Correct the settled reticle, just as a player does after recoil.
        const auto reticle=world.weaponAimWorldPosition();
        input.aimMotionDelta=Vec2{aim.x-reticle.x,aim.y-reticle.y};
        tick();
        input.aimMotionDelta.reset();
        ASSERT_NEAR(world.weaponAimWorldPosition().y,aim.y,1.F);
        input.fireJustPressed=input.firePressed=true;
        tick();
        input.fireJustPressed=input.firePressed=false;
        for(int i=0;i<30;++i) tick();
    }
    input.aimDownSights=false;
    testing::Message shotTrace;
    for (const auto &hit:impacts)
        shotTrace<<hit.targetId<<":"<<static_cast<int>(hit.region)<<"@"
            <<hit.position.x<<","<<hit.position.y<<" killed "<<hit.targetKilled<<"\n";
    ASSERT_TRUE(world.enemies().empty()) << shotTrace;
    for (int i=0;i<85;++i) A::muzzleTick(*app,input,dt);
    auto &blood=A::blood(*app);
    EXPECT_EQ(A::settledInfected(blood),(std::pair<std::size_t,std::size_t>{1,1}));
    EXPECT_GT(A::poolPixels(blood),90U);
    ASSERT_EQ(std::ranges::count_if(impacts,[](const HitResult &hit) {
        return hit.fatalUnarmoredHead;
    }),2);
    const auto *evidence=std::getenv("RAIDLINE_FOUR_EFFECTS_EVIDENCE");
    if (evidence) {
        A::scene(*app);
        ASSERT_TRUE(SDL_RenderPresent(renderer.get()));
        const auto path=std::filesystem::path(evidence)/"f8-four-effects-world.bmp";
        ASSERT_TRUE(SDL_SaveBMP(target.get(),path.string().c_str()));
    }

    auto &player=const_cast<Player&>(world.player());
    ASSERT_TRUE(player.setPosition({434,416}));
    A::muzzleTick(*app,input,dt);
    const auto before=vfx.footfallCount();
    input.moveRight=true;
    for (int i=0;i<45;++i) A::muzzleTick(*app,input,dt);
    input.moveRight=false;
    A::muzzleTick(*app,input,dt);
    ASSERT_GT(vfx.footfallCount(),before);
    const auto stopped=vfx.footfallCount();
    for (int i=0;i<20;++i) A::muzzleTick(*app,input,dt);
    EXPECT_EQ(vfx.footfallCount(),stopped);

    A::scene(*app);
    A::paintLightingPanel(*app);
    if (evidence) {
        ASSERT_TRUE(SDL_RenderPresent(renderer.get()));
        const auto path=std::filesystem::path(evidence)/"f8-four-effects.bmp";
        ASSERT_TRUE(SDL_SaveBMP(target.get(),path.string().c_str()));
    }
    A::muzzleConsole(*app,{620,570});
    EXPECT_EQ(vfx.casingCount(),0U);
    EXPECT_EQ(vfx.footfallCount(),0U);
    EXPECT_EQ(A::poolPixels(A::blood(*app)),0U);
}

TEST_F(PlayerMuzzleConsoleIntegrationTest, F8FootContactsTrackPlantedSolesAndKeepFirstSplashVisible)
{
    constexpr float dt=1.F/60;
    A::muzzleConsole(*app,{440,356});
    auto &world=A::flow(*app).gameSession().world();
    auto &vfx=A::fieldEffects(*app);
    auto &player=const_cast<Player&>(world.player());
    ASSERT_TRUE(player.setPosition({430,415}));
    GameplayInput input;
    input.aimWorldPosition={450,130}; // The trailing shoes are in the local rear blind area.
    A::muzzleTick(*app,input,dt);
    const auto patch=[&](Vec2 at) {
        const auto center=raidWorldToScreen(at,ordinaryOpticTestCamera(world));
        std::vector<std::array<Uint8,4>> pixels;
        EXPECT_TRUE(SDL_RenderPresent(renderer.get()));
        for (int y=-13;y<=4;++y) for (int x=-17;x<=17;++x) {
            std::array<Uint8,4> color{};
            EXPECT_TRUE(SDL_ReadSurfacePixel(target.get(),static_cast<int>(center.x)+x,
                static_cast<int>(center.y)+y,&color[0],&color[1],&color[2],&color[3]));
            pixels.push_back(color);
        }
        return pixels;
    };
    const auto save=[&](const char *name) {
        if (const auto *folder=std::getenv("RAIDLINE_FOOT_CASE_EVIDENCE")) {
            ASSERT_TRUE(SDL_RenderPresent(renderer.get()));
            const auto path=std::filesystem::path(folder)/name;
            ASSERT_TRUE(SDL_SaveBMP(target.get(),path.string().c_str()));
        }
    };
    const auto contact=[&] {
        const auto before=vfx.footfallCount();
        for (int frame=0;frame<60 && vfx.footfallCount()==before;++frame)
            A::muzzleTick(*app,input,dt);
        EXPECT_EQ(vfx.footfallCount(),before+1);
        const auto mark=A::footMark(*app);
        EXPECT_TRUE(mark);
        if (mark) {
            const auto feet=A::feetOnScreen(*app);
            const auto sole=feet[mark->tilt>0.F ? 0 : 1];
            EXPECT_TRUE(sole.onGround);
            EXPECT_NEAR(sole.sole.x,mark->at.x,.01F);
            EXPECT_NEAR(sole.sole.y,mark->at.y,.01F);
        }
        return mark;
    };

    input.moveRight=true;
    const auto first=contact();
    ASSERT_TRUE(first);
    ASSERT_LT(first->power,.35F);
    ASSERT_NE(A::authoredGun(*app),AuthoredGunKind::Unarmed);
    EXPECT_EQ(A::authoredMotion(*app).clip,PlayerMotionClip::StandToWalk);
    A::scene(*app);
    EXPECT_FALSE(A::isPointVisible(*app,first->at));
    const auto splash=patch(first->at);
    save("water-contact.bmp");
    A::hideFootAir(*app,[&] {A::scene(*app);});
    EXPECT_NE(patch(first->at),splash);
    save("water-contact-control.bmp");
    RecordProperty("first_contact_x",first->at.x);
    RecordProperty("first_contact_y",first->at.y);
    for (int i=0;i<2;++i) A::muzzleTick(*app,input,dt);
    EXPECT_FLOAT_EQ(A::footMark(*app)->at.x,first->at.x);
    EXPECT_FLOAT_EQ(A::footMark(*app)->at.y,first->at.y);

    // The next supported frame transfers to the opposite foot in the real gait.
    const auto other=contact();
    ASSERT_TRUE(other);
    EXPECT_LT(other->tilt*first->tilt,0.F);
    input.sprint=true;
    const auto run=contact();
    ASSERT_TRUE(run);
    EXPECT_GT(run->power,.65F);
    EXPECT_NEAR(A::footMark(*app)->at.y,run->at.y,.01F);
    input.sprint=false;
    input.moveRight=false;
    for (int i=0;i<12;++i) A::muzzleTick(*app,input,dt);
    input.moveRight=true;
    input.sprint=true;
    for (int i=0;i<18;++i) A::muzzleTick(*app,input,dt);
    ASSERT_EQ(A::authoredMotion(*app).clip,PlayerMotionClip::Run);
    input.sprint=false;
    A::muzzleTick(*app,input,dt);
    EXPECT_EQ(A::authoredMotion(*app).clip,PlayerMotionClip::RunToWalk);
    input.moveRight=false;
    const auto beforeStop=vfx.footfallCount();
    for (int i=0;i<30;++i) A::muzzleTick(*app,input,dt);
    EXPECT_LE(vfx.footfallCount(),beforeStop+1);
    const auto stopped=vfx.footfallCount();
    input.aimWorldPosition={185,470};
    for (int i=0;i<45;++i) A::muzzleTick(*app,input,dt);
    EXPECT_EQ(vfx.footfallCount(),stopped);

    // Sprint in the bottom lane with the opposite facing and verify mud touches the boot.
    ASSERT_TRUE(player.setPosition({675,718}));
    A::muzzleTick(*app,input,dt);
    input.moveLeft=input.sprint=true;
    const auto mud=contact();
    ASSERT_TRUE(mud);
    EXPECT_LT(mud->direction,0.F);
    EXPECT_GT(mud->power,.65F);
    A::scene(*app);
    save("mud-contact.bmp");

    // Use the authored unarmed entry and then keep movement pressed against real F8 cover.
    input.moveLeft=input.sprint=false;
    A::unequipTrialLoadout(*app);
    ASSERT_TRUE(player.setPosition({689,396}));
    input.aimWorldPosition={1060,415};
    A::muzzleTick(*app,input,dt);
    input.moveRight=true;
    ASSERT_TRUE(contact());
    EXPECT_EQ(A::authoredGun(*app),AuthoredGunKind::Unarmed);
    input.sprint=true;
    A::muzzleTick(*app,input,dt);
    EXPECT_EQ(A::authoredMotion(*app).clip,PlayerMotionClip::WalkToRunNear);
    for (int i=0;i<65;++i) A::muzzleTick(*app,input,dt);
    const auto againstWall=player.position();
    const auto contactCount=vfx.footfallCount();
    for (int i=0;i<55;++i) A::muzzleTick(*app,input,dt);
    EXPECT_FLOAT_EQ(againstWall.x,player.position().x);
    EXPECT_EQ(vfx.footfallCount(),contactCount);
}

TEST_F(PlayerMuzzleConsoleIntegrationTest, F8ActualEjectionRendersOverTheGunInOrdinaryOpticsAndSmoke)
{
    constexpr float dt=1.F/60;
    auto &session=A::flow(*app).gameSession();
    const auto replay=[&](const char *label,bool optics,bool legacySmoke) {
        SCOPED_TRACE(label);
        auto &world=session.world();
        auto &vfx=A::fieldEffects(*app);
        GameplayInput input;
        const auto player=opticTestPlayerCenter(world);
        input.aimWorldPosition={player.x+175,player.y};
        for (int i=0;i<45;++i) A::muzzleTick(*app,input,dt);
        if (legacySmoke) {
            A::populateOutdoorSmoke(*app,{player.x+56.F,player.y});
            ASSERT_TRUE(A::smokeScreen(*app).active());
            ASSERT_FALSE(world.lightConeObservationEnabled());
        }
        input.fireJustPressed=input.firePressed=true;
        A::muzzleTick(*app,input,dt);
        ASSERT_TRUE(world.shotFiredLastUpdate());
        ASSERT_EQ(vfx.casingCount(),1U);
        const auto pose=A::casingPose(*app);
        ASSERT_FALSE(pose.floor);
        const Vec2 port{pose.ground.x,pose.ground.y-pose.height};
        const auto read=[&](Vec2 screen) {
            EXPECT_TRUE(SDL_RenderPresent(renderer.get()));
            std::vector<std::array<Uint8,4>> pixels;
            for (int y=-6;y<=6;++y) for (int x=-6;x<=6;++x) {
                std::array<Uint8,4> rgba{};
                EXPECT_TRUE(SDL_ReadSurfacePixel(target.get(),static_cast<int>(screen.x)+x,
                    static_cast<int>(screen.y)+y,&rgba[0],&rgba[1],&rgba[2],&rgba[3]));
                pixels.push_back(rgba);
            }
            return pixels;
        };
        const auto save=[&](std::string name) {
            if (const auto *folder=std::getenv("RAIDLINE_FOOT_CASE_EVIDENCE")) {
                ASSERT_TRUE(SDL_RenderPresent(renderer.get()));
                const auto path=std::filesystem::path(folder)/(name+".bmp");
                ASSERT_TRUE(SDL_SaveBMP(target.get(),path.string().c_str()));
            }
        };
        const auto camera=ordinaryOpticTestCamera(world);
        const auto avatarPixel=raidWorldToScreen(port,camera);
        SDL_SetRenderTarget(renderer.get(),nullptr);
        SDL_SetRenderViewport(renderer.get(),nullptr);
        SDL_SetRenderScale(renderer.get(),1.F,1.F);
        SDL_SetRenderDrawColor(renderer.get(),0,0,0,255);
        SDL_RenderClear(renderer.get());
        const SDL_Rect viewport{-static_cast<int>(std::lround(camera.x)),
                                -static_cast<int>(std::lround(camera.y)),1280,720};
        SDL_SetRenderViewport(renderer.get(),&viewport);
        A::avatarReference(*app);
        SDL_SetRenderViewport(renderer.get(),nullptr);
        const auto reference=read(avatarPixel);
        ASSERT_TRUE(std::ranges::any_of(reference,[](const auto &p){return p[0]||p[1]||p[2];}));

        for (const auto mode : {WeaponOpticMode::None,WeaponOpticMode::Low,WeaponOpticMode::High}) {
            if (!optics && mode!=WeaponOpticMode::None) continue;
            const std::string name=std::string(label)+"-"+std::to_string(static_cast<int>(mode));
            SCOPED_TRACE(name);
            const auto view=weaponOpticProjection(mode,player,world.raidSpaceWorldSize(),kOpticTestWindow,
                raidWorldToScreen(port,camera));
            const auto point=mode==WeaponOpticMode::None ? avatarPixel : view.worldToScreen(port);
            const auto draw=[&] {
                if (mode==WeaponOpticMode::None) A::scene(*app);
                else EXPECT_TRUE(A::paintOptic(*app,view));
            };
            draw();
            const auto shell=read(point);
            save(name);
            auto casings=A::swapCasings(*app);
            draw();
            const auto control=read(point);
            save(name+"-control");
            A::swapCasings(*app,std::move(casings));
            EXPECT_NE(shell,control);
            if (mode==WeaponOpticMode::None) {
                int coversAvatar=0;
                for (std::size_t i=0;i<shell.size();++i)
                    if (reference[i][0]||reference[i][1]||reference[i][2])
                        coversAvatar+=shell[i]!=control[i];
                EXPECT_GT(coversAvatar,0);
            }
            draw();
            EXPECT_EQ(shell,read(point)); // Rendering does not advance the shell.
        }
        vfx.advance(1.F,world.raidPresentationBlockers());
        EXPECT_TRUE(A::casingPose(*app).floor);
    };

    A::muzzleConsole(*app,{440,356});
    replay("outdoor-casing",true,false);
    A::muzzleConsole(*app,{620,356});
    ASSERT_TRUE(session.equipMuzzleCalibrationWeapon(ItemDefinitionId{"item.weapon.mp5"}));
    replay("indoor-casing",false,false);
    A::muzzleConsole(*app,{440,356});
    A::outdoors(*app,{},1,false);
    replay("outdoor-smoke-casing",false,true);

    auto &vfx=A::fieldEffects(*app);
    vfx.clear();
    const std::array wall{BallisticBlocker{71,{{600,340},{6,132}}}};
    const auto geometry=RaidSpaceBlockerIndex::build({1280,720},wall);
    ASSERT_TRUE(geometry);
    vfx.eject(1,{625,390},{1,0},false,5.F,30.F,*geometry);
    for (int i=0;i<60;++i) {
        EXPECT_GT(A::casingPose(*app).ground.x,606.F);
        vfx.advance(dt,*geometry);
    }
    EXPECT_TRUE(A::casingPose(*app).floor);
}

TEST_F(PlayerMuzzleConsoleIntegrationTest, F8EqualResolvedWalkDistanceKeepsTheSameFootfallCadence)
{
    constexpr float dt=1.F/60;
    auto &session=A::flow(*app).gameSession();
    std::array<std::size_t,3> counts{};
    std::array<float,3> distances{};
    for (std::size_t i=0;i<counts.size();++i) {
        SCOPED_TRACE(i);
        A::muzzleConsole(*app,{440,356});
        auto &player=const_cast<Player&>(session.world().player());
        ASSERT_TRUE(player.setPosition({431,718}));
        auto &effects=A::fieldEffects(*app);
        GameplayInput input;
        input.aimWorldPosition={1040,729};
        A::muzzleTick(*app,input,dt);
        const float origin=player.position().x;
        const int hold=std::array{60,2,4}[i];
        int moved=0, step=0;
        while (moved<60) {
            input.moveRight=step++%(hold+1)<hold;
            const auto before=effects.footfallCount();
            A::muzzleTick(*app,input,dt);
            if (input.moveRight) ++moved;
            else EXPECT_EQ(effects.footfallCount(),before);
        }
        const auto beforeRelease=effects.footfallCount();
        input.moveRight=false;
        A::muzzleTick(*app,input,dt);
        EXPECT_EQ(effects.footfallCount(),beforeRelease);
        distances[i]=player.position().x-origin;
        counts[i]=effects.footfallCount();
        RecordProperty("walk_hold_"+std::to_string(hold)+"_distance",std::to_string(distances[i]));
        RecordProperty("walk_hold_"+std::to_string(hold)+"_prints",static_cast<int>(counts[i]));
    }
    EXPECT_NEAR(distances[0],240.F,.01F);
    EXPECT_NEAR(distances[1],distances[0],.01F);
    EXPECT_NEAR(distances[2],distances[0],.01F);
    EXPECT_EQ(counts,(std::array<std::size_t,3>{3,3,3}));

    A::muzzleConsole(*app,{440,356});
    auto &player=const_cast<Player&>(session.world().player());
    ASSERT_TRUE(player.setPosition({431,718}));
    auto &effects=A::fieldEffects(*app);
    GameplayInput input;
    input.aimWorldPosition={1040,729};
    A::muzzleTick(*app,input,dt);
    const float origin=player.position().x;
    for (int cycle=0;cycle<24;++cycle) {
        input.moveRight=true;
        A::muzzleTick(*app,input,dt);
        input.moveRight=false;
        A::muzzleTick(*app,input,dt);
        input.moveLeft=true;
        A::muzzleTick(*app,input,dt);
        input.moveLeft=false;
        A::muzzleTick(*app,input,dt);
    }
    EXPECT_NEAR(player.position().x,origin,.01F);
    EXPECT_EQ(effects.footfallCount(),0U);
    RecordProperty("back_and_forth_path_distance",192);
    RecordProperty("back_and_forth_prints",static_cast<int>(effects.footfallCount()));
    for (int cycle=0;cycle<24;++cycle) {
        input.moveRight=true;
        input.moveLeft=false;
        A::muzzleTick(*app,input,dt);
        A::muzzleTick(*app,input,dt);
        input.moveRight=false;
        input.moveLeft=true;
        A::muzzleTick(*app,input,dt);
        A::muzzleTick(*app,input,dt);
    }
    EXPECT_NEAR(player.position().x,origin,.01F);
    EXPECT_LE(effects.footfallCount(),1U);
    RecordProperty("eight_pixel_reversals_prints",static_cast<int>(effects.footfallCount()));
    input.moveLeft=false;
    A::muzzleTick(*app,input,dt);

    input.moveRight=input.sprint=true;
    for (int tick=0;tick<22;++tick) A::muzzleTick(*app,input,dt);
    const auto beforeBrake=effects.footfallCount();
    input.moveRight=input.sprint=false;
    A::muzzleTick(*app,input,dt);
    EXPECT_EQ(effects.footfallCount(),beforeBrake+1);
    ASSERT_TRUE(A::footMark(*app));
    EXPECT_TRUE(A::footMark(*app)->brake);
    for (int tick=0;tick<60;++tick) A::muzzleTick(*app,input,dt);
    EXPECT_EQ(effects.footfallCount(),beforeBrake+1);

    A::muzzleConsole(*app,{440,356});
    auto &curving=const_cast<Player&>(session.world().player());
    ASSERT_TRUE(curving.setPosition({585,707}));
    A::muzzleTick(*app,input,dt);
    const Vec2 curveOrigin=curving.position();
    float maxExcursion=0.F;
    float curveDistance=0.F;
    constexpr std::array edges{Vec2{1,0},Vec2{1,1},Vec2{0,1},Vec2{-1,1},
                               Vec2{-1,0},Vec2{-1,-1},Vec2{0,-1},Vec2{1,-1}};
    for (int lap=0;lap<2;++lap) for (const auto edge:edges) {
        input.moveRight=edge.x>0;
        input.moveLeft=edge.x<0;
        input.moveDown=edge.y>0;
        input.moveUp=edge.y<0;
        for (int frame=0;frame<7;++frame) {
            const auto previous=curving.position();
            A::muzzleTick(*app,input,dt);
            const auto at=curving.position();
            curveDistance+=std::hypot(at.x-previous.x,at.y-previous.y);
            maxExcursion=std::max(maxExcursion,std::hypot(at.x-curveOrigin.x,at.y-curveOrigin.y));
        }
    }
    EXPECT_LT(maxExcursion,96.F);
    EXPECT_GT(curveDistance,430.F);
    EXPECT_GE(effects.footfallCount(),4U);
    RecordProperty("curved_distance",std::to_string(curveDistance));
    RecordProperty("curved_prints",static_cast<int>(effects.footfallCount()));
}

TEST_F(PlayerMuzzleConsoleIntegrationTest, F8WaterMudAndRestedBrassStayVisibleBehindPlayerInEveryCamera)
{
    constexpr float dt=1.F/60;
    A::muzzleConsole(*app,{440,356});
    auto &world=A::flow(*app).gameSession().world();
    auto &player=const_cast<Player&>(world.player());
    auto &effects=A::fieldEffects(*app);
    const auto save=[&](const std::string &name) {
        if (const auto *folder=std::getenv("RAIDLINE_FOOT_STRIDE_EVIDENCE")) {
            ASSERT_TRUE(SDL_RenderPresent(renderer.get()));
            const auto path=std::filesystem::path(folder)/(name+".bmp");
            ASSERT_TRUE(SDL_SaveBMP(target.get(),path.string().c_str()));
        }
    };
    const auto inspect=[&](Vec2 at,std::string label) {
        const auto camera=ordinaryOpticTestCamera(world);
        const auto worldObserver=opticTestPlayerCenter(world);
        A::scene(*app);
        ASSERT_FALSE(A::isPointVisible(*app,at)) << label;
        for (const auto mode : {WeaponOpticMode::None,WeaponOpticMode::Low,WeaponOpticMode::High}) {
            const std::string tag=label+"-"+std::to_string(static_cast<int>(mode));
            SCOPED_TRACE(tag);
            const auto optic=weaponOpticProjection(mode,worldObserver,world.raidSpaceWorldSize(),
                kOpticTestWindow,raidWorldToScreen(at,camera));
            const auto where=mode==WeaponOpticMode::None ? raidWorldToScreen(at,camera) : optic.worldToScreen(at);
            const auto patch=[&] {
                EXPECT_TRUE(SDL_RenderPresent(renderer.get()));
                std::vector<std::array<Uint8,3>> px;
                for (int y=-26;y<=26;++y) for (int x=-27;x<=27;++x) {
                    std::array<Uint8,3> color{};
                    Uint8 alpha{};
                    EXPECT_TRUE(SDL_ReadSurfacePixel(target.get(),static_cast<int>(where.x)+x,
                        static_cast<int>(where.y)+y,&color[0],&color[1],&color[2],&alpha));
                    px.push_back(color);
                }
                return px;
            };
            const auto draw=[&] {
                if (mode==WeaponOpticMode::None) A::scene(*app);
                // Keep the actual visibility heading unchanged and center the test lens on the sampled tile.
                else EXPECT_TRUE(A::paintOpticCenteredOn(*app,optic,at));
            };
            draw();
            const auto withEffects=patch();
            save(tag);
            A::hideFieldEffects(*app,draw);
            const auto control=patch();
            save(tag+"-control");
            int changed=0;
            for (std::size_t i=0;i<control.size();++i) changed+=control[i]!=withEffects[i];
            EXPECT_GT(changed,0);
            RecordProperty(tag+"-pixels",changed);
            draw();
            EXPECT_EQ(patch(),withEffects);
        }
    };
    const auto plant=[&](Vec2 p) -> std::optional<Vec2> {
        EXPECT_TRUE(player.setPosition(p));
        GameplayInput input;
        input.aimWorldPosition={p.x+17.F,p.y-290.F};
        for (int i=0;i<32;++i) A::muzzleTick(*app,input,dt);
        input.moveRight=true;
        const auto before=effects.footfallCount();
        for (int i=0;i<18 && effects.footfallCount()==before;++i)
            A::muzzleTick(*app,input,dt);
        const auto mark=A::footMark(*app);
        EXPECT_EQ(effects.footfallCount(),before+1);
        return mark ? std::optional{mark->at} : std::nullopt;
    };
    const auto water=plant({430,415});
    ASSERT_TRUE(water);
    effects.advance(.150F,world.raidPresentationBlockers());
    inspect(*water,"water-150ms");
    effects.advance(.240F,world.raidPresentationBlockers());
    inspect(*water,"water-landed");

    effects.clear();
    const auto mud=plant({640,718});
    ASSERT_TRUE(mud);
    GameplayInput moveAside;
    moveAside.moveRight=true;
    const auto start=player.position();
    moveAside.aimWorldPosition={start.x+196.F,start.y-285.F};
    for (int i=0;i<7;++i) A::muzzleTick(*app,moveAside,dt);
    ASSERT_GT(player.position().x,start.x+20.F);
    EXPECT_FLOAT_EQ(A::footMark(*app)->at.x,mud->x);
    effects.advance(.283F,world.raidPresentationBlockers());
    inspect(*mud,"mud-landed");

    // Use the real shot and freeze the settled casing, then turn away from it.
    effects.clear();
    GameplayInput input;
    input.aimWorldPosition={780,660};
    for (int i=0;i<50;++i) A::muzzleTick(*app,input,dt);
    input.fireJustPressed=true;
    A::muzzleTick(*app,input,dt);
    ASSERT_EQ(effects.casingCount(),1U);
    effects.advance(.95F,world.raidPresentationBlockers());
    const auto brass=A::casingPose(*app);
    ASSERT_TRUE(brass.floor);
    const float half=player.size()*.5F;
    ASSERT_TRUE(player.setPosition({brass.ground.x+45.F-half,brass.ground.y-half}));
    input.fireJustPressed=false;
    input.aimWorldPosition={brass.ground.x+280.F,brass.ground.y};
    for (int i=0;i<34;++i) A::muzzleTick(*app,input,dt);
    const auto reticle=world.weaponAimWorldPosition();
    input.aimMotionDelta=Vec2{input.aimWorldPosition->x-reticle.x,input.aimWorldPosition->y-reticle.y};
    A::muzzleTick(*app,input,dt);
    inspect(brass.ground,"brass-landed");
    A::populateOutdoorSmoke(*app,{brass.ground.x+9.F,brass.ground.y});
    ASSERT_TRUE(A::smokeScreen(*app).active());
    inspect(brass.ground,"brass-smoke");

    // With the normal visibility callback closed, only the local wall-clear surface is painted.
    FieldPixelEffects local;
    const std::array<FieldFootPose,2> feet{{{{110,112},true},{{100,112},true}}};
    const auto open=RaidSpaceBlockerIndex::build({1280,720},{});
    const std::array wall{BallisticBlocker{7,{{70,103},{90,4}}}};
    const auto closed=RaidSpaceBlockerIndex::build({1280,720},wall);
    ASSERT_TRUE(open);
    ASSERT_TRUE(closed);
    const auto wet=[](Vec2) {return FootfallSurface::Water;};
    local.sampleFootfall({100,100},{},feet,dt,false,wet,*open);
    local.sampleFootfall({108,100},{PlayerMotionClip::StandToWalk,0,false,0},feet,dt,true,wet,*open);
    ASSERT_EQ(local.footfallCount(),1U);
    local.advance(.15F,*open);
    const auto sample=[&](Vec2 eye,const RaidSpaceBlockerIndex &walls,bool normal,float ambient,
                          bool ground=true,bool air=true) {
        SDL_SetRenderTarget(renderer.get(),nullptr);
        SDL_SetRenderViewport(renderer.get(),nullptr);
        SDL_SetRenderScale(renderer.get(),1.F,1.F);
        SDL_SetRenderDrawColor(renderer.get(),0,0,0,255);
        SDL_RenderClear(renderer.get());
        const auto visible=[=](Vec2){return normal;};
        if (ground) local.drawGround(renderer.get(),eye,visible,walls);
        if (air) for (const bool foreground:{false,true})
            local.drawPlayerAir(renderer.get(),foreground,eye,ambient,visible,walls);
        EXPECT_TRUE(SDL_RenderPresent(renderer.get()));
        int colored=0,light=0;
        for (int y=80;y<147;++y) for (int x=70;x<146;++x) {
            Uint8 r{},g{},b{},a{};
            EXPECT_TRUE(SDL_ReadSurfacePixel(target.get(),x,y,&r,&g,&b,&a));
            colored+=r||g||b;
            light+=r+g+b;
        }
        return std::pair{colored,light};
    };
    const auto near=sample({108,100},*open,false,1.F);
    EXPECT_GT(near.first,0);
    EXPECT_GT(sample({108,100},*open,false,1.F,true,false).first,0);
    EXPECT_GT(sample({108,100},*open,false,1.F,false,true).first,0);
    EXPECT_LT(sample({108,100},*open,false,0.F).second,near.second);
    EXPECT_EQ(sample({108,100},*closed,false,1.F).first,0);
    EXPECT_EQ(sample({350,100},*open,false,1.F).first,0);
    EXPECT_GT(sample({350,100},*open,true,1.F).first,0);
    RecordProperty("local_water_150ms_blind_callback_pixels",near.first);
}

TEST_F(PlayerMuzzleConsoleIntegrationTest, OrdinaryFrontierTerrainExposesWaterAndMudAtReachablePoints)
{
    const auto &content=publishedContentRegistry();
    auto profile=makeNewAlphaProfile("field-footfall-terrain",content);
    profile.tutorial=TutorialProgress::Complete;
    const auto saves=temporary.path()/"ordinary-terrain";
    ASSERT_TRUE(SaveRepository{saves}.save(profile,content.contentVersion()).succeeded);
    auto &flow=A::flow(*app);
    flow.configurePersistence(saves);
    ASSERT_TRUE(flow.continueGame());
    const MapDefinitionId id{"map.raid.frontier_exchange"};
    ASSERT_TRUE(flow.deploy(id));
    auto &session=flow.gameSession();
    ASSERT_FALSE(session.developerLightingPreset());
    const auto &world=session.world();
    const auto &map=content.map(id);
    const auto &layout=map.proceduralOutdoor;
    const Rect bounds{map.walkableBounds.position,map.walkableBounds.size};
    const Vec2 cell{bounds.size.x/layout.columns,bounds.size.y/layout.rows};
    const auto spans=world.outdoorPresentation({bounds.position,bounds.size}).terrainSpans;
    bool water=false,mud=false;
    for (const auto &span:spans) {
        if (span.kind!=RaidTerrainKind::Puddle && span.kind!=RaidTerrainKind::Dirt) continue;
        for (auto col=span.firstColumn;col<span.firstColumn+span.length && !(water && mud);++col) {
            for (const auto fraction : {Vec2{.25F,.25F},Vec2{.75F,.25F},Vec2{.25F,.75F},Vec2{.75F,.75F}}) {
                const Vec2 p{bounds.position.x+(col+fraction.x)*cell.x,
                             bounds.position.y+(span.row+fraction.y)*cell.y};
                if (!world.raidPresentationBlockers().hasLineOfSight(p,{p.x+1,p.y+1})) continue;
                const auto surface=A::footfallSurface(*app,p);
                water|=surface==FootfallSurface::Water;
                mud|=surface==FootfallSurface::Mud;
            }
        }
        if (water && mud) break;
    }
    EXPECT_TRUE(water);
    EXPECT_TRUE(mud);
}

TEST_F(PlayerMuzzleConsoleIntegrationTest, HeadPoolWaitsForBodySettlingAndRemainsInItsOwnSpace)
{
    constexpr Vec2 extent{2048,1280};
    auto &blood=A::blood(*app);
    blood.enterSpace("first");
    HitResult hit;
    hit.shotId=12;
    hit.targetId=2;
    hit.targetKind=HitTargetKind::Enemy;
    hit.position={506,160};
    hit.region=HitRegion::Head;
    hit.targetKilled=true;
    hit.exposedInfectedImpact=ExposedInfectedImpact{{60,1},{{505,153},{52,63}}};
    hit.fatalUnarmoredHead=true;
    blood.accept(hit,extent,{},11);
    blood.advance(.40F);
    EXPECT_EQ(A::poolPixels(blood),0U);
    EXPECT_EQ(A::settledInfected(blood),(std::pair<std::size_t,std::size_t>{}));
    blood.advance(.30F);
    EXPECT_EQ(A::settledInfected(blood),(std::pair<std::size_t,std::size_t>{0,1}));
    EXPECT_GT(A::poolPixels(blood),0U);
    blood.enterSpace("second");
    EXPECT_EQ(A::poolPixels(blood),0U);
    blood.advance(2.F);
    blood.enterSpace("first");
    blood.advance(.02F);
    const auto full=A::poolPixels(blood);
    ASSERT_GT(full,90U);
    hit.shotId=13;
    blood.accept(hit,extent,{},11);
    blood.advance(2.F);
    EXPECT_EQ(A::poolPixels(blood),full);
}

TEST_F(PlayerMuzzleConsoleIntegrationTest, RecoilFollowsEquippedGunAndInstalledPartAtNormalSpeed)
{
    constexpr float dt = 1.F / 60;
    A::muzzleConsole(*app, {820,220});
    auto &session = A::flow(*app).gameSession();
    const auto &content = publishedContentRegistry();
    std::map<std::string, WeaponRecoilStroke> strokes;
    for (const std::string model : {"g17", "awm", "mp5", "pkm"}) {
        SCOPED_TRACE(model);
        const ItemDefinitionId id{"item.weapon." + model};
        ASSERT_TRUE(session.equipMuzzleCalibrationWeapon(id));
        ASSERT_TRUE(session.activeAlphaWeapon());
        const auto weapon = *session.activeAlphaWeapon();
        const bool continuous = model == "mp5" || model == "pkm";
        GameplayInput input;
        input.aimWorldPosition = {1120,650};
        for (int i=0; i<36; ++i) A::muzzleTick(*app,input,dt);
        if (continuous) {
            for (int i=0; i<3 && queryWeaponFireMode(session.profile(),content,weapon) != WeaponFireMode::Automatic; ++i) {
                input.cycleFireModeJustPressed = true;
                A::muzzleTick(*app,input,dt);
                input.cycleFireModeJustPressed = false;
                A::muzzleTick(*app,input,dt);
            }
            ASSERT_EQ(queryWeaponFireMode(session.profile(),content,weapon),WeaponFireMode::Automatic);
        }
        const auto mag = *installedMagazine(session.profile(),weapon);
        const auto rounds = [&] { return session.profile().assets.find(mag)->magazineRounds.size(); };
        const auto before = rounds();
        float peakBack = 0, peakLift = 0;
        for (int frame=0; frame<120; ++frame) {
            input.fireJustPressed = frame == 0;
            input.firePressed = frame == 0 || continuous;
            A::muzzleTick(*app,input,dt);
            const auto offset = A::recoil(*app,weapon);
            peakBack = std::max(peakBack, offset.backPixels);
            peakLift = std::max(peakLift, offset.liftDegrees);
        }
        const auto fired = before - rounds();
        if (continuous) EXPECT_GT(fired,8U);
        else EXPECT_EQ(fired,1U);
        ASSERT_TRUE(A::lastMuzzle(*app));
        ASSERT_EQ(A::lastMuzzle(*app)->weapon,weapon);
        const auto stroke = A::lastMuzzle(*app)->recoil;
        strokes.emplace(model,stroke);
        EXPECT_GT(peakBack,.75F*stroke.backPixels);
        EXPECT_LE(peakBack,stroke.backPixels*(1.F+stroke.overlap));
        EXPECT_LE(peakLift,stroke.liftDegrees*(1.F+stroke.overlap));
        RecordProperty(model, std::to_string(fired)+" shots, "+std::to_string(peakBack)+" px, "+
                       std::to_string(peakLift)+" degrees, return "+std::to_string(stroke.returnSeconds)+" s");
        input.fireJustPressed = input.firePressed = false;
        for (int i=0; i<45; ++i) A::muzzleTick(*app,input,dt);
        EXPECT_FLOAT_EQ(A::recoil(*app,weapon).backPixels,0.F);

        if (model == "g17") {
            const auto &records = session.profile().assets.records();
            const auto found = std::find_if(records.begin(),records.end(),[](const auto &row) {
                return row.second.definitionId == ItemDefinitionId{"item.component.x_comp_grip"};
            });
            ASSERT_NE(found,records.end());
            const auto part = found->first;
            const auto beforeStability = session.equippedWeaponUse(weapon).stability;
            for (const bool install : {true,false}) {
                ASSERT_NO_FATAL_FAILURE(A::rangePart(*app,weapon,WeaponComponentSlot::RearGrip,part));
                EXPECT_EQ(session.equippedWeaponUse(weapon).stability,beforeStability+(install ? 4 : 0));
                if (!install) EXPECT_TRUE(assetIsCarried(session.profile(),part));
                for (int i=0; i<35; ++i) A::muzzleTick(*app,input,dt);
                const auto last = A::lastMuzzle(*app)->id;
                input.fireJustPressed = true;
                A::muzzleTick(*app,input,dt);
                input.fireJustPressed = false;
                ASSERT_GT(A::lastMuzzle(*app)->id,last);
                const auto &changed = A::lastMuzzle(*app)->recoil;
                EXPECT_FLOAT_EQ(changed.backPixels,stroke.backPixels);
                if (install) EXPECT_LT(changed.returnSeconds,stroke.returnSeconds);
                else EXPECT_FLOAT_EQ(changed.returnSeconds,stroke.returnSeconds);
            }
        }
    }
    EXPECT_GT(strokes.at("g17").liftDegrees,2.F*strokes.at("mp5").liftDegrees);
    EXPECT_GT(strokes.at("awm").backPixels,2.F*strokes.at("pkm").backPixels);
    EXPECT_GT(strokes.at("awm").returnSeconds,1.5F*strokes.at("g17").returnSeconds);
}

TEST_F(PlayerMuzzleConsoleIntegrationTest, F8RailAndVerticalGripReduceDisplacementAndReturnTime)
{
    A::muzzleConsole(*app,{820,220});
    auto &session = A::flow(*app).gameSession();
    ASSERT_TRUE(session.equipMuzzleCalibrationWeapon(ItemDefinitionId{"item.weapon.rifle_5_45_service"}));
    const auto weapon = *session.activeAlphaWeapon();
    const auto find = [&](std::string_view name) -> AssetInstanceId {
        for (const auto &[id,asset]:session.profile().assets.records())
            if (asset.definitionId.value()==name) return id;
        return 0;
    };
    const auto rail = find("item.component.rail_handguard");
    const auto grip = find("item.component.vertical_grip");
    ASSERT_NE(rail,0U);
    ASSERT_NE(grip,0U);
    ASSERT_NO_FATAL_FAILURE(A::rangePart(*app,weapon,WeaponComponentSlot::Handguard,rail));
    const auto fire = [&] {
        GameplayInput input;
        input.aimWorldPosition = {1120,650};
        for (int i=0; i<40; ++i) A::muzzleTick(*app,input,1.F/60);
        input.fireJustPressed = true;
        A::muzzleTick(*app,input,1.F/60);
    };
    fire();
    ASSERT_TRUE(A::lastMuzzle(*app));
    const auto before = *A::lastMuzzle(*app);
    ASSERT_NO_FATAL_FAILURE(A::rangePart(*app,weapon,WeaponComponentSlot::Grip,grip));
    fire();
    ASSERT_GT(A::lastMuzzle(*app)->id,before.id);
    const auto after = *A::lastMuzzle(*app);
    EXPECT_LT(after.recoil.backPixels,before.recoil.backPixels);
    EXPECT_LT(after.recoil.liftDegrees,before.recoil.liftDegrees);
    EXPECT_LT(after.recoil.returnSeconds,before.recoil.returnSeconds);
    ASSERT_NO_FATAL_FAILURE(A::rangePart(*app,weapon,WeaponComponentSlot::Grip,grip));
    fire();
    ASSERT_GT(A::lastMuzzle(*app)->id,after.id);
    EXPECT_FLOAT_EQ(A::lastMuzzle(*app)->recoil.backPixels,before.recoil.backPixels);
    EXPECT_FLOAT_EQ(A::lastMuzzle(*app)->recoil.returnSeconds,before.recoil.returnSeconds);
}

TEST_F(PlayerMuzzleConsoleIntegrationTest, F8BurstLeavesStableBloodAcrossDistanceAndOptics)
{
    constexpr float dt=1.F/60;
    A::muzzleConsole(*app,{440,270});
    auto &session=A::flow(*app).gameSession();
    ASSERT_EQ(session.developerLightingPreset(),DeveloperLightingPreset::Impact);
    ASSERT_TRUE(session.activeAlphaWeapon());
    const auto &content=publishedContentRegistry();
    ASSERT_EQ(queryWeaponFireMode(session.profile(),content,*session.activeAlphaWeapon()),WeaponFireMode::SemiAutomatic);
    GameplayInput cycle;
    cycle.cycleFireModeJustPressed=true;
    A::muzzleTick(*app,cycle,dt);
    ASSERT_EQ(queryWeaponFireMode(session.profile(),content,*session.activeAlphaWeapon()),WeaponFireMode::ThreeRoundBurst);
    auto &world=const_cast<GameplayWorld&>(session.world());
    ASSERT_EQ(world.enemies().size(),1U);
    GameplayInput input;
    input.aimWorldPosition={kDeveloperImpactTargetCenter.x,kDeveloperImpactTargetCenter.y};
    for (int i=0;i<40;++i) A::muzzleTick(*app,input,dt);
    int hits=0;
    for (int i=0;i<45;++i) {
        input.fireJustPressed=input.firePressed=i==0;
        A::muzzleTick(*app,input,dt);
        for (const auto &hit : world.hitResultsLastUpdate())
            if (hit.exposedInfectedImpact) ++hits;
    }
    ASSERT_EQ(hits,3);
    EXPECT_TRUE(world.particles().empty());
    auto &blood=A::blood(*app);
    const auto before=A::bloodPixels(blood);
    ASSERT_GT(before.size(),40U);
    EXPECT_EQ(A::bloodAir(blood),0U);
    for (int i=0;i<240;++i) A::muzzleTick(*app,input,dt);
    EXPECT_EQ(A::bloodPixels(blood),before);

    auto &player=const_cast<Player&>(world.player());
    const auto here=player.position();
    const auto ordinary=[&](Vec2 at) {
        return raidWorldToScreen(at,ordinaryOpticTestCamera(world));
    };
    const auto rgb=[&](Vec2 p) {
        std::array<Uint8,4> components{};
        EXPECT_TRUE(SDL_ReadSurfacePixel(target.get(),static_cast<int>(p.x),static_cast<int>(p.y),
                                         &components[0],&components[1],&components[2],&components[3]));
        return components;
    };
    const auto opaque=std::find_if(before.begin(),before.end(),[](const auto &entry) {return entry.second==231;});
    ASSERT_NE(opaque,before.end());
    const Vec2 sample{opaque->first.first+.5F,opaque->first.second+.5F};
    const auto patch=[&](Vec2 center) {
        std::vector<std::array<Uint8,4>> pixels;
        for (int y=-34;y<=34;++y) for (int x=-34;x<=34;++x)
            pixels.push_back(rgb({center.x+x,center.y+y}));
        return pixels;
    };
    A::scene(*app);
    ASSERT_TRUE(SDL_RenderPresent(renderer.get()));
    const auto unscoped=patch(ordinary(sample));
    blood.enterSpace("other-space");
    A::scene(*app);
    ASSERT_TRUE(SDL_RenderPresent(renderer.get()));
    EXPECT_NE(patch(ordinary(sample)),unscoped);
    blood.enterSpace(world.activeRaidSpaceId().value());
    ASSERT_TRUE(player.setPosition({230,here.y}));
    A::muzzleTick(*app,input,dt);
    EXPECT_GE(ordinary(sample).x,kOpticTestWindow.x);
    A::scene(*app);
    ASSERT_TRUE(SDL_RenderPresent(renderer.get()));
    EXPECT_EQ(A::bloodPixels(blood),before);
    ASSERT_TRUE(player.setPosition(here));
    A::muzzleTick(*app,input,dt);
    A::scene(*app);
    ASSERT_TRUE(SDL_RenderPresent(renderer.get()));
    EXPECT_EQ(patch(ordinary(sample)),unscoped);
    for (const auto mode:{WeaponOpticMode::Low,WeaponOpticMode::High}) {
        const auto optics=weaponOpticProjection(mode,opticTestPlayerCenter(world),world.raidSpaceWorldSize(),
                                                kOpticTestWindow,ordinary(sample));
        ASSERT_TRUE(A::paintOptic(*app,optics));
        ASSERT_TRUE(SDL_RenderPresent(renderer.get()));
        const auto withBlood=patch(optics.worldToScreen(sample));
        blood.enterSpace("other-space");
        ASSERT_TRUE(A::paintOptic(*app,optics));
        ASSERT_TRUE(SDL_RenderPresent(renderer.get()));
        EXPECT_NE(patch(optics.worldToScreen(sample)),withBlood) << static_cast<int>(mode);
        blood.enterSpace(world.activeRaidSpaceId().value());
        EXPECT_EQ(A::bloodPixels(blood),before);
    }
    A::muzzleConsole(*app,{620,570});
    EXPECT_TRUE(A::bloodPixels(blood).empty());
}

TEST_F(PlayerMuzzleConsoleIntegrationTest, F8SingleShotUsesBodySizeAndLeavesBloodOnItsOwnSide)
{
    constexpr float dt=1.F/60;
    Vec2 spawn{};
    for (const bool large : {false,true}) {
        SCOPED_TRACE(large ? "large" : "small");
        A::muzzleConsole(*app,{large ? 620.F : 440.F,270.F});
        auto &session=A::flow(*app).gameSession();
        const auto &world=session.world();
        ASSERT_EQ(world.enemies().size(),1U);
        const auto body=world.enemies().front().bounds();
        EXPECT_FLOAT_EQ(body.size.x,large ? kDeveloperImpactLargeSize.x : kDeveloperImpactSmallSize.x);
        ASSERT_TRUE(session.activeAlphaWeapon());
        const auto &gun=*session.profile().assets.find(*session.activeAlphaWeapon());
        EXPECT_EQ(gun.definitionId.value(),"item.weapon.mp5");
        if (large) {
            EXPECT_FLOAT_EQ(world.player().position().x,spawn.x);
            EXPECT_FLOAT_EQ(world.player().position().y,spawn.y);
        } else spawn=world.player().position();
        GameplayInput input;
        input.aimWorldPosition=kDeveloperImpactTargetCenter;
        for (int i=0;i<40;++i) A::muzzleTick(*app,input,dt);
        auto &blood=A::blood(*app);
        input.fireJustPressed=input.firePressed=true;
        int hits=0;
        bool airborne=false;
        for (int i=0;i<40;++i) {
            A::muzzleTick(*app,input,dt);
            input.fireJustPressed=input.firePressed=false;
            for (const auto &hit : world.hitResultsLastUpdate())
                if (hit.exposedInfectedImpact) ++hits;
            if (!airborne && A::bloodAir(blood)>0) {
                airborne=true;
                EXPECT_TRUE(A::bloodPixels(blood).empty());
                A::sampleMuzzleOnly(*app,input);
                EXPECT_TRUE(A::bloodPixels(blood).empty());
            }
        }
        EXPECT_EQ(hits,1);
        EXPECT_TRUE(airborne);
        EXPECT_EQ(A::bloodAir(blood),0U);
        const auto pixels=A::bloodPixels(blood);
        ASSERT_GT(pixels.size(),50U);
        float meanX=0;
        for (const auto &[point,coverage] : pixels) meanX+=point.first;
        meanX/=pixels.size();
        if (large) EXPECT_LT(meanX,body.position.x);
        else EXPECT_GT(meanX,body.position.x+body.size.x);
        RecordProperty(large ? "large_blood_center_x" : "small_blood_center_x",meanX);
    }
}

TEST_F(PlayerMuzzleConsoleIntegrationTest, F8HeadHitsAndLethalHeadHitReplaceSparksWithImmediateBlood)
{
    constexpr float dt=1.F/60;
    A::muzzleConsole(*app,{620,270});
    auto &session=A::flow(*app).gameSession();
    auto &world=const_cast<GameplayWorld&>(session.world());
    ASSERT_EQ(world.enemies().size(),1U);
    ASSERT_TRUE(session.activeAlphaWeapon());
    const auto weapon=session.equippedWeaponUse(*session.activeAlphaWeapon());
    auto handling=deriveWeaponHandling(weapon);
    // Drive real collisions while holding a repeatable head point between shots.
    handling.minimumSpreadDegrees=handling.maximumSpreadDegrees=0;
    handling.recoilInitialSpeed=0;
    world.configureWeaponFire(weapon,handling,false);
    const auto body=world.enemies().front().bounds();
    auto &blood=A::blood(*app);
    GameplayInput input;
    // Aim near the front of the head so the bullet meets the same region
    // before crossing the body center.
    input.aimWorldPosition={body.position.x+8.F,body.position.y+9.F};
    bool wounded=false, killed=false;
    int confirmedHeads=0;
    for (int shot=0;shot<5 && !killed;++shot) {
        for (int frame=0;frame<48;++frame) A::muzzleTick(*app,input,dt);
        const auto old=A::bloodPixels(blood);
        input.fireJustPressed=input.firePressed=true;
        for (int frame=0;frame<32;++frame) {
            A::muzzleTick(*app,input,dt);
            const auto hits=world.hitResultsLastUpdate();
            input.fireJustPressed=input.firePressed=false;
            if (hits.empty()) continue;
            ASSERT_EQ(hits.size(),1U);
            ASSERT_EQ(hits.front().semantic,HitSemantic::Headshot)
                << "contact " << hits.front().position.x << "," << hits.front().position.y
                << " aim " << world.weaponAimWorldPosition().x << "," << world.weaponAimWorldPosition().y;
            ASSERT_TRUE(hits.front().exposedInfectedImpact);
            EXPECT_TRUE(world.particles().empty());
            const auto activeParticles=A::bloodAir(blood);
            if (hits.front().targetKilled)
                EXPECT_TRUE(activeParticles==11U || activeParticles==23U);
            else
                EXPECT_EQ(activeParticles,11U);
            EXPECT_EQ(A::bloodPixels(blood),old);
            wounded|=!hits.front().targetKilled;
            killed|=hits.front().targetKilled;
            ++confirmedHeads;
        }
    }
    EXPECT_TRUE(wounded);
    EXPECT_TRUE(killed);
    EXPECT_GE(confirmedHeads,2);
    EXPECT_FALSE(A::bloodPixels(blood).empty());
    RecordProperty("head_hits",confirmedHeads);
}

TEST_F(PlayerMuzzleConsoleIntegrationTest, AirborneBloodOverlapsEnemyPixelsInOrdinaryViewAndBothOptics)
{
    A::muzzleConsole(*app,{620,270});
    auto &session=A::flow(*app).gameSession();
    auto &world=const_cast<GameplayWorld&>(session.world());
    ASSERT_EQ(world.enemies().size(),1U);
    const Vec2 at=kDeveloperImpactTargetCenter;
    const Rect body=world.enemies().front().bounds();
    GameplayInput input;
    input.aimWorldPosition=at;
    for (int i=0;i<30;++i) A::muzzleTick(*app,input,1.F/60);
    auto &blood=A::blood(*app);
    HitResult hit;
    hit.shotId=1;
    hit.targetId=world.enemies().front().combatTargetId();
    hit.position=at; // Force the clip to overlap opaque torso pixels.
    hit.exposedInfectedImpact=ExposedInfectedImpact{{1,0},body};
    blood.accept(hit,world.raidSpaceWorldSize(),{});
    ASSERT_TRUE(A::bloodPixels(blood).empty());
    for (const auto mode : {WeaponOpticMode::None,WeaponOpticMode::Low,WeaponOpticMode::High}) {
        SCOPED_TRACE(static_cast<int>(mode));
        const auto camera=ordinaryOpticTestCamera(world);
        const auto optics=weaponOpticProjection(mode,opticTestPlayerCenter(world),world.raidSpaceWorldSize(),
                                                 kOpticTestWindow,raidWorldToScreen(at,camera));
        const auto paint=[&] {
            if (mode==WeaponOpticMode::None) A::scene(*app);
            else EXPECT_TRUE(A::paintOptic(*app,optics));
            EXPECT_TRUE(SDL_RenderPresent(renderer.get()));
            const auto center=mode==WeaponOpticMode::None ? raidWorldToScreen(at,camera) : optics.worldToScreen(at);
            std::vector<std::array<Uint8,3>> patch;
            for (int y=-15;y<=15;++y) for (int x=-22;x<=6;++x) {
                Uint8 r{},g{},b{},alpha{};
                EXPECT_TRUE(SDL_ReadSurfacePixel(target.get(),static_cast<int>(center.x)+x,
                                                 static_cast<int>(center.y)+y,&r,&g,&b,&alpha));
                patch.push_back({r,g,b});
            }
            return patch;
        };
        const auto colored=paint();
        auto air=A::swapBloodAir(blood);
        const auto enemyOnly=paint();
        auto &enemy=const_cast<Enemy&>(world.enemies().front());
        ASSERT_TRUE(enemy.setPosition({1900,900}));
        const auto floorOnly=paint();
        ASSERT_TRUE(enemy.setPosition(body.position));
        A::swapBloodAir(blood,std::move(air));
        int visiblyOverEnemy=0;
        for (std::size_t i=0;i<colored.size();++i)
            if (enemyOnly[i]!=floorOnly[i] && colored[i][0]>colored[i][1]+35 && colored[i]!=enemyOnly[i])
                ++visiblyOverEnemy;
        EXPECT_GT(visiblyOverEnemy,0);
        RecordProperty("blood_over_enemy_mode_"+std::to_string(static_cast<int>(mode)),visiblyOverEnemy);
    }
}

TEST_F(PlayerMuzzleConsoleIntegrationTest, AirborneSprayKeepsVisibleFragmentsWhenWallCutsIt)
{
    RaidBloodVfx blood;
    blood.enterSpace("wall-test");
    HitResult hit;
    hit.shotId=1;
    hit.targetId=2;
    hit.position={112,80};
    hit.exposedInfectedImpact=ExposedInfectedImpact{{-1,0},{{112,40},{80,80}}};
    blood.accept(hit,{256,256},{});
    blood.advance(.022F);
    const auto clear=RaidSpaceBlockerIndex::build({256,256},{});
    const std::array walls{BallisticBlocker{1,{{117,0},{2,160}}}};
    const auto blocked=RaidSpaceBlockerIndex::build({256,256},walls);
    ASSERT_TRUE(clear);
    ASSERT_TRUE(blocked);
    const UiVisibilityField field{{60,80},{1,0},{60,80},160.F,64.F};
    const auto render=[&](const RaidSpaceBlockerIndex &walls) {
        UiRaidVisibilityV6 visibility;
        visibility.prepare(field,walls,{},1.F,{{0,0},{256,256}},1,"wall-test");
        SDL_SetRenderDrawColor(renderer.get(),0,0,0,255);
        EXPECT_TRUE(SDL_RenderClear(renderer.get()));
        blood.drawAir(renderer.get(),visibility);
        EXPECT_TRUE(SDL_RenderPresent(renderer.get()));
        std::array<int,2> count{};
        for(int y=65;y<=90;++y) for(int x=106;x<=145;++x) {
            Uint8 r{},g{},b{},a{};
            EXPECT_TRUE(SDL_ReadSurfacePixel(target.get(),x,y,&r,&g,&b,&a));
            if (r>g+24) ++count[x<117 ? 0 : 1];
        }
        return count;
    };
    const auto open=render(*clear);
    const auto closed=render(*blocked);
    EXPECT_GT(open[1],0);
    EXPECT_GT(closed[0],0);
    EXPECT_EQ(closed[1],0);
}

TEST(RaidBloodVfxTest, RepeatedWorldPixelsAreCappedClippedAndKeptAcrossSpaces)
{
    RaidBloodVfx blood;
    blood.enterSpace("room");
    HitResult hit;
    hit.shotId=1;
    hit.targetId=2;
    hit.position={77,37};
    hit.exposedInfectedImpact=ExposedInfectedImpact{{1,0},{{77,5},{80,84}}};
    blood.accept(hit,{512,512},{});
    const auto airBefore=A::bloodAir(blood);
    blood.accept(hit,{512,512},{});
    EXPECT_EQ(A::bloodAir(blood),airBefore);
    blood.advance(0);
    EXPECT_TRUE(A::bloodPixels(blood).empty());
    blood.advance(1);
    const auto once=A::bloodPixels(blood);
    ASSERT_FALSE(once.empty());
    for (ShotId i=2;i<=500;++i) {
        hit.shotId=i;
        blood.accept(hit,{512,512},{});
    }
    EXPECT_LE(A::bloodAir(blood),80U);
    blood.advance(1);
    const auto layered=A::bloodPixels(blood);
    EXPECT_LT(layered.begin()->first.first,64);
    EXPECT_GT(layered.rbegin()->first.first,64);
    EXPECT_TRUE(std::ranges::all_of(layered,[](const auto &entry){ return entry.second<=231; }));
    for (const auto &[point,alpha] : once) EXPECT_GE(layered.at(point),alpha);
    blood.enterSpace("hall");
    EXPECT_TRUE(A::bloodPixels(blood).empty());
    const std::array walls{Rect{{62,0},{2,128}}};
    blood.accept(hit,{512,512},walls);
    blood.advance(1);
    const auto clipped=A::bloodPixels(blood);
    ASSERT_FALSE(clipped.empty());
    EXPECT_GE(clipped.begin()->first.first,64);
    blood.enterSpace("room");
    EXPECT_EQ(A::bloodPixels(blood),layered);
    blood.clear();
    blood.enterSpace("room");
    EXPECT_TRUE(A::bloodPixels(blood).empty());
}
#endif
