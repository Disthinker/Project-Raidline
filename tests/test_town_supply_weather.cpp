#include "town_supply_weather.h"
#include "world_clock.h"

#include <SDL3/SDL.h>
#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <vector>

TEST(TownSupplyWeatherTest, AuthoredContactsAdvanceOnceAtBothTickRates)
{
    TownSupplyWeather normal,fast;
    constexpr std::array cues{165,240,390,530,600,810};
    constexpr std::array knocks{false,true,true,false,true,true};
    std::size_t next{};
    for (int k=1;k<=1080;++k) {
        const auto a=normal.advance(1.F/60,kInitialWorldMinute,true);
        ASSERT_EQ(fast.advance(1.F/120,kInitialWorldMinute,true).id,0U);
        const auto b=fast.advance(1.F/120,kInitialWorldMinute,true);
        ASSERT_EQ(a.id,b.id);
        ASSERT_EQ(normal.frame(),fast.frame());
        ASSERT_EQ(normal.frame(),k<1080 ? k : -1);
        ASSERT_EQ(normal.rain(),fast.rain());
        if (k<=480) ASSERT_EQ(normal.rain(),0.F);
        if (k>=600) ASSERT_GT(normal.rain(),0.F);
        if (next==cues.size() || k!=cues[next]) {
            ASSERT_EQ(a.id,0U);
            continue;
        }
        EXPECT_EQ(a.id,static_cast<std::uint64_t>(k));
        EXPECT_EQ(a.knock,knocks[next]);
        EXPECT_EQ(a.growl,!knocks[next]);
        EXPECT_EQ(normal.advance(0,kInitialWorldMinute,true).id,0U);
        EXPECT_EQ(normal.frame(),k);
        ++next;
    }
    EXPECT_EQ(next,cues.size());
}

TEST(TownSupplyWeatherTest, NoEntryReplayNoMissedCueCatchupAndNoFixedMinuteLoop)
{
    TownSupplyWeather weather,control;
    std::vector<int> starts,showers;
    int previous=-1;
    float wet{};
    for (int sec=1;sec<=360;++sec) {
        const bool hall=sec>4 && (sec%9)!=0;
        const auto a=weather.advance(1.F,kInitialWorldMinute+sec-1,hall);
        const auto b=control.advance(1.F,kInitialWorldMinute+sec-1,true);
        ASSERT_EQ(a.id,hall ? b.id:0U);
        ASSERT_EQ(weather.frame(),control.frame());
        ASSERT_EQ(weather.rain(),control.rain());
        if (sec==5) {EXPECT_FALSE(a.knock);EXPECT_EQ(weather.frame(),300);}
        if (sec==38) EXPECT_EQ(weather.rain(),0.F);
        if (previous<0 && weather.frame()>=0) starts.push_back(sec);
        if (!wet && weather.rain()>0.F) showers.push_back(sec);
        previous=weather.frame();
        wet=weather.rain();
    }
    ASSERT_GE(starts.size(),4U);
    ASSERT_GE(showers.size(),3U);
    EXPECT_GE(starts[1]-starts[0],29);
    EXPECT_TRUE(showers[1]-showers[0]!=60 || showers[2]-showers[1]!=60);
    EXPECT_EQ(weather.advance(120.F,kInitialWorldMinute+600,true).id,0U);
    weather.clear();
    EXPECT_EQ(weather.frame(),-1);
    EXPECT_EQ(weather.rain(),0.F);
}

TEST(TownSupplyWeatherTest, NativeHallScopeAndStreetShareOneClockWithoutPaintingHoleOrMullion)
{
    const auto *directory=SDL_getenv("RAIDLINE_TOWN_SUPPLY_ROOT");
    const auto root = directory && *directory ? std::filesystem::u8path(directory)
        : std::filesystem::path{__FILE__}.parent_path().parent_path() / "assets/maps/town_supply/v1";
    std::unique_ptr<SDL_Surface,decltype(&SDL_DestroySurface)> canvas{
        SDL_CreateSurface(668,546,SDL_PIXELFORMAT_RGBA32),SDL_DestroySurface};
    ASSERT_TRUE(canvas);
    std::unique_ptr<SDL_Renderer,decltype(&SDL_DestroyRenderer)> graphics{
        SDL_CreateSoftwareRenderer(canvas.get()),SDL_DestroyRenderer};
    auto *renderer=graphics.get();
    ASSERT_TRUE(renderer);
    TownSupplyWeather weather;
    ASSERT_TRUE(weather.load(renderer,root)) << SDL_GetError();
    using Frame=std::vector<std::uint8_t>;
    const auto capture=[&](bool street=false) {
        SDL_SetRenderDrawColor(renderer,0,0,0,255);
        SDL_RenderClear(renderer);
        if (street) weather.drawStreet(renderer,{334,273});
        else weather.drawIndoor(renderer);
        SDL_RenderPresent(renderer);
        const auto *p=static_cast<const std::uint8_t *>(canvas->pixels);
        return Frame(p,p+canvas->h*canvas->pitch);
    };
    const auto red=[&](const Frame &image,int x,int y) {
        return image[2*y*canvas->pitch+2*x*4];
    };
    const auto empty=capture();
    for (int i=0;i<3;++i) weather.advance(1.F,kInitialWorldMinute,true);
    EXPECT_TRUE(weather.advance(1.F,kInitialWorldMinute,true).knock);
    const auto impact=capture();
    EXPECT_GT(red(impact,303,106),115);
    EXPECT_EQ(red(impact,282,106),0);
    EXPECT_EQ(red(impact,234,106),0);
    EXPECT_TRUE(capture()==impact);
    EXPECT_TRUE(capture(true)==empty);
    EXPECT_EQ(weather.frame(),240);
    const SDL_Rect clip{590,182,30,50};
    ASSERT_TRUE(SDL_SetRenderClipRect(renderer,&clip));
    const auto scope=capture();
    EXPECT_EQ(red(scope,303,106),red(impact,303,106));
    EXPECT_EQ(red(scope,290,106),0);
    ASSERT_TRUE(SDL_SetRenderClipRect(renderer,nullptr));
    for (int i=0;i<6;++i) weather.advance(1.F,kInitialWorldMinute,true);
    const auto rain=capture();
    EXPECT_EQ(red(rain,193,106),0);
    EXPECT_EQ(red(rain,282,106),0);
    EXPECT_GT(red(rain,225,105),0);
    EXPECT_FALSE(capture(true)==empty);
    EXPECT_EQ(weather.advance(0.F,kInitialWorldMinute,true).id,0U);
    EXPECT_TRUE(capture()==rain);
    weather.advance(1.F/60,kInitialWorldMinute,false);
    EXPECT_TRUE(capture()==empty);
    weather.advance(1.F/60,kInitialWorldMinute,true);
    EXPECT_EQ(weather.frame(),602);
    weather.advance(1.F/60,kInitialWorldMinute+59*kWorldMinutesPerDay,true);
    const auto aged=capture();
    EXPECT_GT(red(aged,225,105),40);
    EXPECT_EQ(red(aged,193,106),0);
    EXPECT_EQ(red(aged,282,106),0);
}

TEST(TownSupplyWeatherTest, StormRunoffDryEdgesAndReturningDustMatchFreshWorldClockSamples)
{
    const auto *directory=SDL_getenv("RAIDLINE_TOWN_SUPPLY_ROOT");
    const auto root=directory && *directory ? std::filesystem::u8path(directory)
        : std::filesystem::path{__FILE__}.parent_path().parent_path() / "assets/maps/town_supply/v1";
    std::unique_ptr<SDL_Surface,decltype(&SDL_DestroySurface)> canvas{
        SDL_CreateSurface(668,546,SDL_PIXELFORMAT_RGBA32),SDL_DestroySurface};
    ASSERT_TRUE(canvas);
    std::unique_ptr<SDL_Renderer,decltype(&SDL_DestroyRenderer)> graphics{
        SDL_CreateSoftwareRenderer(canvas.get()),SDL_DestroyRenderer};
    auto *renderer=graphics.get();
    ASSERT_TRUE(renderer);
    TownSupplyWeather live,restored;
    ASSERT_TRUE(live.load(renderer,root));
    ASSERT_TRUE(restored.load(renderer,root));
    const auto capture=[&](const TownSupplyWeather &weather) {
        SDL_SetRenderDrawColor(renderer,0,0,0,255);
        SDL_RenderClear(renderer);
        weather.drawIndoor(renderer);
        SDL_RenderPresent(renderer);
        const auto *p=static_cast<const Uint8 *>(canvas->pixels);
        return std::vector<Uint8>(p,p+canvas->h*canvas->pitch);
    };
    constexpr auto morning=kInitialWorldMinute+59*kWorldMinutesPerDay;
    // Day 60's first shower starts at 08:36, dries at 08:57 and the next
    // begins at 10:02. Walk away during the rain and return after the runoff.
    float clear{},washed{};
    for (int k=1;k<=117;++k) {
        live.advance(1.F,morning+k-1,k<49 || k>=67);
        if (k!=35 && k!=47 && k!=67 && k!=117) continue;
        SCOPED_TRACE(k);
        restored.advance(1.F,morning+k-1,true);
        const auto frame=capture(live);
        EXPECT_TRUE(capture(restored)==frame);
        EXPECT_FLOAT_EQ(live.rain(),restored.rain());
        for (int i : {0,1}) {
            EXPECT_FLOAT_EQ(live.glassTransmission(i),restored.glassTransmission(i));
            EXPECT_GT(live.glassTransmission(i),0.F);
            EXPECT_LT(live.glassTransmission(i),1.F);
        }
        const auto left=live.glassTransmission(0);
        if (k==35) clear=left;
        if (k==47) EXPECT_GT(live.rain(),0.F);
        if (k==67) {
            EXPECT_FLOAT_EQ(live.rain(),0.F);
            EXPECT_GT(left,clear);
            washed=left;
        }
        if (k==117) {
            EXPECT_FLOAT_EQ(live.rain(),0.F);
            EXPECT_LT(left,washed);
        }
        EXPECT_EQ(live.advance(0.F,morning+k,true).id,0U);
        EXPECT_TRUE(capture(live)==frame);
        for (auto [x,y] : std::array<std::pair<int,int>,3>{{{193,106},{206,113},{282,103}}})
            EXPECT_EQ(frame[y*2*canvas->pitch+x*8],0);
    }
    live.advance(1.F,kInitialWorldMinute,true);
    EXPECT_FLOAT_EQ(live.glassTransmission(0),1.F);
    EXPECT_FLOAT_EQ(live.glassTransmission(1),1.F);
}
