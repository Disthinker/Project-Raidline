#include "ui_raid_visibility_v6.h"
#include "home_town_spatial.h"
#include "raid_visibility.h"
#include <utility>

#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <numbers>

namespace
{
constexpr float tau = 2.0F * std::numbers::pi_v<float>;
constexpr float kPreviewFeather = 48.0F;
constexpr int itemSize = 192;

float dot(Vec2 a, Vec2 b) noexcept { return a.x*b.x + a.y*b.y; }
Vec2 from(Vec2 a, Vec2 b) noexcept { return {b.x-a.x, b.y-a.y}; }
Vec2 at(Vec2 a, Vec2 d, float t) noexcept { return {a.x+d.x*t, a.y+d.y*t}; }
bool equal(Vec2 a, Vec2 b) noexcept { return a.x == b.x && a.y == b.y; }
float smooth(float t) noexcept
{
    t = std::clamp(t, 0.0F, 1.0F);
    return t*t*(3.0F-2.0F*t);
}

// Limit the ray to its first wall. The broad phase keeps distant geometry
// out of the presentation query, including on large procedural maps.
float firstWall(Vec2 origin, Vec2 direction, float limit,
                const RaidSpaceBlockerIndex &index, const std::vector<std::size_t> &candidates)
{
    for (const auto i : candidates) {
        const Rect r = index.blockerBounds(i);
        float enter = 0.0F, leave = limit;
        const auto slab = [&](float start, float delta, float low, float high) {
            if (std::abs(delta) < 0.000001F) return start >= low && start <= high;
            float a = (low-start)/delta, b = (high-start)/delta;
            if (a>b) std::swap(a,b);
            enter = std::max(enter,a);
            leave = std::min(leave,b);
            return enter <= leave;
        };
        if (slab(origin.x,direction.x,r.position.x,r.position.x+r.size.x) &&
            slab(origin.y,direction.y,r.position.y,r.position.y+r.size.y) && leave > 0.0001F)
            limit = enter;
    }
    return limit;
}

struct TargetState
{
    SDL_Renderer *renderer;
    SDL_Texture *target;
    SDL_Rect viewport{}, clip{};
    bool viewportSet, clipSet;
    float sx{},sy{};
    SDL_BlendMode blend{};
    Uint8 r{},g{},b{},a{};
    explicit TargetState(SDL_Renderer *render)
        : renderer(render), target(SDL_GetRenderTarget(render)),
          viewportSet(SDL_RenderViewportSet(render)), clipSet(SDL_RenderClipEnabled(render))
    {
        SDL_GetRenderViewport(renderer,&viewport);
        SDL_GetRenderClipRect(renderer,&clip);
        SDL_GetRenderScale(renderer,&sx,&sy);
        SDL_GetRenderDrawBlendMode(renderer,&blend);
        SDL_GetRenderDrawColor(renderer,&r,&g,&b,&a);
    }
    ~TargetState() { restore(); }
    void restore() const
    {
        SDL_SetRenderTarget(renderer,target);
        SDL_SetRenderScale(renderer,sx,sy);
        SDL_SetRenderViewport(renderer,viewportSet ? &viewport : nullptr);
        SDL_SetRenderClipRect(renderer,clipSet ? &clip : nullptr);
        SDL_SetRenderDrawBlendMode(renderer,blend);
        SDL_SetRenderDrawColor(renderer,r,g,b,a);
    }
};

bool clearItemTarget(SDL_Renderer *renderer, SDL_Texture *texture)
{
    if (!SDL_SetRenderTarget(renderer,texture) || !SDL_SetRenderScale(renderer,1.f,1.f) ||
        !SDL_SetRenderViewport(renderer,nullptr) || !SDL_SetRenderClipRect(renderer,nullptr))
        return false;
    SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(renderer,0,0,0,0);
    return SDL_RenderClear(renderer);
}
}

void UiRaidVisibilityV6::prepare(const UiVisibilityField &field, const RaidSpaceBlockerIndex &walls,
    RaidSmokeSight smoke, float brightness, Rect visible, std::uint64_t revision, std::string_view space,
    const HomeTownRoom *room, std::shared_ptr<const RaidIlluminatedObservation> illumination)
{
    if (room && !furnishedTownRoom(room->id)) room=nullptr;
    const bool changed=townRoom_!=room || blockers_!=&walls || revision!=revision_ || space!=space_;
    faces_.clear();
    if (changed) {
        shell_.reset();
        // BaseWorld emits the room walls first, then the active door and
        // dynamic obstacles. Fail closed if the geometry no longer matches.
        if (room && walls.allBlockerBounds().size()>=room->walls.size()) {
            std::vector<BallisticBlocker> structural;
            bool matches=true;
            for (std::size_t i=0; i<walls.allBlockerBounds().size(); ++i) {
                const auto box=walls.blockerBounds(i);
                if (i<room->walls.size() && (!equal(box.position,room->walls[i].position) ||
                    !equal(box.size,room->walls[i].size))) matches=false;
                if (townOcclusion(*room,i)==TownOcclusion::Solid)
                    structural.push_back({i+1,box});
            }
            if (matches) shell_=RaidSpaceBlockerIndex::build(room->size,structural);
        }
    }
    outlineDirty_ |= changed || smoke_ != smoke;
    townRoom_ = room;
    outlineDirty_ |= !equal(field.observer,field_.observer) || !equal(field.forward,field_.forward) ||
        !equal(field.lamp,field_.lamp) || field.radius != field_.radius ||
        field.beamExtension != field_.beamExtension || field.maximumGroundReach != field_.maximumGroundReach ||
        blockers_ != &walls || revision != revision_ || space != space_;
    blockers_ = &walls;
    revision_ = revision;
    if (space != space_) space_ = space;
    bool crossed=false;
    if(room) for(const auto &p:townPartitions(room->id))
        crossed |= p.contains(field_.observer)!=p.contains(field.observer);
    field_ = field;
    if (changed || crossed) projectFurniture();
    smoke_ = smoke;
    illumination_ = std::move(illumination);
    visible_ = visible;
    shade_ = 0.044F * std::pow(1.0F-std::clamp(brightness,0.0F,1.0F),2.35F);
}

void UiRaidVisibilityV6::projectFurniture()
{
    surfaces_.clear();
    solids_.clear();
    shadowIds_.clear();
    if (!shell_) return;
    for (std::size_t i=0;i<blockers_->allBlockerBounds().size();++i) {
        const auto kind=townOcclusion(*townRoom_,i);
        if (kind==TownOcclusion::Solid) {
            const auto b=blockers_->blockerBounds(i);
            solids_.push_back({b.position.x,b.position.y,b.size.x,b.size.y});
            continue;
        }
        const auto b=townFootprint(*townRoom_,i);
        if (!survivalVisible(townRoom_->id,field_.observer,
                {b.position.x+b.size.x*.5F,b.position.y+b.size.y*.5F})) continue;
        if (b.size.x<=0 || b.size.y<=0) continue;
        const double narrow=std::min(b.size.x,b.size.y), wide=std::max(b.size.x,b.size.y);
        const double height=kind==TownOcclusion::Tall?48.:kind==TownOcclusion::Narrow?35.:18.;
        const double limit=kind==TownOcclusion::Tall?std::min(200.,wide*1.6)
                         :kind==TownOcclusion::Narrow?std::min(68.,narrow*1.25):std::min(46.,wide*.82);
        shadowIds_.push_back(i);
        surfaces_.push_back({b.position.x,b.position.y,b.size.x,b.size.y,height,limit});
    }
}

float UiRaidVisibilityV6::coveredHeight(Vec2 p) const noexcept {
    return static_cast<float>(vision::cover({field_.observer.x,field_.observer.y,58},p.x,p.y,surfaces_));
}

void UiRaidVisibilityV6::receiver(std::size_t wall,std::span<const SDL_Rect> runs) {
    if (!shell_ || runs.empty()) return;
    if(wall<townRoom_->walls.size()) {
        const auto &b=townRoom_->walls[wall];
        if(!survivalVisible(townRoom_->id,field_.observer,
             {b.position.x+b.size.x*.5F,b.position.y+b.size.y*.5F})) return;
    }
    faces_.push_back({wall,runs});
}

// The ground and the opaque pixels above it have different receivers. Reuse
// the original draw order without uploading a second copy of the artwork.
bool UiRaidVisibilityV6::drawTownVeil(SDL_Renderer *renderer)
{
    const int x0=std::max(0,int(std::floor(visible_.position.x/2))-1);
    const int y0=std::max(0,int(std::floor(visible_.position.y/2))-1);
    const int x1=std::min(int(townRoom_->size.x/2),int(std::ceil((visible_.position.x+visible_.size.x)/2))+1);
    const int y1=std::min(int(townRoom_->size.y/2),int(std::ceil((visible_.position.y+visible_.size.y)/2))+1);
    if (x0>=x1 || y0>=y1) return true;
    const int w=x1-x0,h=y1-y0;
    if (!townVeil_.valid() || townVeil_.get()->w<w || townVeil_.get()->h<h) {
        townVeil_=Texture{SDL_CreateTexture(renderer,SDL_PIXELFORMAT_RGBA32,SDL_TEXTUREACCESS_STREAMING,
            int(townRoom_->size.x/2),int(townRoom_->size.y/2))};
        if (!townVeil_.valid() || !SDL_SetTextureBlendMode(townVeil_.get(),SDL_BLENDMODE_BLEND) ||
            !SDL_SetTextureScaleMode(townVeil_.get(),SDL_SCALEMODE_NEAREST)) return false;
    }
    const vision::Eye eye{field_.observer.x,field_.observer.y,58,field_.forward.x,field_.forward.y,field_.blindLength};
    weights_.resize(w*h);
    colors_.resize(w*h);
    auto *weight=weights_.data();
    auto *pixels=colors_.data();
    const auto tint=[](double a) {
        return SDL_Color{10,24,40,static_cast<Uint8>(std::lround(255*a))};
    };
    // Accumulate the same maximal weight as the reference. Project only
    // candidate columns per row. Exact ray tests include hard corner contact.
    std::fill_n(weight,w*h,0.F);
    const double rear=eye.radius*1.1;
    auto column=[&](double x){return std::clamp(int(std::floor(x/2))-x0,0,w);};
    auto row=[&](double y){return std::clamp(int(std::floor(y/2))-y0,0,h);};
    const int left=column(eye.x-rear),right=column(eye.x+rear+2);
    for(int j=row(eye.y-rear),end=row(eye.y+rear+2);j<end;++j)
        for(int i=left;i<right;++i)
            weight[j*w+i]=float(vision::rearTint(eye,2*(x0+i)+1,2*(y0+j)+1));
    const auto project=[&](const vision::Box &o,bool solid) {
        const double l=o.x-eye.x,r=l+o.w,t=o.y-eye.y,b=t+o.d;
        const int first=solid?0:row(o.y-o.cap-2),last=solid?h:row(o.y+o.d+o.cap+2);
        const int start=solid?0:column(o.x-o.cap-2),stop=solid?w:column(o.x+o.w+o.cap+2);
        for(int j=first;j<last;++j) {
            const double y=2*(y0+j)+1,dy=y-eye.y;
            double nearT=0,farT=1;
            if(dy) {
                nearT=std::max(0.,(dy>0?t:b)/dy);
                farT=std::min(1.,(dy>0?b:t)/dy);
                if(nearT>=1 || farT<=0 || nearT>farT) continue;
            } else if (t>0 || b<0) continue;
            // Project the four corners of the sliced box; clamp before
            // converting to int even when the observer grazes the edge.
            const auto bound=[&](double dx,double f,int outer,int pad) {
                if(!f) return outer;
                return column(std::clamp(eye.x+dx/f+pad,-1.,double(townRoom_->size.x+2)));
            };
            int begin=std::max(start,bound(l,l<0?nearT:farT,0,-2));
            int end=std::min(stop,bound(r,r>0?nearT:farT,w,4));
            auto *dest=weight+j*w;
            if(solid) {
                while(begin<end && vision::exitT(eye,2*(begin+x0)+1,y,o)<0) ++begin;
                while(begin<end && vision::exitT(eye,2*(end+x0)-1,y,o)<0) --end;
                if(begin<end) std::fill(dest+begin,dest+end,float(vision::solidShade));
            } else {
                for(int i=begin;i<end;++i) {
                    if(dest[i]>=.6F) continue;
                    const auto z=vision::cover(eye,2*(i+x0)+1,y,{&o,1});
                    if(z>0) dest[i]=std::max(dest[i],float(vision::band(.5*z)));
                }
            }
        }
    };
    for(const auto &o:solids_) project(o,true);
    for(const auto &o:surfaces_) project(o,false);
    for(int j=0;j<h;++j) for(int i=0;i<w;++i) {
        const int k=j*w+i;
        pixels[k]=tint(i && j && i+1<w && j+1<h ?
            vision::soften(weight[k],weight[k-1],weight[k+1],weight[k-w],weight[k+w]) : weight[k]);
    }
    // The cutaway back wall belongs to the foreground, not to the
    // inaccessible floor above it. Sample its room-facing edge, without
    // shading the empty backdrop (or revealing anything in the stockroom).
    const auto wallPanel=[&](int l,int t,int r,int b,int sampleY) {
        const int top=row(t),bottom=row(b);
        if(top>=bottom) return;
        for(int i=column(l),end=column(r);i<end;++i) {
            const double x=2*(x0+i)+1;
            const bool behind=sampleY>=0 && vision::wall(eye,x,sampleY,solids_);
            const auto z=sampleY>=0 ? vision::cover(eye,x,sampleY,surfaces_) : 0.;
            const auto base=sampleY>=0 ? vision::rearTint(eye,x,sampleY) : 0.;
            for(int j=top;j<bottom;++j) {
                // The back wall extends above low cover. Only the rows
                // within the shadow's height can receive it.
                const int height=b-2*(y0+j)-1;
                pixels[j*w+i].a=tint(behind ? vision::solidShade :
                    std::max(base,vision::band((z-height)*.5))).a;
            }
        }
    };
    if(townRoom_->id=="food") {
        const bool stock=townSupplyInStock(field_.observer);
        wallPanel(0,0,668,stock?22:148,-1);
        if(stock) {
            wallPanel(340,22,668,148,-1);
            wallPanel(40,22,340,108,109);
        } else wallPanel(40,148,636,274,275);
        wallPanel(0,0,26,546,-1);
        wallPanel(650,0,668,546,-1);
        wallPanel(0,534,668,546,-1);
    } else {
        if(townRoom_->id=="police") {
            wallPanel(0,0,1280,68,-1);
            wallPanel(236,68,1202,174,175);
        } else wallPanel(18,0,int(townRoom_->size.x)-18,106,107);
        // These partitions are blanked by TownSurvivalArt until the
        // threshold is crossed. No animated shadows on hidden areas.
        for(const auto &p:townPartitions(townRoom_->id)) if(!p.contains(field_.observer)) {
            wallPanel(p.left,0,p.right,p.back,-1);
            wallPanel(p.left,p.back,p.right,p.front,p.front+1);
        }
    }
    // One sample per column on the middle of each prop's footprint.
    // Stacked masks overwrite, never multiply. Lettering follows its surface.
    // The station is 640 columns across at native scale. Use the actual
    // visible span, including any padding around an optical projection.
    std::vector<int> columns(w);
    for(const auto &face:faces_) {
        const auto it=std::find(shadowIds_.begin(),shadowIds_.end(),face.wall);
        const auto *self=it==shadowIds_.end()?nullptr:&surfaces_[it-shadowIds_.begin()];
        std::fill(columns.begin(),columns.end(),-1);
        for (const auto &run:face.runs) {
            const int l=std::max(x0,run.x/2), r=std::min(x1,(run.x+run.w)/2);
            const int t=std::max(y0,run.y/2), b=std::min(y1,(run.y+run.h)/2);
            if (l>=r || t>=b) continue;
            for(int i=l;i<r;++i) {
                const double x=i*2+1;
                int &cached=columns[i-x0];
                if (cached<0) {
                    cached=0;
                    if(self){
                        const double y=self->y+self->d*.5;
                        const double z=vision::cover(eye,x,y,surfaces_,self);
                        cached=tint(vision::wall(eye,x,y,solids_)?vision::solidShade:
                            std::max(vision::rearTint(eye,x,y),vision::band(z/2))).a;
                    }
                }
                for(int j=t;j<b;++j) pixels[(j-y0)*w+i-x0].a=static_cast<Uint8>(cached);
            }
        }
    }
    const SDL_Rect area{0,0,w,h};
    const SDL_FRect src{0,0,float(w),float(h)},dst{float(2*x0),float(2*y0),float(2*w),float(2*h)};
    return SDL_UpdateTexture(townVeil_.get(),&area,pixels,w*sizeof(SDL_Color)) &&
           SDL_RenderTexture(renderer,townVeil_.get(),&src,&dst);
}

bool UiRaidVisibilityV6::actorSampleVisible(Vec2 p,float height) const noexcept {
    if(!blockers_ || !uiVisibilityOutsideBlindSpot(field_,p) || smoke_.blocks(field_.observer,p))return false;
    if(townRoom_ && !townRoomVisible(townRoom_->id,field_.observer,p)) return false;
    if(!shell_)return visiblePoint(p);
    return shell_->hasLineOfSight(field_.observer,p) && coveredHeight(p)<height &&
        lightExposure(p).coverage>0;
}

bool UiRaidVisibilityV6::rayClear(Vec2 origin, Vec2 point) const noexcept
{
    if (!blockers_ || smoke_.blocks(origin,point)) return false;
    if(townRoom_ && !townRoomVisible(townRoom_->id,field_.observer,point)) return false;
    if (!shell_ || !equal(origin,field_.observer))
        return blockers_->hasLineOfSight(origin,point);
    if (!shell_->hasLineOfSight(origin,point)) return false;
    return coveredHeight(point)<3.F;
}

UiItemExposure UiRaidVisibilityV6::groundExposure(Vec2 point) const noexcept {
    if(!blockers_ || !rayClear(field_.observer,point))return {};
    auto field=field_;
    // Static surfaces retain the radial and beam limits, including smoke.
    if(uiVisibilityOutsideBlindSpot(field,point))return exposure(point);
    const float d=std::hypot(point.x-field.observer.x,point.y-field.observer.y);
    const float coverage=std::clamp((field.radius-d)/field.bufferWidth,0.F,1.F);
    return {coverage,smooth(2.F*coverage)};
}

bool UiRaidVisibilityV6::drawRemains(SDL_Renderer *r,std::string id,Rect body,const ItemPainter &paint) {
    const auto key=std::make_pair(space_,std::move(id));
    auto mid=[](Rect b){return Vec2{b.position.x+b.size.x*.5F,b.position.y+b.size.y*.5F};};
    const bool observed=visiblePoint(mid(body));
    if(observed)remains_.insert_or_assign(key,body);
    auto entry=remains_.find(key);
    if(entry==remains_.end())return false;
    if(!observed && visiblePoint(mid(entry->second))){remains_.erase(entry);return false;}
    groundPass_=true;
    const bool full=drawItem(r,entry->second,paint);
    groundPass_=false;
    return observed && full;
}

// The caller has established line of sight at the sample height. A flare
// extends it only at a point witnessed by both the eye and the light. Do
// not widen the entire view radius or reuse the last frame's light disk.
UiItemExposure UiRaidVisibilityV6::lightExposure(Vec2 point) const noexcept
{
    const auto delta = from(field_.observer, point);
    const bool lampClear = field_.beamExtension > 0.0F && dot(delta, field_.forward) > 0.0F &&
        !smoke_.blocks(field_.lamp, point) && blockers_->hasLineOfSight(field_.lamp, point);
    const auto local = uiVisibilityItemExposure(field_, point, true, lampClear);
    if (!illumination_ || local.coverage >= 1.0F || !illumination_->pointVisible(point))
        return local;
    const auto &light = illumination_->source->fans.front();
    if (smoke_.blocks(light.observer, point))
        return local;
    const auto offset = from(light.observer, point);
    const auto margin = std::min(light.maximumDistance - std::hypot(offset.x, offset.y),
        illumination_->observer.maximumDistance - std::hypot(delta.x, delta.y));
    const float coverage = std::clamp(margin / field_.bufferWidth, 0.0F, 1.0F);
    return coverage > local.coverage ? UiItemExposure{coverage, smooth(2.0F * coverage)} : local;
}

UiItemExposure UiRaidVisibilityV6::exposure(Vec2 point) const noexcept
{
    const auto delta = from(field_.observer, point);
    const float maximum = forwardRadius();
    if ((!illumination_ && dot(delta, delta) >= maximum * maximum) ||
        !uiVisibilityOutsideBlindSpot(field_, point) || !rayClear(field_.observer, point))
        return {};
    return lightExposure(point);
}

bool UiRaidVisibilityV6::visiblePoint(Vec2 point) const noexcept
{
    return exposure(point).coverage > 0.0F;
}

bool UiRaidVisibilityV6::visibleLandmarkFace(Rect bounds) const noexcept
{
    const Vec2 eye = field_.observer;
    const float left = bounds.position.x, right = left + bounds.size.x;
    const float top = bounds.position.y, bottom = top + bounds.size.y;
    const Vec2 nearest{std::clamp(eye.x, left, right), std::clamp(eye.y, top, bottom)};
    const auto delta = from(eye, nearest);
    if (!illumination_ && dot(delta, delta) >= forwardRadius() * forwardRadius())
        return false;

    // Facility footprints are solid. End the sight ray just outside the visible
    // face so the building can't hide its own name. Other walls still block it.
    const auto exposed = [&](Vec2 face) {
        const auto towardEye = from(face, eye);
        const float length = std::hypot(towardEye.x, towardEye.y);
        return visiblePoint(length > 0.5F ? at(face, towardEye, 0.5F / length) : eye);
    };
    if (exposed(nearest))
        return true;
    if (eye.x < left || eye.x > right) {
        if (exposed({nearest.x, top}) || exposed({nearest.x, (top + bottom) * 0.5F}) ||
            exposed({nearest.x, bottom})) return true;
    }
    if (eye.y < top || eye.y > bottom) {
        return exposed({left, nearest.y}) || exposed({(left + right) * 0.5F, nearest.y}) ||
            exposed({right, nearest.y});
    }
    return false;
}

void UiRaidVisibilityV6::rebuildOutline()
{
    outlineDirty_ = false;
    const auto origin = field_.observer;
    const float maximum = forwardRadius();
    const auto &opaque=shell_ ? *shell_ : *blockers_;
    opaque.queryCandidateIndices({{origin.x-maximum,origin.y-maximum},{2*maximum,2*maximum}},candidates_);
    std::vector<float> angles;
    angles.reserve(133);
    for (int i=0;i<128;++i) angles.push_back(i*tau/128.0F);
    if (field_.beamExtension > 0.0F) {
        const float heading = std::atan2(field_.forward.y,field_.forward.x);
        for (float offset : {-26.0F,-5.0F,0.0F,5.0F,26.0F})
            angles.push_back(std::fmod(heading+offset*tau/360.0F+tau,tau));
    }
    std::sort(angles.begin(),angles.end());
    angles.erase(std::unique(angles.begin(),angles.end()),angles.end());
    outline_.clear();
    for (const float angle : angles) {
        const Vec2 direction{std::cos(angle),std::sin(angle)};
        const float wall = firstWall(origin,direction,maximum,opaque,candidates_);
        const auto lampProbe = at(origin,direction,std::min(wall,maximum) * 0.999F);
        const bool lampClear = field_.beamExtension > 0.0F &&
            dot(direction,field_.forward) > 0.89F && !smoke_.blocks(field_.lamp,lampProbe) && blockers_->hasLineOfSight(field_.lamp,lampProbe);
        const float radius = uiVisibilityRadiusAt(field_,lampProbe,lampClear);
        outline_.push_back({direction,std::min(wall,radius),radius,wall});
    }
}

void UiRaidVisibilityV6::drawVeil(SDL_Renderer *renderer)
{
    if (!blockers_) return;
    if (shell_ && drawTownVeil(renderer)) return;
    if (outlineDirty_) rebuildOutline();
    // Rasterize the veil once per art cell. Anchor the texel lattice in
    // world coordinates even when a camera pans by a fraction of a cell.
    // Only the alpha mask is sampled this way, never actors or light sources.
    constexpr float grid=2.F;
    const Vec2 first{grid*std::floor(visible_.position.x/grid)-grid,
                     grid*std::floor(visible_.position.y/grid)-grid};
    const int width=static_cast<int>(std::ceil(visible_.size.x/grid))+3;
    const int height=static_cast<int>(std::ceil(visible_.size.y/grid))+3;
    float w{},h{};
    if (!veil_.valid() || !SDL_GetTextureSize(veil_.get(),&w,&h) || w<width || h<height) {
        // Grow in blocks to avoid allocating on every frame of ADS.
        const auto capacity=[](int n){return (n+127)/128*128;};
        veil_=Texture{SDL_CreateTexture(renderer,SDL_PIXELFORMAT_RGBA8888,SDL_TEXTUREACCESS_TARGET,
                     capacity(std::max(width,int(w))),capacity(std::max(height,int(h))))};
    }
    const TargetState saved{renderer};
    const bool gridReady=veil_.valid() && SDL_SetTextureScaleMode(veil_.get(),SDL_SCALEMODE_NEAREST)
        && SDL_SetTextureBlendMode(veil_.get(),SDL_BLENDMODE_BLEND) && clearItemTarget(renderer,veil_.get());
    if (!gridReady) saved.restore(); // Retain shading if the backend lacks targets.
    SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_BLEND);
    vertices_.clear();
    indices_.clear();
    const auto origin = field_.observer;
    const float feather = kPreviewFeather*field_.bufferWidth/64.0F;
    const auto offset = from(origin,visible_.position);
    const float extent = std::hypot(std::max(std::abs(offset.x),std::abs(offset.x+visible_.size.x)),
                                std::max(std::abs(offset.y),std::abs(offset.y+visible_.size.y))) + feather;
    // Keep the outer triangulation stable when a small camera movement
    // changes the farthest corner. Round in world space before translation
    // so negative target coordinates cannot truncate toward a different cell.
    const float far=std::ceil(extent/256.F)*256.F;
    const auto vertex = [&](Vec2 p,float a) {
        if (gridReady) p={std::round(p.x/grid)-first.x/grid,std::round(p.y/grid)-first.y/grid};
        vertices_.push_back({{p.x,p.y},{0,0,0,a},{}});
    };
    const auto strip = [&](int index) {
        indices_.insert(indices_.end(),{index,index+1,index+3,index+1,index+4,index+3,
                                       index+1,index+2,index+4,index+2,index+5,index+4});
    };
    for (std::size_t i=0;i<=outline_.size();++i) {
        const auto &edge = outline_[i%outline_.size()];
        const float outer = std::min(far,edge.distance+feather*0.5F);
        vertex(at(origin,edge.direction,std::max(0.0F,std::min(outer,edge.distance-feather*0.5F))),0);
        vertex(at(origin,edge.direction,outer),shade_);
        vertex(at(origin,edge.direction,far),shade_);
        if (i) strip(static_cast<int>((i-1)*3));
    }
    SDL_RenderGeometry(renderer,nullptr,vertices_.data(),static_cast<int>(vertices_.size()),
        indices_.data(),static_cast<int>(indices_.size()));

    vertices_.clear();
    indices_.clear();
    const float half = field_.blindLength*0.5F;
    const auto center = at(origin,field_.forward,-half);
    const Vec2 sideways{-field_.forward.y,field_.forward.x};
    for (int i=0;i<=32;++i) {
        const float angle=i*tau/32;
        const float along=std::cos(angle)*half, side=std::sin(angle)*field_.blindHalfWidth;
        for (float scale : {0.0F,0.54F,1.F}) {
            const auto p=at(at(center,field_.forward,along*scale),sideways,side*scale);
            const auto falloff=smooth(std::hypot(p.x-origin.x,p.y-origin.y)/std::max(1.F,half*.78F));
            vertex(p,scale<1?.15F*falloff:0.F);
            auto &c=vertices_.back().color;
            c.r=.06F;c.g=.105F;c.b=.16F;
        }
        if (i) strip((i-1)*3);
    }
    SDL_RenderGeometry(renderer,nullptr,vertices_.data(),static_cast<int>(vertices_.size()),
        indices_.data(),static_cast<int>(indices_.size()));
    if (gridReady) {
        saved.restore();
        const SDL_FRect src{0,0,float(width),float(height)};
        const SDL_FRect dest{first.x,first.y,src.w*grid,src.h*grid};
        SDL_RenderTexture(renderer,veil_.get(),&src,&dest);
    }
}

void UiRaidVisibilityV6::drawDiagnostics(SDL_Renderer *renderer)
{
    if (!blockers_) return;
    if (outlineDirty_) rebuildOutline();
    for (std::size_t i=0;i<outline_.size();++i) {
        const auto &a = outline_[i], &b = outline_[(i+1)%outline_.size()];
        for (const float offset : {0.0F,field_.bufferWidth*0.5F,field_.bufferWidth}) {
            const auto p = at(field_.observer,a.direction,std::min(a.wall,std::max(0.0F,a.radius-offset)));
            const auto q = at(field_.observer,b.direction,std::min(b.wall,std::max(0.0F,b.radius-offset)));
            SDL_RenderLine(renderer,p.x,p.y,q.x,q.y);
        }
    }
}

bool UiRaidVisibilityV6::drawItem(SDL_Renderer *renderer, Rect body, const ItemPainter &paint)
{
    const SDL_FRect rect{body.position.x,body.position.y,body.size.x,body.size.y};
    const SDL_FRect visible{visible_.position.x,visible_.position.y,visible_.size.x,visible_.size.y};
    if (!SDL_HasRectIntersectionFloat(&rect,&visible) || rect.w <= 0 || rect.h <= 0) return false;
    const Vec2 center{rect.x+rect.w*0.5F,rect.y+rect.h*0.5F};
    // A room threshold owns a whole drop, including its halo. Only after
    // this check may furniture uncover part of a same-room sprite.
    if (townRoom_ && !townRoomVisible(townRoom_->id,field_.observer,center)) return false;
    // A dropped item must not be painted through the furniture itself.
    if (shell_) {
        for (const auto &box:townRoom_->walls)
            if (center.x>box.position.x && center.y>box.position.y &&
                center.x<box.position.x+box.size.x && center.y<box.position.y+box.size.y)
                return false;
    }
    auto itemExposure = groundPass_ ? groundExposure(center) : exposure(center);
    // A hidden centre cannot veto an exposed corner of a partially covered
    // item. The vertex mask below still requires the entire cell to be visible.
    if (shell_ && itemExposure.coverage<=0.F && !groundPass_) {
        for(float x:{rect.x,center.x,rect.x+rect.w})
            for(float y:{rect.y,center.y,rect.y+rect.h}) {
                const auto edge=exposure({x,y});
                if(edge.coverage>itemExposure.coverage) itemExposure=edge;
            }
    }
    if (itemExposure.coverage <= 0.0F) return false;
    const auto origin = field_.observer;
    const Vec2 low{std::min(origin.x,rect.x),std::min(origin.y,rect.y)};
    const Vec2 high{std::max(origin.x,rect.x+rect.w),std::max(origin.y,rect.y+rect.h)};
    const auto centerLine = from(origin,center);
    const float cornerDistance = std::hypot(centerLine.x,centerLine.y)+std::hypot(rect.w,rect.h)*0.5F;
    const float nearestDistance = std::hypot(centerLine.x,centerLine.y)-std::hypot(rect.w,rect.h)*0.5F;
    if (itemExposure.coverage >= 1.0F && cornerDistance < field_.radius &&
        nearestDistance > std::hypot(field_.blindLength,field_.blindHalfWidth) && smoke_.count == 0) {
        blockers_->queryCandidateIndices({low,from(low,high)},itemCandidates_);
        if (itemCandidates_.empty()) {
            paint(rect);
            return true;
        }
    }

    const auto delta = from(field_.observer,center);
    const float distance = std::hypot(delta.x,delta.y);
    const Vec2 direction = distance > 0.001F ? Vec2{delta.x/distance,delta.y/distance} : field_.forward;
    const float half = (rect.w*std::abs(direction.x)+rect.h*std::abs(direction.y))*0.5F;
    const float front = std::lerp(-half,half,itemExposure.coverage);
    const int nx = std::clamp(static_cast<int>(std::ceil(rect.w/3.0F)),2,48);
    const int ny = std::clamp(static_cast<int>(std::ceil(rect.h/3.0F)),2,48);
    vertices_.clear();
    indices_.clear();
    bool complete = itemExposure.coverage >= 1.0F && (!shell_ || rayClear(origin,center));
    for (int y=0;y<=ny;++y)
        for (int x=0;x<=nx;++x) {
            const float u=static_cast<float>(x)/nx, v=static_cast<float>(y)/ny;
            const Vec2 p{rect.x+u*rect.w,rect.y+v*rect.h};
            const bool clear = groundPass_ ? surfaceVisible(p) : visiblePoint(p);
            complete &= clear;
            const float sweep = itemExposure.coverage >= 1.0F ? 1.0F :
                smooth((front-dot(from(center,p),direction)+3.0F)/6.0F);
            vertices_.push_back({{p.x,p.y},{1,1,1,clear ? sweep*itemExposure.sharpness : -1.0F},{u,v}});
        }
    if (complete) {
        paint(rect);
        return true;
    }
    for (int y=0;y<ny;++y)
        for (int x=0;x<nx;++x) {
            const int a=y*(nx+1)+x, b=a+nx+1;
            if (std::min({vertices_[a].color.a,vertices_[a+1].color.a,vertices_[b].color.a,vertices_[b+1].color.a}) < 0) continue;
            if (std::max({vertices_[a].color.a,vertices_[a+1].color.a,vertices_[b].color.a,vertices_[b+1].color.a}) == 0) continue;
            indices_.insert(indices_.end(),{a,a+1,b,a+1,b+1,b});
        }
    if (indices_.empty()) return false;
    for (auto &vertex : vertices_) vertex.color.a = std::max(0.0F,vertex.color.a);

    const TargetState saved{renderer};
    if (!item_.valid())
        item_ = Texture{SDL_CreateTexture(renderer,SDL_PIXELFORMAT_RGBA8888,SDL_TEXTUREACCESS_TARGET,itemSize,itemSize)};
    if (!item_.valid() || !clearItemTarget(renderer,item_.get())) return false;
    const SDL_FRect sharp{0,0,std::min(rect.w,static_cast<float>(itemSize)),std::min(rect.h,static_cast<float>(itemSize))};
    paint(sharp);
    SDL_Texture *sprite = item_.get();
    Vec2 sample{sharp.w,sharp.h};
    if (itemExposure.sharpness < 0.995F) {
        if (!blurred_.valid())
            blurred_ = Texture{SDL_CreateTexture(renderer,SDL_PIXELFORMAT_RGBA8888,SDL_TEXTUREACCESS_TARGET,itemSize,itemSize)};
        if (blurred_.valid() && clearItemTarget(renderer,blurred_.get())) {
            const float downscale = 1.0F+5.0F*(1.0F-itemExposure.sharpness)/std::max(0.25F,saved.sx);
            const SDL_FRect reduced{0,0,std::max(1.0F,std::ceil(sharp.w/downscale)),
                std::max(1.0F,std::ceil(sharp.h/downscale))};
            SDL_SetTextureScaleMode(sprite,SDL_SCALEMODE_LINEAR);
            SDL_SetTextureBlendMode(sprite,SDL_BLENDMODE_NONE);
            SDL_RenderTexture(renderer,sprite,&sharp,&reduced);
            sprite = blurred_.get();
            sample = {reduced.w,reduced.h};
        }
    }
    saved.restore();
    SDL_SetTextureScaleMode(sprite,SDL_SCALEMODE_LINEAR);
    SDL_SetTextureBlendMode(sprite,SDL_BLENDMODE_BLEND);
    for (auto &vertex : vertices_) {
        vertex.tex_coord.x = (0.5F+vertex.tex_coord.x*(sample.x-1.0F))/itemSize;
        vertex.tex_coord.y = (0.5F+vertex.tex_coord.y*(sample.y-1.0F))/itemSize;
    }
    SDL_RenderGeometry(renderer,sprite,vertices_.data(),static_cast<int>(vertices_.size()),
        indices_.data(),static_cast<int>(indices_.size()));
    return false; // Labels are drawn after the entire outline is exposed.
}

void UiRaidVisibilityV6::reset() noexcept
{
    remains_.clear();
    blockers_ = nullptr;
    illumination_.reset();
    townRoom_ = nullptr;
    shell_.reset();
    surfaces_.clear();
    solids_.clear();
    faces_.clear();
    townVeil_.reset();
    outlineDirty_ = true;
    item_.reset();
    blurred_.reset();
    veil_.reset();
}
