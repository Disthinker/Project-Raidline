#include "vfx_ignition.h"

#include "raid_space_spatial_index.h"
#include "test_software_render_target.h"
#include <gtest/gtest.h>
#include <array>
#include <limits>
#include <optional>
#include <vector>

namespace {
constexpr Vec2 center{100,100};
constexpr std::uint64_t barrelId=std::uint64_t{1}<<63;
constexpr int size=200;
using Pixels=std::vector<Uint8>;

class VfxIgnitionTest : public testing::Test {
protected:
    VfxIgnition effect;
    SDL_Surface *surface{};
    SDL_Renderer *renderer{};
    static constexpr Vec2 worldSize{size,size};
    const std::optional<RaidSpaceBlockerIndex> open=RaidSpaceBlockerIndex::build(worldSize,{});

    void SetUp() override
    {
        ASSERT_TRUE(open);
        ASSERT_TRUE(raidline::test::createSoftwareRenderTarget(surface,renderer,size,size));
    }
    void TearDown() override { raidline::test::destroySoftwareRenderTarget(surface,renderer); }

    Pixels render(const RaidSpaceBlockerIndex &walls, bool front=false, bool show=true)
    {
        EXPECT_TRUE(SDL_SetRenderDrawColor(renderer,0,0,0,255));
        EXPECT_TRUE(SDL_RenderClear(renderer));
        EXPECT_TRUE(SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_ADD));
        effect.draw(renderer,walls,[show](Vec2){return show;},front);
        SDL_BlendMode mode{};
        EXPECT_TRUE(SDL_GetRenderDrawBlendMode(renderer,&mode));
        EXPECT_EQ(mode,SDL_BLENDMODE_ADD);
        Uint8 red{},green{},blue{},alpha{};
        EXPECT_TRUE(SDL_GetRenderDrawColor(renderer,&red,&green,&blue,&alpha));
        EXPECT_EQ(red+green+blue,0);
        EXPECT_EQ(alpha,255);
        EXPECT_TRUE(SDL_RenderPresent(renderer));
        const auto *p=static_cast<const Uint8 *>(surface->pixels);
        Pixels pixels;
        for (int y=0;y<size;++y,p+=surface->pitch) pixels.insert(pixels.end(),p,p+4*size);
        return pixels;
    }
    static int count(const Pixels &image,int left=0,int bottom=size,int red=1)
    {
        int n=0;
        for (int y=0;y<bottom;++y) for (int x=left;x<size;++x)
            n+=image[(y*size+x)*4]>=red;
        return n;
    }
};

TEST_F(VfxIgnitionTest, ReceiptsAreIdempotentBoundedAndResetOnSpaceChange)
{
    effect.accept(0,center,false);
    effect.accept(1,{std::numeric_limits<float>::quiet_NaN(),0},false);
    EXPECT_EQ(effect.activeCount(),0U);
    for (int i=0;i<2;++i) {
        effect.accept(1,center,false);
        effect.accept(barrelId+9,center,true);
        effect.accept(barrelId+3,center,true);
    }
    EXPECT_EQ(effect.activeCount(),3U);
    effect.advance(2.F);
    effect.accept(1,center,false);
    effect.accept(barrelId+9,center,true);
    EXPECT_EQ(effect.activeCount(),0U);
    effect.clear();
    effect.accept(1,center,false);
    effect.accept(barrelId+3,center,true);
    EXPECT_EQ(effect.activeCount(),2U);
    for (std::uint64_t i=2;i<36;++i) effect.accept(i,center,false);
    EXPECT_EQ(effect.activeCount(),VfxIgnition::kBurstLimit);
    effect.clear();
    EXPECT_EQ(count(render(*open)),0);
}

TEST_F(VfxIgnitionTest, WhiteCoreLastsSevenSamplesAndBarrelRisesBehindSmoke)
{
    effect.accept(1,center,false);
    EXPECT_GT(count(render(*open),0,size,250),100);
    EXPECT_GT(count(render(*open,true),0,size,180),50);
    effect.advance(7.F/60);
    EXPECT_EQ(count(render(*open),0,size,240),0);
    EXPECT_EQ(count(render(*open,true),0,size,240),0);
    effect.clear();
    effect.accept(barrelId+4,center,true);
    const int early=count(render(*open),0,70);
    effect.advance(8.F/60);
    EXPECT_GT(count(render(*open),0,70),early+100);
    EXPECT_GT(count(render(*open,true)),100);
    effect.advance(5.F/60);
    EXPECT_GT(count(render(*open),0,70),100);
    EXPECT_LT(count(render(*open,true)),100);
    effect.advance(14.F/60);
    EXPECT_EQ(count(render(*open),0,size,240),0);
}

TEST_F(VfxIgnitionTest, PausedScopeAndDifferentTimeStepsProduceIdenticalFrames)
{
    for (bool barrel:{false,true}) {
        const auto replay=[&](int fps) {
            effect.clear();
            effect.accept(barrel ? barrelId+1 : 1,center,barrel);
            for (int i=0;i<fps/15;++i) effect.advance(1.F/fps);
            return render(*open);
        };
        const auto first=replay(60);
        EXPECT_GT(count(first),100);
        effect.advance(0);
        effect.advance(-1);
        effect.advance(std::numeric_limits<float>::infinity());
        EXPECT_EQ(render(*open),first);
        EXPECT_EQ(replay(30),first);
        EXPECT_EQ(replay(120),first);
    }
}

TEST_F(VfxIgnitionTest, NativeSizeTracksApprovedInkAreaAndLastVisibleFleck)
{
    effect.accept(1,center,false);
    effect.advance(2.F/60);
    // The hand grenade film covers 876 pixels here before compositing debris.
    const int flash=count(render(*open));
    EXPECT_GE(flash,870);
    EXPECT_LT(flash,930);
    effect.advance(24.F/60);
    EXPECT_EQ(effect.activeCount(),0U);
    effect.accept(barrelId+1,center,true);
    effect.advance(12.F/60);
    // The barrel's peak has 2076 pixels before edge alpha quantisation.
    const int plume=count(render(*open));
    EXPECT_GT(plume,2000);
    EXPECT_LT(plume,2200);
    effect.advance(21.F/60);
    EXPECT_EQ(effect.activeCount(),0U);
}

TEST_F(VfxIgnitionTest, ClosedDoorClipsBothPassesAndUnseenBurstsStayHidden)
{
    const std::array blockers{BallisticBlocker{1,{{105,0},{3,size}}}};
    const auto closed=RaidSpaceBlockerIndex::build(worldSize,blockers);
    ASSERT_TRUE(closed);
    for (bool barrel:{false,true}) {
        effect.clear();
        effect.accept(barrel ? barrelId+1 : 1,center,barrel);
        effect.advance(3.F/60);
        for (bool front:{false,true}) {
            EXPECT_GT(count(render(*open,front),105),10);
            EXPECT_EQ(count(render(*open,front,false)),0);
            const auto sealed=render(*closed,front);
            EXPECT_GT(count(sealed),50);
            EXPECT_EQ(count(sealed,105),0);
        }
    }
}
} // namespace
