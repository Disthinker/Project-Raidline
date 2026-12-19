#pragma once
#include "profile_state.h"

struct TownNeed {
    int base{}, carried{}, required{}, reserve{};
    [[nodiscard]] int missing() const noexcept;
};
using TownNeeds = std::map<ItemDefinitionId,TownNeed>;

// A projection only. No inventory moves, stock grants or persistent loot counts.
[[nodiscard]] TownNeeds projectTownNeeds(const ProfileState &, const ContentRegistry &);
