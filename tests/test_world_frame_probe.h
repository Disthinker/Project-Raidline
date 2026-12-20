#pragma once

#include <SDL3/SDL.h>
#include <SDL3_image/SDL_image.h>

#include <filesystem>
#include <memory>
#include <string>
#include <string_view>

namespace raidline::test {

// Optional native replay for comparisons that otherwise read the software
// renderer's backing pixels directly. The renderer must die before the window.
class WorldFrameProbe
{
    std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window_{nullptr, SDL_DestroyWindow};
    std::string group_;
    int frame_{};

public:
    SDL_Renderer *create(SDL_Surface *surface, std::string_view group)
    {
        group_ = group;
        if (!SDL_getenv("RAIDLINE_VERIFY_DEPTH_D3D11"))
            return SDL_CreateSoftwareRenderer(surface);
        if (!SDL_InitSubSystem(SDL_INIT_VIDEO))
            return nullptr;
        window_.reset(SDL_CreateWindow("World depth", surface->w, surface->h, SDL_WINDOW_HIDDEN));
        if (!window_) return nullptr;
        SDL_Renderer *renderer = SDL_CreateRenderer(window_.get(), "direct3d11");
        if (!renderer) return nullptr;
        if (std::string_view(SDL_GetRendererName(renderer)) != "direct3d11" ||
            !SDL_SetRenderLogicalPresentation(renderer, surface->w, surface->h,
                                              SDL_LOGICAL_PRESENTATION_LETTERBOX))
        {
            SDL_DestroyRenderer(renderer);
            return nullptr;
        }
        return renderer;
    }

    bool sample(SDL_Renderer *renderer, SDL_Surface *surface)
    {
        if (SDL_GetRenderTarget(renderer) || !SDL_FlushRenderer(renderer)) return false;
        if (window_)
        {
            std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> pixels{
                SDL_RenderReadPixels(renderer, nullptr), SDL_DestroySurface};
            if (!pixels || pixels->w != surface->w || pixels->h != surface->h ||
                !SDL_ConvertPixels(pixels->w, pixels->h, pixels->format, pixels->pixels,
                                   pixels->pitch, surface->format, surface->pixels, surface->pitch))
                return false;
        }
        if (const char *folder = SDL_getenv("RAIDLINE_DEPTH_FRAMES"); folder && *folder)
        {
            auto name = group_ + "-" + std::to_string(frame_++) + ".png";
            const auto path = (std::filesystem::u8path(folder) / name).u8string();
            if (!IMG_SavePNG(surface, reinterpret_cast<const char *>(path.c_str())))
                return false;
        }
        return true;
    }

    void close() { window_.reset(); }
};

} // namespace raidline::test
