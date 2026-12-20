#pragma once

#include "rect.h"
#include <memory>
#include <span>

class RaidSpaceBlockerIndex;
struct SDL_Renderer;

// Presentation-only material, in world coordinates. Both scene passes draw the same state.
class SmokeScreenVfx
{
public:
    SmokeScreenVfx();
    // Reconstruct already-active smoke on arrival without replaying seconds of simulation.
    void restoreSource(Vec2 point, float age, float radius, const RaidSpaceBlockerIndex& walls);
    ~SmokeScreenVfx();
    void advance(float seconds, std::span<const Vec2> activeSources, float wind,
                 const RaidSpaceBlockerIndex& walls);
    void draw(SDL_Renderer* renderer, Rect visible) const;
    void clear();
    [[nodiscard]] bool active() const noexcept;

private:
    struct Field;
    std::unique_ptr<Field> field_;
};

