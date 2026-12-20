#include "app.h"
#include "app_view_support.h"
#include "ui_field_canvas.h"
#include "ui_raid_world_viewport.h"
#include "authored_player_sprite.h"
#include "ui_raid_illumination.h"
#include "content_registry.h"
#include "profile_container_presentation.h"
#include "raid_tactical_map_presentation.h"
#include <algorithm>
#include <cmath>

using namespace raidline::view;

bool App::ensureIndoorObservationTargets()
{
    if (!renderer_)
        return false;
    if (!indoorInformationLayer_.valid())
        indoorInformationLayer_ = Texture{SDL_CreateTexture(
            renderer_, SDL_PIXELFORMAT_RGBA8888, SDL_TEXTUREACCESS_TARGET,
            kWindowWidth, kWindowHeight)};
    if (!indoorShadowMask_.valid())
        indoorShadowMask_ = Texture{SDL_CreateTexture(
            renderer_, SDL_PIXELFORMAT_RGBA8888, SDL_TEXTUREACCESS_TARGET,
            kWindowWidth, kWindowHeight)};
    return indoorInformationLayer_.valid() && indoorShadowMask_.valid() &&
           SDL_SetTextureBlendMode(indoorInformationLayer_.get(),
                                   SDL_BLENDMODE_NONE) &&
           SDL_SetTextureBlendMode(indoorShadowMask_.get(),
                                   SDL_BLENDMODE_BLEND) &&
           SDL_SetTextureScaleMode(indoorInformationLayer_.get(),
                                   SDL_SCALEMODE_NEAREST);
}

bool App::useRaidVisibilityV6() const noexcept
{
    return gameSession_.world().isAlphaRaidWorld();
}

float App::raidTerrainBrightness() const
{
    if (lightingConsoleEnabled_ && gameSession_.developerLightingPreset())
        return lightingConsoleAmbient_;
    return uiTerrainAmbient(gameSession_.world().spaceLightEnvironment());
}

void App::prepareRaidVisibilityV6(Rect visible)
{
    const auto &world = gameSession_.world();
    const auto &observation = world.raidObservation();
    const auto &player = world.player();
    const auto p = player.position();
    const Vec2 center{p.x+player.size()*0.5F,p.y+player.size()*0.5F};
    const float brightness = raidTerrainBrightness();
    const auto field = playerVisibilityField(center, world.weaponAimWorldPosition(),
        player.facingDirection(), brightness, world.weaponLightReach(), world.weaponLightWalls());
    raidVisibilityV6_.prepare(field,world.raidPresentationBlockers(),observation.smoke,
        brightness,visible,observation.geometryRevision,world.activeRaidSpaceId().value(),
        nullptr,observation.illumination);
}

void App::renderRaidTerrainLighting(Rect visible, bool fieldPrepared)
{
    const auto &world = gameSession_.world();
    const bool trial = lightingConsoleEnabled_ && gameSession_.developerLightingPreset().has_value();
    const bool v6 = useRaidVisibilityV6();
    if (v6) {
        if (!fieldPrepared) prepareRaidVisibilityV6(visible);
        raidBloodVfx_.drawGround(renderer_,visible,raidVisibilityV6_);
    }
    const auto &player=world.player();
    const auto p=player.position();
    const Vec2 center{p.x+player.size()*.5F,p.y+player.size()*.5F};
    fieldPixelEffects_.drawGround(renderer_,center,[&](Vec2 p) {
        if (p.x<visible.position.x || p.x>=visible.position.x+visible.size.x ||
            p.y<visible.position.y || p.y>=visible.position.y+visible.size.y) return false;
        return v6 ? raidVisibilityV6_.visiblePoint(p) : world.raidBoundsObservable({p,{1,1}});
    },world.raidPresentationBlockers(),[&](Vec2 p){
        return v6 ? raidVisibilityV6_.surfaceVisible(p) : world.raidBoundsObservable({p,{1,1}});
    });
    if (world.inOutdoorRaidSpace()) drawRaidEnvironment(visible, v6, false);
    if (v6) raidBloodVfx_.drawSettledInfected(renderer_,raidVisibilityV6_);
    hybridGroundFire_.drawGround(renderer_,world.raidPresentationBlockers(),[&](Vec2 point) {
        if (point.x<visible.position.x-64.F || point.x>visible.position.x+visible.size.x+64.F ||
            point.y<visible.position.y-64.F || point.y>visible.position.y+visible.size.y+64.F) return false;
        return v6 ? raidVisibilityV6_.visiblePoint(point) : world.raidBoundsObservable({point,{1,1}});
    });
    drawUiTerrainAmbient(renderer_, visible, raidTerrainBrightness());
    if (world.weaponLightReach() > 0 && world.isAlphaRaidWorld())
    {
        weaponFlashlight_.draw(renderer_, center, world.weaponAimWorldPosition(), player.facingDirection(),
                              world.weaponLightReach(), world.weaponLightWalls());
        if (!world.inOutdoorRaidSpace()) drawRaidEnvironment(visible, v6, true);
    }
    drawUiThrownIllumination(renderer_, world.thrownIlluminationBackgroundObservations(), visible,
                             world.thrownIlluminationGlareSeconds(), flareLightPower());
    renderFireLighting(visible, raidTerrainBrightness(), false, v6 ? &raidVisibilityV6_ : nullptr);
    if (v6) {
        renderMuzzleLighting(raidTerrainBrightness(), world.weaponLightWalls(), &raidVisibilityV6_);
        raidVisibilityV6_.drawVeil(renderer_);
    } else {
        renderMuzzleLighting(raidTerrainBrightness(), world.weaponLightWalls(), nullptr);
    }
    if (trial) renderLightingConsoleDiagnostics();
}

bool App::renderIndoorInformationLayer(const SDL_Rect &worldViewport, bool fieldPrepared)
{
    if (!ensureIndoorObservationTargets())
        return false;
    SDL_Texture *originalTarget = SDL_GetRenderTarget(renderer_);
    SDL_Rect originalViewport{}, originalClip{};
    SDL_GetRenderViewport(renderer_, &originalViewport);
    const bool viewportSet = SDL_RenderViewportSet(renderer_);
    const bool clipSet = SDL_RenderClipEnabled(renderer_);
    SDL_GetRenderClipRect(renderer_, &originalClip);
    SDL_BlendMode originalBlend{};
    SDL_GetRenderDrawBlendMode(renderer_, &originalBlend);
    Uint8 r{}, g{}, b{}, a{};
    SDL_GetRenderDrawColor(renderer_, &r, &g, &b, &a);
    struct Restore
    {
        SDL_Renderer *renderer;
        SDL_Texture *target;
        SDL_Rect viewport, clip;
        bool viewportSet, clipSet;
        SDL_BlendMode blend;
        Uint8 r, g, b, a;
        ~Restore()
        {
            SDL_SetRenderTarget(renderer, target);
            SDL_SetRenderViewport(renderer, viewportSet ? &viewport : nullptr);
            SDL_SetRenderClipRect(renderer, clipSet ? &clip : nullptr);
            SDL_SetRenderDrawBlendMode(renderer, blend);
            SDL_SetRenderDrawColor(renderer, r, g, b, a);
        }
    } restore{renderer_,
              originalTarget,
              originalViewport,
              originalClip,
              viewportSet,
              clipSet,
              originalBlend,
              r,
              g,
              b,
              a};

    const auto &view = gameSession_.world().raidObservation();
    std::vector<SDL_Vertex> vertices;
    std::vector<int> indices;
    const Rect screenWorld{
        {-static_cast<float>(worldViewport.x),
         -static_cast<float>(worldViewport.y)},
        {static_cast<float>(kWindowWidth), static_cast<float>(kWindowHeight)}};
    if (view.valid)
        for (std::size_t i = 0; i < view.boundary.size(); ++i)
        {
            const auto polygon = clipRaidVisibilityTriangle(
                view.observer, view.boundary[i],
                view.boundary[(i + 1) % view.boundary.size()], screenWorld);
            if (polygon.size() < 3)
                continue;
            const int first = static_cast<int>(vertices.size());
            for (auto p : polygon)
            {
                const SDL_FPoint screen{
                    p.x + static_cast<float>(worldViewport.x),
                    p.y + static_cast<float>(worldViewport.y)};
                vertices.push_back(
                    {screen,
                     {1, 1, 1, 1},
                     {std::clamp(screen.x / static_cast<float>(kWindowWidth),
                                 0.0F, 1.0F),
                      std::clamp(screen.y / static_cast<float>(kWindowHeight),
                                 0.0F, 1.0F)}});
            }
            for (int j = 1; j + 1 < static_cast<int>(polygon.size()); ++j)
            {
                indices.push_back(first);
                indices.push_back(first + j);
                indices.push_back(first + j + 1);
            }
        }
    for (const auto &triangle : clipUiIlluminatedObservation(view, screenWorld))
    {
        for (const auto p : triangle)
        {
            const SDL_FPoint pixel{p.x + worldViewport.x, p.y + worldViewport.y};
            indices.push_back(static_cast<int>(vertices.size()));
            vertices.push_back({pixel, {1, 1, 1, 1},
                {std::clamp(pixel.x / kWindowWidth, 0.0F, 1.0F),
                 std::clamp(pixel.y / kWindowHeight, 0.0F, 1.0F)}});
        }
    }
    // The v6 veil is already in the terrain. Only the legacy pass samples
    // the shadow mask. Optics still use this target for their own composite.
    const bool v6 = useRaidVisibilityV6();
    // SDL retains per-target scale until the first ordinary frame after zoom.
    if (!SDL_SetRenderTarget(renderer_, indoorShadowMask_.get()) ||
        !SDL_SetRenderScale(renderer_, 1.0F, 1.0F))
        return false;
    if (!v6)
    {
        SDL_SetRenderViewport(renderer_, nullptr);
        SDL_SetRenderClipRect(renderer_, nullptr);
        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
        SDL_SetRenderDrawColor(renderer_, 0, 0, 0, 255);
        SDL_RenderClear(renderer_);
        auto maskVertices = vertices;
        for (auto &vertex : maskVertices)
            vertex.color = {0, 0, 0, 0};
        if (!indices.empty() &&
            !SDL_RenderGeometry(renderer_, nullptr, maskVertices.data(),
                                static_cast<int>(maskVertices.size()),
                                indices.data(), static_cast<int>(indices.size())))
            return false;
    }

    if (!SDL_SetRenderTarget(renderer_, indoorInformationLayer_.get()) ||
        !SDL_SetRenderScale(renderer_, 1.0F, 1.0F))
        return false;
    SDL_SetRenderViewport(renderer_, nullptr);
    SDL_SetRenderClipRect(renderer_, nullptr);
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(renderer_, 0, 0, 0, 0);
    SDL_RenderClear(renderer_);
    SDL_SetRenderViewport(renderer_, &worldViewport);
    // An opaque copy of the original background preserves straight-alpha
    // sprites/effects exactly; clipping the finished pixels avoids blending
    // their alpha a second time and works on the software renderer too.
    const bool previouslyDeferred = deferWorldLabels_;
    deferWorldLabels_ = true;
    deferredWorldLabels_.clear();
    if (v6 && !fieldPrepared) prepareRaidVisibilityV6(screenWorld);
    renderBackground(true, false, screenWorld, v6);
    renderExtractionPoint();
    renderNightRendezvousWorld();
    renderRaidSpacePortal(v6);
    renderBallisticBlockers(false, screenWorld, v6);
    renderRaidTerrainLighting(screenWorld, v6);
    // Fade fire inside this frame's silhouette before the final hard clip.
    renderRaidFireZones(&view);
    renderRaidAlarmDevices();
    renderAlphaRaidLoot();
    if (v6) renderAlphaRaidLoot(true);
    renderRaidUrbanWildlife(screenWorld, v6);
    renderEnemyAttackTelegraphs();
    renderEnemies();
    renderShotPresentations();
    renderShotFeedbackPresentations();
    renderParticles();
    renderNoiseDecoyWorld();
    // Text belongs above the observed actors, inside this same information
    // layer. Its original cone/wall mask still clips the completed pixels.
    for (const auto &label : deferredWorldLabels_)
        uiFinalWorldLabel(renderer_, uiTextRenderer_, label.position.x,
                          label.position.y, label.text);
    deferredWorldLabels_.clear();
    deferWorldLabels_ = previouslyDeferred;
    renderRaidSmokeCover(screenWorld);

    if (!SDL_SetRenderTarget(renderer_, originalTarget))
        return false;
    SDL_SetRenderViewport(renderer_, nullptr);
    SDL_SetRenderClipRect(renderer_, nullptr);
    SDL_Rect screenClip = originalClip;
    screenClip.x += originalViewport.x;
    screenClip.y += originalViewport.y;
    SDL_SetRenderClipRect(renderer_, clipSet ? &screenClip : nullptr);
    if (!v6)
    {
        SDL_SetTextureAlphaMod(indoorShadowMask_.get(), kUiObservationShadeAlpha);
        if (!SDL_RenderTexture(renderer_, indoorShadowMask_.get(), nullptr, nullptr))
            return false;
    }
    if (!indices.empty() &&
        !SDL_RenderGeometry(renderer_, indoorInformationLayer_.get(),
                            vertices.data(), static_cast<int>(vertices.size()),
                            indices.data(), static_cast<int>(indices.size())))
        return false;
    // Static portal labels are information about the layout, not hidden actors.
    SDL_SetRenderViewport(renderer_, &worldViewport);
    SDL_SetRenderClipRect(renderer_, clipSet ? &originalClip : nullptr);
    renderRaidSpacePortal(v6);
    return true;
}

void App::renderUnscopedRaidWorld()
{
    const Vec2 cameraOffset = raidWorldCameraOffset();
    const Vec2 shakePixels = raidWorldScreenShakePixels();
    const SDL_Rect worldViewport = raidWorldDrawingViewport(
        static_cast<int>(std::lround(shakePixels.x - cameraOffset.x)),
        static_cast<int>(std::lround(shakePixels.y - cameraOffset.y)), kWindowWidth, kWindowHeight);
    const bool worldIsTranslated = worldViewport.x != 0 || worldViewport.y != 0;
    if (worldIsTranslated)
    {
        // Keep only the inexpensive ground layer underneath camera and
        // screen-shake translation so viewport edges never expose black
        // strips. Outdoor details are queried and drawn once in world space.
        renderBackground(false);
        static_cast<void>(SDL_SetRenderViewport(renderer_, &worldViewport));
    }
    const bool smoke = activeRaidSmoke();
    const Rect visible{{-static_cast<float>(worldViewport.x), -static_cast<float>(worldViewport.y)},
        {static_cast<float>(kWindowWidth), static_cast<float>(kWindowHeight)}};
    const bool v6 = useRaidVisibilityV6();
    if (v6) prepareRaidVisibilityV6(visible);
    renderBackground(true, smoke && !v6, visible, v6);
    if (!smoke) renderExtractionPoint();
    renderRaidSpacePortal(v6);
    renderBallisticBlockers(smoke && !v6, visible, v6);
    renderRaidTerrainLighting(visible, v6);
    if (!gameSession_.world().isAlphaRaidWorld())
    {
        renderStorageCabinet();
    }

    const bool indoorVisibility = gameSession_.world().isAlphaRaidWorld() &&
        (gameSession_.world().lightConeObservationEnabled() || !gameSession_.world().inOutdoorRaidSpace());
    if (v6) {
        renderAlphaRaidLoot(true);
        renderRaidUrbanWildlife(visible, true);
    }
    if (indoorVisibility)
    {
        if (!renderIndoorInformationLayer(worldViewport, v6))
        {
            uiMessage_ = "RAID OBSERVATION UNAVAILABLE";
            SDL_LogError(SDL_LOG_CATEGORY_RENDER,
                         "Indoor observation failed: %s", SDL_GetError());
        }
        else
        {
            // Only observed, accessible sources can produce a prompt. Draw it
            // once above nearby actors so they cannot erase individual glyphs.
            renderRaidSearchMenu(v6);
        }
    }
    else
    {
        // 地面物品位于角色与敌人下层。
        renderRaidFireZones();
        renderRaidAlarmDevices();
        if (gameSession_.world().isAlphaRaidWorld())
        {
            renderNightRendezvousWorld();
            renderAlphaRaidLoot();
        }
        else
        {
            renderGroundItems();
        }

        if (!v6) renderRaidUrbanWildlife(visible);
        renderEnemyAttackTelegraphs();
        renderEnemies();
        if (v6) renderRaidSearchMenu(true);
        const bool repaintAvatar=smoke || smokeScreenVfx_.active();
        renderPlayer(!repaintAvatar);
        renderShotPresentations();
        renderShotFeedbackPresentations();
        renderParticles();
        renderNoiseDecoyWorld();
        renderRaidBloodAir();
        if (repaintAvatar) {
            renderRaidSmokeCover(visible);
            renderPlayer();
        }
    }

    if (indoorVisibility) {
        renderRaidBloodAir();
        renderPlayer(); // Own avatar is never hidden by its observation cone.
    }
    renderMeleeSwing(gameSession_.world().melee());
    if (!inventoryOverlayState_.isOpen() && !tacticalMapOpen_ && !quickWheelOpen() &&
        !pauseMenu_.isOpen())
        renderFieldIntelligenceContact();

    renderMuzzleCross();

    // Crosshair and every UI/modal layer stay in stable screen coordinates;
    // screen shake therefore cannot alter aiming or inventory interaction.
    if (worldIsTranslated)
    {
        static_cast<void>(SDL_SetRenderViewport(renderer_, nullptr));
    }
}

void App::renderRaidWorldForPresentation()
{
    const auto size = gameSession_.world().raidSpaceWorldSize();
    int outputWidth{}, outputHeight{};
    SDL_GetCurrentRenderOutputSize(renderer_, &outputWidth, &outputHeight);
    const float scale = std::min(float(outputWidth) / kWindowWidth,
                                 float(outputHeight) / kWindowHeight);
    // On a scaled window even a visible-only translated viewport can begin
    // outside D3D11's signed coordinate range at the far edge of the map.
    // Composite only the world at its logical resolution in that case.
    const bool needsLogicalTarget = !SDL_GetRenderTarget(renderer_) &&
        (outputWidth!=kWindowWidth || outputHeight!=kWindowHeight ||
         std::max(size.x, size.y) * scale >= 32767.0F);
    bool onLogicalTarget = false;
    if (needsLogicalTarget)
    {
        if (!largeRaidScene_.valid())
        {
            largeRaidScene_ = Texture{SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_RGBA8888,
                SDL_TEXTUREACCESS_TARGET, kWindowWidth, kWindowHeight)};
            if (largeRaidScene_.valid())
            {
                SDL_SetTextureScaleMode(largeRaidScene_.get(), SDL_SCALEMODE_NEAREST);
                SDL_SetTextureBlendMode(largeRaidScene_.get(), SDL_BLENDMODE_NONE);
            }
        }
        onLogicalTarget = largeRaidScene_.valid() && SDL_SetRenderTarget(renderer_, largeRaidScene_.get());
        if (onLogicalTarget)
        {
            SDL_SetRenderDrawColor(renderer_, 0, 0, 0, 255);
            SDL_RenderClear(renderer_);
        }
    }
    if (const auto *optic = visibleWeaponOpticView())
    {
        const auto &world = gameSession_.world();
        if (!renderWeaponOpticWorld(*optic, false,
                                   world.weaponAimWorldPosition()))
            clearUnavailableOpticView();
    }
    else
    {
        renderUnscopedRaidWorld();
    }
    if (onLogicalTarget)
    {
        SDL_SetRenderTarget(renderer_, nullptr);
        SDL_RenderTexture(renderer_, largeRaidScene_.get(), nullptr, nullptr);
    }
}

void App::renderRaidScreen()
{
    bool wheelBackdrop=quickWheelOpen();
    if(wheelBackdrop && !quickWheelBackdrop_.begin(renderer_)) {
        if (gameSession_.tacticalDeviceWheelOpen()) gameSession_.cancelWeaponLightInput();
        medicalWheelOpen_=false;medicalWheelOptions_.clear();cancelThrowableUi();cancelMagazineWheel();
        uiMessage_="QUICK WHEEL BACKDROP UNAVAILABLE";wheelBackdrop=false;
        SDL_LogError(SDL_LOG_CATEGORY_RENDER,"Quick wheel backdrop: %s",SDL_GetError());
    }
    renderRaidWorldForPresentation();
    if(wheelBackdrop) {
        if(!quickWheelBackdrop_.compose()) {
            if (gameSession_.tacticalDeviceWheelOpen()) gameSession_.cancelWeaponLightInput();
            medicalWheelOpen_=false;medicalWheelOptions_.clear();cancelThrowableUi();cancelMagazineWheel();
            uiMessage_="QUICK WHEEL BACKDROP UNAVAILABLE";
            SDL_LogError(SDL_LOG_CATEGORY_RENDER,"Quick wheel filter: %s",SDL_GetError());
        } else {
            renderMedicalWheel();
            if(magazineWheelOpen_)renderQuickWheel(UiQuickWheelKind::Magazine,magazineWheelOptions_,magazineWheelSelectedIndex_);
            if(throwableWheelOpen_)renderQuickWheel(UiQuickWheelKind::Throwable,throwableWheelOptions_,throwableWheelSelected_);
            if (gameSession_.tacticalDeviceWheelOpen()) renderTacticalDeviceWheel();
        }
        return;
    }
    renderAimCrosshair();
    renderCombatFeedback();
    renderMeleeStatus();
    renderRaidTacticalMap();

    // 背包覆盖层显示在游戏世界上方。
    renderInventoryOverlay();
    renderMedicalWheel();
    renderThrowableUi();

    if (gameSession_.world().raidSession().isTerminal() ||
        gameFlow_.state() == GameFlowState::RaidResult)
    {
        renderStashOverlay();
    }

    // Player HUD consumes current public projections; diagnostics use F9.
    renderDebugText();
    renderFieldIntelligenceTrade();
    renderFireSupportOrders();
}
