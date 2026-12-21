#include "app.h"
#include "ui_native_gun.h"
#include "frontier_scene_projection.h"
#include "ui_raid_search.h"
#include "inventory_domain.h"
#include "app_view_support.h"
#include "app_inventory_layout.h"
#include "ui_field_canvas.h"
#include "ui_pixel_font.h"
#include "authored_player_sprite.h"
#include "base_siege_warning_layout.h"
#include "first_raid_guidance.h"
#include "content_registry.h"
#include "developer_range_panel.h"
#include "developer_test_range.h"
#include "profile_container_presentation.h"
#include "raid_camera.h"
#include "raid_space_signage.h"
#include "raid_tactical_map_presentation.h"
#include <fmt/core.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <array>
#include <variant>
#include <string>

using namespace raidline::view;

void App::renderBackground(bool drawOutdoorDetails, bool terrainOnly,
                           std::optional<Rect> worldView, bool useVisibilityField)
{
    if (const auto preset = gameSession_.developerLightingPreset())
    {
        const Vec2 size = gameSession_.world().raidSpaceWorldSize();
        const SDL_FRect floor{0, 0, size.x, size.y};
        SDL_SetRenderDrawColor(renderer_, 107, 108, 102, 255);
        SDL_RenderFillRect(renderer_, &floor);
        if (drawOutdoorDetails)
        {
            using Material = FrontierSurfaceArt::SampleMaterial;
            frontierSurfaceArt_.drawMaterialSample(renderer_, Material::Concrete, floor);
            if (*preset != DeveloperLightingPreset::DarkRoom && *preset != DeveloperLightingPreset::SmokeRoom)
            {
                const SDL_FRect verge{0, 0, size.x, size.y * 0.25F};
                frontierSurfaceArt_.drawMaterialSample(renderer_, Material::Grass, verge);
            }
        }
        if (*preset==DeveloperLightingPreset::FourEffects) {
            for (const auto &lane:{kDeveloperWaterLane,kDeveloperMudLane}) {
                const bool water=lane.position.y==kDeveloperWaterLane.position.y;
                const SDL_FRect patch{lane.position.x,lane.position.y,lane.size.x,lane.size.y};
                SDL_SetRenderDrawColor(renderer_,water?61:106,water?89:86,water?94:61,255);
                SDL_RenderFillRect(renderer_,&patch);
                if (!terrainOnly) uiFinalWorldLabel(renderer_,uiTextRenderer_,patch.x+5,patch.y+5,water?"积水":"湿泥");
            }
            if (!terrainOnly) {
                uiFinalWorldLabel(renderer_,uiTextRenderer_,860,407,"金属货架");
                uiFinalWorldLabel(renderer_,uiTextRenderer_,860,672,"木托盘");
            }
        }
        return;
    }
    if (gameSession_.developerRangeActive())
    {
        SDL_SetRenderDrawColor(renderer_, 24, 31, 33, 255);
        SDL_RenderClear(renderer_);
        SDL_SetRenderDrawColor(renderer_, 48, 62, 65, 255);
        for (float x = 0; x <= kDeveloperRangeSize.x; x += 100)
            SDL_RenderLine(renderer_, x, 0, x, kDeveloperRangeSize.y);
        for (float y = 0; y <= kDeveloperRangeSize.y; y += 100)
            SDL_RenderLine(renderer_, 0, y, kDeveloperRangeSize.x, y);
        for (std::size_t i = 0; i < kDeveloperRangePads.size(); ++i)
        {
            const auto p = kDeveloperRangePads[i];
            const SDL_FRect rect{p.x - 10, p.y - 10, 240, 160};
            SDL_SetRenderDrawColor(renderer_, 193, 151, 79, 255);
            SDL_RenderRect(renderer_, &rect);
            if (!terrainOnly && (!useVisibilityField || raidVisibilityV6_.visiblePoint(p)))
                uiTextRenderer_.render(renderer_, p.x, p.y - 35, fmt::format("TARGET PAD {}", i + 1).c_str());
        }
        const SDL_FRect console{kDeveloperRangeConsole.x - 40, kDeveloperRangeConsole.y - 35, 200, 110};
        SDL_SetRenderDrawColor(renderer_, 80, 181, 158, 255);
        SDL_RenderRect(renderer_, &console);
        if (!terrainOnly && (!useVisibilityField || raidVisibilityV6_.visiblePoint(kDeveloperRangeConsole)))
            uiTextRenderer_.render(renderer_, console.x, console.y - 30, "RANGE CONSOLE | F8");
        return;
    }
    if (gameSession_.world().isAlphaRaidWorld() &&
        !gameSession_.world().inOutdoorRaidSpace())
    {
        SDL_SetRenderDrawColor(renderer_, 17, 20, 18, 255);
        SDL_RenderClear(renderer_);
        const Vec2 worldSize = gameSession_.world().raidSpaceWorldSize();
        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(renderer_, 54, 59, 51, 75);
        for (float x = 0.0F; x <= worldSize.x; x += 64.0F)
        {
            SDL_RenderLine(renderer_, x, 0.0F, x, worldSize.y);
        }
        for (float y = 0.0F; y <= worldSize.y; y += 64.0F)
        {
            SDL_RenderLine(renderer_, 0.0F, y, worldSize.x, y);
        }
        const SDL_FRect room{1.0F, 1.0F,
                             worldSize.x - 2.0F, worldSize.y - 2.0F};
        SDL_SetRenderDrawColor(renderer_, 130, 119, 84, 255);
        SDL_RenderRect(renderer_, &room);
        if (!terrainOnly && gameSession_.profile().pendingRaid)
        {
            const auto &map = publishedContentRegistry().map(
                gameSession_.profile().pendingRaid->mapDefinitionId);
            const Rect bounds = worldView.value_or(Rect{raidWorldCameraOffset(),
                {static_cast<float>(kWindowWidth), static_cast<float>(kWindowHeight)}});
            const ContentRect view{bounds.position, bounds.size};
            for (const auto &sign : raidRoomSigns(map,
                     gameSession_.world().activeRaidSpaceId(), worldSize))
            {
                if (!raidSignVisible(sign.bounds, view)) continue;
                if (useVisibilityField && !raidVisibilityV6_.visibleLandmarkFace(
                        {sign.bounds.position, sign.bounds.size})) continue;
                const SDL_FRect plate{sign.bounds.position.x, sign.bounds.position.y,
                    sign.bounds.size.x, sign.bounds.size.y};
                SDL_SetRenderDrawColor(renderer_, 24, 44, 39, 220);
                SDL_RenderFillRect(renderer_, &plate);
                SDL_SetRenderDrawColor(renderer_, 176, 217, 193, 255);
                uiTextRenderer_.render(renderer_, plate.x + 5, plate.y + 5,
                    sign.displayName.c_str());
            }
        }
        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
        return;
    }
    const MapDefinition *map = &defaultV0MapDefinition();
    if (gameSession_.profile().pendingRaid.has_value())
    {
        map = &publishedContentRegistry().map(
            gameSession_.profile().pendingRaid->mapDefinitionId);
    }
    if (map->proceduralOutdoor.enabled &&
        gameSession_.world().inOutdoorRaidSpace() &&
        gameSession_.profile().pendingRaid.has_value() &&
        gameSession_.profile().pendingRaid->spatialLayout.layoutVersion >= 2U)
    {
        const SDL_FRect ground{
            map->walkableBounds.position.x,
            map->walkableBounds.position.y,
            map->walkableBounds.size.x,
            map->walkableBounds.size.y};
        SDL_SetRenderDrawColor(renderer_, 45, 49, 36, 255);
        SDL_RenderFillRect(renderer_, &ground);

        const float cellWidth = map->walkableBounds.size.x /
            static_cast<float>(map->proceduralOutdoor.columns);
        const float cellHeight = map->walkableBounds.size.y /
            static_cast<float>(map->proceduralOutdoor.rows);
        if (gameSession_.profile().pendingRaid->spatialLayout.layoutVersion >=
            3U)
        {
            if (!drawOutdoorDetails)
            {
                return;
            }
            const Rect visible = worldView.value_or(Rect{raidWorldCameraOffset(),
                {static_cast<float>(kWindowWidth), static_cast<float>(kWindowHeight)}});
            const RaidOutdoorPresentationProjection &projection =
                gameSession_.world().outdoorPresentation({visible.position, visible.size});
            for (const RaidTerrainSpan &span : projection.terrainSpans)
            {
                switch (span.kind)
                {
                case RaidTerrainKind::Grass:
                    SDL_SetRenderDrawColor(renderer_, 54, 66, 42, 255);
                    break;
                case RaidTerrainKind::Concrete:
                    SDL_SetRenderDrawColor(renderer_, 76, 75, 68, 255);
                    break;
                case RaidTerrainKind::Dirt:
                    SDL_SetRenderDrawColor(renderer_, 84, 69, 49, 255);
                    break;
                case RaidTerrainKind::Asphalt:
                    SDL_SetRenderDrawColor(renderer_, 50, 52, 50, 255);
                    break;
                case RaidTerrainKind::Puddle:
                    SDL_SetRenderDrawColor(renderer_, 48, 70, 76, 255);
                    break;
                }
                const SDL_FRect terrain{
                    map->walkableBounds.position.x +
                        span.firstColumn * cellWidth,
                    map->walkableBounds.position.y + span.row * cellHeight,
                    span.length * cellWidth + 0.5F,
                    cellHeight + 0.5F};
                SDL_RenderFillRect(renderer_, &terrain);
            }
            const auto &layout = gameSession_.profile().pendingRaid->spatialLayout;
            if (!layout.roadNetwork.empty())
            {
                const auto &raid = *gameSession_.profile().pendingRaid;
                const bool useSurfaces = raid.outdoorSurfacesV1 &&
                    raid.mapDefinitionId.value() == "map.raid.frontier_exchange";
                if (useSurfaces)
                    frontierSurfaceArt_.draw(renderer_, layout, map->walkableBounds,
                        {visible.position, visible.size}, map->proceduralOutdoor.columns,
                        map->proceduralOutdoor.rows, raid.seed);
                frontierRoadArt_.draw(renderer_, layout, map->walkableBounds,
                    {visible.position, visible.size}, useSurfaces ? &frontierSurfaceArt_ : nullptr);
            }
            else
                for (const RaidOutdoorRoadCell &road : projection.roadCells)
                {
                    const SDL_FRect roadBounds{
                        map->walkableBounds.position.x + road.column * cellWidth,
                        map->walkableBounds.position.y + road.row * cellHeight, cellWidth + 0.5F,
                        cellHeight + 0.5F};
                    if (road.kind == RaidOutdoorRoadKind::Primary)
                        SDL_SetRenderDrawColor(renderer_, 91, 91, 83, 255);
                    else if (road.kind == RaidOutdoorRoadKind::Secondary)
                        SDL_SetRenderDrawColor(renderer_, 76, 78, 72, 255);
                    else
                        SDL_SetRenderDrawColor(renderer_, 66, 69, 62, 255);
                    SDL_RenderFillRect(renderer_, &roadBounds);
                }
            SDL_SetRenderDrawColor(renderer_, 139, 127, 86, 220);
            SDL_RenderRect(renderer_, &ground);
            return;
        }
        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(renderer_, 82, 86, 62, 70);
        for (std::uint32_t column{};
             column <= map->proceduralOutdoor.columns;
             ++column)
        {
            const float x = map->walkableBounds.position.x +
                static_cast<float>(column) * cellWidth;
            SDL_RenderLine(renderer_, x, ground.y, x, ground.y + ground.h);
        }
        for (std::uint32_t row{}; row <= map->proceduralOutdoor.rows; ++row)
        {
            const float y = map->walkableBounds.position.y +
                static_cast<float>(row) * cellHeight;
            SDL_RenderLine(renderer_, ground.x, y, ground.x + ground.w, y);
        }
        for (const RaidOutdoorRoadCell &road :
             gameSession_.profile().pendingRaid->spatialLayout.roadCells)
        {
            const SDL_FRect roadBounds{
                map->walkableBounds.position.x + road.column * cellWidth + 2.0F,
                map->walkableBounds.position.y + road.row * cellHeight + 2.0F,
                cellWidth - 4.0F,
                cellHeight - 4.0F};
            if (road.kind == RaidOutdoorRoadKind::Primary)
            {
                SDL_SetRenderDrawColor(renderer_, 104, 103, 90, 255);
            }
            else if (road.kind == RaidOutdoorRoadKind::Secondary)
            {
                SDL_SetRenderDrawColor(renderer_, 88, 89, 77, 255);
            }
            else
            {
                SDL_SetRenderDrawColor(renderer_, 73, 75, 65, 255);
            }
            SDL_RenderFillRect(renderer_, &roadBounds);
            SDL_SetRenderDrawColor(renderer_, 133, 126, 96, 150);
            SDL_RenderRect(renderer_, &roadBounds);
        }
        SDL_SetRenderDrawColor(renderer_, 139, 127, 86, 220);
        SDL_RenderRect(renderer_, &ground);
        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
        return;
    }
    SDL_SetTextureColorMod(
        backgroundTexture_.get(),
        map->backgroundTint.red,
        map->backgroundTint.green,
        map->backgroundTint.blue);
    SDL_RenderTexture(renderer_, backgroundTexture_.get(), nullptr, nullptr);
}

SDL_FRect App::worldLabelBounds(float x, float y, std::string_view label)
{
    const bool inBase = gameFlow_.state() == GameFlowState::Base;
    const Vec2 position = inBase ? gameFlow_.baseWorld().playerPosition()
                                : gameSession_.world().player().position();
    const Vec2 bodySize = inBase ? gameFlow_.baseWorld().playerSize()
                                : Vec2{gameSession_.world().player().size(),
                                       gameSession_.world().player().size()};
    const SDL_FRect avatar = playerAvatarBounds(position, bodySize);
    const Vec2 camera = inBase ? baseWorldCameraOffset() : raidWorldCameraOffset();
    const float zoom = inBase ? baseConstructionZoom() : 1.0F;
    const Vec2 shake = raidWorldScreenShakePixels();
    SDL_FRect visible{camera.x - shake.x / zoom, camera.y - shake.y / zoom,
        kWindowWidth / zoom, kWindowHeight / zoom};
    if (const auto *projection = visibleWeaponOpticView())
    {
        const auto bounds = projection->worldBounds();
        visible = {bounds.position.x, bounds.position.y, bounds.size.x, bounds.size.y};
    }
    const auto localized = localizeUiText(uiTextRenderer_.language(), label);
    const float width = std::clamp(uiTextRenderer_.measure(localized, 12), 24.0F, 280.0F);
    const auto observed = [&](const SDL_FRect &bounds) {
        if (inBase || !gameSession_.world().isAlphaRaidWorld()) return true;
        // Consume the existing cached observation. A moved label must remain
        // inside the original information-layer geometry; never remove its mask.
        const std::array<Vec2, 5> points{{
            {bounds.x + 1, bounds.y + 1},
            {bounds.x + bounds.w - 1, bounds.y + 1},
            {bounds.x + 1, bounds.y + bounds.h - 1},
            {bounds.x + bounds.w - 1, bounds.y + bounds.h - 1},
            {bounds.x + bounds.w * 0.5F, bounds.y + bounds.h * 0.5F}}};
        return std::all_of(points.begin(), points.end(), [&](Vec2 point) {
            return gameSession_.world().raidBoundsObservable({point, {0.25F, 0.25F}});
        });
    };
    return uiFinalWorldLabelBounds({x, y, width, 18}, avatar, visible, observed);
}

void App::renderWorldLabel(float x, float y, std::string_view label)
{
    const auto bounds = worldLabelBounds(x, y, label);
    if (deferWorldLabels_) {
        deferredWorldLabels_.push_back({{bounds.x, bounds.y}, std::string{label}});
        return;
    }
    uiFinalWorldLabel(renderer_, uiTextRenderer_, bounds.x, bounds.y, label);
}

void App::renderExtractionPoint()
{
    if (!gameSession_.world().inOutdoorRaidSpace())
    {
        return;
    }
    const RaidSession &raidSession =
        gameSession_.world().raidSession();
    const bool extracted =
        raidSession.state() ==
        RaidSessionState::Extracted;

    SDL_SetRenderDrawBlendMode(
        renderer_,
        SDL_BLENDMODE_BLEND);

    const auto renderZone =
        [&](const ExtractionPoint &point,
            RaidExtractionRoute route,
            bool open,
            const char *label,
            bool signal,
            const char *closedLabel)
    {
        const Rect &bounds = point.bounds();
        const SDL_FRect zone{
            bounds.position.x,
            bounds.position.y,
            bounds.size.x,
            bounds.size.y};
        const bool active =
            raidSession.extractionRoute() == route &&
            (raidSession.state() == RaidSessionState::Extracting || extracted);

        if (!open && !active)
        {
            SDL_SetRenderDrawColor(renderer_, 72, 30, 30, 54);
            SDL_RenderFillRect(renderer_, &zone);
            SDL_SetRenderDrawColor(renderer_, 138, 68, 68, 180);
            SDL_RenderRect(renderer_, &zone);
            renderWorldLabel(zone.x + 18.0F,
                zone.y - 22.0F,
                closedLabel);
            return;
        }

        SDL_SetRenderDrawColor(
            renderer_,
            signal ? 145 : 25,
            signal ? 94 : (active ? 155 : 92),
            signal ? 28 : 62,
            active ? 128 : 82);
        SDL_RenderFillRect(renderer_, &zone);
        SDL_SetRenderDrawColor(
            renderer_,
            signal ? 255 : (active ? 132 : 88),
            signal ? 196 : (active ? 245 : 188),
            signal ? 88 : (active ? 158 : 112),
            255);
        SDL_RenderRect(renderer_, &zone);
        renderWorldLabel(zone.x + 18.0F,
            zone.y - 22.0F,
            label);

        if (!active)
        {
            return;
        }

        const float progress = raidSession.extractionProgress();
        const SDL_FRect progressTrack{
            zone.x + 12.0F,
            zone.y + zone.h - 24.0F,
            zone.w - 24.0F,
            10.0F};
        SDL_SetRenderDrawColor(
            renderer_,
            10,
            30,
            18,
            190);
        SDL_RenderFillRect(
            renderer_,
            &progressTrack);

        const SDL_FRect progressFill{
            progressTrack.x,
            progressTrack.y,
            progressTrack.w * progress,
            progressTrack.h};

        SDL_SetRenderDrawColor(
            renderer_,
            signal ? 255 : 126,
            signal ? 202 : 235,
            signal ? 98 : 154,
            240);
        SDL_RenderFillRect(renderer_, &progressFill);

        const float timeRemaining =
            std::max(
                0.0F,
                raidSession.extractionDuration() -
                    raidSession.extractionTimeElapsed());

        const std::string extractionPrompt =
            extracted
                ? "EXTRACTED"
                : fmt::format(
                      fmt::runtime(uiTextRenderer_.language() == UiLanguage::SimplifiedChinese
                          ? "保持位置 {:.1f}秒" : "HOLD POSITION {:.1f}s"),
                      timeRemaining);

        renderWorldLabel(zone.x + 22.0F,
            zone.y + 48.0F,
            extractionPrompt.c_str());
    };

    renderZone(
        gameSession_.world().extractionPoint(),
        RaidExtractionRoute::Normal,
        raidSession.normalExtractionOpen() ||
            raidSession.normalExtractionGraceActive(),
        raidSession.normalExtractionGraceActive()
            ? "NORMAL - GRACE"
            : "NORMAL EXTRACTION",
        false,
        "EXTRACTION CLOSED");

    if (const std::optional<ExtractionPoint> &emergency =
            gameSession_.world().emergencyExtractionPoint();
        emergency.has_value())
    {
        renderZone(
            *emergency,
            RaidExtractionRoute::EmergencySignal,
            raidSession.emergencyExtractionOpen(),
            gameSession_.canCallSignalExtraction(inventoryOverlayState_.isOpen())
                ? "SIGNAL EXTRACTION | F TO CALL" : "SIGNAL EXTRACTION",
            true,
            "SIGNAL LOCKED");
    }

    if (const std::optional<ExtractionPoint> &conditional =
            gameSession_.world().conditionalExtractionPoint();
        conditional.has_value())
    {
        const bool phaseOpen = raidSession.conditionalExtractionOpen();
        if (gameSession_.raidFuelExtractionEnabled())
        {
            const Rect &bounds = conditional->bounds();
            const Vec2 camera = raidWorldCameraOffset();
            const Vec2 shake = raidWorldScreenShakePixels();
            SDL_FRect viewport{camera.x - shake.x, camera.y - shake.y, kWindowWidth, kWindowHeight};
            if (const auto *optic = visibleWeaponOpticView())
            {
                const Rect visible = optic->worldBounds();
                viewport = {visible.position.x, visible.position.y, visible.size.x, visible.size.y};
            }
            const SDL_FRect zoneAndLabel{bounds.position.x, bounds.position.y - 22.0F,
                std::max(bounds.size.x, 300.0F), bounds.size.y + 22.0F};
            if (SDL_HasRectIntersectionFloat(&viewport, &zoneAndLabel))
            {
                const bool eligible = phaseOpen && gameSession_.conditionalExtractionEligible();
                const char *status = raidFuelExitStatusText(phaseOpen, eligible);
                renderZone(*conditional, RaidExtractionRoute::Fuel, eligible, status, false, status);
            }
        }
        else
        {
            const std::uint64_t weight = gameSession_.currentRaidCarriedWeightGrams();
            const std::uint64_t limit = gameSession_.conditionalExtractionWeightLimitGrams();
            const bool eligible = gameSession_.conditionalExtractionEligible();
            const std::string label = fmt::format(
                "LIGHT EXIT {:.1f}/{:.1f} KG",
                static_cast<double>(weight) / 1000.0,
                static_cast<double>(limit) / 1000.0);
            const std::string closedLabel = phaseOpen
                ? fmt::format(
                      "TOO HEAVY {:.1f}/{:.1f} KG",
                      static_cast<double>(weight) / 1000.0,
                      static_cast<double>(limit) / 1000.0)
                : "LIGHT EXTRACTION LOCKED";
            renderZone(*conditional, RaidExtractionRoute::EmergencyConditional,
                phaseOpen && eligible, label.c_str(), false, closedLabel.c_str());
        }
    }

    if (const auto &credential = gameSession_.world().credentialExtractionPoint(); credential)
    {
        const bool unlocked = gameSession_.world().credentialExtractionUnlocked();
        renderZone(*credential, RaidExtractionRoute::Credential,
            unlocked && raidSession.credentialExtractionOpen(),
            "CREDENTIAL EXIT | 6s", false,
            unlocked ? "CREDENTIAL EXIT | WAIT FOR HIGH RISK" : "CREDENTIAL EXIT | PERMISSION REQUIRED");
    }

    const bool highRisk = raidSession.phase() == RaidPhase::HighRisk;
    if (const auto &resourceArea =
            gameSession_.world().highRiskAdvancedResourceArea();
        resourceArea.has_value())
    {
        const SDL_FRect zone{resourceArea->position.x,
                             resourceArea->position.y,
                             resourceArea->size.x,
                             resourceArea->size.y};
        SDL_SetRenderDrawColor(renderer_,
                               highRisk ? 132 : 48,
                               highRisk ? 98 : 38,
                               highRisk ? 24 : 34,
                               highRisk ? 62 : 72);
        SDL_RenderFillRect(renderer_, &zone);
        SDL_SetRenderDrawColor(renderer_,
                               highRisk ? 244 : 126,
                               highRisk ? 190 : 72,
                               highRisk ? 68 : 72,
                               220);
        SDL_RenderRect(renderer_, &zone);
        renderWorldLabel(zone.x + 12.0F,
                            zone.y + 12.0F,
                            highRisk ? "ADVANCED RESOURCE OPEN"
                                     : "ADVANCED RESOURCE LOCKED");
    }

    if (const auto &controlPoint = gameSession_.world().highRiskControlPoint();
        controlPoint.has_value())
    {
        const SDL_FRect control{controlPoint->position.x,
                                controlPoint->position.y,
                                controlPoint->size.x,
                                controlPoint->size.y};
        const bool inRange =
            gameSession_.world().highRiskControlInteractionInRange();
        SDL_SetRenderDrawColor(renderer_,
                               highRisk ? 80 : (inRange ? 168 : 106),
                               highRisk ? 54 : (inRange ? 112 : 72),
                               highRisk ? 42 : 28,
                               150);
        SDL_RenderFillRect(renderer_, &control);
        SDL_SetRenderDrawColor(renderer_,
                               highRisk ? 150 : 255,
                               highRisk ? 104 : 176,
                               highRisk ? 80 : 68,
                               255);
        SDL_RenderRect(renderer_, &control);
        renderWorldLabel(control.x + 6.0F,
            control.y + 8.0F,
            highRisk ? "HIGH RISK ACTIVE"
                     : (inRange ? "HOLD F: TRIGGER" : "HIGH RISK CONTROL"));

        const float progress = gameSession_.world().highRiskControlProgress();
        if (!highRisk && progress > 0.0F)
        {
            const SDL_FRect track{control.x + 6.0F,
                                  control.y + control.h - 16.0F,
                                  control.w - 12.0F,
                                  8.0F};
            SDL_SetRenderDrawColor(renderer_, 32, 20, 16, 220);
            SDL_RenderFillRect(renderer_, &track);
            const SDL_FRect fill{track.x, track.y, track.w * progress, track.h};
            SDL_SetRenderDrawColor(renderer_, 255, 176, 68, 245);
            SDL_RenderFillRect(renderer_, &fill);
            const std::string remaining = fmt::format(
                "{:.1f}s", gameSession_.world().highRiskControlTimeRemaining());
            renderWorldLabel(control.x + 8.0F,
                                control.y + 30.0F,
                                remaining.c_str());
        }
    }

    if (const auto escort = gameSession_.world().hospitalEscort())
    {
        renderHospitalEscortWorld(*escort);
    }
    else if (const auto &rescuePoint =
            gameSession_.world().ordinarySurvivorRescuePoint();
        rescuePoint.has_value())
    {
        const SDL_FRect rescue{
            rescuePoint->position.x,
            rescuePoint->position.y,
            rescuePoint->size.x,
            rescuePoint->size.y};
        const bool inRange =
            gameSession_.world().ordinarySurvivorRescueInteractionInRange();
        const auto plan = gameSession_.ordinarySurvivorRescuePlan();
        const bool secured = plan.has_value() && plan->alreadyCommitted;
        const auto &pending = gameSession_.profile().pendingRaid;
        const auto specialist = pending ? pending->specialistRescue : std::nullopt;
        const bool zh = uiTextRenderer_.language() == UiLanguage::SimplifiedChinese;
        SDL_SetRenderDrawColor(
            renderer_,
            secured ? 48 : (inRange ? 46 : 34),
            secured ? 112 : (inRange ? 154 : 92),
            secured ? 88 : (inRange ? 132 : 78),
            150);
        SDL_RenderFillRect(renderer_, &rescue);
        SDL_SetRenderDrawColor(
            renderer_,
            secured ? 116 : 116,
            secured ? 224 : 246,
            secured ? 174 : 206,
            255);
        SDL_RenderRect(renderer_, &rescue);
        if (specialist || (pending && pending->fireSupportReplacementSource)) {
            const auto name = !specialist ? (zh ? "火力队员继任者" : "Fire support replacement") :
                *specialist == RaidSquadRole::Support ?
                (zh ? "支援干员" : "Field medic") : (zh ? "狙击干员" : "Scout sniper");
            renderWorldLabel(rescue.x + 7.0F, rescue.y + 7.0F, fmt::format("{}{}",
                secured ? (zh ? "已接纳 · " : "Recruited · ") : inRange ? (zh ? "按住 F 营救 · " : "Hold F to rescue · ") : "", name));
        } else renderWorldLabel(rescue.x + 7.0F,
            rescue.y + 7.0F, secured
                ? "SAFE TRANSFER COMPLETE"
                : (inRange
                       ? "HOLD F: SECURE TRANSFER"
                       : "ORDINARY SURVIVOR"));

        if (plan.has_value())
        {
            const std::string population = fmt::format(
                "RESIDENTS {} -> {} | BEDS {}",
                plan->residentsBefore,
                plan->residentsAfter,
                plan->bedCapacity);
            renderWorldLabel(rescue.x + 7.0F,
                rescue.y + 29.0F,
                population.c_str());
            const std::string rations = fmt::format(
                "RATIONS {}/DAY",
                plan->dailyRationsAfter);
            renderWorldLabel(rescue.x + 7.0F,
                rescue.y + 48.0F,
                rations.c_str());
            if (plan->bedShortfallAfter > 0U)
            {
                const std::string warning = fmt::format(
                    "WARNING: BED SHORTFALL +{}",
                    plan->bedShortfallAfter);
                renderWorldLabel(rescue.x + 7.0F,
                    rescue.y + 67.0F,
                    warning.c_str());
            }
        }

        const float progress =
            gameSession_.world().ordinarySurvivorRescueProgress();
        if (!secured && progress > 0.0F)
        {
            const SDL_FRect track{
                rescue.x + 7.0F,
                rescue.y + rescue.h - 15.0F,
                rescue.w - 14.0F,
                8.0F};
            SDL_SetRenderDrawColor(renderer_, 14, 34, 28, 220);
            SDL_RenderFillRect(renderer_, &track);
            const SDL_FRect fill{
                track.x, track.y, track.w * progress, track.h};
            SDL_SetRenderDrawColor(renderer_, 116, 246, 206, 245);
            SDL_RenderFillRect(renderer_, &fill);
        }
    }

    SDL_SetRenderDrawBlendMode(
        renderer_,
        SDL_BLENDMODE_NONE);
}

void App::renderNightRendezvousWorld()
{
    const auto rendezvous = gameSession_.world().nightRendezvousView();
    if (!rendezvous || !rendezvous->visible)
        return;
    const auto &bounds = rendezvous->bounds;
    const Vec2 center{bounds.position.x + bounds.size.x * 0.5F,
                      bounds.position.y + bounds.size.y * 0.5F};
    const SDL_FRect signalMarker{center.x - 8.0F, center.y - 8.0F, 16.0F, 16.0F};
    SDL_BlendMode previous{};
    SDL_GetRenderDrawBlendMode(renderer_, &previous);
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer_, 27, 49, 52, 225);
    SDL_RenderFillRect(renderer_, &signalMarker);
    SDL_SetRenderDrawColor(renderer_, 135, 224, 205, 245);
    SDL_RenderRect(renderer_, &signalMarker);
    if (rendezvous->inRange && !rendezvous->secured)
    {
        std::array<SDL_FPoint, 25> circle{};
        for (std::size_t i = 0; i < circle.size(); ++i)
        {
            const float angle = 6.283185307F * static_cast<float>(i) / (circle.size() - 1U);
            circle[i] = {center.x + std::cos(angle) * bounds.size.x * 0.5F,
                         center.y + std::sin(angle) * bounds.size.y * 0.5F};
        }
        SDL_SetRenderDrawColor(renderer_, 135, 224, 205, 170);
        SDL_RenderLines(renderer_, circle.data(), static_cast<int>(circle.size()));
    }
    renderWorldLabel(center.x + 12.0F, center.y - 12.0F, "NIGHT RENDEZVOUS");
    SDL_SetRenderDrawBlendMode(renderer_, previous);
}

void App::renderStorageCabinet()
{
    const StorageCabinet &cabinet =
        gameSession_.world().storageCabinet();
    const Rect bounds = cabinet.bounds();

    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);

    const SDL_FRect shadow{
        bounds.position.x + 7.0F,
        bounds.position.y + 9.0F,
        bounds.size.x,
        bounds.size.y};
    SDL_SetRenderDrawColor(renderer_, 18, 13, 10, 120);
    SDL_RenderFillRect(renderer_, &shadow);

    const SDL_FRect body{
        bounds.position.x,
        bounds.position.y,
        bounds.size.x,
        bounds.size.y};
    SDL_SetRenderDrawColor(renderer_, 92, 62, 40, 255);
    SDL_RenderFillRect(renderer_, &body);

    const SDL_FRect inset{
        body.x + 8.0F,
        body.y + 10.0F,
        body.w - 16.0F,
        body.h - 20.0F};
    SDL_SetRenderDrawColor(renderer_, 54, 39, 29, 255);
    SDL_RenderFillRect(renderer_, &inset);

    SDL_SetRenderDrawColor(renderer_, 132, 91, 54, 255);
    SDL_RenderLine(
        renderer_,
        body.x + body.w / 2.0F,
        inset.y,
        body.x + body.w / 2.0F,
        inset.y + inset.h);
    SDL_RenderLine(
        renderer_,
        inset.x,
        inset.y + inset.h / 2.0F,
        inset.x + inset.w,
        inset.y + inset.h / 2.0F);

    const SDL_FRect handle{
        body.x + body.w / 2.0F - 2.0F,
        body.y + body.h / 2.0F - 8.0F,
        4.0F,
        16.0F};
    SDL_SetRenderDrawColor(renderer_, 205, 174, 92, 255);
    SDL_RenderFillRect(renderer_, &handle);

    SDL_SetRenderDrawColor(
        renderer_,
        gameSession_.world().canInteractWithContainer() ? 225 : 45,
        gameSession_.world().canInteractWithContainer() ? 205 : 32,
        gameSession_.world().canInteractWithContainer() ? 115 : 25,
        255);
    SDL_RenderRect(renderer_, &body);

    if (gameSession_.world().canInteractWithContainer() &&
        !inventoryOverlayState_.isOpen())
    {
        uiTextRenderer_.render(
            renderer_,
            body.x - 12.0F,
            body.y - 20.0F,
            cabinet.isSearched()
                ? "F: OPEN CABINET"
                : "F: SEARCH CABINET");
    }

    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
}

void App::renderBallisticBlockers(bool terrainOnly, std::optional<Rect> worldView, bool useVisibilityField)
{
    if (gameSession_.developerLightingPreset())
    {
        for (const auto &blocker : gameSession_.world().ballisticBlockers())
        {
            const auto &rect = blocker.bounds;
            const SDL_FRect face{rect.position.x, rect.position.y, rect.size.x, rect.size.y};
            SDL_SetRenderDrawColor(renderer_, 114, 114, 105, 255);
            SDL_RenderFillRect(renderer_, &face);
            frontierSurfaceArt_.drawMaterialSample(renderer_, FrontierSurfaceArt::SampleMaterial::Paver, face);
        }
        return;
    }
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
    if (gameSession_.world().isAlphaRaidWorld() &&
        gameSession_.world().inOutdoorRaidSpace() &&
        gameSession_.profile().pendingRaid.has_value() &&
        gameSession_.profile().pendingRaid->spatialLayout.layoutVersion >= 3U)
    {
        const Rect bounds = worldView.value_or(Rect{raidWorldCameraOffset(),
            {static_cast<float>(kWindowWidth), static_cast<float>(kWindowHeight)}});
        const ContentRect visibleWorldBounds{bounds.position, bounds.size};
        const RaidOutdoorPresentationProjection &projection =
            gameSession_.world().outdoorPresentation(visibleWorldBounds);
        const auto visible = [&visibleWorldBounds](ContentRect bounds)
        {
            return bounds.position.x <
                    visibleWorldBounds.position.x + visibleWorldBounds.size.x &&
                bounds.position.x + bounds.size.x >
                    visibleWorldBounds.position.x &&
                bounds.position.y <
                    visibleWorldBounds.position.y + visibleWorldBounds.size.y &&
                bounds.position.y + bounds.size.y >
                    visibleWorldBounds.position.y;
        };
        if (!terrainOnly)
        {
            for (const RaidResourcePointSnapshot &resourcePoint :
                 projection.resourcePoints)
            {
                if (!visible(resourcePoint.bounds))
                    continue;
                if (useVisibilityField && !raidVisibilityV6_.visibleLandmarkFace(
                        {resourcePoint.bounds.position, resourcePoint.bounds.size})) continue;
                const SDL_FRect bounds{
                    resourcePoint.bounds.position.x,
                    resourcePoint.bounds.position.y,
                    resourcePoint.bounds.size.x,
                    resourcePoint.bounds.size.y};
                if (resourcePoint.kind == RaidResourcePointKind::HighValue)
                    SDL_SetRenderDrawColor(renderer_, 218, 178, 58, 52);
                else if (resourcePoint.kind ==
                         RaidResourcePointKind::LandmarkSpecific)
                    SDL_SetRenderDrawColor(renderer_, 86, 176, 190, 48);
                else
                    SDL_SetRenderDrawColor(renderer_, 92, 158, 102, 42);
                SDL_RenderFillRect(renderer_, &bounds);
                if (resourcePoint.kind == RaidResourcePointKind::HighValue)
                    SDL_SetRenderDrawColor(renderer_, 236, 198, 80, 220);
                else if (resourcePoint.kind ==
                         RaidResourcePointKind::LandmarkSpecific)
                    SDL_SetRenderDrawColor(renderer_, 118, 214, 224, 210);
                else
                    SDL_SetRenderDrawColor(renderer_, 126, 196, 132, 190);
                SDL_RenderRect(renderer_, &bounds);
                const std::string label = resourcePoint.displayName +
                    " | RISK TIER " + std::to_string(resourcePoint.riskTier);
                uiTextRenderer_.render(
                    renderer_, bounds.x + 4.0F, bounds.y + 4.0F,
                    label.c_str());
            }
        }
        const auto &pending = *gameSession_.profile().pendingRaid;
        const bool hospitalStreets = isHospitalHybridLayoutVersion(pending.spatialLayout.layoutVersion) &&
            pending.mapDefinitionId == kHospitalFloorplanMapId;
        if (hospitalStreets && hospitalFacadeLayout_ != pending.spatialLayout.layoutHash)
        {
            hospitalFacades_.clear();
            const auto &map = publishedContentRegistry().map(pending.mapDefinitionId);
            for (const auto &parcel : inspectHospitalParcels(map, pending.spatialLayout))
                for (const auto &part : parcel.parts)
                    hospitalFacades_.emplace(part.instanceId,
                        HospitalFacade{parcel.family, part.instanceId == parcel.parts.front().instanceId});
            hospitalFacadeLayout_ = pending.spatialLayout.layoutHash;
        }
        for (const RaidOutdoorPropSnapshot &prop : projection.props)
        {
            if (!visible(prop.bounds))
                continue;
            const SDL_FRect bounds{
                prop.bounds.position.x,
                prop.bounds.position.y,
                prop.bounds.size.x,
                prop.bounds.size.y};
            switch (prop.kind)
            {
            case RaidOutdoorPropKind::Factory:
                SDL_SetRenderDrawColor(renderer_, 62, 66, 62, 242);
                break;
            case RaidOutdoorPropKind::Warehouse:
                SDL_SetRenderDrawColor(renderer_, 69, 67, 57, 242);
                break;
            case RaidOutdoorPropKind::Container:
                SDL_SetRenderDrawColor(renderer_, 91, 72, 48, 235);
                break;
            case RaidOutdoorPropKind::EngineeringEquipment:
                SDL_SetRenderDrawColor(renderer_, 112, 89, 43, 235);
                break;
            case RaidOutdoorPropKind::Car:
                SDL_SetRenderDrawColor(renderer_, 69, 78, 73, 235);
                break;
            case RaidOutdoorPropKind::Truck:
                SDL_SetRenderDrawColor(renderer_, 79, 76, 61, 235);
                break;
            case RaidOutdoorPropKind::RoadBarrier:
                SDL_SetRenderDrawColor(renderer_, 119, 103, 70, 235);
                break;
            case RaidOutdoorPropKind::Debris:
                SDL_SetRenderDrawColor(renderer_, 97, 91, 75, 160);
                break;
            }
            SDL_RenderFillRect(renderer_, &bounds);
            if (prop.collidable)
            {
                SDL_SetRenderDrawColor(renderer_, 151, 134, 92, 230);
                SDL_RenderRect(renderer_, &bounds);
            }
            const auto facade = hospitalStreets ? hospitalFacades_.find(prop.instanceId) : hospitalFacades_.end();
            if (facade != hospitalFacades_.end())
            {
                if (facade->second.mainBuilding)
                {
                    // The coloured edge faces the parcel's street entrance after rotation.
                    SDL_FRect edge = bounds;
                    const float depth = std::min(12.0F, std::min(bounds.w, bounds.h) / 5.0F);
                    switch (prop.quarterTurns)
                    {
                    case 0: edge.h = depth; break;
                    case 1: edge.x += edge.w - depth; edge.w = depth; break;
                    case 2: edge.y += edge.h - depth; edge.h = depth; break;
                    default: edge.w = depth; break;
                    }
                    const char *name = nullptr;
                    switch (facade->second.family)
                    {
                    case HospitalParcelFamily::Shopfront:
                        SDL_SetRenderDrawColor(renderer_, 119, 151, 140, 245); name = "STREET SHOP"; break;
                    case HospitalParcelFamily::Courtyard:
                        SDL_SetRenderDrawColor(renderer_, 157, 125, 101, 245); name = "COURTYARD"; break;
                    case HospitalParcelFamily::ServiceShed:
                        SDL_SetRenderDrawColor(renderer_, 148, 144, 107, 245); name = "SERVICE SHED"; break;
                    }
                    SDL_RenderFillRect(renderer_, &edge);
                    if (!terrainOnly && name && (!useVisibilityField ||
                        raidVisibilityV6_.visibleLandmarkFace({prop.bounds.position, prop.bounds.size})))
                        uiTextRenderer_.render(renderer_, bounds.x + 15.0F, bounds.y + 15.0F, name);
                }
                continue;
            }
            if (!terrainOnly && (!useVisibilityField ||
                raidVisibilityV6_.visibleLandmarkFace({prop.bounds.position, prop.bounds.size})))
            {
                SDL_SetRenderDrawColor(renderer_, 226, 218, 176, 245);
                const auto structureSign = raidLandmarkStructureSign(prop,
                    gameSession_.profile().pendingRaid->spatialLayout.landmarks);
                uiTextRenderer_.render(
                    renderer_, bounds.x + 3.0F,
                    prop.collidable ? bounds.y + 3.0F : bounds.y - 14.0F,
                    structureSign.empty() ? raidOutdoorPropLabel(prop.kind) : structureSign.data());
            }
        }
        if (!terrainOnly)
        {
            const auto blockade = gameSession_.world().roadBlockade();
            if (blockade && blockade->visible && visible(blockade->bounds) &&
                (!useVisibilityField || raidVisibilityV6_.visibleLandmarkFace(
                    {blockade->bounds.position, blockade->bounds.size})) &&
                (blockade->phase == RaidRoadBlockadePhase::Warning ||
                 blockade->phase == RaidRoadBlockadePhase::Closed))
            {
                const auto &b = blockade->bounds;
                const SDL_FRect road{b.position.x, b.position.y, b.size.x, b.size.y};
                const bool closed = blockade->phase == RaidRoadBlockadePhase::Closed;
                // A closed blocker clips the observation mask at its face.
                // Draw a narrow outside band so that face remains visible.
                if (closed)
                {
                    const SDL_FRect outside{road.x - 4.0F, road.y - 4.0F,
                        road.w + 8.0F, road.h + 8.0F};
                    SDL_SetRenderDrawColor(renderer_, 250, 186, 115, 255);
                    SDL_RenderFillRect(renderer_, &outside);
                }
                SDL_SetRenderDrawColor(renderer_, 91, 48, 33, closed ? 245 : 48);
                SDL_RenderFillRect(renderer_, &road);
                SDL_SetRenderDrawColor(renderer_, 250, 186, 115, 255);
                SDL_RenderRect(renderer_, &road);
                if (closed)
                {
                    SDL_RenderLine(renderer_, road.x, road.y, road.x + road.w, road.y + road.h);
                    SDL_RenderLine(renderer_, road.x + road.w, road.y, road.x, road.y + road.h);
                }
            }
        }
        if (!terrainOnly)
        {
            SDL_SetRenderDrawColor(renderer_, 226, 218, 176, 245);
            for (const RaidOutdoorLabelProjection &label : projection.labels)
            {
                if (useVisibilityField && !raidVisibilityV6_.visiblePoint(label.position)) continue;
                if (label.position.x < visibleWorldBounds.position.x ||
                    label.position.y < visibleWorldBounds.position.y ||
                    label.position.x > visibleWorldBounds.position.x +
                        visibleWorldBounds.size.x ||
                    label.position.y > visibleWorldBounds.position.y +
                        visibleWorldBounds.size.y)
                    continue;
                uiTextRenderer_.render(
                    renderer_, label.position.x, label.position.y,
                    label.text.c_str());
            }
        }
        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
        return;
    }
    for (const BallisticBlocker &blocker :
         gameSession_.world().ballisticBlockers())
    {
        const SDL_FRect bounds{
            blocker.bounds.position.x,
            blocker.bounds.position.y,
            blocker.bounds.size.x,
            blocker.bounds.size.y};
        SDL_SetRenderDrawColor(renderer_, 44, 48, 43, 235);
        SDL_RenderFillRect(renderer_, &bounds);
        SDL_SetRenderDrawColor(renderer_, 126, 112, 82, 255);
        SDL_RenderRect(renderer_, &bounds);

        const SDL_FRect inset{
            bounds.x + 4.0F,
            bounds.y + 4.0F,
            std::max(0.0F, bounds.w - 8.0F),
            std::max(0.0F, bounds.h - 8.0F)};
        SDL_SetRenderDrawColor(renderer_, 71, 76, 67, 220);
        SDL_RenderRect(renderer_, &inset);
    }
    const auto &world = gameSession_.world();
    if (const auto door = world.freightBreachDoorBounds())
    {
        const auto &player = world.player();
        const float playerX = player.position().x + player.size() * 0.5F;
        const bool west = playerX <= door->position.x + door->size.x * 0.5F;
        const float edgeX = west ? door->position.x - 4.0F
                                 : door->position.x + door->size.x;
        const Rect face{{edgeX, door->position.y}, {4.0F, door->size.y}};
        if (useVisibilityField ? raidVisibilityV6_.visibleLandmarkFace(face) : world.raidBoundsObservable(face))
        {
            const SDL_FRect strip{face.position.x, face.position.y, face.size.x, face.size.y};
            SDL_SetRenderDrawColor(renderer_, 191, 155, 90, 235);
            SDL_RenderFillRect(renderer_, &strip);
        }
    }
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
}

void App::renderAlphaRaidLoot(bool visibilityPass)
{
    const auto &world = gameSession_.world();
    const auto &profile = gameSession_.profile();
    const auto &content = publishedContentRegistry();
    if (!visibilityPass) {
        if (profile.pendingRaid) renderRaidCredentialDocuments();
        if (useRaidVisibilityV6()) return;
    }
    renderEmptyPlayerCorpses(visibilityPass);
    if (visibilityPass || profile.pendingRaid || gameSession_.developerLightingPreset() == DeveloperLightingPreset::HybridFireMelee)
        renderRaidVolatileBarrels(visibilityPass);

    const auto draw = [&](Rect bounds, const UiRaidVisibilityV6::ItemPainter &paint) {
        if (visibilityPass) return raidVisibilityV6_.drawItem(renderer_,bounds,paint);
        if (!world.raidBoundsObservable(bounds)) return false;
        paint({bounds.position.x,bounds.position.y,bounds.size.x,bounds.size.y});
        return true;
    };
    const auto footprint = [](Vec2 center, Vec2 size) {
        return Rect{{center.x-size.x*0.5F,center.y-size.y*0.5F},size};
    };
    const auto mark = [&](Rect body, bool full) {
        if (!full) return;
        const Vec2 at{body.position.x+body.size.x*.5F,body.position.y+body.size.y+8.F};
        if (visibilityPass ? raidVisibilityV6_.exposure(at).coverage > 0.F :
            world.raidBoundsObservable({at,{1,1}}))
            ui_raid_search::drawGroundMark(renderer_,{at.x,at.y});
    };
    const auto rectangle = [&](const SDL_FRect &body, SDL_Color fill, SDL_Color edge) {
        SDL_SetRenderDrawColor(renderer_,fill.r,fill.g,fill.b,fill.a);
        SDL_RenderFillRect(renderer_,&body);
        SDL_SetRenderDrawColor(renderer_,edge.r,edge.g,edge.b,edge.a);
        SDL_RenderRect(renderer_,&body);
    };
    const auto box = [&](const SDL_FRect &body, bool locked) {
        rectangle(body,{86,76,52,255},{224,195,123,255});
        SDL_RenderLine(renderer_,body.x,body.y+body.h/3,body.x+body.w,body.y+body.h/3);
        if (locked) {
            const SDL_FRect latch{body.x+body.w*0.42F,body.y+body.h*0.28F,body.w*0.16F,body.h*0.22F};
            SDL_RenderFillRect(renderer_,&latch);
        }
    };
    if (visibilityPass && gameSession_.developerLightingPreset()) {
        const auto marker = footprint(kDeveloperVisibilityProbe,{64,44});
        static_cast<void>(draw(marker,[&](const SDL_FRect &body) { box(body,true); }));
    }
    if (!profile.pendingRaid) return;

    const auto *clueCache = gameSession_.fieldClueCacheLoot();
    if (clueCache) renderFieldClueCache(*clueCache,visibilityPass);
    const auto recovery = gameSession_.raidSelfRecoveryProjection();
    if (recovery && !recovery->opened && world.inOutdoorRaidSpace()) {
        const auto bounds = footprint(recovery->cachePosition,{76,60});
        if (draw(bounds,[&](const SDL_FRect &body) {
            SDL_BlendMode blend{};
            SDL_GetRenderDrawBlendMode(renderer_,&blend);
            SDL_SetRenderDrawBlendMode(renderer_,SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(renderer_,196,132,72,recovery->interactionInRange ? 76 : 38);
            SDL_RenderFillRect(renderer_,&body);
            const SDL_FRect cache{body.x+8,body.y+8,60,44};
            rectangle(cache,{72,58,44,245},{232,Uint8(recovery->interactionInRange ? 206 : 166),116,255});
            SDL_RenderLine(renderer_,cache.x+8,cache.y+12,cache.x+52,cache.y+12);
            SDL_SetRenderDrawBlendMode(renderer_,blend);
        })) {
            const Vec2 p{bounds.position.x+8,bounds.position.y+8};
            renderWorldLabel(p.x,p.y-22,recovery->interactionInRange ? "LOST CACHE | HOLD F" : "LOST CACHE");
            if (recovery->interactionProgress > 0.0F) {
                const SDL_FRect track{p.x,p.y+49,60,6};
                const SDL_FRect bar{track.x,track.y,track.w*recovery->interactionProgress,track.h};
                SDL_SetRenderDrawColor(renderer_,40,34,28,220);
                SDL_RenderFillRect(renderer_,&track);
                SDL_SetRenderDrawColor(renderer_,236,190,92,255);
                SDL_RenderFillRect(renderer_,&bar);
            }
        }
    }

    const auto *pursuit = lostWeaponPursuit(profile);
    const auto &space = world.activeRaidSpaceId();
    const auto corpseBody = [&](const SDL_FRect &body,SDL_Color accent) {
        rectangle(body,{86,63,58,255},accent);
        SDL_RenderLine(renderer_,body.x+12,body.y+10,body.x+body.w-12,body.y+10);
    };
    for (const auto &[id,asset] : profile.assets.records()) {
        if (const auto *scene = std::get_if<RaidSceneContainerAssetLocation>(&asset.location);
            scene && scene->spaceId == space) {
            if (pursuit && pursuit->corpseAssetId == id) {
                if (!pursuit->deathPosition || !world.lostWeaponCorpseObservable()) continue;
                const auto body = footprint(*pursuit->deathPosition,{52,20});
                const bool full = draw(body,[&](const SDL_FRect &r) { corpseBody(r,{244,230,180,255}); });
                mark(body,full);
                continue;
            }
            if (const auto current = raidline::frontier::box(gameSession_, id))
            {
                // Keep exposure at the original center. A symmetric mask has room
                // for the raised lid, including on the partial-exposure target.
                const auto sample = footprint(scene->position, {64, 80});
                const auto paintBox = [&](const SDL_FRect &r) {
                    const SDL_FRect cell{r.x, r.y, r.w, r.h * .8F};
                    const auto &player=world.player();
                    const auto size=player.size();
                    const Vec2 eye{player.position().x+size*.5F,player.position().y+size*.5F};
                    TownReveal pose;
                    if (visibilityPass && playerWeaponLayer_.valid() &&
                        std::abs(eye.x-scene->position.x)<84.F && std::abs(eye.y-scene->position.y)<96.F) {
                        auto currentPose=playerWeaponDraw_;
                        if (!currentPose.count) {
                            AuthoredWeaponPoseFrame idle;
                            idle.motion=player.motionFrame();
                            currentPose=playerWeaponLayer_.compose(idle);
                        }
                        playerWeaponLayer_.revealPose(renderer_,playerAvatarBounds(player.position(),{size,size}),currentPose,pose);
                    }
                    if (!searchBoxArt_.draw(renderer_,current->kind,current->lidOpen(),cell,scene->position,eye,pose))
                        box({r.x + 8, r.y + 22, 48, 36},
                            current->state == raidline::frontier::SearchState::Locked);
                };
                if (visibilityPass)
                    mark(current->bounds, raidVisibilityV6_.drawItem(renderer_, sample, paintBox));
                else if (world.raidBoundsObservable(current->bounds))
                {
                    paintBox({sample.position.x, sample.position.y, sample.size.x, sample.size.y});
                    mark(current->bounds, true);
                }
                continue;
            }
            const bool locked = raidSceneContainerLocked(profile,id);
            const auto bounds = footprint(scene->position,{48,36});
            const bool full = draw(bounds,[&](const SDL_FRect &body) { box(body,locked); });
            mark(bounds,full);
            continue;
        }
        if (const auto *corpse = std::get_if<RaidCorpseContainerAssetLocation>(&asset.location);
            corpse && corpse->deathPosition && corpse->spaceId == space) {
            const auto body = footprint(*corpse->deathPosition,{52,20});
            const auto paint=[&](const SDL_FRect &r) { corpseBody(r,{191,164,150,255}); };
            const bool full=visibilityPass ? raidVisibilityV6_.drawRemains(renderer_,"loot/"+std::to_string(id),body,paint)
                                           : draw(body,paint);
            mark(body,full);
            continue;
        }
        if (const auto *drop = std::get_if<RaidDroppedBatteryLocation>(&asset.location);
            drop && drop->spaceId == space) {
            const auto body = footprint(drop->position,{20,14});
            if (draw(body,[&](const SDL_FRect &r) { rectangle(r,{160,154,86,255},{230,224,168,255}); }))
                renderWorldLabel(body.position.x-12,body.position.y-24,
                    world.raidBoundsObservable(body) ? "USED BATTERY | F" : "USED BATTERY");
        }
    }

    for (const auto id : gameSession_.droppedRaidBackpackIds()) {
        const auto *asset = profile.assets.find(id);
        const auto *drop = asset ? std::get_if<RaidDroppedBackpackLocation>(&asset->location) : nullptr;
        if (!drop || drop->spaceId != space || drop->raidId != profile.pendingRaid->raidId ||
            !profile.pendingRaid->backpackRecoveryEnabled ||
            (!visibilityPass && !gameSession_.observableRaidBackpackPosition(id))) continue;
        const Rect body = raidBackpackGroundBounds(drop->position);
        if (draw(body,[&](const SDL_FRect &r) {
            rectangle(r,{78,98,78,255},{205,224,187,255});
            SDL_RenderLine(renderer_,r.x+3,r.y+9,r.x+r.w-3,r.y+9);
            SDL_RenderLine(renderer_,r.x+r.w*0.5F,r.y+9,r.x+r.w*0.5F,r.y+13);
        })) renderWorldLabel(body.position.x,body.position.y-20,
            gameSession_.observableRaidBackpackPosition(id) ? "BACKPACK | E" : "BACKPACK");
    }
    for (const auto id : gameSession_.droppedRaidMagazineIds()) {
        const auto *asset = profile.assets.find(id);
        const auto *drop = asset ? std::get_if<RaidDroppedMagazineLocation>(&asset->location) : nullptr;
        if (!drop || drop->spaceId != space || drop->raidId != profile.pendingRaid->raidId) continue;
        const auto icon=catalogWorldIcons_.find(asset->definitionId);
        const auto native=nativeGroundArt(content.item(asset->definitionId),nullptr,
            icon!=catalogWorldIcons_.end() ? &icon->second : nullptr);
        const auto body = footprint(drop->position,native.texture ? native.size(asset->orientation) : Vec2{10,20});
        if (draw(body,[&](const SDL_FRect &r) {
                if (!native.draw(renderer_,r,asset->orientation))
                    rectangle(r,{102,115,106,255},{208,222,204,255});
            }))
            renderWorldLabel(body.position.x-16,body.position.y-22,
                world.raidBoundsObservable(body) ? "MAGAZINE | F" : "MAGAZINE");
    }
    for (const auto &loot : profile.pendingRaid->loot) {
        if ((clueCache && loot.assetId == clueCache->assetId) || loot.spaceId != space ||
            (loot.requiresHighRisk && world.raidSession().phase() != RaidPhase::HighRisk)) continue;
        const auto *asset = profile.assets.find(loot.assetId);
        const auto *ground = asset ? std::get_if<RaidGroundAssetLocation>(&asset->location) : nullptr;
        if (!ground || ground->raidId != profile.pendingRaid->raidId) continue;
        const auto &definition = content.item(asset->definitionId);
        const auto* assembly = definition.weaponUse
            ? gunsmithArt_.sprite(renderer_,profile,content,asset->instanceId) : nullptr;
        const auto worldIcon=catalogWorldIcons_.find(asset->definitionId);
        const auto native=nativeGroundArt(definition,assembly,
            worldIcon!=catalogWorldIcons_.end() ? &worldIcon->second : nullptr);
        const auto body = footprint(loot.position,native.texture ? native.size(asset->orientation) :
            definition.worldRenderSize);
        const auto paint = [&](const SDL_FRect &destination) {
            if (native.draw(renderer_,destination,asset->orientation)) return;
            if (definition.definitionId == kFreightCrateKeyId) {
                const float middle = destination.y+destination.h*0.5F;
                const SDL_FRect bow{destination.x+3,middle-4,8,8};
                const float bit = destination.x+destination.w-3;
                SDL_SetRenderDrawColor(renderer_,238,214,132,255);
                SDL_RenderRect(renderer_,&bow);
                SDL_RenderLine(renderer_,bow.x+bow.w,middle,bit,middle);
                SDL_RenderLine(renderer_,bit,middle,bit,middle+4);
                SDL_RenderLine(renderer_,bit-4,middle,bit-4,middle+3);
                return;
            }
            const Texture *icon = nullptr;
            if (assembly) icon = &assembly->texture;
            else if (const auto legacy = legacyItemId(asset->definitionId))
                icon = &worldItemTextures_[static_cast<std::size_t>(*legacy)];
            else if (const auto it = catalogWorldIcons_.find(asset->definitionId); it != catalogWorldIcons_.end())
                icon = &it->second;
            bool rendered = false;
            if (icon && icon->valid()) {
                if (definition.weaponUse || definition.weaponComponent) {
                    const auto src = assembly ? assembly->content : icon->contentBounds();
                    const auto fit = fitInventoryTexture(src.w,src.h,
                        {destination.x,destination.y,destination.w,destination.h},ItemOrientation::Degrees0,1.0F);
                    const SDL_FRect dst{fit.x,fit.y,fit.width,fit.height};
                    rendered = SDL_RenderTexture(renderer_,icon->get(),&src,&dst);
                } else {
                    rendered = SDL_RenderTexture(renderer_,icon->get(),nullptr,&destination);
                }
            }
            if (!rendered) rectangle(destination,{176,142,76,255},{238,214,132,255});
        };
        if (!draw(body,paint)) continue;
        const bool key = definition.definitionId == kFreightCrateKeyId;
        if (key || (loot.requiresHighRisk && asset->definitionId == kBlockadeSalvageItemId &&
            profile.pendingRaid->highRiskCrisis && profile.pendingRaid->highRiskCrisis->roadBlockade))
            renderWorldLabel(body.position.x,body.position.y-20,definition.displayName);
        if (!key)
            renderItemQuantityBadge(renderer_,{body.position.x,body.position.y,body.size.x,body.size.y},asset->quantity);
    }
}

void App::renderRaidSpacePortal(bool useVisibilityField)
{
    for (const RaidSpacePortalProjection &portal :
         gameSession_.world().visibleRaidSpacePortals())
    {
        if (useVisibilityField && !raidVisibilityV6_.visibleLandmarkFace(
                {portal.bounds.position, portal.bounds.size})) continue;
        const SDL_FRect bounds{
            portal.bounds.position.x,
            portal.bounds.position.y,
            portal.bounds.size.x,
            portal.bounds.size.y};
        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(
            renderer_, 50, portal.interactionInRange ? 116 : 82, 105,
            portal.interactionInRange ? 118 : 70);
        SDL_RenderFillRect(renderer_, &bounds);
        SDL_SetRenderDrawColor(
            renderer_, 112, portal.interactionInRange ? 230 : 162, 192, 255);
        SDL_RenderRect(renderer_, &bounds);
        const SDL_FRect inset{
            bounds.x + 5.0F,
            bounds.y + 5.0F,
            std::max(0.0F, bounds.w - 10.0F),
            std::max(0.0F, bounds.h - 10.0F)};
        SDL_RenderRect(renderer_, &inset);
        const Vec2 at{bounds.x+bounds.w*.5F,bounds.y+bounds.h+8.F};
        if (useVisibilityField ? raidVisibilityV6_.exposure(at).coverage > 0.F :
            gameSession_.world().raidBoundsObservable({at,{1,1}}))
            ui_raid_search::drawGroundMark(renderer_,{at.x,at.y});
        const std::string label = portal.returnsOutside
            ? "OUTDOOR | F EXIT"
            : fmt::format("{} | F ENTER", portal.displayName);
        renderWorldLabel(bounds.x + 8.0F, bounds.y + 8.0F, label.c_str());
    }
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
}
