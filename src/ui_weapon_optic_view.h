#pragma once

#include <SDL3/SDL.h>

#include "raid_camera.h"
#include "raid_visibility.h"

struct UiWeaponOpticView
{
    WeaponOpticViewProjection projection;
    Vec2 reticle;

    [[nodiscard]] bool hasOpaquePeriphery() const noexcept;
    [[nodiscard]] Rect sceneBounds() const noexcept;
    [[nodiscard]] bool includes(Vec2 world) const noexcept;
};

[[nodiscard]] UiWeaponOpticView makeUiWeaponOpticView(
    const WeaponOpticViewProjection &, Vec2 aim) noexcept;

// Clips gameplay-controlled information using the same projection as the scene.
[[nodiscard]] bool drawUiWeaponOpticObservation(
    SDL_Renderer *, SDL_Texture *, const UiWeaponOpticView &,
    const RaidVisibilityProjection &, float shade = 1.0F);

// Applies the lens and its rim to the finished scene.
[[nodiscard]] bool drawUiWeaponOpticLens(
    SDL_Renderer *, SDL_Texture *, const UiWeaponOpticView &);
