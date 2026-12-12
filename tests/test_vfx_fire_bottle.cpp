#include "vfx_fire_bottle.h"

#include "gameplay_world.h"
#include "hybrid_ground_fire.h"
#include "raid_space_query.h"
#include "test_software_render_target.h"
#include <gtest/gtest.h>
#include <algorithm>
#include <filesystem>
#include <functional>
#include <memory>
#include <vector>

namespace
{
constexpr int width=344,height=232;
constexpr Vec2 center{178,121};

struct Frame
{
    std::vector<Uint8> rgba;
    bool painted(int x,int y) const
    {
        const auto *p=rgba.data()+4*(y*width+x);
        return p[0] || p[1] || p[2];
    }
    int count(int x0=0,int y0=0,int x1=width,int y1=height) const
    {
        int total=0;
        for (int y=y0;y<y1;++y)
            for (int x=x0;x<x1;++x) total+=painted(x,y);
        return total;
    }
    int energy(int x0,int y0,int x1,int y1) const
    {
        int total=0;
        for (int y=y0;y<y1;++y)
            for (int x=x0;x<x1;++x) {
                const auto *p=rgba.data()+4*(y*width+x);
                total+=p[0]+p[1]+p[2];
            }
        return total;
    }
};

class VfxFireBottleTest : public testing::Test
{
protected:
    SDL_Surface *surface{};
    SDL_Renderer *renderer{};
    HybridGroundFire atlas;
    VfxFireBottle effect;
    std::unique_ptr<GameplayWorld> world;

    void scene(std::vector<BallisticBlocker> walls={})
    {
        RaidWorldConfig config;
        config.grenadeEnabled=true;
        config.playerSpawn={14,116};
        config.extractionPoint={{1100,620},{70,70}};
        config.ballisticBlockers=std::move(walls);
        world=std::make_unique<GameplayWorld>(config);
    }
    void SetUp() override
    {
        ASSERT_TRUE(raidline::test::createSoftwareRenderTarget(surface,renderer,width,height));
        ASSERT_TRUE(atlas.load(renderer,std::filesystem::u8path(SDL_GetBasePath())/"assets/vfx/hybrid_fire_v1"));
        scene();
    }
    void TearDown() override
    {
        atlas=HybridGroundFire{};
        raidline::test::destroySoftwareRenderTarget(surface,renderer);
    }
    void launch(Vec2 p=center)
    {
        auto state=world->fireZones();
        ASSERT_TRUE(state.start({{38,121},p,world->activeRaidSpaceId(),FireZoneUseDefinition{}}));
        world->commitFireZone(std::move(state));
    }
    void step(float seconds)
    {
        auto state=world->fireZones();
        state.advance(seconds);
        world->commitFireZone(std::move(state));
    }
    Frame render(bool show=true)
    {
        return renderWith([=](Vec2){return show;});
    }
    Frame renderBelow(int edge)
    {
        return renderWith([=](Vec2 p){return p.y>=edge;});
    }
    Frame renderWith(const std::function<bool(Vec2)> &visible,const RaidVisibilityProjection *view=nullptr)
    {
        SDL_SetRenderDrawColor(renderer,0,0,0,255);
        SDL_RenderClear(renderer);
        SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_ADD);
        effect.draw(renderer,*world,atlas,visible,view);
        SDL_BlendMode blend{};
        SDL_GetRenderDrawBlendMode(renderer,&blend);
        EXPECT_EQ(blend,SDL_BLENDMODE_ADD);
        Uint8 red{},green{},blue{},alpha{};
        SDL_GetRenderDrawColor(renderer,&red,&green,&blue,&alpha);
        EXPECT_EQ(red+green+blue,0);
        EXPECT_EQ(alpha,255);
        EXPECT_TRUE(SDL_RenderPresent(renderer));
        const auto *data=static_cast<const Uint8 *>(surface->pixels);
        return {{data,data+width*height*4}};
    }

    void checkFootprint(const Frame &frame)
    {
        const auto &zone=world->fireZones().zones().front();
        int leaks=0;
        for (int y=0;y<height;++y)
            for (int x=0;x<width;++x)
                if (frame.painted(x,y) && !world->fireZoneReaches(zone,{x+.5F,y+.5F})) ++leaks;
        EXPECT_EQ(leaks,0);
    }
};

TEST_F(VfxFireBottleTest, OnlyLandedZonesLightUpAndViewsCannotRestartTheImpact)
{
    launch();
    EXPECT_EQ(render().count(),0);
    step(.45F);
    ASSERT_EQ(world->fireZones().zones().size(),1U);
    step(.2F);
    const auto impact=render();
    int brightGlass=0;
    for (std::size_t i=2;i<impact.rgba.size();i+=4) brightGlass+=impact.rgba[i]>140;
    EXPECT_GT(brightGlass,5);
    EXPECT_EQ(render(false).count(),0);
    step(0);
    EXPECT_TRUE(render().rgba==impact.rgba);
    effect.clear();
    EXPECT_TRUE(render().rgba==impact.rgba);
    step(1.4F);
    const auto sustained=render();
    EXPECT_FALSE(impact.rgba==sustained.rgba);
    EXPECT_GT(sustained.count(),17000);
    EXPECT_EQ(atlas.activeCount(),0U);
    step(4.5F);
    EXPECT_EQ(render().count(),0);
}

TEST_F(VfxFireBottleTest, CornerAndDoorwayClipAllLayersToTheRealFireZone)
{
    scene({{3,{{0,62},{251,12}}},{4,{{237,62},{14,171}}}});
    launch({198,112});
    step(.66F);
    checkFootprint(render());
    step(1.25F);
    auto corner=render();
    checkFootprint(corner);
    EXPECT_EQ(corner.count(237,0,width,height),0);
    EXPECT_EQ(corner.count(0,0,width,74),0);
    EXPECT_GT(corner.count(),7000);

    scene({{3,{{213,0},{12,101}}},{4,{{213,141},{12,190}}}});
    launch();
    step(.67F);
    checkFootprint(render());
    step(1.25F);
    auto door=render();
    checkFootprint(door);
    EXPECT_GT(door.count(227,112,254,136),200);
    EXPECT_EQ(door.count(213,0,225,101),0);
    EXPECT_EQ(door.count(213,141,225,height),0);
    scene({{3,{{213,0},{12,232}}}});
    launch();
    step(1.92F);
    EXPECT_EQ(render().count(213,0,width,height),0);
}

TEST_F(VfxFireBottleTest, SightBoundaryHidesAllLayersAndSoftensOnlyTheInside)
{
    launch();
    step(.65F);
    const auto impact=renderBelow(120);
    EXPECT_EQ(impact.count(0,0,width,120),0);
    EXPECT_GT(impact.count(0,120,width,height),0);
    step(1.3F);
    const auto full=render();
    const auto cropped=renderBelow(120);
    EXPECT_EQ(cropped.count(0,0,width,120),0);
    // Compare the same world pixels at the same phase. This factors out
    // variation in the brightness of the underlying patches and embers.
    const auto transmission=[&](int begin,int end) {
        const int reference=full.energy(139,begin,218,end);
        EXPECT_GT(reference,0);
        return double(cropped.energy(139,begin,218,end))/std::max(reference,1);
    };
    const double edge=transmission(120,122);
    const double middle=transmission(124,127);
    const double inside=transmission(134,141);
    EXPECT_LT(edge,middle);
    EXPECT_LT(edge,inside*.6);
    EXPECT_GT(inside,.75);
    EXPECT_EQ(render(false).count(),0);
    EXPECT_TRUE(render().rgba==full.rgba);
}

TEST_F(VfxFireBottleTest, MovingSightEdgeRevealsAFlameInIntermediateSteps)
{
    launch();
    step(1.95F);
    const auto full=render();
    // Use one bright scanline so simply revealing whole rows of a sprite
    // cannot masquerade as progressive visibility of the same flame.
    int x0=0,y0=0,peak=0;
    for (int y=100;y<145;++y)
        for (int x=146;x<205;++x) {
            const int value=full.energy(x,y,x+7,y+1);
            if (value>peak) { peak=value; x0=x; y0=y; }
        }
    ASSERT_GT(peak,0);
    const auto sample=[&](int edge) {
        return double(renderBelow(edge).energy(x0,y0,x0+7,y0+1))/peak;
    };
    EXPECT_EQ(sample(y0+1),0.);
    double low=1,high=0;
    for (int d=0;d<20;++d) {
        const double value=sample(y0-d);
        if (value>.08 && value<.92) {
            low=std::min(low,value);
            high=std::max(high,value);
        }
    }
    EXPECT_GT(high-low,.1);
    EXPECT_GT(sample(y0-20),.75);
    EXPECT_EQ(sample(y0+1),0.);
}

TEST_F(VfxFireBottleTest, LateralMotionRevealsOppositeSidesOfTheSameDoorway)
{
    scene({{3,{{213,0},{12,101}}},{4,{{213,141},{12,190}}}});
    launch();
    step(1.95F);
    ASSERT_EQ(world->fireZones().zones().size(),1U);
    const auto &zone=world->fireZones().zones().front();
    const auto time=zone.remainingSeconds;
    const auto &walls=world->raidPresentationBlockers();
    const auto from=[&](Vec2 eye) {
        const auto view=buildRaidSpaceConeVisibility(walls,
            {world->activeRaidSpaceId(),eye,{1,0},180.F,360.F,RaidLightEnvironment::DayOutdoor});
        EXPECT_TRUE(view.valid);
        return renderWith([&](Vec2 p){return walls.hasLineOfSight(eye,p);},&view);
    };
    const auto above=from({113,45});
    const auto below=from({113,197});
    checkFootprint(above);
    checkFootprint(below);
    // Look through the opening from above to see its far lower side,
    // then from below to see the upper side. Stay clear of both jambs.
    EXPECT_EQ(above.count(233,94,252,110),0);
    EXPECT_GT(above.count(233,132,252,148),0);
    EXPECT_GT(below.count(233,94,252,110),0);
    EXPECT_EQ(below.count(233,132,252,148),0);
    EXPECT_TRUE(from({113,45}).rgba==above.rgba);
    EXPECT_DOUBLE_EQ(zone.remainingSeconds,time);
}

TEST_F(VfxFireBottleTest, SharedSurfaceDoesNotDoubleAtAnIdenticalSecondContact)
{
    launch();
    step(.45F);
    step(1.55F);
    launch();
    step(.45F);
    step(1.5F);
    const auto two=render();
    ASSERT_EQ(world->fireZones().zones().size(),2U);
    scene();
    launch();
    step(.45F);
    step(3.5F);
    const auto one=render();
    EXPECT_EQ(two.count(),one.count());
    double single=0,both=0;
    for (std::size_t i=0;i<one.rgba.size();i+=4) {
        single+=one.rgba[i];
        both+=two.rgba[i];
    }
    EXPECT_NEAR(both/single,1.,.05);
}

TEST_F(VfxFireBottleTest, NewZoneSurvivesCompactionWithoutReplayingGlass)
{
    launch({146,120});
    step(2.F);
    launch({232,126});
    step(2.F);
    const auto both=render();
    EXPECT_GT(both.count(90,100,115,150),900);
    EXPECT_GT(both.count(269,100,294,150),900);
    step(2.6F);
    ASSERT_EQ(world->fireZones().zones().size(),1U);
    const auto second=render();
    EXPECT_EQ(second.count(90,100,115,150),0);
    EXPECT_GT(second.count(269,100,294,150),900);
    effect.clear();
    EXPECT_TRUE(second.rgba==render().rgba);
    step(2);
    EXPECT_EQ(render().count(),0);
}
} // namespace
