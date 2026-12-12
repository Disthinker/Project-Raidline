#pragma once

#include <SDL3/SDL.h>

#include <utility>

namespace raidline::test {

// The fixture detaches its App before releasing or replacing these resources.
inline bool createSoftwareRenderTarget(SDL_Surface *&surface, SDL_Renderer *&renderer,
                                       int width, int height)
{
    surface = SDL_CreateSurface(width, height, SDL_PIXELFORMAT_RGBA32);
    if (!surface) return false;
    renderer = SDL_CreateSoftwareRenderer(surface);
    return renderer != nullptr;
}

inline void destroySoftwareRenderTarget(SDL_Surface *&surface, SDL_Renderer *&renderer)
{
    if (renderer) SDL_DestroyRenderer(std::exchange(renderer, nullptr));
    if (surface) SDL_DestroySurface(std::exchange(surface, nullptr));
}

} // namespace raidline::test
