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
    // A root exists from the first successful open, even if interrupted
    // before the first reveal. An exhausted queue says nothing about stock.
    enum class Contents { InitiallyEmpty, Occupied, EmptiedByTransfer };
    struct Root
    {
        std::vector<AssetInstanceId> pending; // Back is the next slot.
        Contents contents;
    };
    std::map<AssetInstanceId, Root> roots_;
};
