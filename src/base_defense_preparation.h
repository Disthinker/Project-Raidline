#pragma once
#include "profile_state.h"

class BaseWorld;

// Project the same site for daily play and for newly frozen defense warnings.
void configureProfileBaseSite(BaseWorld &world, const ProfileState &profile);

// One-time service operation at warning activation, never on hits or UI reads.
[[nodiscard]] BaseDefenseWarningSnapshot prepareBaseDefenseWarning(
    const ProfileState &, const ContentRegistry &);
