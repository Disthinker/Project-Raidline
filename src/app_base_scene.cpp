#include "app.h"
#include "ui_native_gun.h"
#include "ui_town_actor_visibility.h"
#include "vfx_town_survival.h"
#include "town_survival_art.h"
#include "ui_raid_search.h"
#include "home_town_supply.h"
#include "ui_weapon_flashlight.h"
#include "home_town_rooms.h"
#include "home_town_spatial.h"
#include "base_ground_domain.h"
#include <array>
#include "app_view_support.h"
#include "ui_field_canvas.h"
#include "ui_pixel_font.h"
#include "authored_player_sprite.h"
#include "ui_raid_illumination.h"
#include "ui_weapon_optic_view.h"
#include "base_siege_warning_layout.h"
#include "content_registry.h"
#include "developer_range_panel.h"
#include "base_facility_management.h"
#include "base_morale_domain.h"
#include "loadout_progression.h"
#include "profile_container_presentation.h"
#include "raid_tactical_map_presentation.h"
#include <fmt/core.h>
#include <algorithm>
#include <cmath>
#include <array>
#include <string>

using namespace raidline::view;

namespace {
const char *baseOperationalTierName(BaseOperationalTier tier) noexcept
{
    switch (tier)
    {
    case BaseOperationalTier::Critical:
        return "CRITICAL";
    case BaseOperationalTier::Strained:
        return "STRAINED";
    case BaseOperationalTier::Stable:
        return "STABLE";
    case BaseOperationalTier::Supported:
        return "SUPPORTED";
    }
    return "UNKNOWN";
}

SDL_Color baseFacilityWorldServiceColor(
    BaseFacilityWorldServiceStatus status) noexcept
{
    switch (status)
    {
    case BaseFacilityWorldServiceStatus::Ready:
        return SDL_Color{126, 224, 174, 255};
    case BaseFacilityWorldServiceStatus::Working:
        return SDL_Color{232, 180, 84, 255};
    case BaseFacilityWorldServiceStatus::OutputReady:
        return SDL_Color{108, 210, 240, 255};
    case BaseFacilityWorldServiceStatus::NeedsStaff:
        return SDL_Color{238, 130, 72, 255};
    case BaseFacilityWorldServiceStatus::Blocked:
        return SDL_Color{226, 84, 78, 255};
    }
    return SDL_Color{174, 188, 180, 255};
}
} // namespace


void App::renderBaseOutdoorGeometry(Rect visible, bool terrainOnly)
{
    const BaseWorld &world = gameFlow_.baseWorld();
    const Vec2 worldSize = world.worldSize();
    SDL_SetRenderDrawColor(renderer_, 45, 49, 36, 255);
    const SDL_FRect worldGround{0.0F, 0.0F, worldSize.x, worldSize.y};
    SDL_RenderFillRect(renderer_, &worldGround);

    const HomeRegionLayout &layout = world.layout();
    const HomeRegionPresentationProjection &projection =
        world.outdoorPresentation({visible.position, visible.size});
    const float cellWidth = worldSize.x / static_cast<float>(layout.columns);
    const float cellHeight = worldSize.y / static_cast<float>(layout.rows);
    for (const RaidTerrainSpan &span : projection.terrainSpans)
    {
        switch (span.kind)
        {
        case RaidTerrainKind::Grass:
            SDL_SetRenderDrawColor(renderer_, 54, 66, 42, 255); break;
        case RaidTerrainKind::Concrete:
            SDL_SetRenderDrawColor(renderer_, 76, 75, 68, 255); break;
        case RaidTerrainKind::Dirt:
            SDL_SetRenderDrawColor(renderer_, 84, 69, 49, 255); break;
        case RaidTerrainKind::Asphalt:
            SDL_SetRenderDrawColor(renderer_, 50, 52, 50, 255); break;
        case RaidTerrainKind::Puddle:
            SDL_SetRenderDrawColor(renderer_, 48, 70, 76, 255); break;
        }
        const SDL_FRect bounds{
            span.firstColumn * cellWidth, span.row * cellHeight,
            span.length * cellWidth + 0.5F, cellHeight + 0.5F};
        SDL_RenderFillRect(renderer_, &bounds);
    }
    if (layout.layoutVersion == kFixedHomeTownLayout)
    {
        const ContentRect ground{{0,0},worldSize};
        const ContentRect view{visible.position,visible.size};
        frontierSurfaceArt_.draw(renderer_,layout.fixedTownArt,ground,view,
            static_cast<int>(layout.columns),static_cast<int>(layout.rows),0);
        frontierRoadArt_.draw(renderer_,layout.fixedTownArt,ground,view,&frontierSurfaceArt_);
    }
    else for (const RaidOutdoorRoadCell &road : projection.roadCells)
    {
        if (road.kind == RaidOutdoorRoadKind::Primary)
            SDL_SetRenderDrawColor(renderer_, 91, 91, 83, 255);
        else if (road.kind == RaidOutdoorRoadKind::Secondary)
            SDL_SetRenderDrawColor(renderer_, 76, 78, 72, 255);
        else
            SDL_SetRenderDrawColor(renderer_, 66, 69, 62, 255);
        const SDL_FRect bounds{road.column * cellWidth,
                               road.row * cellHeight,
                               cellWidth + 0.5F, cellHeight + 0.5F};
        SDL_RenderFillRect(renderer_, &bounds);
    }

    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
    const ContentRect &baseParcel = world.baseParcel();
    const SDL_FRect transition{
        baseParcel.position.x - kHomePerimeterTransitionWidth,
        baseParcel.position.y - kHomePerimeterTransitionWidth,
        baseParcel.size.x + kHomePerimeterTransitionWidth * 2.0F,
        baseParcel.size.y + kHomePerimeterTransitionWidth * 2.0F};
    SDL_SetRenderDrawColor(renderer_, 188, 174, 92, 82);
    SDL_RenderRect(renderer_, &transition);
    const SDL_FRect parcel{baseParcel.position.x, baseParcel.position.y,
                           baseParcel.size.x, baseParcel.size.y};
    SDL_SetRenderDrawColor(renderer_, 30, 56, 50, 120);
    SDL_RenderFillRect(renderer_, &parcel);
    SDL_SetRenderDrawColor(renderer_, 126, 196, 166, 240);
    SDL_RenderRect(renderer_, &parcel);

    if (world.hasFoundingPlots())
        for (const auto &plot : homePlotDefinitions(world.layout().layoutVersion))
        {
            const SDL_FRect bounds{plot.bounds.position.x,plot.bounds.position.y,plot.bounds.size.x,plot.bounds.size.y};
            SDL_SetRenderDrawColor(renderer_, 165,180,120,180);
            SDL_RenderRect(renderer_, &bounds);
            const SDL_FRect core{plot.corePosition.x-20,plot.corePosition.y-20,40,40};
            SDL_RenderFillRect(renderer_, &core);
        }

    for (const RaidOutdoorPropSnapshot &prop : projection.props)
    {
        // The fixed town paints its patrol car with the station art. Keep
        // the original prop for collision, observation and the tactical map.
        if (layout.layoutVersion==kFixedHomeTownLayout && isStationPatrolCar(prop) &&
            survivalArt_) continue;
        const SDL_FRect bounds{prop.bounds.position.x, prop.bounds.position.y,
                               prop.bounds.size.x, prop.bounds.size.y};
        switch (prop.kind)
        {
        case RaidOutdoorPropKind::Factory:
            SDL_SetRenderDrawColor(renderer_, 62, 66, 62, 242); break;
        case RaidOutdoorPropKind::Warehouse:
            SDL_SetRenderDrawColor(renderer_, 69, 67, 57, 242); break;
        case RaidOutdoorPropKind::Container:
            SDL_SetRenderDrawColor(renderer_, 91, 72, 48, 235); break;
        case RaidOutdoorPropKind::EngineeringEquipment:
            SDL_SetRenderDrawColor(renderer_, 112, 89, 43, 235); break;
        case RaidOutdoorPropKind::Car:
            SDL_SetRenderDrawColor(renderer_, 69, 78, 73, 235); break;
        case RaidOutdoorPropKind::Truck:
            SDL_SetRenderDrawColor(renderer_, 79, 76, 61, 235); break;
        case RaidOutdoorPropKind::RoadBarrier:
            SDL_SetRenderDrawColor(renderer_, 119, 103, 70, 235); break;
        case RaidOutdoorPropKind::Debris:
            SDL_SetRenderDrawColor(renderer_, 97, 91, 75, 160); break;
        }
        SDL_RenderFillRect(renderer_, &bounds);
        if (prop.collidable)
        {
            SDL_SetRenderDrawColor(renderer_, 151, 134, 92, 230);
            SDL_RenderRect(renderer_, &bounds);
        }
    }
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);

    for (const BaseFacility &facility : world.facilities())
    {
        if (!facility.active)
            continue;
        const BaseFacilityAccessGeometry access =
            baseFacilityAccessGeometry(facility);
        const SDL_FRect bounds{
            facility.bounds.position.x,
            facility.bounds.position.y,
            facility.bounds.size.x,
            facility.bounds.size.y};
        if (baseConstructionPanelOpen_)
        {
            const SDL_FRect workZone{
                access.workZone.position.x,
                access.workZone.position.y,
                access.workZone.size.x,
                access.workZone.size.y};
            SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(renderer_, 84, 188, 142, 42);
            SDL_RenderFillRect(renderer_, &workZone);
            SDL_SetRenderDrawColor(renderer_, 112, 224, 174, 170);
            SDL_RenderRect(renderer_, &workZone);
            SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
        }
        switch (facility.kind)
        {
        case BaseFacilityKind::Storage:
            SDL_SetRenderDrawColor(renderer_, 48, 78, 96, 255);
            break;
        case BaseFacilityKind::Supply:
            SDL_SetRenderDrawColor(renderer_, 78, 76, 48, 255);
            break;
        case BaseFacilityKind::Allocation:
            SDL_SetRenderDrawColor(renderer_, 42, 82, 68, 255);
            break;
        case BaseFacilityKind::Medical:
            SDL_SetRenderDrawColor(renderer_, 54, 72, 74, 255);
            break;
        case BaseFacilityKind::Dormitory:
            SDL_SetRenderDrawColor(renderer_, 66, 64, 78, 255);
            break;
        case BaseFacilityKind::KitchenWater:
            SDL_SetRenderDrawColor(renderer_, 50, 82, 88, 255);
            break;
        case BaseFacilityKind::Workshop:
            SDL_SetRenderDrawColor(renderer_, 80, 66, 44, 255);
            break;
        case BaseFacilityKind::Generator:
            SDL_SetRenderDrawColor(renderer_, 74, 78, 52, 255);
            break;
        case BaseFacilityKind::RaidGate:
            SDL_SetRenderDrawColor(renderer_, 76, 48, 48, 255);
            break;
        }
        SDL_RenderFillRect(renderer_, &bounds);
        SDL_SetRenderDrawColor(renderer_, 174, 188, 180, 255);
        SDL_RenderRect(renderer_, &bounds);
        if (terrainOnly)
            continue;
        if (baseConstructionPanelOpen_ &&
            selectedBaseFixedFacility_ == facility.kind)
        {
            SDL_SetRenderDrawColor(renderer_, 126, 244, 178, 255);
            const SDL_FRect halo{
                bounds.x - 5.0F, bounds.y - 5.0F,
                bounds.w + 10.0F, bounds.h + 10.0F};
            SDL_RenderRect(renderer_, &halo);
            const SDL_FRect outer{
                halo.x - 3.0F, halo.y - 3.0F,
                halo.w + 6.0F, halo.h + 6.0F};
            SDL_RenderRect(renderer_, &outer);
        }
        if (baseConstructionPanelOpen_ &&
            hasBaseOperationNotice(facility.kind))
        {
            const float pulse = 0.5F + 0.5F * std::sin(
                baseOperationNoticePulseSeconds_ * 5.0F);
            SDL_SetRenderDrawColor(
                renderer_, 246, 190, 72,
                static_cast<Uint8>(150.0F + 105.0F * pulse));
            const SDL_FRect noticeHalo{
                bounds.x - 10.0F, bounds.y - 10.0F,
                bounds.w + 20.0F, bounds.h + 20.0F};
            SDL_RenderRect(renderer_, &noticeHalo);
        }

    }
    if (layout.layoutVersion == kFixedHomeTownLayout)
        renderHomeTownStreetDetails(visible);
}

void App::renderBaseWorldScene(Rect visible, bool terrainOnly, bool drawAvatar)
{
    const BaseWorld &world = gameFlow_.baseWorld();
    if (const auto *room = world.townRoom())
        renderHomeTownInterior(*room);
    else
        renderBaseOutdoorGeometry(visible, terrainOnly);

    const auto &observation = world.observation();
    const bool walkingView = !baseConstructionPanelOpen_ && !basePlacementState_ && !baseFixedFacilityPlacementState_;
    const auto &geometry=world.playerEffectsGeometry();
    const float brightness = uiTerrainAmbient(observation.environment);
    if (walkingView) {
        const auto field = playerVisibilityField(observation.observer, world.weaponAimWorldPosition(),
            world.playerFacingDirection(), brightness, world.weaponLightReach(), geometry.allBlockerBounds());
        raidVisibilityV6_.prepare(field, geometry, observation.smoke, brightness, visible,
                                  observation.geometryRevision, observation.spaceId.value(), world.townRoom(),
                                  observation.illumination);
        if (const auto *inside=world.townRoom()) {
            if (inside->id=="food")
                townSupplyArt_.receivers(raidVisibilityV6_,gameSession_.profile().homeFounding.town.supply,observation.observer);
            else if (survivalArt_) survivalArt_->receivers(raidVisibilityV6_,inside->id);
        }
    }
    fieldPixelEffects_.drawGround(renderer_,observation.observer,[&](Vec2 p) {
        if (p.x<visible.position.x || p.x>=visible.position.x+visible.size.x ||
            p.y<visible.position.y || p.y>=visible.position.y+visible.size.y) return false;
        return walkingView ? raidVisibilityV6_.visiblePoint(p) : world.boundsObservable({p,{1,1}});
    },geometry);
    drawUiTerrainAmbient(renderer_, visible, brightness);
    if (world.weaponLightReach() > 0)
        weaponFlashlight_.draw(renderer_, observation.observer, world.weaponAimWorldPosition(),
            world.playerFacingDirection(), world.weaponLightReach(), world.weaponLightWalls());
    drawUiThrownIllumination(renderer_, world.thrownIlluminationBackgroundObservations(), visible,
                             world.thrownIlluminationGlareSeconds(), flareLightPower());
    renderFireLighting(visible, brightness, true, walkingView ? &raidVisibilityV6_ : nullptr);
    if (walkingView) {
        renderMuzzleLighting(brightness, world.weaponLightWalls(), &raidVisibilityV6_);
        raidVisibilityV6_.drawVeil(renderer_);
    }
    else if (!terrainOnly)
        renderBaseLandmarks(visible, false);
    // Keep the interaction/map candidate list strict. Rendering needs all
    // items in this space, including those visible beyond short furniture.
    const auto *room=world.townRoom();
    const auto groundItems=walkingView && room && furnishedTownRoom(room->id)
        ? projectBaseGroundAssets(gameSession_.profile(),
            RegionalBaseSiteDefinitionId{world.siteDefinitionId()},room->id)
        : gameFlow_.baseGroundAssets();
    for (const BaseGroundAssetProjection &ground : groundItems)
    {
        if (ground.position.x < visible.position.x - 96.0F ||
            ground.position.y < visible.position.y - 96.0F ||
            ground.position.x > visible.position.x + visible.size.x + 96.0F ||
            ground.position.y > visible.position.y + visible.size.y + 96.0F)
        {
            continue;
        }
        const AssetRecord *asset = gameSession_.profile().assets.find(
            ground.assetId);
        if (asset == nullptr)
            continue;
        const ItemDefinition &definition =
            publishedContentRegistry().item(asset->definitionId);
        const InventoryFootprint footprint = inventoryFootprint(
            definition, asset->orientation);
        constexpr float cellSize{22.0F};
        const auto &id=asset->definitionId.value();
        const bool provision=survivalArt_ && (id=="item.loot.canned_meal" || id=="item.loot.sealed_water");
        const auto worldIcon=catalogWorldIcons_.find(asset->definitionId);
        const auto* assembly=definition.weaponUse ? gunsmithArt_.sprite(renderer_,gameSession_.profile(),
            publishedContentRegistry(),asset->instanceId) : nullptr;
        const auto native=nativeGroundArt(definition,assembly,
            worldIcon!=catalogWorldIcons_.end() ? &worldIcon->second : nullptr);
        const bool looseSupply=worldIcon!=catalogWorldIcons_.end() && definition.category==ItemCategory::Loot;
        const Vec2 drawSize = native.texture ? native.size(asset->orientation) :
            provision ? Vec2{32,32} : (definition.basePlacement.has_value() || looseSupply)
            ? orientedSize(definition.worldRenderSize, asset->orientation)
            : Vec2{
                  static_cast<float>(footprint.width) * cellSize,
                  static_cast<float>(footprint.height) * cellSize};
        const SDL_FRect bounds{
            ground.position.x - drawSize.x * 0.5F,
            ground.position.y - drawSize.y * 0.5F,
            drawSize.x,
            drawSize.y};
        const auto drawLoose=[&](SDL_FRect area) {
            if (native.draw(renderer_,area,asset->orientation)) return;
            if (provision && survivalArt_->item(renderer_,id,area)) return;
            if (looseSupply) {
                auto *tex=worldIcon->second.get();
                SDL_SetTextureScaleMode(tex,SDL_SCALEMODE_NEAREST);
                if (static_cast<int>(asset->orientation)%2) {
                    const auto delta=(area.w-area.h)/2.f;
                    area.x+=delta;
                    area.y-=delta;
                    std::swap(area.w,area.h);
                }
                SDL_RenderTextureRotated(renderer_,tex,nullptr,&area,
                    90.0*static_cast<int>(asset->orientation),nullptr,SDL_FLIP_NONE);
                return;
            }
            renderProfileAsset(*asset,area,cellSize,255,false,false);
        };
        if (walkingView && !definition.basePlacement) {
            const Rect footprint{{bounds.x - 5, bounds.y - 5}, {bounds.w + 10, bounds.h + 10}};
            static_cast<void>(raidVisibilityV6_.drawItem(renderer_, footprint, [&](const SDL_FRect &area) {
                SDL_SetRenderDrawColor(renderer_, 86, 166, 190, 80);
                SDL_RenderFillRect(renderer_, &area);
                const float sx = area.w / footprint.size.x, sy = area.h / footprint.size.y;
                const SDL_FRect item{area.x + 5*sx, area.y + 5*sy, bounds.w*sx, bounds.h*sy};
                drawLoose(item);
            }));
            continue;
        }
        if (walkingView && !raidVisibilityV6_.visibleLandmarkFace(
                {{bounds.x, bounds.y}, {bounds.w, bounds.h}})) continue;
        SDL_SetRenderDrawColor(renderer_, 86, 166, 190, 80);
        const SDL_FRect halo{
            bounds.x - 5.0F, bounds.y - 5.0F,
            bounds.w + 10.0F, bounds.h + 10.0F};
        SDL_RenderFillRect(renderer_, &halo);
        if (baseConstructionPanelOpen_ &&
            selectedBasePlacedAssetId_ == ground.assetId)
        {
            SDL_SetRenderDrawColor(renderer_, 126, 244, 178, 255);
            SDL_RenderRect(renderer_, &halo);
            const SDL_FRect outer{
                halo.x - 3.0F, halo.y - 3.0F,
                halo.w + 6.0F, halo.h + 6.0F};
            SDL_RenderRect(renderer_, &outer);
        }
        drawLoose(bounds);
    }

    if (walkingView && world.layout().layoutVersion==kFixedHomeTownLayout &&
        world.siteDefinitionId()==kFoundingRegion.value()) {
        const auto *room=world.townRoom();
        if (!room) {
            const auto *store=findHomeTownRoom("food");
            if (store && !store->doors.empty()) {
                const auto door=store->doors.front().outdoorPoint;
                environmentWind_.draw(renderer_,visible,geometry,[&](Vec2 p) {
                    return std::abs(p.x-door.x)<470 && p.y>door.y-46 && p.y<door.y+122 &&
                           raidVisibilityV6_.surfaceVisible(p);
                });
            }
        } else if (room->id=="food") {
            const auto eye=observation.observer;

            const auto observed=[&](Vec2 p) {
                return townRoomVisible(room->id,eye,p) && raidVisibilityV6_.surfaceVisible(p);
            };
            // The light enters on the room side of the north wall. A closed
            // shutter or an unrevealed stock area never becomes a light source.
            const float power=brightness*(1.F-.65F*townSupplyWeather_.rain());
            const std::array<VfxMotes::Aperture,2> windows{{
                {{362,275},{464,275},{.22F,1.F},166.F,power*townSupplyWeather_.glassTransmission(0)},
                {{514,275},{618,275},{.22F,1.F},166.F,power*townSupplyWeather_.glassTransmission(1)}}};
            const float reach=world.weaponLightReach();
            const auto lamp=uiFlashlightAim(eye,world.weaponAimWorldPosition(),
                world.playerFacingDirection(),reach,world.weaponLightWalls());
            environmentMotes_.draw(renderer_,visible,geometry,observed,windows,
                {lamp.origin,lamp.direction,lamp.groundDistance,reach});
        }
    }
    if (!world.townRoom()) renderBaseFortifications(walkingView);
    if (walkingView && !world.townRoom()) renderEmptyPlayerCorpses(true);
    if (!terrainOnly) renderBaseWorldActivity(visible, drawAvatar);
}

void App::renderBaseWorldActivity(Rect visible, bool drawAvatar)
{
    const auto &world = gameFlow_.baseWorld();
    const auto visibleEffect=[&](Vec2 p) {
        return p.x>=visible.position.x && p.x<visible.position.x+visible.size.x &&
               p.y>=visible.position.y && p.y<visible.position.y+visible.size.y &&
               (!world.townRoom() || townRoomVisible(world.townRoom()->id,world.observation().observer,p)) &&
               world.playerEffectsGeometry().hasLineOfSight(
                   {world.playerPosition().x+world.playerSize().x*.5F,
                    world.playerPosition().y+world.playerSize().y*.5F},p);
    };
    renderBasePlacementPreview();
    renderBaseDefenseWorld();
    renderBaseFortificationPreview();

    if (baseConstructionPanelOpen_ || basePlacementState_ || baseFixedFacilityPlacementState_)
        renderEmptyPlayerCorpses();

    for (const Enemy &enemy : world.baseDefenseActive() ? world.baseDefenseEnemies() : world.perimeterEnemies())
    {
        if(!baseConstructionPanelOpen_ && !world.enemyObservable(enemy.combatTargetId()))continue;
        const Rect enemyBounds = enemy.bounds();
        if (const auto *room=world.townRoom(); room && !townRoomVisible(room->id,world.observation().observer,
            {enemyBounds.position.x+enemyBounds.size.x*.5F,enemyBounds.position.y+enemyBounds.size.y*.5F})) continue;
        if (enemyBounds.position.x < visible.position.x - 96.0F ||
            enemyBounds.position.y < visible.position.y - 96.0F ||
            enemyBounds.position.x > visible.position.x + visible.size.x + 96.0F ||
            enemyBounds.position.y > visible.position.y + visible.size.y + 96.0F)
            continue;
        SDL_FRect destination{
            enemyBounds.position.x +
                (enemyBounds.size.x - kEnemySpriteWidth) * 0.5F,
            enemyBounds.position.y +
                (enemyBounds.size.y - kEnemySpriteHeight) * 0.5F,
            kEnemySpriteWidth,
            kEnemySpriteHeight};
        std::size_t frame = enemy.currentAnimationFrameIndex();
        if (frame >= kEnemyMoveFrameCount)
            frame = 0U;
        const SDL_FRect source{
            static_cast<float>(frame) * kEnemyMoveSourceFrameWidth,
            enemy.facingDirection() == EnemyFacingDirection::Left
                ? kEnemyMoveLeftRowY : kEnemyMoveRightRowY,
            kEnemyMoveSourceFrameWidth,
            kEnemyMoveSourceFrameHeight};
        // The roster, domain observation and room partition above remain
        // authoritative. Both base views still clip this information pass.
        if (world.townRoom() && !baseConstructionPanelOpen_ &&
            !basePlacementState_ && !baseFixedFacilityPlacementState_) {
            const auto mask=townActorMask(enemy,raidVisibilityV6_);
            if (mask.empty()) continue;
            mask.draw(renderer_,enemyMoveHorizontalTexture_.get(),source,destination);
            if (!mask.full()) continue; // A whole alert frame would reveal hidden columns.
        } else {
            SDL_RenderTexture(renderer_,enemyMoveHorizontalTexture_.get(),&source,&destination);
        }
        if (!enemy.isDead())
        {
            SDL_SetRenderDrawColor(
                renderer_,
                enemy.awarenessState() == EnemyAwarenessState::Alerted
                    ? 255U : 134U,
                enemy.awarenessState() == EnemyAwarenessState::Alerted
                    ? 76U : 146U,
                72U,
                235U);
            SDL_RenderRect(renderer_, &destination);
        }
    }

    if (drawAvatar) {
        TownSurvivalArt::sealHidden(renderer_,world.townRoom(),world.observation().observer);
        renderPlayerAvatar(world.playerPosition(), world.playerSize(), world.playerMotionFrame(),true);
    }
    renderMeleeSwing(world.melee());
    renderShotPresentations();
    renderShotFeedbackPresentations();
    renderParticles();
    renderNoiseDecoyWorld();
    fieldPixelEffects_.drawAir(renderer_,visibleEffect);

}

void App::renderBaseLandmarks(Rect visible, bool useVisibility)
{
    const auto &world = gameFlow_.baseWorld();
    if (world.layout().layoutVersion == kFixedHomeTownLayout) {
        renderHomeTownSigns(visible, useVisibility);
        if (world.townRoom()) return;
    }
    const auto &projection = world.outdoorPresentation({visible.position, visible.size});
    const auto pointVisible = [&](Vec2 p) {
        return !useVisibility || raidVisibilityV6_.visiblePoint(p);
    };
    const auto camp = world.baseParcel().position;
    if (world.surveying() && pointVisible(camp))
        renderWorldLabel(camp.x, camp.y - 26,
            "TEMPORARY SUPPLY POINT - SHARED STASH");
    if (world.hasFoundingPlots())
        for (const auto &plot : homePlotDefinitions(world.layout().layoutVersion)) {
            const Vec2 label{plot.bounds.position.x + 24, plot.bounds.position.y + 24};
            if (pointVisible(label)) renderWorldLabel(label.x, label.y, plot.name.data());
            if (world.surveying() && pointVisible(plot.corePosition))
                renderWorldLabel(plot.corePosition.x - 120, plot.corePosition.y + 34, "E INSPECT BASE SITE");
        }
    if (world.layout().layoutVersion != kFixedHomeTownLayout) for (const auto &prop : projection.props) {
        if (!useVisibility || raidVisibilityV6_.visibleLandmarkFace({prop.bounds.position, prop.bounds.size}))
            renderWorldLabel(prop.bounds.position.x + 3, prop.bounds.position.y + 3, raidOutdoorPropLabel(prop.kind));
    }
    for (const auto &district : projection.districts) {
        if (pointVisible(district.labelPosition))
            renderWorldLabel(district.labelPosition.x, district.labelPosition.y, homeRegionDistrictLabel(district));
    }
    const auto &profile = gameSession_.profile();
    const auto &registry = publishedContentRegistry();
    for (const auto &facility : world.facilities()) {
        if (!facility.active) continue;
        const auto entrance = baseFacilityAccessGeometry(facility).entrancePoint;
        const bool showEntrance = pointVisible(entrance);
        const auto &bounds = facility.bounds;
        if (showEntrance || raidVisibilityV6_.visibleLandmarkFace(bounds))
            renderWorldLabel(bounds.position.x + 18, bounds.position.y + bounds.size.y * 0.5F,
                uiBaseFacilityShortName(facility.kind, uiTextRenderer_.language()));
        const auto socket = baseFacilityWorkSocket(facility);
        const bool showSocket = socket && pointVisible(socket->interactionPoint);
        if (!showEntrance && !showSocket) continue;
        const auto service = projectBaseFacilityWorldService(profile, registry, facility.kind);
        if (showEntrance)
            renderUiBaseEntranceGlyph(renderer_, {entrance.x - 12, entrance.y - 14, 24, 28}, service);
        if (showSocket)
            renderUiBaseWorkSocketGlyph(renderer_, *socket, service,
                projectBaseFacilityWorkerWorldStatus(profile, registry, facility.kind),
                projectBaseResidentWorldStatus(profile, facility.kind),
                projectBaseResourceFlowWorldStatus(profile, registry, facility.kind));
    }
}

void App::renderBaseWorld()
{
    const BaseWorld &world = gameFlow_.baseWorld();
    const Vec2 screen{static_cast<float>(kWindowWidth), static_cast<float>(kWindowHeight)};
    if (const auto *optic = visibleWeaponOpticView())
    {
        if (!renderWeaponOpticWorld(*optic, true, world.weaponAimWorldPosition()))
            clearUnavailableOpticView();
        renderBaseWorldInteractionHud();
        return;
    }
    SDL_Texture *sceneTarget=SDL_GetRenderTarget(renderer_);
    bool observationLayer = !baseConstructionPanelOpen_ && !basePlacementState_ &&
        !baseFixedFacilityPlacementState_ && ensureIndoorObservationTargets();
    const Vec2 camera = baseWorldCameraOffset();
    const Vec2 shakePixels = raidWorldScreenShakePixels();
    const Vec2 worldSize = world.worldSize();
    const float zoom = baseConstructionZoom();
    static_cast<void>(SDL_SetRenderScale(renderer_, zoom, zoom));
    const Vec2 viewportOrigin = baseBuildViewportOrigin(
        camera, zoom, shakePixels);
    const SDL_Rect worldViewport{
        static_cast<int>(std::lround(viewportOrigin.x)),
        static_cast<int>(std::lround(viewportOrigin.y)),
        static_cast<int>(std::ceil(worldSize.x)),
        static_cast<int>(std::ceil(worldSize.y))};
    static_cast<void>(SDL_SetRenderViewport(renderer_, &worldViewport));

    // Information pixels and their observation mask share SDL's committed
    // integer viewport, including the displacement on a firing frame.
    const Vec2 sceneOrigin = observationLayer
        ? Vec2{-static_cast<float>(worldViewport.x), -static_cast<float>(worldViewport.y)}
        : camera;
    const Rect sceneBounds{sceneOrigin, {screen.x / zoom, screen.y / zoom}};
    if (observationLayer)
    {
        // Terrain stays readable outside the exact information clip.
        renderBaseWorldScene(sceneBounds, true, false);
        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
        observationLayer = SDL_SetRenderTarget(renderer_, indoorInformationLayer_.get());
        if (observationLayer)
        {
            SDL_SetRenderViewport(renderer_, nullptr);
            SDL_SetRenderScale(renderer_, zoom, zoom);
            SDL_SetRenderDrawColor(renderer_, 15, 21, 21, 255);
            SDL_RenderClear(renderer_);
            SDL_SetRenderViewport(renderer_, &worldViewport);
        }
    }
    renderBaseWorldScene(sceneBounds, false, !observationLayer);

    if(observationLayer) {
        SDL_SetRenderTarget(renderer_,sceneTarget);
        SDL_SetRenderViewport(renderer_,nullptr);SDL_SetRenderScale(renderer_,1,1);
        const auto &visible = sceneBounds;
        const auto paintVisibility=[&](const RaidVisibilityProjection &view) {
            if(!view.valid)return;
            std::vector<SDL_Vertex> vertices;
            for(std::size_t i=0;i<view.boundary.size();++i) {
                const auto polygon=clipRaidVisibilityTriangle(view.observer,view.boundary[i],
                    view.boundary[(i+1)%view.boundary.size()],visible);
                for(std::size_t j=1;j+1<polygon.size();++j)
                    for(const auto point:{polygon[0],polygon[j],polygon[j+1]}) {
                        const SDL_FPoint screen{point.x-sceneOrigin.x,point.y-sceneOrigin.y};
                        vertices.push_back({screen,{1,1,1,1},
                            {screen.x/kWindowWidth,screen.y/kWindowHeight}});
                    }
            }
            if(!vertices.empty())SDL_RenderGeometry(renderer_,indoorInformationLayer_.get(),
                vertices.data(),static_cast<int>(vertices.size()),nullptr,0);
        };
        const auto &observation = world.observation();
        paintVisibility(observation);
        std::vector<SDL_Vertex> litVertices;
        for (const auto &triangle : clipUiIlluminatedObservation(observation, visible)) {
            for (const auto point : triangle) {
                const SDL_FPoint pixel{point.x - sceneOrigin.x, point.y - sceneOrigin.y};
                litVertices.push_back({pixel, {1,1,1,1}, {pixel.x / kWindowWidth, pixel.y / kWindowHeight}});
            }
        }
        if (!litVertices.empty())
            SDL_RenderGeometry(renderer_, indoorInformationLayer_.get(), litVertices.data(),
                static_cast<int>(litVertices.size()), nullptr, 0);
        SDL_SetRenderViewport(renderer_,&worldViewport);
        TownSurvivalArt::sealHidden(renderer_,world.townRoom(),world.observation().observer);
        renderBaseLandmarks(sceneBounds, true);
        renderPlayerAvatar(world.playerPosition(), world.playerSize(), world.playerMotionFrame(),true);
    }
    else if (!baseConstructionPanelOpen_ && !basePlacementState_ && !baseFixedFacilityPlacementState_)
        renderBaseLandmarks(sceneBounds, true);

    renderMuzzleCross();
#ifndef NDEBUG
    if (const auto *room=world.townRoom(); townContactsOpen_ && room && furnishedTownRoom(room->id)) {
        const auto center=world.observation().observer;
        const auto outline=[&](Rect box,SDL_Color c) {
            const SDL_FRect rect{box.position.x,box.position.y,box.size.x,box.size.y};
            SDL_SetRenderDrawColor(renderer_,c.r,c.g,c.b,255);
            SDL_RenderRect(renderer_,&rect);
        };
        for (std::size_t i=0;i<room->walls.size();++i) {
            if (townOcclusion(*room,i)==TownOcclusion::Solid) continue;
            const auto box=townFootprint(*room,i);
            const Vec2 p{box.position.x+box.size.x*.5F,box.position.y+box.size.y*.5F};
            if (!townRoomVisible(room->id,center,p)) continue;
            outline(box,{255,185,48,255});
        }
        const Rect body{world.playerPosition(),world.playerSize()};
        outline(body,{163,169,181,255});
        outline(townContact(body,TownOcclusion::Low),{0,255,212,255});
        const float x=body.position.x+body.size.x*.5F;
        const float y=body.position.y+body.size.y*.5F+kTownSoleY;
        SDL_SetRenderDrawColor(renderer_,255,255,255,255);
        SDL_RenderLine(renderer_,x-14,y,x+14,y);
    }
#endif
    static_cast<void>(SDL_SetRenderViewport(renderer_, nullptr));
    static_cast<void>(SDL_SetRenderScale(renderer_, 1.0F, 1.0F));

    renderBaseWorldInteractionHud();
}

void App::renderBaseWorldInteractionHud()
{
    if (survivalVfx_ && gameFlow_.baseWorld().layout().layoutVersion==kFixedHomeTownLayout &&
        gameFlow_.baseWorld().siteDefinitionId()==kFoundingRegion.value()) survivalVfx_->draw(renderer_);
    if (!baseWorldHudVisible()) return;
    renderBaseCombatVitals();
    renderMeleeStatus();
    if (visibleWeaponOptic() == WeaponOpticMode::High) return;
    const auto &world = gameFlow_.baseWorld();

    // The same resolved target drives F, world-space markers and the receipt.
    // TownSupplyTarget checks the sill and line of sight before we read any item.
    const int supplyTarget=gameFlow_.townSupplyTarget();
    if (supplyTarget>=0 && !tacticalMapOpen_ && !inventoryOverlayState_.isOpen() &&
        visibleWeaponOptic()==WeaponOpticMode::None) {
        using namespace ui_raid_search;
        // Native visual bounds per interior. Only r5's fourth safe is actionable.
        static constexpr std::array<SDL_FRect,kTownPoliceGun+1> bounds{{
            {73,159,18,61},{134,159,18,61},{69,106,46,48},{219,167,27,58},
            {22,19,41,47},{121,19,45,44},{132,94,28,43},
            {38,13,109,59},{284,37,23,27},{92,99,48,48},{44,104,48,48},{227,7,48,48},
            {351,65,38,42},{519,53,18,44}
        }};
        static constexpr std::array<std::string_view,kTownPoliceGun+1> labels{
            "左侧货架","右侧货架","冷柜","收银台","纸箱","仓储架","仓门","厨房柜","床头柜","五金架","衣架","员工柜","文件柜","枪柜"};
        const auto &s=gameSession_.profile().homeFounding.town.supply;
        const auto i=static_cast<std::size_t>(supplyTarget);
        const bool door=i==6;
        const auto origin=baseBuildViewportOrigin(baseWorldCameraOffset(),1.F,raidWorldScreenShakePixels());
        const auto p=world.playerPosition(), size=world.playerSize();
        const SDL_FRect avatar{origin.x+p.x,origin.y+p.y-18,size.x,size.y+18};
        const SDL_FRect viewport{0,0,float(kWindowWidth),float(kWindowHeight)};
        const auto action=[&](std::size_t index) {
            if (index==6) return Action::Pick;
            return index==kTownPoliceGun && !s.opened[index] ? Action::Unlock : Action::Search;
        };
        const Choice choice{i+1,action(i)};
        std::vector<Row> rows;
        for (const int target:gameFlow_.townSupplyTargets()) {
            const auto j=static_cast<std::size_t>(target);
            const auto &b=bounds[j];
            Row row{{j+1,action(j)},
                {origin.x+2*b.x,origin.y+2*b.y,2*b.w,2*b.h},labels[j]};
            if (j==6) row.missingTool=!gameSession_.raidLockpickCarried();
            else if (row.choice.action==Action::Search) {
                const bool complete=townSupplyNextUnknown(s,target)<0;
                row.emptiedByTransfer=complete && s.empty(j);
                row.state=!s.opened[j]?SearchState::Unsearched:!complete?SearchState::Incomplete:
                    row.emptiedByTransfer?SearchState::Empty:SearchState::Remaining;
            }
            rows.push_back(row);
        }
        const auto progress=gameFlow_.townSupplyProgress();
        const float failure=door?gameFlow_.townSupplyFailure():0.F;
        const auto point=townSupplyPoint(supplyTarget);
        drawGroundMark(renderer_,{origin.x+point.x,origin.y+point.y+36.F});
        drawWorld(renderer_,uiTextRenderer_,rows,choice,viewport,avatar,
                  {failure>0.F?Phase::Failed:progress>0.F?Phase::Holding:Phase::Idle,
                   progress,failure>0.F?.55F-failure:gameFlow_.townSupplyElapsed(),false});
        if (choice.action==Action::Search && progress>0.F) {
            const auto &def=publishedContentRegistry().item(ItemDefinitionId{std::string{townSupplyItemId(townSupplyNextUnknown(s,supplyTarget))}});
            const auto shape=inventoryFootprint(def,ItemOrientation::Degrees0);
            const SDL_FRect slot{avatar.x+size.x+22,avatar.y,52.F*shape.width,52.F*shape.height};
            drawUnknown(renderer_,slot,viewport,true,gameFlow_.townSupplyElapsed(),false);
        }
    }

    // One nearby interaction, with the same ground-first target selection and
    // eligibility as before. Population, service and regional ledgers remain
    // in the existing management pages rather than the walking view.
    const bool zh = uiTextRenderer_.language() == UiLanguage::SimplifiedChinese;
    std::string prompt;
    if (const auto ground = gameFlow_.nearestBaseGroundAsset())
    {
        const ItemDefinition &definition =
            publishedContentRegistry().item(ground->definitionId);
        const auto name = compactUiItemName(definition, uiTextRenderer_.language());
        prompt = definition.containerCompartments.empty()
            ? fmt::format(fmt::runtime(zh ? "E · 拾取 {} ×{}" : "E · Pick up {} ×{}"), name, ground->quantity)
            : fmt::format(fmt::runtime(zh ? "E · 打开 {}" : "E · Open {}"), name);
    }
    if (const auto townPrompt = gameFlow_.townInteractionPrompt();
        !townPrompt.empty() && (prompt.empty() || gameFlow_.townSupplyContext()))
        prompt = supplyTarget>=0 && supplyTarget!=6 &&
            !(supplyTarget==kTownPoliceGun && !gameSession_.profile().homeFounding.town.supply.opened[supplyTarget]) &&
            visibleWeaponOptic()==WeaponOpticMode::None ? std::string{} : townPrompt;
    else if (const auto facility = world.interactableFacility(); prompt.empty() && facility &&
        (*facility != BaseFacilityKind::Supply || gameFlow_.merchantAvailable()))
        prompt = fmt::format(fmt::runtime(zh ? "E · 打开 {}" : "E · Open {}"),
            uiBaseFacilityShortName(*facility, uiTextRenderer_.language()));
    if (!prompt.empty())
    {
        SDL_SetRenderDrawColor(renderer_, 222, 231, 226, 255);
        uiTextRenderer_.renderBox(renderer_, baseBottomHudLayout().interaction, prompt,
            {13, UiTextAlign::Center, 1});
    }

}

void App::renderHomeRegionMap()
{
    if (!tacticalMapOpen_ || gameFlow_.state() != GameFlowState::Base)
    {
        return;
    }

    const BaseWorld &world = gameFlow_.baseWorld();
    const HomeRegionLayout &layout = world.layout();
    const Vec2 worldSize = world.worldSize();
    const SDL_FRect shade{0.0F, 0.0F,
                          static_cast<float>(kWindowWidth),
                          static_cast<float>(kWindowHeight)};
    const SDL_FRect panel{104.0F, 54.0F, 1072.0F, 612.0F};
    const SDL_FRect chart{192.0F, 114.0F, 896.0F, 504.0F};
    if (const auto *room = world.townRoom()) {
        renderHomeTownRoomMap(*room, panel, chart);
        return;
    }
    const float cellWidth = chart.w / static_cast<float>(layout.columns);
    const float cellHeight = chart.h / static_cast<float>(layout.rows);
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

    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer_, 3, 7, 9, 220);
    SDL_RenderFillRect(renderer_, &shade);
    uiFinalPanel(renderer_,panel);

    SDL_SetRenderDrawColor(renderer_, 42, 50, 38, 255);
    SDL_RenderFillRect(renderer_, &chart);
    for (const RaidTerrainSpan &span : layout.terrainSpans)
    {
        switch (span.kind)
        {
        case RaidTerrainKind::Grass:
            SDL_SetRenderDrawColor(renderer_, 68, 91, 56, 235); break;
        case RaidTerrainKind::Concrete:
            SDL_SetRenderDrawColor(renderer_, 104, 106, 98, 235); break;
        case RaidTerrainKind::Dirt:
            SDL_SetRenderDrawColor(renderer_, 104, 79, 50, 235); break;
        case RaidTerrainKind::Asphalt:
            SDL_SetRenderDrawColor(renderer_, 62, 66, 64, 235); break;
        case RaidTerrainKind::Puddle:
            SDL_SetRenderDrawColor(renderer_, 48, 86, 98, 235); break;
        }
        const SDL_FRect terrain{
            chart.x + static_cast<float>(span.firstColumn) * cellWidth,
            chart.y + static_cast<float>(span.row) * cellHeight,
            std::ceil(static_cast<float>(span.length) * cellWidth),
            std::ceil(cellHeight)};
        SDL_RenderFillRect(renderer_, &terrain);
    }

    for (const RaidOutdoorRoadCell &road : layout.roadCells)
    {
        if (road.kind == RaidOutdoorRoadKind::Primary)
            SDL_SetRenderDrawColor(renderer_, 146, 142, 116, 235);
        else if (road.kind == RaidOutdoorRoadKind::Secondary)
            SDL_SetRenderDrawColor(renderer_, 112, 116, 98, 225);
        else
            SDL_SetRenderDrawColor(renderer_, 82, 98, 86, 215);
        const SDL_FRect roadCell{
            chart.x + static_cast<float>(road.column) * cellWidth,
            chart.y + static_cast<float>(road.row) * cellHeight,
            std::ceil(cellWidth),
            std::ceil(cellHeight)};
        SDL_RenderFillRect(renderer_, &roadCell);
    }

    for (const RaidOutdoorPropSnapshot &prop : layout.props)
    {
        SDL_FRect bounds = screenRect(prop.bounds);
        bounds.w = std::max(bounds.w, prop.collidable ? 2.0F : 1.0F);
        bounds.h = std::max(bounds.h, prop.collidable ? 2.0F : 1.0F);
        SDL_SetRenderDrawColor(
            renderer_, prop.collidable ? 82 : 104,
            prop.collidable ? 76 : 92,
            prop.collidable ? 62 : 72,
            prop.collidable ? 235 : 155);
        SDL_RenderFillRect(renderer_, &bounds);
    }

    const SDL_FRect baseBounds = screenRect(world.baseParcel());
    SDL_SetRenderDrawColor(renderer_, 30, 92, 72, 185);
    SDL_RenderFillRect(renderer_, &baseBounds);
    SDL_SetRenderDrawColor(renderer_, 126, 224, 174, 255);
    SDL_RenderRect(renderer_, &baseBounds);
    if (world.hasFoundingPlots())
        for (const auto &plot : homePlotDefinitions(world.layout().layoutVersion))
        {
            const auto bounds = screenRect(plot.bounds);
            SDL_SetRenderDrawColor(renderer_,210,201,129,240);
            SDL_RenderRect(renderer_, &bounds);
            uiFinalTextAt(renderer_,uiTextRenderer_,bounds.x+4,std::min(chart.y+chart.h-18.0F,layout.layoutVersion==kFixedHomeTownLayout ? bounds.y+4 : bounds.y+bounds.h+4),plot.name.data(),std::max(40.0F, 1136.0F-(bounds.x)),11,1);
        }
    for (const BaseFacility &facility : world.facilities())
    {
        if (!facility.active)
            continue;
        SDL_FRect bounds = screenRect(ContentRect{
            facility.bounds.position, facility.bounds.size});
        bounds.w = std::max(bounds.w, 4.0F);
        bounds.h = std::max(bounds.h, 4.0F);
        SDL_SetRenderDrawColor(renderer_, 174, 198, 184, 235);
        SDL_RenderFillRect(renderer_, &bounds);
        const BaseFacilityAccessGeometry access =
            baseFacilityAccessGeometry(facility);
        const BaseFacilityWorldServiceProjection service =
            projectBaseFacilityWorldService(
                gameSession_.profile(),
                publishedContentRegistry(),
                facility.kind);
        const Vec2 entrance = screenPoint(access.entrancePoint);
        const SDL_FRect entranceMarker{
            entrance.x - 2.5F, entrance.y - 2.5F, 5.0F, 5.0F};
        const SDL_Color serviceColor =
            baseFacilityWorldServiceColor(service.status);
        SDL_SetRenderDrawColor(
            renderer_, serviceColor.r, serviceColor.g,
            serviceColor.b, serviceColor.a);
        SDL_RenderFillRect(renderer_, &entranceMarker);
    }

    for (const HomeRegionDistrictSnapshot &district : layout.districts)
    {
        Vec2 label = district.kind == HomeRegionDistrictKind::Base
            ? Vec2{baseBounds.x, std::clamp(baseBounds.y+baseBounds.h+4.0F,114.0F,600.0F)}
            : screenPoint(district.labelPosition);
        if (layout.layoutVersion == kFixedHomeTownLayout) {
            if (district.stableId == "electronics" || district.stableId == "clothes")
                label.y += 14;
            if (district.stableId == "east_culvert") label.x = std::min(label.x, chart.x+chart.w-56);
        }
        uiFinalTextAt(renderer_,uiTextRenderer_,label.x,label.y,homeRegionDistrictLabel(district),std::max(40.0F, 1136.0F-(label.x)),11,1);
    }

    for (const BaseGroundAssetProjection &ground :
         gameFlow_.baseGroundAssets())
    {
        const Vec2 marker = screenPoint(ground.position);
        const SDL_FRect bounds{marker.x - 2.5F, marker.y - 2.5F, 5.0F, 5.0F};
        SDL_SetRenderDrawColor(renderer_, 92, 206, 230, 245);
        SDL_RenderFillRect(renderer_, &bounds);
    }

    const Vec2 player = screenPoint(Vec2{
        world.playerPosition().x + world.playerSize().x * 0.5F,
        world.playerPosition().y + world.playerSize().y * 0.5F});
    SDL_SetRenderDrawColor(renderer_, 238, 242, 224, 255);
    SDL_RenderLine(renderer_, player.x - 7.0F, player.y,
                   player.x + 7.0F, player.y);
    SDL_RenderLine(renderer_, player.x, player.y - 7.0F,
                   player.x, player.y + 7.0F);

    uiFinalTextAt(renderer_,uiTextRenderer_,144.0F,76.0F,layout.layoutVersion==kFixedHomeTownLayout ? "小镇地图  ·  M / Esc 关闭" : "HOME REGION MAP | M/ESC CLOSE | WORLD CONTINUES",992,15,1);
    if (world.layout().layoutVersion == kFixedHomeTownLayout)
        uiFinalTextAt(renderer_,uiTextRenderer_,144,638,homeTownMapObjective(),992,13,1);
    else uiFinalTextAt(renderer_,uiTextRenderer_,144.0F,638.0F,world.canAccessStash()
            ? "WAREHOUSE LINK: CONNECTED INSIDE BASE PARCEL"
            : "WAREHOUSE LINK: DISCONNECTED OUTSIDE BASE PARCEL",992,12,1);
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
}

void App::renderBaseKitchenWater()
{
    const auto language=uiTextRenderer_.language();const auto tr=[&](auto en,auto zh){return uiBaseManagementText(language,en,zh);};
    const auto &profile=gameSession_.profile();const auto &content=publishedContentRegistry();
    const auto facts=projectUiBaseKitchenFacts(profile,content);
    uiFinalPanel(renderer_,{40,70,1200,636});
    uiFinalTextAt(renderer_,uiTextRenderer_,80,94,tr("KITCHEN & WATER","厨房与净水"),950,26);
    uiFinalTextAt(renderer_,uiTextRenderer_,80,140,fmt::format(fmt::runtime(tr("{} · Level {}","{} · 等级 {}")),
        facts.installed?tr("Installed","已安装"):tr("Inactive","未启用"),facts.level),1100,14);
    uiFinalTextAt(renderer_,uiTextRenderer_,80,171,tr("Current resource status. This facility has no separate cooking or water-production operation.",
        "查看当前资源与需求；本设施当前没有独立烹饪或净水操作。"),1100,14,2);
    const std::array values{facts.pool.food,facts.pool.hygiene,facts.pool.morale,facts.pool.security};
    const std::array demand{facts.demand.food,facts.demand.hygiene,facts.demand.morale,facts.demand.security};
    const std::array shortage{facts.lastShortfall.food,facts.lastShortfall.hygiene,facts.lastShortfall.morale,facts.lastShortfall.security};
    const std::array names{tr("Rations","口粮"),tr("Hygiene","卫生"),tr("Operations support","运营支持"),tr("Security","安保")};
    for(std::size_t i=0;i<values.size();++i) {
        const SDL_FRect card{80+static_cast<float>(i%2)*288,222+static_cast<float>(i/2)*140,272,124};uiFinalPanel(renderer_,card);
        uiFinalTextAt(renderer_,uiTextRenderer_,card.x+16,card.y+12,names[i],240,16);
        uiFinalTextAt(renderer_,uiTextRenderer_,card.x+16,card.y+43,fmt::format("{} / {}",values[i],kMaximumBaseResource),240,20);
        uiFinalTextAt(renderer_,uiTextRenderer_,card.x+16,card.y+80,fmt::format(fmt::runtime(tr("Daily {} · Last shortfall {}","每日需求 {} · 上次缺口 {}")),demand[i],shortage[i]),240,12);
        const SDL_FRect track{card.x+16,card.y+109,240,3},fill{track.x,track.y,track.w*std::clamp(static_cast<float>(values[i])/kMaximumBaseResource,0.0F,1.0F),track.h};
        SDL_SetRenderDrawColor(renderer_,49,65,64,255);SDL_RenderFillRect(renderer_,&track);
        SDL_SetRenderDrawColor(renderer_,125,194,170,255);SDL_RenderFillRect(renderer_,&fill);
    }
    uiFinalPanel(renderer_,{680,222,518,264});
    uiFinalTextAt(renderer_,uiTextRenderer_,700,238,tr("DAILY STATUS","每日状态"),478,18);
    const auto &clock=facts.clock;
    const auto &morale=profile.baseMorale;
    const auto &event=content.baseCommunityEvent(profile.baseCommunityEvent.definitionId);
    const std::string status=fmt::format(fmt::runtime(tr("Day {}  {:02}:{:02}\nNext daily need: {}h {:02}m\nResolved daily cycles: {}\nOperations: {}\nResident morale: {} · {}\nCurrent event: {} ({:+})",
        "第 {} 天  {:02}:{:02}\n下次日需求：{}小时 {:02}分\n已结算日需求：{}次\n基地运转：{}\n居民士气：{} · {}\n当前事件：{} ({:+})")),
        clock.day,clock.hour,clock.minute,clock.minutesUntilNextDay/60,clock.minutesUntilNextDay%60,facts.dailyCycles,
        localizeUiText(language,baseOperationalTierName(facts.operations.tier)),localizeUiText(language,baseMoraleTierName(morale.tier)),
        uiBaseMoraleTrendTitle(morale.trend,language),localizeUiText(language,event.displayName),event.moraleEffect);
    uiFinalText(renderer_,uiTextRenderer_,{700,276,478,194},status,14,9);
    const auto wishes=projectBasePriorities(profile,content);
    const auto fulfilled=std::count_if(wishes.begin(),wishes.end(),[](const auto &wish){return wish.fulfilled;});
    uiFinalTextAt(renderer_,uiTextRenderer_,80,536,fmt::format(fmt::runtime(tr("Wishes fulfilled {}/{} · Production duration {}%","已完成愿望 {}/{} · 生产时长 {}%")),fulfilled,wishes.size(),
        baseManufacturingDurationPercent(morale.tier,content.baseMorale())),1100,15);
    uiFinalTextAt(renderer_,uiTextRenderer_,80,574,tr("Use Resources & Needs for supply authorization, wish contributions and building materials. Items keep their original location until an existing transaction consumes them.",
        "供给授权、愿望提交与建设材料处理仍在「资源分配与需求」。物品继续保留原位置，直至原有事务实际消耗。"),1100,14,2);
    if(!uiMessage_.empty())uiFinalTextAt(renderer_,uiTextRenderer_,80,628,uiMessage_,1100,13,2);
    uiFinalTextAt(renderer_,uiTextRenderer_,80,677,tr("Esc · close","Esc · 关闭"),1100,13);
}

void App::renderBase()
{
    bool wheelBackdrop=medicalWheelOpen_ || throwableWheelOpen_ || magazineWheelOpen_;
    if(wheelBackdrop && !quickWheelBackdrop_.begin(renderer_)) {
        medicalWheelOpen_=false;medicalWheelOptions_.clear();cancelThrowableUi();cancelMagazineWheel();
        uiMessage_="QUICK WHEEL BACKDROP UNAVAILABLE";wheelBackdrop=false;
    }
    // Capture the entire world at one phase before scaling. Keep inventory
    // and all other UI in the renderer's native text pipeline.
    int width{},height{};
    SDL_GetRenderOutputSize(renderer_,&width,&height);
    bool offscreen=!SDL_GetRenderTarget(renderer_) && (width!=1280 || height!=720);
    if(offscreen && !largeRaidScene_.valid()){
        largeRaidScene_=Texture{SDL_CreateTexture(renderer_,SDL_PIXELFORMAT_RGBA8888,
            SDL_TEXTUREACCESS_TARGET,1280,720)};
        if(largeRaidScene_.valid()){
            SDL_SetTextureScaleMode(largeRaidScene_.get(),SDL_SCALEMODE_NEAREST);
            SDL_SetTextureBlendMode(largeRaidScene_.get(),SDL_BLENDMODE_NONE);
        }
    }
    offscreen=offscreen && largeRaidScene_.valid() && SDL_SetRenderTarget(renderer_,largeRaidScene_.get());
    if(offscreen){SDL_SetRenderDrawColor(renderer_,0,0,0,255);SDL_RenderClear(renderer_);}
    renderBaseWorld();
    if(offscreen){
        SDL_SetRenderTarget(renderer_,nullptr);
        SDL_RenderTexture(renderer_,largeRaidScene_.get(),nullptr,nullptr);
    }
    if(wheelBackdrop) {
        if(quickWheelBackdrop_.compose()) {
            renderMedicalWheel();
            if(throwableWheelOpen_)renderQuickWheel(UiQuickWheelKind::Throwable,throwableWheelOptions_,throwableWheelSelected_);
            if(magazineWheelOpen_)renderQuickWheel(UiQuickWheelKind::Magazine,magazineWheelOptions_,magazineWheelSelectedIndex_);
        } else {
            medicalWheelOpen_=false;medicalWheelOptions_.clear();cancelThrowableUi();cancelMagazineWheel();
            uiMessage_="QUICK WHEEL BACKDROP UNAVAILABLE";
        }
        return;
    }
    if (!baseConstructionPanelOpen_ && !basePlacementState_.has_value() &&
        !baseFixedFacilityPlacementState_.has_value())
        renderAimCrosshair();

    renderBaseDailyHud();
    renderBasePlayerActionHud();
    renderBaseFeedback();
    renderBaseSiegeQueuedNotice();

    std::string goal;
    switch (gameSession_.profile().tutorial)
    {
    case TutorialProgress::FindStorage:
        goal = "OBJECTIVE: FIND STORAGE";
        break;
    case TutorialProgress::PrepareLoadout:
    {
        const LoadoutReadinessProjection readiness = projectLoadoutReadiness(
            gameSession_.profile(),
            publishedContentRegistry(),
            LoadoutArchetypeDefinitionId{
                "loadout_archetype.light_scavenger"});
        std::string gaps;
        const auto appendGap = [&](const char *label)
        {
            if (!gaps.empty())
            {
                gaps += '/';
            }
            gaps += label;
        };
        for (const LoadoutReadinessIssue issue : readiness.issues)
        {
            switch (issue)
            {
            case LoadoutReadinessIssue::Weapon:
                appendGap("[WEAPON]");
                break;
            case LoadoutReadinessIssue::CompatibleAmmunition:
                appendGap("[AMMO]");
                break;
            case LoadoutReadinessIssue::BodyArmor:
                appendGap("[ARMOR]");
                break;
            case LoadoutReadinessIssue::ChestRig:
                appendGap("[RIG]");
                break;
            case LoadoutReadinessIssue::Backpack:
                appendGap("[PACK]");
                break;
            }
        }
        goal = fmt::format(
            "OBJECTIVE: PREPARE LIGHT LOADOUT | NEED {} | AMMO {}/{}",
            gaps,
            readiness.compatibleRoundCount,
            readiness.minimumCompatibleRounds);
        break;
    }
    case TutorialProgress::FindRaidGate:
        goal = "OBJECTIVE: FIND RAID GATE";
        break;
    case TutorialProgress::Complete:
        break;
    }
    const auto &founding = gameSession_.profile().homeFounding;
    if (!founding.established)
        goal = founding.hintsDismissed ? "" : "SURVEY THREE SITES | M MAP | E INSPECT | H HIDE HINTS";
    else if (!founding.plots.empty())
        goal.clear(); // The contextual first-Raid card owns new-profile guidance.
    const bool ordinaryHud = !baseConstructionPanelOpen_ && !basePlacementState_ &&
        !baseFixedFacilityPlacementState_ && !inventoryOverlayState_.isOpen() &&
        !gameFlow_.activeBaseFacility() && !tacticalMapOpen_ && !baseSiegeWarningVisible();
    if (ordinaryHud && founding.established && founding.plots.empty() && !goal.empty()) {
        uiFinalPanel(renderer_, {330,22,620,72});
        uiFinalText(renderer_, uiTextRenderer_, {346,32,588,52}, goal, 14, 2);
    }
    if (const auto facility = gameFlow_.activeBaseFacility())
    {
        switch (*facility)
        {
        case BaseFacilityKind::Storage:
            renderBaseStorage();
            break;
        case BaseFacilityKind::Supply:
            renderBaseSupply();
            break;
        case BaseFacilityKind::Allocation:
            renderBaseAllocation();
            break;
        case BaseFacilityKind::Medical:
            renderBaseMedicalService();
            break;
        case BaseFacilityKind::Dormitory:
            renderBaseDormitory();
            break;
        case BaseFacilityKind::KitchenWater:
            renderBaseKitchenWater();
            break;
        case BaseFacilityKind::Workshop:
            renderBaseWorkshop();
            break;
        case BaseFacilityKind::Generator:
            renderBaseGenerator();
            break;
        case BaseFacilityKind::RaidGate:
            renderBaseDeployment();
            break;
        }
    }
    if (inventoryOverlayState_.isOpen())
    {
        renderProfileInventory(
            inventoryOverlayState_.showsExternalContainer() &&
                !openedBaseGroundContainerId_.has_value(),
            false,
            openedBaseGroundContainerId_);
    }
    renderHomeRegionMap();
    renderBaseConstructionPanel();
    renderBaseOperationNotices();
    renderBaseSiegeWarning();
    renderBaseDefenseHud();
    // The inventory is already closed. This passive tail has no pointer or
    // navigation targets and never projects a warehouse beyond its boundary.
    if (fieldKit_ && !fieldKitProjection_.inRaid && fieldKitOpenProgress_ > 0.f && !inventoryOverlayState_.isOpen() &&
        !gameFlow_.activeBaseFacility() && !gameSession_.baseDefenseSaveBlocked() &&
        !gameSession_.baseDailySaveBlocked() &&
        fieldKitProjection_.profileId == gameSession_.profile().profileId) {
        renderFieldKitSheet(fieldKitProjection_.includeStash && gameFlow_.baseWorld().canAccessStash());
    }
    if (homeFoundingPrompt_)
    {
        const auto *plot = homePlotDefinition(*homeFoundingPrompt_,founding.layoutVersion);
        if (plot)
        {
            uiFinalPanel(renderer_, {310,220,660,255}, true);
            uiFinalTextAt(renderer_,uiTextRenderer_,340,240,"ESTABLISH YOUR ONLY MAIN BASE HERE?",600,20);
            uiFinalTextAt(renderer_,uiTextRenderer_,340,277,plot->name,600,16);
            uiFinalText(renderer_,uiTextRenderer_,{340,307,600,60},plot->description,14,3);
            uiFinalTextAt(renderer_,uiTextRenderer_,340,375,"One core / one starter budget / existing items kept",600,12);
            renderFoundationButton(23001,{370,405,240,42},"ENTER - ESTABLISH",true,false,false,{},14);
            renderFoundationButton(23002,{660,405,240,42},"ESC - KEEP LOOKING",true,false,false,{},14);
        }
    }
}

void App::renderBaseOperationNotices()
{
    if(baseOperationNotices_.empty() || gameFlow_.activeBaseFacility() ||
       inventoryOverlayState_.isOpen() || tacticalMapOpen_ || baseConstructionPanelOpen_ ||
       baseFacilityContextMenu_ || selectedBasePlacedAssetId_ || selectedBaseFixedFacility_ ||
       homeFoundingPrompt_ || developerWeaponPanelOpen_ || developerRangePanelOpen_ || pauseMenu_.isOpen())return;
    for(std::size_t i=0;i<baseOperationNotices_.size();++i){
        const auto &notice=baseOperationNotices_[i];const SDL_FRect row{896,142+54.0F*static_cast<float>(i),368,48};
        uiFinalPanel(renderer_,row);
        const char *label="FACILITY UPGRADE COMPLETE";
        if(notice.kind==BaseOperationNoticeKind::Manufacturing)label="MANUFACTURING COMPLETE | OUTPUT READY";
        else if(notice.kind==BaseOperationNoticeKind::ArmorRepairResearch)label="ARMOR REPAIR RECIPE UNLOCKED";
        else if(notice.kind==BaseOperationNoticeKind::ResidentTreatment)label="RESIDENT TREATMENT COMPLETE";
        uiFinalText(renderer_,uiTextRenderer_,{row.x+12,row.y+5,row.w-24,38},fmt::format("{} | {}",label,baseFacilityName(notice.facility)),12,2);
    }
}

void App::renderBaseSiegeQueuedNotice()
{
    const auto threat=gameSession_.baseThreatProjection();if(!threat.siegeQueued)return;
    const auto language=uiTextRenderer_.language();const auto tr=[&](auto en,auto zh){return uiBaseManagementText(language,en,zh);};
    const SDL_FRect box{330,82,620,46};uiFinalPanel(renderer_,box,true);
    uiFinalTextAt(renderer_,uiTextRenderer_,box.x+14,box.y+3,
        fmt::format(fmt::runtime(tr("Siege queued · Safety {}","围攻已排队 · 安全期 {}")),uiBaseRemainingTime(threat.safeMinutesRemaining,language)),box.w-28,13);
    uiFinalTextAt(renderer_,uiTextRenderer_,box.x+14,box.y+24,tr("Raids remain available · 3-minute warning after safety","仍可出击 · 安全期结束后进入3分钟预警"),box.w-28,12);
}

void App::renderBaseSiegeWarning()
{
    const auto threat=gameSession_.baseThreatProjection();if(!threat.warningActive || gameSession_.baseDefenseActive() || gameSession_.baseDailySaveBlocked())return;
    const auto language=uiTextRenderer_.language();const auto tr=[&](auto en,auto zh){return uiBaseManagementText(language,en,zh);};
    if(!baseSiegeWarningVisible()) {
        renderFoundationButton(20400,base_siege_warning_layout::banner,fmt::format(fmt::runtime(tr("Siege {:02}:{:02} · F6 / click to reopen","围攻预警 {:02}:{:02} · F6 / 点击重开")),
            threat.warningRemainingSeconds/60,threat.warningRemainingSeconds%60),true,true,false,{},14);return;
    }
    SDL_SetRenderDrawBlendMode(renderer_,SDL_BLENDMODE_BLEND);SDL_SetRenderDrawColor(renderer_,8,14,16,212);
    const SDL_FRect shade{0,0,1280,720};SDL_RenderFillRect(renderer_,&shade);
    uiFinalPanel(renderer_,{330,190,620,390},true);
    uiFinalTextAt(renderer_,uiTextRenderer_,356,211,tr("BASE SIEGE WARNING","基地围攻预警"),526,22);
    const auto timer=threat.warningRemainingSeconds?fmt::format(fmt::runtime(tr("Prepare {:02}:{:02}","准备时间 {:02}:{:02}")),threat.warningRemainingSeconds/60,threat.warningRemainingSeconds%60):
        tr("Preparation complete · Confirm a defense option","准备时间已到 · 请选择防守方式");
    uiFinalTextAt(renderer_,uiTextRenderer_,356,248,timer,568,16);
    uiFinalTextAt(renderer_,uiTextRenderer_,356,278,fmt::format(fmt::runtime(tr("Threat · Raid {} / Population {} / Site {}","威胁来源 · 对局 {} / 人口 {} / 地点 {}")),
        threat.raidThreatUnits,threat.populationThreatUnits,threat.siteThreatUnits),568,13);
    const auto defense=gameSession_.baseAutoDefensePlan();
    uiFinalTextAt(renderer_,uiTextRenderer_,356,307,fmt::format(fmt::runtime(tr("Auto · Security {}/{} · {}","自动防守 · 安保 {}/{} · {}")),defense.availableSecurity,defense.requiredSecurity,
        defense.projectedSuccess?tr("Success projected","预计成功"):tr("Public-loss risk","有公共损失风险")),568,14);
    uiFinalTextAt(renderer_,uiTextRenderer_,356,335,base_siege_warning_layout::fortificationCostText(defense),568,12);
    uiFinalTextAt(renderer_,uiTextRenderer_,356,358,tr("Success: material +8, morale support, 7 safe days.","成功：材料 +8、士气支持、7天安全期。"),568,13);
    uiFinalTextAt(renderer_,uiTextRenderer_,356,381,tr("Failure: limited public loss, 12 safe days; personal gear stays.","失败：有限公共损失、12天安全期；个人装备保留。"),568,13);
    uiFinalTextAt(renderer_,uiTextRenderer_,356,404,threat.autoDefensePresetSaved?
        tr("Saved preset resolves at deadline.","已有预设将在倒计时结束时自动执行。"):
        tr("First siege waits for your choice.","首次围攻会等待你明确选择。"),568,13);
    uiFinalTextAt(renderer_,uiTextRenderer_,356,431,tr("Manual: real ammo / medicine; no Security fee.","亲自防守：消耗真实弹药和药品；不收安保费用。"),568,13);
    renderFoundationButton(20401,base_siege_warning_layout::automatic,tr("Auto defense","自动防守"),defense.canCommit,true,false,localizeUiText(language,defense.message),17);
    const auto &warning=gameSession_.profile().baseDefenseWarning;
    const bool manualAvailable=!warning || warning->layout.has_value();
    renderFoundationButton(20402,base_siege_warning_layout::manual,manualAvailable?tr("Defend personally","亲自防守"):tr("Manual unavailable","亲自防守不可用"),manualAvailable,false,false,
        manualAvailable?std::string{}:tr("No legal defense approach. Auto defense remains available.","没有合法防守进路，仍可选择自动防守。"),17);
    renderFoundationButton(20403,base_siege_warning_layout::close,"X",true,false,false,{},14);
    if(!uiMessage_.empty()) {
        // Error reasons are never compressed into the countdown/button area.
        // Keep controls at their shared original rectangles; expand the error
        // into a separate scrollable panel below the modal.
        const SDL_FRect error{330,584,620,112};uiFinalPanel(renderer_,error,true);
        if(baseFinalFeedbackKey_!=uiMessage_){baseFinalFeedbackKey_=uiMessage_;baseFinalFeedbackScroll_=0;}
        renderUiBaseManagementFeedback(renderer_,uiTextRenderer_,{error.x+14,error.y+9,error.w-28,error.h-18},uiMessage_,baseFinalFeedbackScroll_);
    } else uiFinalTextAt(renderer_,uiTextRenderer_,356,543,tr("Esc / X · Keep preparing; countdown continues","Esc / X · 继续准备，倒计时保持推进"),568,13);
    SDL_SetRenderDrawBlendMode(renderer_,SDL_BLENDMODE_NONE);
}
