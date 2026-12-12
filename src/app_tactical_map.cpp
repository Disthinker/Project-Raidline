#include "app.h"
#include "app_view_support.h"
#include "base_wish_expedition.h"
#include "first_raid_guidance.h"
#include "content_registry.h"
#include "developer_range_panel.h"
#include "profile_container_presentation.h"
#include "raid_space_signage.h"
#include "raid_tactical_map_presentation.h"
#include <fmt/core.h>
#include <algorithm>
#include <cmath>
#include <optional>
#include <array>
#include <string>

using namespace raidline::view;

namespace {
constexpr SDL_FRect kRaidChart{
    kRaidTacticalChart.position.x, kRaidTacticalChart.position.y,
    kRaidTacticalChart.size.x, kRaidTacticalChart.size.y};

constexpr SDL_FRect kRaidChalkUndo{904.0F, 668.0F, 112.0F, 28.0F};

constexpr SDL_FRect kRaidChalkClear{1024.0F, 668.0F, 112.0F, 28.0F};

constexpr int kRaidChalkUndoAction = 23101;

constexpr int kRaidChalkClearAction = 23102;
} // namespace

std::optional<App::RaidChalkContext> App::raidChalkContext() const
{
    if (!tacticalMapOpen_ || gameFlow_.state() != GameFlowState::Raid ||
        !gameSession_.world().raidSession().isActive() ||
        !supportsHospitalFloorplanRoutesContent(publishedContentRegistry().contentVersion()))
        return std::nullopt;

    const auto &raid = gameSession_.profile().pendingRaid;
    if (!raid || raid->mapDefinitionId != kHospitalFloorplanMapId ||
        raid->selfRecovery || raid->outpostRestoration ||
        raid->baseSiteClearance || raid->basePerimeterSweep)
        return std::nullopt;

    const auto &world = gameSession_.world();
    if (world.inOutdoorRaidSpace())
    {
        if (world.tacticalMap().configured())
            return RaidChalkContext{world.activeRaidSpaceId(), {world.tacticalMap().worldSize()}};
    }
    else if (const auto room = world.activeInteriorMapProjection();
             room && room->layoutKnown)
    {
        return RaidChalkContext{world.activeRaidSpaceId(), {room->worldSize}};
    }
    return std::nullopt;
}

void App::syncRaidChalkRoutes()
{
    if (!tacticalMapOpen_ && raidChalkRaidId_.empty())
        return;

    const auto &raid = gameSession_.profile().pendingRaid;
    if (!raidChalkRaidId_.empty() &&
        (gameFlow_.state() != GameFlowState::Raid || !raid ||
         raid->raidId != raidChalkRaidId_ || !gameSession_.world().raidSession().isActive()))
    {
        raidChalkRoutes_ = {};
        raidChalkPress_.cancel();
        raidChalkRaidId_.clear();
    }

    const auto context = raidChalkContext();
    if (!context || !windowHasInputFocus_ || pauseMenu_.isOpen() ||
        raidSaveProtectionVisible() || developerWeaponPanelOpen_ || quickWheelOpen())
    {
        raidChalkRoutes_.setSpace({});
        raidChalkPress_.cancel();
        return;
    }

    if (raidChalkRaidId_.empty())
        raidChalkRaidId_ = raid->raidId;
    raidChalkRoutes_.setSpace(context->space);
    if (raidChalkPress_.context != context->space.value())
        raidChalkPress_.cancel();
    if (input_.isSecondaryPointerPressed())
        raidChalkAimBlockedUntilRelease_ = true;
}

bool App::routeRaidChalkEvent(const SDL_Event &event)
{
    const bool motion = event.type == SDL_EVENT_MOUSE_MOTION;
    const bool press = event.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
    const bool release = event.type == SDL_EVENT_MOUSE_BUTTON_UP;
    if (!tacticalMapOpen_ || (!motion && !press && !release) ||
        (motion && !raidChalkRoutes_.drawing()) ||
        !windowHasInputFocus_ || raidSaveProtectionVisible() || quickWheelOpen())
        return false;

    const auto context = raidChalkContext();
    if (!context)
        return false;

    if (motion)
    {
        if (const auto point = context->chart.worldPoint({event.motion.x, event.motion.y}))
            raidChalkRoutes_.extendStroke(*point);
        else
            raidChalkRoutes_.endStroke();
        return true;
    }

    const Vec2 position{event.button.x, event.button.y};
    if (event.button.button == SDL_BUTTON_RIGHT)
    {
        const auto point = context->chart.worldPoint(position);
        if (press)
        {
            raidChalkAimBlockedUntilRelease_ = true;
            raidChalkPress_.cancel();
            if (point)
                raidChalkRoutes_.beginStroke(*point);
        }
        else
        {
            if (point)
                raidChalkRoutes_.extendStroke(*point);
            raidChalkRoutes_.endStroke();
        }
        return true;
    }

    if (event.button.button != SDL_BUTTON_LEFT)
        return false;

    input_.suppressPrimaryPointerUntilRelease();
    const bool canEdit = !raidChalkRoutes_.strokes(context->space).empty() &&
        !input_.isSecondaryPointerPressed();
    int action{};
    if (canEdit && uiContains(kRaidChalkUndo, position))
        action = kRaidChalkUndoAction;
    if (canEdit && uiContains(kRaidChalkClear, position))
        action = kRaidChalkClearAction;
    const auto key = context->space.value();
    if (press)
        raidChalkPress_.begin(action, key);
    else if (raidChalkPress_.release(action, key))
    {
        if (action == kRaidChalkUndoAction)
            raidChalkRoutes_.undo(context->space);
        else
            raidChalkRoutes_.clear(context->space);
    }
    return true;
}

void App::renderRaidChalkLines(const RaidChalkContext &context)
{
    SDL_SetRenderDrawColor(renderer_, 113, 191, 179, 255);
    std::array<SDL_FPoint, RaidChalkRoutes::kMaximumStrokePoints> screenPoints;
    for (const auto &stroke : raidChalkRoutes_.strokes(context.space))
    {
        std::transform(stroke.points.begin(), stroke.points.end(), screenPoints.begin(),
            [&](Vec2 worldPoint)
            {
                const Vec2 point = context.chart.screenPoint(worldPoint);
                return SDL_FPoint{point.x, point.y};
            });
        SDL_RenderLines(renderer_, screenPoints.data(), static_cast<int>(stroke.points.size()));
    }
}

void App::renderRaidChalkFooter(const RaidSpaceDefinitionId &space)
{
    const bool canEdit = !raidChalkRoutes_.strokes(space).empty() &&
        !input_.isSecondaryPointerPressed();
    const bool exhausted = raidChalkRoutes_.remainingLength() <= 0.0;
    SDL_SetRenderDrawColor(renderer_, 65, 81, 99, 255);
    SDL_RenderLine(renderer_, kRaidChart.x, 664.0F, kRaidChart.x + kRaidChart.w, 664.0F);
    uiFinalTextAt(renderer_, uiTextRenderer_, kRaidChart.x, 674.0F,
                  exhausted ? "CHALK LIMIT REACHED" : "HOLD RMB TO DRAW", 744.0F, 13, 1);
    renderFoundationButton(kRaidChalkUndoAction, kRaidChalkUndo, "UNDO STROKE",
                           canEdit, false, false, {}, 13);
    renderFoundationButton(kRaidChalkClearAction, kRaidChalkClear, "CLEAR ROUTE",
                           canEdit, false, false, {}, 13);
}

void App::renderRaidTacticalMap()
{
    if (!tacticalMapOpen_ ||
        !gameSession_.world().raidSession().isActive())
    {
        return;
    }

    const auto chalk = raidChalkContext();
    const SDL_FRect panel{104.0F, 54.0F, 1072.0F, chalk ? 654.0F : 612.0F};
    const SDL_FRect &chart = kRaidChart;
    if (!gameSession_.world().inOutdoorRaidSpace())
    {
        const std::optional<RaidInteriorMapProjection> interior =
            gameSession_.world().activeInteriorMapProjection();
        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
        const SDL_FRect shade{0.0F, 0.0F,
                              static_cast<float>(kWindowWidth),
                              static_cast<float>(kWindowHeight)};
        SDL_SetRenderDrawColor(renderer_, 3, 7, 9, 210);
        SDL_RenderFillRect(renderer_, &shade);
        if (interior.has_value())
        {
            uiFinalPanel(renderer_,panel);
            SDL_SetRenderDrawColor(renderer_, 0, 0, 0, 255);
            SDL_RenderFillRect(renderer_, &chart);
            const auto screenRect = [chart, &interior](ContentRect rect)
            {
                return SDL_FRect{
                    chart.x + rect.position.x / interior->worldSize.x * chart.w,
                    chart.y + rect.position.y / interior->worldSize.y * chart.h,
                    rect.size.x / interior->worldSize.x * chart.w,
                    rect.size.y / interior->worldSize.y * chart.h};
            };
            const SDL_FRect visible = screenRect(interior->visibleBounds);
            const SDL_Rect mapClip{static_cast<int>(std::ceil(visible.x)),
                static_cast<int>(std::ceil(visible.y)),
                static_cast<int>(visible.w), static_cast<int>(visible.h)};
            SDL_SetRenderClipRect(renderer_, &mapClip);
            SDL_SetRenderDrawColor(renderer_, 31, 52, 52, 255);
            SDL_RenderFillRect(renderer_, &chart);
            for (const BallisticBlocker &blocker : interior->blockers)
            {
                const SDL_FRect bounds = screenRect(ContentRect{
                    blocker.bounds.position, blocker.bounds.size});
                SDL_SetRenderDrawColor(renderer_, 76, 88, 88, 235);
                SDL_RenderFillRect(renderer_, &bounds);
                SDL_SetRenderDrawColor(renderer_, 124, 146, 140, 245);
                SDL_RenderRect(renderer_, &bounds);
            }
            const auto &pending = gameSession_.profile().pendingRaid;
            if (pending && interior->layoutKnown && pending->mapDefinitionId == kHospitalFloorplanMapId)
            {
                const auto &map = publishedContentRegistry().map(pending->mapDefinitionId);
                for (const auto &sign : raidRoomSigns(map, interior->id, interior->worldSize))
                {
                    if (sign.id == "exit")
                        continue;
                    const auto bounds = screenRect(sign.bounds);
                    uiFinalTextAt(renderer_, uiTextRenderer_, bounds.x, bounds.y, sign.displayName,
                                  bounds.w, 12, 1);
                }
            }
            if (chalk)
                renderRaidChalkLines(*chalk);
            const SDL_FRect exit = screenRect(interior->exit);
            SDL_SetRenderDrawColor(renderer_, 82, 216, 132, 245);
            SDL_RenderRect(renderer_, &exit);
            uiFinalTextAt(renderer_,uiTextRenderer_,exit.x + 5.0F,exit.y + 4.0F,"EXIT",80,11,1);

            SDL_SetRenderClipRect(renderer_, nullptr);

            const Player &player = gameSession_.world().player();
            const Vec2 center{
                player.position().x + player.size() * 0.5F,
                player.position().y + player.size() * 0.5F};
            const Vec2 marker{
                chart.x + center.x / interior->worldSize.x * chart.w,
                chart.y + center.y / interior->worldSize.y * chart.h};
            SDL_SetRenderDrawColor(renderer_, 226, 238, 224, 255);
            SDL_RenderLine(
                renderer_, marker.x - 7.0F, marker.y,
                marker.x + 7.0F, marker.y);
            SDL_RenderLine(
                renderer_, marker.x, marker.y - 7.0F,
                marker.x, marker.y + 7.0F);
            const std::string title=uiRaidInteriorMapTitle(
                uiTextRenderer_.language(),interior->displayName,interior->layoutKnown);
            uiFinalTextAt(renderer_,uiTextRenderer_,144.0F,76.0F,title.c_str(),570,15,1);
            uiFinalTextAt(renderer_,uiTextRenderer_,740.0F,76.0F,"M/ESC CLOSE | WORLD CONTINUES | MOVE 45%",396,11,1);
            if (const auto escort = gameSession_.world().hospitalEscort(); escort &&
                (escort->state == HospitalEscortState::Following || escort->state == HospitalEscortState::Waiting))
                uiFinalTextAt(renderer_,uiTextRenderer_,144.0F,98.0F,"Survivor stays on the street",412,11,1);
            if (chalk)
                renderRaidChalkFooter(chalk->space);
            SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
            return;
        }
        const SDL_FRect panel{252.0F, 188.0F, 776.0F, 344.0F};
        uiFinalPanel(renderer_,panel);
        uiFinalTextAt(renderer_,uiTextRenderer_,322.0F,246.0F,"INTERIOR LAYOUT INTELLIGENCE REQUIRED",630,15,2);
        uiFinalTextAt(renderer_,uiTextRenderer_,322.0F,298.0F,"BUY THE BUILDING PLAN AT THE RAID GATE",630,15,2);
        uiFinalTextAt(renderer_,uiTextRenderer_,322.0F,350.0F,"M/ESC CLOSE | WORLD CONTINUES | MOVE 45%",630,15,2);
        if (const auto escort = gameSession_.world().hospitalEscort(); escort &&
            (escort->state == HospitalEscortState::Following || escort->state == HospitalEscortState::Waiting))
            uiFinalTextAt(renderer_,uiTextRenderer_,322.0F,398.0F,"Survivor stays on the street",630,14,1);
        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
        return;
    }

    const RaidTacticalMapState &map = gameSession_.world().tacticalMap();
    if (!map.configured())
    {
        return;
    }
    const RaidTacticalMapPresentationMode presentationMode =
        developerMapFogEnabled_
            ? RaidTacticalMapPresentationMode::FogOfWar
            : RaidTacticalMapPresentationMode::FullStaticMap;

    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
    const SDL_FRect shade{0.0F, 0.0F,
                          static_cast<float>(kWindowWidth),
                          static_cast<float>(kWindowHeight)};
    SDL_SetRenderDrawColor(renderer_, 3, 7, 9, 210);
    SDL_RenderFillRect(renderer_, &shade);

    uiFinalPanel(renderer_,panel);

    const float cellWidth = chart.w / static_cast<float>(map.columns());
    const float cellHeight = chart.h / static_cast<float>(map.rows());
    const auto setDistrictColor = [&](RaidDistrictKind district)
    {
        switch (district)
        {
        case RaidDistrictKind::Industrial:
            SDL_SetRenderDrawColor(renderer_, 58, 64, 61, 245);
            break;
        case RaidDistrictKind::Logistics:
            SDL_SetRenderDrawColor(renderer_, 67, 62, 50, 245);
            break;
        case RaidDistrictKind::Highway:
            SDL_SetRenderDrawColor(renderer_, 48, 51, 50, 245);
            break;
        case RaidDistrictKind::OpenGround:
            SDL_SetRenderDrawColor(renderer_, 72, 57, 39, 245);
            break;
        case RaidDistrictKind::Greenbelt:
            SDL_SetRenderDrawColor(renderer_, 43, 61, 42, 245);
            break;
        case RaidDistrictKind::RoadsideService:
            SDL_SetRenderDrawColor(renderer_, 69, 66, 47, 245);
            break;
        }
    };
    const auto setTerrainColor = [&](RaidTerrainKind terrain)
    {
        switch (terrain)
        {
        case RaidTerrainKind::Grass:
            SDL_SetRenderDrawColor(renderer_, 78, 112, 70, 220);
            break;
        case RaidTerrainKind::Concrete:
            SDL_SetRenderDrawColor(renderer_, 132, 138, 128, 220);
            break;
        case RaidTerrainKind::Dirt:
            SDL_SetRenderDrawColor(renderer_, 126, 91, 55, 220);
            break;
        case RaidTerrainKind::Asphalt:
            SDL_SetRenderDrawColor(renderer_, 86, 92, 91, 220);
            break;
        case RaidTerrainKind::Puddle:
            SDL_SetRenderDrawColor(renderer_, 58, 112, 132, 230);
            break;
        }
    };
    for (int row = 0; row < map.rows(); ++row)
    {
        for (int column = 0; column < map.columns(); ++column)
        {
            const SDL_FRect cell{
                chart.x + static_cast<float>(column) * cellWidth,
                chart.y + static_cast<float>(row) * cellHeight,
                cellWidth + 0.5F,
                cellHeight + 0.5F};
            const bool visible = tacticalMapCellVisible(
                map, column, row, presentationMode);
            if (visible)
            {
                setDistrictColor(map.outdoorDistrictKind(
                    column, row).value_or(RaidDistrictKind::OpenGround));
            }
            else
            {
                SDL_SetRenderDrawColor(renderer_, 4, 8, 10, 252);
            }
            SDL_RenderFillRect(renderer_, &cell);
            const std::optional<RaidTerrainKind> terrain =
                visible ? map.outdoorTerrainKind(column, row) : std::nullopt;
            if (terrain.has_value())
            {
                const SDL_FRect terrainMark{
                    cell.x + cell.w * 0.32F,
                    cell.y + cell.h * 0.32F,
                    std::max(2.0F, cell.w * 0.36F),
                    std::max(2.0F, cell.h * 0.36F)};
                setTerrainColor(*terrain);
                SDL_RenderFillRect(renderer_, &terrainMark);
            }
        }
    }

    if (!map.outdoorRoadCells().empty())
    {
        for (const RaidTacticalRoadCell &road : map.outdoorRoadCells())
        {
            const int column = road.column;
            const int row = road.row;
            if (column < 0 || row < 0 || column >= map.columns() ||
                row >= map.rows() || !tacticalMapCellVisible(
                    map, column, row, presentationMode))
            {
                continue;
            }
            const SDL_FRect roadCell{
                chart.x + static_cast<float>(column) * cellWidth + 1.0F,
                chart.y + static_cast<float>(row) * cellHeight + 1.0F,
                std::max(1.0F, cellWidth - 2.0F),
                std::max(1.0F, cellHeight - 2.0F)};
            if (road.kind == RaidOutdoorRoadKind::Primary)
            {
                SDL_SetRenderDrawColor(renderer_, 146, 142, 116, 235);
            }
            else if (road.kind == RaidOutdoorRoadKind::Secondary)
            {
                SDL_SetRenderDrawColor(renderer_, 112, 116, 98, 225);
            }
            else
            {
                SDL_SetRenderDrawColor(renderer_, 82, 98, 86, 215);
            }
            SDL_RenderFillRect(renderer_, &roadCell);
        }
    }

    const Vec2 worldSize = map.worldSize();
    const auto screenPoint = [chart, worldSize](Vec2 point)
    {
        return Vec2{
            chart.x + point.x / worldSize.x * chart.w,
            chart.y + point.y / worldSize.y * chart.h};
    };
    const auto screenRect = [chart, worldSize](ContentRect rect)
    {
        return SDL_FRect{
            chart.x + rect.position.x / worldSize.x * chart.w,
            chart.y + rect.position.y / worldSize.y * chart.h,
            rect.size.x / worldSize.x * chart.w,
            rect.size.y / worldSize.y * chart.h};
    };
    for (const RaidTacticalWorldLabel &label : map.outdoorLabels())
    {
        if (!tacticalMapPointVisible(
                map, label.position, presentationMode))
            continue;
        const Vec2 point = screenPoint(label.position);
        uiFinalTextAt(renderer_,uiTextRenderer_,point.x,point.y,label.text.c_str(),std::max(40.0F, 1136.0F-(point.x)),11,1);
    }

    const auto blockade = gameSession_.world().roadBlockade();
    SDL_SetRenderDrawColor(renderer_, 76, 88, 88, 220);
    for (const BallisticBlocker &blocker :
         gameSession_.world().ballisticBlockers())
    {
        if (blockade &&
            blocker.bounds.position.x == blockade->bounds.position.x &&
            blocker.bounds.position.y == blockade->bounds.position.y &&
            blocker.bounds.size.x == blockade->bounds.size.x &&
            blocker.bounds.size.y == blockade->bounds.size.y)
            continue;
        const Vec2 center{
            blocker.bounds.position.x + blocker.bounds.size.x * 0.5F,
            blocker.bounds.position.y + blocker.bounds.size.y * 0.5F};
        if (tacticalMapPointVisible(map, center, presentationMode))
        {
            const SDL_FRect rect = screenRect(ContentRect{
                blocker.bounds.position, blocker.bounds.size});
            SDL_RenderFillRect(renderer_, &rect);
        }
    }

    const auto renderExtraction = [&](
        RaidMapExtractionKind kind,
        const std::optional<ContentRect> &rect,
        const char *label,
        Uint8 red,
        Uint8 green,
        Uint8 blue)
    {
        if (!rect.has_value() || !tacticalMapExtractionVisible(
                map, kind, presentationMode))
        {
            return;
        }
        const SDL_FRect marker = screenRect(*rect);
        SDL_SetRenderDrawColor(renderer_, red, green, blue, 245);
        SDL_RenderRect(renderer_, &marker);
        const SDL_FRect inset{
            marker.x + 3.0F, marker.y + 3.0F,
            std::max(0.0F, marker.w - 6.0F),
            std::max(0.0F, marker.h - 6.0F)};
        SDL_RenderRect(renderer_, &inset);
        uiFinalTextAt(renderer_,uiTextRenderer_,marker.x + 5.0F,marker.y + 4.0F,label,std::max(40.0F, 1136.0F-(marker.x + 5.0F)),11,1);
    };
    renderExtraction(
        RaidMapExtractionKind::Normal,
        std::optional<ContentRect>{map.normalExtraction()},
        "N",
        82, 216, 132);
    renderExtraction(
        RaidMapExtractionKind::EmergencySignal,
        map.emergencyExtraction(),
        "S",
        230, 168, 76);
    const bool fuelExit = gameSession_.raidFuelExtractionEnabled();
    renderExtraction(
        RaidMapExtractionKind::EmergencyConditional,
        map.conditionalExtraction(),
        fuelExit ? (uiTextRenderer_.language() == UiLanguage::SimplifiedChinese ? "油" : "F") : "L",
        104, 180, 230);
    renderExtraction(
        RaidMapExtractionKind::Credential,
        map.credentialExtraction(),
        uiTextRenderer_.language() == UiLanguage::SimplifiedChinese ? "凭" : "C",
        172, 214, 176);

    if (const auto rendezvous = gameSession_.world().nightRendezvousView();
        rendezvous && rendezvous->discovered)
    {
        const auto &bounds = rendezvous->bounds;
        const Vec2 center = screenPoint({bounds.position.x + bounds.size.x * 0.5F,
                                         bounds.position.y + bounds.size.y * 0.5F});
        constexpr float halfSize = 9.0F;
        const std::array<SDL_FPoint, 5> marker{{
            {center.x, center.y - halfSize}, {center.x + halfSize, center.y},
            {center.x, center.y + halfSize}, {center.x - halfSize, center.y},
            {center.x, center.y - halfSize}}};
        SDL_SetRenderDrawColor(renderer_, 135, 224, 205, 245);
        SDL_RenderLines(renderer_, marker.data(), static_cast<int>(marker.size()));
        constexpr float labelWidth = 176.0F;
        const float labelX = std::min(center.x + 14.0F, chart.x + chart.w - labelWidth);
        const float labelY = std::clamp(center.y - 10.0F, chart.y, chart.y + chart.h - 20.0F);
        uiFinalTextAt(renderer_, uiTextRenderer_, labelX, labelY, "NIGHT RENDEZVOUS", labelWidth, 11, 1);
    }

    if (tacticalMapAdvancedResourceVisible(map, presentationMode))
    {
        ContentRect coarse = *map.advancedResourceArea();
        coarse.position.x = std::max(0.0F, coarse.position.x - 90.0F);
        coarse.position.y = std::max(0.0F, coarse.position.y - 70.0F);
        coarse.size.x = std::min(
            worldSize.x - coarse.position.x, coarse.size.x + 180.0F);
        coarse.size.y = std::min(
            worldSize.y - coarse.position.y, coarse.size.y + 140.0F);
        const SDL_FRect resource = screenRect(coarse);
        SDL_SetRenderDrawColor(renderer_, 218, 188, 82, 110);
        SDL_RenderFillRect(renderer_, &resource);
        SDL_SetRenderDrawColor(renderer_, 232, 206, 106, 235);
        SDL_RenderRect(renderer_, &resource);
    }

    const std::optional<RaidHighRiskCrisisProjection> crisis =
        gameSession_.raidHighRiskCrisisProjection();
    if (crisis.has_value() &&
        (crisis->active || developerCrisisRevealEnabled_))
    {
        const Vec2 targetCenterWorld{
            crisis->focusArea.position.x + crisis->focusArea.size.x * 0.5F,
            crisis->focusArea.position.y + crisis->focusArea.size.y * 0.5F};
        const Vec2 targetCenter = screenPoint(targetCenterWorld);
        SDL_SetRenderDrawColor(renderer_, 246, 92, 52, 205);
        for (std::size_t index{}; index < crisis->pressureSpawnCount; ++index)
        {
            const Vec2 source = screenPoint(crisis->pressureSpawnCenters[index]);
            SDL_RenderLine(
                renderer_, source.x, source.y,
                targetCenter.x, targetCenter.y);
            SDL_RenderLine(
                renderer_, source.x + 1.0F, source.y,
                targetCenter.x + 1.0F, targetCenter.y);
            const SDL_FRect sourceMarker{
                source.x - 4.0F, source.y - 4.0F, 8.0F, 8.0F};
            SDL_RenderRect(renderer_, &sourceMarker);
        }

        SDL_FRect crisisTarget = screenRect(crisis->focusArea);
        crisisTarget.w = std::max(crisisTarget.w, 18.0F);
        crisisTarget.h = std::max(crisisTarget.h, 18.0F);
        SDL_SetRenderDrawColor(renderer_, 126, 24, 16, 150);
        SDL_RenderFillRect(renderer_, &crisisTarget);
        SDL_SetRenderDrawColor(renderer_, 255, 164, 68, 250);
        SDL_RenderRect(renderer_, &crisisTarget);
        const SDL_FRect targetInset{
            crisisTarget.x + 3.0F,
            crisisTarget.y + 3.0F,
            std::max(0.0F, crisisTarget.w - 6.0F),
            std::max(0.0F, crisisTarget.h - 6.0F)};
        SDL_RenderRect(renderer_, &targetInset);
        uiFinalTextAt(renderer_,uiTextRenderer_,crisisTarget.x + 5.0F,crisisTarget.y + 4.0F,"CRISIS TARGET",std::max(40.0F, 1136.0F-(crisisTarget.x + 5.0F)),11,1);
    }

    const auto wishHints = gameSession_.profile().pendingRaid ? projectBaseWishResourceHints(
        *gameSession_.profile().pendingRaid, publishedContentRegistry()) : std::vector<std::string>{};
    for (const RaidTacticalResourcePoint &resourcePoint :
         map.outdoorResourcePoints())
    {
        if (!tacticalMapResourcePointVisible(
                map, resourcePoint, presentationMode))
            continue;
        SDL_FRect marker = screenRect(resourcePoint.bounds);
        marker.w = std::max(marker.w, 5.0F);
        marker.h = std::max(marker.h, 5.0F);
        if (resourcePoint.kind == RaidResourcePointKind::HighValue)
            SDL_SetRenderDrawColor(renderer_, 236, 198, 80, 210);
        else if (resourcePoint.kind ==
                 RaidResourcePointKind::LandmarkSpecific)
            SDL_SetRenderDrawColor(renderer_, 118, 214, 224, 205);
        else
            SDL_SetRenderDrawColor(renderer_, 126, 196, 132, 185);
        SDL_RenderFillRect(renderer_, &marker);
        SDL_SetRenderDrawColor(renderer_, 234, 228, 188, 235);
        SDL_RenderRect(renderer_, &marker);
        if (std::find(wishHints.begin(), wishHints.end(), resourcePoint.instanceId) != wishHints.end())
        {
            // Reuse the already-permitted resource marker, never a route or an actual item position.
            SDL_SetRenderDrawColor(renderer_, 234, 222, 140, 255);
            uiFinalTextAt(renderer_,uiTextRenderer_,marker.x + marker.w + 3.0F,marker.y,"WISH SOURCE?",std::max(40.0F, 1136.0F-(marker.x + marker.w + 3.0F)),11,1);
        }
    }

    if (tacticalMapEnemyDeploymentVisible(map))
    {
        for (Vec2 enemy : map.initialEnemyCenters())
        {
            const Vec2 center = screenPoint(enemy);
            const SDL_FRect coarse{
                center.x - 26.0F, center.y - 20.0F, 52.0F, 40.0F};
            SDL_SetRenderDrawColor(renderer_, 190, 72, 70, 86);
            SDL_RenderFillRect(renderer_, &coarse);
            SDL_SetRenderDrawColor(renderer_, 224, 104, 96, 220);
            SDL_RenderRect(renderer_, &coarse);
        }
    }

    for (const RaidSpecialLocationMapState &location :
         map.specialLocations())
    {
        if (!tacticalMapSpecialLocationVisible(
                location, presentationMode))
        {
            continue;
        }
        const SDL_FRect marker = screenRect(location.entrance);
        SDL_SetRenderDrawColor(renderer_, 86, 194, 178, 104);
        SDL_RenderFillRect(renderer_, &marker);
        SDL_SetRenderDrawColor(renderer_, 126, 234, 210, 245);
        SDL_RenderRect(renderer_, &marker);
        const SDL_FRect inset{
            marker.x + 3.0F,
            marker.y + 3.0F,
            std::max(0.0F, marker.w - 6.0F),
            std::max(0.0F, marker.h - 6.0F)};
        SDL_RenderRect(renderer_, &inset);
        uiFinalTextAt(renderer_,uiTextRenderer_,marker.x + 5.0F,marker.y + 4.0F,"SPECIAL SITE",std::max(40.0F, 1136.0F-(marker.x + 5.0F)),11,1);
    }

    const auto hospitalEscort = gameSession_.world().hospitalEscort();
    for (const RaidTacticalObjective &objective : map.objectives())
    {
        if (objective.kind == RaidTacticalObjectiveKind::Rescue &&
            (hospitalEscort || !gameSession_.profile().pendingRaid.has_value() ||
             !gameSession_.profile().pendingRaid->rescue.has_value() ||
             gameSession_.profile().pendingRaid->rescue->secured))
        {
            continue;
        }
        if (objective.kind == RaidTacticalObjectiveKind::SelfRecovery)
        {
            const auto recovery =
                gameSession_.raidSelfRecoveryProjection();
            if (!recovery.has_value() || recovery->opened)
                continue;
        }
        if (!tacticalMapObjectiveVisible(map, objective, presentationMode))
            continue;
        SDL_FRect marker = screenRect(objective.bounds);
        marker.w = std::max(marker.w, 8.0F);
        marker.h = std::max(marker.h, 8.0F);
        const char *label{};
        switch (objective.kind)
        {
        case RaidTacticalObjectiveKind::HighRiskControl:
            SDL_SetRenderDrawColor(renderer_, 224, 110, 72, 100);
            label = "HIGH-RISK CONTROL";
            break;
        case RaidTacticalObjectiveKind::Rescue:
            SDL_SetRenderDrawColor(renderer_, 86, 194, 178, 110);
            label = "RESCUE TARGET";
            break;
        case RaidTacticalObjectiveKind::SelfRecovery:
            SDL_SetRenderDrawColor(renderer_, 226, 188, 76, 115);
            label = "LOST CACHE";
            break;
        }
        SDL_RenderFillRect(renderer_, &marker);
        switch (objective.kind)
        {
        case RaidTacticalObjectiveKind::HighRiskControl:
            SDL_SetRenderDrawColor(renderer_, 242, 148, 96, 245);
            break;
        case RaidTacticalObjectiveKind::Rescue:
            SDL_SetRenderDrawColor(renderer_, 126, 234, 210, 245);
            break;
        case RaidTacticalObjectiveKind::SelfRecovery:
            SDL_SetRenderDrawColor(renderer_, 242, 214, 112, 245);
            break;
        }
        SDL_RenderRect(renderer_, &marker);
        uiFinalTextAt(renderer_,uiTextRenderer_,marker.x + 5.0F,marker.y + 4.0F,label,std::max(40.0F, 1136.0F-(marker.x + 5.0F)),11,1);
    }

    if (const auto contact = map.discoveredFieldIntelligenceContact())
    {
        const Vec2 center = screenPoint(*contact);
        const SDL_FRect marker{center.x - 4.0F, center.y - 4.0F, 8.0F, 8.0F};
        SDL_SetRenderDrawColor(renderer_, 126, 224, 200, 245);
        SDL_RenderRect(renderer_, &marker);
        uiFinalTextAt(renderer_, uiTextRenderer_, center.x + 9.0F, center.y - 9.0F,
            "Intelligence contact", chart.x + chart.w - center.x - 9.0F, 11);
    }
    if (chalk)
        renderRaidChalkLines(*chalk);
    if (const auto *pursuit = lostWeaponPursuit(gameSession_.profile()))
    {
        if (!pursuit->claimed)
        {
            const SDL_FRect region = screenRect(pursuit->searchArea);
            SDL_SetRenderDrawColor(renderer_, 229, 199, 112, 50);
            SDL_RenderFillRect(renderer_, &region);
            SDL_SetRenderDrawColor(renderer_, 242, 214, 112, 245);
            SDL_RenderRect(renderer_, &region);
        }
        uiFinalTextAt(renderer_, uiTextRenderer_, 880.0F, 95.0F,
            pursuit->claimed ? "LOST WEAPON TAKEN" : "LOST WEAPON SEARCH AREA",
            256.0F, 11, 1);
    }
    if (const auto marker = map.discoveredRoadBlockade())
    {
        const auto area = screenRect(marker->bounds);
        const Vec2 center{area.x + area.w * 0.5F, area.y + area.h * 0.5F};
        const SDL_FRect badge{center.x - 5.0F, center.y - 5.0F, 10.0F, 10.0F};
        const bool open = marker->phase == RaidRoadBlockadePhase::Breached ||
            marker->phase == RaidRoadBlockadePhase::Skipped;
        const bool closed = marker->phase == RaidRoadBlockadePhase::Closed;
        SDL_SetRenderDrawColor(renderer_, 25, 21, 18, 255);
        SDL_RenderFillRect(renderer_, &badge);
        if (open)
            SDL_SetRenderDrawColor(renderer_, 126, 234, 210, 255);
        else
            SDL_SetRenderDrawColor(renderer_, 250, 186, 115, 255);
        SDL_RenderRect(renderer_, &badge);
        if (closed)
        {
            SDL_RenderLine(renderer_, badge.x + 2, badge.y + 2, badge.x + 8, badge.y + 8);
            SDL_RenderLine(renderer_, badge.x + 8, badge.y + 2, badge.x + 2, badge.y + 8);
        }
        else if (open)
        {
            SDL_RenderLine(renderer_, badge.x + 2, badge.y + 5, badge.x + 4, badge.y + 7);
            SDL_RenderLine(renderer_, badge.x + 4, badge.y + 7, badge.x + 8, badge.y + 3);
        }
        const char *label = open ? "ROAD OPEN" : closed ? "ROAD CLOSED" : "ROAD CLOSING";
        // Roadblocks are selected near crisis targets. Keep the text in the
        // header so the badge doesn't compete with their map labels.
        uiFinalTextAt(renderer_, uiTextRenderer_, 978.0F, 95.0F, label, 158.0F, 11, 1);
    }
    if (hospitalEscort) renderHospitalEscortMap(*hospitalEscort, chart, worldSize);
    renderFieldClueCacheMap(chart, worldSize);
    const Player &player = gameSession_.world().player();
    const Vec2 playerMarker = screenPoint(Vec2{
        player.position().x + player.size() * 0.5F,
        player.position().y + player.size() * 0.5F});
    SDL_SetRenderDrawColor(renderer_, 226, 238, 224, 255);
    SDL_RenderLine(renderer_, playerMarker.x - 7.0F, playerMarker.y,
                   playerMarker.x + 7.0F, playerMarker.y);
    SDL_RenderLine(renderer_, playerMarker.x, playerMarker.y - 7.0F,
                   playerMarker.x, playerMarker.y + 7.0F);

    const char *mapMode = developerMapFogEnabled_
        ? "FOG OF WAR"
        : "FULL STATIC MAP";
    const std::string tacticalTitle = fmt::format(
        "TACTICAL MAP | {} | M/ESC CLOSE",
        mapMode);
    uiFinalTextAt(renderer_,uiTextRenderer_,144.0F,76.0F,tacticalTitle.c_str(),370,14,1);
    const std::string permissions = fmt::format(
        "TRANSPORT {} | RESOURCE {} | ENEMY {} | NO LIVE TRACKING",
        map.hasIntelligence(RaidIntelligenceCategory::Transport)
            ? "ACTIVE" : "UNKNOWN",
        map.hasIntelligence(RaidIntelligenceCategory::Resource)
            ? "ACTIVE" : "UNKNOWN",
        map.hasIntelligence(RaidIntelligenceCategory::Enemy)
            ? "ACTIVE" : "UNKNOWN");
    uiFinalTextAt(renderer_,uiTextRenderer_,532.0F,76.0F,permissions.c_str(),608,11,1);
    if (map.hasIntelligence(RaidIntelligenceCategory::Enemy) && gameSession_.profile().pendingRaid &&
        std::any_of(gameSession_.profile().pendingRaid->enemies.begin(), gameSession_.profile().pendingRaid->enemies.end(),
            [](const RaidEnemySnapshot &enemy) { return enemy.torsoArmor.has_value(); }))
        uiFinalTextAt(renderer_,uiTextRenderer_,144,622,"ENEMY INTEL: SOME RESOURCE GUARDS WEAR TORSO ARMOR",500,11,1);

    if (fuelExit && map.conditionalExtraction() &&
        map.extractionVisible(RaidMapExtractionKind::EmergencyConditional))
    {
        const bool open = gameSession_.world().raidSession().conditionalExtractionOpen();
        const bool eligible = open && gameSession_.conditionalExtractionEligible();
        const auto language = uiTextRenderer_.language();
        const auto status = fmt::format("{} · {}",
            localizeUiText(language, raidFuelExitStatusText(open, eligible)),
            localizeUiText(language, "1 CAN · 6s"));
        uiFinalTextAt(renderer_, uiTextRenderer_, 674, 622, status.c_str(), 462, 11, 1);
    }
    if (map.hasIntelligence(RaidIntelligenceCategory::Transport))
    {
        const RaidSession &raidSession =
            gameSession_.world().raidSession();
        std::string exitStatus = fmt::format(
            "EXITS | NORMAL {} | SIGNAL {}",
            (raidSession.normalExtractionOpen() ||
             raidSession.normalExtractionGraceActive())
                ? "OPEN" : "CLOSED",
            raidSession.emergencyExtractionOpen() ? "OPEN" : "LOCKED");
        if (!fuelExit)
            exitStatus += fmt::format(" | LIGHT {}", raidSession.conditionalExtractionOpen() &&
                    gameSession_.conditionalExtractionEligible()
                ? "OPEN" : "LOCKED");
        uiFinalTextAt(renderer_,uiTextRenderer_,674,640,exitStatus.c_str(),462,11,1);
    }
    if (map.credentialExtraction() &&
        tacticalMapExtractionVisible(map, RaidMapExtractionKind::Credential, presentationMode))
    {
        const bool unlocked = gameSession_.world().credentialExtractionUnlocked();
        const char *status = !unlocked ? "CREDENTIAL EXIT | PERMISSION REQUIRED" :
            gameSession_.world().raidSession().credentialExtractionOpen() ?
            "CREDENTIAL EXIT | 6s | NO WEIGHT LIMIT" : "CREDENTIAL EXIT | WAIT FOR HIGH RISK";
        uiFinalTextAt(renderer_,uiTextRenderer_,144,644,status,500,11,1);
    }
    const RaidOperationProjection operation =
        gameSession_.raidOperationProjection();
    if (operation.basePerimeterSweepActive)
    {
        uiFinalTextAt(renderer_,uiTextRenderer_,144.0F,644,operation.objectiveSecured
                ? "OPERATION | PERIMETER SWEEP | SECURED"
                : "OPERATION | PERIMETER SWEEP | ACTIVE",500,11,1);
    }
    if (chalk)
        renderRaidChalkFooter(chalk->space);
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
}
