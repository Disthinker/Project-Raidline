#include "app.h"

#include <array>
#include <utility>

namespace {
constexpr SDL_FRect stop{357,589,110,40};
constexpr SDL_FRect next{791,589,132,40};
constexpr SDL_FRect dismiss{812,548,110,40};

int radioButton(Vec2 p,bool done) {
    if (uiContains(done ? dismiss : next,p)) return 1;
    return !done && uiContains(stop,p) ? -1 : 0;
}
}

bool App::routeTownRadio(const SDL_Event &event)
{
    const bool done=gameFlow_.townRadioStep()==GameFlow::kRadioLines;
    switch (event.type) {
    case SDL_EVENT_WINDOW_FOCUS_LOST:
    case SDL_EVENT_WINDOW_MOUSE_LEAVE:
        radioPress_=radioIntent_=0;
        return false;
    case SDL_EVENT_KEY_DOWN:
        if (!event.key.repeat) {
            if (event.key.key==SDLK_ESCAPE) radioIntent_=-1;
            else if (event.key.key==SDLK_RETURN || event.key.key==SDLK_F) radioIntent_=1;
        }
        return true;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
        if (event.button.button==SDL_BUTTON_LEFT) {
            const int pressed=radioButton({event.button.x,event.button.y},done);
            if (event.type==SDL_EVENT_MOUSE_BUTTON_DOWN) radioPress_=pressed;
            else if (std::exchange(radioPress_,0)==pressed && pressed) radioIntent_=pressed;
        }
        if (event.type==SDL_EVENT_MOUSE_BUTTON_UP) input_.handleEvent(event);
        return true;
    case SDL_EVENT_KEY_UP:
        input_.handleEvent(event);
        return true;
    default:
        return event.type==SDL_EVENT_MOUSE_WHEEL || event.type==SDL_EVENT_MOUSE_MOTION;
    }
}

void App::updateTownRadio()
{
    const int step=gameFlow_.townRadioStep();
    const int intent=std::exchange(radioIntent_,0);
    input_.suppressPrimaryPointerUntilRelease();
    if (!windowHasInputFocus_ || intent<0 || (step<GameFlow::kRadioLines && !gameFlow_.townRadioReady())) {
        radioPress_=0;
        gameFlow_.cancelTownRadio();
    } else if (intent>0) {
        radioPress_=0;
        gameFlow_.advanceTownRadio();
        if (gameFlow_.townRadioStep()==GameFlow::kRadioLines)
            gameAudio_.survival().play("radioOut");
        if (auto message=gameFlow_.takeTownNotice(); !message.empty()) uiMessage_=std::move(message);
    }
}

void App::renderTownRadio()
{
    const int step=gameFlow_.townRadioStep();
    if (step<0) return;
    const bool done=step==GameFlow::kRadioLines;
    const float y=done?424.f:420.f, h=done?184.f:230.f;
    const bool zh=uiTextRenderer_.language()==UiLanguage::SimplifiedChinese;
    constexpr std::array<const char *,GameFlow::kRadioLines> lines{
        "喂？附近还有人吗？","……谢天谢地，总算有人回应了。",
        "我们这里还有些补给，也收旧装备和物资。","有需要的话，就用这个频道联系。"};
    constexpr std::array<const char *,GameFlow::kRadioLines> english{
        "Hello? Is anyone there?","...Thank goodness. Someone finally answered.",
        "We sell supplies and buy used gear and goods.","Use this channel whenever you need us."};
    const auto box=[&](SDL_FRect r,unsigned c) {
        SDL_SetRenderDrawColor(renderer_,Uint8(c>>16),Uint8(c>>8),Uint8(c),255);
        SDL_RenderFillRect(renderer_,&r);
    };
    const auto button=[&](SDL_FRect r,const char *label,int id) {
        box(r,id>0?0xb0c7a7:0x786d59);
        box({r.x+2,r.y+2,r.w-4,r.h-4},radioPress_==id?0x626454:id>0?0x414e3d:0x33332e);
        SDL_SetRenderDrawColor(renderer_,235,222,196,255);
        uiTextRenderer_.renderBox(renderer_,r,label,{19,UiTextAlign::Center,1});
    };
    box({326,y,628,h},0x181815);
    box({329,y+3,622,h-6},0x786d59);
    box({331,y+5,618,h-10},0x2d302b);
    constexpr const char *glyph[]{"........#",".......#.","......#..","#########","#.......#",
                                  "#.#####.#","#.......#","#.##..#.#","#.##....#","#########"};
    for (int j=0;j<10;++j)
        for (int i=0;i<9;++i)
            if (glyph[j][i]=='#') box({357.f+2.f*i,y+24+2.f*j,2,2},0xb0c7a7);
    SDL_SetRenderDrawColor(renderer_,176,199,167,255);
    uiTextRenderer_.renderBox(renderer_,{391,y+16,390,36},
        done?(zh?"联络完成":"Contact established"):(zh?"无线电":"Radio"),{20,UiTextAlign::Left,1});
    box({357,y+61,566,1},0x626454);
    if (done) {
        SDL_SetRenderDrawColor(renderer_,235,222,196,255);
        uiTextRenderer_.renderBox(renderer_,{360,y+75,560,44},
            zh?"普通商店与黑市已开放":"General store and black market unlocked",{22,UiTextAlign::Left,1});
        button(dismiss,zh?"收起":"Close",1);
    } else {
        for (int i=0;i<GameFlow::kRadioLines;++i)
            box({923.f-(GameFlow::kRadioLines-i)*19.f,y+32,14,4},i<=step?0xb0c7a7:0x786d59);
        SDL_SetRenderDrawColor(renderer_,235,222,196,255);
        uiTextRenderer_.renderBox(renderer_,{360,y+74,554,42},(zh?lines:english)[step],{20,UiTextAlign::Left,1});
        button(stop,zh?"中断":"Cancel",-1);
        button(next,step+1==GameFlow::kRadioLines?(zh?"确认":"Confirm"):(zh?"下一句":"Next"),1);
    }
}
