#pragma once

#include "profile_state.h"

#include <map>
#include <vector>

// One raid only. Each root captures its original slots once: a later deposit
// (including a split with a new ID) is already familiar to the player.
class RaidSearch
{
public:
    void reset() { *this = RaidSearch{}; }
    [[nodiscard]] static float itemSeconds(const ItemDefinition &item) noexcept;

private:
    friend class GameSession;
    AssetInstanceId active_{};
    float elapsed_{};
    // Back is the next slot. An empty entry distinguishes a searched, empty
    // container from a container that has never been opened.
    std::map<AssetInstanceId, std::vector<AssetInstanceId>> pending_;
};
