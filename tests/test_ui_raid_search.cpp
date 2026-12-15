#include "ui_raid_search.h"

#include "test_software_render_target.h"
#include "ui_field_canvas.h"
#include "ui_pixel_font.h"
#include "ui_text_renderer.h"
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <vector>

namespace {
using namespace ui_raid_search;
constexpr SDL_FRect view{0,0,640,420};
constexpr Row box{{14,Action::Search},{265,200,64,44},"储物箱"};
constexpr Row key{{7,Action::Unlock},{360,210,68,54},"封存器材箱"};
constexpr Row pick{{7,Action::Pick},key.bounds,key.name};
constexpr Row bag{{31,Action::Search},{287,276,62,32},"遗物袋",true};
constexpr std::array rows{box,key,pick,bag};

TEST(RaidSearchFocus, StableIdentityWrapAndTargetLoss) {
    EXPECT_FALSE(ui_raid_search::select({},box.choice));
    EXPECT_EQ(ui_raid_search::select(rows),box.choice);
    EXPECT_EQ(ui_raid_search::select(rows,box.choice,-1),bag.choice);
    EXPECT_EQ(ui_raid_search::select(rows,bag.choice,5),box.choice);
    EXPECT_EQ(ui_raid_search::select(rows,key.choice,1),pick.choice);
    constexpr std::array moved{bag,box,key,pick};
    EXPECT_EQ(ui_raid_search::select(moved,pick.choice),pick.choice);
    constexpr std::array fewer{box,bag};
    EXPECT_EQ(ui_raid_search::select(fewer,pick.choice),box.choice);
}

class RaidSearchPaint : public ::testing::Test {
protected:
    SDL_Surface* screen{};
    SDL_Renderer* r{};
    UiTextRenderer text;
    const std::filesystem::path assets=std::filesystem::path(__FILE__).parent_path().parent_path()/"assets";
    static constexpr Uint32 bg = 0x463624;
    void clear() {
        SDL_SetRenderDrawColor(r,0x46,0x36,0x24,255);
        SDL_RenderClear(r);
    }
    void SetUp() override {
        ASSERT_TRUE(raidline::test::createSoftwareRenderTarget(screen,r,1280,720));
        ASSERT_TRUE(text.initialize(r));
        ASSERT_TRUE(text.loadPixelFont(assets/UiPixelFont::asset));
        text.setLanguage(UiLanguage::SimplifiedChinese);
        clear();
    }
    void TearDown() override {
        text.shutdown();
        raidline::test::destroySoftwareRenderTarget(screen,r);
    }
    std::vector<Uint32> region(int x,int y,int w,int h) {
        SDL_FlushRenderer(r);
        std::vector<Uint32> out;
        out.reserve(w*h);
        for (int j=y;j<y+h;++j) {
            const auto* p=static_cast<const Uint8*>(screen->pixels)+screen->pitch*j+4*x;
            for (int i=0;i<w;++i,p+=4)
                out.push_back((Uint32(p[0])<<16)|(Uint32(p[1])<<8)|p[2]);
        }
        return out;
    }
    int count(Uint32 color, int x=0, int y=0, int w=640, int h=420) {
        const auto data=region(x,y,w,h);
        return static_cast<int>(std::count(data.begin(),data.end(),color));
    }
};

TEST_F(RaidSearchPaint, MenuAnchorsAndFocusDoNotMoveWithWheel) {
    const auto base=layout(text,rows,box.choice,view);
    ASSERT_EQ(base.count,4);
    EXPECT_TRUE(base.showNames);
    for (const Row& row : rows) {
        const auto m=layout(text,rows,row.choice,view);
        EXPECT_FLOAT_EQ(m.bounds.x,base.bounds.x);
        EXPECT_FLOAT_EQ(m.bounds.y,base.bounds.y);
        EXPECT_LT(m.bounds.y+m.bounds.h,box.bounds.y);
    }
    EXPECT_FALSE(layout(text,std::array{key,pick},pick.choice,view).showNames);
    const auto moved=layout(text,rows,box.choice,view,base.bounds);
    EXPECT_FALSE(SDL_HasRectIntersectionFloat(&moved.bounds,&base.bounds));
    EXPECT_EQ(layout(text,rows,{90,Action::Pick},view).count,0);
    drawWorld(r,text,rows,{90,Action::Pick},view);
    EXPECT_EQ(count(bg),640*420);
}

TEST_F(RaidSearchPaint, LongEnglishListStaysInViewportAndKeepsFocus) {
    text.setLanguage(UiLanguage::English);
    std::array<Row,12> many{};
    for (std::size_t i=0;i<many.size();++i)
        many[i]={{i+1,Action::Pick},{385,71,30,30},"Locked freight crate at the checkpoint",false,true};
    const SDL_FRect small{112,65,310,202};
    const auto m=layout(text,many,many.back().choice,small);
    EXPECT_GT(m.first,0);
    EXPECT_GT(m.count,0);
    EXPECT_EQ(m.first+m.count,12);
    EXPECT_GE(m.bounds.y,many.front().bounds.y+many.front().bounds.h+18);
    EXPECT_GE(m.bounds.x,small.x);
    EXPECT_GE(m.bounds.y,small.y);
    EXPECT_LE(m.bounds.x+m.bounds.w,small.x+small.w);
    EXPECT_LE(m.bounds.y+m.bounds.h,small.y+small.h);
    drawWorld(r,text,many,many.back().choice,small);
    EXPECT_GT(count(0xf3997c),0);
}

TEST_F(RaidSearchPaint, TextOnlyRowsShareColorAndHaveNoStatusBadges) {
    const auto m=layout(text,rows,key.choice,view);
    drawWorld(r,text,rows,key.choice,view);
    const int x=static_cast<int>(m.bounds.x),y=static_cast<int>(m.bounds.y);
    const int cut=static_cast<int>(m.keyWidth+m.actionWidth+18);
    const int w=static_cast<int>(m.bounds.w);
    for (int n=0;n<4;n++) {
        const Uint32 color=n==3?0xb1b1ab:n==1?0xf7d595:0xe8e4db;
        EXPECT_GT(count(color,x,y+29*n,cut,28),0);
        EXPECT_GT(count(color,x+cut,y+29*n,w-cut,28),0);
        EXPECT_EQ(count(bg,x+cut-2,y+29*n,4,28),4*28);
    }
    EXPECT_EQ(count(bg,x+w,y,20,116),20*116);
}

TEST_F(RaidSearchPaint, GroundChevronAndSingleSelectedOutline) {
    drawGroundMark(r,{150,80});
    EXPECT_EQ(count(0xfffefa),112);
    EXPECT_EQ(count(0xfffefa,136,76,28,10),112);
    drawWorld(r,text,rows,pick.choice,view);
    EXPECT_GT(count(0xf5c478,350,200,90,80),0);
    EXPECT_EQ(count(0xf5c478,255,190,80,62),0);
}

TEST_F(RaidSearchPaint, IndependentOfFootprintAndNoItemProgressMeter) {
    std::vector<Uint32> reference;
    for (const auto size : {SDL_FPoint{45,45}, {90,45}, {45,90}, {90,90}}) {
        clear();
        const SDL_FRect b{100,100,size.x,size.y};
        drawUnknown(r,b,view,false,0,false);
        EXPECT_EQ(count(0xfaebc9),0);
        drawUnknown(r,b,view,true,.15f,true);
        const auto stamp=region(100+int(std::round(size.x/2))-10,100+int(std::round(size.y/2))-10,20,20);
        std::vector<Uint32> mask;
        for (auto pixel:stamp) mask.push_back(pixel==0xfaebc9);
        if (reference.empty()) reference=mask;
        EXPECT_EQ(mask,reference);
        EXPECT_GT(count(0xfaebc9),50);
        EXPECT_EQ(count(0xfaebc9),std::count(mask.begin(),mask.end(),1U));
        const auto before=region(95,95,100,100);
        drawUnknown(r,b,view,true,.90f,true);
        EXPECT_EQ(region(95,95,100,100),before);
        drawUnknown(r,b,view,true,.1f,false);
        EXPECT_NE(region(95,95,100,100),before);
    }
}

TEST_F(RaidSearchPaint, PageCutDoesNotInventAnEdgeOrChangeThePattern) {
    const SDL_FRect b{150,120,90,90};
    drawUnknown(r,b,view,true,.30f,false);
    const auto whole=region(195,120,45,90);
    clear();
    drawUnknown(r,b,{195,120,45,90},true,.30f,false);
    EXPECT_EQ(region(195,120,45,90),whole);
    EXPECT_EQ(count(bg,150,120,45,90),4050);
}

TEST_F(RaidSearchPaint, PickWireHasNoBackingAndFailedHoldCanReset) {
    constexpr SDL_FPoint c{210,150};
    detail::drawLock(r,c,Action::Unlock,{Phase::Holding,.25f,.20f});
    EXPECT_EQ(count(bg,248,125,55,50),55*50);
    const auto quarter=count(0xf5c478);
    clear();
    detail::drawLock(r,c,Action::Pick,{Phase::Holding,.8f,.40f});
    EXPECT_LT(count(bg,248,125,55,50),55*50);
    EXPECT_EQ(count(bg,248,130,55,7),55*7);
    EXPECT_GT(count(0xf5c478),quarter);
    clear();
    detail::drawLock(r,c,Action::Pick,{Phase::Failed,0,.1f});
    EXPECT_GT(count(0xf16b56),0);
    clear();
    detail::drawLock(r,c,Action::Pick,{Phase::Holding,0,0});
    EXPECT_EQ(count(0xf16b56),0);
    EXPECT_EQ(count(0xf5c478),0);
}

TEST_F(RaidSearchPaint, PaintRestoresColorClipBlendAndFont) {
    SDL_Rect clip{120,35,450,310};
    SDL_SetRenderClipRect(r,&clip);
    SDL_SetRenderDrawColor(r,50,60,70,211);
    SDL_SetRenderDrawBlendMode(r,SDL_BLENDMODE_ADD);
    text.setPixelStyle(false);
    drawGroundMark(r,{199,66});
    drawWorld(r,text,rows,box.choice,view);
    drawWorld(r,text,rows,pick.choice,view,{},{Phase::Holding,.4f,.3f});
    drawUnknown(r,{112,60,45,90},view,true,.1f,false);
    SDL_Color color{};
    SDL_Rect out{};
    SDL_BlendMode mode{};
    SDL_GetRenderDrawColor(r,&color.r,&color.g,&color.b,&color.a);
    SDL_GetRenderDrawBlendMode(r,&mode);
    SDL_GetRenderClipRect(r,&out);
    EXPECT_TRUE(SDL_RenderClipEnabled(r));
    EXPECT_TRUE(SDL_RectsEqual(&clip,&out));
    EXPECT_EQ(mode,SDL_BLENDMODE_ADD);
    EXPECT_EQ(color.r,50);
    EXPECT_EQ(color.g,60);
    EXPECT_EQ(color.b,70);
    EXPECT_EQ(color.a,211);
    EXPECT_FALSE(text.pixelStyle());
}

TEST_F(RaidSearchPaint, OneTrayAcrossAllContainerSources) {
    auto field=UiFieldCanvas::create(r,assets);
    ASSERT_TRUE(field);
    field->drawLoot(FieldLootKind::Storage);
    const auto baseline=region(819,92,450,570);
    ASSERT_NE(count(bg,819,92,450,570),450*570);
    for (const auto source:{FieldLootKind::Freight,FieldLootKind::PersonalEffects}) {
        clear();
        field->drawLoot(source);
        EXPECT_EQ(region(819,92,450,570),baseline);
    }
}

TEST_F(RaidSearchPaint, SearchStateChangesOnlyThePromptAndKeepsActionIdentity) {
    auto item=box;
    auto draw=[&] {
        clear();
        const std::array group{item};
        EXPECT_EQ(ui_raid_search::select(group,box.choice),box.choice);
        drawWorld(r,text,group,box.choice,view);
        // Normalize all visible glyphs so differences in tint do not count.
        auto pixels=region(100,100,400,96);
        for (auto& pixel:pixels) pixel=(pixel!=bg);
        return pixels;
    };
    const auto v4=draw();
    item.state=SearchState::Unsearched;
    EXPECT_EQ(draw(),v4);
    item.state=SearchState::Incomplete;
    const auto unfinished=draw();
    EXPECT_EQ(unfinished,v4); // Same glyphs even when the first item is interrupted.
    EXPECT_GT(count(0xb1b1ab),0);
    EXPECT_EQ(count(0xf7d595),0);
    item.state=SearchState::Remaining;
    const auto left=draw();
    EXPECT_EQ(left,unfinished);
    EXPECT_EQ(left,v4);
    EXPECT_GT(count(0xb1b1ab),0);
    item.state=SearchState::Empty;
    EXPECT_EQ(draw(),left); // Opening an already empty container is not a withdrawal.
    item.emptiedByTransfer=true;
    const auto empty=draw();
    EXPECT_NE(empty,left);
    EXPECT_NE(empty,unfinished);
    EXPECT_NE(empty,v4);
    EXPECT_GT(count(0xb1b1ab),0);
    item.searched=true;
    item.state.reset();
    EXPECT_EQ(draw(),v4); // Legacy complete does not assert empty or remaining.
    EXPECT_GT(count(0xb1b1ab),0);
}

TEST_F(RaidSearchPaint, OpenedActionMatchesSearchForAllProgressAndBothLanguages) {
    for (auto language : {UiLanguage::SimplifiedChinese, UiLanguage::English}) {
        text.setLanguage(language);
        for (const auto& viewport : {view,SDL_FRect{215,75,140,260}}) {
            auto row=box;
            row.searched=true;
            auto actionPixels=[&] {
                clear();
                const auto m=layout(text,std::array{row},row.choice,viewport);
                EXPECT_EQ(m.count,1);
                drawWorld(r,text,std::array{row},row.choice,viewport);
                const int x=int(std::round(m.bounds.x+m.keyWidth+12)), y=int(std::round(m.bounds.y));
                EXPECT_GT(count(0xb1b1ab,x,y,int(m.actionWidth),29),0);
                return region(x,y,int(m.actionWidth),29);
            };
            const auto graySearch=actionPixels();
            row.searched=false;
            for (const auto state : {SearchState::Incomplete,SearchState::Remaining,SearchState::Empty}) {
                row.state=state;
                row.emptiedByTransfer=(state==SearchState::Empty);
                EXPECT_EQ(actionPixels(),graySearch);
            }
        }
    }
}

TEST_F(RaidSearchPaint, LockActionAlwaysSuppressesContentsAndOldCompletion) {
    for (Row locked : {pick,key}) for (bool missing : {false,true}) {
        auto draw=[&] {
            clear();
            drawWorld(r,text,std::array{locked},locked.choice,view);
            return region(0,0,640,420);
        };
        locked.missingTool=missing;
        const auto original=draw();
        locked.searched=true;
        locked.emptiedByTransfer=true;
        for (auto state : {SearchState::Remaining,SearchState::Empty,SearchState::Incomplete}) {
            locked.state=state;
            EXPECT_EQ(draw(),original);
        }
    }
}

TEST_F(RaidSearchPaint, AlignedStatusColumnIsStableAcrossSelectionAndLanguage) {
    std::array<Row,3> list{box,key,bag};
    list[0].state=SearchState::Incomplete;
    list[1].choice.action=Action::Search;
    list[1].state=SearchState::Remaining;
    list[2].state=SearchState::Empty;
    list[2].emptiedByTransfer=true;
    for (auto language : {UiLanguage::SimplifiedChinese,UiLanguage::English}) {
        text.setLanguage(language);
        if (language==UiLanguage::English) {
            list[0].name="Storage";
            list[1].name="Lockbox";
            list[2].name="Sealed crate";
        }
        const auto base=layout(text,list,list.front().choice,view);
        ASSERT_FALSE(base.compact);
        ASSERT_TRUE(base.showNames);
        ASSERT_GT(base.noteWidth,0);
        const int x=int(base.bounds.x+base.bounds.w-base.noteWidth);
        const int y=int(base.bounds.y);
        const int w=int(base.noteWidth);
        for (const auto& row : list) {
            clear();
            const auto current=layout(text,list,row.choice,view);
            EXPECT_FLOAT_EQ(base.bounds.x,current.bounds.x);
            EXPECT_FLOAT_EQ(base.bounds.y,current.bounds.y);
            EXPECT_FLOAT_EQ(base.noteWidth,current.noteWidth);
            drawWorld(r,text,list,row.choice,view);
            EXPECT_EQ(count(bg,x,y,w,28),w*28);
            EXPECT_EQ(count(bg,x,y+29,w,28),w*28);
            EXPECT_GT(count(0xb1b1ab,x,y+58,w,28),0);
            EXPECT_EQ(count(bg,x-6,y,3,87),3*87);
        }
    }
}

TEST_F(RaidSearchPaint, OnlyLastWithdrawalShowsAnEmptyNoteAndRefillClearsIt) {
    auto row=box;
    for(auto language : {UiLanguage::SimplifiedChinese,UiLanguage::English}) {
        text.setLanguage(language);
        auto width=[&] { return layout(text,std::array{row},row.choice,view).noteWidth; };
        row.emptiedByTransfer=true; // stale evidence never wins over the current state
        for(auto state : {SearchState::Unsearched,SearchState::Incomplete,SearchState::Remaining}) {
            row.state=state;
            EXPECT_FLOAT_EQ(width(),0);
        }
        row.state=SearchState::Empty;
        EXPECT_GT(width(),0);
        row.emptiedByTransfer=false;
        EXPECT_FLOAT_EQ(width(),0);
        row.state=SearchState::Remaining;
        EXPECT_FLOAT_EQ(width(),0);
    }
}

TEST_F(RaidSearchPaint, NarrowViewportRetainsDistinctStatusWithoutTruncatingAction) {
    auto item=box;
    const SDL_FRect small{215,75,140,260};
    for (auto language : {UiLanguage::SimplifiedChinese,UiLanguage::English}) {
        text.setLanguage(language);
        auto draw=[&] {
            clear();
            const auto m=layout(text,std::array{item},item.choice,small);
            EXPECT_EQ(m.count,1);
            if(item.state==SearchState::Empty && item.emptiedByTransfer) {
                EXPECT_TRUE(m.compact || m.noteWidth>0.f);
                if(m.compact) EXPECT_FLOAT_EQ(m.bounds.h,58.f);
            } else {
                EXPECT_FALSE(m.compact);
                EXPECT_FLOAT_EQ(m.noteWidth,0.f);
            }
            EXPECT_GE(m.bounds.x,small.x);
            EXPECT_LE(m.bounds.x+m.bounds.w,small.x+small.w);
            drawWorld(r,text,std::array{item},item.choice,small);
            EXPECT_GT(count(0xb1b1ab),0);
            return region(215,75,140,120);
        };
        item.state=SearchState::Remaining;
        const auto left=draw();
        item.emptiedByTransfer=true;
        item.state=SearchState::Empty;
        EXPECT_NE(draw(),left);
        item.emptiedByTransfer=false;
        EXPECT_EQ(draw(),left);
    }
}
} // namespace
