#include "app.h"
#include "app_view_support.h"
#include "app_inventory_layout.h"
#include "authored_player_sprite.h"
#include "base_siege_warning_layout.h"
#include "content_registry.h"
#include "developer_range_panel.h"
#include "profile_container_presentation.h"
#include "raid_tactical_map_presentation.h"
#include <fmt/core.h>
#include <algorithm>
#include <cmath>
#include <iterator>
#include <chrono>
#include <cstdint>
#include <optional>
#include <utility>
#include <string>

using namespace raidline::view;

namespace {
constexpr float kFlowButtonX{500.0F};

constexpr float kFlowButtonY{500.0F};

constexpr float kFlowButtonWidth{280.0F};

constexpr float kFlowButtonHeight{60.0F};
} // namespace

bool App::handleScreenConfirm()
{
    bool transitioned{false};

    switch (gameFlow_.state())
    {
    case GameFlowState::MainMenu:
        handleMainMenuCommand(
            gameSession_.hasSavedProfile()
                ? MainMenuCommand::Continue
                : MainMenuCommand::NewGame);
        transitioned = gameFlow_.state() == GameFlowState::Base;
        break;
    case GameFlowState::Base:
        if (deploymentBoardReady_ && gameFlow_.activeBaseFacility() == BaseFacilityKind::RaidGate) {
            handleDeploymentBoardKey(UiDeploymentBoard::Key::Accept);
            break;
        }
        transitioned =
            gameFlow_.activeBaseFacility() == BaseFacilityKind::RaidGate &&
            !lostRaidRecordsOpen_ &&
            !regionalOperationsOpen_ &&
            handleBaseDeploymentConfirm();
        break;
    case GameFlowState::Raid:
        break;
    case GameFlowState::RaidResult:
        if (failedProfileUiContinuation_)
        {
            static_cast<void>(retryPendingProfileUi());
            break;
        }
        trackProfileUiSubmission(gameSession_.requestProfileUiCommand(ProfileUiHintsCommand{true},nextProfileTransactionId("finish-first-raid")),
            [this](const ProfileUiCompletion &completion) {
                if(!completion.succeeded){uiMessage_=completion.message;return;}
                if(gameFlow_.completeReturnToBase(completion.requestId)) {
                    closeInventory();pendingInventoryUiEvents_.clear();
                    uiMessage_="TAB: CHECK YOUR ITEMS | PREPARE YOUR NEXT RAID";
                } else uiMessage_="CHANGES SAVED | REOPEN THE PAGE";
            });
        break;
    }

    if (transitioned)
    {
        closeInventory();
        pendingInventoryUiEvents_.clear();
    }

    return transitioned;
}

bool App::tryDeployFromBase(
    std::optional<RegionalOutpostDefinitionId> outpostRestorationId,
    std::optional<RegionalBaseSiteDefinitionId> baseSiteClearanceId,
    std::optional<RegionalBaseSiteDefinitionId> basePerimeterSweepId,
    std::optional<RaidFireSupportLoadout> fireSupport,
    std::vector<RaidSquadLoadout> squad, std::optional<RaidSquadRole> specialistRescue)
{
    if (gameSession_.inventoryPersistencePending() &&
        deferInventoryBarrier([this, outpostRestorationId, baseSiteClearanceId, basePerimeterSweepId, fireSupport, squad, specialistRescue] {
            static_cast<void>(tryDeployFromBase(outpostRestorationId, baseSiteClearanceId, basePerimeterSweepId, fireSupport, squad, specialistRescue));
    }))return false;
    const ContentRegistry &content = publishedContentRegistry();
    const ProfileState &profile = gameSession_.profile();
    const bool unsafe = !weaponSupply(false).anyWeaponCanFire;
    const LostRaidAgingPreview aging = gameSession_.lostRaidAgingPreview();
    const bool expiring = aging.recordsExpiringOnNextSettlement > 0U;
    if ((unsafe || expiring) && !deploymentWarningArmed_)
    {
        deploymentWarningArmed_ = true;
        if (unsafe && expiring)
        {
            uiMessage_ =
                "UNSAFE LOADOUT AND LOST RECORD EXPIRY - CONFIRM AGAIN";
        }
        else if (expiring)
        {
            uiMessage_ =
                "LOST RECORD EXPIRES AFTER THIS RAID - CONFIRM AGAIN";
        }
        else
        {
            uiMessage_ = "UNSAFE LOADOUT - CONFIRM DEPLOY AGAIN";
        }
        return false;
    }
    const bool regionalMission = outpostRestorationId.has_value() ||
        baseSiteClearanceId.has_value() ||
        basePerimeterSweepId.has_value();
    const MapDefinition &targetMap = outpostRestorationId.has_value()
        ? content.map(content.regionalOutpost(
              *outpostRestorationId).restorationMapDefinitionId)
        : baseSiteClearanceId.has_value()
            ? content.map(*content.regionalBaseSite(
                  *baseSiteClearanceId).clearanceMapDefinitionId)
            : basePerimeterSweepId.has_value()
                ? content.map(content.regionalBaseSite(
                      *basePerimeterSweepId)
                          .perimeterSweepMapDefinitionId)
                : selectedRaidMap();
    if (targetMap.proceduralOutdoor.enabled &&
        targetMap.proceduralOutdoor.layoutVersion >= 3U)
    {
        renderRaidLoadingScreen(
            targetMap,
            {0.02F, RaidDeploymentProgressStage::Validating});
    }
    const auto submission=gameFlow_.requestDeploy(
            targetMap.id,
            regionalMission
                ? RaidIntelligenceLoadout{}
                : selectedRaidIntelligence_,
            regionalMission
                ? std::optional<std::string>{}
                : selectedRaidSelfRecoveryRecordId_,
            outpostRestorationId,
            baseSiteClearanceId,
            basePerimeterSweepId,
            targetMap.proceduralOutdoor.enabled
                ? RaidDeploymentProgressCallback{
                      [this, &targetMap](
                          const RaidDeploymentProgress &progress)
                      {
                          renderRaidLoadingScreen(targetMap, progress);
                      }}
                : RaidDeploymentProgressCallback{},
            std::move(fireSupport), std::move(squad), specialistRescue);
    trackProfileUiSubmission(submission,[this, regionalMission](const ProfileUiCompletion &completion) {
        if (!completion.succeeded) {
            uiMessage_ = completion.message;
            if (!regionalMission && gameFlow_.activeBaseFacility() == BaseFacilityKind::RaidGate &&
                !lostRaidRecordsOpen_ && !regionalOperationsOpen_) {
                setDeploymentFeedback(completion.message);
            }
            return;
        }
        if(!gameFlow_.completeDeploy(completion.requestId)){uiMessage_="CHANGES SAVED | REOPEN THE PAGE";return;}
        resetBaseDeploymentUi();
        deploymentWarningArmed_=false;lostRaidRecordsOpen_=false;regionalOperationsOpen_=false;
        resetRegionalOperationsUi();resetLostRecoveryUi();selectedRaidSelfRecoveryRecordId_.reset();selectedRaidIntelligence_={};
        developerMapFogEnabled_=true;developerInfiniteAmmoEnabled_=false;developerCrisisRevealEnabled_=false;
        closeInventory();pendingInventoryUiEvents_.clear();uiMessage_.clear();
    });
    return false;
}

void App::openRegionalConstruction(bool reserve)
{
    if (reserve)
    {
        baseConstructionPage_ = BaseConstructionPage::Owned;
        baseConstructionCatalogPage_ = 0U;
    }
    else
    {
        const auto &projects = publishedContentRegistry().baseConstructionProjects();
        const auto project = std::find_if(projects.begin(), projects.end(),
            [](const BaseConstructionProjectDefinition &entry)
            { return entry.target == BaseFacilityUpgradeTarget::KitchenWater; });
        baseConstructionPage_ = BaseConstructionPage::Purchase;
        baseConstructionCatalogPage_ = project == projects.end() ? 0U :
            static_cast<std::size_t>(std::distance(projects.begin(), project)) / kBaseBuildCardsPerPage;
    }
    regionalOperationsOpen_ = false;
    gameFlow_.closeBaseFacility();
    baseConstructionPanelOpen_ = true; resetBaseFinalDetailsUi();
    activateBaseBuildCamera();
    uiMessage_ = reserve ? "SELECT RESERVE FACILITY IN BASE BUILD OWNED PAGE" :
        "OPENED BASE BUILD | KITCHEN & WATER REQUIRED";
}

void App::renderRaidLoadingScreen(
    const MapDefinition &map,
    const RaidDeploymentProgress &progress)
{
    static_cast<void>(SDL_SetRenderViewport(renderer_, nullptr));
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(renderer_, 10, 13, 11, 255);
    SDL_RenderClear(renderer_);

    const SDL_FRect panel{170.0F, 188.0F, 940.0F, 344.0F};
    uiFinalPanel(renderer_,panel);

    uiFinalTextAt(renderer_,uiTextRenderer_,panel.x + 34.0F,panel.y + 34.0F,"PREPARING RAID",panel.w-68.0F,24,1);
    uiFinalTextAt(renderer_,uiTextRenderer_,panel.x + 34.0F,panel.y + 82.0F,map.displayName.c_str(),panel.w-68.0F,20,1);
    const char *stage = "VALIDATING RAID REQUEST";
    switch (progress.stage)
    {
    case RaidDeploymentProgressStage::Validating:
        stage = "VALIDATING RAID REQUEST";
        break;
    case RaidDeploymentProgressStage::PreparingSnapshot:
        stage = "PREPARING FROZEN RAID SNAPSHOT";
        break;
    case RaidDeploymentProgressStage::GeneratingLayout:
        stage = "GENERATING DISTRICTS, ROADS AND LANDMARKS";
        break;
    case RaidDeploymentProgressStage::FreezingLoot:
        stage = "FREEZING RESOURCE POINTS, LOOT AND ENEMIES";
        break;
    case RaidDeploymentProgressStage::ValidatingSnapshot:
        stage = "VALIDATING ROUTES AND EXTRACTION POINTS";
        break;
    case RaidDeploymentProgressStage::BuildingWorld:
        stage = "BUILDING RAID WORLD";
        break;
    case RaidDeploymentProgressStage::SavingProfile:
        stage = "SAVING DEPLOYMENT STATE";
        break;
    case RaidDeploymentProgressStage::Complete:
        stage = "RAID READY";
        break;
    }
    uiFinalTextAt(renderer_,uiTextRenderer_,panel.x + 34.0F,panel.y + 146.0F,stage,panel.w-68.0F,14,1);

    const float completion = std::clamp(progress.completion, 0.0F, 1.0F);
    const SDL_FRect track{
        panel.x + 34.0F, panel.y + 218.0F, panel.w - 68.0F, 28.0F};
    SDL_SetRenderDrawColor(renderer_, 8, 12, 11, 255);
    SDL_RenderFillRect(renderer_, &track);
    SDL_SetRenderDrawColor(renderer_, 76, 82, 67, 255);
    SDL_RenderRect(renderer_, &track);
    const SDL_FRect fill{
        track.x + 3.0F,
        track.y + 3.0F,
        std::max(0.0F, (track.w - 6.0F) * completion),
        track.h - 6.0F};
    SDL_SetRenderDrawColor(renderer_, 113, 191, 179, 255);
    SDL_RenderFillRect(renderer_, &fill);
    if (fill.w > 18.0F)
    {
        const float pulseOffset = std::fmod(
            static_cast<float>(SDL_GetTicks()) * 0.18F,
            std::max(1.0F, fill.w));
        const SDL_FRect pulse{
            fill.x + std::min(pulseOffset, fill.w - 12.0F),
            fill.y,
            std::min(12.0F, fill.w),
            fill.h};
        SDL_SetRenderDrawColor(renderer_, 168, 228, 206, 210);
        SDL_RenderFillRect(renderer_, &pulse);
    }
    const std::string percentage = fmt::format(
        "{}%", static_cast<int>(std::round(completion * 100.0F)));
    uiFinalTextAt(renderer_,uiTextRenderer_,track.x + track.w - 52.0F,track.y + 5.0F,percentage.c_str(),50,14,1);
    uiFinalTextAt(renderer_,uiTextRenderer_,panel.x + 34.0F,panel.y + 278.0F,"PLEASE WAIT - PROGRESS FOLLOWS ACTUAL DEPLOYMENT STAGES",panel.w-68.0F,14,1);
    SDL_RenderPresent(renderer_);
    SDL_PumpEvents();
}

const MapDefinition &App::selectedRaidMap() const
{
    const auto &maps = publishedContentRegistry().maps();
    if (maps.empty())
    {
        throw std::logic_error("published content has no Raid maps");
    }
    return maps[selectedRaidMapIndex_ % maps.size()];
}

void App::handleRaidIntelligenceSelection(
    RaidIntelligenceCategory category)
{
    const MapDefinition &map = selectedRaidMap();
    const std::uint32_t owned = gameSession_.profile().raidIntelligence.count(
        map.id, category);
    if (owned == 0U)
    {
        submitProfileUi<RaidIntelligencePurchaseReceipt>(
            RaidIntelligencePurchaseCommand{map.id,category},nextProfileTransactionId("raid-intelligence"),
            [this,category](const auto &receipt) {
                if(!receipt.succeeded){uiMessage_=receipt.message.empty()?"INTELLIGENCE PURCHASE BLOCKED":receipt.message;return;}
                selectedRaidIntelligence_.set(category,true);uiMessage_="INTELLIGENCE PURCHASED AND SELECTED";
            });
        return;
    }
    const bool selected = selectedRaidIntelligence_.has(category);
    selectedRaidIntelligence_.set(category, !selected);
    uiMessage_ = selected
        ? "INTELLIGENCE REMOVED FROM BRIEFING"
        : "INTELLIGENCE SELECTED FOR DEPLOYMENT";
}

void App::handleRaidInteriorIntelligencePurchase(
    const RaidSpaceDefinitionId &interiorId)
{
    if (gameSession_.profile().raidInteriorIntelligence.knows(interiorId))
    {
        uiMessage_ = "INTERIOR LAYOUT PERMANENTLY KNOWN";
        return;
    }
    submitProfileUi<RaidInteriorIntelligencePurchaseReceipt>(
        RaidInteriorIntelligencePurchaseCommand{interiorId},nextProfileTransactionId("raid-interior-intelligence"),
        [this](const auto &receipt) {
            uiMessage_=receipt.succeeded?"INTERIOR LAYOUT INTELLIGENCE PURCHASED":
                receipt.message.empty()?"INTERIOR INTELLIGENCE PURCHASE BLOCKED":receipt.message;
        });
}

SDL_FRect App::mainMenuButton(std::size_t index) const noexcept
{
    return SDL_FRect{500.0F, 340.0F + static_cast<float>(index) * 58.0F, 280.0F, 46.0F};
}

std::optional<MainMenuCommand> App::mainMenuCommandAt(
    float x,
    float y) const noexcept
{
    const MousePosition point{x, y};
    if (settingsOpen_)
    {
        if (contains(uiSettingsLanguageButton(), point))
        {
            return MainMenuCommand::ToggleLanguage;
        }
        return contains(uiSettingsBackButton(), point)
            ? std::optional<MainMenuCommand>{MainMenuCommand::Settings}
            : std::nullopt;
    }
    for (std::size_t index = 0; index < 4; ++index)
    {
        if (contains(mainMenuButton(index), point))
        {
            return static_cast<MainMenuCommand>(index);
        }
    }
    return std::nullopt;
}

SDL_FRect App::pauseMenuButton(std::size_t index) const noexcept
{
    return SDL_FRect{
        500.0F,
        280.0F + static_cast<float>(index) * 58.0F,
        280.0F,
        46.0F};
}

std::optional<PauseMenuCommand> App::pauseMenuCommandAt(
    float x,
    float y) const noexcept
{
    const MousePosition point{x, y};
    if (pauseMenu_.settingsOpen())
    {
        if (contains(uiSettingsLanguageButton(), point))
        {
            return PauseMenuCommand::ToggleLanguage;
        }
        return contains(uiSettingsBackButton(), point)
            ? std::optional<PauseMenuCommand>{PauseMenuCommand::Settings}
            : std::nullopt;
    }
    if (gameSession_.baseDefenseActive() && contains(pauseMenuButton(4), point))
        return PauseMenuCommand::AbandonBaseDefense;
    for (std::size_t index = 0; index < 4; ++index)
    {
        if (contains(pauseMenuButton(index), point))
        {
            return static_cast<PauseMenuCommand>(index);
        }
    }
    return std::nullopt;
}

void App::handlePauseMenuCommand(PauseMenuCommand command)
{
    if (!pauseMenu_.isOpen())
    {
        return;
    }
    if (pauseMenu_.settingsOpen())
    {
        if (command == PauseMenuCommand::ToggleLanguage)
        {
            toggleLanguage();
        }
        else if (command == PauseMenuCommand::Settings)
        {
            static_cast<void>(pauseMenu_.handleEscape());
        }
        return;
    }

    if(command==PauseMenuCommand::AbandonBaseDefense &&
       deferInventoryBarrier([this,command]{handlePauseMenuCommand(command);}))return;
    switch (command)
    {
    case PauseMenuCommand::Continue:
        pauseMenu_.close();
        baseDefenseAbandonArmed_ = false;
        uiMessage_.clear();
        break;
    case PauseMenuCommand::Settings:
        pauseMenu_.showSettings();
        break;
    case PauseMenuCommand::MainMenu:
        if (gameSession_.developerLightingPreset() && gameFlow_.leaveDeveloperRange()) {
            closeInventory();
            pauseMenu_.close();
            developerRangePanelOpen_ = false;
            uiMessage_.clear();
            break;
        }
        if(gameSession_.developerRangeActive())static_cast<void>(gameFlow_.leaveDeveloperRange());
        trackProfileUiSubmission(gameFlow_.requestWorldDurabilityBarrier(),[this](const ProfileUiCompletion &completion) {
            if(!completion.succeeded){uiMessage_=completion.message;return;}
            if(!gameFlow_.completeReturnToMainMenu(completion.requestId)){uiMessage_="CHANGES SAVED | REOPEN THE PAGE";return;}
            closeInventory();medicalWheelOpen_=false;medicalWheelOptions_.clear();cancelMagazineWheel();cancelThrowableUi();
            developerWeaponPanelOpen_=false;baseConstructionPanelOpen_=false;resetBaseFinalDetailsUi();
            basePlacementState_.reset();baseFixedFacilityPlacementState_.reset();deactivateBaseBuildCamera();
            selectedBasePlacedAssetId_.reset();selectedBaseFixedFacility_.reset();clearProfileItemContext();pauseMenu_.close();
            uiMessage_=gameSession_.hasSavedProfile()?"RETURNED TO MAIN MENU":"RETURNED TO MAIN MENU - NO PERSISTENT PROFILE";
        });
        break;
    case PauseMenuCommand::ExitDesktop:
        requestQuitAfterInventory();
        break;
    case PauseMenuCommand::ToggleLanguage:
        break;
    case PauseMenuCommand::AbandonBaseDefense:
        if (!baseDefenseAbandonArmed_) baseDefenseAbandonArmed_ = true;
        else
        {
            if(gameSession_.abandonBaseRealtimeDefense()) {
                baseDefenseAbandonArmed_ = false;
                pauseMenu_.close();
            } else if(gameSession_.baseDefenseActive() &&
                      !gameSession_.baseDefenseCheckpointStatus().failed &&
                      !gameSession_.baseDefenseSaveBlocked()) {
                static_cast<void>(deferInventoryBarrier([this] {
                    baseDefenseAbandonArmed_=false;pauseMenu_.close();
                }));
            }
        }
        uiMessage_ = gameSession_.persistenceMessage();
        break;
    }
}

void App::handleMainMenuCommand(MainMenuCommand command)
{
    if(command==MainMenuCommand::Continue || command==MainMenuCommand::NewGame) {
        failedHomeHintsProfileId_.clear();failedProfileUiContinuation_={};
    }
    if (settingsOpen_)
    {
        if (command == MainMenuCommand::ToggleLanguage)
        {
            toggleLanguage();
        }
        else if (command == MainMenuCommand::Settings)
        {
            settingsOpen_ = false;
        }
        return;
    }

    if (command == MainMenuCommand::Continue)
    {
        weaponSupplyCacheProfileId_.clear();
        firstRaidHintsHiddenForRun_ = false;
        if (!gameSession_.hasSavedProfile())
        {
            uiMessage_ = "NO VALID PRIMARY SAVE";
            return;
        }
        if (!gameFlow_.continueGame())
        {
            uiMessage_ = gameSession_.persistenceMessage();
            return;
        }
        townSupplyWeather_.resetTimeline();
        uiMessage_ = gameSession_.recoveredAbandonedRaid()
            ? "UNFINISHED RAID RESTORED TO BASE"
            : gameSession_.lastSaveLoadStatus() ==
                    SaveLoadStatus::RecoveredBackup
                ? "RECOVERED SAFE BACKUP"
                : "PROFILE LOADED";
        return;
    }

    if (command == MainMenuCommand::NewGame)
    {
        if (gameSession_.hasSavedProfile() && !newGameOverwriteArmed_)
        {
            newGameOverwriteArmed_ = true;
            uiMessage_ = "PRESS NEW GAME AGAIN TO OVERWRITE";
            return;
        }
        const auto ticks = std::chrono::system_clock::now()
            .time_since_epoch().count();
        if (!gameFlow_.startNewGame(
                "profile-" + std::to_string(ticks), true, kFixedHomeTownLayout))
        {
            uiMessage_ = gameSession_.persistenceMessage();
            return;
        }
        townSupplyWeather_.resetTimeline();
        newGameOverwriteArmed_ = false;
        weaponSupplyCacheProfileId_.clear();
        firstRaidHintsHiddenForRun_ = false;
        uiMessage_ = "NEW PROFILE CREATED";
        return;
    }

    if (command == MainMenuCommand::Settings)
    {
        settingsOpen_ = true;
        uiMessage_.clear();
        return;
    }
    running_ = false;
}

void App::toggleLanguage()
{
    finalDiscretePress_.cancel();
    itemDetailsInteraction_ = {}; deviceBatteryDrag_.reset();
    const UiLanguage language = toggledUiLanguage(uiTextRenderer_.language());
    uiTextRenderer_.setLanguage(language);
    clearProfileItemContext();
    if (!saveUiLanguage(settingsPath_, language))
    {
        uiMessage_ = "LANGUAGE CHANGED - SETTINGS SAVE FAILED";
        return;
    }
    uiMessage_ = "LANGUAGE UPDATED";
}

std::string App::nextProfileTransactionId(const char *prefix)
{
    ++profileTransactionSequence_;
    return fmt::format(
        "ui.{}.rev{}.{}",
        prefix,
        gameSession_.profile().revision,
        profileTransactionSequence_);
}

SDL_FRect App::screenPrimaryButton() const noexcept
{
    return SDL_FRect{
        kFlowButtonX,
        kFlowButtonY,
        kFlowButtonWidth,
        kFlowButtonHeight};
}

bool App::screenPrimaryButtonContains(
    float x,
    float y) const noexcept
{
    const SDL_FRect button =
        screenPrimaryButton();

    return x >= button.x &&
           y >= button.y &&
           x < button.x + button.w &&
           y < button.y + button.h;
}

SDL_FRect App::raidLostRecordsButton() const noexcept
{
    return SDL_FRect{920.0F, 184.0F, 200.0F, 34.0F};
}

void App::renderScreenPrimaryButton(
    const char *label)
{
    const SDL_FRect button =
        screenPrimaryButton();

    SDL_SetRenderDrawBlendMode(
        renderer_,
        SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(
        renderer_,
        42,
        102,
        82,
        245);
    SDL_RenderFillRect(renderer_, &button);
    SDL_SetRenderDrawColor(
        renderer_,
        132,
        225,
        176,
        255);
    SDL_RenderRect(renderer_, &button);

    const float textWidth =
        static_cast<float>(
            std::char_traits<char>::length(label)) *
        8.0F;
    uiTextRenderer_.render(
        renderer_,
        button.x + (button.w - textWidth) / 2.0F,
        button.y + 26.0F,
        label);
    SDL_SetRenderDrawBlendMode(
        renderer_,
        SDL_BLENDMODE_NONE);
}

void App::renderMainMenu() { renderFoundationMenu(false); }
void App::renderPauseMenu() { if(pauseMenu_.isOpen()) renderFoundationMenu(true); }
