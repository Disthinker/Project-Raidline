#include "town_supply_weather.h"

#include "texture.h"
#include "town_supply_aging.h"
#include "world_clock.h"

#include <SDL3/SDL.h>
#include <SDL3_image/SDL_image.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <string>
#include <vector>

namespace {
constexpr int fps = 60;
constexpr int visitFrames = 18 * fps;
constexpr int dayTicks = static_cast<int>(kWorldMinutesPerDay) * fps;
constexpr int glassLeft = 181, glassTop = 92, width = 128, height = 29;
constexpr int cells = width * height;
constexpr std::array panes{181,208,257,284};
struct Cue { int frame, x, y, side; };
// enemy/contacts.json and audio/events.json use the same 60 Hz frame starts.
constexpr Cue cues[]{{165,289,106,0},{240,303,106,1},{390,303,104,1},
                     {530,273,106,0},{600,261,106,-1},{810,261,108,-1}};
constexpr int indexOf(int x,int y) { return x-glassLeft + (y-glassTop)*width; }
int paneAt(int x,int y)
{
    if (y<glassTop || y>=glassTop+height) return -1;
    for (const int a : panes)
        if (x>=a && x<a+(a==208 ? 24 : 25)) return a;
    return -1;
}

bool aperture(float x,float y)
{
    constexpr Vec2 hole[]{{189,104},{193,102},{196,105},{201,105},{196,108},
                          {195,110},{190,113},{191,109},{187,108}};
    bool inside = false;
    for (int i=0,j=8;i<9;j=i++) {
        const auto a=hole[i], b=hole[j];
        if ((a.y>y)!=(b.y>y) && x<(b.x-a.x)*(y-a.y)/(b.y-a.y)+a.x) inside=!inside;
    }
    return inside;
}

std::uint32_t mix(std::uint32_t n)
{
    n=(n^(n>>16))*0x7feb352dU;
    n=(n^(n>>15))*0x846ca68bU;
    return n^(n>>16);
}
float clamp(float n) { return std::clamp(n,0.F,1.F); }
float smooth(float n) { n=clamp(n); return n*n*(3.F-2.F*n); }
float noise(std::uint32_t n) { return static_cast<float>(mix(n)>>8)/16777216.F; }
int nearest(float f) { return static_cast<int>(std::floor(f+.5F)); }
struct Random {
    std::uint32_t state;
    float operator()() {
        state^=state<<13; state^=state>>17; state^=state<<5;
        return static_cast<float>(state>>8)/16777216.F;
    }
};
using town_supply_aging::field;

struct Pose { int x,y,index; };
struct Drop {
    float x,y,m,lock,phase,grip,speed{},age{};
    int firstY{}, markX{}, markY{}, seed{};
};
struct Trail { int x,y,life,age{}; };
struct Streak { float x,y,vx,vy,alpha; int length; };
struct Cell { bool glass{}; float coat{},earth{}; };
struct Trace { float clear{}, bank{}, silt{}, tip{}, seal{}; };
using Traces = std::array<Trace,cells>;

// first, inclusive / last, exclusive. The shop has its own forecast, not a
// gameplay change to the global world clock or a weather-dependent save.
struct Interval { int begin{},end{},next{}; };
Interval period(std::uint32_t day,int today,bool visitor)
{
    const auto seed=mix(day ^ (visitor ? 13265U : 490779U));
    int begin=day ? static_cast<int>(mix(seed)%41)*fps : visitor ? 0 : 8*fps;
    for (unsigned i=0;;++i) {
        const int duration=visitor ? visitFrames :
            (!day && !i ? 30 : 18+static_cast<int>(mix(seed+2*i)%34))*fps;
        const int end=begin+duration;
        if (end>dayTicks-9*fps) return {dayTicks,dayTicks,dayTicks};
        const int rest=visitor ? 12+static_cast<int>(mix(seed+2*i+1)%35)
                               : 22+static_cast<int>(mix(seed+2*i+1)%55);
        if (today<end+rest*fps) return {begin,end,std::min(dayTicks,end+rest*fps)};
        begin=end+rest*fps;
    }
}
}

struct TownSupplyWeather::State {
    std::array<Pose,visitFrames> poses{};
    std::vector<Texture> sprites;
    Texture glassLayer;
    SDL_Renderer *renderer{};
    std::array<Cell,cells> mask{};
    Traces washed{}, sediment{};
    std::array<float,2> transmission{1,1};
    std::array<SDL_Color,cells> pixels{};
    std::vector<Drop> drops;
    std::vector<Trail> trails;
    std::vector<Streak> streaks;
    Random beads{313903}, rain{13265};
    std::uint64_t ticks{},lastMinute{};
    double remainder{};
    bool started{},hall{};
    int pose{-1},runoff{};
    float wet{},wind{},age{},dry{},remaining{};
    Interval shower{};
    std::uint64_t stormStart{}, lastHistory{};
    int beadX{},beadY{};

    bool glass(int x,int y) const {
        return paneAt(x,y)>=0 && mask[indexOf(x,y)].glass;
    }
    bool read(SDL_Renderer *r,const std::filesystem::path &root);
    void forecast();
    void seekWater();
    void section(Traces &,int x,int y,int size,float amount,int seed);
    void endMark(Traces &,int x,int y,float amount);
    void history();
    void updateWater();
    void film();
    void mark(int x,int y,std::uint32_t rgb,float a);
};

bool TownSupplyWeather::State::read(SDL_Renderer *r,const std::filesystem::path &root)
{
    if (!r) return false;
    const auto enemy=root/"enemy";
    std::ifstream input(enemy/"timeline.json");
    if (!input) return false;
    const auto data=nlohmann::json::parse(input,nullptr,false);
    if (!data.is_object() || !data.contains("timeline") || data.at("timeline").size()!=poses.size() ||
        data.value("turn",0)!=494 || data.value("fps",0)!=fps) return false;
    const auto &track=data.at("timeline");
    // Identical poses occur at several positions. Load each authored pose
    // once, retaining the original placement for every frame.
    for (int i=0;i<visitFrames;++i) {
        const auto &row=track.at(i);
        if (!row.is_array() || row.size()!=3) return false;
        auto &f=poses[i];
        f={row.at(0).get<int>(),row.at(1).get<int>(),row.at(2).get<int>()};
        if (f.index<0 || f.index>=visitFrames || f.x<0 || f.x>334 || f.y<0 || f.y>273) return false;
        if (static_cast<int>(sprites.size())<=f.index) sprites.resize(f.index+1);
        auto &texture=sprites[f.index];
        if (texture.valid()) continue;
        const auto file=std::to_string(10000+i).substr(1)+".png";
        const auto path=(enemy/"frames"/(i<494 ? "right":"left")/file).u8string();
        texture=Texture{IMG_LoadTexture(r,reinterpret_cast<const char *>(path.c_str()))};
        if (!texture.valid() || texture.get()->w!=56 || texture.get()->h!=48 ||
            !SDL_SetTextureScaleMode(texture.get(),SDL_SCALEMODE_NEAREST) ||
            !SDL_SetTextureBlendMode(texture.get(),SDL_BLENDMODE_BLEND)) return false;
    }
    const auto path=(root/"art"/"base.png").u8string();
    std::unique_ptr<SDL_Surface,decltype(&SDL_DestroySurface)> base{
        IMG_Load(reinterpret_cast<const char *>(path.c_str())),SDL_DestroySurface};
    if (!base || base->w!=334 || base->h!=273) return false;
    constexpr std::array cracks{0xf8fff6,0xc5e6e9,0xa2c4ca,0x82a9b3,0x5d7e88,0x374e5b,0x8faaaa};
    for (int y=glassTop;y<glassTop+height;++y) for (int x=glassLeft;x<glassLeft+width;++x) {
        const int pane=paneAt(x,y);
        if (pane<0) continue;
        if (pane==181) {
            Uint8 red{},green{},blue{},alpha{};
            if (!SDL_ReadSurfacePixel(base.get(),x,y,&red,&green,&blue,&alpha)) return false;
            if (aperture(x+.5F,y+.5F) ||
                std::ranges::find(cracks,red*65536+green*256+blue)!=cracks.end()) continue;
        }
        auto &c=mask[indexOf(x,y)];
        c.glass=true;
        const float large=field(x,y,9,7,3334), stain=field(x,y,4,8,127);
        const float cloud=nearest(9*(.56F*large+.32F*stain+.12F*field(x,y,3,3,166)))/9.F;
        const float edge=clamp((5-std::min({x-pane,pane+(pane==208?23:24)-x,y-glassTop})+(cloud-.5F)*4)/5);
        const float sill=clamp((y-114+large*4)/6);
        c.coat=std::min(.92F,nearest(10*(.31F+.49F*cloud+.19F*edge+.16F*sill))/10.F);
        c.earth=nearest(7*(.7F*cloud+.3F*stain))/7.F;
    }
    glassLayer=Texture{SDL_CreateTexture(r,SDL_PIXELFORMAT_RGBA32,SDL_TEXTUREACCESS_STREAMING,width,height)};
    renderer=r;
    return glassLayer.valid() && SDL_SetTextureBlendMode(glassLayer.get(),SDL_BLENDMODE_BLEND) &&
        SDL_SetTextureScaleMode(glassLayer.get(),SDL_SCALEMODE_NEAREST);
}

void TownSupplyWeather::State::forecast()
{
    const int today=static_cast<int>(ticks%dayTicks);
    const auto day=static_cast<std::uint32_t>(ticks/dayTicks);
    const auto visit=period(day,today,true);
    pose=today>=visit.begin && today<visit.end ? today-visit.begin : -1;
    shower=period(day,today,false);
    const auto start=ticks-today+shower.begin;
    if (stormStart!=start) {
        stormStart=start;
        // The shortest dry interval is longer than all active drops. Seed
        // each shower independently so a reload need only replay one storm.
        const auto seed=day || shower.begin!=8*fps ? mix(static_cast<std::uint32_t>(start)) : 0U;
        rain={13265U ^ seed}; beads={313903U ^ seed};
        drops.clear(); trails.clear(); streaks.clear();
        washed.fill({});
    }
    dry=clamp((today-shower.end)/290.F);
    remaining=1-smooth(float(today-shower.end)/std::max(1,shower.next-shower.end));
    const int since=today-shower.begin;
    runoff=today>=shower.end ? std::max(0,180-(today-shower.end)) : 0;
    const float t=static_cast<float>(today)/fps;
    wind=44.F*std::sin(t*.82F)+17.F*std::cos(t*1.57F+.6F)+6.F*std::sin(t*3.6F);
    const float intensity=.73F+.14F*std::sin(t*.67F)+.11F*std::sin(t*1.32F);
    wet=since>=0 && today<shower.end ? intensity*smooth(since/78.F)*smooth((shower.end-today)/95.F) : 0.F;
}

void TownSupplyWeather::State::seekWater()
{
    stormStart=0;
    lastHistory=0;
    forecast();
    if (!renderer || ticks<=stormStart) return;
    const auto target=ticks;
    // Reconstruct actual runoff and dry edges, without replaying visitor
    // sounds. A drop lives <=8.4 s, its last visible trail <0.6 s.
    const auto end=std::min(target,stormStart+(shower.end-shower.begin)+9*fps);
    for (ticks=stormStart+1; ticks<=end; ++ticks) {
        forecast();
        updateWater();
    }
    ticks=target;
    forecast();
}

void TownSupplyWeather::State::section(Traces &t,int x,int y,int size,float amount,int seed)
{
    if (!glass(x,y)) return;
    const int lit=seed%2?x-1:x+size, dim=seed%2?x+size:x-1;
    const float chalk=field(x,y,4,5,seed+212), edge=field(x,y,4,3,seed+540);
    for (int i=0;i<size;++i) if (glass(x+i,y)) {
        auto &v=t[indexOf(x+i,y)].clear;
        v=std::max(v,amount);
    }
    if (chalk>.23F && glass(lit,y)) {
        auto &v=t[indexOf(lit,y)].bank;
        v=std::max(v,amount*(.66F+.4F*chalk));
    }
    if (field(x,y,5,2,seed+417)>.35F && edge>.31F && glass(dim,y)) {
        auto &v=t[indexOf(dim,y)].silt;
        v=std::max(v,amount*(.45F+.41F*edge));
    }
}

void TownSupplyWeather::State::endMark(Traces &t,int x,int y,float amount)
{
    constexpr const char *shape[]={".h.","hco","lco",".o."};
    for (int j=0;j<4;++j) for (int i=0;i<3;++i) {
        const int u=x+i-1,v=y+j-1;
        if (!glass(u,v)) continue;
        auto &cell=t[indexOf(u,v)];
        switch (shape[j][i]) {
        case 'h': cell.tip=std::max(cell.tip,amount); break;
        case 'l': cell.tip=std::max(cell.tip,.62F*amount); break;
        case 'o': cell.seal=std::max(cell.seal,amount); break;
        case 'c': cell.clear=std::max(cell.clear,1.15F*amount); break;
        }
    }
}

// A heavier bead in the first shower of each day leaves a longer-lived
// mineral trail. Evaluate that same path on the live pane and on restore.
// The review's hand-picked storm dates aren't part of the game's weather.
void TownSupplyWeather::State::history()
{
    if (!age) return;
    const auto day=ticks/dayTicks;
    const auto first=period(static_cast<std::uint32_t>(day),0,false);
    const auto stopped=day*dayTicks+first.begin+9*fps;
    const auto key=std::min(ticks,stopped)+1;
    if (lastHistory==key) return;
    lastHistory=key;
    sediment.fill({});
    beadY=0;
    for (std::uint64_t i=day>20?day-20:0; i<=day; ++i) {
        const auto date=static_cast<std::uint32_t>(i);
        const auto start=i*dayTicks+period(date,0,false).begin+3*fps;
        if (start>ticks) continue;
        const auto seed=mix(date+8423);
        const int x=panes[seed%4]+3+int(mix(seed+1)%18), y=93+int(mix(seed+2)%6);
        const int length=9+int(mix(seed+3)%10);
        const int step=static_cast<int>(std::min<std::uint64_t>((ticks-start)/9,length));
        for (int j=0;j<=step;++j) {
            const int col=x+nearest(1.27F*std::sin(j*.39F+float(seed%43)));
            if (!glass(col,y+j)) break;
            const float span=11+9*mask[indexOf(col,y+j)].earth;
            const float amount=.84F*clamp(1-float(i==day?0:day-i)/span);
            if (amount<=0) continue;
            section(sediment,col,y+j,1+int(j>length/2),amount,x*67+y);
            if (j==length) endMark(sediment,col,y+j,amount);
            else if (j==step && i==day) { beadX=col; beadY=y+j; }
        }
    }
}

void TownSupplyWeather::State::updateWater()
{
    for (auto &s:streaks) {s.x+=s.vx/fps;s.y+=s.vy/fps;}
    std::erase_if(streaks,[](const auto &s){return s.y>130.F;});
    if (wet>0.F) {
        for (int i=static_cast<int>(wet*2.8F+rain());i>0;--i)
            streaks.push_back({170+154*rain(),89-4*rain(),wind*(.5F+.44F*rain()),157+123*rain(),
                .18F+.45F*rain(),3+static_cast<int>(5*rain())});
        for (int k=0;k<2;++k) {
            if (beads()>wet*.2F || drops.size()>=32) continue;
            const float x=(k?257:181)+beads()*51,y=92+std::pow(beads(),1.55F)*25;
            if (!glass(nearest(x),nearest(y))) continue;
            const float m=beads();
            drops.push_back({x,y,.32F+.82F*m*m,.25F+std::pow(beads(),1.6F)*3.8F,
                             beads()*6.28F,.56F+.5F*beads()});
        }
    }
    for (int i=static_cast<int>(drops.size())-1;i>=0;--i) {
        auto &a=drops[i];
        a.age+=1.F/fps; a.lock-=1.F/fps;
        a.m+=wet*(.0027F+.0022F*std::sin(.92F*a.age+a.phase))-(wet>0.F ? .00032F : .0051F);
        for (std::size_t j=i+1;j<drops.size();) {
            const auto &b=drops[j];
            const float dx=b.x-a.x,dy=b.y-a.y;
            if (dx*dx+dy*dy>(a.m+b.m)*1.13F) {++j;continue;}
            const float q=b.m/(a.m+b.m),x=a.x+q*dx,y=a.y+q*dy;
            if (!glass(nearest(x),nearest(y))) {++j;continue;}
            a.x=x;a.y=y;a.m=std::min(2.6F,a.m+b.m);a.speed=std::max(a.speed,b.speed);
            a.lock=std::min(a.lock,.065F);
            drops.erase(drops.begin()+j);
        }
        if (a.lock<=0 || a.m>1.56F || a.age>5.5F) {
            a.speed=std::lerp(a.speed,std::max(3.F,5.F+std::max(0.F,a.m-a.grip)*20+
                5*std::sin(a.age*5+a.phase)),.12F);
            const int x=nearest(a.x),y=nearest(a.y);
            a.x+=(1.4F*std::sin(a.y*.51F+a.phase)+.003F*wind)/fps;
            a.y+=a.speed/fps;
            if (a.speed>4 && a.m>.42F) {
                trails.push_back({x,y,12+static_cast<int>(beads()*24)});
                if (a.m>.56F && glass(x,y)) {
                    if (!a.firstY) { a.firstY=a.markY=y; a.seed=x*67+y; }
                    for (int row=a.markY+1;row<=y;++row)
                        section(washed,x,row,a.m>1.12F?2:1,clamp((a.m-.18F)*.92F)*clamp((row-a.firstY)*.56F),a.seed);
                    a.markX=x; a.markY=y;
                }
                a.m-=.0037F;
            }
            if (a.speed>9 && a.m<.9F && beads()<.02F) {a.speed=0;a.lock=.1F+beads()*.55F;}
        }
        if (a.m<.16F || a.age>8.4F || !glass(nearest(a.x),nearest(a.y))) {
            if (a.markY-a.firstY>=4 && a.markY<=117 && a.seed%3==0)
                endMark(washed,a.markX,a.markY,.68F);
            drops.erase(drops.begin()+i);
        }
    }
    for (auto &t : trails) ++t.age;
    std::erase_if(trails,[](const auto &t){return t.age>=t.life;});
}

void TownSupplyWeather::State::mark(int x,int y,std::uint32_t rgb,float a)
{
    if (a<.009F || !glass(x,y)) return;
    auto &d=pixels[indexOf(x,y)];
    a=clamp(a);
    const float old=d.a*(1.F-a)/255.F, alpha=a+old;
    const auto channel=[&](int shift,Uint8 previous) {
        return static_cast<Uint8>(nearest((((rgb>>shift)&255)*a+previous*old)/alpha));
    };
    d={channel(16,d.r),channel(8,d.g),channel(0,d.b),static_cast<Uint8>(nearest(255*alpha))};
}

void TownSupplyWeather::State::film()
{
    history();
    pixels.fill({});
    std::array<float,2> blocked{};
    for (int y=glassTop;y<glassTop+height;++y) for (int x=glassLeft;x<glassLeft+width;++x) {
        const auto j=indexOf(x,y);
        const auto &c=mask[j];
        if (!c.glass) continue;
        const auto &t=washed[j], &old=sediment[j];
        const float trace=t.clear*remaining;
        const float clean=std::max(old.clear*(1-.6F*trace),trace);
        const float bank=std::max(old.bank*(1-trace),t.bank*remaining*(.76F+.24F*dry))*(1-.92F*clean);
        const float silt=std::max(old.silt*(1-trace),t.silt*remaining*(.55F+.45F*dry))*(1-.96F*clean);
        const float fog=clamp(age*(c.coat+.05F)*(1-.95F*clean));
        blocked[x>=257]+=.88F*fog;
        const bool actor=pose>=0 && x>=257;
        const unsigned v=static_cast<unsigned>(141+49*c.earth);
        mark(x,y,((v+9)<<16)|((v+1)<<8)|(v-16),fog*(actor?.70F:1.F));
        mark(x,y,0xf8ebc5,1.09F*age*bank);
        mark(x,y,0x6c634f,.92F*age*silt);
        mark(x,y,0xf7eece,age*std::max(t.tip*remaining,old.tip*(1-trace)));
        mark(x,y,0x574f3f,.95F*age*std::max(t.seal*remaining,old.seal*(1-trace)));
        mark(x,y,0x324658,wet*.24F);
    }
    // Count the opening in the denominator but never coat a crack or hole.
    transmission={1-blocked[0]/(49*height),1-blocked[1]/(50*height)};
    if (age && beadY) {
        mark(beadX,beadY+1,0x12202c,.75F);
        mark(beadX,beadY,0xe2f4fe,.88F);
    }
    for (const auto &s : streaks)
        for (int j=0;j<s.length;++j)
            mark(nearest(s.x-j*s.vx/s.vy),nearest(s.y)-j,0xd6e8ef,s.alpha*std::pow(1.F-float(j)/s.length,.79F));
    for (const auto &t : trails) mark(t.x,t.y,0xc8e5ef,.115F*(1.F-float(t.age)/t.life));
    for (const auto &a : drops) {
        const int x=nearest(a.x), y=nearest(a.y), h=a.m<.65F?1:a.m<1.18F?2:3;
        const float b=clamp(std::min(a.age*6,a.m*1.56F));
        mark(x,y+h,0x12202c,.75F*b);
        if (h>=2) {
            mark(x+1,y+1,0x11283c,.56F*b);
            mark(x,y,0xaacdda,.58F*b);
        }
        mark(x,y+h-1,0xe2f4fe,.88F*b);
    }
    for (const auto &cue : cues) {
        const int a=pose-cue.frame;
        if (!cue.side || a<0 || a>=12) continue;
        const float gain=std::pow(1-a/12.F,1.55F);
        const int offset=nearest(1.2F*std::cos(1.37F*a)*std::exp(-.112F*a));
        const int side=cue.side;
        const auto glint=[&](int x,int y,std::uint32_t rgb,float alpha) {
            if (paneAt(x,y)==paneAt(cue.x,cue.y)) mark(x,y,rgb,gain*alpha);
        };
        for (int j=0;j<26;++j) {
            const int u=cue.x-side*(10+j/3+offset);
            if (j!=11 && j!=12) {
                glint(u,93+j,0xd7edf1,.21F);
                glint(u+side,93+j,0x142329,.15F);
            }
            if ((j+1)%7<5) glint(cue.x-side*(4+j/4+offset),93+j,0xecfaff,.14F);
        }
        for (int j=0;j<5;++j) {
            const int u=cue.x-side*(j-2);
            glint(u,cue.y-3-j%3,0xecfaff,.52F-.04F*j);
            glint(u,cue.y+3-j/2,0xb6d4dc,.27F);
        }
        glint(cue.x,cue.y,0xecfaff,.7F);
        glint(cue.x,cue.y+1,0xd7edf1,.43F);
        glint(cue.x-side,cue.y,0xd7edf1,.33F);
    }
    SDL_UpdateTexture(glassLayer.get(),nullptr,pixels.data(),width*static_cast<int>(sizeof(SDL_Color)));
}

TownSupplyWeather::TownSupplyWeather() = default;
TownSupplyWeather::~TownSupplyWeather() = default;

bool TownSupplyWeather::load(SDL_Renderer *renderer,const std::filesystem::path &root)
{
    auto state=std::make_unique<State>();
    try {
        if (!state->read(renderer,root)) return false;
    } catch (const nlohmann::json::exception &) {
        return false;
    }
    state_=std::move(state);
    return true;
}

void TownSupplyWeather::resetTimeline() noexcept
{
    if (!state_) return;
    // Keep the atlas and glass target. The next positive tick seeks the
    // restored minute even if the previous survey stopped at that minute.
    auto &s = *state_;
    s.started = s.hall = false;
    s.pose = -1;
    s.wet = 0.F;
    s.runoff = 0;
    s.transmission = {1.F, 1.F};
}
void TownSupplyWeather::clear() { state_.reset(); }
float TownSupplyWeather::rain() const { return state_ ? state_->wet : 0.F; }
float TownSupplyWeather::glassTransmission(int window) const
{
    return state_ && window>=0 && window<2 ? state_->transmission[window] : 1.F;
}
int TownSupplyWeather::frame() const { return state_ ? state_->pose : -1; }

TownSupplyWeatherEvents TownSupplyWeather::advance(float dt,std::uint64_t worldMinutes,bool inHall)
{
    TownSupplyWeatherEvents event;
    if (!std::isfinite(dt) || dt<=0.F) return event;
    if (!state_) state_=std::make_unique<State>();
    auto &s=*state_;
    const bool seek=!s.started || worldMinutes<s.lastMinute || worldMinutes-s.lastMinute>1;
    const bool arrival=!s.hall && inHall;
    s.hall=inHall;
    if (seek) {
        // Pre-founding surveys deliberately freeze world time. Anchor once
        // at load/time skips and use unpaused simulation time between them.
        const auto elapsed=worldMinutes>=kInitialWorldMinute ? worldMinutes-kInitialWorldMinute : worldMinutes;
        s.ticks=(elapsed%(kWorldMinutesPerDay*36500))*fps;
        s.started=true;
        s.remainder=0;
    }
    const float age=1.F-std::pow(1.F-clamp(float(worldMinutes/kWorldMinutesPerDay)/59.F),1.37F);
    const bool aged=age!=s.age;
    s.age=age;
    s.lastMinute=worldMinutes;
    s.remainder+=double(dt)*fps;
    // A discontinuous seek must not replay audio or simulate an unbounded
    // backlog. Reconstruct just the current shower at its absolute phase.
    const bool jump=dt>1.F;
    if (jump) {
        s.ticks+=static_cast<std::uint64_t>(std::fmod(std::floor(s.remainder),double(dayTicks)*36500));
        s.remainder-=std::floor(s.remainder);
    }
    if (seek || jump) s.seekWater();
    const int steps=static_cast<int>(s.remainder+1e-6);
    s.remainder-=steps;
    for (int i=0;i<steps;++i) {
        ++s.ticks;
        s.forecast();
        if (s.renderer) s.updateWater();
        if (!inHall || jump) continue;
        for (const auto &cue : cues) if (s.pose==cue.frame)
            event={cue.side!=0,cue.side==0,s.ticks};
    }
    if (s.renderer && inHall && (steps || seek || jump || arrival || aged)) s.film();
    return event;
}

void TownSupplyWeather::drawIndoor(SDL_Renderer *renderer) const
{
    if (!state_ || !state_->hall || !renderer || renderer!=state_->renderer) return;
    const auto &s=*state_;
    if (s.pose>=0) {
        const auto &f=s.poses[s.pose];
        // Texture source clipping respects an existing scope/render-target
        // clip and leaves the two-cell mullion completely untouched.
        for (const int left : {257,284}) {
            const int x=std::max(f.x,left), y=std::max(f.y,glassTop);
            const int w=std::min(f.x+56,left+25)-x,h=std::min(f.y+48,glassTop+height)-y;
            if (w<=0 || h<=0) continue;
            const SDL_FRect src{float(x-f.x),float(y-f.y),float(w),float(h)};
            const SDL_FRect dst{float(2*x),float(2*y),float(2*w),float(2*h)};
            SDL_RenderTexture(renderer,s.sprites[f.index].get(),&src,&dst);
        }
    }
    const SDL_FRect strip{glassLeft*2.F,glassTop*2.F,width*2.F,height*2.F};
    SDL_RenderTexture(renderer,s.glassLayer.get(),nullptr,&strip);
}

void TownSupplyWeather::drawStreet(SDL_Renderer *renderer,Vec2 door) const
{
    if (!state_ || !renderer || renderer!=state_->renderer) return;
    const auto &s=*state_;
    if (s.wet<=0 && !s.runoff) return;
    const int tick=static_cast<int>(s.ticks%dayTicks);
    // Same crop and origin as TownSupplyArt::drawStreet. Only the four
    // gutter sites on this facade survive the crop of the reference street.
    struct Site { int x,y,ground,gap,salt; };
    constexpr Site sites[]{{95,55,126,37,102},{142,55,129,23,222},
                           {215,55,128,41,91},{276,55,125,29,43}};
    SDL_BlendMode mode{};
    SDL_Color color{};
    SDL_GetRenderDrawBlendMode(renderer,&mode);
    SDL_GetRenderDrawColor(renderer,&color.r,&color.g,&color.b,&color.a);
    SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_BLEND);
    const auto stamp=[&](int x,int y,int w,float a,bool shade=false) {
        if (a<.01F || x< -46 || x+w>418 || y< -114 || y>152 || w<=0) return;
        const SDL_FRect rect{door.x+2.F*(x-186),door.y-58+2.F*(y-110),w*2.F,2};
        const auto alpha=static_cast<Uint8>(nearest(clamp(a)*255));
        if (shade) SDL_SetRenderDrawColor(renderer,39,55,62,alpha);
        else SDL_SetRenderDrawColor(renderer,210,231,238,alpha);
        SDL_RenderFillRect(renderer,&rect);
    };
    const float load=s.runoff ? smooth(s.runoff/180.F) : smooth(s.wet/.48F);
    const float residue=s.runoff ? smooth((s.runoff-20)/160.F) : smooth(s.wet/.14F);
    // The actual through road runs north of the entrance. Keep each pair
    // of broken light/dark rims inside its own shallow patch on the asphalt.
    // Integer world anchors make lens and ordinary redraws sample the same rain.
    struct Pool { int x,y,rx,ry; };
    constexpr Pool pools[]{{315,-83,57,10},{48,-96,43,7},{185,-80,50,6}};
    for (const auto &[x,y,rx,ry]:pools) {
        const auto coast=[&](int row) {
            const float dy=static_cast<float>(row)/ry;
            return std::abs(row)<ry ? nearest(rx*std::sqrt(1.F-dy*dy)*(.78F+.22F*noise(x+row))) : 0;
        };
        for (int row=1-ry;row<ry;++row) {
            const int span=coast(row);
            stamp(x-span,y+row,span*2,load*(.16F+.14F*noise(x-row)),true);
            stamp(x-span+1,y+row,span/2,load*.14F);
        }
        for (int birth=tick/9;birth>=0 && tick-9*birth<28;--birth) {
            const unsigned id=static_cast<unsigned>(x+birth*227);
            const int dx=nearest((noise(id)-.5F)*1.5F*rx);
            const int dy=nearest((noise(id+1)-.5F)*ry);
            const int age=tick-9*birth;
            const float r=1.1F+.5F*age-.004F*age*age;
            const float fade=residue*std::pow(1.F-age/28.F,1.28F);
            const int count=static_cast<int>(std::ceil(3.85F*r+3));
            for (int j=0;j<count;++j) {
                const float phi=6.283185F*j/count;
                const float sn=std::sin(phi);
                const int u=dx+nearest(std::cos(phi)*r),v=dy+nearest(r*sn/2.24F);
                if (std::abs(u)>=coast(v)) continue;
                const float glint=fade*(.28F+.72F*sn*sn)*(.78F+.22F*std::sin(3*phi+birth));
                const int inside=v-(sn>0?1:-1);
                if (std::abs(u)<coast(inside)) stamp(x+u,y+inside,1,glint*.46F,true);
                stamp(x+u,y+v,1,glint*.84F);
            }
        }
    }
    for (const auto &[sx,sy,ty,gap,salt] : sites) {
        const auto shift=salt%gap;
        for (int n=(tick-68-shift)/gap;n<=(tick+9-shift)/gap;++n) {
            const auto id=static_cast<unsigned>(n*457)^static_cast<unsigned>(salt*9127);
            const int birth=n*gap+shift+static_cast<int>(gap*.69F*noise(id));
            const int flight=16+static_cast<int>(7*noise(id+1));
            const float t=float(birth)/fps,u=float(birth+flight)/fps;
            const float drift=44*(std::sin(.82F*u)-std::sin(.82F*t))+
                17*(std::cos(1.57F*u+.6F)-std::cos(1.57F*t+.6F))+
                6*(std::sin(3.6F*u)-std::sin(3.6F*t));
            const int x=sx+nearest(.16F*drift+5*noise(id+2)-2.5F);
            const int y=ty+static_cast<int>(5*noise(id+3))-2;
            const float flow=smooth((load-.65F*noise(id+4))/.23F);
            for (int i=0;i<=(noise(id+5)<.21F ? 1:0);++i) {
                const int a=tick-birth-6*i;
                if (a< -8 || a>flight+32) continue;
                const float gain=(.88F+.12F*noise(id+7))*(i?.61F:1.F)*flow*residue;
                if (a<0) {
                    for (int j=0;j<=((a+8)/3);++j) stamp(sx,sy+j,1,(.49F+a*.054F)*gain);
                } else if (a<flight) {
                    const float q=float(a)/flight;
                    const int cx=sx+nearest((x-sx)*std::pow(q,1.72F)),cy=sy+nearest((y-sy)*q*q);
                    const int length=2+nearest(3*q);
                    for (int j=0;j<length;++j) stamp(cx,cy-j,1,gain*.79F*(1.F-float(j)/length));
                } else {
                    const int age=a-flight,rx=1+age/3,ry=1+age/10;
                    const float fade=gain*(1.F-age/32.F);
                    stamp(x-rx,y,2,fade*.47F);stamp(x+rx,y,2,fade*.44F);
                    stamp(x-rx/2,y+ry,rx,fade*.27F);stamp(x,y-ry,rx/2+1,fade*.31F);
                    if (age<10) for (int j=0;j<5;++j) {
                        const float angle=j*1.257F+salt+n;
                        const float h=age*(1.48F+.32F*std::cos(angle*3.1F)-.173F*age);
                        if (h>=0) stamp(x+nearest(std::cos(angle)*age*.83F),y-nearest(h),1,.7F*fade);
                    }
                }
            }
        }
    }
    // Confine rain to the west-street approach and the store.
    if (s.wet>.02F) for (int i=0;i<151;++i) {
        const float speed=2.6F+1.7F*noise(i+912);
        const float y=std::fmod(tick*speed+noise(i+432)*270,270.F)-114.F;
        const int x=static_cast<int>(458*noise(i+9137))-43;
        for (int j=0;j<5;++j)
            stamp(x+nearest((y-80-j)*s.wind/(speed*fps)),nearest(y)-j,1,s.wet*(.53F-j*.10F));
    }
    SDL_SetRenderDrawColor(renderer,color.r,color.g,color.b,color.a);
    SDL_SetRenderDrawBlendMode(renderer,mode);
}
