#include "vfx_fire_bottle.h"

#include "gameplay_world.h"
#include "hybrid_ground_fire.h"

#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <vector>

namespace
{
constexpr int kZones = RaidFireZoneRuntime::kCapacity;
static_assert(kZones == 2);
constexpr float kPi = std::numbers::pi_v<float>;
using Shape = std::shared_ptr<const RaidIlluminationCoverage>;
using Shapes = std::array<Shape,kZones>;
using Visible = std::function<bool(Vec2)>;

float unit(float x) { return std::clamp(x,0.F,1.F); }
int pixel(float x) { return static_cast<int>(std::round(x)); }
Vec2 point(int x,int y) { return {x+.5F,y+.5F}; }

// Stable world-space noise. The two contacts visit the same cells even
// when the older zone expires and the runtime compacts its storage.
std::uint32_t key(int x,int y)
{
    auto value = std::uint32_t(x)*0x9e3779b9U ^ std::uint32_t(y)*0x85ebca6bU ^ 0x124975U;
    value = (value ^ (value>>16))*0x7feb352dU;
    value = (value ^ (value>>15))*0x846ca68bU;
    return value ^ (value>>16);
}

struct Noise
{
    std::uint32_t seed;
    float operator()(float lo=0.F,float hi=1.F)
    {
        seed = seed*1664525U+1013904223U;
        return std::lerp(lo,hi,static_cast<float>(seed>>8)/16777216.F);
    }
};

// Scan the two authoritative visibility fans once per geometry change.
// A run encodes how much of a source row can be painted without crossing
// a jamb. This keeps cropped sprites and puddles on the same side of it.
struct Footprint
{
    int left{},top{},size{};
    std::vector<std::uint8_t> runs;
    void build(const Shape &shape)
    {
        const auto &first=shape->fans.front();
        const int radius=static_cast<int>(std::ceil(first.maximumDistance))+1;
        left=pixel(first.observer.x)-radius;
        top=pixel(first.observer.y)-radius;
        size=radius*2;
        runs.assign(size*size,0);
        for (const auto &fan:shape->fans) raster(fan);
        for (int y=0;y<size;++y) {
            auto *line=runs.data()+y*size;
            for (int x=size-2;x>=0;--x)
                if (line[x]) line[x]=static_cast<std::uint8_t>(1+line[x+1]);
        }
    }

    int run(int x,int y) const
    {
        x-=left;
        y-=top;
        return x>=0 && y>=0 && x<size && y<size ? runs[y*size+x] : 0;
    }
    void raster(const RaidVisibilityProjection &fan)
    {
        if (!fan.valid || fan.boundary.empty()) return;
        Vec2 a=fan.boundary.back();
        for (const auto b:fan.boundary) {
            triangle(fan.observer,a,b);
            a=b;
        }
    }

    // Only static geometry can change the size of a rooted flame.
    float room(int x,int y) const
    {
        for (int d=2;d<=14;d+=2) {
            if (run(x-d,y)<2*d+1 || !run(x,y-d) || !run(x,y+d)) return (d-1)/14.F;
        }
        return 1.F;
    }

    void triangle(Vec2 a,Vec2 b,Vec2 c)
    {
        if ((a.x<left && b.x<left && c.x<left) ||
            (a.x>=left+size && b.x>=left+size && c.x>=left+size)) return;
        if (b.y<a.y) std::swap(a,b);
        if (c.y<b.y) std::swap(b,c);
        if (b.y<a.y) std::swap(a,b);
        const auto edge=[](float v){return static_cast<int>(std::ceil(v-.5F));};
        for (int y=std::max(top,edge(a.y));y<std::min(top+size,edge(c.y));++y) {
            const auto cut=[&](Vec2 p,Vec2 q) {
                return edge(p.x+(q.x-p.x)*((y+.5F-p.y)/(q.y-p.y)));
            };
            const int x0=cut(a,c),x1=y+.5F<b.y ? cut(a,b) : cut(b,c);
            const int lo=std::max(0,std::min(x0,x1)-left);
            const int hi=std::min(size,std::max(x0,x1)-left);
            if (hi>lo) std::fill_n(runs.data()+(y-top)*size+lo,hi-lo,1);
        }
    }
};

// Rebuilt per view, even if the fire geometry hasn't changed. Intersect
// the observer's actual final clip with the static footprint first. Only
// then soften *inside* that intersection, never across a closed wall.
struct FireView : Footprint
{
    static constexpr int depth=12;
    std::vector<std::uint8_t> inset,probes,continuous;

    void prepare(const Footprint &area,const Visible &visible,const RaidVisibilityProjection *view)
    {
        left=area.left;
        top=area.top;
        size=area.size;
        runs.assign(size*size,view ? 0 : 1);
        if (view) raster(*view);
        inset.resize(runs.size());

        // The actual wall silhouette is rasterized above at native resolution.
        // Sample additional V6 visibility (smoke, blind spot, range) on a
        // small grid, refining mixed cells at individual pixel centres.
        constexpr int step=5;
        const int stride=(size+step-1)/step+1;
        probes.resize(stride*stride);
        auto *grid=probes.data();
        for (int y=0;y<stride;++y) {
            for (int x=0;x<stride;++x)
                grid[y*stride+x]=visible(point(left+x*step,top+y*step));
        }
        const auto *ground=area.runs.data();
        const auto *clip=runs.data();
        auto *dist=inset.data();
        for (int y=0;y<size;++y) {
            const auto *p=grid+(y/step)*stride;
            for (int x=0;x<size;x+=step,++p) {
                const int corners=p[0]+p[1]+p[stride]+p[stride+1];
                const int end=std::min(size,x+step);
                for (int j=x;j<end;++j) {
                    const int k=y*size+j;
                    if (!ground[k] || !clip[k] || !corners ||
                        (corners!=4 && !visible(point(left+j,top+y)))) {
                        dist[k]=0;
                        continue;
                    }
                    // The padded rim of the fire footprint is always empty.
                    const int west=j ? dist[k-1] : 0,north=y ? dist[k-size] : 0;
                    const int d=1+(west<north ? west:north);
                    dist[k]=static_cast<Uint8>(d<depth?d:depth);
                }
            }
        }
        continuous.resize(runs.size());
        auto *span=runs.data(),*line=continuous.data();
        for (int y=size-1;y>=0;--y) {
            for (int x=size-1;x>=0;--x) {
                const int i=y*size+x;
                if (!dist[i]) { line[i]=span[i]=0; continue; }
                const int east=x+1<size ? dist[i+1] : 0,south=y+1<size ? dist[i+size] : 0;
                const int d=1+(east<south ? east:south);
                if (dist[i]>d) dist[i]=static_cast<Uint8>(d);
                span[i]=static_cast<Uint8>(east==dist[i] ? 1+span[i+1] : 1);
                line[i]=static_cast<Uint8>(east ? 1+line[i+1] : 1);
            }
        }
    }

    int span(int x,int y) const
    {
        x-=left;
        y-=top;
        return x>=0 && x<size && y>=0 && y<size ? continuous[y*size+x] : 0;
    }
    int level(int x,int y) const
    {
        x-=left;
        y-=top;
        return x>=0 && x<size && y>=0 && y<size ? inset[y*size+x] : 0;
    }
    float opacity(int x,int y) const
    {
        const float t=level(x,y)/float(depth);
        return t*t*(3-2*t);
    }
    bool solid(int x,int y,int width) const
    {
        return run(x,y)>=width && level(x,y)==depth;
    }
};

struct Clock { float age{},left{}; };
using Clocks=std::array<Clock,kZones>;
struct Fuel { float amount{},delay{},heat{},streak{}; };
struct Sample
{
    int x{},y{};
    std::array<Fuel,kZones> fuel{};
    float grain{},phase{},room{};
};

float grainAt(float x,float y)
{
    return .42F*std::sin(.16F*x+.10F*y)+.35F*std::cos(.117F*x-.23F*y)
        +.31F*std::sin(.39F*x-.27F*y)+.17F*std::cos(.68F*x+.51F*y);
}

Fuel sampleFuel(Vec2 at,const RaidFireZone &zone,float grain)
{
    const float dx=at.x-zone.point.x,dy=at.y-zone.point.y;
    const float r=std::hypot(dx,dy)/zone.radius,theta=std::atan2(dy,dx);
    const float channels=.74F*grain+.59F*(.4F*std::sin(theta*11)+.25F*std::cos(theta*16)+.22F*std::sin(theta*7));
    const float cover=unit((1-r)*5.6F+.95F*channels-.18F);
    return {cover*(.64F+.36F*unit(channels+.38F)),.045F+r*(.43F-.13F*channels),
            unit((1-r)*1.6F+.35F*channels),unit(.14F+channels*1.4F)*cover};
}

void ink(SDL_Renderer *r,int red,int green,int blue,int alpha)
{
    SDL_SetRenderDrawColor(r,static_cast<Uint8>(red),static_cast<Uint8>(green),
        static_cast<Uint8>(blue),static_cast<Uint8>(alpha));
}

void rect(SDL_Renderer *r,int x,int y,int w,int h)
{
    const SDL_FRect box{float(x),float(y),float(w),float(h)};
    SDL_RenderFillRect(r,&box);
}

struct Image
{
    SDL_Texture *sheet{};
    SDL_FRect src{};
    int ax{},ay{};
};

// Batch the upright and mirrored atlas spans as one mesh. A centre fan
// keeps the software backend off its per-strip stretch-and-copy path.
struct SheetBatch
{
    SDL_Renderer *renderer{};
    SDL_Texture *sheet{};
    int count{};
    static constexpr int capacity=384;
    SDL_Vertex vertices[capacity*5];
    int indices[capacity*12];

    void flush()
    {
        if (count) SDL_RenderGeometry(renderer,sheet,vertices,count*5,indices,count*12);
        count=0;
    }

    void append(SDL_Texture *texture,SDL_FRect src,SDL_FRect dst,bool flip,
                float tl=1.F,float tr=1.F,float bl=1.F,float br=1.F)
    {
        if (sheet!=texture || count==capacity) flush();
        sheet=texture;
        const float w=float(sheet->w),h=float(sheet->h);
        float u=src.x/w,end=(src.x+src.w)/w;
        if (flip) std::swap(u,end);
        const float v=src.y/h,bottom=(src.y+src.h)/h;
        const int first=count*5;
        auto *p=vertices+first;
        const SDL_FColor mid{1,1,1,(tl+tr+bl+br)*.25F};
        p[0]={{dst.x,dst.y},{1,1,1,tl},{u,v}};
        p[1]={{dst.x+dst.w,dst.y},{1,1,1,tr},{end,v}};
        p[2]={{dst.x+dst.w,dst.y+dst.h},{1,1,1,br},{end,bottom}};
        p[3]={{dst.x,dst.y+dst.h},{1,1,1,bl},{u,bottom}};
        p[4]={{dst.x+.5F*dst.w,dst.y+.5F*dst.h},mid,{(u+end)*.5F,(v+bottom)*.5F}};
        constexpr int fan[]={0,1,4,1,2,4,2,3,4,3,0,4};
        for (int k=0;k<12;++k) indices[count*12+k]=first+fan[k];
        ++count;
    }
};

// Nearest sampling for both intact and clipped sprites. Horizontal
// runs keep the scale and the phase of the original image at a wall.
void sprite(SheetBatch &batch,const FireView &mask,const Image &image,int x,int y,float scale,bool flip)
{
    const auto s=image.src;
    const int w=pixel(s.w*scale),h=pixel(s.h*scale);
    x-=pixel((flip ? s.w-1-image.ax : image.ax)*scale);
    y-=pixel(image.ay*scale);
    for (int row=0;row<h;) {
        const int py=y+row;
        int rows=1;
        if (mask.solid(x,py,w)) {
            while (row+rows<h && mask.solid(x,py+rows,w)) ++rows;
            SDL_FRect src{s.x,s.y+s.h*row/h,s.w,s.h*rows/h};
            SDL_FRect dst{float(x),float(py),float(w),float(rows)};
            batch.append(image.sheet,src,dst,flip);
        } else {
            // Group fully covered rows even on a gradient. Only the narrow
            // strip intersecting the silhouette needs individual scan lines.
            if (mask.span(x,py)>=w)
                while (rows<6 && row+rows<h && mask.span(x,py+rows)>=w) ++rows;
            for (int col=0;col<w;) {
                const int px=x+col;
                const int n=std::min({w-col,8,mask.span(px,py)});
                if (!n) { ++col; continue; }
                SDL_FRect src{s.x+s.w*(flip ? w-col-n : col)/w,s.y+s.h*row/h,s.w*n/w,s.h*rows/h};
                SDL_FRect dst{float(px),float(py),float(n),float(rows)};
                batch.append(image.sheet,src,dst,flip,
                    mask.opacity(px,py),mask.opacity(px+n-1,py),
                    mask.opacity(px,py+rows-1),mask.opacity(px+n-1,py+rows-1));
                col+=n;
            }
        }
        row+=rows;
    }
}

Image accent(SDL_Texture *sheet,float angle,int width,int heat)
{
    const int heading=(pixel(angle*16/kPi)+32)%32;
    return {sheet,{13.F*heading,13.F*(width*6+heat),13,13},6,6};
}

// Sample an impact analytically from elapsed time. No emit-on-draw queue:
// a scope, a paused frame and a returning camera see the same fragments.
void shatter(SheetBatch &batch,SDL_Renderer *r,SDL_Texture *accents,const Footprint &area,
             const FireView &mask,Vec2 center,float age)
{
    if (age<0 || age>=1.15F) return;
    Noise noise{key(pixel(center.x),pixel(center.y))};
    auto limit=[&](Vec2 d) {
        float f=1;
        if (!area.run(pixel(center.x+d.x),pixel(center.y+d.y))) {
            float hi=1;
            f=0;
            for (int i=0;i<7;++i) {
                const float m=(hi+f)*.5F;
                if (area.run(pixel(center.x+d.x*m),pixel(center.y+d.y*m))) f=m;
                else hi=m;
            }
        }
        return Vec2{f*d.x,f*d.y};
    };
    const auto dot=[&](int x,int y,int width,SDL_Color c) {
        for (int i=-width;i<=width;++i) {
            const int span=width-((width>0 && std::abs(i)==width)?1:0);
            for (int col=x-span;col<=x+span;) {
                const int n=std::min(x+span-col+1,mask.run(col,y+i));
                if (!n) { ++col; continue; }
                ink(r,c.r,c.g,c.b,pixel(c.a*mask.opacity(col,y+i)));
                rect(r,col,y+i,n,1);
                col+=n;
            }
        }
    };
    for (int i=0;i<17;++i) {
        const float angle=i*2*kPi/17+noise(-.14F,.14F),length=noise(36,82);
        const float life=noise(.28F,.48F),height=noise(6,22),luck=noise();
        const float u=(age-.026F-luck*.051F)/life;
        if (u<=0 || u>=1) continue;
        const auto reach=limit({length*std::cos(angle),length*std::sin(angle)});
        for (int j=9;j>=0;--j) {
            if (u>.46F && (j==3 || j==6)) continue;
            const float t=std::max(0.F,u-j*.042F*(1-u*.65F)),d=t*(1.38F-.38F*t);
            const int x=pixel(center.x+d*reach.x),y=pixel(center.y+d*reach.y-4*height*t*(1-t));
            const auto color=j<2 ? SDL_Color{255,186,75,247} : SDL_Color{222,79,26,Uint8(210-15*j)};
            dot(x,y,std::max(0,pixel((1.7F+luck)*(1-u*.52F)-j*.19F)),color);
            if (!j) dot(x,y,0,{255,239,152,255});
        }
    }
    for (int i=0;i<13;++i) {
        const float dx=std::cos(i*2.4F)*noise(9,35),dy=std::sin(i*2.4F)*noise(5,21);
        const float life=noise(.24F,.53F),height=noise(12,41),delay=.035F+noise()*.036F;
        const float u=(age-delay)/life;
        if (u<=0 || u>=1) continue;
        for (int j=0;j<4;++j) {
            const float v=std::max(0.F,u-j*.07F);
            const int x=pixel(center.x+dx*(1-std::exp(-3*v))+4*v*v);
            const int y=pixel(center.y+dy*v-height*v*(1.7F-.8F*v));
            sprite(batch,mask,accent(accents,-1.57F+dx*.016F+.6F*v,pixel(3.1F*(1-std::pow(v,1.4F))),
                   pixel(5*(1-u*u))),x,y,1,false);
        }
    }
    batch.flush();
    for (int i=0;i<27;++i) {
        const float angle=i*2.4F+noise(-.32F,.32F),length=noise(22,73);
        const auto reach=limit({std::cos(angle)*length,std::sin(angle)*length*.86F});
        const float z=noise(9,32),life=noise(.29F,.55F),phase=noise(0,6),size=noise(3.1F,5.7F),spin=noise(-20,24);
        const float u=age/life,v=unit((u-1)/.37F),d=.89F*unit(u)+.11F*v;
        const float h=u<=1 ? 4*z*u*(1-u) : .68F*z*v*(1-v);
        const float x=center.x+reach.x*d,y=center.y+reach.y*d-h;
        const float theta=phase+spin*std::min(age,life*1.37F),width=size*(u>1?.63F:1.F);
        const float glow=u<1.37F?std::pow(std::cos(theta*1.45F),4.F):0;
        const float a=width*std::cos(theta),b=width*std::sin(theta);
        const SDL_Color glass{Uint8(pixel(141+112*glow)),Uint8(pixel(178+76*glow)),Uint8(pixel(162+77*glow)),
            Uint8(pixel((u<1.37F?244:118)*unit((1.15F-age)/.42F)))};
        for (int j=0;j<=pixel(width*1.33F);++j) {
            const float f=1-j/width;
            dot(pixel(x+a*f),pixel(y+b*f),j>1 && j<width && u<1 ? 1 : 0,glass);
        }
        if (glow>.65F) dot(pixel(x+a),pixel(y+b),0,{255,249,210,255});
    }
}
} // namespace

struct VfxFireBottle::Layout
{
    Shapes shapes;
    std::array<Footprint,kZones> masks;
    std::array<FireView,kZones> windows;
    std::vector<Sample> ground,roots;
    SheetBatch batch;
    std::array<std::vector<SDL_FRect>,32> palette;

    // A lattice shared by the two fields, not two additive draw calls.
    // A sample may have two arrival times, but only one root and one sheen.
    void prepare(const GameplayWorld &world,const Shapes &current,
                 const std::array<const RaidFireZone *,kZones> &zones)
    {
        if (shapes==current) return;
        shapes=current;
        ground.clear();
        roots.clear();
        for (int i=0;i<kZones;++i)
            if (shapes[i]) masks[i].build(shapes[i]);

        auto scatter=[&](int dx,int dy,bool flame,std::vector<Sample> &out) {
            for (int i=0;i<kZones && zones[i];++i) {
                const auto &m=masks[i];
                for (int row=m.top/dy-1;row<=(m.top+m.size)/dy+1;++row)
                for (int col=m.left/dx-1;col<=(m.left+m.size)/dx+1;++col) {
                    Noise rng{key(col,row)};
                    const int x=col*dx+(flame?pixel(rng(-6,6)):static_cast<int>(key(row,1)%5));
                    const int y=row*dy+(flame?pixel(rng(-5,5)):0);
                    if (!m.run(x,y) || (i && masks[0].run(x,y))) continue;
                    Sample s{x,y};
                    s.grain=grainAt(float(x),float(y));
                    s.phase=.113F*x+.149F*y+2*s.grain;
                    for (int j=i;j<kZones && zones[j];++j) {
                        if (!masks[j].run(x,y)) continue;
                        const auto p=point(x,y);
                        if (flame && !world.fireZoneReaches(*zones[j],p)) continue;
                        s.fuel[j]=sampleFuel(p,*zones[j],s.grain);
                        if (s.fuel[j].amount>=.19F)
                            s.room=std::max(s.room,masks[j].room(x,y));
                    }
                    const float density=std::max(s.fuel[0].amount,s.fuel[1].amount);
                    if (flame && (density<.19F || rng()>.44F+density*.53F-.26F*(1-s.room))) continue;
                    out.push_back(s);
                }
            }
        };
        scatter(5,4,false,ground);
        scatter(14,12,true,roots);
        std::ranges::sort(roots,[](const Sample &a,const Sample &b) {
            return a.y==b.y ? a.x<b.x : a.y<b.y;
        });
    }

    void floor(SDL_Renderer *r,const Clocks &time)
    {
        for (auto &v:palette) v.clear();
        const auto add=[&](int tone,int x,int y,int w,int h) {
            palette[tone].push_back({float(x),float(y),float(w),float(h)});
        };
        for (const auto &s:ground) {
            float hot=0,leading=0,fade=0,t=0;
            int owner=0;
            for (int i=0;i<kZones && shapes[i];++i) {
                const auto &f=s.fuel[i];
                if (!masks[i].run(s.x,s.y)) continue;
                const auto [age,left]=time[i];
                const float wave=age-f.delay;
                const float wet=unit((wave+.05F)*15);
                const float glow=f.amount*(.045F+.955F*wet)*unit(left*2);
                if (glow>hot || !masks[owner].run(s.x,s.y)) { hot=glow; owner=i; t=age; }
                leading=std::max(leading,unit(1-std::abs(wave-.035F)*18)*f.streak);
                fade=std::max(fade,unit(left*2)*unit(f.amount*4));
            }
            const float phase=s.phase;
            const float flow=.67F+.16F*std::sin(phase-5*t)+.17F*std::sin(.6F*phase+7*t);
            const float heat=unit(hot*flow*(.78F+.76F*unit(s.grain*.86F+.38F)));
            const int tone=pixel(20*unit(heat*.84F+hot*.22F)+fade);
            if (!tone && !leading) continue;
            const auto &m=windows[owner];
            const int x0=s.x-2,y0=s.y-2;
            if (m.solid(x0,y0,5) && m.solid(x0,y0+1,5) && m.solid(x0,y0+2,5) && m.solid(x0,y0+3,5))
                add(tone,x0,y0,5,4);
            else if (m.span(x0,y0)>=5 && m.span(x0,y0+1)>=5 &&
                     m.span(x0,y0+2)>=5 && m.span(x0,y0+3)>=5) {
                // The whole puddle cell is visible. Jitter the edge with
                // the same world-locked grain as the fuel, never screen noise.
                const float edge=m.opacity(s.x,s.y);
                const int dim=pixel(tone*edge*unit(.64F+.5F*edge+.32F*s.grain));
                if (dim>0) add(dim,x0,y0,5,4);
            }
            else for (int y=y0;y<y0+4;++y) {
                for (int x=x0;x<x0+5;) {
                    const int n=std::min(x0+5-x,m.run(x,y));
                    if (n) {
                        const float edge=m.opacity(x,y);
                        const float uneven=unit(.63F+.48F*edge+.34F*s.grain);
                        const int dim=pixel(tone*edge*(edge<1.F?uneven:1.F));
                        if (dim>0) add(dim,x,y,n,1);
                    }
                    x+=std::max(1,n);
                }
            }
            const float shine=unit(1-std::abs(s.grain+.22F*std::sin(phase-6*t)-.38F)*8);
            // Tiny, isolated rivulets are left between low edge flames.
            const auto hash=key(s.x,s.y);
            const float fleck=hash%7==0 ? (1-s.room)*hot*unit(.7F+std::sin(phase+6*t)) : 0.F;
            const float spark=unit(leading+hot*shine*unit(.7F+std::sin(phase+3*t))+fleck);
            if (spark>.08F) {
                const int x=s.x+int(hash%5)-2,y=s.y+int((hash>>5)%4)-2;
                const int n=std::min(1+int((hash>>8)%3),m.run(x,y));
                const float strength=spark*m.opacity(x,y);
                if (n && strength>.08F) add(22+pixel(9*strength),x,y,n,1);
            }
        }
        for (int i=0;i<32;++i) {
            const auto &boxes=palette[i];
            if (boxes.empty()) continue;
            if (i<22) ink(r,94+6*i,29+2*i,13,3+9*i);
            else ink(r,250,83+8*(i-22),24,34+24*(i-22));
            SDL_RenderFillRects(r,boxes.data(),static_cast<int>(boxes.size()));
        }
    }
};

VfxFireBottle::VfxFireBottle() : layout_(std::make_unique<Layout>()) {}
VfxFireBottle::~VfxFireBottle()=default;
void VfxFireBottle::clear() { *layout_=Layout{}; }

void VfxFireBottle::draw(SDL_Renderer *r,const GameplayWorld &world,const HybridGroundFire &atlas,
                         const Visible &visible,const RaidVisibilityProjection *view) const
{
    if (!r || !atlas.ready() || !visible) return;
    Shapes shapes{};
    Clocks time{};
    std::array<const RaidFireZone *,kZones> zones{};
    int count=0;
    for (const auto &zone:world.fireZones().zones()) {
        if (zone.space!=world.activeRaidSpaceId() || zone.remainingSeconds<=0) continue;
        const auto shape=world.fireZoneCoverage(zone);
        if (!shape) continue;
        shapes[count]=shape;
        zones[count]=&zone;
        time[count]={static_cast<float>(zone.use.durationSeconds-zone.remainingSeconds),
                     static_cast<float>(zone.remainingSeconds)};
        ++count;
    }
    if (!count) return;
    layout_->prepare(world,shapes,zones);
    SDL_BlendMode blend{};
    SDL_FColor old{};
    SDL_GetRenderDrawBlendMode(r,&blend);
    SDL_GetRenderDrawColorFloat(r,&old.r,&old.g,&old.b,&old.a);
    SDL_SetRenderDrawBlendMode(r,SDL_BLENDMODE_BLEND);
    for (int i=0;i<count;++i)
        layout_->windows[i].prepare(layout_->masks[i],visible,view);
    layout_->floor(r,time);
    auto &batch=layout_->batch;
    batch.renderer=r;
    for (const auto &s:layout_->roots) {
        Noise rng{key(s.x,s.y)};
        const float stagger=rng(-.045F,.055F),release=rng(0,.48F);
        float age=-1,left=0,heat=0;
        int owner=0;
        for (int i=0;i<count;++i) {
            const auto &f=s.fuel[i];
            if (f.amount<.19F) continue;
            const float local=time[i].age-f.delay-stagger;
            if (local<0) continue;
            // Hand over a shared root during the older tail, never when
            // the new bottle first lands. Stagger handover across the patch.
            if (age<0 || (local>age && time[i].left>release+.65F) ||
                (time[owner].left<=release+.65F && time[i].left>time[owner].left && local>.68F)) {
                age=local;
                owner=i;
            }
            left=std::max(left,time[i].left-release);
            heat=std::max(heat,f.heat);
        }
        if (age<0 || left<=0) continue;
        const bool blue=rng()<.11F+.13F*(1-heat);
        const float size=.48F+.35F*heat+.12F*s.grain+rng(-.14F,.19F);
        const float taper=.53F+.47F*s.room;
        const float scale=std::clamp(pixel(size*10)+(blue?1:0),4,blue?9:10)*.1F*taper;
        const float ignition=rng(.45F,.68F),exhaust=rng(.52F,.78F);
        const int tile=(blue?3:0)+int(rng(0,3));
        const auto &meta=atlas.tiles_[tile];
        const bool flip=rng()<.5F;
        // Start and release both join frame 0. Do not retime an established
        // patch when a second zone begins extending its burning interval.
        const float tempo=rng(.86F,1.18F);
        const float sustain=std::max(0.F,age+time[owner].left-release-ignition-exhaust);
        const float u=unit((age-ignition)/std::max(.001F,sustain));
        int frame;
        if (left<exhaust && age/ignition>left/exhaust) frame=79+pixel(30*(1-left/exhaust));
        else if (age<ignition) frame=48+pixel(30*age/ignition);
        else {
            const float cycles=std::max(1,pixel(sustain*tempo/1.6F));
            const float phase=u+rng(-.03F,.03F)*std::sin(2*kPi*u);
            frame=int(phase*cycles*48)%48;
        }
        const Image cluster{atlas.clusters_.get(),
            {float((frame%meta.columns)*meta.width),float(meta.top+(frame/meta.columns)*meta.height),
             float(meta.width),float(meta.height)},meta.anchorX,meta.anchorY};
        const auto &mask=layout_->windows[owner];
        sprite(batch,mask,cluster,s.x,s.y,scale,flip);
        if (blue || age<ignition || left<exhaust) continue;
        // A sparse, curled live tip and glints over the looped atlas.
        const auto seed=key(s.x,s.y);
        const float t=std::fmod(age+.01F*(seed%250),2.5F);
        if ((seed%5==0 || (s.room<1 && seed%3==0)) && t<.46F) {
            const float v=t/.46F;
            const int x=s.x+pixel(5*v),y=s.y-pixel((7+(21-4*v)*v)*taper);
            if (mask.run(x,y)) {
                ink(r,250,153,57,pixel(219*(1-v*v)*mask.opacity(x,y)));
                rect(r,x,y,1,1);
            }
        }
        if (seed%13==0 && t<.58F && s.room>.6F) {
            const float v=t/.58F,dir=(seed&1)?1.F:-1.F;
            const int x=s.x+pixel(dir*(2*v+6*v*v)),y=s.y-pixel(25*v-5*v*v);
            sprite(batch,mask,accent(atlas.accents_.get(),-1.57F+dir*v,pixel(3*(1-v)),pixel(5*(1-v*v))),x,y,1,false);
        }
    }
    batch.flush();
    for (int i=0;i<count;++i)
        shatter(batch,r,atlas.accents_.get(),layout_->masks[i],layout_->windows[i],zones[i]->point,time[i].age);
    batch.renderer=nullptr;
    batch.sheet=nullptr;
    SDL_SetRenderDrawColorFloat(r,old.r,old.g,old.b,old.a);
    SDL_SetRenderDrawBlendMode(r,blend);
}
