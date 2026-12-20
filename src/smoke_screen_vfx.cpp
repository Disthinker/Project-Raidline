#include "smoke_screen_vfx.h"
#include "raid_space_spatial_index.h"
#include "texture.h"

#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <utility>
#include <vector>

namespace
{
// The grid is anchored to the map. Growing the field never moves existing material.
constexpr int cell = 4, side = 16, extent = cell * side, texels = extent / 2;
constexpr float dt = 1.F / 60.F, empty = .00015F;
using Key = std::pair<int,int>;
constexpr std::array<Key,4> offsets{{{-1,0},{1,0},{0,-1},{0,1}}};

float smooth(float v) {
    v = std::clamp(v,0.F,1.F);
    return v*v*(3.F-2.F*v);
}
float wave(float angle) {
    static const auto table = [] {
        std::array<float,1024> result{};
        for (int i=0;i<1024;++i) result[i]=std::sin(i*.00613592315F);
        return result;
    }();
    return table[static_cast<unsigned>(static_cast<int>(angle*162.97466F))&1023U];
}

float grain(float x,float y) {
    static const auto table=[] {
        std::array<float,4096> result{};
        std::uint32_t seed=423042;
        for(auto& z:result) {
            seed=1664525U*seed+1013904223U;
            z=static_cast<float>(seed>>9)*(2.F/8388608.F)-1.F;
        }
        return result;
    }();
    const int i=static_cast<int>(std::floor(x)), j=static_cast<int>(std::floor(y));
    const auto at=[&](int a,int b){return table[(unsigned(b)&63U)*64+(unsigned(a)&63U)];};
    const float u=smooth(x-i), v=smooth(y-j);
    return std::lerp(std::lerp(at(i,j),at(i+1,j),u),std::lerp(at(i,j+1),at(i+1,j+1),u),v);
}

struct Material {
    float low{}, high{}, pigment{};
    void add(const Material& m,float weight) {
        low+=m.low*weight;
        high+=m.high*weight;
        pigment+=m.pigment*weight;
    }
    float density() const {return low+high;}
};
struct Tile {
    std::array<Material,side*side> material{}, next{};
    std::array<bool,side*side> solid{};
    std::array<Tile*,4> adjacent{};
    std::array<float,side*side> folds{};
    bool fed{}, occupied{};
    std::array<bool,4> spreading{};
    mutable Texture texture;
    mutable std::uint64_t uploaded{};
};
struct Fold {
    Vec2 point{};
    float age{}, angle{}, sign{}, radius{};
};
struct Feeder {
    Vec2 point{};
    float age{}, power{}, phase{};
    bool supplying{};
};
bool intersects(Rect a,Rect b) {
    return a.position.x < b.position.x+b.size.x && b.position.x < a.position.x+a.size.x &&
           a.position.y < b.position.y+b.size.y && b.position.y < a.position.y+a.size.y;
}
float densityColor(float light) {
    return 111.F-22.F*(1.F-smooth((light-.25F)/.20F))+24.F*smooth((light-.51F)/.25F);
}
unsigned char opticalAlpha(float depth) {
    static const auto alpha=[] {
        std::array<unsigned char,4096> result{};
        for(int i=0;i<4096;++i)
            result[i]=static_cast<unsigned char>(255.F*(1.F-std::exp(-2.8F*std::pow(i/1024.F,1.24F)))+.5F);
        return result;
    }();
    return alpha[std::min(4095,static_cast<int>(depth*1024.F))];
}
int tileIndex(float p){return static_cast<int>(std::floor(p/extent));}
}

struct SmokeScreenVfx::Field {
    std::map<Key,Tile> tiles;
    std::vector<Feeder> feeders;
    std::vector<Fold> folds;
    std::vector<std::size_t> blockers;
    std::uint64_t tick{};
    double remainder{};
    float time{},wind{};

    Tile* tileAt(int x,int y) {
        const auto it=tiles.find({x,y});
        return it==tiles.end()?nullptr:&it->second;
    }

    void observe(std::span<const Vec2> points) {
        for (auto& f:feeders) f.supplying=false;
        for (const Vec2 p:points) {
            if (!std::isfinite(p.x)||!std::isfinite(p.y)) continue;
            // Matching occurrences also handles two grenades landing at the exact same point.
            const auto match=std::find_if(feeders.begin(),feeders.end(),[&](const Feeder& f){
                return !f.supplying && f.point.x==p.x && f.point.y==p.y && f.power>=0.F;
            });
            if(match!=feeders.end()) match->supplying=true;
            else {
                const float phase=std::fmod(.31F*p.x+.17F*p.y+1.81F*feeders.size(),6.283185F);
                feeders.push_back({p,0,0,phase,true});
            }
        }
    }

    void ensure(int x,int y,Vec2 size) {
        if(x>=0 && y>=0 && x*extent<size.x && y*extent<size.y)
            tiles.try_emplace(Key{x,y});
    }

    void prepare(const RaidSpaceBlockerIndex& walls) {
        const auto size=walls.worldSize();
        for(const auto& f:feeders) if(f.supplying) {
            for(int y=tileIndex(f.point.y-16);y<=tileIndex(f.point.y+16);++y)
                for(int x=tileIndex(f.point.x-16);x<=tileIndex(f.point.x+16);++x) ensure(x,y,size);
        }
        for (auto& [key,tile]:tiles) {
            for(int dir=0;dir<4;++dir) if(tile.spreading[dir]) {
                const auto [dx,dy]=offsets[dir];
                ensure(key.first+dx,key.second+dy,size);
            }
        }
        for(auto& [key,tile]:tiles) {
            const auto [tx,ty]=key;
            for(int dir=0;dir<4;++dir)
                tile.adjacent[dir]=tileAt(tx+offsets[dir].first,ty+offsets[dir].second);
            const Rect box{{float(tx*extent),float(ty*extent)},{extent,extent}};
            walls.queryCandidateIndices(box,blockers);
            tile.solid.fill(false);
            for(const auto index:blockers) {
                const Rect wall=walls.blockerBounds(index);
                if(!intersects(wall,box)) continue;
                const int x0=std::max(0,int(std::floor((wall.position.x-box.position.x)/cell)));
                const int y0=std::max(0,int(std::floor((wall.position.y-box.position.y)/cell)));
                const int x1=std::min(side,int(std::ceil((wall.position.x+wall.size.x-box.position.x)/cell)));
                const int y1=std::min(side,int(std::ceil((wall.position.y+wall.size.y-box.position.y)/cell)));
                for(int y=y0;y<y1;++y) std::fill_n(tile.solid.begin()+y*side+x0,x1-x0,true);
            }
            for(int y=0;y<side;++y) for(int x=0;x<side;++x)
                if(box.position.x+(x+.5F)*cell>=size.x || box.position.y+(y+.5F)*cell>=size.y)
                    tile.solid[y*side+x]=true;
            tile.fed=false;
            tile.next.fill({});
        }
    }

    void inject(const RaidSpaceBlockerIndex& walls) {
        for(auto& f:feeders) {
            f.age+=dt;
            if(!f.supplying) {
                f.power=-std::abs(f.power)*.955F;
                continue;
            }
            f.power=smooth(f.age/.36F);
            const float phase=4.45F*f.age+f.phase;
            for(int jet=0;jet<2;++jet) {
                const float a=phase*.59F+jet*2.7F+.6F*wave(.77F*phase);
                const float r=2.8F+jet*2.4F, radius=5.1F+jet*2.0F;
                const Vec2 center{f.point.x+r*wave(a+1.57F),f.point.y+r*.74F*wave(a)};
                const float dye=.50F+.29F*wave(phase)+.15F*wave(2.17F*phase+3.07F);
                const int gx=static_cast<int>(center.x/cell),gy=static_cast<int>(center.y/cell);
                for(int j=std::max(0,gy-3);j<=gy+3;++j) for(int i=std::max(0,gx-3);i<=gx+3;++i) {
                    auto* tile=tileAt(i/side,j/side);
                    if(!tile) continue;
                    const int index=j%side*side+i%side;
                    if(tile->solid[index]) continue;
                    const Vec2 pt{(i+.5F)*cell,(j+.5F)*cell};
                    const float dx=(pt.x-center.x)/radius,dy=(pt.y-center.y)/(.85F*radius);
                    const float squared=dx*dx+dy*dy;
                    if(squared>5.F || !walls.hasLineOfSight(f.point,pt)) continue;
                    const float mass=dt*(22.F-5.1F*jet)*f.power*(.87F+.13F*wave(phase))*std::exp(-.92F*squared);
                    auto& m=tile->material[index];
                    m.low+=mass;
                    m.pigment+=mass*(jet==0?dye:.75F-.47F*dye);
                    tile->fed=true;
                }
            }
            if(tick%7==0) {
                const float a=f.phase+static_cast<float>(tick/7)*2.399963F;
                folds.push_back({f.point,0,a,wave(a)>0?1.F:-1.F,9.F+3.F*wave(a*1.7F)});
            }
        }
        std::erase_if(feeders,[](const auto& f){return !f.supplying && std::abs(f.power)<.002F;});
    }

    Vec2 flow(float x,float y) const {
        const float a=wave(.071F*x+.043F*y-.77F*time+1.57F);
        const float b=wave(-.035F*x+.068F*y+.46F*time+1.57F);
        const float c=wave(.023F*x-.029F*y+.31F*time+1.57F);
        Vec2 v{wind*(1.F+.16F*wave(.91F*time)) + 8*a+10*b-5*c, -12*a+5*b-4*c};
        for(const auto& f:feeders) {
            const float dx=x-f.point.x,dy=(y-f.point.y)/.81F;
            const float d2=dx*dx+dy*dy;
            if(d2>=88.F*88.F) continue;
            const float fall=std::max(0.F,1.F-d2/(88.F*88.F));
            const float push=57.F*std::abs(f.power)*fall*fall/((7.F+std::sqrt(d2))*(1.F+d2*.00072F));
            const float curl=.40F*wave(.75F*f.age+.09F*std::sqrt(d2)+f.phase);
            v.x+=(dx-curl*dy)*push;
            v.y+=(dy+curl*dx)*push*.81F;
        }
        return v;
    }

    // A closed face receives no flux. Redirect part of its incident flow along the
    // wall; the open cells in an actual doorway naturally carry it into the next room.
    void transport(Tile& t,int tx,int ty) {
        for(int y=0;y<side;++y) for(int x=0;x<side;++x) {
            const int idx=y*side+x;
            const auto m=t.material[idx];
            if(m.density()<empty) continue;
            Tile* dest[4]={x?&t:t.adjacent[0],x<side-1?&t:t.adjacent[1],
                           y?&t:t.adjacent[2],y<side-1?&t:t.adjacent[3]};
            const int n[4]={idx+(x?-1:side-1),idx+(x<side-1?1:1-side),
                            (y?idx-side:idx+side*(side-1)),(y<side-1?idx+side:idx-side*(side-1))};
            bool blocked[4]{};
            for(int d=0;d<4;++d) blocked[d]=dest[d] && dest[d]->solid[n[d]];
            if(t.solid[idx]) {
                // A closing door can cover previously occupied cells. Only displace
                // into immediately adjacent open air; material beyond the door stays put.
                int free=0;
                for(int d=0;d<4;++d) free+=dest[d] && !blocked[d];
                if(free) for(int d=0;d<4;++d)
                    if(dest[d] && !blocked[d]) dest[d]->next[n[d]].add(m,1.F/free);
                continue;
            }
            const float wx=(tx*side+x+.5F)*cell, wy=(ty*side+y+.5F)*cell;
            auto v=flow(wx,wy);
            const float hitX=blocked[v.x>=0?1:0]?std::abs(v.x):0;
            const float hitY=blocked[v.y>=0?3:2]?std::abs(v.y):0;
            v.y+=std::copysign(.66F*hitX,v.y);
            v.x+=std::copysign(.66F*hitY,v.x);
            const float diff=(18.F+8.F*std::min(m.density(),2.F))*dt/(cell*cell);
            const float rates[4]={diff+std::max(-v.x,0.F)*dt/cell,diff+std::max(v.x,0.F)*dt/cell,
                                  diff+std::max(-v.y,0.F)*dt/cell,diff+std::max(v.y,0.F)*dt/cell};
            float sum=0;
            for(int d=0;d<4;++d) if(!blocked[d]) sum+=rates[d];
            const float scale=sum>.97F?.97F/sum:1.F;
            t.next[idx].add(m,1.F-sum*scale);
            for(int d=0;d<4;++d) if(dest[d] && !blocked[d])
                dest[d]->next[n[d]].add(m,rates[d]*scale);
        }
    }

    void finish(Tile& t) {
        t.spreading.fill(false);
        t.occupied=false;
        for(int y=0;y<side;++y) for(int x=0;x<side;++x) {
            auto& m=t.next[y*side+x];
            const float d=m.density();
            if(d<empty || t.solid[y*side+x]) {m={};continue;}
            const float retain=1.F-dt*(.31F+.53F/(1.F+2.2F*d));
            const float loft=m.low*(dt*.82F);
            m.low=(m.low-loft)*retain;
            m.high=(m.high+loft)*retain;
            m.pigment*=retain;
            t.occupied|=d>.002F;
            if(d<.003F) continue;
            if(x==0) t.spreading[0]=true;
            if(x==side-1) t.spreading[1]=true;
            if(y==0) t.spreading[2]=true;
            if(y==side-1) t.spreading[3]=true;
        }
        t.material.swap(t.next);
    }

    void shadeFolds(const RaidSpaceBlockerIndex& walls) {
        for(auto& [key,t]:tiles) t.folds.fill(0);
        for(auto& f:folds) {
            f.age+=dt;
            const auto v=flow(f.point.x,f.point.y);
            Vec2 next{f.point.x+v.x*dt,f.point.y};
            if(walls.hasLineOfSight(f.point,next)) f.point=next;
            next={f.point.x,f.point.y+v.y*dt};
            if(walls.hasLineOfSight(f.point,next)) f.point=next;
            // These curved caps shape existing density only. They never introduce
            // opacity, including on the far side of a closed obstacle.
            const float radius=f.radius*(.58F+1.50F*smooth(f.age/1.7F));
            const float gain=smooth(f.age/.30F)*(1.F-smooth((f.age-2.6F)/1.6F));
            const float alpha=f.angle+f.sign*1.22F*smooth(f.age/1.65F);
            const float ca=wave(alpha+1.57F),sa=wave(alpha);
            const int ax=std::max(0,int((f.point.x-radius)/cell)), ay=std::max(0,int((f.point.y-radius)/cell));
            const int bx=int((f.point.x+radius)/cell), by=int((f.point.y+radius)/cell);
            for(int ty=ay/side;ty<=by/side;++ty) for(int tx=ax/side;tx<=bx/side;++tx) {
                auto* tile=tileAt(tx,ty);
                if(!tile) continue;
                for(int j=std::max(ay,ty*side);j<=std::min(by,(ty+1)*side-1);++j)
                    for(int i=std::max(ax,tx*side);i<=std::min(bx,(tx+1)*side-1);++i) {
                        const float dx=((i+.5F)*cell-f.point.x)/radius,dy=((j+.5F)*cell-f.point.y)/radius;
                        const float cap=1.F-dx*dx-dy*dy;
                        if(cap<=0) continue;
                        const float u=dx*ca+dy*sa, vLocal=(-dx*sa+dy*ca)*1.18F;
                        const float curve=vLocal+.47F*u*u-.21F+.11F*u;
                        const float crest=std::max(0.F,1.F-2.4F*std::abs(curve));
                        const float tuck=std::max(0.F,1.F-2.15F*std::abs(curve+.48F));
                        tile->folds[(j%side)*side+i%side]+=gain*cap*(crest*crest-.67F*tuck*tuck);
                    }
            }
        }
        std::erase_if(folds,[](const Fold& f){return f.age>=4.2F;});
    }

    void step(const RaidSpaceBlockerIndex& walls) {
        ++tick;time=static_cast<float>(tick*double(dt));
        prepare(walls);
        inject(walls);
        for(auto& [key,tile]:tiles) transport(tile,key.first,key.second);
        for(auto& [key,tile]:tiles) finish(tile);
        shadeFolds(walls);
        // Keep each occupied tile's four halo neighbours until its next transport.
        // Once erased, adjacency is rebuilt before the next use.
        std::erase_if(tiles,[&](const auto& entry){
            const auto& t=entry.second;
            if(t.occupied || t.fed) return false;
            const auto [x,y]=entry.first;
            for(int d=0;d<4;++d) {
                const auto* n=tileAt(x+offsets[d].first,y+offsets[d].second);
                if(n && n->spreading[d^1]) return false;
            }
            return true;
        });
    }

    void upload(const Key& key,const Tile& t,SDL_Renderer* renderer) const;
};

SmokeScreenVfx::SmokeScreenVfx()=default;
SmokeScreenVfx::~SmokeScreenVfx()=default;
void SmokeScreenVfx::clear() {field_.reset();}
bool SmokeScreenVfx::active() const noexcept {return field_ && !field_->tiles.empty();}

void SmokeScreenVfx::restoreSource(Vec2 point,float age,float radius,const RaidSpaceBlockerIndex& walls) {
    if (!(age>dt) || !std::isfinite(age) || !(radius>0) || !std::isfinite(radius) ||
        !std::isfinite(point.x) || !std::isfinite(point.y)) return;
    if (!field_) field_=std::make_unique<Field>();
    auto &field=*field_;
    const float reach=std::min(radius, 12.F+50.F*smooth(age/2.4F));
    const auto size=walls.worldSize();
    for(int y=tileIndex(point.y-reach);y<=tileIndex(point.y+reach);++y)
        for(int x=tileIndex(point.x-reach);x<=tileIndex(point.x+reach);++x)
            field.ensure(x,y,size);
    // Only the material is reconstructed. The real source owns supply,
    // radius and expiry. Previously closed geometry never seeds the far side.
    field.prepare(walls);
    ++field.tick;
    const float gain=smooth(age/.65F);
    for(auto &[key,tile]:field.tiles) {
        for(int i=0;i<side*side;++i) {
            if(tile.solid[i]) continue;
            const Vec2 p{(key.first*side+i%side+.5F)*cell,(key.second*side+i/side+.5F)*cell};
            const float dx=p.x-point.x, dy=p.y-point.y;
            const float falloff=1.F-(dx*dx+dy*dy)/(reach*reach);
            if(falloff<=0 || !walls.hasLineOfSight(point,p)) continue;
            const float variation=wave(.105F*dx+.09F*dy+age)+wave(.07F*dx-.13F*dy);
            const float mass=gain*smooth(falloff)*(.65F+.14F*variation);
            auto &m=tile.material[i];
            m.low+=.4F*mass;
            m.high+=.6F*mass;
            m.pigment+=mass*(.5F+.1F*variation);
            tile.occupied |= m.density()>.002F;
        }
    }
}

void SmokeScreenVfx::advance(float seconds,std::span<const Vec2> activeSources,float wind,
                             const RaidSpaceBlockerIndex& walls) {
    if(!std::isfinite(seconds) || seconds<=0) return;
    if(!field_) {
        if(activeSources.empty()) return;
        field_=std::make_unique<Field>();
    }
    field_->observe(activeSources);
    field_->wind=std::isfinite(wind)?std::clamp(wind,-48.F,48.F):0.F;
    field_->remainder+=seconds;
    while(field_->remainder+1.e-9>=dt) {
        field_->remainder-=dt;
        field_->step(walls);
        if(field_->tiles.empty() && field_->feeders.empty()) {clear();break;}
    }
}

void SmokeScreenVfx::Field::upload(const Key& key,const Tile& t,SDL_Renderer* renderer) const {
    // One halo around a tile lets the bilinear filter cross tile boundaries.
    // Two extra rows support the slight screen-space lift of the upper layer.
    constexpr int pitch=side+3, rows=side+5;
    struct Sample {Material m; float fold{}; bool solid{true};};
    std::array<Sample,pitch*rows> halo{};
    for(int hy=0;hy<rows;++hy) {
        const int y=hy-2, ty=y<0?-1:y/side, iy=(y+side)%side;
        for(int tx=-1;tx<=1;++tx) {
            const auto it=tiles.find({key.first+tx,key.second+ty});
            if(it==tiles.end()) continue;
            const auto& tile=it->second;
            for(int x=std::max(-2,tx*side);x<=std::min(side,(tx+1)*side-1);++x) {
                const int i=iy*side+(x+side)%side;
                halo[hy*pitch+x+2]={tile.material[i],tile.folds[i],tile.solid[i]};
            }
        }
    }
    std::array<unsigned char,texels*texels*4> rgba{};
    for(int y=0;y<texels;++y) for(int x=0;x<texels;++x) {
        const int cx=x/2+2,cy=y/2+2,k=cy*pitch+cx;
        const auto& center=halo[k];
        if(center.solid || center.m.density()<.0015F) continue;
        const int ix=cx-(x%2==0),iy=cy-(y%2==0);
        const float u=x%2?.25F:.75F,v=y%2?.25F:.75F;
        float low=0, high=0, pigment=0, groundDensity=0, upstream=0, fold=0;
        for(int b=0;b<2;++b) for(int a=0;a<2;++a) {
            const int n=(iy+b)*pitch+ix+a;
            const auto& s=halo[n];
            if(s.solid) continue;
            const float w=(a?u:1.F-u)*(b?v:1.F-v);
            const auto& upper=halo[n+pitch].solid || halo[n+2*pitch].solid?s:halo[n+2*pitch];
            low+=w*s.m.low;
            high+=w*upper.m.high;
            pigment+=w*s.m.pigment;
            groundDensity+=w*s.m.density();
            const auto& behind=halo[n-pitch-1];
            upstream+=w*(behind.solid?s.m.density():behind.m.density());
            fold+=w*s.fold;
        }
        const float density=low+.93F*high;
        if(density<.025F) continue;
        const float tint=std::clamp(3.F*(pigment/std::max(.01F,groundDensity)-.5F),-1.F,1.F);
        const float wx=static_cast<float>(key.first*extent+x*2+1),wy=static_cast<float>(key.second*extent+y*2+1);
        const float broad=grain((wx-.78F*wind*time)/17.F+.58F*tint,(wy+2.9F*time)/18.F);
        const float torn=grain(wx/8.4F-.74F*time+.70F*broad,wy/9.8F+.25F*time+.53F*tint);
        const float drift=.72F*broad+.28F*torn;
        fold=fold/(.65F+.72F*std::abs(fold));
        const float depth=std::max(0.F,density*(1.06F+.48F*drift+.19F*fold)-.050F-.09F*std::max(0.F,-drift-.12F));
        if(depth<=0) continue;
        const float shoulder=std::clamp((groundDensity-upstream)/(.28F+.58F*density),-1.F,1.F);
        const float light=.54F+.17F*fold+.24F*drift+.11F*tint+.27F*shoulder-.055F*std::min(1.F,density);
        const float col=densityColor(light)+5.F*drift;
        const float loft=high/std::max(.001F,low+high);
        auto* out=&rgba[(y*texels+x)*4];
        out[0]=static_cast<unsigned char>(col+1.5F-2.7F*loft);
        out[1]=static_cast<unsigned char>(col+3.3F);
        out[2]=static_cast<unsigned char>(col+1.F+2.2F*loft);
        out[3]=opticalAlpha(depth);
    }
    if(!t.texture.valid()) {
        t.texture=Texture{SDL_CreateTexture(renderer,SDL_PIXELFORMAT_RGBA32,SDL_TEXTUREACCESS_STREAMING,texels,texels)};
        if(!t.texture.valid()) return;
        SDL_SetTextureScaleMode(t.texture.get(),SDL_SCALEMODE_NEAREST);
        SDL_SetTextureBlendMode(t.texture.get(),SDL_BLENDMODE_BLEND);
    }
    if(SDL_UpdateTexture(t.texture.get(),nullptr,rgba.data(),texels*4)) t.uploaded=tick;
}

void SmokeScreenVfx::draw(SDL_Renderer* renderer,Rect visible) const {
    if(!field_ || !renderer) return;
    for(const auto& [key,t]:field_->tiles) {
        const Rect box{{float(key.first*extent),float(key.second*extent)},{extent,extent}};
        if(!t.occupied || !intersects(visible,box)) continue;
        if(t.uploaded!=field_->tick) field_->upload(key,t,renderer);
        if(t.uploaded==field_->tick) {
            const SDL_FRect dst{box.position.x,box.position.y,extent,extent};
            SDL_RenderTexture(renderer,t.texture.get(),nullptr,&dst);
        }
    }
}

