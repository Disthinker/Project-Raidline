#include "game_session.h"

#include <algorithm>
#include <cmath>

namespace {
constexpr float kDailyCheckpointSeconds = 0.25F;
// Two half-second work ticks share one snapshot. Combat and other changes
// still request the faster daily cadence and include the latest town state.
constexpr float kTownCheckpointSeconds = 1.0F;
constexpr double kMaximumDailySaveLagMilliseconds = 1000.0;
} // namespace

bool GameSession::baseDailySaveBlocked() const noexcept {
  return baseDailySaveBlocked_;
}

BaseDefenseCheckpointStatus GameSession::baseDailyCheckpointStatus() const {
  return baseDailyWriter_ ? baseDailyWriter_->snapshot()
                          : BaseDefenseCheckpointStatus{};
}

bool GameSession::prepareBaseDailyFrame(float deltaTime) {
  const auto status = baseDailyCheckpointStatus();
  baseDailySaveBlocked_ =
      status.failed ||
      (status.outstanding() &&
       status.durabilityLagMilliseconds >= kMaximumDailySaveLagMilliseconds);
  if (baseDailySaveBlocked_) {
    persistenceMessage_ = "BASE SAVE PROTECTION PAUSED | RETRY";
    return false;
  }
  if (std::isfinite(deltaTime) && deltaTime > 0.0F)
    baseDailyCheckpointElapsed_ =
        std::min(kTownCheckpointSeconds,
                 baseDailyCheckpointElapsed_ + std::min(deltaTime, 0.1F));
  return true;
}

void GameSession::finishBaseDailyFrame() {
  if ((worldClockDirty_ && baseDailyCheckpointElapsed_ >= kDailyCheckpointSeconds) ||
      (townProgressDirty_ && baseDailyCheckpointElapsed_ >= kTownCheckpointSeconds))
    static_cast<void>(checkpointBaseDaily(false));
}

bool GameSession::checkpointBaseDaily(bool wait) {
  if (baseDefenseActive() || alphaRaidActive_ || profile_.pendingRaid)
    return false;
  if (profileUiSaveOwnsWriter()) {
    if (!wait) return true;
    if (!baseDailyWriter_) return false;
    const auto saved = baseDailyWriter_->flush();
    updateInventoryPersistence(0);
    return saved.succeeded && !profileUiCommitPending();
  }
  if (wait && inventoryPersistencePending())
    worldClockDirty_ = true;
  if (!worldClockDirty_ && !townProgressDirty_ && !baseDailyWriter_)
    return true;
  if (wait && !saveRepository_) {
    const auto validation =
        validateProfileState(profile_, publishedContentRegistry());
    if (!validation.valid) {
      persistenceMessage_ = validation.message;
      return false;
    }
  }
  if (worldClockDirty_ || townProgressDirty_) {
    if (saveRepository_) {
      if (!baseDailyWriter_)
        baseDailyWriter_ =
            std::make_unique<BaseDefenseCheckpointWriter>(*saveRepository_);
      // One coherent copy contains ammunition, injuries, death tombstones
      // and surviving positions. JSON/validation/atomic replacement run
      // only on the worker; it never observes the live Profile or World.
      try {
        const auto candidate = inventoryCheckpointCandidate(profile_);
        const auto generation = baseDailyWriter_->request(
            candidate, publishedContentRegistry().contentVersion());
        noteInventoryCheckpointRequested(generation, false);
      } catch (const std::exception &error) {
        baseDailySaveBlocked_ = true;
        persistenceMessage_ = error.what();
        return false;
      }
    }
    worldClockDirty_ = false; // queued, NOT a claim of durable completion
    townProgressDirty_ = false;
    worldClockCheckpointElapsedSeconds_ = 0.0F;
    baseDailyCheckpointElapsed_ = 0.0F;
  }
  if (wait && baseDailyWriter_) {
    const auto saved = baseDailyWriter_->flush();
    updateInventoryPersistence(0);
    baseDailySaveBlocked_ = !saved.succeeded;
    persistenceMessage_ =
        saved.succeeded ? saved.message : "BASE SAVE PROTECTION PAUSED | RETRY";
    return saved.succeeded;
  }
  return true;
}

bool GameSession::retryBaseDailySave() {
  if (baseDefenseActive() || alphaRaidActive_ || profile_.pendingRaid)
    return false;
  if (!saveRepository_)
    return checkpointBaseDaily(true);
  // Queue the latest accepted state BEFORE retrying an obsolete failed copy.
  if (!checkpointBaseDaily(false))
    return false;
  if (baseDailyWriter_ && baseDailyWriter_->snapshot().failed)
    static_cast<void>(baseDailyWriter_->retry());
  return checkpointBaseDaily(true);
}

bool GameSession::drainBaseDailyCheckpoint() {
  if (baseDailyWriter_ && (alphaRaidActive_ || profile_.pendingRaid)) {
    // A Raid rescue/settlement may have used this same bounded writer. Drain
    // that accepted candidate without requesting a forbidden live-Raid save.
    if (profileUiCommitPending()) return false;
    const auto saved = baseDailyWriter_->flush();
    updateInventoryPersistence(0);
    if (!saved.succeeded) {
      baseDailySaveBlocked_ = true;
      persistenceMessage_ = saved.message;
      return false;
    }
    baseDailyWriter_.reset();
    baseDailyCheckpointElapsed_ = 0.0F;
    baseDailySaveBlocked_ = false;
    return true;
  }
  if (!baseDailyWriter_ &&
      ((!worldClockDirty_ && !townProgressDirty_ && !inventoryPersistencePending()) ||
       baseDefenseActive() || alphaRaidActive_))
    return true;
  if (!checkpointBaseDaily(true))
    return false;
  // A synchronous command/save or a Defense writer may now take ownership.
  // No obsolete background generation can overwrite that newer transaction.
  baseDailyWriter_.reset();
  baseDailyCheckpointElapsed_ = 0.0F;
  baseDailySaveBlocked_ = false;
  return true;
}
