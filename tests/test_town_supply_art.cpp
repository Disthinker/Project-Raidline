#include <gtest/gtest.h>

#include "home_founding_types.h"
#include "home_town_rooms.h"
#include "town_supply_art.h"

#include <SDL3/SDL.h>
#include <SDL3_image/SDL_image.h>
#include <array>
#include <cstring>
#include <memory>
#include <vector>

namespace {
using Surface = std::unique_ptr<SDL_Surface,decltype(&SDL_DestroySurface)>;
using Renderer = std::unique_ptr<SDL_Renderer,decltype(&SDL_DestroyRenderer)>;
constexpr int width = 668, height = 546;
using Frame = std::vector<Uint32>;

TEST(TownSupplyArtTest, MissingBundleLeavesRendererUntouchedForTheExistingFallback)
{
    Surface surface{SDL_CreateSurface(64,64,SDL_PIXELFORMAT_RGBA32),SDL_DestroySurface};
    ASSERT_TRUE(surface);
    Renderer renderer{SDL_CreateSoftwareRenderer(surface.get()),SDL_DestroyRenderer};
    ASSERT_TRUE(renderer);
    TownSupplyArt art;
    ASSERT_FALSE(art.load(renderer.get(),"missing-town-store-art"));
    EXPECT_FALSE(art.drawInterior(renderer.get(),{},{}));
    EXPECT_FALSE(art.drawStreet(renderer.get(),{}));
    EXPECT_FALSE(art.clipAvatar(renderer.get(),{},{},[]{ FAIL(); }));
    art.foreground(renderer.get(),{},{});
    art.clear();
}

class TownSupplyArtPackTest : public ::testing::Test
{
protected:
    Surface surface{SDL_CreateSurface(width,height,SDL_PIXELFORMAT_RGBA32),SDL_DestroySurface};
    Renderer renderer{SDL_CreateSoftwareRenderer(surface.get()),SDL_DestroyRenderer};
    TownSupplyArt art;
    std::filesystem::path root;

    void SetUp() override
    {
        const auto *external = SDL_getenv("RAIDLINE_TOWN_SUPPLY_ART_ROOT");
        root = external && *external ? std::filesystem::u8path(external)
            : std::filesystem::path{__FILE__}.parent_path().parent_path() / "assets/maps/town_supply/v1/art";
        ASSERT_TRUE(surface && renderer);
        ASSERT_TRUE(art.load(renderer.get(),root)) << SDL_GetError();
    }

    Frame pixels()
    {
        EXPECT_TRUE(SDL_RenderPresent(renderer.get()));
        Frame result(width*height);
        for (int y = 0; y < height; ++y)
            std::memcpy(result.data()+width*y,
                        static_cast<const Uint8 *>(surface->pixels)+surface->pitch*y,width*sizeof(Uint32));
        return result;
    }

    Frame draw(const HomeTownSupply &s, Vec2 p)
    {
        EXPECT_TRUE(art.drawInterior(renderer.get(),s,p));
        return pixels();
    }

    void compareReference(const Frame &actual, const char *file)
    {
        const auto path = root / "qa" / file;
        if (!std::filesystem::exists(path)) return; // packaged bundle excludes QA
        const auto utf8 = path.u8string();
        Surface source{IMG_Load(reinterpret_cast<const char *>(utf8.c_str())),SDL_DestroySurface};
        ASSERT_TRUE(source);
        Surface reference{SDL_ConvertSurface(source.get(),SDL_PIXELFORMAT_RGBA32),SDL_DestroySurface};
        ASSERT_TRUE(reference);
        ASSERT_EQ(reference->w*2,width);
        ASSERT_EQ(reference->h*2,height);
        for (int y = 0; y < height; ++y) {
            const auto *row = static_cast<const Uint8 *>(reference->pixels)+(y/2)*reference->pitch;
            for (int x = 0; x < width; ++x) {
                Uint32 expected{};
                std::memcpy(&expected,row+(x/2)*sizeof(expected),sizeof(expected));
                if (expected != actual[y*width+x])
                    FAIL() << file << " differs at " << x << "," << y;
            }
        }
    }
};

TEST_F(TownSupplyArtPackTest, EachFixtureUsesOneStateAndMatchesNativeReviewFramesAtTwoUnitsPerPixel)
{
    HomeTownSupply s;
    s.doorOpen = true;
    // Immediately inside the threshold, before the overhead wall cuts away.
    const Vec2 center{292,270};
    const auto fresh = draw(s,center);
    compareReference(fresh,"room-fresh.png");
    for (std::size_t i = 0; i < 6; ++i) {
        SCOPED_TRACE(i);
        auto changed = s;
        changed.opened[i] = true;
        const auto opened = draw(changed,center);
        EXPECT_TRUE(fresh != opened);
        changed.known[i] = true;
        EXPECT_TRUE(opened == draw(changed,center));
        changed.remaining[i] = 0;
        const auto empty = draw(changed,center);
        EXPECT_TRUE(empty != opened && empty != fresh);
        changed.remaining[i] = 1;
        EXPECT_TRUE(draw(changed,center) == opened);
    }
    s.opened.fill(true);
    s.known.fill(true);
    compareReference(draw(s,center),"room-opened.png");
    s.remaining.fill(0);
    s.doorBroken = true;
    compareReference(draw(s,center),"room-empty.png");
}

TEST_F(TownSupplyArtPackTest, UnlockingOrBreakingDoesNotDiscloseStockUntilCrossing)
{
    HomeTownSupply s;
    const auto closed = draw(s,townSupplyPoint(6));
    const Vec2 hall{292,274}, inside{292,272};
    s.doorOpen = true;
    const auto open = draw(s,hall);
    EXPECT_TRUE(closed != open);
    s.doorBroken = true;
    EXPECT_TRUE(open != draw(s,hall));
    for (const bool broken : {false,true}) {
        s.doorBroken = broken;
        const auto outside = draw(s,hall), revealed = draw(s,inside);
        EXPECT_TRUE(outside != revealed);
        auto looted = s;
        for (const int i : {4,5}) {
            looted.opened[i] = looted.known[i] = true;
            looted.remaining[i] = 0;
        }
        EXPECT_TRUE(draw(looted,inside) != revealed);
        EXPECT_TRUE(draw(looted,hall) == outside);
        art.foreground(renderer.get(),looted,hall);
        EXPECT_TRUE(pixels() == outside);
    }
}

TEST_F(TownSupplyArtPackTest, ShelfAndLintelOnlyCoverActorsBehindTheirDepth)
{
    HomeTownSupply s;
    s.doorOpen = true;
    const auto probe = [&](Vec2 center, int x, int y, bool covered) {
        const auto before = draw(s,center);
        const SDL_FRect mark{static_cast<float>(x),static_cast<float>(y),2,2};
        ASSERT_TRUE(SDL_SetRenderDrawColor(renderer.get(),255,0,255,255));
        ASSERT_TRUE(SDL_RenderFillRect(renderer.get(),&mark));
        const auto actor = pixels();
        const int i = width*y+x;
        ASSERT_NE(actor[i],before[i]);
        art.foreground(renderer.get(),s,center);
        EXPECT_EQ(pixels()[i],covered ? before[i] : actor[i]);
    };
    probe({164,344},160,348,true);
    probe({164,470},160,348,false);
    probe({292,222},294,178,true);
    probe({292,206},294,178,false);
    s.doorBroken = true;
    probe({292,222},294,178,true);
    probe({292,206},294,178,false);
    probe({292,276},294,178,false);
    s.opened[0] = true;
    probe({164,344},160,348,true);
    s.known[0] = true;
    s.remaining[0] = 0;
    probe({164,344},160,348,true);
}

TEST_F(TownSupplyArtPackTest, StockAisleKeepsUpperBodyExposedAndOccludesShoesOnlyBehindTheFrontWall)
{
    HomeTownSupply s;
    s.doorOpen = true;
    for (const bool broken : {false,true}) {
        s.doorBroken = broken;
        const auto uncut = draw(s,{292,270});
        const auto cut = draw(s,townSupplyPoint(4));
        // The same wall coping as in the hall is now at native y=90.
        EXPECT_EQ(cut[180*width+90],uncut[148*width+90]);
        EXPECT_EQ(cut[180*width+332],uncut[148*width+332]);
        EXPECT_NE(cut[162*width+90],uncut[162*width+90]);
        for (const int x : {90,192,248,292,316}) {
            SCOPED_TRACE(x);
            const Vec2 center{static_cast<float>(x),x == 316 ? 156.F : 160.F};
            ASSERT_TRUE(townSupplyPositionValid(center,true));
            ASSERT_TRUE(draw(s,center) == cut);
            const SDL_FRect body{center.x-18,center.y-35,36,70};
            ASSERT_TRUE(SDL_SetRenderDrawColor(renderer.get(),255,0,255,255));
            ASSERT_TRUE(SDL_RenderFillRect(renderer.get(),&body));
            const auto actor = pixels();
            art.foreground(renderer.get(),s,center);
            const auto after = pixels();
            EXPECT_EQ(after[140*width+x],actor[140*width+x]);
            EXPECT_EQ(after[176*width+x],actor[176*width+x]);
            EXPECT_EQ(after[184*width+x],x < 258 ? cut[184*width+x] : actor[184*width+x]);
            if (x != 316)
                EXPECT_EQ(after[194*width+x],x < 258 ? cut[194*width+x] : actor[194*width+x]);
            if (x == 316) EXPECT_EQ(after[184*width+330],cut[184*width+330]);
        }
        EXPECT_TRUE(draw(s,{292,270}) == uncut);
    }
}

TEST_F(TownSupplyArtPackTest, FacadeStaysSouthOfTheRoadAndWithinTheStoreFrontage)
{
    ASSERT_TRUE(SDL_SetRenderDrawColor(renderer.get(),255,0,255,255));
    ASSERT_TRUE(SDL_RenderClear(renderer.get()));
    const auto before = pixels();
    const auto door = findHomeTownRoom("food")->doors.front().outdoorPoint;
    const SDL_Rect viewport{-2450,-3700,12800,7200};
    ASSERT_TRUE(SDL_SetRenderViewport(renderer.get(),&viewport));
    ASSERT_TRUE(art.drawStreet(renderer.get(),door));
    const auto after = pixels();
    std::size_t changed{};
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            if (before[y*width+x] == after[y*width+x]) continue;
            if (y+3700 < 3780 || y+3700 >= 3990 || x+2450 < 2565 || x+2450 >= 3013)
                FAIL() << "outside storefront at " << x+2450 << "," << y+3700;
            ++changed;
        }
    EXPECT_EQ(changed,448U*210U);
}

TEST_F(TownSupplyArtPackTest, SpriteClipKeepsLitShelfAndExtendedGunInsideTheOriginalLens)
{
    auto *r = renderer.get();
    const SDL_Rect lens{90,300,160,80};
    const SDL_FRect gunAndBody{60,314,164,50};
    for (float scale : {1.F,.8F,.9F,1.5F}) {
        SCOPED_TRACE(scale);
        ASSERT_TRUE(SDL_SetRenderScale(r,scale,scale));
        ASSERT_TRUE(SDL_SetRenderClipRect(r,&lens));
        ASSERT_TRUE(SDL_SetRenderDrawColor(r,11,13,17,255));
        ASSERT_TRUE(SDL_RenderClear(r));
        const auto lit = pixels();
        int calls = 0;
        ASSERT_TRUE(art.clipAvatar(r,{}, {164,344},[&] {
            ++calls;
            EXPECT_TRUE(SDL_SetRenderDrawColor(r,255,0,255,255));
            EXPECT_TRUE(SDL_RenderFillRect(r,&gunAndBody));
        }));
        EXPECT_GT(calls,0);
        SDL_Rect afterClip{};
        ASSERT_TRUE(SDL_GetRenderClipRect(r,&afterClip));
        EXPECT_TRUE(SDL_RectsEqual(&lens,&afterClip));
        const auto frame = pixels();
        const auto index = [&](int x,int y) {
            return static_cast<int>(y*scale)*width+static_cast<int>(x*scale);
        };
        EXPECT_EQ(frame[index(160,348)],lit[index(160,348)]); // no bright re-stamp
        EXPECT_NE(frame[index(106,348)],lit[index(106,348)]); // gun beyond the body
        EXPECT_EQ(frame[index(80,348)],lit[index(80,348)]);   // outside the lens
    }
    ASSERT_TRUE(SDL_SetRenderScale(r,1.F,1.F));
    ASSERT_TRUE(SDL_SetRenderClipRect(r,nullptr));
    HomeTownSupply s;
    s.doorOpen = true;
    for (const auto center : {Vec2{90,160},Vec2{292,206},Vec2{292,222}}) {
        ASSERT_TRUE(SDL_SetRenderDrawColor(r,11,13,17,255));
        ASSERT_TRUE(SDL_RenderClear(r));
        const auto lit = pixels();
        ASSERT_TRUE(art.clipAvatar(r,s,center,[&] {
            EXPECT_TRUE(SDL_SetRenderDrawColor(r,255,0,255,255));
            EXPECT_TRUE(SDL_RenderFillRect(r,nullptr));
        }));
        EXPECT_FALSE(SDL_RenderClipEnabled(r));
        const auto frame = pixels();
        if (center.x == 90) {
            EXPECT_EQ(frame[184*width+90],lit[184*width+90]);
            EXPECT_NE(frame[150*width+90],lit[150*width+90]);
        } else {
            EXPECT_EQ(frame[178*width+294] == lit[178*width+294],center.y == 222);
        }
    }
}
} // namespace
