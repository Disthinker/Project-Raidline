#include "ui_town_survival.h"
#include "ui_foundation.h"
#include "player_survival.h"
#include <utility>
#include "ui_text_renderer.h"

#include <algorithm>
#include <cmath>

namespace ui_town_survival {
namespace {
struct IconSpec { const char* id; const char* file; };
constexpr std::array<IconSpec,2> provisions{{
    {"item.loot.canned_meal","meal.png"},
    {"item.loot.sealed_water","water.png"}
}};
constexpr SDL_Color amber{236,184,108,255}, blue{115,196,223,255}, mint{136,206,164,255};
constexpr SDL_Color alert{255,123,93,255}, pale{247,232,194,255};
constexpr std::array<SDL_Color,3> normal{amber,blue,mint};

// Eight two-unit columns. A highlight and solid silhouette remain legible over the street.
using Shape = std::array<std::string_view,8>;
constexpr std::array<Shape,3> icons{{
    {"+.+.+..+","#.#.#.++","#####.##",".###..##","..#...##","..#....#","..#....#","..#....#"},
    {"...++...","...##...","..+###..",".+#####.",".#+####.",".#+####.",".######.","..####.."},
    {"....+++.","...###..","..###...",".######.","...###..","...##...","..##....","..#....."}
}};

int percent(int value) noexcept { return std::clamp(value,0,100); }

struct DrawState {
    SDL_Renderer* r;
    UiTextRenderer& text;
    SDL_FColor color{};
    SDL_BlendMode blend{};
    bool pixel;
    DrawState(SDL_Renderer* renderer,UiTextRenderer& labels)
      : r(renderer), text(labels), pixel(labels.pixelStyle()) {
        SDL_GetRenderDrawColorFloat(r,&color.r,&color.g,&color.b,&color.a);
        SDL_GetRenderDrawBlendMode(r,&blend);
        SDL_SetRenderDrawBlendMode(r,SDL_BLENDMODE_BLEND);
    }
    ~DrawState() {
        text.setPixelStyle(pixel);
        SDL_SetRenderDrawBlendMode(r,blend);
        SDL_SetRenderDrawColorFloat(r,color.r,color.g,color.b,color.a);
    }
};

void block(SDL_Renderer* r,float x,float y,float w,float h,SDL_Color c) {
    if(w<=0 || h<=0) return;
    const SDL_FRect b{x,y,w,h};
    SDL_SetRenderDrawColor(r,c.r,c.g,c.b,c.a);
    SDL_RenderFillRect(r,&b);
}

void symbol(SDL_Renderer* r,float x,float y,const Shape& rows,SDL_Color tint) {
    for(auto row:rows) {
        float u=x;
        for(char mark:row) {
            if(mark!='.') block(r,u,y,2,2,mark=='+'?pale:tint);
            u+=2;
        }
        y+=2;
    }
}

void meter(SDL_Renderer* r,SDL_FRect b,std::size_t index,Reading reading,int cap,bool focus) {
    const SDL_Color color=reading.low?alert:normal[index];
    const float y=b.y+13, x=b.x+27, width=b.w-32;
    symbol(r,b.x+4,b.y+8,icons[index],normal[index]);
    block(r,x-1,y-1,width+2,8,{8,13,15,255});
    block(r,x,y,width,6,{55,68,70,255});
    const auto pixels=[width](int value) {
        if(value<=0) return 0.f;
        if(value>=100) return width;
        return std::clamp(std::round(value*width/100.f),1.f,width-1.f);
    };
    const float filled=pixels(reading.value), limit=pixels(cap);
    // Keep current and ceiling independent, including a newly lowered recovery limit.
    block(r,x,y,filled,6,color);
    block(r,x,y+4,filled,2,{10,16,14,64});
    if(limit<width) {
        const float start=std::max(filled,limit);
        block(r,x+start,y,width-start,6,{43,37,35,255});
        for(float j=0;j<6;++j)
            for(float k=start+5-j;k<width;k+=6)
                block(r,x+k,y+j,std::min(2.f,width-k),1,{151,118,90,255});
        block(r,x+limit-1,y-2,2,10,pale);
    }
    if(reading.low) {
        // Exclamation outside the fill also signals zero, without relying on red.
        block(r,x-5,y-2,2,6,alert);
        block(r,x-5,y+6,2,2,pale);
    }
    if(focus) block(r,b.x+4,b.y+27,b.w-9,1,color);
}

Layout makeLayout(float x,float y,bool inKit) noexcept {
    const float extra=inKit?24.f:0.f;
    const float a=62+extra, c=84+extra;
    const SDL_FRect strip{x,y,8+2*a+c,32};
    return {strip,{x,inKit?y+32:y-30,strip.w,inKit?22.f:26.f},
        {{{x+4,y,a,32},{x+4+a,y,a,32},{x+4+2*a,y,c,32}}},inKit};
}
} // namespace

bool isProvisionIcon(std::string_view id) noexcept {
    return std::any_of(provisions.begin(),provisions.end(),
                       [id](const auto& spec){return id==spec.id;});
}

bool loadInventoryIcons(SDL_Renderer* r,const std::filesystem::path& assetRoot,
                        std::map<ItemDefinitionId,Texture>& icons) {
    if (!r) return false;
    const auto dir=assetRoot/"maps/town_survival/v1/art";
    std::map<ItemDefinitionId,Texture> staged;
    for (const auto& spec:provisions) {
        const ItemDefinitionId id{spec.id};
        if (icons.contains(id))
            return SDL_SetError("Duplicate inventory icon for %s",spec.id);
        auto image=loadInventoryTexture(r,dir/spec.file);
        float w{},h{};
        if (!image.valid() || !SDL_GetTextureSize(image.get(),&w,&h) || w!=64 || h!=64)
            return SDL_SetError("Missing or invalid 64x64 inventory icon: %s",spec.file);
        staged.emplace(id,std::move(image));
    }
    icons.merge(staged);
    return true;
}

Status project(const PlayerSurvival& s) noexcept {
    // Visual warnings only. Use the unrounded values, including the current
    // recovery limit instead of the food target immediately after eating.
    const auto value=[](double n){return static_cast<int>(std::lround(std::clamp(n,0.,100.)));};
    return {{value(s.satiety),s.satiety<20.},
            {value(s.water),s.water<20.},
            {value(s.stamina),s.stamina<30.},
            value(townStaminaLimit(s))};
}

Layout hud(SDL_FRect vitals,SDL_FRect visibleCondition) noexcept {
    auto out=makeLayout(vitals.x,vitals.y-40,false);
    if(SDL_HasRectIntersectionFloat(&out.strip,&visibleCondition) ||
       SDL_HasRectIntersectionFloat(&out.tooltip,&visibleCondition))
        out=makeLayout(vitals.x,visibleCondition.y-40,false);
    return out;
}

Layout kit() noexcept {
    // field.rcss leaves x=558..985 between location and the HP/weight block.
    return makeLayout(664,24,true);
}

std::optional<Meter> hover(const Layout& layout,SDL_FPoint p) noexcept {
    for(std::size_t i=0;i<layout.cells.size();++i)
        if(SDL_PointInRectFloat(&p,&layout.cells[i])) return static_cast<Meter>(i);
    return std::nullopt;
}

std::string statusText(const Status& s,Meter m,UiLanguage language) {
    const bool zh=language==UiLanguage::SimplifiedChinese;
    const Reading v=m==Meter::Satiety?s.satiety:m==Meter::Water?s.water:s.stamina;
    const char* name=m==Meter::Satiety?(zh?"饱食":"Satiety"):
                     m==Meter::Water?(zh?"水分":"Water"):(zh?"体力":"Stamina");
    std::string label=std::string(name)+" "+std::to_string(percent(v.value))+"/100";
    if(m==Meter::Stamina && s.recoverable<100)
        label+=(zh?"  可恢复至 ":"  Recovery cap ")+std::to_string(percent(s.recoverable));
    else if(v.low)
        label+=zh?"  偏低":"  Low";
    return label;
}

std::string_view command(Use use,UiLanguage language) noexcept {
    const bool zh=language==UiLanguage::SimplifiedChinese;
    return use==Use::Eat?(zh?"食用":"Eat"):(zh?"饮用":"Drink");
}

void drawDutyMemo(SDL_Renderer* r,UiTextRenderer& text,SDL_FRect bounds)
{
    constexpr std::array<std::string_view,4> zh{
        "值班交接记录","值班室的枪支已统一转入装备室。","外勤人员领走了大部分弹药。","柜里还剩一把手枪和几发子弹。"};
    constexpr std::array<std::string_view,4> en{
        "Duty handover","All guns moved to the equipment room.","Patrols took most of the ammunition.","One pistol and a few rounds remain."};
    const auto &lines=text.language()==UiLanguage::SimplifiedChinese ? zh : en;
    const DrawState saved(r,text);
    text.setPixelStyle(true);
    for (std::size_t i=0;i<lines.size();++i) {
        SDL_SetRenderDrawColor(r,i?235:230,i?222:196,i?196:149,255);
        const SDL_FRect line{bounds.x,bounds.y+24.f*i,bounds.w,24.f};
        text.renderBox(r,line,lines[i],{i?14:16,UiTextAlign::Left,1});
    }
}

void draw(SDL_Renderer* r,UiTextRenderer& text,const Layout& layout,const Status& status,
          std::optional<SDL_FPoint> pointer) {
    if(!r || layout.strip.w<=0 || layout.strip.h<=0) return;
    const DrawState saved(r,text);
    const auto selected=pointer?hover(layout,*pointer):std::nullopt;
    if(!layout.inKit) uiFinalPanel(r,layout.strip);
    const std::array<Reading,3> values{status.satiety,status.water,status.stamina};
    for(std::size_t i=0;i<values.size();++i)
        meter(r,layout.cells[i],i,values[i],i==2?status.recoverable:100,selected==static_cast<Meter>(i));
    if(!selected) return;
    const auto b=layout.tooltip;
    if(!layout.inKit) uiFinalPanel(r,b);
    text.setPixelStyle(true);
    const auto label=statusText(status,*selected,text.language());
    const SDL_FRect line{b.x+4,b.y+(layout.inKit?1.f:4.f),b.w-8,18};
    SDL_SetRenderDrawColor(r,239,233,217,255);
    text.renderBox(r,line,label,{12,UiTextAlign::Center,1});
}
} // namespace ui_town_survival
