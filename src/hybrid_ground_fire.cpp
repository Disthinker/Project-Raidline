#include "hybrid_ground_fire.h"

#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <nlohmann/json.hpp>
#include <numbers>

namespace
{
constexpr int kFps = 30, kLoop = 48, kEdge = 31;
constexpr float kStep = 1.F / 60.F;
constexpr float kLife = 7.4F;

struct Vent { float x, y, end; };
constexpr std::array<Vent, 13> kVents{{
    {-34,-4,4.7F}, {-12,-8,5.46F}, {15,-6,5.58F}, {40,-1,4.82F},
    {-42,5,4.55F}, {-23,6,5.4F}, {3,12,6.F}, {23,9,5.72F}, {48,6,4.72F},
    {-36,14,5.14F}, {-29,15,4.44F}, {7,17,4.52F}, {32,13,5.32F}
}};
constexpr std::array<std::size_t, 13> kDrawOrder{1,2,0,3,4,5,8,7,6,12,9,10,11};
constexpr std::array<std::size_t, 4> kStreams{5,7,7,5};
constexpr std::array<float, 4> kStreamTimes{1.36F,2.33F,3.35F,4.28F};

float randomBetween(std::uint32_t &state, float lo, float hi)
{
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return std::lerp(lo, hi, static_cast<float>(state >> 8) * (1.F / 16777216.F));
}

float ramp(float t)
{
    t = std::clamp(t, 0.F, 1.F);
    return t*t*(3.F-2.F*t);
}

Vec2 at(Vec2 origin, Vec2 offset) { return {origin.x+offset.x,origin.y+offset.y}; }
}

bool HybridGroundFire::load(SDL_Renderer *renderer, const std::filesystem::path &root)
{
    auto clusters = loadInventoryTexture(renderer, root / "hybrid-fire-clusters.png");
    auto accents = loadInventoryTexture(renderer, root / "accents.png");
    if (!clusters.valid() || !accents.valid()) return false;

    float width{}, height{}, accentWidth{}, accentHeight{};
    if (!SDL_GetTextureSize(clusters.get(), &width, &height) ||
        !SDL_GetTextureSize(accents.get(), &accentWidth, &accentHeight) ||
        accentWidth != 416.F || accentHeight != 352.F) return false;
    try {
        std::ifstream input(root / "clusters.json");
        const auto metadata = nlohmann::json::parse(input);
        if (metadata.at("fps") != kFps || metadata.at("loop") != kLoop || metadata.at("edge") != kEdge)
            return false;
        constexpr std::array keys{"orange0","orange1","orange2","blue0","blue1","blue2"};
        for (std::size_t i = 0; i < tiles_.size(); ++i) {
            const auto &entry = metadata.at("clusters").at(keys[i]);
            const auto size = entry.at("size").get<std::array<int,2>>();
            const auto anchor = entry.at("anchor").get<std::array<int,2>>();
            const int top = entry.at("y"), columns = entry.at("cols");
            if (size[0]<1 || size[0]>64 || size[1]<1 || size[1]>64 || top<0 ||
                columns<1 || columns>64 || columns*size[0]>width ||
                top>height || top+((kLoop+2*kEdge+columns-1)/columns)*size[1]>height)
                return false;
            tiles_[i] = {size[0],size[1],anchor[0],anchor[1],top,columns};
        }
    } catch (const nlohmann::json::exception &) { return false; }

    SDL_SetTextureScaleMode(clusters.get(),SDL_SCALEMODE_NEAREST);
    SDL_SetTextureScaleMode(accents.get(),SDL_SCALEMODE_NEAREST);
    clusters_ = std::move(clusters);
    accents_ = std::move(accents);
    return true;
}

void HybridGroundFire::accept(std::uint64_t id, Vec2 origin)
{
    if (!ready() || !id || !std::isfinite(origin.x) || !std::isfinite(origin.y) ||
        !seen_.insert(id).second) return;
    Fire fire{};
    fire.origin = origin;
    // Independent cosmetic randomness, stable for each accepted explosion.
    fire.rng = (static_cast<std::uint32_t>(id) * 2654435761U) ^
                static_cast<std::uint32_t>(id >> 32) ^ 16331U;
    if (!fire.rng) fire.rng = 16331;
    const auto r = [&](float lo, float hi) { return randomBetween(fire.rng,lo,hi); };
    for (std::size_t i=0; i<kVents.size(); ++i) {
        const auto vent = kVents[i];
        const float x=std::round(vent.x+r(-1.6F,1.6F)), y=std::round(vent.y+r(-.8F,.8F));
        auto &patch=fire.patches[i];
        patch.offset={x,y};
        patch.start=.16F+std::hypot(x,1.5F*y)*.011F+r(0,.1F);
        patch.end=vent.end-r(.16F,.38F);
        patch.ignition=r(.61F,.82F);
        patch.release=r(.77F,.99F);
        const float sustain=patch.end-patch.start-patch.ignition-patch.release;
        patch.cycles=std::max(1,static_cast<int>(std::lround(sustain*r(.89F,1.10F)/1.6F)));
        patch.tile=(i>=9 ? 3 : 0)+static_cast<int>(r(0,3));
        patch.bias=r(-.034F,.034F);
    }
    fire.births.reserve(67);
    for (std::size_t i=0; i<kStreams.size(); ++i) {
        const auto patch = kStreams[i];
        const float start=kStreamTimes[i]+r(-.28F,.28F);
        const int turn=r(0,1)<(patch==7?.25F:.5F) ? -1 : 1;
        const int count=static_cast<int>(r(10,14));
        for (int j=0; j<count; ++j) fire.births.push_back({start+j*.03F,patch,turn,false});
    }
    for (int i=0; i<15; ++i) {
        const auto patch=static_cast<std::size_t>(r(0,9));
        const float t=.75F+i*.26F+r(-.11F,.11F);
        if (t>fire.patches[patch].start+.2F && t<fire.patches[patch].end-.45F)
            fire.births.push_back({t,patch,r(0,1)<.5F ? -1 : 1,true});
    }
    std::ranges::sort(fire.births,{},&Birth::time);
    for (auto &ember : fire.embers) {
        const auto &patch=fire.patches[static_cast<std::size_t>(r(0,9))];
        ember={{patch.offset.x+r(-9,9),patch.offset.y+r(-5,7)},patch.start+r(.2F,1.F),
               std::min(kLife,patch.end+r(.6F,1.75F)),r(0,6.28F)};
    }
    fires_.push_back(std::move(fire));
}

void HybridGroundFire::stepAccents(Fire &fire, bool near)
{
    const float time = fire.age-fire.fraction;
    if (!near) {
        fire.accentCount=0;
        while (fire.nextBirth<fire.births.size() && fire.births[fire.nextBirth].time<=time)
            ++fire.nextBirth;
        return;
    }
    std::size_t remaining{};
    for (std::size_t i=0; i<fire.accentCount; ++i) {
        auto p=fire.accents[i];
        p.age+=kStep;
        if (p.age>=p.life) continue;
        const float u=p.age/p.life;
        if (p.spark) p.vz-=32.F*kStep;
        else {
            p.vx+=(p.turn*(3.F+26.F*ramp((u-.23F)/.58F))-p.vx)*.12F;
            p.vz-=(18.F+38.F*ramp((u-.47F)/.53F))*kStep;
        }
        p.offset.x+=p.vx*kStep;
        p.z+=p.vz*kStep;
        fire.accents[remaining++]=p;
    }
    fire.accentCount=remaining;
    const auto r = [&](float lo, float hi) { return randomBetween(fire.rng,lo,hi); };
    while (fire.nextBirth<fire.births.size() && fire.births[fire.nextBirth].time<=time) {
        const auto b=fire.births[fire.nextBirth++];
        if (fire.accentCount==kAccentLimit) continue;
        const auto offset=fire.patches[b.patch].offset;
        fire.accents[fire.accentCount++]={{offset.x+r(-1.35F,1.35F),offset.y},
            b.spark?7.F:.8F,b.turn*r(1,8),b.spark?r(35,51):r(40,54),0.F,
            b.spark?r(.24F,.49F):r(.45F,.61F),r(1.8F,3.1F),b.turn,b.spark};
    }
}

void HybridGroundFire::advance(float seconds, Vec2 observer)
{
    if (!(seconds>0.F) || !std::isfinite(seconds)) return;
    for (auto &fire : fires_) {
        fire.age+=seconds;
        if (fire.age>=kLife) continue;
        const bool near=std::hypot(fire.origin.x-observer.x,fire.origin.y-observer.y)<=kNearDistance;
        if (!near) {
            fire.fraction=std::fmod(fire.fraction+seconds,kStep);
            stepAccents(fire,false);
            continue;
        }
        fire.fraction+=seconds;
        while (fire.fraction>=kStep) {
            fire.fraction-=kStep;
            stepAccents(fire,true);
        }
    }
    std::erase_if(fires_,[](const auto &fire) { return fire.age>=kLife; });
}

bool HybridGroundFire::forwardDraw(SDL_Renderer *renderer, SDL_Texture *texture,
    SDL_FRect source, SDL_FRect dest, Vec2 origin, Vec2 ground,
    const RaidSpaceBlockerIndex &walls, const Visible &visible) const
{
    if (!visible(ground) || !walls.hasLineOfSight(origin,ground)) return false;
    // A blocker can cast into the sprite even when it only overlaps the
    // sweep from the ignition point to the sprite, so include both endpoints.
    const float minX=std::min(origin.x,dest.x), maxX=std::max(origin.x,dest.x+dest.w);
    const float minY=std::min(origin.y,dest.y), maxY=std::max(origin.y,dest.y+dest.h);
    const auto bounds=walls.allBlockerBounds();
    const bool nearWall=std::ranges::any_of(bounds,[&](Rect r) {
        return r.position.x<maxX && r.position.x+r.size.x>minX &&
               r.position.y<maxY && r.position.y+r.size.y>minY;
    });
    if (!nearWall) return SDL_RenderTexture(renderer,texture,&source,&dest);
    for (float y=0; y<dest.h; ++y) {
        float start=-1;
        for (float x=0; x<=dest.w; ++x) {
            const Vec2 point{dest.x+x+.5F,dest.y+y+.5F};
            const bool open=x<dest.w && walls.hasLineOfSight(origin,point) && visible(point);
            if (open && start<0) start=x;
            if (open || start<0) continue;
            const SDL_FRect crop{source.x+start,source.y+y,x-start,1};
            const SDL_FRect strip{dest.x+start,dest.y+y,x-start,1};
            SDL_RenderTexture(renderer,texture,&crop,&strip);
            start=-1;
        }
    }
    return true;
}

void HybridGroundFire::drawGround(SDL_Renderer *renderer, const RaidSpaceBlockerIndex &walls,
                                  const Visible &visible) const
{
    if (fires_.empty()) return;
    for (const auto &fire : fires_) {
        const float t=fire.age;
        if (t<.14F) continue;
        const SDL_FRect destination{std::round(fire.origin.x)-62.F,std::round(fire.origin.y)-18.F,128,40};
        const Uint8 shade=static_cast<Uint8>(255.F*ramp((t-.14F)/.65F)*ramp((kLife-t)/1.2F));
        const Uint8 heat=static_cast<Uint8>(255.F*ramp((t-.20F)/.8F)*(1.F-ramp((t-4.F)/2.F)));
        SDL_SetTextureAlphaMod(accents_.get(),shade);
        forwardDraw(renderer,accents_.get(),{0,312,128,40},destination,fire.origin,fire.origin,walls,visible);
        if (heat) {
            SDL_SetTextureAlphaMod(accents_.get(),heat);
            forwardDraw(renderer,accents_.get(),{128,312,128,40},destination,fire.origin,fire.origin,walls,visible);
        }
    }
    SDL_SetTextureAlphaMod(accents_.get(),255);
}

void HybridGroundFire::draw(SDL_Renderer *renderer, const RaidSpaceBlockerIndex &walls,
                            const Visible &visible, bool foreground) const
{
    if (fires_.empty()) return;
    SDL_BlendMode blend{};
    SDL_GetRenderDrawBlendMode(renderer,&blend);
    SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_BLEND);
    for (const auto &fire : fires_) {
        const float t=fire.age;
        if (!foreground) for (const auto &e : fire.embers) {
            if (t<e.starts || t>=e.ends) continue;
            const Vec2 ground=at(fire.origin,e.offset);
            if (!visible(ground) || !walls.hasLineOfSight(fire.origin,ground)) continue;
            const float fade=ramp((e.ends-t)/1.9F);
            const float pulse=.66F+.34F*std::sin(e.phase+12.F*t);
            SDL_SetRenderDrawColor(renderer,152,52,27,static_cast<Uint8>(212.F*fade*pulse));
            for (int i=0; i<2; ++i) {
                const SDL_FRect pixel{std::round(ground.x)+i,std::round(ground.y),1,1};
                const Vec2 sample{pixel.x+.5F,pixel.y+.5F};
                if (visible(sample) && walls.hasLineOfSight(fire.origin,sample))
                    SDL_RenderFillRect(renderer,&pixel);
            }
        }
        for (const auto index : kDrawOrder) {
            const auto &p=fire.patches[index];
            if ((p.offset.y>1.F)!=foreground || t<p.start || t>=p.end) continue;
            const auto &tile=tiles_[p.tile];
            const float age=t-p.start, remaining=p.end-t;
            int indexInAtlas;
            if (age<p.ignition)
                indexInAtlas=kLoop+static_cast<int>(std::lround(age/p.ignition*(kEdge-1)));
            else if (remaining<p.release)
                indexInAtlas=kLoop+kEdge+static_cast<int>(std::lround((1.F-remaining/p.release)*(kEdge-1)));
            else {
                const float u=(age-p.ignition)/(p.end-p.start-p.ignition-p.release);
                const float phase=std::clamp(u+p.bias*std::sin(2.F*std::numbers::pi_v<float>*u),0.F,1.F);
                indexInAtlas=static_cast<int>(phase*p.cycles*kLoop)%kLoop;
            }
            const Vec2 ground=at(fire.origin,p.offset);
            const SDL_FRect source{static_cast<float>(indexInAtlas%tile.columns*tile.width),
                static_cast<float>(tile.top+indexInAtlas/tile.columns*tile.height),
                static_cast<float>(tile.width),static_cast<float>(tile.height)};
            const SDL_FRect dest{std::round(ground.x)-tile.anchorX,std::round(ground.y)-tile.anchorY,
                source.w,source.h};
            forwardDraw(renderer,clusters_.get(),source,dest,fire.origin,ground,walls,visible);
        }
        for (std::size_t i=0; i<fire.accentCount; ++i) {
            const auto &p=fire.accents[i];
            if ((p.offset.y>1.F)!=foreground) continue;
            const Vec2 ground=at(fire.origin,p.offset);
            const Vec2 tip{std::round(ground.x),std::round(ground.y-p.z)};
            const float u=p.age/p.life;
            if (p.spark) {
                if (!visible(ground) || !visible(tip) || !walls.hasLineOfSight(fire.origin,tip)) continue;
                const int brightness=static_cast<int>(std::lround(10.F*(1.F-ramp((u-.48F)/.52F))));
                const SDL_FRect pixel{tip.x,tip.y,1,1};
                SDL_SetRenderDrawColor(renderer,170+7*brightness,75+8*brightness,56,22*brightness);
                SDL_RenderFillRect(renderer,&pixel);
                continue;
            }
            const int heading=static_cast<int>(std::lround(std::atan2(-p.vz,p.vx) *
                (16.F/std::numbers::pi_v<float>))+32L)%32;
            const int width=std::clamp(static_cast<int>(std::lround(p.width*std::pow(1.F-u,.87F))),0,3);
            const int heat=static_cast<int>(std::lround(5.F*(1.F-ramp((u-.25F)/.75F))));
            const SDL_FRect source{13.F*heading,13.F*(width*6+heat),13,13};
            const SDL_FRect dest{tip.x-6.F,tip.y-6.F,13,13};
            forwardDraw(renderer,accents_.get(),source,dest,fire.origin,ground,walls,visible);
        }
    }
    SDL_SetRenderDrawBlendMode(renderer,blend);
}

void HybridGroundFire::clear()
{
    fires_.clear();
    seen_.clear();
}

std::size_t HybridGroundFire::accentCount() const noexcept
{
    std::size_t count{};
    for (const auto &fire : fires_) count+=fire.accentCount;
    return count;
}
