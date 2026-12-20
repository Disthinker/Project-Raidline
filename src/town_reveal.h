#pragma once
#include <SDL3/SDL.h>
#include <vector>

// Opaque torso and shoe spans from the current pose. Coordinates are in world units.
struct TownFade {
    float seconds{}, level{};
    bool touching{};
    bool initialized{};
    int cx{},cy{};
    std::vector<SDL_Rect> holes;
    void tick(float dt) {
        seconds+=dt;
    }
};
struct TownReveal {
    TownFade *fade{};
    bool prepare{};

    std::vector<SDL_Rect> ink;
    int facing{};
    SDL_Texture *scratch{};
    bool keepContactEdge{true};
};
