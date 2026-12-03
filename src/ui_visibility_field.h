#pragma once

#include "vec2.h"

// World-space parameters shared by the ordinary view and weapon optics.
// The renderer supplies wall and door proofs from the current Raid space.
struct UiVisibilityField
{
    Vec2 observer;
    Vec2 forward;
    Vec2 lamp;
    float radius{};
    float bufferWidth{};
    float blindLength{};
    float blindHalfWidth{};
    float beamExtension{};
    float maximumGroundReach{};
};

struct UiItemExposure
{
    float coverage{};
    float sharpness{};
};

[[nodiscard]] UiVisibilityField makeUiVisibilityField(
    Vec2 observer, Vec2 forward, float brightness, float worldUnitsPerPreviewUnit,
    Vec2 lamp, float lampAimDistance, float lightReach) noexcept;
[[nodiscard]] float uiVisibilityRadiusAt(
    const UiVisibilityField &, Vec2 point, bool lampLineClear) noexcept;
[[nodiscard]] bool uiVisibilityOutsideBlindSpot(
    const UiVisibilityField &, Vec2 point) noexcept;
[[nodiscard]] UiItemExposure uiVisibilityItemExposure(
    const UiVisibilityField &, Vec2 anchor, bool viewerLineClear, bool lampLineClear) noexcept;
