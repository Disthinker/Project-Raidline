#include "vfx_ignition.h"

#include "raid_space_spatial_index.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <numbers>
#include <span>

namespace {
constexpr SDL_Color palette[]{
    {193,97,49,255}, {251,180,83,255}, {255,235,163,255}, {255,250,216,255},
    {155,65,43,255}, {195,76,42,255}, {227,104,48,255}, {245,145,62,255},
    {255,193,88,255}, {255,227,142,255}, {255,240,184,255}
};
struct Paint { Uint8 shade{}, alpha{}; bool operator==(const Paint &) const = default; };

// Measured native ink bounds plus one pixel of headroom, right/bottom exclusive.
struct Extent { int left, top, right, bottom; };
constexpr Extent extent(bool barrel)
{
    return barrel ? Extent{-31,-69,39,2} : Extent{-22,-21,24,12};
}

Paint flash(int frame, float x, float y)
{
    const float t=frame/6.F;
    x+=1;
    y=(y+5+2*t)*1.25F;
    const float angle=std::atan2(y,x);
    const float rim=1+.15F*std::sin(5*angle+.6F)+.12F*std::sin(7*angle-.4F)+.08F*std::cos(3*angle);
    const float pulse=std::max(0.F,std::sin(std::numbers::pi_v<float>*t));
    const float radius=(13+10*std::pow(pulse,.8F))*(1-.48F*t);
    const float n=std::sqrt(x*x+y*y)/(rim*radius);
    if (n>=1) return {};
    return {static_cast<Uint8>(n<.28F ? 3 : n<.48F ? 2 : n<.76F ? 1 : 0),
            static_cast<Uint8>(std::lround(255*(1-.75F*t*t)))};
}

// The eight lobes of the approved 60 Hz film overlap in a single density
// field. Only their final palette runs survive after a frame has been sampled.
struct Lobe { float x,y,delay,vx,up,radius; };
constexpr Lobe lobes[]{
    {-3,1,0,-9,42,13}, {1,-2,0,19,62,15}, {7,-7,1,61,89,13}, {-8,-5,2,-36,73,11},
    {2,-10,3,10,121,11}, {10,-3,4,68,58,10}, {-7,-2,4,-41,46,9}, {9,-9,6,70,114,9}
};
struct Plume {
    struct Fold { float x,y,scale,twist,fade,q,index; };
    Fold folds[std::size(lobes)]{};
    int count{};
    float time;

    explicit Plume(int frame) : time(frame/60.F)
    {
        for (int i=0;i<8;++i) {
            const auto &l=lobes[i];
            const float a=time-l.delay/60.F, q=a/(.33F+.022F*(i%4));
            if (q<0 || q>=1) continue;
            const float grow=(.52F+1.12F*std::pow(std::sin(std::numbers::pi_v<float>*q),.69F))*(1-.36F*q);
            folds[count++]={l.x+l.vx*a+5*std::sin(a*8+i)*a,-15+l.y-l.up*a,1/(l.radius*grow),
                            .36F*std::sin(i+.2F+q*3),1-std::pow(q,1.2F),q,static_cast<float>(i)};
        }
    }

    Paint sample(float x,float y) const
    {
        float density=0,heat=0;
        for (int i=0;i<count;++i) {
            const auto &f=folds[i];
            const float v=(y-f.y)*f.scale/1.08F, u=(x-f.x)*f.scale+f.twist*v;
            const float body=1-u*u-v*v;
            if (body<=-.35F) continue;
            const float roll=.23F*std::sin(u*3.1F+v*2+f.index+f.q*4)+.12F*std::sin(v*5-u*2+f.q*5);
            const float field=std::max(0.F,body+roll)*f.fade;
            density+=field;
            heat+=field*(.96F-.40F*f.q+.16F*v-.06F*f.index);
        }
        if (density==0) return {};
        const float ripple=.07F*std::sin(.29F*x+.17F*y+time*11)+.055F*std::sin(.21F*y-.13F*x-time*15);
        const float fold=.13F*std::sin(.31F*x+.16F*y+time*12+.8F*std::sin(.30F*y+time*6));
        const float strength=density+ripple+fold*std::min(1.F,density);
        if (strength<=.21F) return {};
        const float tone=heat/(density+.08F)+.36F*std::min(density,2.F)-.42F*time+fold;
        constexpr float thresholds[]{.42F,.68F,.89F,1.13F,1.41F,1.70F};
        Uint8 shade=4;
        for (float edge:thresholds) if (tone>edge) ++shade;
        // Quantise the feather only, keeping a bounded number of colour batches.
        const float coverage=std::round(12*std::min((strength-.21F)*6,1.F))/12.F;
        return {shade,static_cast<Uint8>(255*coverage*std::clamp((.45F-time)*10,0.F,1.F))};
    }
};

// Native-scale trajectories from the two art-preview seeds (37 and 71).
struct Fleck { float vx,vy,vz,size,phase,spin; };
constexpr Fleck chips[]{
    {72.16274F, 1.33788F, 82.57186F, 7.20960F, 5.24363F, 0.27032F},
    {84.49811F, 18.76008F, 75.65743F, 3.53928F, 4.29110F, 1.81203F},
    {60.21209F, 30.19047F, 91.68213F, 5.21939F, 6.02945F, 8.48261F},
    {2.34728F, 28.14018F, 40.78675F, 4.44293F, 2.26890F, 3.68915F},
    {-49.63628F, 40.29985F, 84.21771F, 5.86540F, 0.21398F, 0.47994F},
    {-70.74708F, 28.39916F, 35.67637F, 6.27891F, 5.71910F, -7.76500F},
    {-64.50875F, 5.64610F, 62.09422F, 3.79643F, 5.40720F, 4.10448F},
    {-78.68533F, -11.03351F, 90.35526F, 6.49749F, 3.20872F, 7.49149F},
    {-64.98702F, -23.97304F, 90.21615F, 5.40618F, 1.33852F, 2.12049F},
    {-48.25287F, -36.11316F, 77.87101F, 3.01269F, 4.07509F, -7.41246F},
    {15.07955F, -36.46243F, 37.26787F, 7.99665F, 0.40321F, -6.18679F},
    {48.99376F, -27.59343F, 75.84299F, 5.37014F, 3.62246F, 0.78529F},
    {71.34317F, -16.56618F, 88.48007F, 5.14491F, 3.27058F, 7.48639F},
};
constexpr Fleck cinders[]{
    {119.58851F, -2.79233F, 35.65296F, 7.91429F, 5.16577F, 8.98236F},
    {69.95223F, 16.65231F, 39.21482F, 3.96901F, 0.15196F, 3.45128F},
    {48.36878F, 50.15614F, 93.57175F, 4.74662F, 1.04803F, -2.74186F},
    {-18.86318F, 47.14572F, 49.61389F, 3.74366F, 5.58200F, -1.13331F},
    {-135.23432F, 27.25529F, 86.12538F, 4.24863F, 0.92809F, -4.56139F},
    {-109.70820F, -3.44254F, 57.93840F, 3.08715F, 2.20587F, -1.93051F},
    {-76.59667F, -15.63546F, 57.74992F, 5.07991F, 3.10330F, 1.18135F},
    {-17.59418F, -34.63893F, 42.30645F, 4.51581F, 1.35724F, 1.36138F},
    {27.99331F, -34.54514F, 42.29783F, 6.75515F, 3.92062F, 2.21803F},
    {119.45363F, -29.17279F, 37.70139F, 3.94383F, 2.96378F, 3.61714F},
};

void drawDebris(SDL_Renderer *renderer,Vec2 origin,int frame,bool barrel,bool front,
                const RaidSpaceBlockerIndex &walls,const std::function<bool(Vec2)> &visible)
{
    const float t=frame/60.F;
    const std::span<const Fleck> flecks=barrel ? std::span<const Fleck>{cinders} : std::span<const Fleck>{chips};
    for (const Fleck &p:flecks) {
        if ((p.vy>=0)!=front) continue;
        const float z=(barrel ? 19.F : 3.F)+p.vz*t-233*t*t;
        if (z<=0) continue;
        const Vec2 ground{origin.x+p.vx*(1-std::exp(-2*t))*.5F,origin.y+p.vy*t};
        if ((visible && !visible(ground)) || !walls.hasLineOfSight(origin,ground)) continue;
        const float a=p.phase+p.spin*t, length=p.size*(barrel ? .83F : .62F);
        const float dx=std::cos(a)*length, dy=std::sin(a)*length;
        const auto vertex=[&](float x,float y) {
            const SDL_FColor color=barrel ? SDL_FColor{.318F,.263F,.227F,1} : SDL_FColor{.271F,.286F,.267F,1};
            return SDL_Vertex{{std::round(ground.x+x),std::round(ground.y-z+y)},color,{}};
        };
        const SDL_Vertex corners[]{vertex(-dx,-dy),vertex(-dy*.38F,dx*.38F),vertex(dx,dy),vertex(dy*.26F,-dx*.26F)};
        if (std::ranges::any_of(corners,[&](const SDL_Vertex &v) {
            const Vec2 point{v.position.x+.5F,v.position.y+.5F};
            return !walls.hasLineOfSight(origin,point) || (visible && !visible(point));
        })) continue;
        constexpr int indices[]{0,1,2,0,2,3};
        SDL_RenderGeometry(renderer,nullptr,corners,4,indices,6);
        const auto edge=barrel ? (t<.15F ? SDL_Color{214,145,92,255} : SDL_Color{137,116,96,255})
                               : (t<.08F ? SDL_Color{214,198,162,255} : SDL_Color{147,147,134,255});
        SDL_SetRenderDrawColor(renderer,edge.r,edge.g,edge.b,255);
        SDL_RenderLine(renderer,corners[0].position.x,corners[0].position.y,corners[1].position.x,corners[1].position.y);
    }
}
} // namespace

int VfxIgnition::cell(const Burst &b)
{
    const int frame=b.frame();
    if (frame>=(b.barrel ? kPlumeFrames : kFlashFrames)) return -1;
    return frame+(b.barrel ? kFlashFrames : 0);
}

void VfxIgnition::prepare(const Burst &b)
{
    const int index=cell(b);
    if (index<0 || !film_[index].empty()) return;
    auto &runs=film_[index];
    const int frame=b.frame();
    const Plume plume(frame);
    const auto [left,top,right,bottom]=extent(b.barrel);
    for (int y=top;y<bottom;++y) {
        Paint last{};
        int start=left;
        for (int x=left;x<=right;++x) {
            const float px=static_cast<float>(x),py=static_cast<float>(y);
            const Paint next=x==right ? Paint{} : (b.barrel ? plume.sample(px,py) : flash(frame,px,py));
            if (next==last) continue;
            if (last.alpha) runs.push_back({static_cast<std::int16_t>(start),static_cast<std::int16_t>(y),
                static_cast<std::int16_t>(x-start),last.shade,last.alpha});
            last=next;
            start=x;
        }
    }
    std::ranges::sort(runs,{},[](Run r){return (r.shade<<8)+r.alpha;});
}

void VfxIgnition::accept(std::uint64_t id,Vec2 point,bool barrel)
{
    if (!id || !std::isfinite(point.x) || !std::isfinite(point.y)) return;
    if (barrel) {
        if (!barrels_.insert(id).second) return;
    } else {
        if (id<=lastGrenade_) return;
        lastGrenade_=id;
    }
    if (bursts_.size()==kBurstLimit) bursts_.erase(bursts_.begin());
    prepare(bursts_.emplace_back(Burst{point,barrel}));
}

void VfxIgnition::advance(float dt)
{
    if (!(dt>0) || !std::isfinite(dt)) return;
    for (auto &b:bursts_) b.seconds+=dt;
    // Last visible fleck hits the ground after sample 25 or 32 respectively.
    std::erase_if(bursts_,[](const Burst &b){return b.seconds*60.0+1.e-5 >= (b.barrel ? 33 : 26);});
    for (const auto &b:bursts_) prepare(b);
}

void VfxIgnition::clear()
{
    bursts_.clear();
    lastGrenade_=0;
    barrels_.clear();
}

void VfxIgnition::draw(SDL_Renderer *renderer,const RaidSpaceBlockerIndex &walls,
                       const std::function<bool(Vec2)> &visible,bool foreground) const
{
    if (!renderer || bursts_.empty()) return;
    SDL_BlendMode blend{};
    SDL_FColor previous{};
    SDL_GetRenderDrawBlendMode(renderer,&blend);
    SDL_GetRenderDrawColorFloat(renderer,&previous.r,&previous.g,&previous.b,&previous.a);
    SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_BLEND);
    for (const auto &b:bursts_) {
        if (visible && !visible(b.origin)) continue;
        const int frame=b.frame(), index=cell(b);
        const float opacity=foreground ? .78F*std::pow(std::max(0.F,1-frame/(b.barrel ? 13.F : 7.F)),1.4F) : 1.F;
        if (index>=0 && opacity>0) {
            const Vec2 o=b.origin;
            const auto [left,top,right,bottom]=extent(b.barrel);
            const bool clip=std::ranges::any_of(walls.allBlockerBounds(),[&](Rect r) {
                return r.position.x<o.x+right && r.position.x+r.size.x>o.x+left &&
                       r.position.y<o.y+bottom && r.position.y+r.size.y>o.y+top;
            });
            SDL_FRect batch[128];
            int count=0;
            auto flush=[&] {
                if (count) SDL_RenderFillRects(renderer,batch,count);
                count=0;
            };
            Paint color{};
            for (const auto &run:film_[index]) {
                const Paint next{run.shade,run.alpha};
                if (next!=color) {
                    flush();
                    color=next;
                    const auto ink=palette[color.shade];
                    SDL_SetRenderDrawColor(renderer,ink.r,ink.g,ink.b,static_cast<Uint8>(std::lround(color.alpha*opacity)));
                }
                const auto strip=[&](int x,int width) {
                    if (count==128) flush();
                    batch[count++]={o.x+x,o.y+run.y,static_cast<float>(width),1};
                };
                if (!clip) {
                    strip(run.x,run.width);
                    continue;
                }
                int start=run.x;
                const int end=run.x+run.width;
                for (int x=start;x<end;++x) {
                    const Vec2 point{o.x+x+.5F,o.y+run.y+.5F};
                    if (walls.hasLineOfSight(o,point)) continue;
                    if (x>start) strip(start,x-start);
                    start=x+1;
                }
                if (end>start) strip(start,end-start);
            }
            flush();
        }
        drawDebris(renderer,b.origin,frame,b.barrel,foreground,walls,visible);
    }
    SDL_SetRenderDrawColorFloat(renderer,previous.r,previous.g,previous.b,previous.a);
    SDL_SetRenderDrawBlendMode(renderer,blend);
}
