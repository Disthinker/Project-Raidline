#include "explosion_smoke_c.h"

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
constexpr Vec2 kOrigin{133,147};
constexpr int kWidth=416,kHeight=192;

class ExplosionSmokeCTest : public testing::Test {
protected:
    std::unique_ptr<SDL_Surface,decltype(&SDL_DestroySurface)> surface{
        SDL_CreateSurface(kWidth,kHeight,SDL_PIXELFORMAT_RGBA32),SDL_DestroySurface};
    std::unique_ptr<SDL_Renderer,decltype(&SDL_DestroyRenderer)> renderer{
        SDL_CreateSoftwareRenderer(surface.get()),SDL_DestroyRenderer};
    ExplosionSmokeC smoke;
    const std::filesystem::path root=std::filesystem::u8path(SDL_GetBasePath())/"assets/vfx/explosion_smoke_c_v1";

    void SetUp() override
    {
        ASSERT_TRUE(surface && renderer);
        ASSERT_TRUE(smoke.load(root));
    }

    void draw(const ExplosionSmokeC& effect)
    {
        ASSERT_TRUE(SDL_SetRenderDrawColor(renderer.get(),73,73,73,255));
        ASSERT_TRUE(SDL_RenderClear(renderer.get()));
        effect.draw(renderer.get());
        ASSERT_TRUE(SDL_RenderPresent(renderer.get()));
    }
    std::vector<unsigned char> render(const ExplosionSmokeC& effect)
    {
        draw(effect);
        const auto* data=static_cast<const unsigned char*>(surface->pixels);
        return {data,data+surface->pitch*surface->h};
    }
    static int changed(const std::vector<unsigned char>& pixels,int x0,int x1)
    {
        int count=0;
        for (int y=0;y<kHeight;++y) for (int x=x0;x<x1;++x) {
            const auto index=(y*kWidth+x)*4;
            count+=pixels[index]!=73 || pixels[index+1]!=73 || pixels[index+2]!=73;
        }
        return count;
    }
};

TEST_F(ExplosionSmokeCTest, NativePixelsFollowSimulationTimeAtThirtySixtyAndOneTwentyFps)
{
    const auto open=RaidSpaceBlockerIndex::build({450,200},{});
    ASSERT_TRUE(open);
    for (const float wind : {0.F,15.F,48.F}) {
        const auto replay=[&](int fps) {
            ExplosionSmokeC fx;
            EXPECT_TRUE(fx.load(root));
            fx.accept(1,kOrigin,wind,*open);
            for (int i=0;i<fps*3;++i) fx.advance(1.F/fps,*open);
            return render(fx);
        };
        const auto expected=replay(60);
        EXPECT_GT(changed(expected,0,kWidth),50);
        EXPECT_EQ(replay(30),expected);
        EXPECT_EQ(replay(120),expected);
    }
}

TEST_F(ExplosionSmokeCTest, RepeatedReceiptsDoNotRespawnAndClosedDoorsDoNotRevealOldSmoke)
{
    const auto open=RaidSpaceBlockerIndex::build({450,200},{});
    const std::array walls{BallisticBlocker{1,{{158,0},{10,192}}}};
    const auto closed=RaidSpaceBlockerIndex::build({450,200},walls);
    ASSERT_TRUE(open && closed);
    smoke.accept(1,kOrigin,48,*closed);
    smoke.accept(1,kOrigin,48,*closed);
    EXPECT_EQ(smoke.activeCount(),1U);
    smoke.advance(.78F,*closed);
    const auto sealed=render(smoke);
    EXPECT_GT(changed(sealed,0,158),100);
    EXPECT_EQ(changed(sealed,158,kWidth),0);
    smoke.advance(0.F,*open);
    EXPECT_EQ(render(smoke),sealed);
    smoke.advance(.34F,*open);
    EXPECT_EQ(changed(render(smoke),158,kWidth),0);
    smoke.accept((std::uint64_t{1}<<63)|2,kOrigin,48,*open);
    smoke.accept(2,kOrigin,48,*open);
    EXPECT_EQ(smoke.activeCount(),3U);
    smoke.advance(.74F,*open);
    EXPECT_GT(changed(render(smoke),168,kWidth),100);
    smoke.advance(5.F,*open);
    EXPECT_EQ(smoke.activeCount(),0U);
    smoke.accept(2,kOrigin,48,*open);
    EXPECT_EQ(smoke.activeCount(),0U);
    smoke.clear();
    smoke.accept(1,kOrigin,0,*open);
    EXPECT_EQ(smoke.activeCount(),1U);
}

TEST_F(ExplosionSmokeCTest, DrawsApprovedTimelineAndKeepsTheStrongWindTailInsideTheFrame)
{
    const auto open=RaidSpaceBlockerIndex::build({450,200},{});
    ASSERT_TRUE(open);
    const auto* output=std::getenv("RAIDLINE_EXPLOSION_C_FRAMES");
    using Clock=std::chrono::steady_clock;
    std::vector<double> timings;
    for (const int wind : {0,15,48}) {
        smoke.clear();
        smoke.accept(12,kOrigin,static_cast<float>(wind),*open);
        for (int k=0;k<=305;++k) {
            if (k>0) smoke.advance(1.F/60,*open);
            if (output || k==0 || k==42 || k==180 || (wind==48 && k==200)) {
                const auto start=Clock::now();
                draw(smoke);
                timings.push_back(std::chrono::duration<double,std::milli>(Clock::now()-start).count());
                if (k==0 || k==42 || k==180) EXPECT_GT(changed(render(smoke),0,kWidth),100);
                if (wind==48 && k==200) EXPECT_EQ(changed(render(smoke),kWidth-1,kWidth),0);
                if (output) {
                    const auto path=std::filesystem::path(output)/(std::to_string(wind)+"-"+std::to_string(k)+".png");
                    ASSERT_TRUE(IMG_SavePNG(surface.get(),path.string().c_str()));
                }
            }
        }
        EXPECT_EQ(smoke.activeCount(),0U);
    }
    std::ranges::sort(timings);
    RecordProperty("explosion_c_software_draw_p95_ms",timings[timings.size()*95/100]);
}
} // namespace
