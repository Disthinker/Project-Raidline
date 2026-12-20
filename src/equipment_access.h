#pragma once

#include "base_world.h"

// A stand-alone domain session has no bound world. Live base sessions
// recheck the parcel even when the inventory revision has not changed.
[[nodiscard]] inline bool carriedGearOnly(const BaseWorld *base, bool raid = false) noexcept
{
    return raid || (base && (base->baseDefenseActive() || !base->canAccessStash()));
}
