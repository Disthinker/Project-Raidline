#include "ui_gun_presets.h"
#include "ui_text_renderer.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string_view>
#include <utility>

namespace {
using Rect=SDL_FRect;
using UI=UiGunPresets;
constexpr int rows=5, stats=6, issues=5;
constexpr Rect back{1110,18,138,42}, reset{744,651,132,44}, save{896,651,158,44}, apply{1070,651,178,44};
constexpr Rect prevPreset{32,651,42,44},nextPreset{310,651,42,44},load{364,651,112,44};
constexpr Rect cancel{425,390,194,46}, confirm{661,390,194,46};
constexpr Rect mounts{32,337,390,288},options{436,337,440,288};
constexpr Rect attributes{892,92,356,316}, problems{892,420,356,205};
constexpr Rect card(int i){return {32.f+i*429,92,415,229};}
constexpr Rect row(Rect b,int i){return {b.x+10,b.y+53+i*45.f,b.w-20,42};}
constexpr Rect arrow(Rect b,bool next){return {b.x+b.w-(next?44.f:142.f),b.y+7,34,34};}
bool inside(Rect b,SDL_FPoint p){
    return p.x>=b.x && p.x<b.x+b.w && p.y>=b.y && p.y<b.y+b.h;
}
int last(int count,int n){return std::max(0,count-1)/n;}
int countChoices(const UI::Model& m,int i){
    return m.slots.empty()?0:static_cast<int>(m.slots[i].choices.size());
}
std::string_view selected(const UI::Draft& d,const std::string& slot){
    const auto it=std::ranges::find(d,slot,&UI::Pick::slot);
    return it==d.end()?std::string_view{}:it->component;
}
} // namespace

void UiGunPresets::open(Model model,Hooks hooks){
    *this=UiGunPresets{};
    model_=std::move(model);
    hooks_=std::move(hooks);
    active_=true;
    edit(model_.current);
}
void UiGunPresets::close(){
    *this=UiGunPresets{};
}
void UiGunPresets::evaluate(){
    view_=hooks_.query?hooks_.query(draft_):View{};
    lines_.clear();
    needWrap_=true;
    issuesPage_=0;
    statsPage_=0;
}
void UiGunPresets::refresh(){
    if(!active_)return;
    pending_=Kind::None;
    discard_=Ctrl::Nil;
    pressed_={};
    wheel_=0;
    error_.clear();
    evaluate();
}
void UiGunPresets::edit(Draft d){
    draft_=std::move(d);
    changed_=!std::ranges::is_permutation(draft_,model_.current);
    refresh();
}
bool UiGunPresets::allowed(Kind k)const {
    return hooks_.commit && (k==Kind::Save?view_.canSave:k==Kind::Apply&&view_.canApply);
}
UiGunPresets::Hit UiGunPresets::hit(SDL_FPoint p)const {
    using enum Ctrl;
    if(pending_!=Kind::None||discard_!=Nil){
        if(inside(confirm,p))return {Confirm};
        if(inside(cancel,p))return {Cancel};
        return {};
    }
    if(inside(back,p))return {Back};
    if(inside(reset,p)&&changed_)return {Reset};
    if(inside(save,p)&&allowed(Kind::Save))return {Save};
    if(inside(apply,p)&&allowed(Kind::Apply))return {Apply};
    if(!model_.presets.empty()){
        if(inside(prevPreset,p)&&preset_>0)return {PrevPreset};
        if(inside(nextPreset,p)&&preset_+1<static_cast<int>(model_.presets.size()))return {NextPreset};
        if(inside(load,p)&&!model_.presets[preset_].vacant)return {Load,preset_};
    }
    const auto paging=[&](Rect b,int page,int end,Ctrl prev,Ctrl next)->Hit{
        if(page>0&&inside(arrow(b,false),p))return {prev};
        if(page<end&&inside(arrow(b,true),p))return {next};
        return {};
    };
    const int n=static_cast<int>(model_.slots.size()),m=countChoices(model_,slot_);
    if(inside(mounts,p)){
        for(int i=0;i<rows&&slotsPage_*rows+i<n;++i)
            if(inside(row(mounts,i),p))return {Slot,slotsPage_*rows+i};
        return paging(mounts,slotsPage_,last(n,rows),PrevSlot,NextSlot);
    }
    if(inside(options,p)){
        for(int i=0;i<rows&&choicesPage_*rows+i<m;++i)
            if(inside(row(options,i),p))return {Choice,choicesPage_*rows+i};
        return paging(options,choicesPage_,last(m,rows),PrevChoice,NextChoice);
    }
    if(inside(attributes,p))
        return paging(attributes,statsPage_,last(static_cast<int>(view_.stats.size()),stats),PrevStat,NextStat);
    if(inside(problems,p))
        return paging(problems,issuesPage_,last(static_cast<int>(lines_.size()),issues),PrevIssue,NextIssue);
    return {};
}

UiGunPresets::Kind UiGunPresets::execute(Hit h){
    using C=Ctrl;
    if(h.ctrl==C::Cancel){
        pending_=Kind::None;
        discard_=C::Nil;
        return Kind::None;
    }
    if(h.ctrl==C::Confirm&&discard_!=C::Nil){
        h.ctrl=std::exchange(discard_,C::Nil);
    } else if(changed_&&(h.ctrl==C::Back||h.ctrl==C::Reset||h.ctrl==C::Load)){
        discard_=h.ctrl;
        return Kind::None;
    }
    switch(h.ctrl){
    case C::Back:close();return Kind::Close;
    case C::Reset:edit(model_.current);break;
    case C::PrevPreset:--preset_;break;
    case C::NextPreset:++preset_;break;
    case C::Load:edit(model_.presets[preset_].picks);break;
    case C::Slot:slot_=h.index;choicesPage_=0;break;
    case C::Choice:{
        const auto& mount=model_.slots[slot_];
        const auto& choice=mount.choices[h.index];
        auto d=draft_;
        const auto it=std::ranges::find(d,mount.id,&Pick::slot);
        if(it!=d.end())it->component=choice.id;
        else d.push_back({mount.id,choice.id});
        edit(std::move(d));
        break;
    }
    case C::PrevSlot:case C::NextSlot:
        slotsPage_+=h.ctrl==C::NextSlot?1:-1;
        slot_=slotsPage_*rows;
        choicesPage_=0;
        break;
    case C::PrevChoice:--choicesPage_;break;
    case C::NextChoice:++choicesPage_;break;
    case C::PrevStat:--statsPage_;break;
    case C::NextStat:++statsPage_;break;
    case C::PrevIssue:--issuesPage_;break;
    case C::NextIssue:++issuesPage_;break;
    case C::Save:case C::Apply:case C::Confirm:{
        const bool final=h.ctrl==C::Confirm;
        const auto k=final?pending_:(h.ctrl==C::Save?Kind::Save:Kind::Apply);
        pending_=Kind::None;
        if(!allowed(k))break;
        const auto prior=view_;
        evaluate();
        error_.clear();
        if(!allowed(k)||prior!=view_){
            error_="@changed";
            break; // User must review the changed projection.
        }
        if(!final){pending_=k;break;}
        const std::string destination=k==Kind::Save&&!model_.presets.empty()
            ? model_.presets[preset_].id:std::string{};
        const auto result=hooks_.commit(k,destination,draft_);
        if(result.ok){close();return k;}
        evaluate();
        error_=result.error.empty()?"!":result.error;
        break;
    }
    default:break;
    }
    return Kind::None;
}

UiGunPresets::Kind UiGunPresets::handle(const SDL_Event& e,std::optional<SDL_FPoint> pointer){
    if(!active_)return Kind::None;
    const bool dialog=pending_!=Kind::None||discard_!=Ctrl::Nil;
    if(e.type==SDL_EVENT_WINDOW_FOCUS_LOST||e.type==SDL_EVENT_WINDOW_MOUSE_LEAVE){
        pressed_={};wheel_=0;
        if(e.type==SDL_EVENT_WINDOW_FOCUS_LOST&&dialog)return execute({Ctrl::Cancel});
    } else if(e.type==SDL_EVENT_MOUSE_BUTTON_DOWN){
        pressed_=pointer&&e.button.button==SDL_BUTTON_LEFT?hit(*pointer):Hit{};
        if(e.button.button==SDL_BUTTON_RIGHT&&dialog)return execute({Ctrl::Cancel});
    } else if(e.type==SDL_EVENT_MOUSE_BUTTON_UP&&e.button.button==SDL_BUTTON_LEFT){
        const auto down=std::exchange(pressed_,Hit{});
        if(pointer&&down.ctrl!=Ctrl::Nil&&down==hit(*pointer))return execute(down);
    } else if(e.type==SDL_EVENT_KEY_DOWN){
        pressed_={};
        if(e.key.repeat)return Kind::None;
        if(e.key.key==SDLK_ESCAPE||e.key.key==SDLK_P)
            return execute({dialog?Ctrl::Cancel:Ctrl::Back});
        if(dialog&&(e.key.key==SDLK_RETURN||e.key.key==SDLK_KP_ENTER))return execute({Ctrl::Confirm});
    } else if(e.type==SDL_EVENT_MOUSE_WHEEL){
        pressed_={};
        if(dialog||!pointer||!std::isfinite(e.wheel.y))return Kind::None;
        for(auto b:{mounts,options,attributes,problems}){
            if(!inside(b,*pointer))continue;
            wheel_+=std::clamp(e.wheel.y,-1.f,1.f)*(e.wheel.direction==SDL_MOUSEWHEEL_FLIPPED?-1.f:1.f);
            if(std::abs(wheel_)>=1){
                const auto r=arrow(b,wheel_<0);
                wheel_=0;
                return execute(hit({r.x+5,r.y+5}));
            }
            break;
        }
    }
    return Kind::None;
}
namespace {
using Color=SDL_Color;
constexpr Color ink{235,225,206,255},muted{177,170,159,255},accent{226,191,149,255};
constexpr Color warn{235,140,122,255},good{139,199,140,255},border{87,75,68,255};
constexpr Color panel{25,28,31,255},cell{32,35,38,255},focus{58,46,40,255};
constexpr Color black{17,20,23,255},off{122,120,115,255},rust{150,82,74,255};
struct Canvas {
    SDL_Renderer* r;
    UiTextRenderer& t;
    std::optional<SDL_FPoint> mouse;
    SDL_FColor old{};
    SDL_BlendMode blend{};
    bool pixel;
    Canvas(SDL_Renderer* renderer,UiTextRenderer& type,std::optional<SDL_FPoint> p)
        : r(renderer),t(type),mouse(p),pixel(t.pixelStyle()){
        SDL_GetRenderDrawColorFloat(r,&old.r,&old.g,&old.b,&old.a);
        SDL_GetRenderDrawBlendMode(r,&blend);
        SDL_SetRenderDrawBlendMode(r,SDL_BLENDMODE_BLEND);
        t.setPixelStyle(true);
    }
    ~Canvas(){
        t.setPixelStyle(pixel);
        SDL_SetRenderDrawBlendMode(r,blend);
        SDL_SetRenderDrawColorFloat(r,old.r,old.g,old.b,old.a);
    }
    void color(Color c){SDL_SetRenderDrawColor(r,c.r,c.g,c.b,c.a);}
    void fill(Rect b,Color c){color(c);SDL_RenderFillRect(r,&b);}
    void rim(Rect b,Color c){color(c);SDL_RenderRect(r,&b);}
    bool over(Rect b)const{return mouse&&inside(b,*mouse);}
    void label(Rect b,std::string_view s,Color c=ink,int size=18,UiTextAlign align=UiTextAlign::Left,int lines=1){
        if(s.empty())return;
        if(size>12&&t.measure(s,size)>b.w)size=12;
        const int count=lines>1&&t.measure(s,size)>b.w?lines:1;
        const float dy=std::max(0.f,std::floor((b.h-size*1.4f*count)/2));
        b.y+=dy;b.h-=dy;
        color(c);
        t.renderBox(r,b,s,{size,align,lines});
    }
    void button(Rect b,std::string_view s,bool enabled=true,bool primary=false){
        const bool hot=enabled&&over(b);
        fill(b,!enabled?panel:primary?(hot?ink:accent):hot?focus:cell);
        rim(b,hot?accent:enabled?border:cell);
        label(b,s,!enabled?off:primary?black:hot?accent:ink,18,UiTextAlign::Center);
    }
    void page(Rect b,int index,int end){
        if(!end)return;
        button(arrow(b,false),"<",index>0);
        button(arrow(b,true),">",index<end);
        label({b.x+b.w-108,b.y+7,64,34},std::to_string(index+1)+" / "+std::to_string(end+1),
              muted,12,UiTextAlign::Center);
    }
    void frame(Rect b,std::string_view title){
        fill(b,panel);rim(b,border);
        fill({b.x+14,b.y+46,b.w-28,1},border);
        label({b.x+16,b.y+4,b.w-164,40},title,ink,18);
    }
    void mark(float x,float y,Color c){
        for(int i=0;i<3;++i)fill({x+2*i,y+2*i,3,3},c);
        for(int i=1;i<=5;++i)fill({x+4+2*i,y+4-2*i,3,3},c);
    }
};
} // namespace

void UiGunPresets::draw(SDL_Renderer* r,UiTextRenderer& text,std::optional<SDL_FPoint> p){
    if(!active_||!r)return;
    using enum UiTextAlign;
    const bool zh=text.language()==UiLanguage::SimplifiedChinese;
    const bool dialog=pending_!=Kind::None||discard_!=Ctrl::Nil;
    Canvas a(r,text,dialog?std::nullopt:p);
    const auto& presets=model_.presets;
    const auto* dest=presets.empty()?nullptr:&presets[preset_];
    if(needWrap_){
        lines_.clear();
        for(const auto& issue:view_.issues){
            auto wrapped=wrapUiText(issue,problems.w-58,0,[&](std::string_view str){return text.measure(str,18);});
            for(std::size_t i=0;i<wrapped.size();++i)
                lines_.push_back((i?"  ":"- ")+wrapped[i].text);
        }
        needWrap_=false;
    }
    a.fill({0,0,1280,720},{21,24,27,255});
    a.fill({0,0,1280,72},black);
    a.fill({0,71,1280,1},border);a.fill({0,70,184,3},rust);
    a.label({33,12,202,49},zh?"改装预设":"Gun presets",ink,26);
    a.fill({243,20,2,31},border);
    a.label({270,12,320,49},model_.weapon,accent,22);
    if(!error_.empty())a.label({600,9,490,54},error_=="!"?(zh?"操作未完成":"Operation failed"):
        error_=="@changed"?(zh?"配装条件已变，请重新核对":"Loadout changed. Review again."):error_,warn,18,Right,2);
    else if(changed_)a.label({780,14,302,44},zh?"尚未应用":"Not applied",accent,16,Right);
    a.button(back,zh?"返回":"Back");
    for(int j=0;j<2;++j){
        const bool live=j==0;
        const auto b=card(j);
        a.fill(b,black);a.rim(b,border);
        const Color tint=live?muted:accent;
        a.fill({b.x+1,b.y+1,b.w-2,41},panel);
        a.fill({b.x+14,b.y+13,4,16},live?muted:rust);
        a.label({b.x+29,b.y+1,225,41},live?(zh?"当前装备":"Equipped"):(zh?"预设效果":"Preview"),tint,18);
        for(int i=0;i<23;++i)a.fill({b.x+260+i*6.f,b.y+16,2,i%5==0?11.f:5.f},border);
        const Rect area{b.x+15,b.y+51,384,168};
        for(int i=0;i<=12;i++)a.fill({area.x+i*32.f,area.y,1,168},{30,33,35,255});
        for(int i=0;i<=5;i++)a.fill({area.x,area.y+4+i*32.f,384,1},{30,33,35,255});
        for(int i:{0,1})for(int k:{0,1}){
            a.fill({area.x+i*375,area.y+k*166,9,2},border);
            a.fill({area.x+i*382,area.y+k*159,2,9},border);
        }
        if(!hooks_.picture||!hooks_.picture(r,area,live?model_.current:draft_,live))
            a.label(area,zh?"暂无对应图像":"No matching image",muted,16,Center);
    }
    a.frame(mounts,zh?"改装位置":"Mounts");
    const auto& slots=model_.slots;
    const int n=static_cast<int>(slots.size());
    a.page(mounts,slotsPage_,last(n,rows));
    for(int i=0;i<rows&&slotsPage_*rows+i<n;++i){
        const int idx=slotsPage_*rows+i;
        const auto& slot=slots[idx];
        const auto b=row(mounts,i);
        const bool hot=idx==slot_;
        const auto id=selected(draft_,slot.id);
        const bool diff=selected(model_.current,slot.id)!=id;
        const auto it=std::ranges::find_if(slot.choices,[&](const auto& ch){return ch.id==id;});
        std::string_view name=zh?"空":"Empty";
        if(it!=slot.choices.end())name=it->name;
        else if(!id.empty())name=id;
        a.fill(b,hot?focus:cell);
        if(hot)a.fill({b.x,b.y,4,b.h},accent);
        if(a.over(b))a.rim(b,accent);
        a.label({b.x+13,b.y,88,b.h},slot.name,hot?accent:muted,16,Left,2);
        a.label({b.x+106,b.y,250,b.h},name,diff?accent:id.empty()?off:ink,16,Right,2);
    }
    if(!n)a.label({42,427,370,80},zh?"无可编辑挂位":"No editable mounts",muted,18,Center);
    const int m=countChoices(model_,slot_);
    a.frame(options,zh?"可选配件":"Parts");
    a.page(options,choicesPage_,last(m,rows));
    if(!m)a.label({446,427,420,80},zh?"无可选配件":"No options",muted,18,Center);
    for(int i=0;i<rows&&choicesPage_*rows+i<m;++i){
        const auto& slot=slots[slot_];
        const auto& ch=slot.choices[choicesPage_*rows+i];
        const bool picked=selected(draft_,slot.id)==ch.id;
        const auto b=row(options,i);
        a.fill(b,picked?focus:cell);
        if(a.over(b))a.rim(b,accent);
        if(picked)a.mark(b.x+11,b.y+20,accent);
        a.label({b.x+38,b.y,274,b.h},ch.name,picked?accent:ink,18,Left,2);
        if(ch.owned>=0&&!ch.id.empty())
            a.label({b.x+315,b.y,90,b.h},ch.owned?"x "+std::to_string(ch.owned):(zh?"缺件":"Missing"),
                    ch.owned?muted:warn,16,Right);
    }
    a.frame(attributes,zh?"属性对比":"Attributes");
    const int count=static_cast<int>(view_.stats.size());
    a.page(attributes,statsPage_,last(count,stats));
    a.label({1030,143,79,32},zh?"当前":"Now",muted,15,Right);
    a.label({1142,143,88,32},zh?"预设":"Draft",accent,15,Right);
    for(int i=0;i<stats&&statsPage_*stats+i<count;i++){
        const auto& stat=view_.stats[statsPage_*stats+i];
        const float y=176+i*37.f;
        if(i%2==0)a.fill({902,y,336,36},cell);
        a.label({908,y,134,36},stat.name,muted,16);
        a.label({1042,y,67,36},stat.current,ink,16,Right);
        const Color tint=stat.sign>0?good:stat.sign<0?warn:ink;
        if(stat.sign){
            const int d=stat.sign>0?1:-1;
            for(int j=0;j<4;++j)a.fill({1124.f-j*2,y+17+d*(j*2.f-3),2.f+j*4,2},tint);
        }
        a.label({1142,y,88,36},stat.planned,tint,16,Right);
    }
    if(!count)a.label({902,230,336,50},zh?"无属性数据":"No statistics",muted,18,Center);
    const auto total=static_cast<int>(lines_.size());
    a.frame(problems,(zh?"配装问题  ":"Issues  ")+std::to_string(view_.issues.size()));
    a.page(problems,issuesPage_,last(total,issues));
    if(!total)a.label({906,475,324,50},!hooks_.query?(zh?"无法获取配装":"Unavailable"):
        (zh?"未发现问题":"No issues"),hooks_.query?muted:warn,16);
    for(int i=0;i<issues&&issuesPage_*issues+i<total;++i)
        a.label({906,474.f+i*28,324,28},lines_[issuesPage_*issues+i],warn,18);
    a.fill({0,640,1280,80},black);a.fill({0,640,1280,1},border);
    if(dest){
        a.button(prevPreset,"<",preset_>0);a.button(nextPreset,">",preset_+1<static_cast<int>(presets.size()));
        a.label({79,651,226,44},dest->name,ink,18,Center,2);
        a.button(load,zh?"载入":"Load",!dest->vacant);
    }
    a.button(reset,zh?"还原":"Reset",changed_);
    a.button(save,zh?"保存预设":"Save preset",allowed(Kind::Save));
    a.button(apply,zh?"应用到枪械":"Apply to gun",allowed(Kind::Apply),true);
    if(!dialog)return;
    a.mouse=p;
    a.fill({0,0,1280,720},{6,7,8,187});
    a.fill({389,250,502,220},panel);a.rim({389,250,502,220},border);
    a.fill({389,250,102,3},rust);
    const bool saving=pending_==Kind::Save,applying=pending_==Kind::Apply;
    const char* title=applying?(zh?"应用到当前枪械？":"Apply to this weapon?"):
        saving?(dest&&!dest->vacant?(zh?"覆盖已有预设？":"Overwrite this preset?"):
            (zh?"保存预设？":"Save preset?")):
        (zh?"放弃当前草稿？":"Discard this draft?");
    a.label({408,271,464,50},title,ink,22,Center);
    const bool showDest=dest&&(saving||discard_==Ctrl::Load);
    a.label({411,320,458,56},showDest?dest->name:model_.weapon,accent,18,Center,2);
    a.button(cancel,zh?"取消":"Cancel");
    a.button(confirm,zh?"确认":"Confirm",true,true);
}
