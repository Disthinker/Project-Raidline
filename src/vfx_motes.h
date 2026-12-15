#pragma once

#include "rect.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <string_view>

struct SDL_Renderer;
class RaidSpaceBlockerIndex;

// Indoor light scattering only. Never contributes light or visibility to the simulation.
class VfxMotes
{
  public:
    struct Aperture
    {
        // Clear span on the room side of a window or door, in world units.
        // Pass individual panes, shorten to the open gap, omit a shut source.
        Vec2 start, end, direction;
        float reach{}, power{}; // 0..1 transmission including ambient daylight
    };
    struct Lamp
    {
        // Pass uiFlashlightAim's output and the actual reach (zero when off).
        Vec2 origin, direction;
        float groundDistance{}, reach{};
    };
    using Visible = std::function<bool(Vec2)>;
    static constexpr std::size_t kMaxOpenings = 6;

    // One clock per active space. Each camera uses its own current geometry,
    // aperture spans, light pose and visibility. Drawing never advances dust.
    void advance(std::string_view space, float dt);
    void clear() noexcept;
    void draw(SDL_Renderer *, Rect view, const RaidSpaceBlockerIndex &, const Visible &, std::span<const Aperture>,
              const Lamp &) const;

  private:
    std::string space_;
    std::uint32_t seed_{};
    double elapsed_{};
};
