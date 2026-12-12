#pragma once

#include "vec2.h"

#include <cstddef>
#include <functional>
#include <memory>

class RaidSpaceBlockerIndex;
struct SDL_Renderer;
struct ThrownIlluminationFlight;
struct ThrownIlluminationSource;

// Cosmetic only. Background illumination remains owned by the existing
// projected source. Both views read the same fixed-step plume and sparks.
class VfxFlare
{
  public:
    using Visible = std::function<bool(Vec2)>;
    static constexpr std::size_t kSparks = 32, kKnots = 20, kSmoke = 96;
    VfxFlare();
    ~VfxFlare();
    static float power(double elapsed, double duration) noexcept;
    static void drawFlight(SDL_Renderer *, const ThrownIlluminationFlight &, const RaidSpaceBlockerIndex &,
                           const Visible &);
    void sync(const ThrownIlluminationSource *, float dt, float wind, const RaidSpaceBlockerIndex &);
    void draw(SDL_Renderer *, const RaidSpaceBlockerIndex &, const Visible &) const;
    void clear();
    [[nodiscard]] bool active() const noexcept;
    struct Counts
    {
        std::size_t sparks, knots, smoke;
    };
    [[nodiscard]] Counts counts() const noexcept;

  private:
    struct State;
    std::unique_ptr<State> state_;
};
