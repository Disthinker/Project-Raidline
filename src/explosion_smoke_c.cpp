#include "explosion_smoke_c.h"

#include "raid_space_spatial_index.h"
#include <SDL3/SDL.h>
#include <SDL3_image/SDL_image.h>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <limits>
#include <memory>
#include <string>

namespace {
constexpr int kHeight=192;
constexpr int kOriginX=133, kOriginY=147;
constexpr double kFrameRate=60;
constexpr std::size_t kBurstCap=16;

bool overlaps(Rect a, Rect b)
{
    return a.position.x < b.position.x+b.size.x && b.position.x < a.position.x+a.size.x &&
           a.position.y < b.position.y+b.size.y && b.position.y < a.position.y+a.size.y;
}

bool sameRect(Rect a, Rect b)
{
    return a.position.x==b.position.x && a.position.y==b.position.y &&
           a.size.x==b.size.x && a.size.y==b.size.y;
}

Vec2 topLeft(Vec2 origin)
{
    return {origin.x-kOriginX,origin.y-kOriginY};
}

// A rectangle facing the blast subtends one convex shadow. Rasterize its
// extruded hull once at the artwork's native world-pixel resolution.
void sealShadow(std::vector<unsigned char>& blocked, Vec2 origin, Rect wall, int width)
{
    const auto at=topLeft(origin);
    const float x=wall.position.x, y=wall.position.y;
    const float xr=x+wall.size.x, yb=y+wall.size.y;
    if (origin.x>=x && origin.x<=xr && origin.y>=y && origin.y<=yb) {
        blocked.assign(width*kHeight,1);
        return;
    }
    std::array<Vec2,8> points{{{x,y},{xr,y},{xr,yb},{x,yb}}};
    for (int i=0;i<4;++i) {
        const auto corner=points[i];
        const float dx=corner.x-origin.x,dy=corner.y-origin.y;
        const float extension=1024.F/std::hypot(dx,dy);
        points[i+4]={corner.x+dx*extension,corner.y+dy*extension};
    }
    std::ranges::sort(points,[](Vec2 a,Vec2 b){return a.x<b.x || (a.x==b.x && a.y<b.y);});
    std::array<Vec2,17> hull{};
    int count=0;
    auto add=[&](Vec2 p,int lower) {
        while (count>=lower+2) {
            const auto a=hull[count-2],b=hull[count-1];
            if ((b.x-a.x)*(p.y-a.y)>(b.y-a.y)*(p.x-a.x)) break;
            --count;
        }
        hull[count++]=p;
    };
    for (const auto point : points) add(point,0);
    const int lower=count-1;
    for (int i=6;i>=0;--i) add(points[i],lower);

    if (blocked.empty()) blocked.resize(width*kHeight);
    for (int row=0;row<kHeight;++row) {
        const float py=at.y+row+.5F;
        float left=std::numeric_limits<float>::infinity(),right=-left;
        for (int i=1;i<count;++i) {
            const auto a=hull[i-1], b=hull[i];
            if ((py<a.y)==(py<b.y)) continue;
            const float px=std::lerp(a.x,b.x,(py-a.y)/(b.y-a.y));
            left=std::min(left,px);
            right=std::max(right,px);
        }
        if (left>right) continue;
        const int first=std::clamp(static_cast<int>(std::ceil(left-at.x-.5F)),0,width);
        const int after=std::clamp(static_cast<int>(std::floor(right-at.x-.5F))+1,0,width);
        if (first<after) std::fill(blocked.begin()+row*width+first,blocked.begin()+row*width+after,1);
    }
}
} // namespace

bool ExplosionSmokeC::readFilm(const std::filesystem::path& path, int width, Film& film)
{
    std::ifstream input(path,std::ios::binary|std::ios::ate);
    if (!input) return false;
    const auto length=static_cast<std::streamoff>(input.tellg());
    if (length<6 || length>12*1024*1024) return false;
    film.width=width;
    film.bytes.resize(static_cast<std::size_t>(length));
    input.seekg(0);
    if (!input.read(reinterpret_cast<char*>(film.bytes.data()),length)) return false;
    const auto bytes=std::span<const unsigned char>(film.bytes);
    if (std::string_view(reinterpret_cast<const char*>(bytes.data()),4)!="EXC3") return false;
    const auto little=[&](std::size_t at,int count) {
        std::uint32_t n=0;
        for (int i=0;i<count;++i) n|=static_cast<std::uint32_t>(bytes[at+i])<<(8*i);
        return n;
    };
    const auto frames=little(4,2);
    if (frames<240 || frames>312) return false;
    std::size_t offset=6;
    for (unsigned i=0;i<frames;++i) {
        if (bytes.size()-offset<8) return false;
        const auto x=little(offset,2),y=little(offset+2,2),size=little(offset+4,4);
        offset+=8;
        if (x>=static_cast<unsigned>(width) || y>=kHeight || size>bytes.size()-offset || (size && size<24)) return false;
        film.frames.push_back({static_cast<int>(x),static_cast<int>(y),offset,size});
        offset+=size;
    }
    return offset==bytes.size();
}

bool ExplosionSmokeC::load(const std::filesystem::path& root)
{
    std::array<Film,3> loaded;
    constexpr std::array winds{0,15,48};
    constexpr std::array widths{272,272,416};
    for (std::size_t i=0;i<winds.size();++i) {
        if (!readFilm(root/("wind-"+std::to_string(winds[i])+".rfx"),widths[i],loaded[i])) return false;
    }
    clear();
    films_=std::move(loaded);
    return true;
}

void ExplosionSmokeC::accept(std::uint64_t id,Vec2 point,float wind,const RaidSpaceBlockerIndex& walls)
{
    if (!ready() || id==0 || !std::isfinite(point.x) || !std::isfinite(point.y)) return;
    if (id>>63) {
        if (!seenBarrels_.insert(id).second) return;
    } else {
        if (id<=lastGrenadeId_) return;
        lastGrenadeId_=id;
    }
    if (active_.size()==kBurstCap) active_.erase(active_.begin());
    auto& burst=active_.emplace_back();
    burst.point=point;
    // The environment's wind is selected when each blast starts. Previously
    // emitted material is not replaced by a different trajectory on F8 changes.
    burst.film=wind>30.F ? 2U : (wind>7.5F ? 1U : 0U);
    updateShadow(burst,walls);
}

void ExplosionSmokeC::advance(float seconds,const RaidSpaceBlockerIndex& walls)
{
    if (active_.empty()) return;
    if (seconds>0.F && std::isfinite(seconds)) {
        for (auto& burst : active_) burst.seconds+=seconds;
        std::erase_if(active_,[&](const Burst& b){return b.seconds*kFrameRate>=films_[b.film].frames.size();});
    }
    for (auto& burst : active_) updateShadow(burst,walls);
}

void ExplosionSmokeC::updateShadow(Burst& burst,const RaidSpaceBlockerIndex& walls)
{
    const int width=films_[burst.film].width;
    const Rect canvas{topLeft(burst.point),{static_cast<float>(width),kHeight}};
    walls.queryCandidateIndices(canvas,nearby_);
    for (const auto index : nearby_) {
        const Rect wall=walls.blockerBounds(index);
        if (!overlaps(wall,canvas) ||
            std::ranges::any_of(burst.encounteredWalls,[&](Rect other){return sameRect(wall,other);})) continue;
        // Once this plume has been stopped, opening the door must not reveal
        // precomputed old smoke on its far side. New blasts use the new aperture.
        burst.encounteredWalls.push_back(wall);
        sealShadow(burst.blocked,burst.point,wall,width);
        burst.uploadedFrame=-1;
    }
}

bool ExplosionSmokeC::prepareFrame(SDL_Renderer* renderer,const Burst& burst,const Film& film,int index)
{
    const auto& frame=film.frames[index];
    if (!frame.length) return false;
    if (burst.uploadedFrame==index) return true;
    const auto pixels=SDL_IOFromConstMem(film.bytes.data()+frame.offset,frame.length);
    if (!pixels) return false;
    using Surface=std::unique_ptr<SDL_Surface,decltype(&SDL_DestroySurface)>;
    Surface image{IMG_LoadPNG_IO(pixels),SDL_DestroySurface};
    SDL_CloseIO(pixels);
    if (!image || image->w<=0 || image->h<=0 || image->w>film.width-frame.x || image->h>kHeight-frame.y) return false;
    if (image->format!=SDL_PIXELFORMAT_RGBA32) {
        image.reset(SDL_ConvertSurface(image.get(),SDL_PIXELFORMAT_RGBA32));
        if (!image) return false;
    }
    if (!burst.blocked.empty()) {
        if (!SDL_LockSurface(image.get())) return false;
        for (int y=0;y<image->h;++y) {
            auto* row=static_cast<unsigned char*>(image->pixels)+image->pitch*y;
            const auto* stop=burst.blocked.data()+(frame.y+y)*film.width+frame.x;
            for (int x=0;x<image->w;++x) if (stop[x]) row[x*4+3]=0;
        }
        SDL_UnlockSurface(image.get());
    }
    if (!burst.texture.valid()) {
        burst.texture=Texture{SDL_CreateTexture(renderer,SDL_PIXELFORMAT_RGBA32,SDL_TEXTUREACCESS_STREAMING,film.width,kHeight)};
        if (!burst.texture.valid()) return false;
        SDL_SetTextureScaleMode(burst.texture.get(),SDL_SCALEMODE_NEAREST);
        SDL_SetTextureBlendMode(burst.texture.get(),SDL_BLENDMODE_BLEND);
    }
    const SDL_Rect source{0,0,image->w,image->h};
    if (!SDL_UpdateTexture(burst.texture.get(),&source,image->pixels,image->pitch)) return false;
    burst.frameWidth=image->w;
    burst.frameHeight=image->h;
    burst.uploadedFrame=index;
    return true;
}

void ExplosionSmokeC::draw(SDL_Renderer* renderer,const std::function<bool(Vec2)>& visible) const
{
    for (const auto& burst : active_) {
        if (visible && !visible(burst.point)) continue;
        const auto& film=films_[burst.film];
        const int index=static_cast<int>(burst.seconds*kFrameRate+1.e-5);
        if (index>=static_cast<int>(film.frames.size()) || !prepareFrame(renderer,burst,film,index)) continue;
        const auto& frame=film.frames[index];
        const auto at=topLeft(burst.point);
        const float w=static_cast<float>(burst.frameWidth),h=static_cast<float>(burst.frameHeight);
        const SDL_FRect src{0,0,w,h},dst{at.x+frame.x,at.y+frame.y,w,h};
        SDL_RenderTexture(renderer,burst.texture.get(),&src,&dst);
    }
}

void ExplosionSmokeC::clear()
{
    active_.clear();
    nearby_.clear();
    lastGrenadeId_=0;
    seenBarrels_.clear();
}
