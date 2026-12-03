#include "ui_visibility_field.h"

#include <algorithm>
#include <cmath>

namespace
{
float smoothStep(float low, float high, float value) noexcept
{
    const float t = std::clamp((value - low) / (high - low), 0.0F, 1.0F);
    return t * t * (3.0F - 2.0F * t);
}

float dot(Vec2 a, Vec2 b) noexcept
{
    return a.x * b.x + a.y * b.y;
}
}

UiVisibilityField makeUiVisibilityField(
    Vec2 observer, Vec2 forward, float brightness, float worldUnitsPerPreviewUnit,
    Vec2 lamp, float lampAimDistance, float lightReach) noexcept
{
    const float length = std::hypot(forward.x, forward.y);
    forward = length > 0.001F ? Vec2{forward.x / length, forward.y / length} : Vec2{1, 0};
    const float scale = std::max(0.001F, worldUnitsPerPreviewUnit);
    const float ambient = std::clamp(brightness, 0.0F, 1.0F);
    const float radius = (124.0F + 194.0F * std::log1p(9.0F * ambient) / std::log(10.0F)) * scale;
    const float groundReach = std::max(0.0F, lightReach) * std::sqrt(1.0F - 0.08F * 0.08F);
    const float available = std::min(32.0F * scale, std::max(0.0F, groundReach - radius));
    const float extension = lightReach > 0.0F
        ? available * smoothStep(0.15F, 0.80F, lampAimDistance / lightReach)
        : 0.0F;
    return {observer, forward, lamp, radius, 64.0F * scale,
        30.0F * scale, 14.0F * scale, extension, groundReach};
}

float uiVisibilityRadiusAt(const UiVisibilityField &field, Vec2 point, bool lampLineClear) noexcept
{
    const Vec2 fromObserver{point.x - field.observer.x, point.y - field.observer.y};
    const float distance = std::hypot(fromObserver.x, fromObserver.y);
    if (!lampLineClear || field.beamExtension <= 0.0F || distance <= 0.001F)
        return field.radius;
    const Vec2 fromLamp{point.x - field.lamp.x, point.y - field.lamp.y};
    if (dot(fromLamp, fromLamp) >= field.maximumGroundReach * field.maximumGroundReach)
        return field.radius;
    constexpr float coreCosine = 0.9961947F; // 5 degrees
    constexpr float spillCosine = 0.8987940F; // 26 degrees
    const float alignment = dot(fromObserver, field.forward) / distance;
    return field.radius + field.beamExtension * smoothStep(spillCosine, coreCosine, alignment);
}

bool uiVisibilityOutsideBlindSpot(const UiVisibilityField &field, Vec2 point) noexcept
{
    const Vec2 delta{point.x - field.observer.x, point.y - field.observer.y};
    const float halfLength = field.blindLength * 0.5F;
    const float forward = (dot(delta, field.forward) + halfLength) / halfLength;
    const float side = (-delta.x * field.forward.y + delta.y * field.forward.x) / field.blindHalfWidth;
    return forward * forward + side * side >= 1.0F;
}

UiItemExposure uiVisibilityItemExposure(
    const UiVisibilityField &field, Vec2 anchor, bool viewerLineClear, bool lampLineClear) noexcept
{
    if (!viewerLineClear || !uiVisibilityOutsideBlindSpot(field, anchor))
        return {};
    const float distance = std::hypot(anchor.x - field.observer.x, anchor.y - field.observer.y);
    const float radius = uiVisibilityRadiusAt(field, anchor, lampLineClear);
    const float coverage = std::clamp((radius - distance) / field.bufferWidth, 0.0F, 1.0F);
    return {coverage, smoothStep(0.0F, 0.5F, coverage)};
}
