#include "app.h"
#include "town_reveal.h"
#include "town_survival_art.h"
#include "app_view_support.h"
#include "home_town_rooms.h"
#include "app_inventory_layout.h"
#include "ui_field_canvas.h"
#include "ui_pixel_font.h"
#include "authored_player_sprite.h"
#include "ui_raid_illumination.h"
#include "vfx_fire_light.h"
#include "ui_weapon_optic_view.h"
#include "content_registry.h"
#include "developer_range_panel.h"
#include "developer_test_range.h"
#include "frame_timing.h"
#include "profile_container_presentation.h"
#include "raid_camera.h"
#include "raid_tactical_map_presentation.h"
#include <fmt/core.h>
#include <algorithm>
#include <cmath>
#include <optional>
#include <array>
#include <string>

using namespace raidline::view;

namespace {
constexpr float kBaseBuildCameraPanSpeed{720.0F};

constexpr int kScavengerSpriteWidth{64};

constexpr int kScavengerSpriteHeight{80};

constexpr float kScavengerMoveSourceFrameWidth{256.0f};

constexpr float kScavengerMoveSourceFrameHeight{320.0f};

constexpr float kScavengerMoveLeftRowY{0.0f};

constexpr float kScavengerMoveRightRowY{320.0f};

constexpr std::size_t kScavengerMoveFrameCount{6};
} // namespace

void App::renderShotPresentations()
{
    const auto shots = gameFlow_.state() == GameFlowState::Base
        ? gameFlow_.baseWorld().shotPresentationSnapshots() : gameSession_.world().shotPresentationSnapshots();
    SDL_SetRenderDrawBlendMode(renderer_,SDL_BLENDMODE_BLEND);
    for (const auto &shot : shots) muzzleVfx_.tracer(renderer_,shot,muzzleBlockers());
    SDL_SetRenderDrawBlendMode(renderer_,SDL_BLENDMODE_NONE);
}

Vec2 App::raidWorldCameraOffset() const noexcept
{
    if (!gameFlow_.isRaidScreen() ||
        !gameSession_.world().raidSession().isActive())
    {
        return {};
    }
    const Player &player = gameSession_.world().player();
    const Vec2 focus{
        player.position().x + player.size() * 0.5F,
        player.position().y + player.size() * 0.5F};
    return ::raidCameraOffset(
        focus,
        gameSession_.world().raidSpaceWorldSize(),
        {static_cast<float>(kWindowWidth),
         static_cast<float>(kWindowHeight)});
}

Vec2 App::baseWorldCameraOffset() const noexcept
{
    if (gameFlow_.state() != GameFlowState::Base)
        return {};
    const BaseWorld &world = gameFlow_.baseWorld();
    const Vec2 position = world.playerPosition();
    const Vec2 size = world.playerSize();
    const Vec2 viewport = baseBuildViewportWorldSize();
    if (baseBuildCamera_.active())
        return baseBuildCamera_.offset(world.worldSize(), viewport);
    auto offset=::raidCameraOffset(
        {position.x + size.x * 0.5F, position.y + size.y * 0.5F},
        world.worldSize(), viewport);
    if (const auto *room=world.townRoom();room && furnishedTownRoom(room->id)) {
        if (room->size.x<viewport.x) offset.x=std::floor((room->size.x-viewport.x)*.5F);
        if (room->size.y<viewport.y) offset.y=std::floor((room->size.y-viewport.y)*.5F);
    }
    if(baseConstructionZoom()==1.F && (!world.townRoom() || !furnishedTownRoom(world.townRoom()->id))) {
        offset.x=2*std::round(offset.x/2);
        offset.y=2*std::round(offset.y/2);
    }
    return offset;
}

float App::baseConstructionZoom() const noexcept
{
    if (!baseConstructionPanelOpen_ && !basePlacementState_.has_value() &&
        !baseFixedFacilityPlacementState_.has_value())
        return 1.0F;
    constexpr std::array<float, 5U> zoomLevels{
        0.60F, 0.75F, 1.00F, 1.25F, 1.50F};
    return zoomLevels[std::min(
        baseConstructionZoomIndex_, zoomLevels.size() - 1U)];
}

Vec2 App::baseScreenToWorld(Vec2 screenPosition) const noexcept
{
    const float zoom = baseConstructionZoom();
    const Vec2 camera = baseWorldCameraOffset();
    return baseBuildScreenToWorld(
        screenPosition,
        camera,
        zoom,
        raidWorldScreenShakePixels());
}

Vec2 App::baseBuildViewportWorldSize() const noexcept
{
    const float zoom = baseConstructionZoom();
    return {
        static_cast<float>(kWindowWidth) / zoom,
        static_cast<float>(kWindowHeight) / zoom};
}

void App::activateBaseBuildCamera() noexcept
{
    if (gameFlow_.state() != GameFlowState::Base ||
        baseBuildCamera_.active())
    {
        return;
    }
    const BaseWorld &world = gameFlow_.baseWorld();
    const Vec2 position = world.playerPosition();
    const Vec2 size = world.playerSize();
    baseBuildCamera_.activate(
        {position.x + size.x * 0.5F,
         position.y + size.y * 0.5F},
        world.worldSize(),
        baseBuildViewportWorldSize());
}

void App::focusBaseFixedFacility(BaseFacilityKind facility) noexcept
{
    if (gameFlow_.state() != GameFlowState::Base)
        return;
    const BaseWorld &world = gameFlow_.baseWorld();
    const auto found = std::find_if(
        world.facilities().begin(), world.facilities().end(),
        [facility](const BaseFacility &candidate)
        {
            return candidate.kind == facility;
        });
    if (found == world.facilities().end())
        return;
    const BaseFacilityAccessGeometry access =
        baseFacilityAccessGeometry(*found);
    baseBuildCamera_.activate(
        access.entrancePoint,
        world.worldSize(),
        baseBuildViewportWorldSize());
}

void App::deactivateBaseBuildCamera() noexcept
{
    fortificationBuildUi_ = {};
    baseBuildCamera_.deactivate();
}

bool App::updateBaseBuildCameraKeyboard(float deltaTime) noexcept
{
    Vec2 direction{};
    direction.x += input_.isActionPressed(GameAction::MoveRight) ? 1.0F : 0.0F;
    direction.x -= input_.isActionPressed(GameAction::MoveLeft) ? 1.0F : 0.0F;
    direction.y += input_.isActionPressed(GameAction::MoveDown) ? 1.0F : 0.0F;
    direction.y -= input_.isActionPressed(GameAction::MoveUp) ? 1.0F : 0.0F;
    return baseBuildCamera_.panKeyboard(
        direction,
        deltaTime,
        kBaseBuildCameraPanSpeed,
        baseConstructionZoom(),
        gameFlow_.baseWorld().worldSize(),
        baseBuildViewportWorldSize());
}

Vec2 App::raidWorldScreenShakePixels() const noexcept
{
    const Vec2 normalized = gameFlow_.state() == GameFlowState::Base
        ? gameFlow_.baseWorld().normalizedShotScreenShakeOffset()
        : gameSession_.world().normalizedShotScreenShakeOffset();
    // Deliberately below the threshold that would displace the crosshair or
    // interfere with ordinary visual reading. Only the world viewport moves.
    return Vec2{normalized.x * 1.8F, normalized.y * 1.3F};
}

void App::renderShotFeedbackPresentations()
{
    muzzleVfx_.draw(renderer_,muzzleBlockers());
    decorativeSmoke_.draw(renderer_,&playerSmokeGeometry());
}

void App::renderMuzzleLighting(float ambient, std::span<const Rect> walls, const UiRaidVisibilityV6 *visibility)
{
    // Geometry and colour are derived from the shot accepted by the simulation.
    // The world clock is shared by normal view and optics, including pause.
    for (const auto &shot : muzzleVfx_.shots()) {
        if (shot.blocked || shot.age >= .068F) continue;
        const float t = std::clamp((shot.age - .016F) / .052F, 0.F, 1.F);
        const float pulse = (1.F - t*t*(3.F - 2.F*t)) * std::lerp(.70F, .16F, std::clamp(ambient, 0.F, 1.F));
        drawUiMuzzleLight(renderer_, shot.muzzle, shot.direction, shot.scale >= 3.F ? 166.F : 124.F,
                          pulse, walls, visibility);
    }
}

std::span<const BallisticBlocker> App::muzzleBlockers() const
{
    if (gameFlow_.state()==GameFlowState::Base) return gameFlow_.baseWorld().shotVisualBlockers();
    return gameSession_.world().ballisticBlockers();
}

const RaidSpaceBlockerIndex& App::playerSmokeGeometry() const
{
    return gameFlow_.state()==GameFlowState::Base ? gameFlow_.baseWorld().playerEffectsGeometry()
                                                : gameSession_.world().raidPresentationBlockers();
}

const ThrownIlluminationSource *App::activeFlareSource() const
{
    const bool base = gameFlow_.state() == GameFlowState::Base;
    const auto &home = gameFlow_.baseWorld();
    const auto &world = gameSession_.world();
    const auto &source = (base ? home.thrownIllumination() : world.thrownIllumination()).source();
    if (!source || source->landing.space != (base ? home.activeSpaceId() : world.activeRaidSpaceId()))
        return nullptr;
    return &*source;
}

float App::flareLightPower() const
{
    const auto *source = activeFlareSource();
    return source ? VfxFlare::power(source->elapsed, source->landing.use.durationSeconds) : 0.F;
}

void App::renderFireLighting(Rect visible, float brightness, bool base, const UiRaidVisibilityV6 *view)
{
    // Read the same events and patch phases that produce the foreground flames.
    // Both the main view and the scope collect light without advancing any clock.
    const auto &world = gameSession_.world();
    if (!ignition_.activeCount() && !hybridGroundFire_.activeCount() &&
        (base || world.fireZones().zones().empty())) return;

    VfxFireLight lights(visible, brightness, playerSmokeGeometry(), view);
    for (const auto &burst : ignition_.activeBursts())
        if (!burst.barrel) lights.grenade(burst.origin, static_cast<float>(burst.seconds));
    if (!base) {
        for (const auto &fire : hybridGroundFire_.activeFires())
            lights.barrel(fire.origin, fire.age, fire.patches);
        for (const auto &zone : world.fireZones().zones()) {
            if (zone.space != world.activeRaidSpaceId() || zone.remainingSeconds <= 0.) continue;
            lights.bottle(zone.point, static_cast<float>(zone.use.durationSeconds - zone.remainingSeconds),
                          static_cast<float>(zone.remainingSeconds), zone.radius);
        }
    }
    lights.draw(renderer_);
}

void App::samplePlayerMuzzle(float dt)
{
    const bool base = gameFlow_.state()==GameFlowState::Base;
    const auto &home=gameFlow_.baseWorld();
    const auto &world=gameSession_.world();
    const std::string_view space=base ? home.activeSpaceId().value() : world.activeRaidSpaceId().value();
    if (space!=muzzleSpace_) {
        muzzleVfx_.clear();
        decorativeSmoke_.clear();
        explosionSmoke_.clear();
        ignition_.clear();
        flare_.clear();
        fireBottle_.clear();
        hybridGroundFire_.clear();
        fieldPixelEffects_.clear();
        clearRaidEnvironment();
        muzzleSpace_=space;
    }
    const float sceneWind=sceneWindSpeed(base ? home.townRoom()!=nullptr : !world.inOutdoorRaidSpace());
    const float smokeWind = !base && lightingConsoleEnabled_ && gameSession_.developerLightingPreset()
        ? lightingConsoleSmokeWind_.value_or(sceneWind) : sceneWind;
    const auto& smokeGeometry=playerSmokeGeometry();
    if (!base) advanceRaidEnvironment(dt, smokeWind);
    else if (home.layout().layoutVersion==kFixedHomeTownLayout && home.siteDefinitionId()==kFoundingRegion.value()) {
        // Only the main update seeds the local wind. A scope never repopulates it.
        if (const auto *room=home.townRoom()) {
            if (room->id=="food") environmentMotes_.advance(space,dt);
        } else if (const auto *store=findHomeTownRoom("food"); store && !store->doors.empty()) {
            const Vec2 door=store->doors.front().outdoorPoint;
            const Rect apron{{door.x-470,door.y-390},{940,444}};
            const Vec2 camera=baseWorldCameraOffset();
            if (camera.x<apron.position.x+apron.size.x && camera.x+kWindowWidth>apron.position.x &&
                camera.y<apron.position.y+apron.size.y && camera.y+kWindowHeight>apron.position.y)
                environmentWind_.advance(space,dt,smokeWind,apron,smokeGeometry);
            else environmentWind_.clear();
        }
    }
    flare_.sync(activeFlareSource(), dt, smokeWind, smokeGeometry);
    fieldPixelEffects_.advance(dt,smokeGeometry);
    muzzleVfx_.advance(dt,smokeWind,&smokeGeometry);
    explosionSmoke_.advance(dt,smokeGeometry);
    ignition_.advance(dt);
    if (!base) hybridGroundFire_.advance(dt,world.raidObservation().observer);
    if (dt>0.F) {
        if (base) {
            const auto& event=home.lastGrenadeExplosion();
            if (home.grenadeExplodedLastUpdate() && event && event->landing.space==home.activeSpaceId()) {
                ignition_.accept(event->id,event->landing.point,false);
                explosionSmoke_.accept(event->id,event->landing.point,smokeWind,smokeGeometry);
            }
        } else {
            for (const auto& event : world.explosionsLastUpdate())
                if (event.space==world.activeRaidSpaceId()) {
                    ignition_.accept(event.id,event.point,event.volatileBarrel);
                    explosionSmoke_.accept(event.id,event.point,smokeWind,smokeGeometry);
                    if (event.volatileBarrel) hybridGroundFire_.accept(event.id,event.point);
                }
        }
    }
    decorativeSmoke_.advance(dt,smokeWind,
        !base && lightingConsoleEnabled_ && gameSession_.developerLightingPreset()
            ? developerSmokeSockets() : DecorativeSmokeSockets{}, &smokeGeometry);
    if (!playerWeaponLayer_.valid()) return;
    const Vec2 position=base ? home.playerPosition() : world.player().position();
    const Vec2 size=base ? home.playerSize() : Vec2{world.player().size(),world.player().size()};
    muzzleVfx_.trackMovement(position, dt);
    const auto &pose = playerWeaponPose_.frame();
    // Compose from the authored frame each update. The kick starts *after* shot capture.
    const auto bounds = playerAvatarBounds(position, size);
    const auto recoil = muzzleVfx_.recoilOffset(pose.weaponId);
    AuthoredWeaponLayer::applyRecoil(playerWeaponDraw_, bounds, {pose.aimDirection.x, pose.aimDirection.y},
                                     recoil.backPixels, recoil.liftDegrees);
    const auto replacement=heldPlayerSprite();
    const auto muzzle=AuthoredWeaponLayer::muzzlePoint(playerAvatarBounds(position,size),
        playerWeaponDraw_,replacement ? &*replacement : nullptr);
    currentMuzzle_.reset();
    if (muzzle) currentMuzzle_=Vec2{muzzle->x,muzzle->y};
    if (dt<=0) return;
    const auto events=base ? home.shotFeedbackPresentationSnapshots() : world.shotFeedbackPresentationSnapshots();
    if (!events.empty()) {
        const auto port=replacement ? AuthoredWeaponLayer::ejectionPoint(bounds,playerWeaponDraw_,*replacement)
                                    : std::nullopt;
        const auto at=port ? Vec2{port->x,port->y} : Vec2{};
        const float height=std::clamp(bounds.y+bounds.h*61.F/64.F-at.y,11.F,69.F);
        for (const auto &event:events)
            fieldPixelEffects_.eject(event.shotId,at,event.direction,pose.motion.left,
                port && replacement ? replacement->casingLength : 0.F,height,smokeGeometry);
    }
    for (const auto &event : events) {
        // Legacy simulated worlds have no Profile weapon or held sprite.
        // Keep their own presentation origin; F8 only labels an actual held image.
        if (!currentMuzzle_ && (base || world.isAlphaRaidWorld())) continue;
        const auto *previous = muzzleVfx_.last();
        if (!event.shotId || (previous && event.shotId <= previous->id)) continue;
        WeaponRecoilStroke stroke{};
        if (const auto *asset = gameSession_.profile().assets.find(pose.weaponId)) {
            const auto &definition = publishedContentRegistry().item(asset->definitionId);
            if (definition.weaponUse)
                stroke = visualWeaponRecoil(definition.visualRecoilFamily, gameSession_.equippedWeaponUse(pose.weaponId));
        }
        muzzleVfx_.accept(event,currentMuzzle_.value_or(event.origin),
            {position.x+size.x*.5F,position.y+size.y*.5F},pose.gun==AuthoredGunKind::Rifle ? 3.F : 2.F,
            pose.weaponId,muzzleBlockers(),stroke);
    }
    for (const auto &hit : base ? home.hitResultsLastUpdate() : world.hitResultsLastUpdate()) {
        fieldPixelEffects_.impact(hit,smokeGeometry);
        muzzleVfx_.hit(hit);
    }
}

FootfallSurface App::footfallSurface(Vec2 at) const
{
    const auto contains=[](Rect r,Vec2 p) {
        return p.x>=r.position.x && p.x<r.position.x+r.size.x &&
               p.y>=r.position.y && p.y<r.position.y+r.size.y;
    };
    if (gameSession_.developerLightingPreset()==DeveloperLightingPreset::FourEffects) {
        if (contains(kDeveloperWaterLane,at)) return FootfallSurface::Water;
        if (contains(kDeveloperMudLane,at)) return FootfallSurface::Mud;
        return FootfallSurface::Dry;
    }
    const auto &world=gameSession_.world();
    const auto &pending=gameSession_.profile().pendingRaid;
    if (!pending || !world.inOutdoorRaidSpace()) return FootfallSurface::Dry;
    const auto &map=publishedContentRegistry().map(pending->mapDefinitionId);
    if (!map.proceduralOutdoor.columns || !map.proceduralOutdoor.rows) return FootfallSurface::Dry;
    const auto from=map.walkableBounds.position;
    const Vec2 cell{map.walkableBounds.size.x/map.proceduralOutdoor.columns,
                    map.walkableBounds.size.y/map.proceduralOutdoor.rows};
    const auto &local=world.outdoorPresentation({{at.x-cell.x,at.y-cell.y},{2.F*cell.x,2.F*cell.y}});
    bool dirt=false, puddleEdge=false;
    for (const auto &span:local.terrainSpans) {
        const Rect patch{{from.x+span.firstColumn*cell.x,from.y+span.row*cell.y},
                         {span.length*cell.x,cell.y}};
        if (span.kind==RaidTerrainKind::Dirt && contains(patch,at)) dirt=true;
        if (span.kind!=RaidTerrainKind::Puddle) continue;
        if (contains(patch,at)) return FootfallSurface::Water;
        const Rect edge{{patch.position.x-cell.x*.5F,patch.position.y-cell.y*.5F},
                        {patch.size.x+cell.x,patch.size.y+cell.y}};
        if (contains(edge,at)) puddleEdge=true;
    }
    return dirt && puddleEdge ? FootfallSurface::Mud : FootfallSurface::Dry;
}

void App::sampleFieldFootfall(const GameplayInput &input,float seconds)
{
    if (!(seconds>0.F)) return;
    const auto &player=gameSession_.world().player();
    const auto &home=gameFlow_.baseWorld();
    const bool base=gameFlow_.state()==GameFlowState::Base;
    const auto p=base?home.playerPosition():player.position();
    const auto bounds=playerAvatarBounds(p,base?home.playerSize():Vec2{player.size(),player.size()});
    if (!playerWeaponDraw_.count) return;
    std::array<FieldFootPose,2> feet;
    for (std::size_t i=0;i<feet.size();++i) {
        const auto local=playerWeaponDraw_.soles[i];
        // Pixel row 60 is the floor in the authored 64 px cell. findSole returns its lower edge.
        feet[i]={{bounds.x+local.x*bounds.w/64.F,bounds.y+local.y*bounds.h/64.F},local.y>=61.F};
    }
    fieldPixelEffects_.sampleFootfall(p,playerWeaponPose_.frame().motion,feet,seconds,
        input.moveUp||input.moveDown||input.moveLeft||input.moveRight,
        [&](Vec2 point){return base?FootfallSurface::Dry:footfallSurface(point);},
        base?home.playerEffectsGeometry():gameSession_.world().raidPresentationBlockers());
}

void App::renderMuzzleCross(const UiWeaponOpticView *view)
{
    if (!lightingConsoleEnabled_ || !muzzleCross_) return;
    SDL_BlendMode previousBlend;
    SDL_GetRenderDrawBlendMode(renderer_, &previousBlend);
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
    const auto draw = [&](Vec2 world, bool frozen) {
        if (view && !view->includes(world)) return;
        const Vec2 point = view ? view->projection.worldToScreen(world) : world;
        const float x = std::round(point.x), y = std::round(point.y);
        if (frozen) SDL_SetRenderDrawColor(renderer_,255,184,62,255);
        else SDL_SetRenderDrawColor(renderer_,68,245,231,255);
        for (int offset=-4; offset<=4; ++offset) {
            const float delta = static_cast<float>(offset);
            const SDL_FRect a{x + delta, y + (frozen ? delta : 0.F), 1.F, 1.F};
            const SDL_FRect b{x + (frozen ? -delta : 0.F), y + delta, 1.F, 1.F};
            SDL_RenderFillRect(renderer_, &a);
            SDL_RenderFillRect(renderer_, &b);
        }
    };
    if (const auto *shot = muzzleVfx_.last()) draw(shot->muzzle, true);
    if (currentMuzzle_) draw(*currentMuzzle_, false);
    SDL_SetRenderDrawBlendMode(renderer_, previousBlend);
}

void App::renderCombatFeedback()
{
    if (playerDamageFeedbackRemaining_ <= 0.0F ||
        !gameSession_.world().raidSession().isActive())
    {
        return;
    }

    const float normalized = std::clamp(
        playerDamageFeedbackRemaining_ / 0.28F,
        0.0F,
        1.0F);
    const auto *optic = visibleWeaponOpticView();
    const float edgeOpacity = optic && optic->lensRadius > 0.0F
        ? 1.0F - optic->transitionWeight : 1.0F;
    const Uint8 alpha = static_cast<Uint8>((80.0F + normalized * 120.0F) * edgeOpacity);
    if (lastIncomingDamageReducedByArmor_)
    {
        SDL_SetRenderDrawColor(renderer_, 70, 160, 202, alpha);
    }
    else
    {
        SDL_SetRenderDrawColor(renderer_, 196, 42, 42, alpha);
    }
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
    constexpr float kEdgeThickness{14.0F};
    const SDL_FRect top{0.0F, 0.0F, 1280.0F, kEdgeThickness};
    const SDL_FRect bottom{0.0F, 720.0F - kEdgeThickness, 1280.0F, kEdgeThickness};
    const SDL_FRect left{0.0F, 0.0F, kEdgeThickness, 720.0F};
    const SDL_FRect right{1280.0F - kEdgeThickness, 0.0F, kEdgeThickness, 720.0F};
    if (alpha > 0)
    {
        SDL_RenderFillRect(renderer_, &top);
        SDL_RenderFillRect(renderer_, &bottom);
        SDL_RenderFillRect(renderer_, &left);
        SDL_RenderFillRect(renderer_, &right);
    }
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);

    if (lastIncomingDamageReducedByArmor_)
    {
        uiTextRenderer_.render(renderer_, 594.0F, 42.0F, "ARMOR HIT");
    }
}

void App::renderGroundItems()
{
    for (
        const GroundItem &groundItem :
        gameSession_.world().groundItems())
    {
        const ItemInstance &item =
            groundItem.item();

        if (!item.valid())
        {
            continue;
        }

        const ItemDefinition &definition =
            itemDefinition(
                item.definitionId());

        const std::size_t textureIndex =
            static_cast<std::size_t>(
                definition.id);

        const Texture &texture =
            worldItemTextures_[textureIndex];

        if (!texture.valid())
        {
            continue;
        }

        const Vec2 center =
            groundItem.position();

        const Vec2 renderSize =
            orientedSize(
                definition.worldRenderSize,
                item.orientation());

        SDL_FRect destination{
            center.x -
                renderSize.x / 2.0f,
            center.y -
                renderSize.y / 2.0f,
            renderSize.x,
            renderSize.y};

        renderOrientedTexture(
            renderer_,
            texture.get(),
            destination,
            definition.worldRenderSize.x,
            definition.worldRenderSize.y,
            item.orientation());

        renderItemQuantityBadge(
            renderer_,
            destination,
            item.quantity());
    }
}

std::optional<AuthoredGunSprite> App::heldPlayerSprite()
{
    const auto& pose = playerWeaponPose_.frame();
    std::optional<AuthoredGunSprite> replacement;
    if (pose.weaponId) {
        if (const auto* sprite = gunsmithArt_.sprite(renderer_, gameSession_.profile(), publishedContentRegistry(),
                                                   pose.weaponId, pose.motion.left, true)) {
            const auto grip = [&](const char* name) -> std::optional<SDL_FPoint> {
                const auto it = sprite->anchors.find(name);
                if (it == sprite->anchors.end()) return std::nullopt;
                return it->second;
            };
            replacement = AuthoredGunSprite{sprite->texture.get(), sprite->content, grip("grip_near"), grip("grip_far"),
                sprite->nativeWorldPixels, sprite->muzzleExit,grip("ejection_port"),
                sprite->casingLength,sprite->worldPixelSize};
        }
    }
    return replacement;
}

void App::renderPlayerAvatar(Vec2 position, Vec2 bodySize, PlayerMotionFrame frame, bool playerAir)
{
    const Vec2 observer{position.x+bodySize.x*.5F,position.y+bodySize.y*.5F};
    if (playerAir) renderFieldPlayerAir(observer,false);
    const auto drawSprite=[&] {
        if (playerWeaponDraw_.count) {
            const auto replacement = heldPlayerSprite();
            playerWeaponLayer_.draw(renderer_, playerAvatarBounds(position, bodySize), playerWeaponDraw_,
                                    replacement ? &*replacement : nullptr);
        } else if (playerWeaponLayer_.valid()) {
            AuthoredWeaponPoseFrame idle;
            idle.motion=frame;
            playerWeaponLayer_.draw(renderer_,playerAvatarBounds(position,bodySize),playerWeaponLayer_.compose(idle));
        } else if (playerAtlas_.valid()) {
            const auto source = playerAtlasFrame(frame);
            // Legacy flat atlas (no layered rig loaded) has a baked
            // 64-cell contact row. Keep its original single-pixel phase.
            auto destination = playerAvatarBounds(position, bodySize);
            destination.x=std::round(observer.x-destination.w*.5F);
            destination.y=std::round(observer.y+35.F-61.F*destination.h/kPlayerAtlasCell);
            SDL_RenderTexture(renderer_, playerAtlas_.get(), &source, &destination);
        }
    };
    const auto *home=gameFlow_.state()==GameFlowState::Base ? &gameFlow_.baseWorld() : nullptr;
    const auto *room=home ? home->townRoom() : nullptr;
    const bool street=home && !room && survivalArt_ && home->layout().layoutVersion==kFixedHomeTownLayout &&
        home->siteDefinitionId()==kFoundingRegion.value() && survivalArt_->nearStreetForeground(observer);
    TownReveal pose;
    if((room || street) && playerWeaponLayer_.valid())
        pose=townPlayerPose(position,bodySize,frame);
    if(room && room->id!=townFadeRoom_) pose.fade=nullptr;
    pose.keepContactEdge=!street;
    const bool masked=street ? !pose.ink.empty() && survivalArt_->clipStreet(renderer_,observer,drawSprite,pose)
        : room && survivalArt_ && survivalArt_->clipAvatar(renderer_,room->id,observer,drawSprite,&pose);
    if (!masked && (!room || room->id!="food" || !townSupplyArt_.clipAvatar(
            renderer_,gameSession_.profile().homeFounding.town.supply,observer,drawSprite,true,&pose)))
        drawSprite();
    if (playerAir) renderFieldPlayerAir(observer,true);
}

void App::renderFieldPlayerAir(Vec2 observer,bool foreground)
{
    const bool base=gameFlow_.state()==GameFlowState::Base;
    const bool field=!base && useRaidVisibilityV6();
    const float ambient=base ? uiTerrainAmbient(gameFlow_.baseWorld().observation().environment)
                             : raidTerrainBrightness();
    fieldPixelEffects_.drawPlayerAir(renderer_,foreground,observer,ambient,[&](Vec2 p) {
        if (base) {
            const auto &world=gameFlow_.baseWorld();
            return (!world.townRoom() || townRoomVisible(world.townRoom()->id,observer,p)) &&
                world.boundsObservable({p,{1,1}});
        }
        return field ? raidVisibilityV6_.visiblePoint(p)
                     : gameSession_.world().raidBoundsObservable({p,{1,1}});
    },playerSmokeGeometry());
}

void App::renderScavengerAvatar(
    Vec2 position,
    Vec2 bodySize,
    Vec2 facingDirection,
    bool moving,
    std::size_t animationFrame)
{
    const float spriteW = kScavengerSpriteWidth;
    const float spriteH = kScavengerSpriteHeight;
    // The camera is committed through an integer SDL viewport. Align the
    // player to the same pixel grid so fractional simulation positions cannot
    // make the centered avatar oscillate by one pixel against the world.
    const float spriteX = std::round(
        position.x + (bodySize.x - spriteW) / 2.0F);
    const float spriteY = std::round(
        position.y + (bodySize.y - spriteH) / 2.0F);

    SDL_FRect playerRect{
        spriteX,
        spriteY,
        spriteW,
        spriteH};
    if (!moving && facingDirection.x <= 0.0F)
    {
        SDL_RenderTexture(
            renderer_,
            scavengerIdleTexture_.get(),
            nullptr,
            &playerRect);
    }
    else
    {
        std::size_t frameIndex = moving ? animationFrame : 0U;
        if (frameIndex >= kScavengerMoveFrameCount)
        {
            frameIndex = 0;
        }
        const float sourceX =
            static_cast<float>(frameIndex) *
            kScavengerMoveSourceFrameWidth;
        const float sourceY =
            facingDirection.x < 0.0f
                ? kScavengerMoveLeftRowY
                : kScavengerMoveRightRowY;
        SDL_FRect sourceRect{
            sourceX,
            sourceY,
            kScavengerMoveSourceFrameWidth,
            kScavengerMoveSourceFrameHeight};
        SDL_RenderTexture(
            renderer_,
            scavengerMoveTexture_.get(),
            &sourceRect,
            &playerRect);
    }
}

void App::renderPlayerPreview(const SDL_FRect &bounds)
{
    if (playerWeaponLayer_.valid()){
        const float edge=std::min(bounds.w,bounds.h);
        const SDL_FRect tile{bounds.x+(bounds.w-edge)*.5F,bounds.y+(bounds.h-edge)*.5F,edge,edge};
        playerWeaponLayer_.draw(renderer_,tile,playerWeaponLayer_.compose({}));
        return;
    }
    if (!playerAtlas_.valid()) return;
    const auto source = playerAtlas_.contentBounds();
    const auto fit = fitInventoryTexture(source.w, source.h,
        {bounds.x, bounds.y, bounds.w, bounds.h}, ItemOrientation::Degrees0, 0);
    const SDL_FRect destination{fit.x, fit.y, fit.width, fit.height};
    SDL_RenderTexture(renderer_, playerAtlas_.get(), &source, &destination);
}

void App::renderPlayer(bool playerAir)
{
    const Player &player = gameSession_.world().player();
    const Vec2 logicPos = player.position();
    const float logicSize = player.size();
    const Vec2 bodySize{logicSize, logicSize};
    renderPlayerAvatar(logicPos, bodySize, player.motionFrame(),playerAir);

    if (player.isImpactSlowed())
    {
        SDL_SetRenderDrawColor(
            renderer_,
            255U,
            196U,
            72U,
            255U);
        const SDL_FRect playerRect = playerAvatarBounds(logicPos, bodySize);
        SDL_RenderRect(renderer_, &playerRect);
    }
}

void App::renderRaidUrbanWildlife(const Rect &visible, bool useVisibilityField)
{
    const auto &world = gameSession_.world();
    const auto birds = world.urbanWildlife();
    if (!world.inOutdoorRaidSpace() || birds.empty())
        return;
    if (!urbanWildlifeArtLoadAttempted_)
    {
        urbanWildlifeArtLoadAttempted_ = true;
        if (!urbanWildlifeArt_.load(renderer_, assetRoot_))
            fmt::print("Urban wildlife art unavailable: {}\n", SDL_GetError());
    }
    if (!urbanWildlifeArt_.valid())
        return;
    for (const RaidUrbanBirdProjection &bird : birds)
        if (!useVisibilityField || raidVisibilityV6_.visiblePoint(bird.position))
            static_cast<void>(urbanWildlifeArt_.draw(renderer_, bird, &visible));
}

void App::renderEnemies()
{
    renderFireSupportWorld();
    const auto &world = gameSession_.world();
    const std::vector<Enemy> &enemies =
        world.enemies();
    for (std::size_t enemyIndex{0U};
         enemyIndex < enemies.size();
         ++enemyIndex)
    {
        const Enemy &enemy = enemies[enemyIndex];
        if (gameSession_.world().isAlphaRaidWorld() && !gameSession_.world().raidEnemyObservable(enemy.combatTargetId())) continue;
        const Rect bounds = enemy.bounds();
        const float spriteX =
            bounds.position.x +
            (bounds.size.x - kEnemySpriteWidth) / 2.0f;

        const float spriteY =
            bounds.position.y +
            (bounds.size.y - kEnemySpriteHeight) / 2.0f;

        SDL_FRect enemyRect{
            spriteX,
            spriteY,
            kEnemySpriteWidth,
            kEnemySpriteHeight};
        if (enemy.isArmedScavenger())
        {
            const auto &scavengers = world.armedScavengers();
            const auto found = std::ranges::find(scavengers, enemy.combatTargetId(), &RaidArmedScavengerView::id);
            if (found == scavengers.end() || !found->alive || found->escaped) continue;

            const Vec2 facing = found->retreating ? found->retreatDirection :
                found->aiming ? found->aimDirection : Vec2{-1.0F, 0.0F};
            const bool running = found->retreating && (facing.x != 0 || facing.y != 0);
            const auto frame = running ? static_cast<std::size_t>(
                std::fmod(uiClockSeconds_ * 8.0F, static_cast<float>(kScavengerMoveFrameCount))) : 0U;
            renderScavengerAvatar(bounds.position, bounds.size, facing, running, frame);
            const float x = bounds.position.x + bounds.size.x * 0.5F;
            const float y = bounds.position.y + bounds.size.y * 0.5F;
            // The warning stays on the figure; its short stroke shows the raised pistol.
            SDL_SetRenderDrawColor(renderer_, 255, 163, 94, 255);
            if (found->aiming && !found->retreating)
            {
                SDL_RenderLine(renderer_, x + facing.x * 10, y + facing.y * 10,
                    x + facing.x * 28, y + facing.y * 28);
            }
            renderWorldLabel(enemyRect.x, enemyRect.y - (found->retreating ? 38.0F : 18.0F), found->retreating ? "FALLING BACK" :
                found->aiming ? "SCAVENGER AIMING" :
                found->reloading ? "SCAVENGER RELOADING" : "ARMED SCAVENGER");
            continue;
        }
        std::size_t frameIndex =
            enemy.currentAnimationFrameIndex();
        if (frameIndex >= kEnemyMoveFrameCount)
        {
            frameIndex = 0;
        }
        const float sourceY =
            enemy.facingDirection() ==
                    EnemyFacingDirection::Left
                ? kEnemyMoveLeftRowY
                : kEnemyMoveRightRowY;
        const float sourceX =
            static_cast<float>(frameIndex) *
            kEnemyMoveSourceFrameWidth;
        SDL_FRect sourceRect{
            sourceX,
            sourceY,
            kEnemyMoveSourceFrameWidth,
            kEnemyMoveSourceFrameHeight};
        if (enemy.attackPhase() == EnemyAttackPhase::OffBalance)
        {
            SDL_RenderTextureRotated(
                renderer_,
                enemyMoveHorizontalTexture_.get(),
                &sourceRect,
                &enemyRect,
                90.0,
                nullptr,
                SDL_FLIP_NONE);
        }
        else
        {
            SDL_RenderTexture(
                renderer_,
                enemyMoveHorizontalTexture_.get(),
                &sourceRect,
                &enemyRect);
        }

        if (!enemy.isDead() && isRunnerEnemyVariant(enemy.variant()))
        {
            SDL_SetRenderDrawColor(renderer_, 230U, 230U, 218U, 255U);
            uiTextRenderer_.render(
                renderer_, enemyRect.x, enemyRect.y - 18.0F, "RUNNER");
        }

        if (enemy.torsoArmor())
        {
            const bool intact = enemy.torsoArmor()->durability > 0;
            const SDL_FRect vest{bounds.position.x + bounds.size.x * 0.20F,
                bounds.position.y + bounds.size.y * 0.29F, bounds.size.x * 0.60F, bounds.size.y * 0.43F};
            SDL_SetRenderDrawColor(renderer_, 48, 58, 62, 255);
            SDL_RenderFillRect(renderer_, &vest);
            SDL_SetRenderDrawColor(renderer_, 220, 215, 175, 255);
            SDL_RenderRect(renderer_, &vest);
            if (intact) {
                SDL_RenderLine(renderer_, vest.x, vest.y + vest.h/2, vest.x + vest.w, vest.y + vest.h/2);
                SDL_RenderLine(renderer_, vest.x + vest.w/2, vest.y, vest.x + vest.w/2, vest.y + vest.h);
            } else {
                SDL_RenderLine(renderer_, vest.x, vest.y, vest.x + vest.w*0.4F, vest.y + vest.h*0.5F);
                SDL_RenderLine(renderer_, vest.x + vest.w*0.6F, vest.y + vest.h*0.5F, vest.x + vest.w, vest.y + vest.h);
            }
            uiTextRenderer_.render(renderer_, enemyRect.x, enemyRect.y - 16,
                intact ? "TORSO ARMOR" : "BROKEN VEST");
        }

        if (enemy.isImpactSlowed())
        {
            SDL_SetRenderDrawColor(
                renderer_,
                255U,
                196U,
                72U,
                255U);
            SDL_RenderRect(renderer_, &enemyRect);
        }
        else if (!enemy.isDead())
        {
            switch (enemy.awarenessState())
            {
            case EnemyAwarenessState::Unaware:
                SDL_SetRenderDrawColor(
                    renderer_, 120U, 132U, 146U, 220U);
                break;
            case EnemyAwarenessState::Alerted:
                if (enemy.tacticalRole() == EnemyTacticalRole::Engage)
                {
                    SDL_SetRenderDrawColor(
                        renderer_, 255U, 76U, 60U, 255U);
                }
                else
                {
                    SDL_SetRenderDrawColor(
                        renderer_, 72U, 190U, 255U, 235U);
                }
                break;
            case EnemyAwarenessState::Searching:
                SDL_SetRenderDrawColor(
                    renderer_, 255U, 152U, 48U, 240U);
                break;
            }
            SDL_RenderRect(renderer_, &enemyRect);
        }

        // Per-enemy text causes texture-cache and draw-call pressure exactly
        // when enemy density is highest. Keep a bounded sample available as
        // diagnostics only while the explicit performance overlay is open.
        if (!enemy.isDead() && developerPerformanceOverlayOpen_ &&
            enemyIndex < 16U)
        {
            const std::string enemyStateText = fmt::format(
                "E{} {} {}",
                enemyIndex + 1U,
                enemyAwarenessStateName(
                    enemy.awarenessState()),
                enemyTacticalRoleName(
                    enemy.tacticalRole()));
            uiTextRenderer_.render(
                renderer_,
                enemyRect.x,
                enemyRect.y - 10.0F,
                enemyStateText.c_str());
        }
    }
    if (const auto carrier = world.visibleLostWeaponCarrier())
    {
        SDL_SetRenderDrawColor(renderer_, 244, 230, 180, 255);
        renderWorldLabel(carrier->position.x, carrier->position.y - 16.0F,
            "LOST WEAPON CARRIER");
    }
}

void App::renderEnemyAttackTelegraphs()
{
    SDL_SetRenderDrawBlendMode(
        renderer_,
        SDL_BLENDMODE_BLEND);

    for (const Enemy &enemy :
         gameSession_.world().enemies())
    {
        if (gameSession_.world().isAlphaRaidWorld() && !gameSession_.world().raidEnemyObservable(enemy.combatTargetId())) continue;
        const std::optional<EnemyAttackType> attackType =
            enemy.attackType();
        if (!attackType.has_value())
        {
            continue;
        }

        const EnemyAttackPhase phase =
            enemy.attackPhase();
        if (*attackType == EnemyAttackType::LowLunge)
        {
            if (const auto corridor = gameSession_.world().lowLungeTelegraph(enemy))
            {
                const auto corners = corridor->corners();
                const std::array<SDL_FPoint, 5> outline{{
                    {corners[0].x, corners[0].y}, {corners[1].x, corners[1].y},
                    {corners[2].x, corners[2].y}, {corners[3].x, corners[3].y},
                    {corners[0].x, corners[0].y}}};
                const Vec2 tip{
                    corridor->origin.x + corridor->direction.x * corridor->reach,
                    corridor->origin.y + corridor->direction.y * corridor->reach};
                const float arrowLength = std::min(14.0F, corridor->reach * 0.25F);
                const Vec2 tail{tip.x - corridor->direction.x * arrowLength,
                                tip.y - corridor->direction.y * arrowLength};
                const Vec2 flank{-corridor->direction.y * arrowLength * 0.55F,
                                  corridor->direction.x * arrowLength * 0.55F};
                SDL_SetRenderDrawColor(renderer_, 255, 162, 80,
                    phase == EnemyAttackPhase::Active ? 255 : 225);
                SDL_RenderLines(renderer_, outline.data(), static_cast<int>(outline.size()));
                SDL_RenderLine(renderer_, corridor->origin.x, corridor->origin.y, tip.x, tip.y);
                SDL_RenderLine(renderer_, tail.x + flank.x, tail.y + flank.y, tip.x, tip.y);
                SDL_RenderLine(renderer_, tail.x - flank.x, tail.y - flank.y, tip.x, tip.y);
                const Rect body = enemy.bounds();
                renderWorldLabel(body.position.x, body.position.y - 16.0F, "LOW LUNGE");
            }
            continue;
        }
        const std::optional<Rect> attackRegion =
            phase == EnemyAttackPhase::Active
                ? enemy.attackHitbox()
                : enemy.attackTelegraphBounds();
        if (!attackRegion.has_value())
        {
            continue;
        }

        Uint8 red{255U};
        Uint8 green{196U};
        Uint8 blue{64U};
        switch (*attackType)
        {
        case EnemyAttackType::Grab:
            red = 30U;
            green = 210U;
            blue = 255U;
            break;
        case EnemyAttackType::Scratch:
        case EnemyAttackType::LowLunge:
            break;
        case EnemyAttackType::Bite:
            red = 255U;
            green = 62U;
            blue = 132U;
            break;
        }

        if (phase == EnemyAttackPhase::OffBalance)
        {
            red = 255U;
            green = 92U;
            blue = 48U;
        }

        Uint8 fillAlpha{50U};
        Uint8 borderAlpha{235U};
        if (phase == EnemyAttackPhase::Active)
        {
            fillAlpha = 112U;
            borderAlpha = 255U;
        }
        else if (phase == EnemyAttackPhase::Recovery)
        {
            fillAlpha = 18U;
            borderAlpha = 90U;
        }
        else if (phase == EnemyAttackPhase::OffBalance)
        {
            fillAlpha = 36U;
            borderAlpha = 220U;
        }

        const SDL_FRect region{
            attackRegion->position.x,
            attackRegion->position.y,
            attackRegion->size.x,
            attackRegion->size.y};
        SDL_SetRenderDrawColor(
            renderer_,
            red,
            green,
            blue,
            fillAlpha);
        SDL_RenderFillRect(renderer_, &region);
        SDL_SetRenderDrawColor(
            renderer_,
            red,
            green,
            blue,
            borderAlpha);
        SDL_RenderRect(renderer_, &region);

        const Rect enemyBounds = enemy.bounds();
        const Vec2 direction = enemy.attackDirection();
        const float centerX =
            enemyBounds.position.x + enemyBounds.size.x / 2.0F;
        const float centerY =
            enemyBounds.position.y + enemyBounds.size.y / 2.0F;
        if (phase != EnemyAttackPhase::OffBalance)
        {
            SDL_RenderLine(
                renderer_,
                centerX,
                centerY,
                centerX + direction.x * 72.0F,
                centerY + direction.y * 72.0F);
        }

        const std::string label = fmt::format(
            "{} {}",
            enemyAttackTypeName(*attackType),
            enemyAttackPhaseName(phase));
        uiTextRenderer_.render(
            renderer_,
            enemyBounds.position.x,
            enemyBounds.position.y - 14.0F,
            label.c_str());
    }

    SDL_SetRenderDrawBlendMode(
        renderer_,
        SDL_BLENDMODE_NONE);
}

void App::renderRaidBloodAir()
{
    const bool field=useRaidVisibilityV6();
    if (field) raidBloodVfx_.drawAir(renderer_,raidVisibilityV6_);
    fieldPixelEffects_.drawAir(renderer_,[&](Vec2 p){
        return field ? raidVisibilityV6_.visiblePoint(p)
                     : gameSession_.world().raidBoundsObservable({p,{1,1}});
    },[&](Vec2 p){
        return field ? raidVisibilityV6_.surfaceVisible(p)
                     : gameSession_.world().raidBoundsObservable({p,{1,1}});
    });
}

void App::renderParticles()
{
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);

    const std::vector<Particle> &particles =
        gameFlow_.state() == GameFlowState::Base
        ? gameFlow_.baseWorld().particles()
        : gameSession_.world().particles();
    for (const Particle &particle : particles)
    {
        const float life = particle.normalizedLifetime();
        const Vec2 center = particle.position();
        const Vec2 velocity = particle.velocity();
        const float speed = std::sqrt(
            velocity.x * velocity.x +
            velocity.y * velocity.y);
        const Vec2 direction =
            std::isfinite(speed) && speed > 0.0F
                                   ? Vec2{
                                         velocity.x / speed,
                                         velocity.y / speed}
                                   : Vec2{};

        const float sparkLength = std::clamp(
            particle.size() * (1.5F + life * 1.5F),
            3.0F,
            12.0F);
        const Uint8 emberAlpha = static_cast<Uint8>(
            std::clamp(life, 0.0F, 1.0F) * 170.0F);
        const Uint8 hotAlpha = static_cast<Uint8>(
            std::clamp(life, 0.0F, 1.0F) * 255.0F);

        SDL_SetRenderDrawColor(renderer_, 255, 72, 8, emberAlpha);
        SDL_RenderLine(
            renderer_,
            center.x - direction.x * sparkLength,
            center.y - direction.y * sparkLength,
            center.x,
            center.y);

        SDL_SetRenderDrawColor(renderer_, 255, 188, 40, hotAlpha);
        SDL_RenderLine(
            renderer_,
            center.x - direction.x * sparkLength * 0.5F,
            center.y - direction.y * sparkLength * 0.5F,
            center.x,
            center.y);

        const float glowSize = std::max(
            2.0F,
            particle.size() * life * 1.6F);
        const SDL_FRect glow{
            center.x - glowSize / 2.0F,
            center.y - glowSize / 2.0F,
            glowSize,
            glowSize};
        SDL_SetRenderDrawColor(renderer_, 255, 112, 12, emberAlpha / 2U);
        SDL_RenderFillRect(renderer_, &glow);

        const float coreSize = std::max(
            1.0F,
            particle.size() * life * 0.55F);
        const SDL_FRect core{
            center.x - coreSize / 2.0F,
            center.y - coreSize / 2.0F,
            coreSize,
            coreSize};
        SDL_SetRenderDrawColor(renderer_, 255, 244, 176, hotAlpha);
        SDL_RenderFillRect(renderer_, &core);
    }

    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
}

void App::renderMedicalWheel()
{
    if (!medicalWheelOpen_)
    {
        if (!throwableWheelOpen_ && !magazineWheelOpen_) {quickWheelEmphasis_ = {};quickWheelVisualIndex_=static_cast<std::size_t>(-1);}
        return;
    }
    renderQuickWheel(UiQuickWheelKind::Medical, medicalWheelOptions_, medicalWheelSelectedIndex_);
}
