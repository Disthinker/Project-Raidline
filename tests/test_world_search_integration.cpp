#include "app.h"
#include "frontier_scene_projection.h"
#include "test_world_frame_probe.h"
#include "test_software_render_target.h"

#include <SDL3_image/SDL_image.h>
#include <algorithm>
#include <filesystem>
#include <gtest/gtest.h>
#include <memory>

struct WorldSearchIntegrationTestAccess
{
    static GameSession &session(App &app) { return app.gameSession_; }
    static bool attach(App &app, SDL_Renderer *renderer, const std::filesystem::path &assets)
    {
        app.renderer_ = renderer;
        return app.searchBoxArt_.load(renderer, assets);
    }
    static bool attachActor(App &app, const std::filesystem::path &assets)
    {
        // Keep the world painter active but never draw hints over the comparison region.
        app.windowHasInputFocus_=false;
        return app.uiTextRenderer_.initialize(app.renderer_) &&
            app.playerWeaponLayer_.load(app.renderer_,assets) &&
            app.ensureIndoorObservationTargets();
    }
    static bool drawWorld(App &app, WeaponOpticMode mode, const WeaponOpticViewProjection &view,
                          Vec2 aim, bool actor)
    {
        // This fixture loads the authored body only. Suppressing its art leaves
        // the actual player, camera, view, room, clock and input untouched.
        AuthoredWeaponLayer held;
        if (!actor) held=std::move(app.playerWeaponLayer_);
        bool ok=true;
        if (mode==WeaponOpticMode::None) app.renderUnscopedRaidWorld();
        else ok=app.renderWeaponOpticWorld(view,false,aim);
        if (!actor) app.playerWeaponLayer_=std::move(held);
        return ok;
    }
    static void detach(App &app) {
        app.releaseRenderResources();
        app.renderer_ = nullptr;
    }
    static void paint(App &app, Vec2 center, const RaidSpaceBlockerIndex &walls,
                      float radius, RaidSmokeSight smoke)
    {
        const UiVisibilityField field{{center.x - 100, center.y}, {1, 0}, {}, radius, 64, 20, 10};
        app.raidVisibilityV6_.prepare(field, walls, smoke, 1.F, {{}, {1280, 720}}, 1, "search-test");
        app.renderAlphaRaidLoot(true);
    }
};

namespace
{
using Access = WorldSearchIntegrationTestAccess;
using Kind = raidline::frontier::BoxKind;
class WorldSearchIntegrationTest : public testing::Test
{
protected:
    raidline::test::WorldFrameProbe probe;
    SDL_Surface *surface{};
    SDL_Renderer *renderer{};
    std::unique_ptr<App> app;
    std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> atlas{nullptr, SDL_DestroySurface};
    GameSession &session() { return Access::session(*app); }

    void SetUp() override
    {
        ASSERT_TRUE(SDL_Init(SDL_INIT_EVENTS));
        surface = SDL_CreateSurface(1280,720,SDL_PIXELFORMAT_RGBA32);
        ASSERT_TRUE(surface);
        renderer = probe.create(surface,testing::UnitTest::GetInstance()->current_test_info()->name());
        ASSERT_TRUE(renderer) << SDL_GetError();
        RecordProperty("renderer",SDL_GetRendererName(renderer));
        app = std::make_unique<App>();
        const auto root = std::filesystem::path(__FILE__).parent_path().parent_path() / "assets";
        ASSERT_TRUE(Access::attach(*app, renderer, root));
        const auto path = (root / "maps/search_boxes/v1/atlas.png").u8string();
        atlas.reset(IMG_Load(reinterpret_cast<const char *>(path.c_str())));
        ASSERT_TRUE(atlas);
        ASSERT_TRUE(session().startNewProfile("search-locks"));
    }

    void TearDown() override
    {
        if (app) Access::detach(*app);
        app.reset();
        atlas.reset();
        raidline::test::destroySoftwareRenderTarget(surface, renderer);
        probe.close();
        SDL_Quit();
    }

    void move(Vec2 point)
    {
        auto &player = const_cast<Player &>(session().world().player());
        const float half = player.size() * .5F;
        ASSERT_TRUE(player.setPosition({point.x - half, point.y - half}));
    }

    void paint(Vec2 p, float radius = 300, RaidSmokeSight smoke = {},
               std::span<const BallisticBlocker> blockers = {})
    {
        auto walls = RaidSpaceBlockerIndex::build({1280, 720}, blockers);
        ASSERT_TRUE(walls);
        ASSERT_TRUE(SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255));
        ASSERT_TRUE(SDL_RenderClear(renderer));
        Access::paint(*app, p, *walls, radius, smoke);
        ASSERT_TRUE(probe.sample(renderer,surface)) << SDL_GetError();
    }

    int lit(Vec2 p, int x0, int x1)
    {
        int n = 0;
        for (int y = -40; y < 18; ++y)
            for (int x = x0; x < x1; ++x)
            {
                Uint8 r{}, g{}, b{}, a{};
                SDL_ReadSurfacePixel(surface, int(p.x) + x, int(p.y) + y, &r, &g, &b, &a);
                n += (r || g || b);
            }
        return n;
    }

    // Compare every opaque source pixel, including the raised lid and outside
    // edges beyond the old 48x36 observation rectangle.
    void expectCell(Vec2 p, int column, bool open)
    {
        ASSERT_NO_FATAL_FAILURE(paint(p));
        int count = 0;
        for (int y = 0; y < 64; ++y)
            for (int x = 0; x < 64; ++x)
            {
                Uint8 r, g, b, a, dr, dg, db, da;
                ASSERT_TRUE(SDL_ReadSurfacePixel(atlas.get(), column * 64 + x, int(open) * 64 + y, &r,&g,&b,&a));
                if (a != 255) continue;
                ASSERT_TRUE(SDL_ReadSurfacePixel(surface, int(p.x)-32+x, int(p.y)-40+y, &dr,&dg,&db,&da));
                ASSERT_TRUE(r == dr && g == dg && b == db) << column << " open " << open << " at " << x << "," << y;
                ++count;
            }
        EXPECT_GT(count, 500);
    }

    void compareLidDepth(AssetInstanceId id, Vec2 p)
    {
        auto &game=session();
        const auto root=std::filesystem::path(__FILE__).parent_path().parent_path()/"assets";
        ASSERT_TRUE(Access::attachActor(*app,root)) << SDL_GetError();
        const auto box=raidline::frontier::box(game,id);
        ASSERT_TRUE(box && box->lidOpen());
        const auto &world=game.world();
        for (const bool behind : {true,false}) {
            SCOPED_TRACE(behind ? "behind open lid" : "in front of crate");
            const Vec2 eye{p.x,p.y+(behind ? -40.F : 36.F)};
            ASSERT_NO_FATAL_FAILURE(move(eye));
            GameplayInput aim;
            aim.aimWorldPosition=p;
            aim.aimWorldBounds=Rect{{},world.raidSpaceWorldSize()};
            game.update(aim,0.F);
            const auto &player=world.player();
            ASSERT_FLOAT_EQ(player.position().x+player.size()*.5F,eye.x);
            ASSERT_FLOAT_EQ(player.position().y+player.size()*.5F,eye.y);
            auto &profile=const_cast<ProfileState &>(game.profile());
            auto *asset=profile.assets.findMutable(id);
            ASSERT_TRUE(asset);
            auto *location=std::get_if<RaidSceneContainerAssetLocation>(&asset->location);
            ASSERT_TRUE(location);
            const auto original=location->spaceId;
            const auto elsewhere=original==kRaidPickBoxOffice ? kFreightCrateSpaceId : kRaidPickBoxOffice;
            for (const auto mode : {WeaponOpticMode::None,WeaponOpticMode::Low,WeaponOpticMode::High}) {
                const std::string key=std::string(behind ? "behind_" : "front_")+
                    (mode==WeaponOpticMode::None ? "ordinary" : mode==WeaponOpticMode::Low ? "low" : "high");
                SCOPED_TRACE(key);
                const auto view=weaponOpticProjection(mode,eye,world.raidSpaceWorldSize(),{1280,720},p);
                const auto start=view.worldToScreen({p.x-32,p.y-40});
                const auto end=view.worldToScreen({p.x+32,p.y+18});
                ASSERT_GE(start.x,0); ASSERT_GE(start.y,0);
                ASSERT_LE(end.x,surface->w); ASSERT_LE(end.y,surface->h);
                using Pixel=std::array<Uint8,3>;
                using Patch=std::vector<Pixel>;
                const auto capture=[&](bool actor,bool crate,Patch &pixels) {
                    ASSERT_EQ(SDL_GetRenderTarget(renderer),nullptr);
                    ASSERT_TRUE(SDL_SetRenderScale(renderer,1,1));
                    ASSERT_TRUE(SDL_SetRenderViewport(renderer,nullptr));
                    ASSERT_TRUE(SDL_SetRenderClipRect(renderer,nullptr));
                    ASSERT_TRUE(SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_NONE));
                    ASSERT_TRUE(SDL_SetRenderDrawColor(renderer,17,20,18,255));
                    ASSERT_TRUE(SDL_RenderClear(renderer));
                    // Exclude only this root from the active space for one paint.
                    // No updates, transactions or saves between the four controls.
                    if (!crate) location->spaceId=elsewhere;
                    const bool ok=Access::drawWorld(*app,mode,view,p,actor);
                    location->spaceId=original;
                    ASSERT_TRUE(ok) << SDL_GetError();
                    ASSERT_TRUE(probe.sample(renderer,surface)) << SDL_GetError();
                    for (int y=int(start.y);y<int(end.y);++y) {
                        const auto *row=static_cast<const Uint8 *>(surface->pixels)+y*surface->pitch;
                        for (int x=int(start.x);x<int(end.x);++x)
                            pixels.push_back({row[4*x],row[4*x+1],row[4*x+2]});
                    }
                };
                Patch both,actor,crate,empty;
                ASSERT_NO_FATAL_FAILURE(capture(true,true,both));
                ASSERT_NO_FATAL_FAILURE(capture(true,false,actor));
                ASSERT_NO_FATAL_FAILURE(capture(false,true,crate));
                ASSERT_NO_FATAL_FAILURE(capture(false,false,empty));
                ASSERT_EQ(location->spaceId,original);
                ASSERT_EQ(both.size(),empty.size());
                ASSERT_EQ(actor.size(),empty.size());
                ASSERT_EQ(crate.size(),empty.size());
                std::size_t overlap=0,bodyVisible=0,uncovered=0,remaining=0;
                for (std::size_t i=0;i<both.size();++i) {
                    if (crate[i]==empty[i]) continue;
                    if (actor[i]!=empty[i]) {
                        if (actor[i]==crate[i]) continue;
                        ++overlap;
                        bodyVisible+=both[i]==actor[i];
                    } else {
                        // Count only pixels off the body where the real background
                        // replaces the crate. Merely painting a complete player on
                        // top cannot produce even one such pixel.
                        uncovered+=both[i]==empty[i];
                        remaining+=both[i]==crate[i];
                    }
                }
                RecordProperty(key+"_overlap",std::to_string(overlap));
                RecordProperty(key+"_body_visible",std::to_string(bodyVisible));
                RecordProperty(key+"_revealed",std::to_string(uncovered));
                RecordProperty(key+"_retained",std::to_string(remaining));
                EXPECT_GT(overlap,0U) << "No real silhouette intersection";
                EXPECT_GT(bodyVisible,0U) << "Actor lost at the intersection";
                EXPECT_GT(remaining,0U) << "The entire crate was erased";
                if (behind) {
                    EXPECT_GT(uncovered,0U) << "No local reveal outside the actor. Actor-on-top pixels "
                        << bodyVisible << "/" << overlap << ", retained crate " << remaining;
                } else {
                    EXPECT_EQ(uncovered,0U) << "Crate faded behind a nearer player";
                }
            }
        }
    }

    void check(Kind kind, int column, const ItemDefinitionId *key, bool depth=false)
    {
        auto &game = session();
        auto &profile = const_cast<ProfileState &>(game.profile());
        const auto &content = publishedContentRegistry();
        if (key)
        {
            const auto bag = profile.assets.create(content.item(ItemDefinitionId{"item.container.backpack_expedition"}),
                                                    EquippedAssetLocation{EquipmentSlotKind::Backpack});
            ASSERT_NE(profile.assets.create(content.item(*key),
                StoredAssetLocation{ProfileContainerId::compartment(bag, 0), {}}), 0U);
        }
        ASSERT_TRUE(game.deployAlpha(9917, kFreightCrateMapId));
        const auto roomId = kind == Kind::SealedFreight ? kFreightCrateSpaceId : kRaidPickBoxOffice;
        const auto &rooms = profile.pendingRaid->interiors;
        const auto room = std::ranges::find_if(rooms, [&](const auto &r) { return r.id == roomId; });
        ASSERT_NE(room, rooms.end());
        const auto entrance = room->exteriorEntrance;
        ASSERT_NO_FATAL_FAILURE(move({entrance.position.x + entrance.size.x / 2, entrance.position.y + entrance.size.y / 2}));
        GameplayInput enter;
        enter.interactJustPressed = true;
        game.update(enter, 0.F);
        ASSERT_EQ(game.world().activeRaidSpaceId(), roomId);
        for (const auto &enemy : game.world().enemies())
            static_cast<void>(const_cast<Enemy &>(enemy).takeDamage(enemy.maxHealth()));
        game.update({}, 0.F);
        AssetInstanceId id{};
        Vec2 p{};
        for (const auto &[candidate, asset] : profile.assets.records())
            if (const auto body = raidline::frontier::box(game, candidate); body && body->kind == kind)
            {
                id = candidate;
                p = std::get<RaidSceneContainerAssetLocation>(asset.location).position;
                break;
            }
        ASSERT_NE(id, 0U);
        ASSERT_NO_FATAL_FAILURE(move({p.x - 50, p.y}));
        GameplayInput aim;
        aim.aimWorldPosition = p;
        aim.aimWorldBounds = Rect{{}, game.world().raidSpaceWorldSize()};
        game.update(aim, 0.F);
        game.focusRaidSearch(id);
        ASSERT_NO_FATAL_FAILURE(expectCell(p, column, false));
        if (key)
        {
            for (int attempt = 0; attempt < 12 && raidSceneContainerLocked(profile, id); ++attempt)
            {
                game.update(aim, 0.F);
                auto input = aim;
                input.interactPressed = true;
                for (int i = 0; i < (kind == Kind::Lockbox ? 32 : 16); ++i)
                {
                    input.interactJustPressed = i == 0;
                    game.update(input, .125F);
                }
            }
            ASSERT_EQ(game.takeOpenedRaidFreightCrate(), id);
        }
        game.beginRaidSearch(id);
        game.endRaidSearch();
        ASSERT_NO_FATAL_FAILURE(expectCell(p, column, true));
        if (depth) { compareLidDepth(id,p); return; }
        const int full = lit(p, -32, 32);
        ASSERT_NO_FATAL_FAILURE(paint(p, 132));
        EXPECT_GT(lit(p, -32, 0), 0);
        EXPECT_LT(lit(p, -32, 32), full);
        const BallisticBlocker wall{1, {{p.x - 50, p.y - 60}, {4, 120}}};
        ASSERT_NO_FATAL_FAILURE(paint(p, 300, {}, {&wall, 1}));
        EXPECT_EQ(lit(p, -32, 32), 0);
        RaidSmokeSight smoke;
        smoke.circles[smoke.count++] = {{p.x - 50, p.y}, 30};
        ASSERT_NO_FATAL_FAILURE(paint(p, 300, smoke));
        EXPECT_EQ(lit(p, -32, 32), 0);
    }
};
TEST_F(WorldSearchIntegrationTest, OfficeLowerStorage) { check(Kind::Storage, 0, nullptr); }
TEST_F(WorldSearchIntegrationTest, OfficeUpperLockbox) { check(Kind::Lockbox, 1, &kRaidLockpickId); }
TEST_F(WorldSearchIntegrationTest, FreightSealedOnly) { check(Kind::SealedFreight, 2, &kFreightCrateKeyId); }
TEST_F(WorldSearchIntegrationTest, RaisedLidDepthStorage) { check(Kind::Storage,0,nullptr,true); }
TEST_F(WorldSearchIntegrationTest, RaisedLidDepthLockbox) { check(Kind::Lockbox,1,&kRaidLockpickId,true); }
TEST_F(WorldSearchIntegrationTest, RaisedLidDepthFreight) { check(Kind::SealedFreight,2,&kFreightCrateKeyId,true); }
} // namespace
