#include "lost_raid_domain.h"
#include "home_perimeter_domain.h"
#include "game_session.h"

#include "base_defense_preparation.h"
#include "base_emergency_power_domain.h"
#include "base_resident_medical_domain.h"
#include "base_world.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <utility>

void GameSession::advanceBaseWorldClock(float deltaTime, bool allowAutomaticAdmission)
{
    if(profileUiCommitPending())return;
    // The safe, pre-base survey has no operating Base or catch-up debt.
    // This is a pause of the existing clock, not a second tutorial clock.
    if (!profile_.homeFounding.established) return;
    // During real-time defense the complete clock/combat checkpoint advances
    // together in updateBaseWorld, including while an inventory is open.
    if (baseDefenseActive()) return;
    if (alphaRaidActive_ || profile_.pendingRaid.has_value() ||
        state_ != GameSessionState::BetweenRaids)
    {
        return;
    }
    advanceBaseSiegeFromSimulation(deltaTime);
    advanceWorldClockFromSimulation(deltaTime, true, allowAutomaticAdmission);
}

BaseThreatProjection GameSession::baseThreatProjection() const noexcept
{
    return projectBaseThreat(profile_);
}

BaseAutoDefensePlan GameSession::baseAutoDefensePlan() const noexcept
{
    return queryBaseAutoDefense(profile_, publishedContentRegistry());
}

BaseAutoDefenseReceipt GameSession::executeBaseAutoDefense(
    std::string transactionId)
{
    ProfileState candidate = profile_;
    BaseAutoDefenseReceipt receipt = ::executeBaseAutoDefense(
        candidate,
        publishedContentRegistry(),
        CommandContext{profile_.revision, std::move(transactionId)});
    if (!receipt.succeeded)
    {
        persistenceMessage_ = receipt.message;
        return receipt;
    }
    if (!commitProfileCandidate(std::move(candidate)))
    {
        receipt.succeeded = false;
        receipt.error = DomainErrorCode::InvalidProfile;
        receipt.message = persistenceMessage_;
        receipt.revision = profile_.revision;
        return receipt;
    }
    baseSiegeWarningSecondAccumulator_ = 0.0F;
    return receipt;
}

bool GameSession::checkpointWorldClock()
{
    if(profileUiCommitPending())return baseDefenseActive()?checkpointBaseDefense(true):checkpointBaseDaily(true);
    if (!alphaRaidActive_ && !preparePlayerActivityBoundary(false)) return false;
    if (baseDefenseActive()) return checkpointBaseDefense(true);
    if (alphaRaidActive_ || profile_.pendingRaid.has_value())
    {
        persistenceMessage_ =
            "active Raid time can only be saved by Settlement";
        return false;
    }
    return retryBaseDailySave();
}

WorldClockProjection GameSession::worldClockProjection() const noexcept
{
    return projectWorldClock(profile_.worldClock);
}

std::optional<RaidTravelPreview> GameSession::raidTravelPreview(
    const MapDefinitionId &mapDefinitionId) const noexcept
{
    try
    {
        return queryRaidTravel(
            profile_,
            publishedContentRegistry(),
            publishedContentRegistry().map(mapDefinitionId));
    }
    catch (...)
    {
        return std::nullopt;
    }
}

std::vector<LostRaidRecordProjection>
GameSession::lostRaidRecordProjections() const
{
    return queryLostRaidRecords(profile_, publishedContentRegistry());
}

LostRaidAgingPreview GameSession::lostRaidAgingPreview() const noexcept
{
    return queryLostRaidAging(profile_);
}

RecoveryTaskQuote GameSession::recoveryTaskQuote(
    const std::string &recordId) const
{
    return queryStartRecoveryTask(
        profile_, publishedContentRegistry(), recordId);
}

std::optional<RecoveryTaskProjection>
GameSession::recoveryTaskProjection() const
{
    return queryRecoveryTask(profile_, publishedContentRegistry());
}

RecoveryTaskReceipt GameSession::startRecoveryTask(
    const std::string &recordId,
    std::string transactionId)
{
    ProfileState candidate = profile_;
    RecoveryTaskReceipt receipt = executeStartRecoveryTask(
        candidate, publishedContentRegistry(), recordId,
        CommandContext{profile_.revision, std::move(transactionId)});
    if (!receipt.succeeded)
    {
        return receipt;
    }
    if (!commitProfileCandidate(std::move(candidate)))
    {
        receipt.succeeded = false;
        receipt.error = DomainErrorCode::InvalidProfile;
        receipt.message = persistenceMessage_;
        receipt.revision = profile_.revision;
    }
    return receipt;
}

RecoveryTaskReceipt GameSession::cancelRecoveryTask(
    std::string transactionId)
{
    ProfileState candidate = profile_;
    RecoveryTaskReceipt receipt = executeCancelRecoveryTask(
        candidate, publishedContentRegistry(),
        CommandContext{profile_.revision, std::move(transactionId)});
    if (!receipt.succeeded)
    {
        return receipt;
    }
    if (!commitProfileCandidate(std::move(candidate)))
    {
        receipt.succeeded = false;
        receipt.error = DomainErrorCode::InvalidProfile;
        receipt.message = persistenceMessage_;
        receipt.revision = profile_.revision;
    }
    return receipt;
}

RecoveryTaskReceipt GameSession::collectRecoveryTask(
    std::string transactionId)
{
    ProfileState candidate = profile_;
    RecoveryTaskReceipt receipt = executeCollectRecoveryTask(
        candidate, publishedContentRegistry(),
        CommandContext{profile_.revision, std::move(transactionId)});
    if (!receipt.succeeded)
    {
        return receipt;
    }
    if (!commitProfileCandidate(std::move(candidate)))
    {
        receipt.succeeded = false;
        receipt.error = DomainErrorCode::InvalidProfile;
        receipt.message = persistenceMessage_;
        receipt.revision = profile_.revision;
    }
    return receipt;
}

void GameSession::advanceWorldClockFromSimulation(
    float deltaTime,
    bool allowPeriodicCheckpoint,
    bool allowAutomaticAdmission)
{
    if (profileUiCommitPending() || baseDailySaveBlocked_ || !std::isfinite(deltaTime) || deltaTime <= 0.0F)
    {
        return;
    }
    const double scaledSeconds =
        pendingWorldSeconds_ +
        static_cast<double>(deltaTime) *
            static_cast<double>(kWorldSecondsPerSimulationSecond);
    const double wholeMinutes = std::floor(
        scaledSeconds / static_cast<double>(kWorldMinutesPerHour));
    const double maximumMinutes = static_cast<double>(
        std::numeric_limits<std::uint64_t>::max());
    const std::uint64_t minutes = wholeMinutes >= maximumMinutes
        ? std::numeric_limits<std::uint64_t>::max()
        : static_cast<std::uint64_t>(wholeMinutes);
    const double remainingWorldSeconds = minutes ==
            std::numeric_limits<std::uint64_t>::max()
        ? 0.0
        : scaledSeconds -
              static_cast<double>(minutes) *
                  static_cast<double>(kWorldMinutesPerHour);

    if (minutes > 0U)
    {
        if (!allowPeriodicCheckpoint &&
            ((alphaRaidActive_ && profile_.pendingRaid.has_value()) || baseDefenseActive()))
        {
            // The active Raid owns an already validated, in-memory Profile.
            // Copying that Profile once per world minute also copied the full
            // frozen megamap (several MiB) and produced a deterministic
            // ~70 ms main-thread hitch every real second. Advance the owned
            // runtime state in place instead. Each time consumer is an
            // idempotent domain operation; Settlement still performs the
            // ordinary full candidate validation and atomic save.
            const WorldClockAdvanceResult advanced =
                advanceWorldClock(profile_.worldClock, minutes);
            if (advanced.minutesApplied == 0U)
            {
                persistenceMessage_ = "active Raid world clock overflow";
                pendingWorldSeconds_ = scaledSeconds;
                return;
            }
            const bool trainingWasActive = profile_.activeEngineeringTraining.has_value();
            const auto [demand, construction, manufacturing, residentTreatment] =
                synchronizeBaseWorkThrough(profile_, publishedContentRegistry(), advanced.minutesApplied);
            const bool trainingCompleted = trainingWasActive && !profile_.activeEngineeringTraining;
            const RecoveryTaskAdvanceResult recovery =
                applyRecoveryTaskThrough(profile_);
            const bool revisionRequired =
                construction.completed || manufacturing.completed ||
                residentTreatment.completed || recovery.becameReady || trainingCompleted;
            if (revisionRequired)
            {
                if (profile_.revision ==
                    std::numeric_limits<ProfileRevision>::max())
                {
                    persistenceMessage_ =
                        "active Raid timed completion revision overflow";
                    state_ = GameSessionState::SettlementBlocked;
                    pendingWorldSeconds_ = scaledSeconds;
                    return;
                }
                ++profile_.revision;
            }
            recordBaseCompletionEvents(
                construction,
                manufacturing,
                residentTreatment,
                alphaRaidActive_);
            static_cast<void>(demand);
            worldClockDirty_ = true;
            pendingWorldSeconds_ = remainingWorldSeconds;
            return;
        }

        ProfileState candidate = profile_;
        const WorldClockAdvanceResult advanced =
            advanceWorldClock(candidate.worldClock, minutes);
        if (advanced.minutesApplied > 0U)
        {
            const bool trainingWasActive = candidate.activeEngineeringTraining.has_value();
            const auto [demand, construction, manufacturing, residentTreatment] =
                synchronizeBaseWorkThrough(candidate, publishedContentRegistry(), advanced.minutesApplied);
            const bool trainingCompleted = trainingWasActive && !candidate.activeEngineeringTraining;
            const RecoveryTaskAdvanceResult recovery =
                applyRecoveryTaskThrough(candidate);
            const bool timedCompletion = construction.completed || manufacturing.completed ||
                residentTreatment.completed || recovery.becameReady || trainingCompleted;
            if (timedCompletion)
            {
                if (candidate.revision ==
                    std::numeric_limits<ProfileRevision>::max())
                {
                    persistenceMessage_ =
                        "construction completion revision overflow";
                    pendingWorldSeconds_ = scaledSeconds;
                    return;
                }
                ++candidate.revision;
            }
            const bool treatmentStarted = allowAutomaticAdmission &&
                candidate.residentMedicalReservePolicy.automaticAdmission && basePlayerWorld_ &&
                basePlayerWorld_->playerSafetyZone() == HomeRegionSafetyZone::SafeCore &&
                basePlayerWorld_->siteDefinitionId() == candidate.regionalOperations.technologyCore.baseSiteDefinitionId.value() &&
                tryStartAutomaticResidentTreatment(candidate, publishedContentRegistry());
            const ProfileValidationResult validation = validateProfileState(
                candidate,
                publishedContentRegistry());
            if (!validation.valid)
            {
                persistenceMessage_ = validation.message;
                pendingWorldSeconds_ = scaledSeconds;
                return;
            }
            if (timedCompletion || treatmentStarted)
            {
                auto prepared=std::make_shared<PreparedPlayerTransition>();
                prepared->kind=PreparedPlayerTransition::Kind::TimedBaseCompletion;
                prepared->construction=construction;prepared->manufacturing=manufacturing;
                prepared->residentTreatment=residentTreatment;prepared->pendingWorldSeconds=remainingWorldSeconds;
                const auto queued=enqueuePreparedProfileUi(std::move(candidate),std::nullopt,
                    ProfileUiCompletionKind::TimedBaseCompletion,std::nullopt,std::move(prepared));
                if(!queued.accepted)pendingWorldSeconds_=scaledSeconds;
                return;
            }
            else
            {
                if(!commitProfileCandidate(std::move(candidate),false)) {pendingWorldSeconds_=scaledSeconds;return;}
                worldClockDirty_ = true;
            }
        }
    }
    pendingWorldSeconds_ = remainingWorldSeconds;

    if (!allowPeriodicCheckpoint)
    {
        return;
    }
    worldClockCheckpointElapsedSeconds_ = std::min(
        kBaseClockCheckpointIntervalSeconds,
        worldClockCheckpointElapsedSeconds_ + deltaTime);
    if (worldClockDirty_ &&
        worldClockCheckpointElapsedSeconds_ >=
            kBaseClockCheckpointIntervalSeconds)
    {
        static_cast<void>(checkpointBaseDaily(false));
    }
}

void GameSession::advanceBaseSiegeFromSimulation(float deltaTime)
{
    if (baseDefenseActive() || baseDailySaveBlocked_) return;
    if (!std::isfinite(deltaTime) || deltaTime <= 0.0F ||
        alphaRaidActive_ || profile_.pendingRaid.has_value() ||
        state_ != GameSessionState::BetweenRaids)
    {
        return;
    }

    const float sourceAccumulator=baseSiegeWarningSecondAccumulator_;
    float warningAccumulator=sourceAccumulator;
    ProfileState candidate = profile_;
    const bool activated = activateBaseSiegeWarningIfEligible(candidate);
    bool changed = activated;
    if (activated)
    {
        candidate.baseDefenseWarning = prepareBaseDefenseWarning(candidate, publishedContentRegistry());
        if (candidate.revision ==
            std::numeric_limits<ProfileRevision>::max())
        {
            persistenceMessage_ = "Base siege warning revision overflow";
            return;
        }
        ++candidate.revision;
        warningAccumulator = 0.0F;
    }

    if (candidate.baseSiege.warningActive &&
        candidate.baseSiege.warningRemainingSeconds > 0U)
    {
        warningAccumulator += deltaTime;
        const std::uint32_t wholeSeconds = static_cast<std::uint32_t>(
            std::floor(warningAccumulator));
        if (wholeSeconds > 0U)
        {
            changed = advanceBaseSiegeWarning(candidate, wholeSeconds) ||
                changed;
            warningAccumulator -=
                static_cast<float>(wholeSeconds);
        }
    }

    if (!changed)
    {
        baseSiegeWarningSecondAccumulator_=warningAccumulator;return;
    }

    if (candidate.baseSiege.warningActive &&
        candidate.baseSiege.warningRemainingSeconds == 0U &&
        candidate.baseSiege.autoDefensePresetSaved)
    {
        const std::string transactionId =
            candidate.profileId + "-base-siege-auto-" +
            std::to_string(candidate.baseSiege.siegeSequence);
        const BaseAutoDefenseReceipt receipt = ::executeBaseAutoDefense(
            candidate,
            publishedContentRegistry(),
            CommandContext{candidate.revision, transactionId});
        if(!receipt.succeeded){persistenceMessage_=receipt.message;return;}
        auto prepared=std::make_shared<PreparedPlayerTransition>();prepared->kind=PreparedPlayerTransition::Kind::BaseSnapshot;
        prepared->warningAccumulatorSeconds=0.0F;
        const auto queued=enqueuePreparedProfileUi(std::move(candidate),std::nullopt,ProfileUiCompletionKind::BaseSnapshot,std::nullopt,std::move(prepared));
        if(!queued.accepted)baseSiegeWarningSecondAccumulator_=sourceAccumulator+deltaTime;
        return;
    }

    const ProfileValidationResult validation = validateProfileState(
        candidate, publishedContentRegistry());
    if (!validation.valid)
    {
        persistenceMessage_ = validation.message;
        return;
    }
    if (activated)
    {
        auto prepared=std::make_shared<PreparedPlayerTransition>();prepared->kind=PreparedPlayerTransition::Kind::BaseSnapshot;
        prepared->warningAccumulatorSeconds=warningAccumulator;
        const auto queued=enqueuePreparedProfileUi(std::move(candidate),std::nullopt,ProfileUiCompletionKind::BaseSnapshot,std::nullopt,std::move(prepared));
        if(!queued.accepted)baseSiegeWarningSecondAccumulator_=sourceAccumulator+deltaTime;
        return;
    }
    baseSiegeWarningSecondAccumulator_=warningAccumulator;
    profile_ = std::move(candidate);
    worldClockDirty_ = true;
}

void GameSession::resetWorldClockRuntime() noexcept
{
    weaponTriggerGate_.reset();
    freightUnlock_ = {};
    raidSearch_.reset();
    freightBreach_ = {};
    droppedRaidMagazineIds_.clear();
    droppedRaidBackpackIds_.clear();
    pendingWorldSeconds_ = 0.0;
    worldClockCheckpointElapsedSeconds_ = 0.0F;
    worldClockDirty_ = false;
    baseSiegeWarningSecondAccumulator_ = 0.0F;
}

void GameSession::recordBaseCompletionEvents(
    const BaseConstructionAdvanceResult &construction,
    const BaseManufacturingAdvanceResult &manufacturing,
    const ResidentTreatmentAdvanceResult &residentTreatment,
    bool deferUntilRaidSettlement)
{
    auto &events = deferUntilRaidSettlement
        ? deferredRaidBasePresentationEvents_
        : presentationEvents_;
    if (construction.completed)
    {
        switch (construction.target)
        {
        case BaseFacilityUpgradeTarget::Dormitory:
            events.push_back(
                GameSessionPresentationEvent::BaseDormitoryUpgradeCompleted);
            break;
        case BaseFacilityUpgradeTarget::KitchenWater:
            events.push_back(
                GameSessionPresentationEvent::BaseKitchenWaterUpgradeCompleted);
            break;
        case BaseFacilityUpgradeTarget::Workshop:
            events.push_back(
                GameSessionPresentationEvent::BaseWorkshopUpgradeCompleted);
            break;
        case BaseFacilityUpgradeTarget::Medical:
            events.push_back(
                GameSessionPresentationEvent::BaseMedicalUpgradeCompleted);
            break;
        case BaseFacilityUpgradeTarget::Generator:
            break;
        }
    }
    if (manufacturing.completed)
    {
        events.push_back(manufacturing.researchCompleted
            ? GameSessionPresentationEvent::BaseArmorRepairResearchCompleted
            : GameSessionPresentationEvent::BaseManufacturingCompleted);
    }
    if (residentTreatment.completed)
    {
        events.push_back(
            GameSessionPresentationEvent::BaseResidentTreatmentCompleted);
    }
}

void GameSession::publishDeferredRaidBasePresentationEvents()
{
    presentationEvents_.insert(
        presentationEvents_.end(),
        deferredRaidBasePresentationEvents_.begin(),
        deferredRaidBasePresentationEvents_.end());
    deferredRaidBasePresentationEvents_.clear();
}
