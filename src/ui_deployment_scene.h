#pragma once

#include <SDL3/SDL.h>
#include <array>

// Renderer-local decoration only. Release before destroying the SDL renderer.
class UiDeploymentScene {
  public:
    enum class Mode { Map, Kit, Intel, Brief, Near };

    UiDeploymentScene() = default;
    ~UiDeploymentScene();
    UiDeploymentScene(const UiDeploymentScene &) = delete;
    UiDeploymentScene &operator=(const UiDeploymentScene &) = delete;

    void reset();
    [[nodiscard]] bool draw(SDL_Renderer *renderer, int scene, Mode mode, float progress, int previous);

  private:
    SDL_Renderer *renderer_{};
    std::array<SDL_Texture *, 5> panoramas_{};
    std::array<SDL_Texture *, 5> overlays_{};
    SDL_Texture *traveller_{};
    SDL_Texture *dimmer_{};
};
