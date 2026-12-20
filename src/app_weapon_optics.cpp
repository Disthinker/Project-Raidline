#include "app.h"
#include "town_survival_art.h"
#include "ui_raid_world_viewport.h"

#include <algorithm>
#include <cmath>

#include "ui_weapon_optic_view.h"
#include "ui_raid_illumination.h"

namespace
{
bool selectFullTarget(SDL_Renderer *renderer, SDL_Texture *texture)
{
    return SDL_SetRenderTarget(renderer, texture) &&
        SDL_SetRenderScale(renderer, 1.0F, 1.0F) &&
        SDL_SetRenderViewport(renderer, nullptr) &&
        SDL_SetRenderClipRect(renderer, nullptr);
}
}

WeaponOpticMode App::visibleWeaponOptic() const noexcept
{
    if (!input_.isSecondaryPointerPressed() || !shouldCaptureWorldPointer() || opticAimBlockedUntilRelease_)
        return WeaponOpticMode::None;
    return gameFlow_.state() == GameFlowState::Base
        ? gameFlow_.baseWorld().activeWeaponOptic()
        : gameSession_.world().activeWeaponOptic();
}

const WeaponOpticViewProjection *App::visibleWeaponOpticView() const noexcept
{
    if (!shouldCaptureWorldPointer() || opticAimBlockedUntilRelease_ || selectedThrowable_)
        return nullptr;
    const auto &view = gameFlow_.state() == GameFlowState::Base
        ? gameFlow_.baseWorld().weaponOpticView()
        : gameSession_.world().weaponOpticView();
    return view && view->transitionWeight > 0.0F ? &*view : nullptr;
}

void App::updateWeaponOpticPointerGate()
{
    const bool rightHeld = input_.isSecondaryPointerPressed();
    if (!rightHeld)
        opticAimBlockedUntilRelease_ = false;
    if (!shouldCaptureWorldPointer() || selectedThrowable_)
    {
        opticAimBlockedUntilRelease_ = rightHeld;
        gameSession_.cancelWeaponOptics();
    }
}

bool App::renderWeaponOpticWorld(const WeaponOpticViewProjection &projection,
    bool inBase, Vec2 aim)
{
    if (!ensureIndoorObservationTargets())
        return false;
    SDL_Texture *target = SDL_GetRenderTarget(renderer_);
    SDL_Texture *information = indoorInformationLayer_.get();
    SDL_Texture *composite = indoorShadowMask_.get();
    struct Restore
    {
        SDL_Renderer *renderer;
        SDL_Texture *target, *information, *composite;
        ~Restore()
        {
            selectFullTarget(renderer, target);
            SDL_SetTextureColorMod(information, 255, 255, 255);
            SDL_SetTextureBlendMode(information, SDL_BLENDMODE_NONE);
            SDL_SetTextureBlendMode(composite, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
        }
    } restore{renderer_, target, information, composite};

    const auto view = makeUiWeaponOpticView(projection, aim);
    const Rect visible = view.sceneBounds();
    const Rect worldBounds = projection.worldBounds();
    const bool high = projection.lensRadius > 0.0F;
    const bool opaquePeriphery = view.hasOpaquePeriphery();
    const auto &base = gameFlow_.baseWorld();
    const auto &raid = gameSession_.world();
    const bool needsObservation = inBase || (raid.isAlphaRaidWorld() &&
        (raid.lightConeObservationEnabled() || !raid.inOutdoorRaidSpace()));
    const SDL_Rect viewport = raidWorldDrawingViewport(
        -static_cast<int>(projection.camera.x), -static_cast<int>(projection.camera.y),
        static_cast<int>(std::ceil(worldBounds.size.x)),
        static_cast<int>(std::ceil(worldBounds.size.y)));
    const auto selectScene = [&]
    {
        // sceneBounds already culls world queries. Clip the finished image
        // to the lens once, after all render-target switches.
        return SDL_SetRenderScale(renderer_, projection.scale, projection.scale) &&
               SDL_SetRenderViewport(renderer_, &viewport) &&
               SDL_SetRenderClipRect(renderer_, nullptr);
    };
    const auto drawOwnAvatar = [&]
    {
        if (!selectScene())
            return false;
        if (inBase)
            renderPlayerAvatar(base.playerPosition(), base.playerSize(), base.playerMotionFrame(),true);
        else
            renderPlayer();
        return true;
    };

    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
    if (opaquePeriphery)
    {
        if (!selectFullTarget(renderer_, target))
            return false;
        SDL_SetRenderDrawColor(renderer_, 0, 0, 0, 255);
        if (!SDL_RenderClear(renderer_))
            return false;
    }
    if (!selectFullTarget(renderer_, composite)) return false;
    // The same texture serves as the ordinary view's translucent shade.
    // The lens samples a complete, opaque pixel-art scene instead.
    if (!SDL_SetTextureAlphaMod(composite, 255) ||
        !SDL_SetTextureScaleMode(composite, SDL_SCALEMODE_NEAREST)) return false;
    SDL_SetRenderDrawColor(renderer_, 17, 20, 18, 255);
    if (!SDL_RenderClear(renderer_) || !selectScene()) return false;

    // Paint the world exactly once. The observation texture below contains
    // only gameplay-controlled information, never a second copy of the map.
    const bool v6 = !inBase && useRaidVisibilityV6();
    if (inBase) {
        renderBaseWorldScene(visible, true, false);
    } else {
        if (v6) prepareRaidVisibilityV6(visible);
        renderBackground(true, false, visible, v6);
        renderBallisticBlockers(false, visible, v6);
        renderRaidTerrainLighting(visible, v6);
        if (v6) {
            renderAlphaRaidLoot(true);
        } else {
            renderStorageCabinet();
            renderGroundItems();
        }
        renderRaidSpacePortal(v6);
        renderRaidUrbanWildlife(visible, v6);
    }

    if (needsObservation) {
        if (!selectFullTarget(renderer_, information)) return false;
        SDL_SetRenderDrawColor(renderer_, 0, 0, 0, 0);
        if (!SDL_RenderClear(renderer_) || !selectScene()) return false;
    }
    // A direct outdoor pass has no observation mask. Share the exact clip
    // used for compositing when an information layer is present.
    const auto *observation = needsObservation
        ? (inBase ? &base.observation() : &raid.raidObservation()) : nullptr;
    if (inBase) renderBaseWorldActivity(visible, false);
    else renderRaidOpticActivity(observation);
    if (observation) {
        if (!selectFullTarget(renderer_, composite) ||
            !SDL_SetTextureBlendMode(information, SDL_BLENDMODE_BLEND) ||
            !drawUiWeaponOpticObservation(renderer_, information, view, *observation) ||
            !selectScene()) return false;
    }

    if (inBase) {
        TownSurvivalArt::sealHidden(renderer_,base.townRoom(),base.observation().observer);
        renderBaseLandmarks(visible, true);
    } else {
        renderRaidBloodAir();
        if (observation && smokeScreenVfx_.active()) {
            // The far side retains smoke after a door shuts. Clip the finished
            // smoke pixels, including a supply-free tail, to this frame's view.
            // Reuse the consumed information target with an opaque background
            // so smoke is blended once and stays above the airborne effects.
            if (!selectFullTarget(renderer_, information) ||
                !SDL_SetTextureBlendMode(composite, SDL_BLENDMODE_NONE) ||
                !SDL_RenderTexture(renderer_, composite, nullptr, nullptr) ||
                !selectScene()) return false;
            renderRaidSmokeCover(visible);
            if (!selectFullTarget(renderer_, composite) ||
                !SDL_SetTextureBlendMode(information, SDL_BLENDMODE_NONE) ||
                !drawUiWeaponOpticObservation(renderer_, information, view, *observation) ||
                !selectScene()) return false;
        } else {
            renderRaidSmokeCover(visible);
        }
        if (v6) renderRaidSearchMenu(true);
    }
    if (high && !drawOwnAvatar()) return false;
    if (!selectFullTarget(renderer_, target) ||
        !SDL_SetTextureBlendMode(composite, SDL_BLENDMODE_NONE) ||
        !drawUiWeaponOpticLens(renderer_, composite, view)) return false;
    if (!high && !drawOwnAvatar()) return false;
    if (lightingConsoleEnabled_ && muzzleCross_) {
        if (!selectFullTarget(renderer_, target)) return false;
        renderMuzzleCross(&view);
    }
    return true;
}

void App::renderRaidOpticActivity(const RaidVisibilityProjection *clip)
{
    renderRaidFireZones(clip);
    renderRaidAlarmDevices();
    renderExtractionPoint();
    renderNightRendezvousWorld();
    if (gameSession_.profile().pendingRaid) renderRaidCredentialDocuments();
    renderEnemyAttackTelegraphs();
    renderEnemies();
    renderMeleeSwing(gameSession_.world().melee());
    renderShotPresentations();
    renderShotFeedbackPresentations();
    renderParticles();
    renderNoiseDecoyWorld();
}

void App::clearUnavailableOpticView()
{
    SDL_SetRenderDrawColor(renderer_, 17, 20, 18, 255);
    SDL_RenderClear(renderer_);
    uiMessage_ = "RAID OBSERVATION UNAVAILABLE";
}
