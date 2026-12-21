#include "gun_presets.h"
#include "game_session.h"

#include "base_world.h"
#include "home_founding_domain.h"
#include "home_town_progress.h"
#include "home_town_rooms.h"
#include "home_town_supply.h"
#include "loadout_progression.h"

#include <cmath>
#include <exception>
#include <limits>
#include <stdexcept>
#include <utility>

namespace
{
    const LoadoutArchetypeDefinitionId kStarterLoadoutArchetype{
        "loadout_archetype.light_scavenger"};

    bool hasCommittedRaidResult(const ProfileState &profile)
    {
        return !profile.pendingRaid && profile.lastRaidResult &&
            profile.lastRaidResult->outcome != RaidResultOutcome::AbnormalQuit &&
            profile.committedSettlements.contains(profile.lastRaidResult->settlementId);
    }
}

void GameSession::configurePersistence(
    std::filesystem::path directory)
{
    if (!drainProfileWritersForReplacement())
        throw std::runtime_error{"Cannot change repository with an unsaved Base checkpoint"};
    baseDefenseWriter_.reset();
    baseDefenseWorld_ = nullptr;
    weaponLightBindingRevision_=0; powerWeaponId_=0; powerDevices_.clear();
    nightVisionBindingRevision_.reset();
    selectedTacticalDevice_ = TacticalDeviceKind::WeaponLight;
    cancelWeaponLightInput();
    freightUnlock_ = {};
    raidSearch_.reset();
    freightBreach_ = {};
    saveRepository_.emplace(std::move(directory));
    inventoryPersistence_.reset();
    profileUiPersistence_.reset();++profileUiEpoch_;
    lastSaveLoadStatus_ = SaveLoadStatus::NotFound;
    persistenceMessage_.clear();
}

bool GameSession::hasSavedProfile() const
{
    return saveRepository_.has_value() &&
           saveRepository_->primaryExists();
}

bool GameSession::startNewProfile(std::string profileId, bool survey, std::uint32_t layoutVersion)
{
    if (!drainProfileWritersForReplacement()) return false;
    baseDefenseWriter_.reset();
    baseDefenseWorld_ = nullptr;
    baseDefenseSaveBlocked_ = false;
    pendingBaseDefenseEnd_.reset();
    pendingBaseDefenseSettlement_.reset();pendingBaseDefenseSettlementGeneration_=0;
    ProfileState candidate;
    std::string saveMessage;
    try
    {
        const auto &content = publishedContentRegistry();
        candidate = survey ? makeNewHomeProfile(std::move(profileId), content, layoutVersion)
                           : makeNewAlphaProfile(std::move(profileId), content);
    }
    catch (const std::exception &error)
    {
        persistenceMessage_ = error.what();
        return false;
    }

    if (saveRepository_.has_value())
    {
        const SaveWriteResult result = saveRepository_->save(
            candidate,
            publishedContentRegistry().contentVersion());
        if (!result.succeeded)
        {
            persistenceMessage_ = result.message;
            return false;
        }
        saveMessage = result.message;
    }
    profile_ = std::move(candidate);
    nightVisionBindingRevision_.reset();
    selectedTacticalDevice_ = TacticalDeviceKind::WeaponLight;
    cancelWeaponLightInput();
    inventoryPersistence_.reset();
    profileUiPersistence_.reset();++profileUiEpoch_;
    raidActionState_.cancel();
    activeRaidRecoveryProfile_.reset();
    resetWorldClockRuntime();
    configuredBaseWeaponAssetId_.reset();
    developerWeaponOverrides_.clear();
    deferredRaidBasePresentationEvents_.clear();
    alphaRaidActive_ = false;
    recoveredAbandonedRaid_ = false;
    state_ = GameSessionState::BetweenRaids;
    raidNumber_ = 1;
    lastSaveLoadStatus_ = SaveLoadStatus::LoadedPrimary;
    persistenceMessage_ = std::move(saveMessage);
    return true;
}

bool GameSession::establishHome(std::string_view plotId,
    const RegionalBaseSiteDefinitionId &region, Vec2 playerCenter)
{
    ProfileState candidate = profile_;
    const auto receipt = executeHomeFounding(candidate, publishedContentRegistry(),
        plotId, region, playerCenter,
        CommandContext{profile_.revision, nextRaidTransaction("home-founding")});
    if (!receipt.succeeded) { persistenceMessage_ = receipt.message; return false; }
    return receipt.alreadyCommitted || commitProfileCandidate(std::move(candidate));
}

HomeTownActionResult GameSession::searchHomeTownRoom(std::string_view roomId)
{
    if (profileUiCommitPending()) return {false,"正在保存"};
    ProfileState candidate=profile_;
    auto result=homeTownSearch(candidate,publishedContentRegistry(),roomId);
    if (result.succeeded && !commitProfileCandidate(std::move(candidate))) return {false,persistenceMessage_};
    return result;
}

HomeTownActionResult GameSession::operateTownSupply(int index, std::string_view action, Vec2 center, int damage,
        AssetInstanceId source, std::optional<StoredAssetLocation> destination, std::optional<GridPosition> cell)
{
    if (profileUiCommitPending() || baseDefenseActive() || state_!=GameSessionState::BetweenRaids ||
        !interactiveTownRoom(profile_.homeFounding.town.roomId)) return {false,"当前无法操作容器"};
    if (action=="melee") {
        if (!basePlayerWorld_) return {false,"没有有效挥击"};
        const auto &swing=basePlayerWorld_->melee().result();
        if (!swing.attempted || !swing.committed || swing.broken || swing.contact ||
            equippedAsset(profile_,EquipmentSlotKind::QuickMelee)!=swing.equipmentAssetId)
            return {false,"没有有效挥击"};
    }
    ProfileState candidate=profile_;
    auto &town=candidate.homeFounding.town;
    if (basePlayerWorld_) {
        const auto *room=basePlayerWorld_->townRoom();
        const auto p=basePlayerWorld_->playerPosition(), size=basePlayerWorld_->playerSize();
        if (!room || room->id!=town.roomId || basePlayerWorld_->siteDefinitionId()!=kFoundingRegion.value() ||
            p.x+size.x*.5F!=center.x || p.y+size.y*.5F!=center.y)
            return {false,"当前位置已变化"};
        town.playerPosition=center;
        town.roomEnemies[town.roomId]=basePlayerWorld_->townRoomEnemySnapshots();
    }
    auto result=operateHomeTownSupply(candidate,publishedContentRegistry(),index,action,center,damage,source,destination,cell);
    if (!result.succeeded || profile_.revision==candidate.revision) return result;
    if (!captureBasePlayerEffects(candidate) || !validHomeTownProgress(candidate.homeFounding))
        return {false,"无法保存当前动作"};
    // This transaction captures the current town, including the cost of this swing.
    // Drain previously queued writes, but do not enqueue a second, pre-impact copy.
    // A rejected transaction leaves the live movement/effort due for checkpoint.
    const bool pendingTown=townProgressDirty_;
    townProgressDirty_=false;
    if (!commitProfileCandidate(std::move(candidate))) {
        townProgressDirty_=pendingTown;
        return {false,persistenceMessage_};
    }
    return result;
}

HomeTownActionResult GameSession::finishTownRadio()
{
    const auto &f=profile_.homeFounding;
    if (state_!=GameSessionState::BetweenRaids || !basePlayerWorld_ || baseDefenseActive() ||
        profile_.pendingRaid || profileUiCommitPending() || baseDailySaveBlocked() ||
        profile_.revision==std::numeric_limits<ProfileRevision>::max() ||
        f.layoutVersion!=kFixedHomeTownLayout || !f.established || f.town.supply.radioContact ||
        !f.town.depletedRooms.contains("police") || basePlayerWorld_->townRoom() ||
        basePlayerWorld_->siteDefinitionId()!=kFoundingRegion.value() || !f.town.roomId.empty())
        return {false,"当前无法联络"};
    const auto *plot=homePlotDefinition(basePlayerWorld_->plotId(),kFixedHomeTownLayout);
    const auto p=basePlayerWorld_->playerPosition(),size=basePlayerWorld_->playerSize();
    const Vec2 center{p.x+size.x*.5F,p.y+size.y*.5F};
    if (!plot || std::hypot(center.x-plot->corePosition.x,center.y-plot->corePosition.y)>140.F)
        return {false,"请返回家址联络"};
    auto candidate=profile_;
    auto &town=candidate.homeFounding.town;
    town.hasPlayerPosition=true;
    town.playerPosition=center;
    town.roomEnemies["street"]=basePlayerWorld_->townRoomEnemySnapshots();
    town.supply.radioContact=true;
    if (!captureBasePlayerEffects(candidate) || !validHomeTownProgress(candidate.homeFounding))
        return {false,"无法保存联络"};
    ++candidate.revision;
    if (!commitProfileCandidate(std::move(candidate))) return {false,persistenceMessage_};
    townProgressDirty_=false;
    return {true,"已建立供应联络"};
}

HomeTownActionResult GameSession::deliverHomeTownFood()
{
    if (profileUiCommitPending() || baseDefenseActive() || state_!=GameSessionState::BetweenRaids)
        return {false,"当前无法交粮"};
    ProfileState candidate=profile_;
    if (basePlayerWorld_) {
        const auto p=basePlayerWorld_->playerPosition(), size=basePlayerWorld_->playerSize();
        if (basePlayerWorld_->townRoom() || basePlayerWorld_->siteDefinitionId()!=kFoundingRegion.value())
            return {false,"请回到已选家址交粮"};
        candidate.homeFounding.town.hasPlayerPosition=true;
        candidate.homeFounding.town.playerPosition={p.x+size.x*.5F,p.y+size.y*.5F};
        if (!captureBasePlayerEffects(candidate)) return {false,"无法保存当前动作"};
    }
    auto result=homeTownDeliverFood(candidate,publishedContentRegistry());
    if (result.succeeded && !commitProfileCandidate(std::move(candidate))) return {false,persistenceMessage_};
    return result;
}

HomeTownActionResult GameSession::saveHomeTownProgress(const HomeTownProgress &town, TownSave mode)
{
    if (profileUiCommitPending() || profile_.pendingRaid || baseDefenseActive() ||
        profile_.homeFounding.layoutVersion!=kFixedHomeTownLayout)
        return {false,"当前无法保存小镇进度"};
    const auto &previous=profile_.homeFounding.town;
    const bool confirm = mode == TownSave::Confirm;
    if (previous==town) {
        // Parking after the last travel checkpoint may not change any fields.
        if (confirm && !checkpointBaseDaily(true)) return {false,persistenceMessage_};
        return {true,{}};
    }
    if (!confirm && (baseDailySaveBlocked_ || baseDailyCheckpointStatus().failed))
        return {false,"基地存档失败，请重试"};
    if (profile_.revision==std::numeric_limits<ProfileRevision>::max()) return {false,"存档版本已满"};
    auto candidate=profile_;
    candidate.homeFounding.town=town;
    candidate.homeFounding.town.depletedRooms=previous.depletedRooms;
    candidate.homeFounding.town.supply=previous.supply;
    candidate.homeFounding.town.survival=previous.survival;
    candidate.homeFounding.town.emergencyMealIssued=previous.emergencyMealIssued;
    candidate.homeFounding.town.returnedFood=previous.returnedFood;
    candidate.homeFounding.town.freightRoomRestored=previous.freightRoomRestored;
    if (previous.roomId!=town.roomId) candidate.basePlayerEffects.reset();
    else if (basePlayerWorld_ && !captureBasePlayerEffects(candidate))
        return {false,"无法保存当前动作"};
    if (!validHomeTownProgress(candidate.homeFounding)) return {false,"小镇状态无效"};
    ++candidate.revision;
    if (!commitProfileCandidate(std::move(candidate),confirm)) return {false,persistenceMessage_};
    townProgressDirty_ = !confirm;
    return {true,{}};
}

HomeTownActionResult GameSession::restoreTownWarehouse(Vec2 crateCenter)
{
    const auto &f=profile_.homeFounding;
    if (profileUiCommitPending() || profile_.pendingRaid || f.layoutVersion!=kFixedHomeTownLayout ||
        !f.established || f.town.roomId!="home_plot.town_b" || f.town.freightRoomRestored ||
        !f.plots.contains(kFoundingRegion) || f.plots.at(kFoundingRegion)!=f.town.roomId ||
        !std::isfinite(crateCenter.x) || !std::isfinite(crateCenter.y) ||
        profile_.revision==std::numeric_limits<ProfileRevision>::max()) return {false,"此仓房无法修缮"};
    auto candidate=profile_;
    static_cast<void>(candidate.assets.create(publishedContentRegistry().item(ItemDefinitionId{"item.container.base_storage_crate"}),
        BaseGroundAssetLocation{kFoundingRegion,crateCenter,f.town.roomId}));
    candidate.homeFounding.town.freightRoomRestored=true;
    ++candidate.revision;
    if (!commitProfileCandidate(std::move(candidate))) return {false,persistenceMessage_};
    return {true,"仓房已修缮，可使用独立储物箱"};
}

bool GameSession::dismissHomeHints()
{
    // Raid UI may hide hints transiently, but must never checkpoint an active
    // Raid merely to save a presentation preference.
    if (alphaRaidActive_ || profile_.pendingRaid) return false;
    if (profile_.homeFounding.hintsDismissed) return true;
    if (profile_.revision == std::numeric_limits<ProfileRevision>::max()) return false;
    ProfileState candidate = profile_;
    candidate.homeFounding.hintsDismissed = true;
    ++candidate.revision;
    return commitProfileCandidate(std::move(candidate));
}

bool GameSession::finishFirstRaidHints()
{
    if (alphaRaidActive_ || !hasCommittedRaidResult(profile_)) return false;
    if (profile_.homeFounding.hintsDismissed &&
        profile_.tutorial == TutorialProgress::Complete) return true;
    if (profile_.revision == std::numeric_limits<ProfileRevision>::max()) return false;
    ProfileState candidate = profile_;
    candidate.homeFounding.hintsDismissed = true;
    candidate.tutorial = TutorialProgress::Complete;
    ++candidate.revision;
    return commitProfileCandidate(std::move(candidate));
}

bool GameSession::continueProfile()
{
    if (!drainProfileWritersForReplacement()) return false;
    if (!saveRepository_.has_value())
    {
        persistenceMessage_ = "persistence is not configured";
        return false;
    }
    SaveLoadResult result = saveRepository_->load(publishedContentRegistry());
    lastSaveLoadStatus_ = result.status;
    persistenceMessage_ = result.message;
    if (!result.profile.has_value())
    {
        return false;
    }
    ProfileState candidate = std::move(*result.profile);
    const bool requiresStashMigration = candidate.stashLayoutVersion == 0;
    bool profileRequiresSave{};
    if (result.migratedChestRigLayout)
    {
        const auto preserved = saveRepository_->preserveChestRigMigrationSources(result.status);
        if (!preserved.succeeded) { persistenceMessage_ = preserved.message; return false; }
        profileRequiresSave = true;
    }
    bool recoveredPendingRaid{};
    if (candidate.pendingRaid.has_value())
    {
        const RaidRollbackReceipt rolledBack = rollbackPendingRaidToBase(
            candidate,
            publishedContentRegistry());
        if (!rolledBack.succeeded)
        {
            persistenceMessage_ = rolledBack.message;
            return false;
        }
        profileRequiresSave = true;
        recoveredPendingRaid = true;
    }
    if (requiresStashMigration)
    {
        const ProfileValidationResult migration = migrateLegacyStashPages(
            candidate, publishedContentRegistry());
        if (!migration.valid)
        {
            persistenceMessage_ = migration.message;
            return false;
        }
        const SaveWriteResult preserved =
            saveRepository_->preserveStashMigrationSources(result.status);
        if (!preserved.succeeded)
        {
            persistenceMessage_ = preserved.message;
            return false;
        }
        profileRequiresSave = true;
    }
    const bool previousDevelopmentCatalog =
        candidate.committedTransactions.contains(
            "bootstrap.warehouse_catalog.content_53") &&
        !candidate.committedTransactions.contains(
            "bootstrap.warehouse_catalog.content_54");
    if (previousDevelopmentCatalog)
    {
        const WarehouseCatalogGrantReceipt catalog =
            grantPublishedWarehouseCatalog(
                candidate,
                publishedContentRegistry());
        if (!catalog.succeeded)
        {
            if (!catalog.capacityBlocked)
            {
                persistenceMessage_ = catalog.message;
                return false;
            }
            persistenceMessage_ = catalog.message +
                "; clear Stash space and restart to retry";
        }
        profileRequiresSave = profileRequiresSave ||
            (catalog.succeeded && !catalog.alreadyGranted);
    }
    // Old saves infer knowledge from the player's property only; merely
    // opening them does not force a save or grant any part.
    learnGunComponents(candidate,publishedContentRegistry());
    if (profileRequiresSave)
    {
        const SaveWriteResult saved = saveRepository_->save(
            candidate,
            publishedContentRegistry().contentVersion());
        if (!saved.succeeded)
        {
            persistenceMessage_ = saved.message;
            return false;
        }
        persistenceMessage_ = saved.message;
    }
    weaponLightBindingRevision_=0; powerWeaponId_=0; powerDevices_.clear();
    nightVisionBindingRevision_.reset();
    selectedTacticalDevice_ = TacticalDeviceKind::WeaponLight;
    cancelWeaponLightInput();
    baseDefenseWriter_.reset();
    baseDefenseWorld_ = nullptr;
    baseDefenseSaveBlocked_ = false;
    pendingBaseDefenseEnd_.reset();
    pendingBaseDefenseSettlement_.reset();pendingBaseDefenseSettlementGeneration_=0;
    profile_ = std::move(candidate);
    inventoryPersistence_.reset();
    profileUiPersistence_.reset();++profileUiEpoch_;
    raidActionState_.cancel();
    activeRaidRecoveryProfile_.reset();
    resetWorldClockRuntime();
    configuredBaseWeaponAssetId_.reset();
    developerWeaponOverrides_.clear();
    deferredRaidBasePresentationEvents_.clear();
    alphaRaidActive_ = false;
    recoveredAbandonedRaid_ = recoveredPendingRaid;
    state_ = GameSessionState::BetweenRaids;
    raidNumber_ = profile_.committedSettlements.size() + 1U;
    return true;
}

WarehouseCatalogGrantReceipt GameSession::grantDeveloperWarehouseCatalog()
{
    ProfileState candidate = profile_;
    WarehouseCatalogGrantReceipt receipt =
        ::grantDeveloperWarehouseCatalog(
            candidate,
            publishedContentRegistry());
    if (!receipt.succeeded || receipt.alreadyGranted)
    {
        return receipt;
    }
    if (!commitProfileCandidate(std::move(candidate)))
    {
        receipt.succeeded = false;
        receipt.message = persistenceMessage_;
        receipt.revision = profile_.revision;
    }
    return receipt;
}

bool GameSession::developerWarehouseCatalogGranted() const noexcept
{
    return profile_.committedTransactions.contains(
        kFirstBatchDeveloperWarehouseCatalogTransaction);
}

bool GameSession::commitProfileCandidate(
    ProfileState candidate,
    bool persist)
{
    if (!candidate.pendingRaid && !candidate.activeBaseDefense)
        learnGunComponents(candidate, publishedContentRegistry());
    if(profileUiCommitPending()){persistenceMessage_="WAIT FOR THE ACTIVE SAVE";return false;}
    if (inventoryPersistencePending())
    {
        bool changesInventory = persist || candidate.assets.records().size() != profile_.assets.records().size();
        if (!changesInventory)
            for (const auto &[id, asset] : candidate.assets.records())
            {
                const auto *before = profile_.assets.find(id);
                if (!before || before->location != asset.location || before->quantity != asset.quantity ||
                    before->orientation != asset.orientation) { changesInventory = true; break; }
            }
        if (changesInventory)
        {
            requestInventoryPersistenceBarrier();
            updateInventoryPersistence(0);
            // This candidate predates the confirmation above. A fresh retry
            // must be built from the confirmed prefix even when it just saved.
            persistenceMessage_ = "INVENTORY SAVE PENDING | RETRY AFTER CONFIRMATION";
            return false;
        }
    }
    if (baseDefenseActive())
    {
        // Commands join the current coherent Base activity. Only start/end/
        // quit are durability barriers; no inventory or fire callback writes.
        if (baseDefenseSaveBlocked_) return false;
        if (!captureBaseDefenseCheckpoint(candidate))
        {
            baseDefenseSimulationRejected_ = baseDefenseSaveBlocked_ = true;
            persistenceMessage_ = "DEFENSE SIMULATION REJECTED | RETRY RELOADS LAST CHECKPOINT";
            return false;
        }
        profile_ = std::move(candidate);
        worldClockDirty_ = true;
        return true;
    }
    std::string saveMessage;
    if (persist && !drainBaseDailyCheckpoint()) return false;
    if (persist && saveRepository_.has_value())
    {
        const SaveWriteResult result = saveRepository_->save(
            candidate,
            publishedContentRegistry().contentVersion());
        if (!result.succeeded)
        {
            persistenceMessage_ = result.message;
            return false;
        }
        saveMessage = result.message;
    }
    profile_ = std::move(candidate);
    if (persist)
    {
        worldClockDirty_ = false;
        worldClockCheckpointElapsedSeconds_ = 0.0F;
    }
    persistenceMessage_ = std::move(saveMessage);
    return true;
}

void GameSession::refreshLoadoutTutorial()
{
    if (profile_.tutorial != TutorialProgress::PrepareLoadout ||
        profile_.revision == std::numeric_limits<ProfileRevision>::max())
    {
        return;
    }
    const LoadoutReadinessProjection readiness = projectLoadoutReadiness(
        profile_,
        publishedContentRegistry(),
        kStarterLoadoutArchetype);
    if (!readiness.ready())
    {
        return;
    }
    ProfileState candidate = profile_;
    candidate.tutorial = TutorialProgress::FindRaidGate;
    ++candidate.revision;
    static_cast<void>(commitProfileCandidate(std::move(candidate)));
}

void GameSession::noteBaseFacility(BaseFacilityKind facility)
{
    if (!profile_.homeFounding.established) return;
    TutorialProgress next = profile_.tutorial;
    if (profile_.tutorial == TutorialProgress::FindStorage &&
        facility == BaseFacilityKind::Storage)
    {
        next = TutorialProgress::PrepareLoadout;
    }
    else if (profile_.tutorial == TutorialProgress::FindRaidGate &&
             facility == BaseFacilityKind::RaidGate &&
             profile_.homeFounding.hintsDismissed)
    {
        next = TutorialProgress::Complete;
    }
    if (next == profile_.tutorial ||
        profile_.revision == std::numeric_limits<ProfileRevision>::max())
    {
        return;
    }
    ProfileState candidate = profile_;
    candidate.tutorial = next;
    ++candidate.revision;
    static_cast<void>(commitProfileCandidate(std::move(candidate)));
}
