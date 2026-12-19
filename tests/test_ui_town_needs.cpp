#include "ui_town_needs.h"
#include "ui_pixel_font.h"
#include "ui_text_renderer.h"
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <filesystem>
#include <limits>
#include <memory>
#include <vector>

namespace {
using UI=UiTownNeeds;
using Kind=UI::Kind;
using Row=UI::Row;
constexpr SDL_FPoint first{404,264}, all{608,176}, reserve{470,176}, save{780,484};
struct NeedsTest : testing::Test {
    UI view;
    std::vector<Row> rows{{"a","罐头",1,0,4,2},{"b","饮用水",0,3,1,2},{"c","布料",0,0,0,0}};
    UI::Action mouse(Uint32 type,std::optional<SDL_FPoint> point,Uint8 button=SDL_BUTTON_LEFT) {
        SDL_Event e{};
        e.type=type;
        e.button.button=button;
        return view.handle(e,rows,point);
    }
    UI::Action click(SDL_FPoint p) {
        EXPECT_EQ(mouse(SDL_EVENT_MOUSE_BUTTON_DOWN,p).kind,Kind::None);
        return mouse(SDL_EVENT_MOUSE_BUTTON_UP,p);
    }
    UI::Action key(SDL_Keycode code,bool repeat=false) {
        SDL_Event e{};
        e.type=SDL_EVENT_KEY_DOWN;
        e.key.key=code;
        e.key.repeat=repeat;
        return view.handle(e,rows,{});
    }
    void wheel(float dy,bool flipped=false,std::optional<SDL_FPoint> pos=first) {
        SDL_Event e{};
        e.type=SDL_EVENT_MOUSE_WHEEL;
        e.wheel.y=dy;
        if(flipped) e.wheel.direction=SDL_MOUSEWHEEL_FLIPPED;
        EXPECT_EQ(view.handle(e,rows,pos).kind,Kind::None);
    }
};

TEST_F(NeedsTest, DemandAndReserveShareStockWithoutInventingFutureNeeds) {
    EXPECT_EQ(UI::missing(rows[0]),3);
    EXPECT_EQ(UI::missing(rows[1]),0);
    EXPECT_EQ(UI::missing(rows[2]),0);
    rows[0].carried=3;
    EXPECT_EQ(UI::missing(rows[0]),0);
    click(first);
    EXPECT_FALSE(view.editing());
    rows[0].carried=2;
    click(first);
    EXPECT_TRUE(view.editing());
    rows[0].carried=0;
    rows[0].base=4;
    EXPECT_EQ(UI::missing(rows[0]),0);
    const int m=std::numeric_limits<int>::max();
    EXPECT_EQ(UI::missing({"","",m,m,m,m}),0);
    EXPECT_EQ(UI::missing({"","",-1,-4,1,4}),4);
}

TEST_F(NeedsTest, EditAllByStableIdEvenWhenRowOrderChanges) {
    click(all);
    ASSERT_EQ(view.filter(),UI::Filter::All);
    click({400,344});
    ASSERT_TRUE(view.editing());
    key(SDLK_2);
    key(SDLK_KP_0);
    key(SDLK_BACKSPACE);
    click({820,350});
    std::swap(rows[0],rows[2]);
    auto a=click(save);
    EXPECT_EQ(a.kind,Kind::Set);
    EXPECT_EQ(a.id,"c");
    EXPECT_EQ(a.target,3);
    EXPECT_EQ(rows.front().reserve,0);
    EXPECT_FALSE(view.editing());
    EXPECT_EQ(mouse(SDL_EVENT_MOUSE_BUTTON_UP,save).kind,Kind::None);
}

TEST_F(NeedsTest, ClearOnlyManualReserveAndKeepDemand) {
    click(reserve);
    ASSERT_EQ(view.filter(),UI::Filter::Reserve);
    click(first);
    auto a=click({472,482});
    ASSERT_EQ(a.kind,Kind::Clear);
    EXPECT_EQ(a.id,"a");
    EXPECT_EQ(a.target,0);
    rows.front().reserve=0;
    EXPECT_EQ(UI::missing(rows.front()),3);
    click(first);
    EXPECT_EQ(click({472,482}).id,"b");
    click(all);
    click(first);
    EXPECT_EQ(click({472,482}).kind,Kind::None);
    EXPECT_TRUE(view.editing());
}

TEST_F(NeedsTest, ReorderingWhileHeldLossOfFocusAndOutsideReleaseAreSafe) {
    click(all);
    mouse(SDL_EVENT_MOUSE_BUTTON_DOWN,first);
    std::swap(rows[0],rows[2]);
    mouse(SDL_EVENT_MOUSE_BUTTON_UP,first);
    EXPECT_FALSE(view.editing());
    mouse(SDL_EVENT_MOUSE_BUTTON_DOWN,first);
    SDL_Event lost{};
    lost.type=SDL_EVENT_WINDOW_FOCUS_LOST;
    EXPECT_EQ(view.handle(lost,rows,{}).kind,Kind::None);
    mouse(SDL_EVENT_MOUSE_BUTTON_UP,first);
    EXPECT_FALSE(view.editing());
    mouse(SDL_EVENT_MOUSE_BUTTON_DOWN,first);
    mouse(SDL_EVENT_MOUSE_BUTTON_UP,{});
    EXPECT_FALSE(view.editing());
    click({1024,264});
    EXPECT_FALSE(view.editing());
}

TEST_F(NeedsTest, DoNotOverwriteConcurrentChangesOrSubmitRemovedRows) {
    click(first);
    key(SDLK_5);
    mouse(SDL_EVENT_MOUSE_BUTTON_DOWN,save);
    rows[0].reserve=7;
    EXPECT_EQ(mouse(SDL_EVENT_MOUSE_BUTTON_UP,save).kind,Kind::None);
    EXPECT_FALSE(view.editing());
    click(first);
    rows.clear();
    EXPECT_EQ(key(SDLK_RETURN).kind,Kind::None);
    EXPECT_FALSE(view.editing());
    EXPECT_EQ(view.offset(),0);
}

TEST_F(NeedsTest, CancelModalWithoutPropagatingToInventory) {
    click(first);
    key(SDLK_5);
    EXPECT_EQ(key(SDLK_N,true).kind,Kind::None);
    EXPECT_TRUE(view.editing());
    click({994,110});
    EXPECT_TRUE(view.editing());
    EXPECT_EQ(key(SDLK_ESCAPE).kind,Kind::None);
    EXPECT_FALSE(view.editing());
    click(first);
    mouse(SDL_EVENT_MOUSE_BUTTON_DOWN,first,SDL_BUTTON_RIGHT);
    EXPECT_FALSE(view.editing());
    click(first);
    click({660,480});
    EXPECT_FALSE(view.editing());
    EXPECT_EQ(key(SDLK_ESCAPE).kind,Kind::Close);
    EXPECT_EQ(key(SDLK_N).kind,Kind::Close);
    EXPECT_EQ(click({1000,112}).kind,Kind::Close);
    EXPECT_EQ(rows[0].reserve,2);
}

TEST_F(NeedsTest, FilterAndFractionalWheelClampAndReset) {
    for(int i=0;i<27;++i)rows.push_back({"extra."+std::to_string(i),"配件"});
    click(all);
    wheel(-1,false,{});
    wheel(-1,false,SDL_FPoint{0,0});
    wheel(-.5f);
    EXPECT_EQ(view.offset(),0);
    wheel(-.5f);
    EXPECT_EQ(view.offset(),1);
    wheel(-1,true);
    EXPECT_EQ(view.offset(),0);
    click({1000,610});
    EXPECT_EQ(view.offset(),8);
    click({940,610});
    EXPECT_EQ(view.offset(),0);
    wheel(-500);
    EXPECT_EQ(view.offset(),22);
    click(first);
    wheel(1);
    EXPECT_EQ(view.offset(),22);
    key(SDLK_ESCAPE);
    rows.resize(2);
    wheel(-1);
    EXPECT_EQ(view.offset(),0);
    view.open();
    EXPECT_EQ(view.filter(),UI::Filter::Missing);
    key(SDLK_LEFT);
    EXPECT_EQ(view.filter(),UI::Filter::All);
    key(SDLK_TAB);
    EXPECT_EQ(view.filter(),UI::Filter::Missing);
}

TEST_F(NeedsTest, KeyboardReachesFinalRowAndDoesNotRepeatSubmit) {
    for(int i=0;i<15;++i)rows.push_back({"extra."+std::to_string(i),"配件"});
    key(SDLK_LEFT);
    key(SDLK_END);
    EXPECT_EQ(view.offset(),10);
    key(SDLK_RETURN);
    ASSERT_TRUE(view.editing());
    key(SDLK_4);
    key(SDLK_KP_1);
    EXPECT_EQ(key(SDLK_RETURN,true).kind,Kind::None);
    auto a=key(SDLK_KP_ENTER);
    EXPECT_EQ(a.id,"extra.14");
    EXPECT_EQ(a.target,41);
    EXPECT_EQ(a.kind,Kind::Set);
    key(SDLK_HOME);
    EXPECT_EQ(view.offset(),0);
}

TEST_F(NeedsTest, InvalidZeroAndLargeDigitsDoNotWrapOrClear) {
    click(first);
    key(SDLK_0);
    EXPECT_EQ(key(SDLK_RETURN).kind,Kind::None);
    ASSERT_TRUE(view.editing());
    for(int i=0;i<20;++i)key(SDLK_9);
    EXPECT_EQ(key(SDLK_RETURN).kind,Kind::None);
    EXPECT_EQ(click(save).kind,Kind::None);
    ASSERT_TRUE(view.editing());
    key(SDLK_BACKSPACE);
    key(SDLK_PLUS);
    auto a=key(SDLK_RETURN);
    EXPECT_EQ(a.kind,Kind::Set);
    EXPECT_EQ(a.target,9999);
    EXPECT_EQ(rows[0].reserve,2);
}

TEST_F(NeedsTest, KeyboardAndMouseEditTheHighlightedItem) {
    click(all);
    SDL_Event enter{};
    enter.type=SDL_EVENT_KEY_DOWN;
    enter.key.key=SDLK_RETURN;
    const SDL_FPoint second{410,304};
    EXPECT_EQ(view.handle(enter,rows,second).kind,Kind::None);
    key(SDLK_5);
    EXPECT_EQ(key(SDLK_RETURN).id,"b");
    key(SDLK_END);
    EXPECT_EQ(view.handle(enter,rows,second).kind,Kind::None);
    key(SDLK_5);
    EXPECT_EQ(key(SDLK_RETURN).id,"c");
    SDL_Event move{};
    move.type=SDL_EVENT_MOUSE_MOTION;
    EXPECT_EQ(view.handle(move,rows,second).kind,Kind::None);
    EXPECT_EQ(view.handle(enter,rows,second).kind,Kind::None);
    key(SDLK_5);
    EXPECT_EQ(key(SDLK_RETURN).id,"b");
    key(SDLK_RETURN);
    key(SDLK_5);
    EXPECT_EQ(key(SDLK_RETURN).id,"a");
}

TEST_F(NeedsTest, ReserveCapDoesNotRestrictProjectedDemand) {
    rows[0].required=25000;
    rows[0].reserve=0;
    EXPECT_EQ(UI::missing(rows[0]),24999);
    click(first);
    EXPECT_EQ(click(save).target,9999);
    click(first);
    key(SDLK_1);
    for(int i=0;i<4;++i)key(SDLK_0);
    EXPECT_EQ(click(save).kind,Kind::None);
    click({660,350});
    key(SDLK_8);
    EXPECT_EQ(click(save).target,8);
}

TEST_F(NeedsTest, ProjectedPointerAndDrawingShareCanvasAndPreserveState) {
    const auto assets=std::filesystem::path(__FILE__).parent_path().parent_path()/"assets";
    for(auto [w,h]:std::array<std::pair<int,int>,4>{{{960,540},{1280,720},{1366,768},{1920,1080}}}){
        SCOPED_TRACE(w);
        std::unique_ptr<SDL_Surface,decltype(&SDL_DestroySurface)> s(
            SDL_CreateSurface(w,h,SDL_PIXELFORMAT_RGBA32),SDL_DestroySurface);
        ASSERT_TRUE(s);
        std::unique_ptr<SDL_Renderer,decltype(&SDL_DestroyRenderer)> r(
            SDL_CreateSoftwareRenderer(s.get()),SDL_DestroyRenderer);
        ASSERT_TRUE(r);
        UiTextRenderer type;
        ASSERT_TRUE(type.initialize(r.get()));
        ASSERT_TRUE(type.loadPixelFont(assets/UiPixelFont::asset));
        const auto vp=UiViewport::fromWindow(w,h);
        SDL_SetRenderScale(r.get(),vp.scale,vp.scale);
        SDL_SetRenderDrawColor(r.get(),30,39,35,255);
        SDL_RenderClear(r.get());
        SDL_SetRenderDrawBlendMode(r.get(),SDL_BLENDMODE_NONE);
        const SDL_Rect clip{2,2,1276,716};
        SDL_SetRenderClipRect(r.get(),&clip);
        for(auto lang:{UiLanguage::SimplifiedChinese,UiLanguage::English}){
            type.setLanguage(lang);
            type.setPixelStyle(false);
            view.open();
            view.draw(r.get(),type,rows,{});
            const Vec2 pos=vp.toLogical(vp.toWindow({first.x,first.y}));
            click({pos.x,pos.y});
            ASSERT_TRUE(view.editing());
            view.draw(r.get(),type,rows,save);
            EXPECT_FALSE(type.pixelStyle());
            SDL_Rect after{};
            SDL_GetRenderClipRect(r.get(),&after);
            EXPECT_TRUE(SDL_RectsEqual(&after,&clip));
            SDL_BlendMode blend{};
            SDL_GetRenderDrawBlendMode(r.get(),&blend);
            EXPECT_EQ(blend,SDL_BLENDMODE_NONE);
            Uint8 red{},green{},blue{},alpha{};
            SDL_GetRenderDrawColor(r.get(),&red,&green,&blue,&alpha);
            EXPECT_EQ(red,30); EXPECT_EQ(green,39); EXPECT_EQ(blue,35); EXPECT_EQ(alpha,255);
        }
    }
}
} // namespace
