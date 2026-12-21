#include "app.h"
#include "gun_catalog.h"
#include "ui_field_item_info.h"
#include "ui_town_survival.h"
#include "vfx_town_survival.h"
#include "town_survival_art.h"
#include "app_view_support.h"
#include "ui_field_canvas.h"
#include "ui_pixel_font.h"
#include "authored_player_sprite.h"
#include "content_registry.h"
#include "developer_range_panel.h"
#include "frame_timing.h"
#include "raid_tactical_map_presentation.h"
#include <SDL3_image/SDL_image.h>
#include <fmt/core.h>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <utility>
#include <array>
#include <string>

using namespace raidline::view;

namespace {
bool loadTexture(
    SDL_Renderer *renderer,
    const std::string &path,
    bool useNearestScaling,
    Texture &destination)
{
    Texture loaded{
        IMG_LoadTexture(
            renderer,
            path.c_str())};

    if (!loaded.valid())
    {
        fmt::print(
            "IMG_LoadTexture failed for '{}': {}\n",
            path,
            SDL_GetError());

        return false;
    }

    if (
        useNearestScaling &&
        !SDL_SetTextureScaleMode(
            loaded.get(),
            SDL_SCALEMODE_NEAREST))
    {
        fmt::print(
            "SDL_SetTextureScaleMode failed "
            "for '{}': {}\n",
            path,
            SDL_GetError());

        return false;
    }

    destination =
        std::move(loaded);

    return true;
}
} // namespace

App::App()
    : gameSession_{gameFlow_.gameSession()}
{
}

bool App::loadTextures()
{
    const char *basePath =
        SDL_GetBasePath();

    if (basePath == nullptr)
    {
        fmt::print(
            "SDL_GetBasePath failed: {}\n",
            SDL_GetError());

        return false;
    }

    fmt::print(
        "basePath: {}\n",
        basePath);

    const std::string assetRoot =
        std::string{basePath} +
        "assets/";

    frontierSurfaceArt_.load(renderer_, assetRoot); // Optional pack for new Frontier sorties.
    searchBoxArt_.load(renderer_, std::filesystem::u8path(assetRoot));
    const auto supplyRoot = std::filesystem::u8path(assetRoot) / "maps/town_supply/v1";
    survivalArt_=std::make_shared<TownSurvivalArt>();
    if (!survivalArt_->load(renderer_,std::filesystem::u8path(assetRoot)/"maps/town_survival/v1/art")) return false;
    survivalVfx_=std::make_shared<VfxTownSurvival>();
    if (!townSupplyArt_.load(renderer_, supplyRoot / "art") ||
        !townSupplyWeather_.load(renderer_, supplyRoot)) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,"Required store art unavailable: %s",SDL_GetError());
        return false;
    }
    if (!frontierRoadArt_.load(renderer_, assetRoot))
        return false;
    const std::string backgroundPath =
        assetRoot +
        defaultV0MapDefinition()
            .backgroundTexturePath;

    const std::string scavengerIdlePath =
        assetRoot +
        "characters/"
        "protagonist_left_minimal_256x320.png";

    const std::string scavengerMovePath =
        assetRoot +
        "characters/player/default/"
        "player_default_move_horizontal_6f_1536x640.png";

    const std::string enemyMoveHorizontalPath =
        assetRoot +
        "characters/enemy/default/"
        "enemy_default_move_horizontal_6f_1536x640.png";

    // 所有资源先加载到局部 RAII 对象。
    // 任意一步失败时，不会留下半完成的 App 状态。
    Texture backgroundTexture;
    Texture scavengerIdleTexture;
    Texture scavengerMoveTexture;
    Texture enemyMoveHorizontalTexture;

    std::array<Texture, itemCount()>
        worldItemTextures{};

    std::array<Texture, itemCount()>
        inventoryItemTextures{};

    if (!loadTexture(
            renderer_,
            backgroundPath,
            false,
            backgroundTexture))
    {
        return false;
    }

    Texture playerAtlas = loadPlayerAtlas(renderer_, std::filesystem::u8path(assetRoot));
    if (!playerAtlas.valid())
    {
        fmt::print("Could not load the 512x768 player atlas '{}{}': {}\n",
                   assetRoot, kPlayerAtlasPath, SDL_GetError());
        return false;
    }
    if (!gunsmithArt_.load(renderer_, std::filesystem::u8path(assetRoot) / "gunsmith/v1"))
        return false;
    if (!gunsmithArt_.loadNative39(std::filesystem::u8path(assetRoot) / "gunsmith/native39")) return false;
    gunsmithArt_.loadHeldScalePilot(renderer_, std::filesystem::u8path(assetRoot) / "gunsmith/held_scale_pilot_v1");
    if (!muzzleVfx_.load(renderer_, std::filesystem::u8path(assetRoot) / "vfx/player_muzzle_v43")) return false;
    if (!explosionSmoke_.load(std::filesystem::u8path(assetRoot) / "vfx/explosion_smoke_c_v1"))
        SDL_Log("Explosion smoke C artwork unavailable");
    if (!hybridGroundFire_.load(renderer_,std::filesystem::u8path(assetRoot)/"vfx/hybrid_fire_v1"))
        return false;
    const auto fieldArt=std::filesystem::u8path(assetRoot)/"vfx/four_effects_v1";
    if (!fieldPixelEffects_.load(fieldArt/"casings.png",renderer_) ||
        !raidBloodVfx_.loadHeadPools(fieldArt/"head-pools.bin") ||
        !raidBloodVfx_.loadSettledInfected(renderer_,fieldArt/"settled-infected.png")) return false;
    AuthoredWeaponLayer playerWeaponLayer;
    if (!playerWeaponLayer.load(renderer_, std::filesystem::u8path(assetRoot)))
    {
        fmt::print("Could not load authored player weapon art: {}\n", SDL_GetError());
        return false;
    }
    if (!loadTexture(renderer_, scavengerIdlePath, false, scavengerIdleTexture))
        return false;

    if (!loadTexture(
            renderer_,
            scavengerMovePath,
            true,
            scavengerMoveTexture))
    {
        return false;
    }

    if (!loadTexture(
            renderer_,
            enemyMoveHorizontalPath,
            true,
            enemyMoveHorizontalTexture))
    {
        return false;
    }

    const ItemDefinitionCatalog &definitions =
        itemDefinitions();

    for (
        std::size_t index = 0;
        index < definitions.size();
        ++index)
    {
        const ItemDefinition &definition =
            definitions[index];

        if (!definition.visualAssetsPublished)
        {
            continue;
        }

        const std::string worldPath =
            assetRoot +
            std::string{
                definition.worldTexturePath};

        const std::string inventoryPath =
            assetRoot +
            std::string{
                definition.inventoryTexturePath};

        if (!loadTexture(
                renderer_,
                worldPath,
                true,
                worldItemTextures[index]))
        {
            return false;
        }

        inventoryItemTextures[index]=loadInventoryTexture(renderer_,std::filesystem::u8path(inventoryPath));
        if (!inventoryItemTextures[index].valid())
        {
            return false;
        }
    }

    std::map<ItemDefinitionId, Texture> catalogIcons, worldIcons;
    for (const auto &item : publishedContentRegistry().items())
    {
        if (!item.visualAssetsPublished || legacyItemId(item.definitionId) ||
            (!item.weaponUse && !item.weaponComponent && !gun39::isExpansion(item.definitionId.value())))
            continue;
        auto icon = loadInventoryTexture(renderer_,
            std::filesystem::u8path(assetRoot + item.inventoryTexturePath));
        auto world = loadInventoryTexture(renderer_,
            std::filesystem::u8path(assetRoot + item.worldTexturePath));
        if (!icon.valid() || !world.valid()) return false;
        catalogIcons.emplace(item.definitionId, std::move(icon));
        worldIcons.emplace(item.definitionId, std::move(world));
    }
    if (!ui_town_survival::loadInventoryIcons(renderer_,std::filesystem::u8path(assetRoot),catalogIcons))
        return false;
    // Inventory art follows definition identity. The world set is independent.
    const auto economy = std::filesystem::u8path(assetRoot) / "items/town_economy_v1";
    const auto inventoryRoot = economy / "inventory_r4";
    for (const auto &item : publishedContentRegistry().items()) {
        const auto &id = item.definitionId;
        if (item.category == ItemCategory::Weapon || item.category == ItemCategory::WeaponComponent || gun39::isExpansion(id.value())) continue;
        const auto path = inventoryRoot / (std::string{id.value()} + ".png");
        auto icon = loadInventoryTexture(renderer_, path);
        if (!icon.valid() ||
            icon.get()->w != ui_field_item_info::inventoryCellPixels * item.inventoryWidthCells ||
            icon.get()->h != ui_field_item_info::inventoryCellPixels * item.inventoryHeightCells)
            return SDL_SetError("Missing or mismatched inventory icon for %s", path.filename().string().c_str());
        catalogIcons.insert_or_assign(id,std::move(icon));
    }
    for (std::string name : {"industrial_fasteners","cleaning_supplies","electronics"}) {
        const ItemDefinitionId id{"item.loot." + name};
        auto world = loadInventoryTexture(renderer_,economy/(name+"_world.png"));
        if (!world.valid()) return false;
        worldIcons.emplace(id,std::move(world));
    }
    catalogWeaponIcons_ = std::move(catalogIcons);
    catalogWorldIcons_ = std::move(worldIcons);

    // 所有资源全部成功后，统一提交到 App 成员。
    backgroundTexture_ =
        std::move(backgroundTexture);

    playerAtlas_ = std::move(playerAtlas);
    playerWeaponLayer_ = std::move(playerWeaponLayer);
    assetRoot_ = std::filesystem::u8path(assetRoot);
    fieldKit_ = UiFieldCanvas::create(renderer_, assetRoot_);
    if (fieldKit_ && !uiTextRenderer_.loadPixelFont(assetRoot_ / UiPixelFont::asset))
        fieldKit_.reset();
    fieldKitLegacy_ = SDL_getenv("RAIDLINE_LEGACY_STORAGE") &&
        std::string_view{SDL_getenv("RAIDLINE_LEGACY_STORAGE")} == "1";
    fieldKitReducedMotion_ = SDL_getenv("RAIDLINE_REDUCED_MOTION") &&
        std::string_view{SDL_getenv("RAIDLINE_REDUCED_MOTION")} == "1";
    urbanWildlifeArtLoadAttempted_ = false;
    scavengerIdleTexture_ =
        std::move(scavengerIdleTexture);

    scavengerMoveTexture_ =
        std::move(
            scavengerMoveTexture);

    enemyMoveHorizontalTexture_ =
        std::move(
            enemyMoveHorizontalTexture);

    worldItemTextures_ =
        std::move(worldItemTextures);

    inventoryItemTextures_ =
        std::move(inventoryItemTextures);

    return true;
}

// Called only after both slots failed the production reader.
static std::string describeTrialSlotFailure(const std::filesystem::path &path)
{
    std::error_code error;
    const auto status = std::filesystem::symlink_status(path, error);
    if (error == std::errc::no_such_file_or_directory || (!error && !std::filesystem::exists(status)))
        return "缺少文件";
    if (error || !std::filesystem::is_regular_file(status))
        return "无法安全读取此文件";
    std::ifstream input(path, std::ios::binary);
    if (!input) return "无法打开文件";
    const std::string bytes{std::istreambuf_iterator<char>{input}, {}};
    if (input.bad()) return "读取文件失败";
    if (bytes.empty()) return "文件为空";
    const auto result = deserializeProfileEnvelope(bytes, publishedContentRegistry());
    if (result.profile) return "文件在检查期间发生变化，请重新启动";
    const auto &reason = result.message;
    fmt::print(stderr, "{}: {}\n", path.filename().string(), reason);
    if (reason == "save checksum mismatch") return "完整性校验失败，文件内容与保存时不符";
    if (reason.starts_with("unsupported") || reason.find("requires schema") != std::string::npos)
        return "存档版本或内容格式与当前程序不兼容";
    if (reason.starts_with("[json.exception.parse_error")) return "文件格式损坏，无法解析";
    if (reason.starts_with("[json.exception.")) return "存档字段缺失或格式错误";
    return "存档内容未通过一致性检查";
}

// Init SDL video subsystem and create window
bool App::initialize(std::string_view testProfile)
{
    if (!SDL_Init(SDL_INIT_VIDEO))
    {
        fmt::print("SDL_Init failed: {}\n", SDL_GetError());
        return false;
    }

    if (!SDL_InitSubSystem(SDL_INIT_AUDIO))
    {
        fmt::print("SDL audio unavailable: {}\n", SDL_GetError());
    }
    else
    {
        const char *basePath = SDL_GetBasePath();
        if (basePath == nullptr ||
            !gameAudio_.initialize(std::filesystem::path{basePath} / "assets"))
        {
            fmt::print(
                "Game audio output unavailable: {}\n",
                gameAudio_.lastError());
        } else {
            if (!gameAudio_.survival().load(std::filesystem::path{basePath}/"assets/maps/town_survival/v1/audio"))
                fmt::print("Town survival sound bank unavailable\n");
            if (!gameAudio_.survival().loadRadio(std::filesystem::path{basePath}/"assets/maps/town_armament/v1/audio"))
                fmt::print("Town radio sound bank unavailable\n");
            gameAudio_.townSupply().load(std::filesystem::path{basePath}/"assets/maps/town_supply/v1/audio");
        }
    }

#if defined(RAIDLINE_LIGHTING_DEBUG_CONSOLE)
    lightingConsoleEnabled_ = testProfile == "lighting-console-v6";
#endif
    std::filesystem::path persistenceDirectory;
    if (testProfile.empty())
    {
        char *preferencePath = SDL_GetPrefPath("Disthinker", "Project Raidline");
        if (preferencePath == nullptr)
        {
            fmt::print("SDL_GetPrefPath failed: {}\n", SDL_GetError());
            SDL_Quit();
            return false;
        }
        persistenceDirectory = preferencePath;
        SDL_free(preferencePath);
    }
    else
    {
        const char *basePath = SDL_GetBasePath();
        std::error_code error;
        const auto base = basePath ? std::filesystem::canonical(basePath, error) : std::filesystem::path{};
        std::string failure;
        if (error || base.empty())
            failure = "无法定位游戏程序目录。";
        else
        {
            persistenceDirectory = base / "test-profiles" / testProfile;
            const auto resolved = std::filesystem::canonical(persistenceDirectory, error);
            if (error == std::errc::no_such_file_or_directory)
                failure = "试玩存档目录不存在。";
            else if (error || !std::filesystem::is_directory(resolved, error))
                failure = "无法访问试玩存档目录。";
            else if (resolved != persistenceDirectory)
                failure = "试玩存档目录指向其他位置。";
            else
            {
                for (const auto *slot : {"profile.json", "profile.backup.json"})
                {
                    const auto status = std::filesystem::symlink_status(resolved / slot, error);
                    if (error == std::errc::no_such_file_or_directory ||
                        (!error && !std::filesystem::exists(status)))
                        continue;
                    if (error || !std::filesystem::is_regular_file(status))
                    {
                        const char *label = std::string_view{slot} == "profile.json" ? "主档" : "备份";
                        failure = fmt::format("{}{}", label, error ? "的文件状态无法读取。" : "路径指向链接或其他非普通文件。");
                        break;
                    }
                }
            }
        }
        // The lighting scene creates its own in-memory equipment on entry.
        // A fresh dedicated directory needs no borrowed player save.
        std::error_code primaryError, backupError;
        const bool freshLightingTrial = lightingConsoleEnabled_ && failure.empty() &&
            !std::filesystem::exists(persistenceDirectory / "profile.json", primaryError) &&
            !std::filesystem::exists(persistenceDirectory / "profile.backup.json", backupError) &&
            !primaryError && !backupError;
        if (failure.empty() && !freshLightingTrial &&
            !SaveRepository{persistenceDirectory}.load(publishedContentRegistry()).profile)
        {
            failure = fmt::format("主档：{}\n备份：{}",
                describeTrialSlotFailure(persistenceDirectory / "profile.json"),
                describeTrialSlotFailure(persistenceDirectory / "profile.backup.json"));
        }
        if (!failure.empty())
        {
            fmt::print(stderr, "Test profile '{}': {}\n", testProfile, failure);
            failure += "\n原存档已保留。";
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "试玩存档无法载入", failure.c_str(), nullptr);
            SDL_Quit();
            return false;
        }
    }
    // Only the earlier isolated merchant preview overrides the persisted radio milestone.
    GameFlow::MerchantUnlockQuery merchantUnlocked = nullptr;
#ifndef NDEBUG
    if (testProfile == "town-economy-v11")
        merchantUnlocked = [](const ProfileState &) { return true; };
#endif
    gameFlow_.configurePersistence(persistenceDirectory, merchantUnlocked);
    settingsPath_ = persistenceDirectory / "settings.json";
    const auto clientSettings=loadUiClientSettings(settingsPath_);
    uiTextRenderer_.setLanguage(clientSettings.language);
    const auto area=availableUiWindowArea();
    uiWindowSize_=safeUiWindowSize(clientSettings.window,area.width,area.height);

    const char *title = testProfile.empty() ? "Project Raidline" : "Project Raidline - Test Profile";
    window_ = SDL_CreateWindow(title, uiWindowSize_.width, uiWindowSize_.height, SDL_WINDOW_HIGH_PIXEL_DENSITY);
    if (!window_ && (uiWindowSize_.width != 1280 || uiWindowSize_.height != 720))
    {
        uiWindowSize_=safeUiWindowSize({1280,720},area.width,area.height);
        window_=SDL_CreateWindow(title,uiWindowSize_.width,uiWindowSize_.height,SDL_WINDOW_HIGH_PIXEL_DENSITY);
    }
    if (!window_)
    {
        fmt::print("SDL_CreateWindow failed: {}\n", SDL_GetError());
        SDL_Quit();
        return false;
    }

    renderer_ = SDL_CreateRenderer(window_, nullptr);
    if (!renderer_)
    {
        fmt::print("SDL_CreateRenderer failed: {}\n", SDL_GetError());
        SDL_DestroyWindow(window_);
        SDL_Quit();
        return false;
    }

    if (!SDL_SetRenderLogicalPresentation(renderer_,kWindowWidth,kWindowHeight,SDL_LOGICAL_PRESENTATION_LETTERBOX))
    {
        shutdown();
        return false;
    }
    if (!ensureIndoorObservationTargets())
    {
        fmt::print("Indoor observation target creation failed: {}\n", SDL_GetError());
        shutdown();
        return false;
    }

    float displayRefreshHz{};
    const SDL_DisplayID displayId = SDL_GetDisplayForWindow(window_);
    if (displayId != 0U)
    {
        if (const SDL_DisplayMode *displayMode =
                SDL_GetCurrentDisplayMode(displayId))
        {
            displayRefreshHz = displayMode->refresh_rate;
        }
    }
    fieldKitRefreshHz_ = displayRefreshHz;
    int actualVSync{};
    const bool vsyncEnabled = SDL_SetRenderVSync(renderer_, 1) &&
        SDL_GetRenderVSync(renderer_, &actualVSync) &&
        actualVSync != 0;
    framePacingConfiguration_ = configureFramePacing(
        vsyncEnabled, displayRefreshHz);
    softwareFramePacer_.setTargetInterval(
        framePacingConfiguration_.targetIntervalNanoseconds);

    if (!uiTextRenderer_.initialize(renderer_))
    {
        fmt::print("UI font initialization failed: {}\n", SDL_GetError());
        shutdown();
        return false;
    }

    if (!loadTextures())
    {
        fmt::print("loadTextures failed: {}\n", SDL_GetError());
        shutdown();
        return false;
    }

    merchantReady_ = merchant_.init(renderer_, assetRoot_);
    if (!merchantReady_) {
        SDL_Log("Merchant initialization failed: %s", SDL_GetError());
        shutdown();
        return false;
    }
    deploymentBoardReady_ = deploymentBoard_.init(renderer_, assetRoot_);
    if (!deploymentBoardReady_)
        SDL_Log("Deployment board unavailable, using the standard raid gate");
    return true;
}

void App::render()
{
    int outputWidth=1280,outputHeight=720;
    SDL_GetRenderOutputSize(renderer_,&outputWidth,&outputHeight);
    // Keep letterboxing and SDL pointer conversion on the same viewport.
    const int artScale=std::min(outputWidth/640,outputHeight/360);
    const auto desiredMode=artScale>=2 && artScale%2==0
        ? SDL_LOGICAL_PRESENTATION_INTEGER_SCALE : SDL_LOGICAL_PRESENTATION_LETTERBOX;
    SDL_RendererLogicalPresentation mode{};
    if(SDL_GetRenderLogicalPresentation(renderer_,nullptr,nullptr,&mode) && mode!=desiredMode)
        SDL_SetRenderLogicalPresentation(renderer_,kWindowWidth,kWindowHeight,desiredMode);
    if(window_)SDL_SetFloatProperty(SDL_GetRendererProperties(renderer_),"raidline.ui.display-scale",SDL_GetWindowDisplayScale(window_));
    uiTextRenderer_.setRasterScale(std::min(outputWidth/1280.0F,outputHeight/720.0F));
    syncRaidPointerCapture();

    SDL_SetRenderDrawColor(
        renderer_,
        0,
        0,
        0,
        255);

    SDL_RenderClear(
        renderer_);

    const bool captureFold = fieldKit_ && fieldKitOpenProgress_ > 0.f && fieldKitOpenProgress_ < 1.f &&
        fieldKitRefreshHz_ >= 119.f && fieldKitRefreshHz_ <= 500.f &&
        gameFlow_.state() == GameFlowState::Base && !quickWheelOpen() &&
        !visibleWeaponOpticView() && fieldKit_->beginFoldFrame();
    switch (gameFlow_.state())
    {
    case GameFlowState::MainMenu:
        renderMainMenu();
        break;
    case GameFlowState::Base:
        renderBase();
        if (gameFlow_.townRadioStep()>=0) renderTownRadio();
        break;
    case GameFlowState::Raid:
        renderRaidScreen();
        break;
    case GameFlowState::RaidResult:
        if (gameSession_.world().isAlphaRaidWorld())
        {
            renderRaidResult();
            break;
        }
        renderRaidScreen();
        renderScreenPrimaryButton(
            "RETURN TO BASE");
        if (uiMessage_ == "hint acknowledgement save failed")
        {
            SDL_SetRenderDrawColor(renderer_, 244, 204, 156, 255);
            uiTextRenderer_.render(renderer_, 410.0F, 478.0F, uiMessage_.c_str());
        }
        break;
    }

    if(raidSaveProtectionVisible())renderBaseDefenseHud();
    if(!medicalWheelOpen_ && !throwableWheelOpen_ && !magazineWheelOpen_) {
    renderFirstRaidHints();
    drawNeeds();
    renderPauseMenu();
    renderDeveloperPerformanceOverlay();
    renderDeveloperWeaponPanel();
    renderDeveloperRangePanel();
    }

    const bool sampled = captureFold && fieldKit_->endFoldFrame(fieldKitOpenProgress_);
    SDL_RenderPresent(renderer_);
    if (sampled) presentFieldKitSamples();
}

void App::presentFieldKitSamples()
{
    // The game still advances once per original deadline. Never run events,
    // simulation, inventory projection or the HUD twice for a display sample.
    const Uint64 deadline = softwareFramePacer_.nextDeadline();
    const Uint64 interval = framePacingConfiguration_.targetIntervalNanoseconds;
    if (deadline < interval || !running_ || !windowHasInputFocus_) return;
    const int samples = fieldKitRefreshHz_ >= 179.f ? 3 : 2;
    const Uint64 step = interval / samples;
    for (int i = 1; i < samples; ++i) {
        const Uint64 at = deadline - interval + step * i;
        const Uint64 now = SDL_GetTicksNS();
        // Leave most of the sample interval for drawing and VSync. With
        // software pacing SDL_DelayPrecise still spaces the samples.
        const Uint64 latest = at + step / 6;
        if (now > latest) continue;
        if (now < at) SDL_DelayPrecise(at - now);
        if (SDL_GetTicksNS() > latest) continue;
        const float progress = fieldKitFoldProgress(fieldKitOpenProgress_, fieldKitActive(),
                                                     float(step * i) * 1.e-9f);
        if (!fieldKit_->replayFold(progress)) break;
        if (SDL_GetTicksNS() > latest || !SDL_RenderPresent(renderer_)) break;
    }
}

void App::releaseRenderResources()
{
    raidBloodVfx_.releaseTextures();
    // 所有 SDL_Texture 必须在 Renderer 之前释放。
    for (
        Texture &texture :
        inventoryItemTextures_)
    {
        texture.reset();
    }

    for (
        Texture &texture :
        worldItemTextures_)
    {
        texture.reset();
    }

    gunsmithArt_ = {};
    enemyMoveHorizontalTexture_.reset();
    quickWheelBackdrop_.reset();
    largeRaidScene_.reset();
    indoorInformationLayer_.reset();
    indoorShadowMask_.reset();
    raidSmokeTerrain_.reset();
    raidVisibilityV6_.reset();
    playerWeaponDraw_ = {};
    playerWeaponLayer_ = {};
    muzzleVfx_ = {};
    decorativeSmoke_.clear();
    explosionSmoke_ = {};
    ignition_.clear();
    flare_.clear();
    fireBottle_.clear();
    hybridGroundFire_ = {};
    clearRaidEnvironment();
    searchBoxArt_ = {};
    fieldPixelEffects_ = {};
    clearRaidSmokePresentation();
    catalogWeaponIcons_.clear();
    catalogWorldIcons_.clear();
    playerAtlas_.reset();
    urbanWildlifeArt_.reset();
    townSupplyWeather_.clear();
    survivalVfx_.reset();
    survivalArt_.reset();
    townSupplyArt_.clear();
    merchant_.release();
    merchantReady_ = false;
    merchantProjection_.reset();
    deploymentBoard_.release();
    deploymentBoardReady_ = false;
    assetRoot_.clear();
    fieldKit_.reset();
    urbanWildlifeArtLoadAttempted_ = false;
    scavengerMoveTexture_.reset();
    scavengerIdleTexture_.reset();
    frontierSurfaceArt_ = FrontierSurfaceArt{};
    frontierRoadArt_ = FrontierRoadArt{};
    backgroundTexture_.reset();
    uiTextRenderer_.shutdown();
}

void App::shutdown()
{
    if (window_ != nullptr)
    {
        static_cast<void>(
            SDL_SetWindowRelativeMouseMode(window_, false));
    }
    relativeMouseModeActive_ = false;
    static_cast<void>(SDL_ShowCursor());
    gameAudio_.shutdown();
    systemCursorHidden_ = false;

    releaseRenderResources();

    SDL_DestroyRenderer(
        renderer_);

    renderer_ = nullptr;

    SDL_DestroyWindow(
        window_);

    window_ = nullptr;

    SDL_Quit();
}

int App::run(std::string_view testProfile)
{
    if (!initialize(testProfile))
    {
        return 1;
    }

    running_ = true;
    lastCounter_ = SDL_GetPerformanceCounter();
    softwareFramePacer_.reset(SDL_GetTicksNS());

    while (running_)
    {
        const Uint64 currentCounter = SDL_GetPerformanceCounter();
        const Uint64 frequency = SDL_GetPerformanceFrequency();

        const float deltaTime = boundedFrameDeltaSeconds(
            static_cast<float>(currentCounter - lastCounter_) /
            static_cast<float>(frequency));
        lastCounter_ = currentCounter;

        const Uint64 frameStart = currentCounter;
        processEvents();
        const Uint64 eventsComplete = SDL_GetPerformanceCounter();
        update(deltaTime);
        const Uint64 updateComplete = SDL_GetPerformanceCounter();
        render();
        const Uint64 renderComplete = SDL_GetPerformanceCounter();
        if (framePacingConfiguration_.absoluteDeadlineEnabled)
        {
            const Uint64 waitNanoseconds =
                softwareFramePacer_.waitDuration(SDL_GetTicksNS());
            if (waitNanoseconds > 0U)
            {
                SDL_DelayPrecise(waitNanoseconds);
            }
        }
        const Uint64 pacingComplete = SDL_GetPerformanceCounter();
        const auto milliseconds = [frequency](Uint64 start, Uint64 end)
        {
            return frequency == 0U
                ? 0.0F
                : static_cast<float>(end - start) * 1000.0F /
                    static_cast<float>(frequency);
        };
        framePerformance_.record(FramePhaseDurations{
            milliseconds(frameStart, eventsComplete),
            milliseconds(eventsComplete, updateComplete),
            milliseconds(updateComplete, renderComplete),
            milliseconds(renderComplete, pacingComplete),
            milliseconds(frameStart, pacingComplete)});
        ++framePerformanceSequence_;
        if (developerPerformanceOverlayOpen_ &&
            (performanceOverlayLines_.front().empty() ||
             framePerformanceSequence_ % 30U == 0U))
        {
            refreshDeveloperPerformanceOverlay();
        }
        pendingRelativeAimMotion_ = Vec2{};
        input_.endFrame();
    }
    shutdown();
    return 0;
}
