#include "ui_gun_presets.h"
#include <gtest/gtest.h>
#include <utility>

namespace {
using UI=UiGunPresets;
using K=UI::Kind;
constexpr SDL_FPoint choose{502,452},stock{502,402},saveIt{934,669},applyIt{1155,675};
constexpr SDL_FPoint accept{721,415},decline{501,411},backBtn{1175,32};
constexpr SDL_FPoint nextDest{332,668},loadBtn{410,671},resetBtn{796,664};
struct PresetTest:testing::Test {
    UI ui;
    UI::Model m{"G17",{{"opt",""}},{{"opt","瞄具",{{"","空"},{"red","微型红点",0}}}},
        {{"A","一",{{"opt","red"}}},{"B","二",{},true}}};
    UI::View projection{{{"稳定","10","11",1}},{},true,true};
    UI::Draft written;
    int writes{};
    bool succeed{true};
    K operation{};
    std::string where;
    void start(){
        ui.open(m,{[this](const auto&){return projection;},
            [this](K k,const auto& id,const auto& d){
                ++writes;written=d;operation=k;where=id;
                return UI::Result{succeed,succeed?"":"库存已变化"};
            },{}});
    }
    void SetUp() override {start();}
    K event(Uint32 type,std::optional<SDL_FPoint> pt){
        SDL_Event e{};e.type=type;e.button.button=SDL_BUTTON_LEFT;
        return ui.handle(e,pt);
    }
    K click(SDL_FPoint p){
        EXPECT_EQ(event(SDL_EVENT_MOUSE_BUTTON_DOWN,p),K::None);
        return event(SDL_EVENT_MOUSE_BUTTON_UP,p);
    }
    K key(SDL_Keycode code,bool repeat=false){
        SDL_Event e{};e.type=SDL_EVENT_KEY_DOWN;e.key.key=code;e.key.repeat=repeat;
        return ui.handle(e,{});
    }
    K wheel(SDL_FPoint pt,float dy){
        SDL_Event e{};e.type=SDL_EVENT_MOUSE_WHEEL;e.wheel.y=dy;return ui.handle(e,pt);
    }
};
TEST_F(PresetTest, EditsAreLocalEvenWhenMissingAndApplyIsBlocked){
    projection.canApply=false;
    projection.issues={"缺件","冲突","库存不足","无位置","限制","电池"};
    click(choose);
    ASSERT_EQ(ui.draft().at(0).component,"red");
    ASSERT_EQ(ui.view().issues.size(),6U);
    EXPECT_EQ(m.current[0].component,"");
    click(applyIt);key(SDLK_RETURN);EXPECT_EQ(writes,0);
    click(nextDest);click(saveIt);
    EXPECT_EQ(key(SDLK_RETURN,true),K::None);
    EXPECT_EQ(click(accept),K::Save);
    EXPECT_EQ(where,"B");EXPECT_EQ(written[0].component,"red");
    EXPECT_EQ(operation,K::Save);EXPECT_FALSE(ui.active());
    click(accept);EXPECT_EQ(writes,1);
}
TEST_F(PresetTest, ApplyAndSaveUseSeparatePermissions){
    projection.canSave=false;ui.refresh();
    click(choose);click(saveIt);key(SDLK_RETURN);EXPECT_EQ(writes,0);
    click(applyIt);EXPECT_EQ(writes,0);
    EXPECT_EQ(key(SDLK_KP_ENTER),K::Apply);
    EXPECT_TRUE(where.empty());EXPECT_EQ(writes,1);
    EXPECT_EQ(operation,K::Apply);
}
TEST_F(PresetTest, ChangedProjectionAbortsConfirmation){
    click(choose);click(applyIt);
    projection.stats[0].planned="8";
    EXPECT_EQ(click(accept),K::None);EXPECT_EQ(writes,0);
    click(applyIt);projection.canApply=false;projection.issues={"挂位冲突"};
    key(SDLK_RETURN);EXPECT_EQ(writes,0);
    EXPECT_FALSE(ui.view().canApply);EXPECT_TRUE(ui.active());
}
TEST_F(PresetTest, RejectionPreservesDraftAndRequiresFreshIntent){
    click(choose);click(applyIt);succeed=false;
    EXPECT_EQ(click(accept),K::None);EXPECT_TRUE(ui.active());
    EXPECT_EQ(ui.draft()[0].component,"red");
    succeed=true;key(SDLK_RETURN);EXPECT_EQ(writes,1);
    click(applyIt);EXPECT_EQ(click(accept),K::Apply);EXPECT_EQ(writes,2);
}
TEST_F(PresetTest, ConfirmIsModalAndDiscardIsReversible){
    click(choose);click(saveIt);click(stock);click(nextDest);
    key(SDLK_ESCAPE);EXPECT_EQ(writes,0);
    click(backBtn);click(decline);EXPECT_TRUE(ui.active());
    EXPECT_EQ(ui.draft().at(0).component,"red");
    key(SDLK_P,true);EXPECT_EQ(key(SDLK_P),K::None);
    EXPECT_EQ(click(accept),K::Close);EXPECT_EQ(writes,0);
}
TEST_F(PresetTest, VacantDestinationCannotReplaceDraftAndResetKeepsOriginal){
    click(nextDest);click(loadBtn);EXPECT_EQ(ui.draft(),m.current);
    click({53,670});click(loadBtn);EXPECT_EQ(ui.draft(),m.presets[0].picks);
    click(resetBtn);click(decline);EXPECT_NE(ui.draft(),m.current);
    click(resetBtn);click(accept);EXPECT_EQ(ui.draft(),m.current);
    EXPECT_EQ(key(SDLK_ESCAPE),K::Close);EXPECT_EQ(writes,0);
}
TEST_F(PresetTest, LostFocusOutsideReleaseAndRefreshDisarm){
    event(SDL_EVENT_MOUSE_BUTTON_DOWN,choose);event(SDL_EVENT_MOUSE_BUTTON_UP,{});
    EXPECT_EQ(ui.draft(),m.current);
    event(SDL_EVENT_MOUSE_BUTTON_DOWN,choose);event(SDL_EVENT_MOUSE_BUTTON_UP,stock);
    EXPECT_EQ(ui.draft(),m.current);
    click(choose);click(saveIt);
    event(SDL_EVENT_WINDOW_FOCUS_LOST,{});key(SDLK_RETURN);
    click(saveIt);event(SDL_EVENT_MOUSE_BUTTON_DOWN,accept);ui.refresh();
    event(SDL_EVENT_MOUSE_BUTTON_UP,accept);key(SDLK_RETURN);EXPECT_EQ(writes,0);
}
TEST_F(PresetTest, RepeatedSlotLabelsAndRepeatedPartIdsKeepDistinctKeys){
    m.slots.clear();m.current.clear();
    for(int j=0;j<7;++j){
        UI::Slot s{std::to_string(j),"战术",{}};
        for(int i=0;i<12;++i)s.choices.push_back({std::to_string(i),"手电",1});
        m.slots.push_back(s);
    }
    start();click(choose);
    wheel({52,475},-.5f);wheel({52,475},-.5f);click(choose);
    ASSERT_EQ(ui.draft().size(),2U);EXPECT_EQ(ui.draft()[1].slot,"5");
    wheel(choose,-1);wheel(choose,-1);wheel(choose,-1);click(choose);
    EXPECT_EQ(ui.draft()[1].component,"11");EXPECT_EQ(ui.draft()[0].component,"1");
    click({299,355});click(stock);
    EXPECT_EQ(ui.draft().at(0).component,"0");
    EXPECT_EQ(writes,0);
}
TEST_F(PresetTest, ExplicitRemovalIsNotAnImplicitInstall){
    m.current[0].component="red";m.presets.clear();start();click(stock);
    click(saveIt);EXPECT_EQ(click(accept),K::Save);
    EXPECT_TRUE(where.empty());ASSERT_EQ(written.size(),1U);
    EXPECT_EQ(written[0].slot,"opt");EXPECT_TRUE(written[0].component.empty());
}
TEST_F(PresetTest, ModeSlotAndComponentsSurviveLoadingAndSavingIndependently){
    m.presets={{"preset.a","A",{{"mode","burst"},{"opt","red"}}},{"preset.b","B",{},true}};
    m.slots.push_back({"mode","射击模式",{{"single","单发"},{"burst","点射"}}});
    start();click(loadBtn);click({205,449});click(stock);
    click(nextDest);click(saveIt);EXPECT_EQ(click(accept),K::Save);
    EXPECT_EQ(where,"preset.b");
    ASSERT_EQ(written.size(),2U);
    EXPECT_EQ(written[0].component,"single");EXPECT_EQ(written[1].component,"red");
}
TEST_F(PresetTest, InvalidCombinationShowsEveryBlockerAndDisablesBothOperations){
    projection.issues={"枪口与枪管冲突","瞄具缺少导轨","前握把缺少护木","战术位未开放"};
    projection.canSave=false;projection.canApply=false;
    click(choose);EXPECT_EQ(ui.view().issues,projection.issues);
    click(saveIt);click(accept);click(applyIt);key(SDLK_RETURN);
    EXPECT_EQ(writes,0);EXPECT_TRUE(ui.active());
}
TEST_F(PresetTest, EmptyModelAndNoCallbacksFailClosed){
    ui.open({},{});
    for(auto p:{nextDest,loadBtn,choose,saveIt,applyIt,accept}){
        click(p);wheel(p,-1);
    }
    EXPECT_TRUE(ui.draft().empty());EXPECT_EQ(writes,0);
    EXPECT_EQ(key(SDLK_P),K::Close);
}
} // namespace
