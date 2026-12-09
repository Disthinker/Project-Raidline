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

