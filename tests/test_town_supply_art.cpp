#include <gtest/gtest.h>

#include "home_founding_types.h"
#include "home_town_rooms.h"
#include "town_supply_art.h"
#include "town_reveal.h"
#include "collision.h"
#include "home_town_spatial.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <set>
#include <stdexcept>
#include <nlohmann/json.hpp>
#include "town_survival_art.h"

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

TEST_F(TownSupplyArtPackTest, DayAgesNativeMaterialsButPreservesSearchStatesPrivacyAndCleanRestores)
{
    HomeTownSupply supply;
    supply.doorOpen=true;
    const Vec2 hall{292,274}, stock{292,270};
    const auto render=[&](std::uint64_t day, Vec2 center) {
        EXPECT_TRUE(art.drawInterior(renderer.get(),supply,center,day));
        return pixels();
    };
    const auto changed=[](const Frame &a,const Frame &b,SDL_Rect area) {
        int count=0;
        for (int y=area.y;y<area.y+area.h;++y) for (int x=area.x;x<area.x+area.w;++x) {
            const int p=y*2*width+x*2;
            if (a[p]!=b[p]) ++count;
        }
        return count;
    };
    const auto clean=render(0,hall);
    const auto stockClean=render(0,stock);
    const auto young=render(14,hall);
    const auto late=render(59,hall);
    EXPECT_GT(changed(clean,young,{20,81,108,25}),0);
    EXPECT_GT(changed(young,late,{20,81,108,25}),0);
    EXPECT_GT(changed(clean,late,{181,125,52,12}),0);
    EXPECT_GT(changed(clean,late,{73,160,17,59}),0);
    EXPECT_GT(changed(clean,late,{69,107,45,6}),0);
    EXPECT_GT(changed(clean,late,{246,167,66,9}),0);
    EXPECT_EQ(changed(clean,late,{181,92,25,29}),0);
    EXPECT_EQ(changed(clean,late,{284,92,25,29}),0);
    EXPECT_EQ(changed(clean,late,{12,11,166,63}),0);
    EXPECT_EQ(changed(clean,late,{87,243,40,16}),0);
    EXPECT_TRUE(render(600,hall)==late);
    const auto revealed=render(59,stock);
    EXPECT_GT(changed(stockClean,revealed,{22,19,41,46}),0);
    EXPECT_GT(changed(stockClean,revealed,{121,19,45,44}),0);
    for (std::size_t i=0;i<6;++i) {
        supply.opened[i]=true;
        const auto opened=render(59,stock);
        EXPECT_TRUE(opened!=revealed);
        supply.known[i]=true;
        EXPECT_TRUE(opened==render(59,stock));
        supply.remaining[i]=0;
        const auto empty=render(59,stock);
        EXPECT_TRUE(empty!=opened && empty!=revealed);
        if (i>=4) EXPECT_TRUE(late==render(59,hall));
        supply={};
        supply.doorOpen=true;
    }
    EXPECT_TRUE(late==render(59,hall));
    EXPECT_TRUE(clean==render(0,hall));
    EXPECT_TRUE(young==render(14,hall));
    EXPECT_TRUE(late==render(59,hall));
    TownSupplyArt fresh;
    ASSERT_TRUE(fresh.load(renderer.get(),root));
    ASSERT_TRUE(fresh.drawInterior(renderer.get(),supply,hall,59));
    EXPECT_TRUE(late==pixels());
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
    const SDL_Rect viewport{-2450,-3900,12800,7200};
    ASSERT_TRUE(SDL_SetRenderViewport(renderer.get(),&viewport));
    ASSERT_TRUE(art.drawStreet(renderer.get(),door));
    const auto after = pixels();
    std::size_t changed{};
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            if (before[y*width+x] == after[y*width+x]) continue;
            if (y+3900 < 3980 || y+3900 >= 4380 || x+2450 < 2565 || x+2450 >= 3013)
                FAIL() << "outside storefront at " << x+2450 << "," << y+3900;
            ++changed;
        }
    EXPECT_GT(changed,448U*385U);
    EXPECT_NE(before[120*width+320],after[120*width+320]); // roof
    EXPECT_NE(before[465*width+335],after[465*width+335]); // door
    EXPECT_EQ(before[490*width+335],after[490*width+335]); // no old slab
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
        },false));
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
        ASSERT_TRUE(art.clipAvatar(r,{}, {164,344},[&] {
            SDL_RenderFillRect(r,&gunAndBody);
        },true));
        auto revealed=pixels();
        EXPECT_NE(revealed[index(160,348)],lit[index(160,348)]);
        EXPECT_EQ(revealed[index(80,348)],lit[index(80,348)]);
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
        },false)); // Reference hard clipping when reveal is explicitly disabled.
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
// Read the same packages as the public loaders, including an external
// packaged root. A synthetic ink probe checks registration, not pathfinding.
using TownJson=nlohmann::json;
using ArtRect=std::array<int,4>;

TownJson townIndex(const std::filesystem::path &dir) {
    std::ifstream in(dir/"index.json",std::ios::binary);
    if (!in) throw std::runtime_error("Missing index in "+dir.string());
    return TownJson::parse(in);
}

TEST_F(TownSupplyArtPackTest, ForegroundRegistryMatchesPhysicalFixturesAndLoadedMasks)
{
    const auto maps=root.parent_path().parent_path().parent_path();
    const auto modular=maps/"town_survival/v1/art";
    TownSurvivalArt pack;
    ASSERT_TRUE(pack.load(renderer.get(),modular)) << "Modular art load failed at " << modular;
    const auto probe=[&](const HomeTownRoom &room,ArtRect bounds,int row) {
        const auto [x,y,w,h]=bounds;
        const Vec2 eye{float(2*x+w),2.F*row-kTownSoleY-1.F};
        TownFade fade;
        TownReveal pose;
        pose.prepare=true;
        pose.fade=&fade;
        pose.ink={{2*x,2*y,2*w,2*h}};
        const bool loaded=survivalInterior(room.id)
            ? pack.clipAvatar(renderer.get(),room.id,eye,[]{},&pose)
            : art.clipAvatar(renderer.get(),{},eye,[]{},true,&pose);
        EXPECT_TRUE(loaded && fade.touching) << "No loaded foreground at contact row " << row;
    };
    std::set<std::string> registered;
    for (const auto &dir:{modular,maps/"town_armament/v1/art"}) {
        const auto index=townIndex(dir);
        for (const auto &entry:index.at("rooms")) {
            const auto id=entry.at("id").get<std::string>();
            SCOPED_TRACE(id);
            const auto *room=findHomeTownRoom(id);
            ASSERT_TRUE(room && survivalInterior(id) && registered.insert(id).second)
                << "Unknown or duplicate modular scene";
            const auto &layers=entry.at("layers");
            std::set<std::string> keys;
            for (const auto &part:entry.at("furniture")) {
                const auto key=part.at("key").get<std::string>();
                SCOPED_TRACE(key);
                ASSERT_TRUE(keys.insert(key).second);
                ASSERT_LT(townFurnitureIndex(*room,key),room->walls.size());
                const auto [x,y,w,h]=part.at("foot").get<ArtRect>();
                bool bound=false;
                for (const auto &layer:layers) {
                    const auto file=std::filesystem::path(layer.at("file").get<std::string>());
                    const auto depth=layer.at("sortY").get<int>();
                    if (layer.value("receiver",file.stem().string())==key) {
                        ASSERT_EQ(depth,y+h) << file << " lost its contact row";
                        probe(*room,layer.at("draw").get<ArtRect>(),depth);
                        bound=true;
                    } else if (layer.contains("receiver") && depth==y) {
                        // Projecting cabinet leaves have their own solid foot but
                        // share one open sprite with the host at its contact row.
                        const auto [l,t,sw,sh]=layer.at("draw").get<ArtRect>();
                        bound=bound || (l<=x && x+w<=l+sw && t<=y && y+h<=t+sh);
                    }
                }
                EXPECT_TRUE(bound) << "No depth-bearing sprite for registered foot";
            }
            for (const auto &prop:room->furniture)
                EXPECT_TRUE(keys.contains(std::string(prop.key))) << "Missing footprint: " << prop.key;
            for (const auto &layer:layers) if (layer.contains("receiver"))
                EXPECT_TRUE(keys.contains(layer.at("receiver").get<std::string>()))
                    << "Unknown sprite receiver in " << layer.at("file");
        }
    }

    const auto shop=townIndex(root);
    const auto &fronts=shop.at("foreground");
    const auto &faces=shop.at("fronts");
    ASSERT_TRUE(std::ranges::any_of(townScenes,[](const auto &s){return s.art==TownArt::Supply;}))
        << "Supply pack has no registered scene";
    for (const auto &scene:townScenes) {
        SCOPED_TRACE(scene.id);
        EXPECT_EQ(registered.contains(std::string(scene.id)),scene.art==TownArt::Modular);
        if (scene.art!=TownArt::Supply) continue;
        const auto *room=findHomeTownRoom(scene.id);
        ASSERT_TRUE(room);
        std::set<ArtRect> feet;
        for (const auto &[name,front]:fronts.items()) {
            SCOPED_TRACE(name);
            const auto foot=front.at("collisionRef").get<ArtRect>();
            ASSERT_TRUE(feet.insert(foot).second) << "Duplicate front for same footprint";
            // A wide blocker can host multiple separate cabinet sprites.
            const Vec2 mid{float(2*foot[0]+foot[2]),float(2*foot[1]+foot[3])};
            const auto owner=std::ranges::find_if(room->furniture,[&](const TownFixture &f) {
                return isCollision({mid,{1,1}},f.bounds);
            });
            ASSERT_NE(owner,room->furniture.end()) << "No physical host for front";
            ASSERT_TRUE(faces.contains(name)) << "No front texture set";
            const auto depth=front.at("sortY").get<int>();
            ASSERT_GT(depth,0);
            if (!front.at("key").is_null()) {
                const auto key=front.at("key").get<std::string>();
                ASSERT_TRUE(shop.at("states").contains(key) && shop.at("search").contains(key))
                    << "Unknown container " << key;
            }
            // Stock furniture backs directly onto the wall. Its contact rows
            // precede the first legal stockroom sole, so no rear probe applies.
            if (front.at("room")=="hall") probe(*room,front.at("visual").get<ArtRect>(),depth);
            else EXPECT_EQ(front.at("room"),"stock");
        }
        for (const auto &fixture:room->furniture)
            EXPECT_TRUE(fronts.contains(std::string(fixture.key))) << "Uncovered fixture " << fixture.key;
        for (const auto &[name,face]:faces.items())
            EXPECT_TRUE(fronts.contains(name) && !face.empty()) << "Unregistered or empty texture set " << name;
    }
}

template<class Pack>
void verifyStreetMasks(Pack &pack,SDL_Renderer *r,const TownJson &rooms) {
    const auto layout=generateFoundingHomeRegionLayout(kFoundingRegion.value(),"survey",kFixedHomeTownLayout);
    ASSERT_FALSE(rooms.empty());
    for (const auto &entry:rooms) {
        const auto id=entry.at("id").get<std::string>();
        SCOPED_TRACE(id);
        const auto *room=findHomeTownRoom(id);
        ASSERT_TRUE(room && !room->doors.empty());
        const auto &street=entry.at("street");
        const bool declared=std::any_of(street.begin(),street.end(),[](const TownJson &s){return s.contains("sortY");});
        if constexpr (!requires { pack.nearStreetForeground(Vec2{}); }) {
            if (declared) FAIL() << "Street depth metadata has no runtime consumer";
            // This checkout has the pre-street API. Keep that absence observable
            // in reports, and reject any metadata with no working consumer.
            testing::Test::RecordProperty("street_api","unavailable");
        } else {
            ASSERT_TRUE(declared) << "No foreground registered on the street pack";
            testing::Test::RecordProperty("street_api","active");
            for (const auto &layer:street) if (layer.contains("sortY")) {
                const auto [x,y,w,h]=layer.at("draw").get<ArtRect>();
                const int depth=layer.at("sortY").get<int>();
                ASSERT_GT(depth,0) << layer.at("file");
                // Nested decals must disappear with their parent, even if
                // their own opaque pixels never reach its ground row.
                for (const auto &detail:street) {
                    const auto [l,t,dw,dh]=detail.at("draw").get<ArtRect>();
                    if (x<=l && y<=t && l+dw<=x+w && t+dh<=y+h)
                        EXPECT_EQ(detail.value("sortY",0),depth)
                            << detail.at("file") << " detached from " << layer.at("file");
                }
            }
            const auto anchor=room->doors.front().outdoorPoint;
            const auto canvas=street.front().at("draw").get<ArtRect>();
            bool probed=false;
            for (const auto &object:layout.props) {
                if (!object.collidable) continue;
                const auto &b=object.bounds;
                const Vec2 eye{b.position.x+b.size.x*.5F,b.position.y-kHomePlayerSize.y*.5F};
                // The fixed town suppresses every car placeholder. Independently
                // include freestanding detail blockers within the authored apron.
                if (object.kind!=RaidOutdoorPropKind::Car &&
                    (object.kind!=RaidOutdoorPropKind::Debris ||
                     std::abs(eye.x-anchor.x)>canvas[2] || std::abs(eye.y-anchor.y)>canvas[3])) continue;
                const Rect body{{eye.x-kHomePlayerSize.x*.5F,eye.y-kHomePlayerSize.y*.5F},kHomePlayerSize};
                if (std::ranges::any_of(layout.movementBlockers,[&](const ContentRect &wall) {
                    return isCollision(body,{wall.position,wall.size});
                })) continue; // No legal standing space behind the fixture.
                SCOPED_TRACE(::testing::Message()<<"prop "<<object.instanceId<<" at "<<eye.x<<","<<eye.y);
                probed=true;
                TownFade fade;
                TownReveal pose;
                pose.prepare=true;
                pose.fade=&fade;
                pose.ink={{int(eye.x)-12,int(eye.y)-35,24,70}};
                EXPECT_TRUE(pack.nearStreetForeground(eye));
                ASSERT_TRUE(pack.clipStreet(r,eye,[]{},pose));
                EXPECT_TRUE(fade.touching && !fade.holes.empty()) << "Walkable rear has no foreground mask";
            }
            EXPECT_TRUE(probed) << "No matching walkable rear in the fixed layout";
        }
    }
}

TEST(TownStreetTest, OnlyTheAuthoredCarIsReplacedByStationArt)
{
    const auto layout=generateFoundingHomeRegionLayout(kFoundingRegion.value(),"survey",kFixedHomeTownLayout);
    ASSERT_EQ(std::ranges::count_if(layout.props,isStationPatrolCar),1);
    auto unrelated=*std::ranges::find_if(layout.props,isStationPatrolCar);
    unrelated.bounds.position.x+=unrelated.bounds.size.x;
    EXPECT_FALSE(isStationPatrolCar(unrelated));
}

TEST_F(TownSupplyArtPackTest, StreetMetadataMatchesConsumerAndWalkableBacks)
{
    const auto maps=root.parent_path().parent_path().parent_path();
    TownSurvivalArt pack;
    ASSERT_TRUE(pack.load(renderer.get(),maps/"town_survival/v1/art"));
    const auto station=townIndex(maps/"town_armament/v1/art");
    verifyStreetMasks(pack,renderer.get(),station.at("rooms"));
}

TEST_F(TownSupplyArtPackTest, PartitionDitherActuallyReplacesWallInkAndPreservesOtherRooms)
{
    auto *r=renderer.get();
    TownSurvivalArt interiors;
    ASSERT_TRUE(interiors.load(r,root.parent_path().parent_path().parent_path()/"town_survival/v1/art"));
    for (const auto id : {std::string_view{"house"},std::string_view{"clothes"}}) {
        SCOPED_TRACE(id);
        const Vec2 p=id=="house" ? Vec2{486,250} : Vec2{488,202};
        ASSERT_TRUE(interiors.interior(r,id,p));
        const auto before=pixels();
        TownReveal pose;
        TownFade fade;
        pose.fade=&fade;
        pose.prepare=true;
        pose.ink={{int(p.x)-12,int(p.y)-34,24,70}};
        ASSERT_TRUE(interiors.clipAvatar(r,id,p,[]{},&pose));
        ASSERT_TRUE(fade.touching);
        interiors.revealFloor(r,id,fade.holes);
        const auto after=pixels();
        std::vector<bool> holes(after.size());
        for(const auto &h:fade.holes)
            for(int y=h.y;y<h.y+h.h;++y)
                for(int x=h.x;x<h.x+h.w;++x) holes.at(y*width+x)=true;
        int changed=0;
        for(size_t i=0;i<after.size();++i) {
            if(after[i]==before[i]) continue;
            ASSERT_TRUE(holes[i]);
            ++changed;
        }
        // A transparent floor hole would leave the partition fully opaque
        // even though the mask is valid and the actor is visible.
        EXPECT_GT(changed,500);
        const int sample=int(p.y)*width+int(p.x)+12;
        EXPECT_NE(after[sample],before[sample]);
    }
}

TEST_F(TownSupplyArtPackTest, StockPartitionAndLintelRevealOnlyLocalBodyAndKeepRoomPrivate)
{
    auto *r = renderer.get();
    for (bool broken : {false,true}) {
        HomeTownSupply supply;
        supply.doorOpen=true;
        supply.doorBroken=broken;
        for (Vec2 p : {Vec2{90,160}, Vec2{292,210}, Vec2{164,330}}) {
            SCOPED_TRACE(p.x);
            ASSERT_TRUE(townSupplyPositionValid(p,true));
            TownFade fade;
            TownReveal pose;
            pose.fade=&fade;
            pose.prepare=true;
            const int x=int(p.x), y=int(p.y);
            const auto tick=[&] {
                fade.tick(1.F/60);
                ASSERT_TRUE(art.clipAvatar(r,supply,p,[]{},true,&pose));
            };
            // A weapon extending into the obstacle cannot trigger a reveal.
            pose.ink={{x-6,y-110,12,4}};
            tick();
            ASSERT_TRUE(fade.holes.empty());
            pose.ink={{x-10,y-34,20,70}};
            for(int k=0;k<6;++k) tick();
            EXPECT_TRUE(fade.touching);
            EXPECT_NEAR(fade.level,1.F,1.e-5F);
            ASSERT_FALSE(fade.holes.empty());
            const auto stable=fade.holes;
            ASSERT_TRUE(art.clipAvatar(r,supply,p,[]{},true,&pose));
            ASSERT_EQ(stable.size(),fade.holes.size());
            for (size_t i=0;i<stable.size();++i) {
                EXPECT_TRUE(SDL_RectsEqual(&stable[i],&fade.holes[i]));
                EXPECT_GE(stable[i].x,x-66);
                EXPECT_LE(stable[i].x+stable[i].w,x+66);
            }
            pose.prepare=false;
            ASSERT_TRUE(SDL_SetRenderDrawColor(r,11,13,17,255));
            ASSERT_TRUE(SDL_RenderClear(r));
            const auto lit=pixels();
            ASSERT_TRUE(art.clipAvatar(r,supply,p,[&]{
                SDL_SetRenderDrawColor(r,255,0,255,255);
                SDL_RenderFillRect(r,nullptr);
            },true,&pose));
            const auto actual=pixels();
            for(const auto h:stable)
                EXPECT_NE(actual[h.y*width+h.x],lit[h.y*width+h.x]);
            if(x==292){
                EXPECT_NE(actual[178*width+294],lit[178*width+294]);
            }
            if(x==90){
                EXPECT_NE(actual[188*width+90],lit[188*width+90]);
                EXPECT_EQ(actual[188*width+198],lit[188*width+198]);
            }
            pose.prepare=true;
            pose.ink={{x-6,y-110,12,4}};
            for(int k=0;k<9;++k) tick();
            EXPECT_TRUE(fade.holes.empty());
        }
        const Vec2 outside{292,274};
        auto hidden=supply;
        hidden.opened[4]=hidden.opened[5]=true;
        hidden.remaining[4]=hidden.remaining[5]=0;
        const auto view=[&](const HomeTownSupply &state){
            draw(state,outside);
            TownFade fade;
            TownReveal pose;
            pose.fade=&fade; pose.prepare=true; pose.ink={{282,240,20,70}};
            EXPECT_TRUE(art.clipAvatar(r,state,outside,[]{},true,&pose));
            art.revealFloor(r,"food",fade.holes);
            return pixels();
        };
        EXPECT_TRUE(view(supply)==view(hidden));
    }
}
} // namespace

#include "vision_reference.h"
TEST(TownSupplyArtTest, ForegroundCenterIsClearAndOuterWorldPatternRecovers) {
    for(int y=0;y<4;++y) for(int x=0;x<4;++x) {
        EXPECT_TRUE(vision::reveal(0,0,x,y));
        EXPECT_FALSE(vision::reveal(0,0,x,y,1.,0.));
        EXPECT_FALSE(vision::reveal(24,0,x,y));
        EXPECT_EQ(vision::reveal(21,0,x,y),vision::reveal(21,0,x+4,y+4));
    }
    EXPECT_FALSE(vision::reveal(30,0,160,130,35./26.,.7777778F));
}
