#pragma once

#include "vec2.h"

#include <functional>
#include <memory>

class GameplayWorld;
class HybridGroundFire;
struct SDL_Renderer;
struct RaidVisibilityProjection;

// All animation is sampled from the committed zones' clocks. Only the
// projection of static ground and wall geometry is cached between views.
class VfxFireBottle
{
public:
    VfxFireBottle();
    ~VfxFireBottle();
    void clear();
    void draw(SDL_Renderer *, const GameplayWorld &, const HybridGroundFire &,
              const std::function<bool(Vec2)> &visible,
              const RaidVisibilityProjection *view=nullptr) const;

private:
    struct Layout;
    std::unique_ptr<Layout> layout_;
};
