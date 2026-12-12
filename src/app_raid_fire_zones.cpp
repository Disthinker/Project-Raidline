#include "app.h"

void App::renderRaidFireZones(const RaidVisibilityProjection *clip)
{
    const auto &world = gameSession_.world();
    if (world.fireZones().zones().empty()) return;
    const bool useV6 = useRaidVisibilityV6();
    fireBottle_.draw(renderer_, world, hybridGroundFire_, [&](Vec2 point) {
        return useV6 ? raidVisibilityV6_.visiblePoint(point) : world.raidBoundsObservable({point, {1, 1}});
    }, clip);
}
