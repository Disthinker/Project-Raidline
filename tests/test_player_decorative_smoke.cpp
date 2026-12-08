#include "player_decorative_smoke.h"

#include "raid_space_spatial_index.h"
#include <SDL3/SDL.h>
#include <SDL3_image/SDL_image.h>
#include <gtest/gtest.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <vector>

namespace {
constexpr float tick = 1.F/120;
const DecorativeSmokeSockets reference{{DecorativeSmokeSocket{{71,105},0,-.12F}},
                                      {DecorativeSmokeSocket{{57,77},0,-.12F}}};

class DecorationSmokeTest : public testing::Test {
protected:
    std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> frame{
        SDL_CreateSurface(192,144,SDL_PIXELFORMAT_RGBA32),SDL_DestroySurface};
    std::unique_ptr<SDL_Renderer, decltype(&SDL_DestroyRenderer)> renderer{
        SDL_CreateSoftwareRenderer(frame.get()),SDL_DestroyRenderer};

    std::vector<Uint8> paint(const PlayerDecorativeSmoke& fx, const RaidSpaceBlockerIndex* walls=nullptr)
    {
        EXPECT_TRUE(SDL_SetRenderDrawColor(renderer.get(),0,0,0,0));
        EXPECT_TRUE(SDL_RenderClear(renderer.get()));
        fx.draw(renderer.get(),walls);
        EXPECT_TRUE(SDL_RenderPresent(renderer.get()));
        std::vector<Uint8> alpha;
        for (int y=0;y<frame->h;++y) {
            const auto* row = static_cast<const Uint8*>(frame->pixels)+frame->pitch*y;
            for (int x=0;x<frame->w;++x) alpha.push_back(row[4*x+3]);
        }
        return alpha;
    }
    static int coverage(const std::vector<Uint8>& pixels)
    {
        return static_cast<int>(std::ranges::count_if(pixels,[](Uint8 a){ return a>1; }));
    }
    int stripe(const std::vector<Uint8>& pixels, int left, int right) const
    {
        int n=0;
        for(int y=0;y<frame->h;++y) for(int x=left;x<right;++x) n+=pixels[y*frame->w+x]>1;
        return n;
    }
};

TEST_F(DecorationSmokeTest, AcceptedTimelineRendersOnActualSdlWorldPath)
{
    ASSERT_TRUE(frame && renderer);
    using Clock=std::chrono::steady_clock;
    const auto* output=std::getenv("RAIDLINE_DECORATIVE_SMOKE_FRAMES");
    std::vector<double> paintMilliseconds;
    for (const int wind : {0,15}) {
        PlayerDecorativeSmoke tip, breath, ring;
        tip.setTipEnabled(true);
        constexpr std::array sample{20,60,112,114,134,144,174,214,234,250,270,300,320,356,400,500};
        for (int k=0;k<=520;++k) {
            if (k==114) {
                breath.exhale(reference.mouth);
                ring.blowRing(reference.mouth);
            }
            if (k==240) tip.setTipEnabled(false);
            for (auto* effect : {&tip,&breath,&ring}) effect->advance(tick,static_cast<float>(wind),reference);
            if (std::ranges::find(sample,k)==sample.end()) continue;
            const std::array names{"tip","exhale","ring"};
            const std::array effects{&tip,&breath,&ring};
            for (std::size_t i=0;i<effects.size();++i) {
                if (i && k<114) continue;
                const auto start=Clock::now();
                const auto pixels=paint(*effects[i]);
                paintMilliseconds.push_back(std::chrono::duration<double,std::milli>(Clock::now()-start).count());
                if (i==0 && k==250) EXPECT_GT(coverage(pixels),30);
                if (i==1 && k==174) EXPECT_GT(coverage(pixels),80);
                if (i==2 && k==144) EXPECT_GT(coverage(pixels),35);
                if (k==500 && i!=0) EXPECT_EQ(coverage(pixels),0);
                if (output) {
                    const auto path=std::filesystem::path(output)/
                        (std::string(names[i])+"-"+std::to_string(wind)+"-"+std::to_string(k)+".png");
                    ASSERT_TRUE(IMG_SavePNG(frame.get(),path.string().c_str())) << SDL_GetError();
                }
            }
        }
        EXPECT_EQ(coverage(paint(tip)),0);
    }
    std::ranges::sort(paintMilliseconds);
    RecordProperty("software_paint_p95_ms",paintMilliseconds[paintMilliseconds.size()*95/100]);
}

TEST_F(DecorationSmokeTest, MissingMouthDoesNotReplayButAValidPausedEventStartsOnResume)
{
    PlayerDecorativeSmoke smoke;
    smoke.exhale(std::nullopt);
    smoke.blowRing(std::nullopt);
    for (int i=0;i<40;++i) smoke.advance(tick,0,reference);
    EXPECT_EQ(coverage(paint(smoke)),0);

    smoke.exhale(reference.mouth);
    smoke.blowRing(reference.mouth);
    smoke.advance(0,0,{});
    EXPECT_EQ(coverage(paint(smoke)),0);
    for (int i=0;i<24;++i) smoke.advance(tick,0,reference);
    const auto live=paint(smoke);
    EXPECT_GT(coverage(live),50);
    smoke.advance(0,15,reference);
    EXPECT_EQ(paint(smoke),live);

    smoke.clear();
    smoke.exhale(reference.mouth);
    smoke.blowRing(reference.mouth);
    smoke.advance(tick*.25F,0,{});
    for (int i=0;i<40;++i) smoke.advance(tick,0,reference);
    EXPECT_EQ(coverage(paint(smoke)),0);
}

TEST_F(DecorationSmokeTest, TipBreaksContinuityAcrossMissingOrJumpedSockets)
{
    for (const bool missing : {false,true}) {
        PlayerDecorativeSmoke smoke;
        smoke.setTipEnabled(true);
        const DecorativeSmokeSockets before{{DecorativeSmokeSocket{{30,115},0,0}},{}};
        const int nextX=missing ? 57 : 158;
        const DecorativeSmokeSockets after{{DecorativeSmokeSocket{{static_cast<float>(nextX),115},0,0}},{}};
        for (int i=0;i<25;++i) smoke.advance(tick,0,before);
        if (missing) smoke.advance(tick*.5F,0,{});
        for (int i=0;i<11;++i) smoke.advance(tick,0,after);
        const auto pixels=paint(smoke);
        EXPECT_GT(stripe(pixels,18,37),10);
        EXPECT_GT(stripe(pixels,nextX-6,nextX+6),3);
        EXPECT_EQ(stripe(pixels,40,nextX-7),0);
    }
}

TEST_F(DecorationSmokeTest, ClosedDoorDoesNotStoreBreathOrRingOnTheOtherSide)
{
    const std::array blockers{BallisticBlocker{1,{{96,0},{8,144}}}};
    const auto door=RaidSpaceBlockerIndex::build({192,144},blockers);
    ASSERT_TRUE(door);
    const DecorativeSmokeSockets sockets{{},{DecorativeSmokeSocket{{74,100},0,0}}};
    for (const bool ring : {false,true}) {
        PlayerDecorativeSmoke blocked, open;
        for (auto* smoke : {&blocked,&open}) {
            if (ring) smoke->blowRing(sockets.mouth);
            else smoke->exhale(sockets.mouth);
        }
        for(int i=0;i<75;++i) {
            blocked.advance(tick,48,sockets,&*door);
            open.advance(tick,48,sockets);
        }
        EXPECT_GT(stripe(paint(open),120,191),25);
        const auto sealed=paint(blocked,&*door);
        EXPECT_GT(stripe(sealed,58,96),20);
        EXPECT_EQ(stripe(sealed,96,191),0);
        EXPECT_EQ(stripe(paint(blocked),136,191),0);
        blocked.clear();
        EXPECT_EQ(coverage(paint(blocked)),0);
    }
}
} // namespace
