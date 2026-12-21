#include "game_session.h"
#include "game_session_event.h"
#include "stable_random.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>
#include <variant>

namespace
{
    constexpr float kRaidContainerReach{72.0F};
    constexpr float kFreightUnlockSeconds{2.0F};
    constexpr float kPickSeconds{4.0F};
    constexpr float kFreightBreachSeconds{1.5F};
    constexpr float kRoadBlockadeBreachSeconds{3.0F};
}

std::uint64_t
GameSession::conditionalExtractionWeightLimitGrams() const noexcept
{
    return world_ == nullptr
        ? 0U
        : world_->conditionalExtractionMaximumWeightGrams();
}

bool GameSession::conditionalExtractionEligible() const
{
    if (raidFuelExtractionEnabled()) return findCarriedRaidFuel(profile_).has_value();
    const std::uint64_t limit = conditionalExtractionWeightLimitGrams();
    return alphaRaidActive_ && limit > 0U &&
           currentRaidCarriedWeightGrams() <= limit;
}

bool GameSession::raidFuelExtractionEnabled() const noexcept
{
    return alphaRaidActive_ && world_ && world_->raidSession().usesFuelExtraction();
}

bool GameSession::raidWorldInteractionAvailable(bool inventoryOpen) const noexcept
{
    return !inventoryOpen && !raidActionState_.active().has_value() &&
        (!world_ || !world_->melee().blocksActions()) &&
        !(selfRecoveryCacheInRange() && profile_.pendingRaid.has_value() &&
          profile_.pendingRaid->selfRecovery.has_value() &&
          !profile_.pendingRaid->selfRecovery->opened);
}

bool GameSession::canCallSignalExtraction(bool inventoryOpen) const noexcept
{
    if (!world_ || !raidWorldInteractionAvailable(inventoryOpen))
        return false;
    GameplayInput input;
    input.inventoryOpen = inventoryOpen;
    input.conditionalExtractionEligible =
        !raidFuelExtractionEnabled() && conditionalExtractionEligible();
    return world_->canCallSignalExtraction(input);
}

RaidFieldTradeAccess GameSession::fieldIntelligenceTradeStatus() const noexcept
{
    if (!alphaRaidActive_ || developerRange_ || !world_ ||
        state_ != GameSessionState::InRaid || !profile_.pendingRaid ||
        !profile_.pendingRaid->fieldIntelligenceTrade ||
        profileUiCommitPending() || inventoryPersistencePending() ||
        !raidWorldInteractionAvailable(false))
        return RaidFieldTradeAccess::Unavailable;
    return world_->fieldIntelligenceTradeStatus();
}

std::optional<RaidFieldTradeView> GameSession::fieldIntelligenceTradeView() const
{
    return queryRaidFieldTrade(profile_, publishedContentRegistry());
}

bool GameSession::sellFieldIntelligenceDocument(AssetInstanceId assetId)
{
    if (fieldIntelligenceTradeStatus() != RaidFieldTradeAccess::Available ||
        (lastIncomingDamage_ && lastIncomingDamage_->damageApplied > 0))
        return false;
    return executeRaidFieldDocumentSale(profile_, assetId);
}

RaidFieldBarterPlan GameSession::queryFieldBarter(std::size_t index) const
{
    auto plan = queryRaidFieldBarter(profile_, publishedContentRegistry(), index);
    if (fieldIntelligenceTradeStatus() != RaidFieldTradeAccess::Available ||
        (lastIncomingDamage_ && lastIncomingDamage_->damageApplied > 0))
    {
        plan.canCommit = false;
        plan.message = "field trader is unavailable";
    }
    return plan;
}

bool GameSession::exchangeFieldBarter(std::size_t index, AssetInstanceId input, ProfileRevision expectedRevision)
{
    if (fieldIntelligenceTradeStatus() != RaidFieldTradeAccess::Available ||
        (lastIncomingDamage_ && lastIncomingDamage_->damageApplied > 0))
        return false;
    if (!executeRaidFieldBarter(profile_, publishedContentRegistry(), index, input, expectedRevision))
        return false;
    learnGunComponents(profile_,publishedContentRegistry());
    checkpointGunKnowledge();
    return true;
}

RaidFieldCacheReadPlan GameSession::queryFieldCacheClue(AssetInstanceId documentId) const
{
    if (!alphaRaidActive_ || developerRange_ || !world_ || state_ != GameSessionState::InRaid ||
        profileUiCommitPending() || inventoryPersistencePending() || world_->player().isDead() ||
        world_->player().isControlled() || !raidWorldInteractionAvailable(false))
        return {false, "FIELD CACHE CLUE UNAVAILABLE", profile_.revision};
    return queryRaidFieldCacheClue(profile_, documentId);
}

bool GameSession::readFieldCacheClue(AssetInstanceId documentId, ProfileRevision expectedRevision)
{
    const bool read = queryFieldCacheClue(documentId).canCommit &&
        executeRaidFieldCacheClue(profile_, documentId, expectedRevision);
    persistenceMessage_ = read ? "FIELD CACHE CLUE READ" : "FIELD CACHE CLUE UNAVAILABLE";
    return read;
}

bool GameSession::searchFieldCache()
{
    if (!fieldClueCacheInRange() || profileUiCommitPending() || inventoryPersistencePending() ||
        !raidWorldInteractionAvailable(false) || world_->player().isDead() || world_->player().isControlled())
    {
        persistenceMessage_ = "FIELD CACHE UNAVAILABLE";
        return false;
    }
    const auto observation = world_->raidObservationKey();
    const auto receipt = collectRaidFieldCache(profile_, publishedContentRegistry(),
        {profile_.revision, nextRaidTransaction("field-cache")}, world_->raidObservation(), observation);
    if (receipt.succeeded)
    {
        presentationEvents_.push_back(GameSessionPresentationEvent::LootPickedUp);
        persistenceMessage_ = "FIELD CACHE SEARCHED";
        checkpointGunKnowledge();
    }
    else
        persistenceMessage_ = receipt.error == DomainErrorCode::Capacity ? "FIELD CACHE STORAGE FULL" : "FIELD CACHE UNAVAILABLE";
    return receipt.succeeded;
}

bool GameSession::buyFieldIntelligenceOffer(std::size_t index)
{
    if (fieldIntelligenceTradeStatus() != RaidFieldTradeAccess::Available ||
        (lastIncomingDamage_ && lastIncomingDamage_->damageApplied > 0))
        return false;
    const auto view = fieldIntelligenceTradeView();
    if (!view || index >= view->offers.size() ||
        !executeRaidFieldIntelligencePurchase(profile_, publishedContentRegistry(), index))
        return false;

    const auto &offer = view->offers[index];
    if (offer.mapId == profile_.pendingRaid->mapDefinitionId)
        world_->grantFieldIntelligence(offer.category);
    return true;
}

void GameSession::cancelRaidCredentialInteraction() noexcept
{
    if (world_) world_->interruptCredentialInteraction();
}

void GameSession::cancelRaidFuelExtraction() noexcept
{
    if (world_) world_->interruptFuelExtraction();
}

RaidSceneContainerAccess GameSession::raidSceneAccess(AssetInstanceId id) const
{
    const auto p=world_->player().position();
    const float half=world_->player().size()*0.5F;
    RaidSceneContainerAccess access{id,world_->activeRaidSpaceId(),{p.x+half,p.y+half},std::nullopt};
    if (profile_.pendingRaid && profile_.pendingRaid->selfRecovery)
    {
        const auto &pursuit = profile_.pendingRaid->selfRecovery->pursuit;
        if (pursuit && pursuit->corpseAssetId == id && !world_->lostWeaponCorpseObservable())
            return access;
    }
    access.observation=world_->raidObservation();
    access.currentObservation=world_->raidObservationKey();
    return access;
}

bool GameSession::raidSceneContainerAvailable(AssetInstanceId id) const
{
    if (!alphaRaidActive_ || !world_ || !world_->raidSession().isActive() || world_->player().isDead() || world_->player().isControlled()) return false;
    return raidSceneContainerAccessible(profile_, raidSceneAccess(id));
}

bool GameSession::canOpenRaidSceneContainer(AssetInstanceId id) const
{
    return raidSceneContainerAvailable(id) && raidWorldInteractionAvailable(false) && !world_->raidSpacePortalInteractionInRange();
}

std::optional<AssetInstanceId> GameSession::nearbyRaidSceneContainer() const
{
    const auto target = nearestObservableRaidSceneContainer();
    return target && !raidSceneContainerLocked(profile_, *target) ? target : std::nullopt;
}

std::vector<AssetInstanceId> GameSession::raidSearchTargets() const
{
    std::vector<std::pair<float, AssetInstanceId>> candidates;
    if (!alphaRaidActive_ || !world_ || !world_->raidSession().isActive() ||
        world_->player().isDead() || world_->player().isControlled() ||
        !raidWorldInteractionAvailable(false) || world_->raidSpacePortalInteractionInRange())
        return {};

    const auto p = world_->player().position();
    const float half = world_->player().size() * 0.5F;
    for (const auto &[id, asset] : profile_.assets.records())
    {
        Vec2 position{};
        if (const auto *scene = std::get_if<RaidSceneContainerAssetLocation>(&asset.location))
            position = scene->position;
        else if (const auto *corpse = std::get_if<RaidCorpseContainerAssetLocation>(&asset.location);
                 corpse && corpse->deathPosition)
            position = *corpse->deathPosition;
        else
            continue;
        const float dx = position.x - p.x - half, dy = position.y - p.y - half;
        const float distance = dx * dx + dy * dy;
        if (distance <= kRaidContainerReach * kRaidContainerReach &&
            raidSceneContainerObservable(profile_, raidSceneAccess(id)))
            candidates.emplace_back(distance, id);
    }
    std::ranges::sort(candidates);
    std::vector<AssetInstanceId> result;
    result.reserve(candidates.size());
    for (const auto &row : candidates) result.push_back(row.second);
    return result;
}

void GameSession::focusRaidSearch(AssetInstanceId id)
{
    if (id == freightUnlock_.focus) return;
    cancelRaidFreightUnlock();
    freightUnlock_.failureSeconds = 0;
    freightUnlock_.focus = id;
}

std::optional<AssetInstanceId> GameSession::nearestObservableRaidSceneContainer() const
{
    const auto targets = raidSearchTargets();
    if (targets.empty()) return std::nullopt;
    const AssetInstanceId focus = freightUnlock_.focus;
    if (std::ranges::find(targets, focus) != targets.end()) return focus;
    return targets.front();
}

bool GameSession::isRaidPickBox(AssetInstanceId id) const noexcept
{
    return profile_.pendingRaid && profile_.pendingRaid->pickBox &&
           profile_.pendingRaid->pickBox->containerAssetId == id;
}

bool GameSession::raidLockpickCarried() const
{
    return std::ranges::any_of(profile_.assets.records(), [&](const auto &entry) {
        return entry.second.definitionId == kRaidLockpickId && assetIsCarried(profile_, entry.first);
    });
}

bool GameSession::isRaidFreightCrate(AssetInstanceId id) const noexcept
{
    return profile_.pendingRaid && profile_.pendingRaid->sealedFreightCrate &&
        profile_.pendingRaid->sealedFreightCrate->containerAssetId == id;
}

std::optional<AssetInstanceId> GameSession::nearbyLockedFreightCrate() const
{
    if (state_ != GameSessionState::InRaid || !profile_.pendingRaid || !world_) return std::nullopt;
    const auto &raid = *profile_.pendingRaid;
    const auto close = [&](const auto &box) {
        if (!box || box->unlocked) return false;
        const auto *asset = profile_.assets.find(box->containerAssetId);
        const auto *scene = asset ? std::get_if<RaidSceneContainerAssetLocation>(&asset->location) : nullptr;
        if (!scene || scene->spaceId != world_->activeRaidSpaceId()) return false;
        const auto p = world_->player().position();
        const float half = world_->player().size() * .5F;
        const float dx = scene->position.x-p.x-half, dy = scene->position.y-p.y-half;
        return dx*dx + dy*dy <= kRaidContainerReach*kRaidContainerReach;
    };
    if (!close(raid.sealedFreightCrate) && !close(raid.pickBox)) return std::nullopt;
    const auto target = nearestObservableRaidSceneContainer();
    return target && raidSceneContainerLocked(profile_, *target) ? target : std::nullopt;
}

std::optional<RaidFreightUnlockProjection> GameSession::raidFreightUnlock() const
{
    const auto target = nearbyLockedFreightCrate();
    if (!target) return std::nullopt;
    const bool pick = isRaidPickBox(*target);
    const float progress = freightUnlock_.target == target
        ? freightUnlock_.elapsedSeconds / (pick ? kPickSeconds : kFreightUnlockSeconds) : 0.0F;
    return RaidFreightUnlockProjection{*target, pick ? raidLockpickCarried() : raidFreightCrateKeyCarried(profile_), progress};
}

std::optional<AssetInstanceId> GameSession::takeOpenedRaidFreightCrate() noexcept
{
    return std::exchange(freightUnlock_.opened, std::nullopt);
}

void GameSession::cancelRaidFreightUnlock() noexcept
{
    freightUnlock_.target.reset();
    freightUnlock_.opened.reset();
    freightUnlock_.elapsedSeconds = 0.0F;
    // Once this gesture chose the lock, it cannot become a different world
    // interaction simply because a modal or loss of sight interrupted it.
}

void GameSession::prepareRaidFreightUnlock(
    const GameplayInput &rawInput, GameplayInput &input, GameplayInput &simulationInput)
{
    if ((!profile_.pendingRaid || (!profile_.pendingRaid->sealedFreightCrate && !profile_.pendingRaid->pickBox)) &&
        !freightUnlock_.consumesInteraction)
        return;

    const bool modal = input.inventoryOpen || input.freezeObservationDirection || input.throwableModal;
    if (rawInput.interactJustPressed || (!rawInput.interactPressed && !modal))
    {
        cancelRaidFreightUnlock();
        freightUnlock_.consumesInteraction = false;
    }

    const bool conflict = modal || input.fireJustPressed || input.firePressed ||
        input.meleeJustPressed || input.meleePressed || input.reloadJustPressed ||
        input.reloadGestureJustPressed || !input.raidReloadIntents.empty() ||
        input.healJustPressed || input.weaponSlotJustPressed.has_value() ||
        world_->player().isControlled();
    if (!freightUnlock_.consumesInteraction && simulationInput.interactJustPressed && !modal)
    {
        if (const auto target = nearbyLockedFreightCrate())
        {
            freightUnlock_.consumesInteraction = true;
            freightUnlock_.focus = *target;
            freightUnlock_.failureSeconds = 0;
            if (isRaidPickBox(*target) && !raidLockpickCarried())
                persistenceMessage_ = "LOCKPICK REQUIRED";
            else if (!isRaidPickBox(*target) && !raidFreightCrateKeyCarried(profile_))
                persistenceMessage_ = "FREIGHT CRATE REQUIRES KEY";
            else if (simulationInput.interactPressed && !conflict)
                freightUnlock_.target = target;
        }
    }

    if (!freightUnlock_.consumesInteraction) return;
    if (!simulationInput.interactPressed || conflict) cancelRaidFreightUnlock();
    input.interactJustPressed = input.interactPressed = false;
    simulationInput.interactJustPressed = simulationInput.interactPressed = false;
    simulationInput.credentialInvestigationAllowed = false;
}

void GameSession::advanceRaidFreightUnlock(float deltaTime)
{
    if (freightUnlock_.failureSeconds > 0.F && std::isfinite(deltaTime) && deltaTime > 0.F)
        freightUnlock_.failureSeconds = std::max(0.F, freightUnlock_.failureSeconds - deltaTime);
    if (!freightUnlock_.target) return;
    if (world_->spaceTransitionedLastUpdate() || nearbyLockedFreightCrate() != freightUnlock_.target)
    {
        cancelRaidFreightUnlock();
        return;
    }
    if (!std::isfinite(deltaTime) || deltaTime <= 0.0F) return;
    const bool pick = isRaidPickBox(*freightUnlock_.target);
    if (pick && !raidLockpickCarried()) { cancelRaidFreightUnlock(); return; }
    freightUnlock_.elapsedSeconds += deltaTime;
    if (freightUnlock_.elapsedSeconds < (pick ? kPickSeconds : kFreightUnlockSeconds)) return;

    const AssetInstanceId target = *freightUnlock_.target;
    cancelRaidFreightUnlock();
    if (pick)
    {
        // Only a completed hold advances this lock's stream. Leave map, loot,
        // key access and the independent breach-tool stream untouched.
        auto &raid = *profile_.pendingRaid;
        auto &box = *raid.pickBox;
        Pcg32 random{raid.seed ^ target, 0x7069636b00000000ULL + box.attempts};
        ++box.attempts;
        ++profile_.revision;
        if (random.bounded(3U) == 0U) {
            freightUnlock_.failureSeconds = .79F;
            return;
        }
        box.unlocked = true;
        freightUnlock_.opened = target;
        return;
    }
    const auto receipt = unlockRaidFreightCrate(profile_, raidSceneAccess(target),
        {profile_.revision, nextRaidTransaction("unlock-freight-crate")});
    if (receipt.succeeded) freightUnlock_.opened = target;
    else persistenceMessage_ = receipt.message;
}

bool GameSession::freightBreachToolCarried(AssetInstanceId id) const noexcept
{
    const auto *asset = profile_.assets.find(id);
    return asset && asset->definitionId == kFreightBreachWedgesId &&
        asset->quantity == 1U && std::holds_alternative<StoredAssetLocation>(asset->location) &&
        assetIsCarried(profile_, id);
}

std::optional<AssetInstanceId> GameSession::carriedFreightBreachTool() const
{
    const auto &assets = profile_.assets.records();
    const auto found = std::find_if(assets.begin(), assets.end(), [&](const auto &entry) {
        return entry.second.definitionId == kFreightBreachWedgesId &&
            freightBreachToolCarried(entry.first);
    });
    if (found == assets.end())
        return std::nullopt;
    return found->first;
}

std::optional<RaidFreightBreachProjection> GameSession::raidFreightBreach() const
{
    if (state_ != GameSessionState::InRaid || !profile_.pendingRaid ||
        !profile_.pendingRaid->freightBreachEnabled || !world_->nearbyFreightBreachDoor())
        return std::nullopt;
    const bool holding = freightBreach_.target == RaidBreachTarget::FreightDoor &&
        freightBreach_.tool && freightBreachToolCarried(*freightBreach_.tool);
    return RaidFreightBreachProjection{
        holding || carriedFreightBreachTool().has_value(),
        holding ? freightBreach_.elapsedSeconds / kFreightBreachSeconds : 0.0F};
}

bool GameSession::roadBlockadeBreachAvailable() const
{
    const auto blockade = world_->roadBlockade();
    return blockade && blockade->canInteract && raidWorldInteractionAvailable(false) &&
        world_->raidSession().state() == RaidSessionState::InRaid &&
        !world_->raidSpacePortalInteractionInRange() &&
        !canCallSignalExtraction() && !world_->credentialInvestigationInRange() &&
        !world_->highRiskControlInteractionInRange() &&
        !world_->ordinarySurvivorRescueInteractionInRange();
}

std::optional<RaidFreightBreachProjection> GameSession::raidRoadBlockadeBreach() const
{
    if (state_ != GameSessionState::InRaid || !roadBlockadeBreachAvailable())
        return std::nullopt;
    const bool holding = freightBreach_.target == RaidBreachTarget::RoadBlockade &&
        freightBreach_.tool && freightBreachToolCarried(*freightBreach_.tool);
    if (!holding && (nearbyRaidLoot() || nearbyRaidSceneContainer()))
        return std::nullopt;
    return RaidFreightBreachProjection{
        holding || carriedFreightBreachTool().has_value(),
        holding ? freightBreach_.elapsedSeconds / kRoadBlockadeBreachSeconds : 0.0F};
}

void GameSession::cancelRaidFreightBreach() noexcept
{
    freightBreach_.tool.reset();
    freightBreach_.elapsedSeconds = 0.0F;
    freightBreach_.startingHealth = 0;
}

void GameSession::prepareRaidFreightBreach(
    const GameplayInput &rawInput, GameplayInput &input, GameplayInput &simulationInput)
{
    if (!profile_.pendingRaid || (!profile_.pendingRaid->freightBreachEnabled &&
        !(profile_.pendingRaid->highRiskCrisis && profile_.pendingRaid->highRiskCrisis->roadBlockade)))
        return;
    const bool modal = input.inventoryOpen || input.freezeObservationDirection || input.throwableModal;
    if (freightBreach_.consumesInteraction &&
        (rawInput.interactJustPressed || (!rawInput.interactPressed && !modal)))
    {
        cancelRaidFreightBreach();
        freightBreach_.consumesInteraction = false;
    }
    if (!freightBreach_.consumesInteraction && !simulationInput.interactJustPressed)
        return;
    const bool conflict = modal || !raidWorldInteractionAvailable(input.inventoryOpen) ||
        rawInput.fireJustPressed || rawInput.firePressed || simulationInput.fireJustPressed ||
        simulationInput.firePressed || rawInput.meleeJustPressed || rawInput.meleePressed ||
        rawInput.reloadJustPressed || rawInput.reloadGestureJustPressed ||
        !rawInput.raidReloadIntents.empty() || rawInput.healJustPressed ||
        rawInput.weaponSlotJustPressed.has_value() || playerThrowFlightActive() ||
        world_->player().isControlled() || world_->player().isDead();
    if (!freightBreach_.consumesInteraction && !conflict && simulationInput.interactJustPressed)
    {
        const bool atFreightDoor = profile_.pendingRaid->freightBreachEnabled &&
            world_->nearbyFreightBreachDoor().has_value();
        const bool atRoadBlockade = !atFreightDoor && roadBlockadeBreachAvailable() &&
            !nearbyRaidLoot() && !nearbyRaidSceneContainer();
        if (atFreightDoor || atRoadBlockade)
        {
            if (const auto tool = carriedFreightBreachTool())
            {
                freightBreach_.consumesInteraction = true;
                if (simulationInput.interactPressed)
                {
                    freightBreach_.tool = tool;
                    freightBreach_.startingHealth = world_->player().health();
                    freightBreach_.target = atRoadBlockade
                        ? RaidBreachTarget::RoadBlockade : RaidBreachTarget::FreightDoor;
                }
            }
            else if (atRoadBlockade || !nearbyRaidLoot())
            {
                freightBreach_.consumesInteraction = true;
                persistenceMessage_ = atRoadBlockade
                    ? "ROAD BREACH REQUIRES WEDGES" : "FREIGHT BREACH REQUIRES WEDGES";
            }
        }
    }
    if (!freightBreach_.consumesInteraction)
        return;
    if (!simulationInput.interactPressed || conflict)
        cancelRaidFreightBreach();
    // An interrupted hold never becomes a new world interaction.
    input.interactJustPressed = input.interactPressed = false;
    simulationInput.interactJustPressed = simulationInput.interactPressed = false;
    simulationInput.credentialInvestigationAllowed = false;
}

void GameSession::advanceRaidFreightBreach(float deltaTime)
{
    if (!freightBreach_.tool)
        return;
    const bool roadBlockade = freightBreach_.target == RaidBreachTarget::RoadBlockade;
    const bool targetAvailable = roadBlockade
        ? roadBlockadeBreachAvailable()
        : world_->nearbyFreightBreachDoor().has_value();
    if (world_->spaceTransitionedLastUpdate() || world_->player().isControlled() ||
        world_->player().health() < freightBreach_.startingHealth ||
        (lastIncomingDamage_ && lastIncomingDamage_->damageApplied > 0) ||
        !raidWorldInteractionAvailable(false) || !targetAvailable ||
        !freightBreachToolCarried(*freightBreach_.tool))
    {
        cancelRaidFreightBreach();
        return;
    }
    if (!std::isfinite(deltaTime) || deltaTime <= 0.0F)
        return;
    freightBreach_.elapsedSeconds += deltaTime;
    if (freightBreach_.elapsedSeconds < (roadBlockade ? kRoadBlockadeBreachSeconds : kFreightBreachSeconds))
        return;

    const AssetInstanceId tool = *freightBreach_.tool;
    cancelRaidFreightBreach();
    if (inventoryPersistencePending())
    {
        requestInventoryPersistenceBarrier();
        persistenceMessage_ = "INVENTORY SAVE PENDING";
        return;
    }
    if (profile_.revision == std::numeric_limits<ProfileRevision>::max())
    {
        persistenceMessage_ = "REVISION LIMIT";
        return;
    }
    const auto transaction = nextRaidTransaction(roadBlockade ? "breach-road-blockade" : "breach-freight-door");
    if (transaction.empty())
        return;
    const auto commitWedge = [&] {
        if (!freightBreachToolCarried(tool))
            return false;
        // A wedge is a single childless carried asset. The journal allocation
        // and world preparation precede the nonthrowing removal and switch.
        const auto [entry, inserted] = profile_.committedTransactions.insert(transaction);
        if (!inserted)
            return false;
        if (!profile_.assets.erase(tool))
        {
            profile_.committedTransactions.erase(entry);
            return false;
        }
        ++profile_.revision;
        return true;
    };
    const bool opened = roadBlockade ? world_->tryOpenRoadBlockade(commitWedge)
                                    : world_->tryOpenFreightBreachDoor(commitWedge);
    if (opened)
        persistenceMessage_ = roadBlockade ? "ROAD BREACH OPENED" : "FREIGHT BREACH OPENED";
}

InventoryPlan GameSession::queryRaidSceneContainerInventory(AssetInstanceId id, const InventoryCommand &command) const
{
    if (!raidSceneContainerAvailable(id)) return {false, DomainErrorCode::IllegalDestination, "Scene container is no longer accessible", profile_.revision};
    const RaidSceneContainerAccess access=raidSceneAccess(id);
    if (!raidSearchPermits(id, command))
        return {false, DomainErrorCode::IllegalDestination, "Search in progress", profile_.revision};
    return queryInventory(profile_, publishedContentRegistry(), command, &access);
}

InventoryReceipt GameSession::executeRaidSceneContainerInventory(AssetInstanceId id, const InventoryCommand &command, std::string transactionId)
{
    if (!raidSceneContainerAvailable(id)) return {false, false, DomainErrorCode::IllegalDestination, "Scene container is no longer accessible", profile_.revision};
    const RaidSceneContainerAccess access=raidSceneAccess(id);
    if (!raidSearchPermits(id, command))
        return {false, false, DomainErrorCode::IllegalDestination, "Search in progress", profile_.revision};
    const auto receipt = executeInventory(profile_, publishedContentRegistry(), command,
        {profile_.revision, std::move(transactionId)}, &access);
    if (receipt.succeeded && !receipt.alreadyCommitted) {
        checkpointGunKnowledge();
        raidSearchTransferred(id);
    }
    return receipt;
}

const RaidLootSnapshot *GameSession::fieldClueCacheLoot() const noexcept
{
    if (!profile_.pendingRaid || !profile_.pendingRaid->fieldClueCache)
        return nullptr;
    const auto &raid = *profile_.pendingRaid;
    const auto found = std::find_if(raid.loot.begin(), raid.loot.end(), [&](const auto &loot) {
        return loot.assetId == raid.fieldClueCache->rewardAssetId;
    });
    return found != raid.loot.end() ? &*found : nullptr;
}

bool GameSession::fieldClueCacheInRange() const
{
    const auto *loot = fieldClueCacheLoot();
    if (!loot || loot->collected || !alphaRaidActive_ || !world_ || !world_->raidSession().isActive() ||
        world_->player().isDead() || world_->player().isControlled() || !raidWorldInteractionAvailable(false) ||
        world_->activeRaidSpaceId() != loot->spaceId)
        return false;
    const auto *asset = profile_.assets.find(loot->assetId);
    const auto *ground = asset ? std::get_if<RaidGroundAssetLocation>(&asset->location) : nullptr;
    if (!ground || ground->raidId != profile_.pendingRaid->raidId || ground->lootSlotIndex != loot->slotIndex)
        return false;
    const Vec2 player = world_->player().position();
    const float half = world_->player().size() * 0.5F;
    const float dx = loot->position.x - (player.x + half);
    const float dy = loot->position.y - (player.y + half);
    return dx * dx + dy * dy <= 72.0F * 72.0F && world_->raidObservation().pointVisible(loot->position);
}

std::optional<AssetInstanceId> GameSession::nearbyRaidLoot() const
{
    if (!profile_.pendingRaid.has_value() && !developerRange_)
    {
        return std::nullopt;
    }
    const Vec2 playerPosition = world_->player().position();
    const float half = world_->player().size() / 2.0F;
    const Vec2 playerCenter{playerPosition.x + half, playerPosition.y + half};
    std::optional<AssetInstanceId> result;
    float bestDistance = 72.0F * 72.0F;
    if(profile_.pendingRaid)for (const RaidLootSnapshot &loot : profile_.pendingRaid->loot)
    {
        if (profile_.pendingRaid->fieldClueCache && loot.assetId == profile_.pendingRaid->fieldClueCache->rewardAssetId)
            continue;
        if (!raidLootAccessible(loot))
        {
            continue;
        }
        const AssetRecord *asset = profile_.assets.find(loot.assetId);
        if (asset == nullptr ||
            !std::holds_alternative<RaidGroundAssetLocation>(asset->location))
        {
            continue;
        }
        const float dx = loot.position.x - playerCenter.x;
        const float dy = loot.position.y - playerCenter.y;
        const float distance = dx * dx + dy * dy;
        if (distance <= bestDistance)
        {
            bestDistance = distance;
            result = loot.assetId;
        }
    }
    for (auto id : droppedRaidMagazineIds())
    {
        const auto *asset = profile_.assets.find(id);
        std::optional<Vec2> point;
        if(asset) {
            if(const auto *drop=std::get_if<RaidDroppedMagazineLocation>(&asset->location))point=drop->position;
            if(const auto *drop=std::get_if<TrainingDroppedMagazineLocation>(&asset->location))point=drop->position;
        }
        if(!point || !world_->raidBoundsObservable({{point->x-12,point->y-12},{24,24}}))continue;
        const float dx=point->x-playerCenter.x,dy=point->y-playerCenter.y;
        if (dx * dx + dy * dy <= bestDistance)
        { bestDistance = dx * dx + dy * dy; result = id; }
    }
    for (const auto &[id, asset] : profile_.assets.records())
    {
        const auto *drop=std::get_if<RaidDroppedBatteryLocation>(&asset.location);
        if (!drop || drop->spaceId!=world_->activeRaidSpaceId() || !world_->raidBoundsObservable({{drop->position.x-12,drop->position.y-12},{24,24}})) continue;
        const float dx=drop->position.x-playerCenter.x, dy=drop->position.y-playerCenter.y;
        if (dx*dx+dy*dy<=bestDistance) { bestDistance=dx*dx+dy*dy; result=id; }
    }
    for (const auto id : droppedRaidBackpackIds_)
    {
        const auto point = observableRaidBackpackPosition(id);
        if (!point) continue;
        const float dx = point->x - playerCenter.x;
        const float dy = point->y - playerCenter.y;
        const float distance = dx * dx + dy * dy;
        if (distance <= bestDistance)
        {
            bestDistance = distance;
            result = id;
        }
    }
    return result;
}

bool GameSession::raidLootAccessible(
    const RaidLootSnapshot &loot) const
{
    if(!world_ || loot.spaceId!=world_->activeRaidSpaceId() ||
       (loot.requiresHighRisk && world_->raidSession().phase()!=RaidPhase::HighRisk))return false;
    const auto *asset=profile_.assets.find(loot.assetId);
    if(!asset)return false;
    const Vec2 size=publishedContentRegistry().item(asset->definitionId).worldRenderSize;
    return world_->raidBoundsObservable({{loot.position.x-size.x*0.5F,loot.position.y-size.y*0.5F},size});
}

bool GameSession::selfRecoveryCacheInRange() const noexcept
{
    if (!alphaRaidActive_ || world_ == nullptr ||
        !profile_.pendingRaid.has_value() ||
        !profile_.pendingRaid->selfRecovery.has_value() ||
        profile_.pendingRaid->selfRecovery->opened ||
        profile_.pendingRaid->selfRecovery->pursuit ||
        world_->activeRaidSpaceId() != outdoorRaidSpaceId())
    {
        return false;
    }
    const Vec2 playerPosition = world_->player().position();
    const float half = world_->player().size() * 0.5F;
    const Vec2 playerCenter{
        playerPosition.x + half,
        playerPosition.y + half};
    const Vec2 cache = profile_.pendingRaid->selfRecovery->cachePosition;
    const float dx = cache.x - playerCenter.x;
    const float dy = cache.y - playerCenter.y;
    constexpr float kInteractionRadius = 82.0F;
    return world_->raidBoundsObservable({{cache.x-30,cache.y-22},{60,44}}) && dx * dx + dy * dy <=
        kInteractionRadius * kInteractionRadius;
}

std::optional<RaidSelfRecoveryProjection>
GameSession::raidSelfRecoveryProjection() const noexcept
{
    if (!profile_.pendingRaid.has_value() ||
        !profile_.pendingRaid->selfRecovery.has_value() ||
        profile_.pendingRaid->selfRecovery->pursuit)
    {
        return std::nullopt;
    }
    const RaidSelfRecoverySnapshot &recovery =
        *profile_.pendingRaid->selfRecovery;
    const float progress = recovery.opened
        ? 1.0F
        : std::clamp(
              selfRecoveryInteractionSeconds_ /
                  recovery.interactionDurationSeconds,
              0.0F,
              1.0F);
    return RaidSelfRecoveryProjection{
        recovery.sourceRecord.recordId,
        recovery.sourceRecord.mapDefinitionId,
        recovery.cachePosition,
        recovery.roots.size(),
        recovery.opened,
        selfRecoveryCacheInRange(),
        progress};
}
