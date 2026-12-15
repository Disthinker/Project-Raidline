#pragma once

#include "game_session.h"

#include <algorithm>
#include <optional>
#include <string_view>
#include <variant>
#include <vector>

namespace raidline::frontier
{
// A borrowed frame, valid only until the next simulation update. Reuse the
// current blocker index (including door changes), never a saved map layout.
struct Environment
{
    std::string_view space;
    const RaidSpaceBlockerIndex &walls;
    RaidLightEnvironment light;
    bool outdoors;
    float wind;
};

[[nodiscard]] inline bool inOrdinaryExchange(const GameSession &session)
{
    const auto &raid = session.profile().pendingRaid;
    return session.alphaRaidActive() && !session.developerRangeActive() &&
        session.state() == GameSessionState::InRaid && raid && raid->mapDefinitionId == kFreightCrateMapId &&
        !raid->selfRecovery && !raid->outpostRestoration && !raid->baseSiteClearance &&
        !raid->basePerimeterSweep && session.world().raidSession().isActive();
}

[[nodiscard]] inline std::optional<Environment> environment(const GameSession &session, float sceneWind)
{
    if (!inOrdinaryExchange(session)) return std::nullopt;
    const auto &world = session.world();
    const auto &space = world.activeRaidSpaceId();
    const bool outdoors = world.inOutdoorRaidSpace();
    if (!outdoors && space != kRaidPickBoxOffice && space != kFreightCrateSpaceId)
        return std::nullopt;
    return Environment{space.value(), world.raidPresentationBlockers(), world.spaceLightEnvironment(),
                       outdoors, outdoors ? sceneWind : 0.F};
}

enum class BoxKind { Storage, Lockbox, SealedFreight };
enum class SearchState { Locked, Unsearched, Incomplete, Remaining, Empty };

struct Box
{
    BoxKind kind;
    Rect bounds;
    SearchState state;
    bool searching;

    [[nodiscard]] bool lidOpen() const noexcept
    {
        return state != SearchState::Locked && state != SearchState::Unsearched;
    }
};

// For the world painter BEFORE the current view's item mask. Neither this
// rectangle nor an open lid grants a prompt or an inventory transaction.
[[nodiscard]] inline std::optional<Box> box(const GameSession &session, AssetInstanceId id)
{
    const auto &profile = session.profile();
    const auto *asset = profile.assets.find(id);
    const auto *location = asset ? std::get_if<RaidSceneContainerAssetLocation>(&asset->location) : nullptr;
    if (!location || !inOrdinaryExchange(session) || location->raidId != profile.pendingRaid->raidId ||
        location->spaceId != session.world().activeRaidSpaceId())
        return std::nullopt;

    const bool office = location->spaceId == kRaidPickBoxOffice;
    const bool sealed = session.isRaidFreightCrate(id);
    const bool pick = session.isRaidPickBox(id);
    // The freight bay also has a regular crate. Keep its existing presentation.
    if ((!office && !sealed) || (sealed && location->spaceId != kFreightCrateSpaceId))
        return std::nullopt;

    const auto kind = pick ? BoxKind::Lockbox : sealed ? BoxKind::SealedFreight : BoxKind::Storage;
    const auto center = location->position;
    const Rect bounds{{center.x - 24.F, center.y - 18.F}, {48.F, 36.F}};
    if (raidSceneContainerLocked(profile, id))
        return Box{kind, bounds, SearchState::Locked, false};

    // An unseen root has no search queue, so raidSearchKnown alone is true
    // even before first open. Only an exhausted queue authorizes an empty
    // or remaining label. Count live ownership, never the original loot roll.
    const bool complete = session.raidSearchComplete(id);
    const auto current = session.raidSearchCurrent();
    bool occupied = false;
    bool pending = false;
    for (const auto &[child, item] : profile.assets.records())
    {
        const auto *slot = std::get_if<StoredAssetLocation>(&item.location);
        if (!slot || slot->container.kind != ProfileContainerKind::AssetCompartment ||
            slot->container.ownerAssetId != id)
            continue;
        occupied = true;
        if (complete) break;
        if (child == current)
            return Box{kind, bounds, SearchState::Incomplete, true};
        if (!session.raidSearchKnown(child)) pending = true;
    }
    if (pending) return Box{kind, bounds, SearchState::Incomplete, false};
    const auto state = !complete ? SearchState::Unsearched :
                       occupied ? SearchState::Remaining : SearchState::Empty;
    return Box{kind, bounds, state, false};
}

enum class Requirement { None, Lockpick, FreightKey };
struct Prompt
{
    SearchState state;
    Requirement requirement;
    bool missing;
};

// One ordered list per menu pass. Preserve the existing order and non-box
// targets. The current view can suppress a hint, never grant interaction.
class SearchTargets
{
public:
    explicit SearchTargets(const GameSession &session)
        : ids(session.raidSearchTargets()), session_(session) {}

    const std::vector<AssetInstanceId> ids;

    [[nodiscard]] std::optional<Prompt> prompt(AssetInstanceId id, bool exposed) const
    {
        if (!exposed || std::ranges::find(ids, id) == ids.end()) return std::nullopt;
        const auto body = box(session_, id);
        if (!body) return std::nullopt;
        if (body->state != SearchState::Locked)
            return Prompt{body->state, Requirement::None, false};
        if (body->kind == BoxKind::Lockbox)
            return Prompt{body->state, Requirement::Lockpick, !session_.raidLockpickCarried()};
        return Prompt{body->state, Requirement::FreightKey, !raidFreightCrateKeyCarried(session_.profile())};
    }

private:
    const GameSession &session_;
};
} // namespace raidline::frontier
