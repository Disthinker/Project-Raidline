#pragma once

#include "rect.h"
#include <SDL3/SDL.h>
#include <span>
#include <vector>

class UiRaidVisibilityV6;

struct UiFlashlightAim
{
    Vec2 origin, direction;
    float groundDistance{};
};

[[nodiscard]] UiFlashlightAim uiFlashlightAim(Vec2 center, Vec2 aim, Vec2 facing,
    float reach, std::span<const Rect> walls) noexcept;

// Pure presentation. The same world-space mesh is projected by the normal
// camera, observation compositor and optic. Geometry never grants observation.
class UiWeaponFlashlight
{
  public:
    void draw(SDL_Renderer *, Vec2 playerCenter, Vec2 aim, Vec2 facing, float reach,
              std::span<const Rect> blockers);

  private:
    Vec2 center_{}, aim_{}, facing_{};
    float reach_{};
    std::vector<Rect> walls_, nearby_;
    std::vector<SDL_Vertex> vertices_;
    std::vector<int> indices_;
};

// World-space light on existing receivers. Visibility is sampled read-only.
void drawUiMuzzleLight(SDL_Renderer *, Vec2 source, Vec2 direction, float radius, float intensity,
                       std::span<const Rect> walls, const UiRaidVisibilityV6 *visibility);
