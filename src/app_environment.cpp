#include "app.h"
#include "app_view_support.h"
#include "frontier_scene_projection.h"
#include "ui_weapon_flashlight.h"

void App::clearRaidEnvironment()
{
    environmentWind_.clear();
    environmentMotes_.clear();
}

void App::advanceRaidEnvironment(float dt, float wind)
{
    const auto scene = raidline::frontier::environment(gameSession_, wind);
    if (!scene)
    {
        clearRaidEnvironment();
        return;
    }

    // Only the ordinary camera populates the pool. Scoping, smoke redraws and
    // the information layer sample the very same simulation step.
    if (scene->outdoors)
    {
        environmentMotes_.clear();
        const Rect region{raidWorldCameraOffset(),
                          {raidline::view::kWindowWidth, raidline::view::kWindowHeight}};
        environmentWind_.advance(scene->space, dt, scene->wind, region, scene->walls);
    }
    else
    {
        environmentWind_.clear();
        environmentMotes_.advance(scene->space, dt);
    }
}

void App::drawRaidEnvironment(Rect visible, bool v6, bool indoors)
{
    const auto &world = gameSession_.world();
    if (indoors && world.weaponLightReach() <= 0.F) return;
    const auto scene = raidline::frontier::environment(gameSession_, 0.F);
    if (!scene || scene->outdoors == indoors) return;

    const auto observed = [&](Vec2 point) {
        return v6 ? raidVisibilityV6_.surfaceVisible(point)
                  : world.raidBoundsObservable({point, {1.F, 1.F}});
    };
    if (scene->outdoors)
    {
        environmentWind_.draw(renderer_, visible, scene->walls, observed);
        return;
    }

    const auto &player = world.player();
    const auto position = player.position();
    const Vec2 center{position.x + player.size() * .5F, position.y + player.size() * .5F};
    const auto reach = world.weaponLightReach();
    const auto aim = uiFlashlightAim(center, world.weaponAimWorldPosition(),
                                     player.facingDirection(), reach, world.weaponLightWalls());
    // Entrances and interaction rectangles do not describe sunlit apertures.
    environmentMotes_.draw(renderer_, visible, scene->walls, observed, {},
                           {aim.origin, aim.direction, aim.groundDistance, reach});
}
