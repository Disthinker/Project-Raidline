#include "smoke_screen_vfx.h"
#include "raid_space_spatial_index.h"

#include <SDL3/SDL.h>
#include <gtest/gtest.h>
#include <array>
#include <cstdint>
#include <memory>
#include <vector>

namespace {
constexpr int width=296, height=200;
constexpr std::array<Vec2,3> sources{{{73,74},{81,130},{130,101}}};
constexpr Rect full{{0,0},{width,height}};

class SmokeScreenVfxTest : public testing::Test {
protected:
    std::unique_ptr<SDL_Surface,decltype(&SDL_DestroySurface)> surface{
        SDL_CreateSurface(width,height,SDL_PIXELFORMAT_RGBA32),SDL_DestroySurface};
    std::unique_ptr<SDL_Renderer,decltype(&SDL_DestroyRenderer)> renderer{
        SDL_CreateSoftwareRenderer(surface.get()),SDL_DestroyRenderer};
    SmokeScreenVfx smoke;
    std::vector<std::uint8_t> frame(Rect bounds=full) {
        SDL_SetRenderDrawColor(renderer.get(),28,30,32,255);
        SDL_RenderClear(renderer.get());
        smoke.draw(renderer.get(),bounds);
        SDL_RenderPresent(renderer.get());
        const auto* data=static_cast<const std::uint8_t*>(surface->pixels);
        return {data,data+surface->h*surface->pitch};
    }
    int coverage(const std::vector<std::uint8_t>& pixels,int left,int top,int right,int bottom) const {
        int count=0;
        for(int y=top;y<bottom;++y) for(int x=left;x<right;++x)
            count+=pixels[y*surface->pitch+x*4]>35;
        return count;
    }
    void SetUp() override {ASSERT_TRUE(surface && renderer);}
};

TEST_F(SmokeScreenVfxTest, PersistentFieldFusesReactsToDoorAndDispersesAfterSupplyStops) {
    const std::array shut{BallisticBlocker{1,{{162,0},{10,height}}}};
    const std::array gap{BallisticBlocker{1,{{162,0},{10,82}}},BallisticBlocker{2,{{162,122},{10,78}}}};
    const auto closed=RaidSpaceBlockerIndex::build({width,height},shut);
    const auto open=RaidSpaceBlockerIndex::build({width,height},gap);
    ASSERT_TRUE(closed && open);
    smoke.advance(4.6F,sources,15,*closed);
    const auto before=frame();
    EXPECT_EQ(coverage(before,162,0,width,height),0);
    EXPECT_GT(coverage(before,78,96,128,110),430);
    smoke.advance(1.F/60,sources,15,*open);
    EXPECT_EQ(coverage(frame(),186,82,width,122),0);
    smoke.advance(2.8F,sources,15,*open);
    const auto after=frame();
    EXPECT_GT(coverage(after,172,72,230,135),110);
    EXPECT_EQ(coverage(after,162,0,172,82),0);
    smoke.advance(.65F,sources,15,*closed);
    const auto separated=frame();
    EXPECT_GT(coverage(separated,172,72,230,135),50);
    EXPECT_EQ(coverage(separated,162,0,172,height),0);
    smoke.advance(2.F,sources,15,*open);
    smoke.advance(.4F,{},15,*open);
    EXPECT_GT(coverage(frame(),62,60,226,145),800);
    smoke.advance(18.F,{},15,*open);
    EXPECT_EQ(coverage(frame(),0,0,width,height),0);
}

TEST_F(SmokeScreenVfxTest, FixedStepIsSharedByFrameRatesRenderPassesAndPause) {
    const auto open=RaidSpaceBlockerIndex::build({width,height},{});
    ASSERT_TRUE(open);
    std::vector<std::uint8_t> reference;
    for(const int fps:{60,30,120}) {
        smoke.clear();
        EXPECT_FALSE(smoke.active());
        for(int i=0;i<fps;++i) smoke.advance(1.F/fps,sources,15,*open);
        const auto regular=frame();
        EXPECT_GT(coverage(regular,20,30,210,170),250);
        smoke.advance(0.F,{},48,*open);
        EXPECT_EQ(regular,frame());
        const auto culled=frame({{0,0},{10,10}});
        EXPECT_EQ(coverage(culled,64,64,width,height),0);
        if(reference.empty()) reference=regular;
        else EXPECT_EQ(reference,regular);
    }
    smoke.clear();
    EXPECT_EQ(coverage(frame(),0,0,width,height),0);
}
}

