#include "ui_field_item_info.h"
#include "ui_text_renderer.h"
#include "profile_state.h"
#include "item_definition.h"

#include <algorithm>
#include <cmath>
#include <string_view>
#include <utility>

namespace ui_field_item_info {
namespace {
constexpr SDL_Color paper{240,229,205,255}, ink{28,26,23,255}, brass{242,194,112,255};
void rect(SDL_Renderer* r,SDL_FRect b,SDL_Color c) {
    if(b.w<=0 || b.h<=0) return;
    SDL_SetRenderDrawColor(r,c.r,c.g,c.b,c.a);
    SDL_RenderFillRect(r,&b);
}

bool inside(SDL_FRect b,SDL_FRect v) {
    return b.w>0 && b.h>0 && b.x>=v.x && b.y>=v.y &&
           b.x+b.w<=v.x+v.w && b.y+b.h<=v.y+v.h;
}

// Same 12-pixel strike as the kit. Only the text is fitted; item coordinates
// and pointer space never change. No ellipsis or truncation of a distinguishing suffix.
constexpr float minimumScale=.75f;
void label(SDL_Renderer* r,UiTextRenderer& text,std::string_view name,SDL_FRect b,bool right) {
    const float width=text.measure(name,12);
    if(width<=0 || b.w<width*minimumScale) return;
    const float scale=std::min({1.f,b.w/width,b.h/12.f});
    const float x=right?b.x+b.w-std::ceil(width*scale):b.x;
    float sx{},sy{};
    SDL_GetRenderScale(r,&sx,&sy);
    SDL_Rect old{};
    const bool clipped=SDL_RenderClipEnabled(r);
    if(clipped) SDL_GetRenderClipRect(r,&old);
    // Keep a parent clip even if a tighter scissor than the page is in force.
    SDL_SetRenderScale(r,sx*scale,sy);
    if(clipped) {
        const int x0=int(std::ceil(old.x/scale));
        const SDL_Rect remapped{x0,old.y,int(std::floor((old.x+old.w)/scale))-x0,old.h};
        SDL_SetRenderClipRect(r,&remapped);
    }
    SDL_SetRenderDrawColor(r,paper.r,paper.g,paper.b,255);
    text.renderBox(r,{std::round(x/scale),std::round(b.y)-3,width+1,18},
                   name,{12,UiTextAlign::Left,1});
    SDL_SetRenderScale(r,sx,sy);
    if(clipped) SDL_SetRenderClipRect(r,&old);
}
} // namespace

Known project(const AssetRecord& asset,const ItemDefinition& def,std::string name,
              std::optional<unsigned> shortfall) {
    Known item{std::move(name),{},{},shortfall};
    if(def.maximumCharges) item.count=asset.remainingCharges;
    else if(asset.quantity>1) item.count=asset.quantity;
    if(asset.currentMaximumDurability)
        item.durability=static_cast<float>(asset.currentDurability)/static_cast<float>(asset.currentMaximumDurability);
    return item;
}

Layout layout(UiTextRenderer& text,SDL_FRect b,const Known& item) {
    Layout out{};
    if(b.w<24 || b.h<24) return out;
    const bool mark=item.shortfall.value_or(0)>0;
    const float left=b.x+2, right=b.x+b.w-2, bottom=b.y+b.h-2;
    const float rail=item.durability?3.f:0.f;
    const float h=12;
    const auto w=text.measure(item.name,12);
    const bool narrow=mark && w*minimumScale>right-left-8;
    const float titleWidth=narrow?b.w-5:right-left-(mark?8.f:0.f);
    out.title={narrow?b.x+1:left,b.y+2,std::min(titleWidth,w),h};
    if(mark) out.badge=narrow?SDL_FRect{b.x+b.w-4,b.y+2,3,8}:SDL_FRect{right-6,b.y+2,6,8};
    if(item.durability) out.rail={left,bottom-2,right-left,2};
    out.fits=w>0 && w*minimumScale<=titleWidth;
    if(item.count) {
        const auto digits=std::to_string(*item.count);
        const float valueWidth=text.measure(digits,12);
        const float cw=std::min(right-left,std::ceil(valueWidth*h/12.f));
        out.counter={right-cw,bottom-rail-h,cw,h};
        out.fits=out.fits && cw>=minimumScale*valueWidth;
    }
    // Retain the full centre for the icon; only the tight lower-right digit
    // backing can overlap it. The name and condition rail are always outside.
    const float top=out.title.y+h+1;
    out.art={b.x+1,top,b.w-2,bottom-top-rail};
    return out;
}

void detail::overlay(SDL_Renderer* r,UiTextRenderer& text,const Known& item,const Layout& l,
                     SDL_FRect v,SDL_FRect b) {
    SDL_FColor color{};
    SDL_GetRenderDrawColorFloat(r,&color.r,&color.g,&color.b,&color.a);
    SDL_BlendMode blend{};
    SDL_GetRenderDrawBlendMode(r,&blend);
    SDL_SetRenderDrawBlendMode(r,SDL_BLENDMODE_BLEND);
    if(inside(l.title,v)) label(r,text,item.name,l.title,false);
    if(inside(l.badge,v)) {
        const auto a=l.badge;
        const float side=a.w<4?1.f:2.f;
        rect(r,{a.x,a.y,a.w,a.h-2},brass);
        rect(r,{a.x,a.y+a.h-2,side,2},brass);
        rect(r,{a.x+a.w-side,a.y+a.h-2,side,2},brass);
        rect(r,{a.x+1,a.y+1,a.w-2,1},ink);
    }
    if(item.count && inside(l.counter,v)) {
        const auto c=l.counter;
        rect(r,{c.x-1,c.y-1,c.w+2,c.h+2},{23,22,20,213});
        label(r,text,std::to_string(*item.count),c,true);
    }
    if(item.durability && std::isfinite(*item.durability) && l.rail.w>0) {
        auto track=l.rail;
        rect(r,track,{83,61,52,255});
        const float f=std::clamp(*item.durability,0.f,1.f);
        track.w=std::round(track.w*f);
        rect(r,track,f<.25f?SDL_Color{240,143,127,255}:SDL_Color{134,160,153,255});
    }
    // A cut edge gets a short centre stroke, never a second title or corner badge.
    if(v.h>=14) {
        const float y=std::floor(v.y+v.h*.5f)-3;
        if(v.x>b.x) rect(r,{v.x,y,1,6},paper);
        if(v.x+v.w<b.x+b.w) rect(r,{v.x+v.w-1,y,1,6},paper);
    }
    if(v.w>=14) {
        const float x=std::floor(v.x+v.w*.5f)-3;
        if(v.y>b.y) rect(r,{x,v.y,6,1},paper);
        if(v.y+v.h<b.y+b.h) rect(r,{x,v.y+v.h-1,6,1},paper);
    }
    SDL_SetRenderDrawBlendMode(r,blend);
    SDL_SetRenderDrawColorFloat(r,color.r,color.g,color.b,color.a);
}
} // namespace ui_field_item_info
