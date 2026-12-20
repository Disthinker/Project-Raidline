#include "app.h"
#include "app_view_support.h"
#include "authored_player_sprite.h"
#include "frontier_scene_projection.h"
#include "inventory_domain.h"
#include "ui_raid_search.h"

#include <algorithm>
#include <vector>

using namespace raidline::view;

namespace {
using namespace ui_raid_search;
namespace frontier = raidline::frontier;

Choice actionFor(const GameSession &session, AssetInstanceId id)
{
    if (!id || !raidSceneContainerLocked(session.profile(), id)) return {id, Action::Search};
    return {id, session.isRaidPickBox(id) ? Action::Pick : Action::Unlock};
}

Row searchRow(const GameSession &session, AssetInstanceId id, bool zh)
{
    const auto &profile = session.profile();
    const auto &location = profile.assets.find(id)->location;
    const auto *scene = std::get_if<RaidSceneContainerAssetLocation>(&location);
    const auto *recovery = lostWeaponPursuit(profile);
    const bool lost = recovery && recovery->corpseAssetId == id;
    const bool corpse = !scene || lost;
    const Vec2 center = lost ? *recovery->deathPosition : scene ? scene->position :
        *std::get<RaidCorpseContainerAssetLocation>(location).deathPosition;
    const auto choice = actionFor(session,id);
    const bool missing = (choice.action == Action::Pick && !session.raidLockpickCarried()) ||
                         (choice.action == Action::Unlock && !raidFreightCrateKeyCarried(profile));
    const auto name = lost ? (zh ? "失物遗体" : "Lost gear") :
        corpse ? (zh ? "遗体" : "Body") :
        session.isRaidPickBox(id) ? (zh ? "普通锁箱" : "Lockbox") :
        session.isRaidFreightCrate(id) ? (zh ? "封存货箱" : "Sealed crate") :
        (zh ? "储物箱" : "Storage");
    const SDL_FRect box = corpse ? SDL_FRect{center.x-26, center.y-10, 52, 20}
                                : SDL_FRect{center.x-24, center.y-18, 48, 36};
    // Opening and taking the last item are per-root receipts, including
    // bodies and legacy storage that have no bespoke world-art projection.
    Row row{choice, box, name, session.raidSearchOpened(id), missing};
    if (choice.action == Action::Search && session.raidSearchEmptiedByTransfer(id)) {
        row.state = SearchState::Empty;
        row.emptiedByTransfer = true;
    }
    return row;
}

void applyPrompt(Row &row, const frontier::Prompt &prompt)
{
    switch (prompt.state) {
    case frontier::SearchState::Locked:
        row.choice.action = prompt.requirement == frontier::Requirement::Lockpick ? Action::Pick : Action::Unlock;
        row.missingTool = prompt.missing;
        break;
    case frontier::SearchState::Unsearched: row.state = SearchState::Unsearched; break;
    case frontier::SearchState::Incomplete: row.state = SearchState::Incomplete; break;
    case frontier::SearchState::Remaining: row.state = SearchState::Remaining; break;
    case frontier::SearchState::Empty: row.state = SearchState::Empty; break;
    }
}
// Keep domain permissions authoritative. Filter the same ordered candidates for
// the HUD, wheel, and interaction so hiding a closer item cannot redirect F.
std::vector<Row> searchRows(const GameSession &session, const frontier::SearchTargets &targets,
                            const UiRaidVisibilityV6 *view, bool zh)
{
    std::vector<Row> rows;
    rows.reserve(targets.ids.size());
    for (auto id : targets.ids) {
        auto row = searchRow(session,id,zh);
        const auto &r = row.bounds;
        if (view && !view->visiblePoint({r.x+r.w*.5F,r.y+r.h*.5F})) continue;
        if (const auto prompt = targets.prompt(id,true)) applyPrompt(row,*prompt);
        rows.push_back(row);
    }
    return rows;
}
} // namespace

bool App::selectRaidSearchTarget(int steps)
{
    const frontier::SearchTargets targets(gameSession_);
    if (targets.ids.empty()) {
        gameSession_.focusRaidSearch(0);
        return false;
    }
    // Input can arrive before the next draw, or immediately after a room change.
    const bool v6 = useRaidVisibilityV6();
    if (v6) prepareRaidVisibilityV6({raidWorldCameraOffset(), {kWindowWidth,kWindowHeight}});
    const auto rows = searchRows(gameSession_,targets,v6 ? &raidVisibilityV6_ : nullptr,false);
    const auto focus = gameSession_.raidSearchFocus();
    const auto next = ui_raid_search::select(rows,actionFor(gameSession_,focus),steps);
    // Leave automatic distance ordering active when no override is needed.
    if (!next) gameSession_.focusRaidSearch(0);
    else if (steps || next->target != targets.ids.front()) gameSession_.focusRaidSearch(next->target);
    else if (focus != next->target) gameSession_.focusRaidSearch(0);
    return next.has_value();
}

void App::renderRaidSearchMenu(bool visibilityPass)
{
    using namespace ui_raid_search;
    if (!gameSession_.profile().pendingRaid || inventoryOverlayState_.isOpen() ||
        tacticalMapOpen_ || quickWheelOpen() || pauseMenu_.isOpen() || selectedThrowable_ ||
        fireSupportOrdersOpen_ || fieldIntelligenceTradeUi_.open || !windowHasInputFocus_) return;

    const bool zh = uiTextRenderer_.language() == UiLanguage::SimplifiedChinese;
    const frontier::SearchTargets targets(gameSession_);
    const auto rows = searchRows(gameSession_,targets,visibilityPass ? &raidVisibilityV6_ : nullptr,zh);
    const auto selected = select(rows, actionFor(gameSession_,gameSession_.raidSearchFocus()));
    if (!selected) return;

    const auto &player = gameSession_.world().player();
    const auto avatar = playerAvatarBounds(player.position(), {player.size(),player.size()});
    const auto camera = raidWorldCameraOffset();
    const auto shake = raidWorldScreenShakePixels();
    SDL_FRect view{camera.x-shake.x,camera.y-shake.y,kWindowWidth,kWindowHeight};
    if (const auto *optic = visibleWeaponOpticView()) {
        const auto r = optic->worldBounds();
        view = {r.position.x,r.position.y,r.size.x,r.size.y};
    }
    Feedback feedback{};
    feedback.reducedMotion = fieldKitReducedMotion_;
    if (const auto lock = gameSession_.raidFreightUnlock(); lock && lock->containerAssetId == selected->target) {
        if (lock->progress > 0.F) {
            feedback.phase = Phase::Holding;
            feedback.fraction = lock->progress;
            feedback.seconds = lock->progress * (selected->action == Action::Pick ? 4.F : 2.F);
        } else if (selected->action == Action::Pick && gameSession_.raidPickFailureSeconds() > 0.F) {
            feedback.phase = Phase::Failed;
            feedback.seconds = .79F - gameSession_.raidPickFailureSeconds();
        }
    }
    drawWorld(renderer_,uiTextRenderer_,rows,*selected,view,avatar,feedback);
}
