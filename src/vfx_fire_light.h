#pragma once

#include "rect.h"

#include <array>
#include <cstddef>

class RaidSpaceBlockerIndex;
class UiRaidVisibilityV6;
struct SDL_Renderer;

// One stack-local collector per terrain pass. No independent clock, event
// subscription, render-target readback or contribution to gameplay visibility.
class VfxFireLight
{
  public:
    VfxFireLight(Rect visible, float ambient, const RaidSpaceBlockerIndex &geometry,
                 const UiRaidVisibilityV6 *view);
    void grenade(Vec2 origin, float age);
    void bottle(Vec2 origin, float age, float remaining, float radius);

    // Read the active hybrid patches directly, including the staggered ignition
    // and release of each tongue. Their type stays private to HybridGroundFire.
    template <class Patches> void barrel(Vec2 origin, float age, const Patches &patches)
    {
        if (!nearby(origin, age)) return;
        flash(origin, age, true);
        std::array<float, 3> energy{};
        for (const auto &p : patches)
            if (age >= p.start && age < p.end)
                emitPatch(energy, origin, p.offset, age - p.start, p.end - age, p.ignition, p.release, p.cycles,
                          p.bias, p.tile);
        spread(origin, energy, 1.F);
    }

    void draw(SDL_Renderer *) const;
    [[nodiscard]] std::size_t size() const noexcept { return count_; }
    static constexpr std::size_t kLimit = 12;

  private:
    struct Light
    {
        Vec2 point;
        float radius, power;
        enum Tint
        {
            White,
            Gold,
            Amber
        } tint;
    };
    [[nodiscard]] bool nearby(Vec2, float age) const;
    void flash(Vec2, float age, bool barrel);
    void emitPatch(std::array<float, 3> &, Vec2, Vec2 offset, float age, float left, float ignition,
                   float release, int cycles, float bias, int tile) const;
    void spread(Vec2, const std::array<float, 3> &, float scale);
    void add(Light);

    Rect visible_;
    float gain_;
    const RaidSpaceBlockerIndex &geometry_;
    const UiRaidVisibilityV6 *view_;
    std::array<Light, kLimit> lights_{};
    std::size_t count_{};
};
