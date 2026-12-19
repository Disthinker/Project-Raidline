#include "raid_blood_vfx.h"
#include <fstream>
#include "ui_raid_visibility_v6.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace {
constexpr float gravity = 2200.0F;
constexpr float contactSeconds = .030F;
constexpr float travelScale = 1.5F;
constexpr float mainStainScale = 1.5F;
constexpr float largeBodySize = 64.0F;
constexpr float degrees = std::numbers::pi_v<float> / 180.0F;
constexpr std::size_t airLimit = 80, seenLimit = 512, textureLimit = 64;
constexpr std::array mainStamps{
    std::array<std::string_view,7>{".....x.....","..x.xx.x...",".xxoooxx.x.","xxooooooxx.",".xoooooxxx.","..xxoxxx...",".....x....."},
    std::array<std::string_view,7>{"...x.x.....","..xxox.x...",".xoooooxx..","xxooooooxxx",".xxooooox..","...xxoxx...","....x......"}};
constexpr std::array satelliteStamps{
    std::array<std::string_view,3>{".x.","xox",".x."},
    std::array<std::string_view,3>{".x..","xox.","..xx"},
    std::array<std::string_view,3>{"x.","ox",".x"}};
Vec2 rotate(Vec2 p, float a) {
    const float c = std::cos(a), s = std::sin(a);
    return {p.x*c-p.y*s,p.x*s+p.y*c};
}
Vec2 offset(Vec2 p, Vec2 direction, float distance) {
    return {p.x+direction.x*distance,p.y+direction.y*distance};
}
float distance(Vec2 a,Vec2 b) { return std::hypot(a.x-b.x,a.y-b.y); }
bool hitsWall(Vec2 a, Vec2 b, std::span<const Rect> walls) {
    for (const auto &wall : walls) {
        SDL_FRect bounds{wall.position.x,wall.position.y,wall.size.x,wall.size.y};
        float x0=a.x,y0=a.y,x1=b.x,y1=b.y;
        if (SDL_GetRectAndLineIntersectionFloat(&bounds,&x0,&y0,&x1,&y1)) return true;
    }
    return false;
}
float travelLimit(Vec2 from, Vec2 direction, float travel, std::span<const Rect> walls) {
    Vec2 end = offset(from,direction,travel);
    for (const auto &wall : walls) {
        SDL_FRect bounds{wall.position.x,wall.position.y,wall.size.x,wall.size.y};
        float x0=from.x,y0=from.y,x1=end.x,y1=end.y;
        if (SDL_GetRectAndLineIntersectionFloat(&bounds,&x0,&y0,&x1,&y1))
            end = {x0,y0};
    }
    const float length = std::hypot(direction.x,direction.y);
    const float clipped = distance(from,end);
    return clipped >= travel*length-.001F ? travel : std::max(0.0F,clipped-1.0F)/length;
}
struct HitRandom {
    std::uint64_t state;
    float between(float low,float high) {
        state ^= state >> 12;
        state ^= state << 25;
        state ^= state >> 27;
        const auto value = (state * 2685821657736338717ULL) >> 40;
        return std::lerp(low,high,static_cast<float>(value)/16777216.0F);
    }
};
// Find the back surface along the same incoming vector used for the hit.
float bodyExit(Vec2 point,Vec2 direction,const Rect &body) {
    const auto alongAxis=[](float pointAxis,float delta,float min,float max) {
        if (std::abs(delta)<.0001F) return 1024.0F;
        return std::max(0.0F,((delta>0.0F ? max : min)-pointAxis)/delta);
    };
    return std::min(alongAxis(point.x,direction.x,body.position.x,body.position.x+body.size.x),
                    alongAxis(point.y,direction.y,body.position.y,body.position.y+body.size.y));
}

struct LiquidPoint {
    Vec2 at;
    bool visible;
};

Vec2 liquidEdge(LiquidPoint a,LiquidPoint b,const UiRaidVisibilityV6 &visibility) {
    if (!a.visible) std::swap(a,b);
    for (int i=0;i<4;++i) {
        const Vec2 mid{(a.at.x+b.at.x)*.5F,(a.at.y+b.at.y)*.5F};
        if (visibility.visiblePoint(mid)) a.at=mid;
        else b.at=mid;
    }
    return a.at;
}

void appendLiquidTriangle(std::vector<SDL_Vertex> &vertices,const std::array<LiquidPoint,3> &triangle,
                          SDL_FColor color,const UiRaidVisibilityV6 &visibility) {
    std::array<Vec2,4> clipped;
    std::size_t count=0;
    for (std::size_t i=0;i<triangle.size();++i) {
        const auto a=triangle[i], b=triangle[(i+1)%triangle.size()];
        if (a.visible) clipped[count++]=a.at;
        if (a.visible!=b.visible) clipped[count++]=liquidEdge(a,b,visibility);
    }
    for (std::size_t i=1;i+1<count;++i)
        for (const auto p : {clipped[0],clipped[i],clipped[i+1]})
            vertices.push_back({{p.x,p.y},color,{}});
}

void appendLiquid(std::vector<SDL_Vertex> &vertices,Vec2 tail,Vec2 head,float width,float tailWidth,
                  SDL_FColor color,const UiRaidVisibilityV6 &visibility) {
    const Vec2 axis{head.x-tail.x,head.y-tail.y};
    const float length=std::hypot(axis.x,axis.y);
    const Vec2 tangent=length>.01F ? Vec2{axis.x/length,axis.y/length} : Vec2{1,0};
    const Vec2 normal{-tangent.y,tangent.x};
    const float shoulder=std::max(0.0F,length-width*.22F);
    const float tip=length+width*.45F;
    const auto row=[&](float along,float halfWidth) {
        const auto middle=offset(tail,tangent,along);
        const auto first=offset(middle,normal,halfWidth), last=offset(middle,normal,-halfWidth);
        return std::array<LiquidPoint,3>{{{first,visibility.visiblePoint(first)},
            {middle,visibility.visiblePoint(middle)},{last,visibility.visiblePoint(last)}}};
    };
    // Small strips preserve visible fragments near a wall or vision boundary.
    auto previous=row(0.F,tailWidth*.5F);
    const int segments=std::max(1,static_cast<int>(std::ceil(shoulder/3.F)));
    for (int i=1;i<=segments+1;++i) {
        const float t=std::min(1.0F,static_cast<float>(i)/segments);
        const auto next=i<=segments ? row(shoulder*t,std::lerp(tailWidth,width,t)*.5F)
                                    : row(tip,0.F);
        for (int side=0;side<2;++side) {
            appendLiquidTriangle(vertices,{previous[side],next[side],previous[side+1]},color,visibility);
            if (i<=segments)
                appendLiquidTriangle(vertices,{next[side],next[side+1],previous[side+1]},color,visibility);
        }
        previous=next;
    }
}
}

Vec2 RaidBloodVfx::Particle::point(float time) const {
    const float progress=std::clamp((1.0F-std::exp(-drag*time))/(1.0F-std::exp(-drag*life)),0.F,1.F);
    // Transfer speed to the leading frames without extending the final landing.
    const float impulse=std::lerp(progress,1.F-(1.F-progress)*(1.F-progress),.60F);
    return offset(from,direction,travel*impulse);
}

namespace {
constexpr int poolSize=53, poolArea=poolSize*poolSize, poolVariants=4, poolHeadings=24;
constexpr float settledWidth=73.F, settledHeight=30.F, settledOrigin=14.F;
constexpr int poolMaskBytes=poolArea*2*poolVariants*poolHeadings;

std::uint64_t deathVariation(std::uint64_t x) {
    x=(x^(x>>30))*0xbf58476d1ce4e5b9ULL;
    x=(x^(x>>27))*0x94d049bb133111ebULL;
    return x^(x>>31);
}
}

bool RaidBloodVfx::loadSettledInfected(SDL_Renderer *renderer,const std::filesystem::path &path) {
    auto texture=loadInventoryTexture(renderer,path);
    float width{},height{};
    if (!texture.valid() || !SDL_GetTextureSize(texture.get(),&width,&height) ||
        width!=settledWidth || height!=2.F*settledHeight) return false;
    SDL_SetTextureScaleMode(texture.get(),SDL_SCALEMODE_NEAREST);
    settledInfected_=std::move(texture);
    return true;
}

bool RaidBloodVfx::loadHeadPools(const std::filesystem::path &path) {
    std::ifstream input(path,std::ios::binary|std::ios::ate);
    if (!input || input.tellg()!=poolMaskBytes+4) return false;
    input.seekg(0);
    std::array<char,4> header{};
    if (!input.read(header.data(),header.size()) || std::string_view(header.data(),header.size())!="HPL1") return false;
    std::vector<std::uint8_t> data(poolMaskBytes);
    if (!input.read(reinterpret_cast<char*>(data.data()),data.size())) return false;
    headPoolMasks_=std::move(data);
    return true;
}

void RaidBloodVfx::clear() {
    ++generation_;
    seconds_=0.;
    releaseTextures();
    spaces_.clear();
    active_=nullptr;
    spaceId_.clear();
    air_.clear();
}

void RaidBloodVfx::releaseTextures() { images_.clear(); }

void RaidBloodVfx::enterSpace(std::string_view space) {
    if (space == spaceId_) return;
    for (const auto &drop : air_)
        if (drop.age<drop.life) settle(drop);
    air_.clear();
    releaseTextures();
    spaceId_=space;
    const auto found=spaces_.find(spaceId_);
    active_=found==spaces_.end() ? nullptr : &found->second;
}

void RaidBloodVfx::settle(const Particle &drop) {
    if (!active_ || !drop.lands) return;
    for (auto pixel : drop.deposits) deposit(pixel,false);
}

void RaidBloodVfx::deposit(Deposit pixel,bool pool) {
    const int x=pixel.x%tileSize, y=pixel.y%tileSize;
    auto &tile=active_->ground[{pixel.x/tileSize,pixel.y/tileSize}];
    auto &coverage=(pool ? tile.poolCoverage : tile.coverage)[y*tileSize+x];
    if (coverage>=pixel.coverage) return;
    coverage=pixel.coverage;
    tile.left=std::min(tile.left,x);
    tile.top=std::min(tile.top,y);
    tile.right=std::max(tile.right,x+1);
    tile.bottom=std::max(tile.bottom,y+1);
    ++tile.revision;
}

void RaidBloodVfx::advance(float seconds) {
    if (seconds <= 0.0F) return;
    seconds_+=seconds;
    if (active_) std::erase_if(active_->pools,[&](Pool &pool) {
        if (seconds_<pool.starts) return false;
        const int phase=std::min(38,static_cast<int>((seconds_-pool.starts)/.03));
        if (phase==pool.applied) return false;
        pool.applied=phase;
        for (const auto &p:pool.pixels)
            if (p.frame<=phase) deposit({p.x,p.y,static_cast<std::uint8_t>(
                p.opacity*std::min(3,phase-p.frame+1)/3)},true);
        return phase>=38;
    });
    std::erase_if(air_,[&](Particle &drop) {
        const float previousAge=drop.age;
        drop.age+=seconds;
        if (previousAge<drop.life && drop.age>=drop.life) settle(drop);
        return drop.age>=drop.life+(drop.lands ? contactSeconds : 0.F);
    });
}

void RaidBloodVfx::addHeadDeath(const HitResult &hit,Vec2 worldSize,Vec2 incoming,
    std::span<const Rect> nearbyWalls,std::uint64_t seed) {
    if (!hit.fatalUnarmoredHead || headPoolMasks_.empty() ||
        active_->headDeaths.contains(hit.targetId)) return;
    const auto mix=deathVariation(hit.targetId^seed^0xd077d9e15a35ULL);
    const auto &body=hit.exposedInfectedImpact->targetBounds;
    const bool ruptured=(mix&3U)==0U;
    const bool flipped=incoming.x<0.F;
    const float outward=flipped ? 1.F : -1.F;
    const Vec2 anchor{body.position.x+body.size.x*(.5F+outward*.22F),
                      body.position.y+body.size.y*.88F};
    const double settlesAt=seconds_+25./60.;
    active_->headDeaths.emplace(hit.targetId,SettledInfected{anchor,settlesAt,ruptured,flipped});
    // These are the two authored head-side offsets measured from the same cel anchor.
    const Vec2 floor{anchor.x+outward*(ruptured ? -1.F : 7.F),anchor.y+2.F};
    const int heading=flipped ? 12 : 0;
    const int variant=static_cast<int>((mix>>2)%poolVariants);
    const auto *mask=headPoolMasks_.data()+(variant*poolHeadings+heading)*2*poolArea;
    Pool pool{settlesAt};
    for (int y=0;y<poolSize;++y) for (int x=0;x<poolSize;++x) {
        const int i=y*poolSize+x;
        if (!mask[i]) continue;
        const int wx=static_cast<int>(std::round(floor.x))+x-poolSize/2;
        const int wy=static_cast<int>(std::round(floor.y))+y-poolSize/2;
        if (wx<0 || wy<0 || wx>=worldSize.x || wy>=worldSize.y ||
            hitsWall(floor,{wx+.5F,wy+.5F},nearbyWalls)) continue;
        pool.pixels.push_back({wx,wy,mask[i],mask[i+poolArea]});
    }
    if (!pool.pixels.empty()) active_->pools.push_back(std::move(pool));
    if (!ruptured) return;

    HitRandom random{mix|1ULL};
    for (int i=0;i<12;++i) {
        const bool fragment=i<5;
        const float angle=fragment ? std::numbers::pi_v<float> : 1.4F;
        const auto direction=rotate(incoming,random.between(-angle,angle));
        const float height=random.between(14.F,26.F);
        const float lift=random.between(32.F,70.F);
        const float life=(lift+std::sqrt(lift*lift+2.F*gravity*height))/gravity;
        const float speed=fragment ? random.between(100.F,218.F) : random.between(96.F,210.F);
        const Vec2 origin{hit.position.x,hit.position.y+height};
        Particle drop{origin,direction,travelLimit(origin,direction,speed*life*.70F,nearbyWalls),
            1.8F,-.002F*i,life,height,lift,fragment?3.6F:2.0F,.026F,true,{},fragment};
        const auto landing=drop.point(life);
        const int x=static_cast<int>(std::round(landing.x)),y=static_cast<int>(std::round(landing.y));
        if (x>=0 && y>=0 && x<worldSize.x && y<worldSize.y && !hitsWall(hit.position,landing,nearbyWalls))
            drop.deposits.push_back({x,y,193});
        air_.push_back(std::move(drop));
        if (air_.size()>airLimit) {
            if (air_.front().age<air_.front().life) settle(air_.front());
            air_.erase(air_.begin());
        }
    }
}

void RaidBloodVfx::accept(const HitResult &hit, Vec2 worldSize,std::span<const Rect> walls,std::uint64_t seed) {
    if (!hit.shotId || !hit.exposedInfectedImpact) return;
    const auto &[velocity,body]=*hit.exposedInfectedImpact;
    const float length=std::hypot(velocity.x,velocity.y);
    if (!(length > 0.001F)) return;
    if (!active_) active_=&spaces_[spaceId_];
    const auto key=std::pair{hit.shotId,hit.targetId};
    if (std::ranges::find(active_->seen,key)!=active_->seen.end()) return;
    active_->seen.push_back(key);
    if (active_->seen.size()>seenLimit) active_->seen.pop_front();
    HitRandom random{(hit.shotId*0x9e3779b97f4a7c15ULL ^ hit.targetId) | 1ULL};
    const Vec2 incoming{velocity.x/length,velocity.y/length};
    const auto at=hit.position;
    // Enclose the small-body exit, the longest drop path and its floor stamp.
    constexpr float impactReach=192.F;
    std::vector<Rect> nearbyWalls;
    for (const auto &wall : walls)
        if (wall.position.x<=at.x+impactReach && wall.position.x+wall.size.x>=at.x-impactReach &&
            wall.position.y<=at.y+impactReach && wall.position.y+wall.size.y>=at.y-impactReach)
            nearbyWalls.push_back(wall);
    addHeadDeath(hit,worldSize,incoming,nearbyWalls,seed);
    const Vec2 impactCenter{body.position.x+body.size.x*.5F,body.position.y+body.size.y*.5F};
    const Vec2 side{-incoming.y,incoming.x};
    const float span=std::abs(side.x)*body.size.x+std::abs(side.y)*body.size.y;
    const float fromCenter=(at.x-impactCenter.x)*side.x+(at.y-impactCenter.y)*side.y;
    const bool grazing=hit.region != HitRegion::Head && span>0.F && std::abs(fromCenter)>span*.36F;
    const bool small=std::max(body.size.x,body.size.y)<largeBodySize;
    const bool forward=small && !grazing;
    const Vec2 mainDirection=grazing ? offset({},side,fromCenter>=0.F ? 1.F : -1.F)
                                    : offset({},incoming,forward ? 1.F : -1.F);
    const float exitDistance=forward ? bodyExit(at,incoming,body)+1.0F : 0.0F;
    const Vec2 stem=offset(at,incoming,travelLimit(at,incoming,exitDistance,nearbyWalls));
    for (int i=0;i<11;++i) {
        const bool lands=i<4;
        const int index=lands ? i : i-4;
        const float fraction=(index+random.between(.08F,.92F))/(lands ? 4.F : 7.F);
        const bool sideDrop=!lands && index>=5 && !grazing;
        const float angle=sideDrop ? (index==5 ? -92.F : 92.F)
            : std::lerp(lands ? -36.F : -64.F, lands ? 40.F : 68.F, fraction);
        const auto direction=rotate(mainDirection,angle*degrees);
        const float height=lands ? random.between(25.F,31.F) : 0.0F;
        const float lift=lands ? random.between(38.F,63.F) : 0.0F;
        const float life=lands ? (lift+std::sqrt(lift*lift+2*gravity*height))/gravity : random.between(.048F,.110F);
        const float speed=lands ? random.between(48.F,148.F) : random.between(120.F,270.F);
        const float drag=lands ? 2.5F : 9.F;
        const float delay=lands ? .005F*index : random.between(0.F,.016F);
        const Vec2 anchor=sideDrop ? at : stem;
        const Vec2 origin{anchor.x,anchor.y+height};
        const Vec2 launch{direction.x,direction.y*(lands ? .55F : 1.F)};
        const float travel=travelScale*speed*(1.F-std::exp(-drag*life))/drag;
        Particle drop{origin,launch,travelLimit(origin,launch,travel,nearbyWalls),drag,-delay,life,height,lift,
                      lands ? (index==0 ? random.between(5.0F,6.2F) : random.between(2.7F,4.2F))
                            : random.between(1.0F,2.1F),
                      lands ? random.between(.025F,.043F) : 0.0F,lands,{}};
        if (lands) {
            const auto center=drop.point(life);
            const std::span<const std::string_view> stamp=index==0
                ? std::span<const std::string_view>{mainStamps[random.between(0.F,1.F)>=.5F]}
                : std::span<const std::string_view>{satelliteStamps[index-1]};
            const float rotation=static_cast<int>(random.between(0.F,8.F))*45.F*degrees;
            const float scale=index==0 ? mainStainScale : 1.F;
            const int radius=index==0 ? 11 : 3;
            for (int y=-radius;y<=radius;++y) for (int x=-radius;x<=radius;++x) {
                const auto uv=rotate({x/scale,y/scale},rotation);
                const int v=static_cast<int>(std::floor(uv.y+stamp.size()*.5F));
                if (v<0 || v>=static_cast<int>(stamp.size())) continue;
                const int u=static_cast<int>(std::floor(uv.x+stamp[v].size()*.5F));
                if (u<0 || u>=static_cast<int>(stamp[v].size()) || stamp[v][u]=='.') continue;
                const int wx=static_cast<int>(std::round(center.x))+x, wy=static_cast<int>(std::round(center.y))+y;
                if (wx<0 || wy<0 || wx>=worldSize.x || wy>=worldSize.y ||
                    hitsWall(at,{wx+.5F,wy+.5F},nearbyWalls)) continue;
                drop.deposits.push_back({wx,wy,static_cast<std::uint8_t>(stamp[v][u]=='o' ? 231 : 150)});
            }
        }
        air_.push_back(std::move(drop));
        if (air_.size()>airLimit) {
            if (air_.front().age<air_.front().life) settle(air_.front());
            air_.erase(air_.begin());
        }
    }
}

void RaidBloodVfx::drawGround(SDL_Renderer *renderer,Rect visible,UiRaidVisibilityV6 &visibility) {
    if (!active_ || active_->ground.empty()) return;
    const int left=std::max(0,static_cast<int>(std::floor(visible.position.x/tileSize)));
    const int top=std::max(0,static_cast<int>(std::floor(visible.position.y/tileSize)));
    const int right=static_cast<int>(std::floor((visible.position.x+visible.size.x)/tileSize));
    const int bottom=static_cast<int>(std::floor((visible.position.y+visible.size.y)/tileSize));
    if (left>right || top>bottom) return;
    ++drawCount_;
    for (int x=left;x<=right;++x) {
        const TileCoord lower{x,top}, upper{x,bottom};
        const auto end=active_->ground.upper_bound(upper);
        for (auto it=active_->ground.lower_bound(lower);it!=end;++it) {
            const auto &[coord,tile]=*it;
            const Rect rect{{static_cast<float>(x*tileSize+tile.left),static_cast<float>(coord.second*tileSize+tile.top)},
                            {static_cast<float>(tile.right-tile.left),static_cast<float>(tile.bottom-tile.top)}};
            static_cast<void>(visibility.drawItem(renderer,rect,[&](const SDL_FRect &dest) {
                if (!images_.contains(coord) && images_.size()>=textureLimit)
                    images_.erase(std::ranges::min_element(images_,{},[](const auto &entry){return entry.second.use;}));
                auto &image=images_[coord];
                image.use=drawCount_;
                if (!image.texture.valid()) {
                    image.texture=Texture{SDL_CreateTexture(renderer,SDL_PIXELFORMAT_RGBA32,SDL_TEXTUREACCESS_STREAMING,tileSize,tileSize)};
                    if (!image.texture.valid()) return;
                    SDL_SetTextureBlendMode(image.texture.get(),SDL_BLENDMODE_BLEND);
                    SDL_SetTextureScaleMode(image.texture.get(),SDL_SCALEMODE_NEAREST);
                }
                if (image.revision!=tile.revision) {
                    std::array<std::uint8_t,4*tileSize*tileSize> pixels;
                    for (std::size_t i=0;i<tile.coverage.size();++i) {
                        constexpr std::array spray{103,32,37};
                        constexpr std::array pool{143,25,36};
                        const int top=tile.poolCoverage[i];
                        const int under=tile.coverage[i]*(255-top)/255;
                        const int opacity=top+under;
                        for (int c=0;c<3;++c)
                            pixels[4*i+c]=static_cast<std::uint8_t>(opacity ?
                                (pool[c]*top+spray[c]*under)/opacity : spray[c]);
                        pixels[4*i+3]=static_cast<std::uint8_t>(opacity);
                    }
                    if (!SDL_UpdateTexture(image.texture.get(),nullptr,pixels.data(),tileSize*4)) return;
                    image.revision=tile.revision;
                }
                const SDL_FRect source{static_cast<float>(tile.left),static_cast<float>(tile.top),rect.size.x,rect.size.y};
                SDL_RenderTexture(renderer,image.texture.get(),&source,&dest);
            }));
        }
    }
}

Vec2 RaidBloodVfx::Particle::airbornePoint(float time) const {
    auto p=point(time);
    p.y-=std::max(0.F,height+lift*time-.5F*gravity*time*time);
    return p;
}

bool RaidBloodVfx::hasHeadDeath(CombatTargetId id) const noexcept {
    return active_ && active_->headDeaths.contains(id);
}

void RaidBloodVfx::drawSettledInfected(SDL_Renderer *renderer,UiRaidVisibilityV6 &visibility) const {
    if (!active_ || !settledInfected_.valid()) return;
    for (const auto &[id,body] : active_->headDeaths) {
        if (seconds_<body.settlesAt) continue;
        const float left=body.headAnchor.x-(body.flipped ? settledWidth-settledOrigin : settledOrigin);
        const Rect bounds{{left,body.headAnchor.y-settledOrigin},{settledWidth,settledHeight}};
        const SDL_FRect source{0,body.ruptured ? settledHeight : 0.F,settledWidth,settledHeight};
        static_cast<void>(visibility.drawRemains(renderer,"head/"+std::to_string(generation_)+"/"+std::to_string(id),bounds,[&](const SDL_FRect &dest) {
            SDL_RenderTextureRotated(renderer,settledInfected_.get(),&source,&dest,0.,nullptr,
                                     body.flipped ? SDL_FLIP_HORIZONTAL : SDL_FLIP_NONE);
        }));
    }
}

void RaidBloodVfx::drawAir(SDL_Renderer *renderer,const UiRaidVisibilityV6 &visibility) const {
    if (air_.empty()) return;
    SDL_BlendMode blend{};
    SDL_GetRenderDrawBlendMode(renderer,&blend);
    SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_BLEND);
    std::vector<SDL_Vertex> vertices;
    vertices.reserve(air_.size()*48);
    for (const auto &drop : air_) {
        if (drop.age<0.F) continue;
        if (drop.age>=drop.life) {
            const auto p=drop.point(drop.life);
            const float fade=1.F-(drop.age-drop.life)/contactSeconds;
            const float width=drop.width*(1.2F+.8F*(1.F-fade));
            appendLiquid(vertices,offset(p,{-1,0},width*.35F),offset(p,{1,0},width*.35F),
                       drop.width*.45F,drop.width*.28F,{.61F,.16F,.18F,.65F*fade},visibility);
            continue;
        }
        if (drop.ruptureFragment) {
            const auto center=drop.airbornePoint(drop.age);
            const auto axis=rotate({1,0},18.F*drop.age+drop.direction.y);
            const auto p=offset(center,axis,-drop.width*.65F);
            const auto q=offset(center,axis,drop.width*.55F);
            appendLiquid(vertices,p,q,drop.width*.80F,drop.width*.34F,
                         {.61F,.16F,.20F,.96F-.28F*drop.age/drop.life},visibility);
            continue;
        }
        const bool leadingDrop=drop.width>=5.0F;
        const float headTime=leadingDrop ? std::max(drop.age,.012F) : drop.age;
        const Vec2 head=drop.airbornePoint(headTime);
        const bool connected=drop.age<drop.detachTime;
        const float trail=connected ? 0.F : std::max(0.F,drop.age-(drop.lands ? .014F : .010F));
        const Vec2 tail=drop.airbornePoint(trail);
        const float fade=drop.lands ? .97F-.22F*drop.age/drop.life : .78F*(1.F-drop.age/drop.life);
        const SDL_FColor color=leadingDrop ? SDL_FColor{.83F,.20F,.23F,fade}
                                          : SDL_FColor{.71F,.15F,.19F,fade};
        appendLiquid(vertices,tail,head,drop.width,drop.width*(connected ? .26F : .62F),color,visibility);
    }
    if (!vertices.empty())
        SDL_RenderGeometry(renderer,nullptr,vertices.data(),static_cast<int>(vertices.size()),nullptr,0);
    SDL_SetRenderDrawBlendMode(renderer,blend);
}
