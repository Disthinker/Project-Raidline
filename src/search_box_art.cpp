#include "search_box_art.h"
#include "frontier_scene_projection.h"
#include "town_supply_art.h"
#include "home_town_spatial.h"
#include <SDL3_image/SDL_image.h>
#include <algorithm>
#include <cmath>
#include <cstring>

#include <SDL3/SDL.h>

bool SearchBoxArt::load(SDL_Renderer *renderer, const std::filesystem::path &root)
{
    *this = {};
    const auto folder = root / "maps/search_boxes/v1";
    const auto read = [&](const std::filesystem::path &path, int w, int h) -> Texture {
        auto image = loadInventoryTexture(renderer, folder / path);
        float width{}, height{};
        if (!image.valid() || !SDL_GetTextureSize(image.get(), &width, &height) ||
            width != w || height != h ||
            !SDL_SetTextureScaleMode(image.get(), SDL_SCALEMODE_NEAREST))
            return {};
        return image;
    };
    // Read the real alpha once. Decorative ground shadows never participate
    // in depth tests. Keep the six cells at their native atlas resolution.
    using Image = std::unique_ptr<SDL_Surface,decltype(&SDL_DestroySurface)>;
    const auto name = (folder / "atlas.png").u8string();
    Image source{IMG_Load(reinterpret_cast<const char *>(name.c_str())),SDL_DestroySurface};
    if (!source || source->w != 192 || source->h != 128) return false;
    Image pixels{SDL_ConvertSurface(source.get(),SDL_PIXELFORMAT_RGBA32),SDL_DestroySurface};
    if (!pixels || !SDL_LockSurface(pixels.get())) return false;
    for (int i=0;i<6;++i) {
        auto &cell=cells_[i];
        cell.rgba.resize(64*64);
        for (int y=0;y<64;++y) {
            const auto *p=static_cast<const Uint8 *>(pixels->pixels)
                + (i/3*64+y)*pixels->pitch + i%3*64*4;
            std::memcpy(cell.rgba.data()+64*y,p,64*4);
            for (int x=0;x<64;) {
                if (!p[4*x+3]) { ++x; continue; }
                const int left=x;
                while (x<64 && p[4*x+3]) ++x;
                cell.ink.push_back({left,y,x-left,1});
            }
        }
    }
    SDL_UnlockSurface(pixels.get());
    Texture atlas{SDL_CreateTextureFromSurface(renderer,pixels.get())};
    if (!atlas.valid() || !SDL_SetTextureScaleMode(atlas.get(),SDL_SCALEMODE_NEAREST)) return false;
    scratch_=Texture{SDL_CreateTexture(renderer,SDL_PIXELFORMAT_RGBA32,SDL_TEXTUREACCESS_STREAMING,64,64)};
    if (!scratch_.valid() || !SDL_SetTextureScaleMode(scratch_.get(),SDL_SCALEMODE_NEAREST) ||
        !SDL_SetTextureBlendMode(scratch_.get(),SDL_BLENDMODE_BLEND)) return false;
    constexpr std::array names{"CT06_shadow.png", "CT22_shadow.png", "CT23_shadow.png"};
    for (std::size_t i = 0; i < names.size(); ++i)
    {
        shadows_[i] = read(std::filesystem::path{"shadows"} / names[i], 64, 64);
        if (!shadows_[i].valid()) return false;
    }
    atlas_ = std::move(atlas);
    return true;
}

void SearchBoxArt::advance(std::string_view space, float seconds)
{
    if (space_ != space) {
        fades_={};
        space_=space;
    }
    for (auto &fade:fades_) fade.tick(seconds);
}

bool SearchBoxArt::draw(SDL_Renderer *renderer, raidline::frontier::BoxKind kind, bool open,
                        const SDL_FRect &cell, Vec2 center, Vec2 eye, TownReveal &pose)
{
    if (!atlas_.valid()) return false;
    using enum raidline::frontier::BoxKind;
    const std::size_t column = kind == Storage ? 0 : kind == Lockbox ? 1 : 2;
    const SDL_FRect source{64.F * column, open ? 64.F : 0.F, 64.F, 64.F};
    if (!SDL_RenderTexture(renderer,shadows_[column].get(),nullptr,&cell)) return false;
    auto &fade=fades_[column];
    if (pose.ink.empty() || eye.y+kTownSoleY >= center.y+18.F) {
        fade={};
        return SDL_RenderTexture(renderer,atlas_.get(),&source,&cell);
    }
    const auto &art=cells_[column+(open ? 3 : 0)];
    // Partial visibility invokes this painter in item-local coordinates. Keep
    // the pattern in world space and subtract only, before the visibility clip.
    const SDL_Rect extent{int(std::lround(center.x))-32,int(std::lround(center.y))-40,64,64};
    pose.fade=&fade;
    pose.prepare=true;
    const auto cover=[&](const auto &emit) {
        for (auto run:art.ink) {
            run.x+=extent.x;
            run.y+=extent.y;
            emit(run);
        }
    };
    if (!drawTownClipped(renderer,eye,[]{},cover,true,&pose) || fade.holes.empty())
        return SDL_RenderTexture(renderer,atlas_.get(),&source,&cell);
    std::array<Uint32,64*64> pixels;
    std::copy(art.rgba.begin(),art.rgba.end(),pixels.begin());
    for (const auto &run:fade.holes) {
        SDL_Rect hit{};
        if (!SDL_GetRectIntersection(&extent,&run,&hit)) continue;
        for (int y=hit.y;y<hit.y+hit.h;++y)
            std::fill_n(pixels.data()+(y-extent.y)*64+(hit.x-extent.x),hit.w,0U);
    }
    if (!SDL_UpdateTexture(scratch_.get(),nullptr,pixels.data(),64*4))
        return SDL_RenderTexture(renderer,atlas_.get(),&source,&cell);
    return SDL_RenderTexture(renderer,scratch_.get(),nullptr,&cell);
}
