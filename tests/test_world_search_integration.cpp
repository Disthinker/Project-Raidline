#include "app.h"
#include "frontier_scene_projection.h"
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
    SDL_Surface *surface{};
    SDL_Renderer *renderer{};
    std::unique_ptr<App> app;
    std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> atlas{nullptr, SDL_DestroySurface};
    GameSession &session() { return Access::session(*app); }

    void SetUp() override
    {
        ASSERT_TRUE(SDL_Init(SDL_INIT_EVENTS));
        ASSERT_TRUE(raidline::test::createSoftwareRenderTarget(surface, renderer, 1280, 720));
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
        ASSERT_TRUE(SDL_FlushRenderer(renderer));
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

    void check(Kind kind, int column, const ItemDefinitionId *key)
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
} // namespace
