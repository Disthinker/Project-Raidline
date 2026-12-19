#include "ui_town_needs.h"

#include "ui_text_renderer.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string_view>
#include <utility>

namespace {
using Row = UiTownNeeds::Row;
using Filter = UiTownNeeds::Filter;
using Rect = SDL_FRect;
constexpr int pageSize = 8;
constexpr int maxReserve = 9999; // SetSupplyTargetCommand validation
constexpr Rect sheet{232,80,816,560}, exitBox{976,96,48,40};
constexpr Rect previous{920,588,44,36}, next{980,588,44,36};
constexpr Rect editor{396,184,488,352};
constexpr Rect minus{556,336,44,44}, input{608,336,180,44}, plus{796,336,44,44};
constexpr Rect clearBox{436,464,110,44}, cancelBox{608,464,100,44}, apply{720,464,120,44};
constexpr Rect tab(int i) { return {288 + i*132.f,154,124,40}; }
constexpr Rect rowBox(int i) { return {288,244+i*40.f,736,40}; }
constexpr int nonnegative(int n) { return std::max(0,n); }
int target(const Row& row) { return nonnegative(std::max(row.required,row.reserve)); }
bool inside(Rect r, SDL_FPoint p) {
    return p.x>=r.x && p.y>=r.y && p.x<r.x+r.w && p.y<r.y+r.h;
}
const Row* find(std::span<const Row> rows, const std::string& id) {
    const auto it=std::ranges::find(rows,id,&Row::id);
    return it==rows.end()?nullptr:&*it;
}
} // namespace

int UiTownNeeds::missing(const Row& row) noexcept {
    // Subtract independently; even two INT_MAX inputs cannot wrap.
    const int afterBase=nonnegative(target(row)-nonnegative(row.base));
    return nonnegative(afterBase-nonnegative(row.carried));
}

void UiTownNeeds::open() { change(Filter::Missing); }

void UiTownNeeds::cancel() {
    editingId_.clear();
    draft_=original_=0;
    replaceDigits_=true;
    overflow_=false;
    pressed_={};
    wheel_=0;
}

void UiTownNeeds::change(Filter filter) {
    cancel();
    filter_=filter;
    focusId_.clear();
    visible_.clear();
    offset_=0;
}

void UiTownNeeds::scroll(int delta) {
    const int last=nonnegative(static_cast<int>(visible_.size())-pageSize);
    offset_=std::clamp(offset_+delta,0,last);
    focusId_.clear();
    pressed_={};
}

void UiTownNeeds::sync(std::span<const Row> rows) {
    visible_.clear();
    for (std::size_t i=0;i<rows.size();++i) {
        const auto& row=rows[i];
        if (row.id.empty() || (filter_==Filter::Missing && !missing(row)) ||
            (filter_==Filter::Reserve && row.reserve<=0)) continue;
        visible_.push_back(i);
    }
    offset_=std::min(offset_,nonnegative(static_cast<int>(visible_.size())-pageSize));
    if (!focusId_.empty()) {
        const auto page=std::span{visible_}.subspan(offset_);
        if (std::ranges::none_of(page.first(std::min(page.size(),std::size_t{pageSize})),
                                 [&](auto i){return rows[i].id==focusId_;})) focusId_.clear();
    }
    if (editing()) {
        const auto* row=find(rows,editingId_);
        // Never send a stale edit over a replacement profile/target.
        if (!row || nonnegative(row->reserve)!=original_) cancel();
    }
}

UiTownNeeds::Hit UiTownNeeds::hit(std::span<const Row> rows, std::optional<SDL_FPoint> p) const {
    if (!p) return {};
    if (editing()) {
        if (inside(minus,*p)) return {Control::Minus,editingId_};
        if (inside(plus,*p)) return {Control::Plus,editingId_};
        if (inside(input,*p)) return {Control::Number,editingId_};
        if (inside(cancelBox,*p)) return {Control::Cancel,editingId_};
        if (inside(clearBox,*p) && original_>0) return {Control::Clear,editingId_};
        if (inside(apply,*p) && !overflow_ && draft_>0 && draft_!=original_) return {Control::Apply,editingId_};
        return {};
    }
    if (inside(exitBox,*p)) return {Control::Exit,{}};
    if (inside(tab(0),*p)) return {Control::Missing,{}};
    if (inside(tab(1),*p)) return {Control::Reserve,{}};
    if (inside(tab(2),*p)) return {Control::All,{}};
    if (inside(previous,*p) && offset_>0) return {Control::Up,{}};
    if (inside(next,*p) && offset_+pageSize<static_cast<int>(visible_.size())) return {Control::Down,{}};
    for (int i=0;i<pageSize && offset_+i<static_cast<int>(visible_.size());++i)
        if (inside(rowBox(i),*p)) return {Control::Item,rows[visible_[offset_+i]].id};
    return {};
}

UiTownNeeds::Action UiTownNeeds::activate(const Hit& item, std::span<const Row> rows) {
    switch (item.control) {
    case Control::Exit: open(); return {Kind::Close,{},0};
    case Control::Missing: change(Filter::Missing); break;
    case Control::Reserve: change(Filter::Reserve); break;
    case Control::All: change(Filter::All); break;
    case Control::Up: scroll(-pageSize); break;
    case Control::Down: scroll(pageSize); break;
    case Control::Item:
        if (const auto* row=find(rows,item.id)) {
            cancel();
            editingId_=row->id;
            original_=nonnegative(row->reserve);
            draft_=std::clamp(original_>0?original_:row->required,1,maxReserve);
        }
        break;
    case Control::Minus:
        if (overflow_) overflow_=false;
        else if (draft_>1) --draft_;
        replaceDigits_=true;
        break;
    case Control::Plus:
        if (!overflow_ && draft_<maxReserve) ++draft_;
        replaceDigits_=true;
        break;
    case Control::Number: overflow_=false; replaceDigits_=true; break;
    case Control::Cancel: cancel(); break;
    case Control::Apply:
    case Control::Clear: {
        const bool clear=item.control==Control::Clear;
        if (!editing() || (clear ? !original_ : overflow_ || draft_<=0 || draft_>maxReserve || draft_==original_)) break;
        Action result{clear?Kind::Clear:Kind::Set,editingId_,clear?0:draft_};
        cancel();
        return result;
    }
    case Control::None: break;
    }
    return {};
}

UiTownNeeds::Action UiTownNeeds::handle(const SDL_Event& event, std::span<const Row> rows,
                                        std::optional<SDL_FPoint> pointer) {
    if (event.type==SDL_EVENT_WINDOW_FOCUS_LOST || event.type==SDL_EVENT_WINDOW_MOUSE_LEAVE) {
        pressed_={}; wheel_=0;
        return {};
    }
    const bool wasEditing=editing();
    sync(rows);
    if (wasEditing && !editing()) return {};
    if (!editing() && (event.type==SDL_EVENT_MOUSE_MOTION || event.type==SDL_EVENT_MOUSE_BUTTON_DOWN))
        focusId_.clear();
    if (event.type==SDL_EVENT_MOUSE_BUTTON_DOWN) {
        pressed_=event.button.button==SDL_BUTTON_LEFT ? hit(rows,pointer) : Hit{};
        if (event.button.button==SDL_BUTTON_RIGHT && editing()) cancel();
        return {};
    }
    if (event.type==SDL_EVENT_MOUSE_BUTTON_UP && event.button.button==SDL_BUTTON_LEFT) {
        const auto old=std::exchange(pressed_,Hit{});
        if (old.control!=Control::None && old==hit(rows,pointer)) return activate(old,rows);
        return {};
    }
    if (event.type==SDL_EVENT_MOUSE_WHEEL) {
        pressed_={};
        if (!editing() && pointer && inside(sheet,*pointer) && std::isfinite(event.wheel.y)) {
            wheel_+=std::clamp(event.wheel.y,-32.f,32.f)*
                (event.wheel.direction==SDL_MOUSEWHEEL_FLIPPED?-1.f:1.f);
            const int steps=static_cast<int>(wheel_);
            wheel_-=static_cast<float>(steps);
            if (steps) scroll(-steps);
        }
        return {};
    }
    if (event.type!=SDL_EVENT_KEY_DOWN) return {};
    const auto key=event.key.key;
    const bool enter=key==SDLK_RETURN || key==SDLK_KP_ENTER;
    pressed_={};
    if (event.key.repeat && key!=SDLK_UP && key!=SDLK_DOWN && key!=SDLK_BACKSPACE) return {};
    if (key==SDLK_N || key==SDLK_ESCAPE) {
        if (editing() && key==SDLK_ESCAPE) { cancel(); return {}; }
        return activate({Control::Exit,{}},rows);
    }
    if (editing()) {
        if (enter) return activate({Control::Apply,{}},rows);
        if (key==SDLK_PLUS || key==SDLK_EQUALS || key==SDLK_KP_PLUS || key==SDLK_UP)
            return activate({Control::Plus,{}},rows);
        if (key==SDLK_MINUS || key==SDLK_KP_MINUS || key==SDLK_DOWN)
            return activate({Control::Minus,{}},rows);
        if (key==SDLK_BACKSPACE) {
            if (overflow_) overflow_=false;
            else draft_/=10;
            replaceDigits_=false;
        }
        int digit=-1;
        if (key>=SDLK_0 && key<=SDLK_9) digit=static_cast<int>(key-SDLK_0);
        if (key>=SDLK_KP_1 && key<=SDLK_KP_9) digit=1+static_cast<int>(key-SDLK_KP_1);
        if (key==SDLK_KP_0) digit=0;
        if (digit>=0) {
            if (replaceDigits_) { draft_=0; overflow_=false; }
            replaceDigits_=false;
            if (10*draft_+digit>maxReserve) overflow_=true;
            if (!overflow_) draft_=10*draft_+digit;
        }
        return {};
    }
    if (key==SDLK_LEFT || key==SDLK_RIGHT || key==SDLK_TAB) {
        const bool reverse=key==SDLK_LEFT || (key==SDLK_TAB && (event.key.mod&SDL_KMOD_SHIFT));
        change(static_cast<Filter>((static_cast<int>(filter_)+(reverse?2:1))%3));
    } else if (key==SDLK_PAGEUP || key==SDLK_PAGEDOWN) {
        scroll(key==SDLK_PAGEUP?-pageSize:pageSize);
    } else if (!visible_.empty() && (key==SDLK_UP || key==SDLK_DOWN || enter ||
                                     key==SDLK_HOME || key==SDLK_END)) {
        const int size=static_cast<int>(visible_.size());
        const auto iter=std::ranges::find_if(visible_,[&](auto i){return rows[i].id==focusId_;});
        const int current=static_cast<int>(iter-visible_.begin());
        if (enter) {
            if (current<size) return activate({Control::Item,focusId_},rows);
            const auto hover=hit(rows,pointer);
            if (hover.control==Control::Item) return activate(hover,rows);
            return activate({Control::Item,rows[visible_[offset_]].id},rows);
        }
        int index=current==size ? offset_ : current+(key==SDLK_DOWN?1:key==SDLK_UP?-1:0);
        if (key==SDLK_HOME) index=0;
        if (key==SDLK_END) index=size-1;
        index=std::clamp(index,0,size-1);
        offset_=std::clamp(offset_,index-pageSize+1,index);
        focusId_=rows[visible_[index]].id;
    }
    return {};
}

namespace {
using Color=SDL_Color;
constexpr Color ink{25,24,22,255}, paper{50,47,42,255}, edge{109,95,78,255};
constexpr Color bright{238,226,202,255}, faint{186,177,158,255}, brass{228,185,119,255};
constexpr Color rust{202,115,94,255}, mint{159,204,181,255}, shadow{15,15,14,255};
constexpr Color hoverFill{78,69,55,255}, disabled{133,125,112,255};

struct Paint {
    SDL_Renderer* r;
    UiTextRenderer& text;
    std::optional<SDL_FPoint> pointer;
    SDL_FColor old{};
    SDL_BlendMode blend{};
    bool pixels;

    Paint(SDL_Renderer* renderer, UiTextRenderer& type, std::optional<SDL_FPoint> pos)
        :r(renderer),text(type),pointer(pos),pixels(type.pixelStyle()) {
        SDL_GetRenderDrawColorFloat(r,&old.r,&old.g,&old.b,&old.a);
        SDL_GetRenderDrawBlendMode(r,&blend);
        SDL_SetRenderDrawBlendMode(r,SDL_BLENDMODE_BLEND);
        text.setPixelStyle(true);
    }
    ~Paint() {
        text.setPixelStyle(pixels);
        SDL_SetRenderDrawBlendMode(r,blend);
        SDL_SetRenderDrawColorFloat(r,old.r,old.g,old.b,old.a);
    }
    void color(Color c) { SDL_SetRenderDrawColor(r,c.r,c.g,c.b,c.a); }
    void fill(Rect b, Color c) { color(c); SDL_RenderFillRect(r,&b); }
    void rim(Rect b, Color c) { color(c); SDL_RenderRect(r,&b); }
    bool over(Rect b) const { return pointer && inside(b,*pointer); }
    void label(Rect b,std::string_view str,Color c,int size=18,
               UiTextAlign align=UiTextAlign::Left,int lines=1) {
        if (str.empty()) return;
        color(c);
        if (size>12 && text.measure(str,size)>b.w) size=12;
        const float dy=std::max(0.f,std::floor((b.h-size*1.4f)*.5f));
        if (lines==1 || text.measure(str,size)<=b.w) {
            b.y+=dy; b.h-=dy;
        }
        text.renderBox(r,b,str,{size,align,lines});
    }
    void button(Rect b,std::string_view str,bool enabled=true,bool primary=false) {
        const bool hover=enabled && over(b);
        const Color active=primary && enabled ? (hover?bright:brass) : (hover?hoverFill:ink);
        fill(b,active);
        rim(b,hover?bright:(enabled?edge:paper));
        label(b,str,!enabled?disabled:primary?ink:hover?brass:bright,18,UiTextAlign::Center);
    }
    void panel(Rect b) {
        fill({b.x+6,b.y+8,b.w,b.h},{0,0,0,136});
        fill(b,ink); rim(b,edge);
        const Rect leaf{b.x+8,b.y+6,b.w-14,b.h-12};
        fill(leaf,paper); rim(leaf,{74,68,59,255});
        fill({b.x+10,b.y+8,15,b.h-16},{41,38,34,255});
        fill({b.x+28,b.y+8,1,b.h-16},edge);
        for (float y:{b.y+42,b.y+b.h*.5f-4,b.y+b.h-50}) {
            fill({b.x+12,y-3,11,13},shadow);
            fill({b.x-3,y+2,22,6},shadow);
            fill({b.x-3,y,22,4},edge);
            fill({b.x-2,y,19,1},faint);
        }
    }
    void pencil(float x,float y,Color c) {
        for (int i=0;i<9;++i) fill({x+i,y+9-i,4,4},c);
        fill({x-1,y+11,2,3},c);
        fill({x+10,y-2,4,3},c);
    }
    void chevron(Rect b,bool up,bool enabled) {
        if (enabled && over(b)) fill(b,hoverFill);
        rim(b,enabled?edge:ink);
        for (int i=0;i<7;++i) {
            const float y=b.y+16+(up?i-3:3-i);
            for (int sign:{-1,1}) fill({b.x+20+sign*i,y,3,3},enabled?brass:disabled);
        }
    }
};
} // namespace

void UiTownNeeds::draw(SDL_Renderer* renderer, UiTextRenderer& text, std::span<const Row> rows,
                       std::optional<SDL_FPoint> pointer) {
    if (!renderer) return;
    sync(rows);
    const bool zh=text.language()==UiLanguage::SimplifiedChinese;
    Paint p(renderer,text,editing()?std::nullopt:pointer);
    using enum UiTextAlign;
    p.fill({0,0,1280,720},{8,9,8,162});
    p.panel(sheet);
    p.fill({288,100,5,32},rust);
    p.label({306,96,300,44},zh?"物资清单":"Supply list",bright,24);
    if (p.over(exitBox)) p.fill(exitBox,hoverFill);
    for (int i=0;i<13;++i) {
        const Color c=p.over(exitBox)?bright:faint;
        p.fill({992.f+i,108.f+i,3,3},c);
        p.fill({1004.f-i,108.f+i,3,3},c);
    }
    constexpr std::array<const char*,3> cn{"缺口","储备","全部物资"};
    constexpr std::array<const char*,3> en{"Needed","Reserves","All items"};
    p.fill({288,193,736,1},edge);
    for (int i=0;i<3;++i) {
        const auto box=tab(i);
        const bool selected=i==static_cast<int>(filter_);
        if (selected || p.over(box)) p.fill(box,selected?ink:hoverFill);
        if (selected) p.fill({box.x,191,box.w,3},brass);
        p.label(box,(zh?cn:en)[i],selected?brass:bright,18,Center);
    }
    const int total=static_cast<int>(visible_.size());
    p.label({820,154,196,40},std::to_string(total)+(zh?" 项":" items"),faint,12,Right);
    p.fill({288,202,736,38},ink);
    p.label({314,202,242,38},zh?"物品":"Item",faint);
    constexpr std::array<const char*,4> columnsZh{"基地","随身","目标","还缺"};
    constexpr std::array<const char*,4> columnsEn{"Base","Carried","Target","Short"};
    constexpr std::array<float,4> ends{648,754,860,966};
    for (int j=0;j<4;++j)
        p.label({ends[j]-96,202,96,38},(zh?columnsZh:columnsEn)[j],faint,18,Right);

    const auto hot=editing()?Hit{}:hit(rows,pointer);
    for (int i=0;i<pageSize;++i) {
        const Rect b=rowBox(i);
        p.fill({b.x,b.y+b.h-1,b.w,1},{70,64,55,255});
        if (offset_+i>=total) continue;
        const auto& row=rows[visible_[offset_+i]];
        const int need=missing(row);
        const bool focused=focusId_.empty()?hot.id==row.id:focusId_==row.id;
        if (focused) {
            p.fill({b.x,b.y,b.w,b.h-1},hoverFill);
            p.fill({b.x,b.y+4,3,b.h-8},brass);
        }
        if (row.reserve>0) {
            p.fill({300,b.y+13,7,14},brass);
            p.fill({302,b.y+24,3,3},focused?hoverFill:paper);
        }
        p.label({314,b.y,236,b.h},row.name,focused?brass:bright);
        const std::array<int,4> values{nonnegative(row.base),nonnegative(row.carried),target(row),need};
        for (int j=0;j<4;++j) {
            const Color c=j==3 && need ? brass : j==1 && values[j]?mint:values[j]?bright:disabled;
            p.label({ends[j]-96,b.y,96,b.h},values[j]?std::to_string(values[j]):"—",c,18,Right);
        }
        p.pencil(988,b.y+14,focused?brass:faint);
    }
    if (!total) {
        p.fill({288,244,736,320},paper);
        const char* message=filter_==Filter::Missing ? (zh?"暂无缺口":"No shortage") :
            filter_==Filter::Reserve ? (zh?"尚未设置储备":"No reserve targets") :
            (zh?"暂无可选物资":"No items available");
        p.label({288,366,736,60},message,faint,18,Center);
    }
    if (total>pageSize) {
        const float h=std::max(12.f,std::floor(320.f*pageSize/total));
        p.fill({1028,244,4,320},ink);
        p.fill({1028,244+std::round((320-h)*offset_/(total-pageSize)),4,h},edge);
    }
    p.fill({288,576,736,1},edge);
    p.label({288,588,410,36},!total?(zh?"N  收起":"N  Close"):zh?"N  收起       Enter  编辑储备":"N  Close       Enter  Edit reserve",faint,12);
    if (total>pageSize) {
        p.label({714,588,186,36},std::to_string(offset_+1)+" - "+
            std::to_string(std::min(total,offset_+pageSize))+" / "+std::to_string(total),faint,12,Right);
        p.chevron(previous,true,offset_>0);
        p.chevron(next,false,offset_+pageSize<total);
    }
    if (!editing()) return;
    const auto* row=find(rows,editingId_);
    if (!row) return;
    p.pointer=pointer;
    p.fill({0,0,1280,720},{8,9,8,190});
    p.panel(editor);
    p.label({436,204,404,50},row->name,bright,24,Left,2);
    p.fill({436,260,404,1},edge);
    p.label({436,272,180,40},zh?"实际需求":"Required",faint);
    p.label({648,272,192,40},std::to_string(nonnegative(row->required)),bright,18,Right);
    p.label({436,336,116,44},zh?"储备目标":"Reserve",bright);
    p.button(minus,"-",draft_>1);
    p.button(plus,"+",!overflow_ && draft_<maxReserve);
    p.fill(input,ink); p.rim(input,overflow_?rust:brass);
    p.label(input,overflow_?"> 9999":std::to_string(draft_),overflow_?rust:brass,24,Center);
    if (overflow_ || !draft_) {
        p.label({436,394,404,38},zh?"储备范围  1 - 9999":"Reserve range  1 - 9999",rust,18,Right);
    } else {
        const Row preview{{},{},row->base,row->carried,row->required,draft_};
        p.label({436,394,404,38},(zh?"目标  ":"Target  ")+std::to_string(target(preview))+
            (zh?"       还缺  ":"       Short  ")+std::to_string(missing(preview)),faint,18,Right);
    }
    p.fill({436,444,404,1},edge);
    p.button(clearBox,zh?"清除储备":"Clear",original_>0);
    p.button(cancelBox,zh?"取消":"Cancel");
    p.button(apply,zh?"保存":"Save",!overflow_ && draft_>0 && draft_!=original_,true);
}
