#include "ui_raid_visibility_v6.h"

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
    RaidSmokeSight smoke, float brightness, Rect visible, std::uint64_t revision, std::string_view space)
{
    outlineDirty_ |= !equal(field.observer,field_.observer) || !equal(field.forward,field_.forward) ||
        !equal(field.lamp,field_.lamp) || field.radius != field_.radius ||
        field.beamExtension != field_.beamExtension || field.maximumGroundReach != field_.maximumGroundReach ||
        blockers_ != &walls || revision != revision_ || space != space_;
    blockers_ = &walls;
    revision_ = revision;
    if (space != space_) space_ = space;
    field_ = field;
    smoke_ = smoke;
    visible_ = visible;
    shade_ = 0.044F * std::pow(1.0F-std::clamp(brightness,0.0F,1.0F),2.35F);
}

bool UiRaidVisibilityV6::rayClear(Vec2 origin, Vec2 point) const noexcept
{
    return blockers_ && !smoke_.blocks(origin,point) && blockers_->hasLineOfSight(origin,point);
}

UiItemExposure UiRaidVisibilityV6::exposure(Vec2 point) const noexcept
{
    const auto delta = from(field_.observer,point);
    const float maximum = forwardRadius();
    if (dot(delta,delta) >= maximum*maximum ||
        !uiVisibilityOutsideBlindSpot(field_,point) || !rayClear(field_.observer,point))
        return {};
    const bool lampClear = dot(delta,field_.forward) > 0.0F && field_.beamExtension > 0.0F &&
        rayClear(field_.lamp,point);
    return uiVisibilityItemExposure(field_,point,true,lampClear);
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
    if (dot(delta, delta) >= forwardRadius() * forwardRadius())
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
    blockers_->queryCandidateIndices({{origin.x-maximum,origin.y-maximum},{2*maximum,2*maximum}},candidates_);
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
        const float wall = firstWall(origin,direction,maximum,*blockers_,candidates_);
        const auto lampProbe = at(origin,direction,std::min(wall,maximum) * 0.999F);
        const bool lampClear = field_.beamExtension > 0.0F &&
            dot(direction,field_.forward) > 0.89F && rayClear(field_.lamp,lampProbe);
        const float radius = uiVisibilityRadiusAt(field_,lampProbe,lampClear);
        outline_.push_back({direction,std::min(wall,radius),radius,wall});
    }
}

void UiRaidVisibilityV6::drawVeil(SDL_Renderer *renderer)
{
    if (shade_ < 1.0F/255.0F || !blockers_) return;
    if (outlineDirty_) rebuildOutline();
    SDL_BlendMode blend{};
    SDL_GetRenderDrawBlendMode(renderer,&blend);
    SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_BLEND);
    vertices_.clear();
    indices_.clear();
    const auto origin = field_.observer;
    const float feather = kPreviewFeather*field_.bufferWidth/64.0F;
    const auto offset = from(origin,visible_.position);
    const float far = std::hypot(std::max(std::abs(offset.x),std::abs(offset.x+visible_.size.x)),
                                std::max(std::abs(offset.y),std::abs(offset.y+visible_.size.y))) + feather;
    const auto vertex = [&](Vec2 p,float a) { vertices_.push_back({{p.x,p.y},{0,0,0,a},{}}); };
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
        for (float scale : {0.0F,0.67F,1.24F})
            vertex(at(at(center,field_.forward,along*scale),sideways,side*scale),scale < 1 ? shade_ : 0);
        if (i) strip((i-1)*3);
    }
    SDL_RenderGeometry(renderer,nullptr,vertices_.data(),static_cast<int>(vertices_.size()),
        indices_.data(),static_cast<int>(indices_.size()));
    SDL_SetRenderDrawBlendMode(renderer,blend);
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
    const auto itemExposure = exposure(center);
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
    bool complete = itemExposure.coverage >= 1.0F;
    for (int y=0;y<=ny;++y)
        for (int x=0;x<=nx;++x) {
            const float u=static_cast<float>(x)/nx, v=static_cast<float>(y)/ny;
            const Vec2 p{rect.x+u*rect.w,rect.y+v*rect.h};
            const bool clear = visiblePoint(p);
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
    blockers_ = nullptr;
    outlineDirty_ = true;
    item_.reset();
    blurred_.reset();
}
