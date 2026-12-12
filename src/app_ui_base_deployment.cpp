#include "app.h"

#include <algorithm>
#include <iterator>
#include <utility>
#include <fmt/format.h>

#include "first_raid_guidance.h"

namespace {
using C = UiDeploymentControl;
using K = UiDeploymentEventKind;
using T = UiDeploymentTab;

std::string deploymentSelectionKey(
    const MapDefinitionId &map, const RaidIntelligenceLoadout &intelligence,
    const std::optional<std::string> &recovery, std::size_t loadout) {
    return fmt::format("{}|{}|{}|{}|{}|{}", map.value(),
        intelligence.has(RaidIntelligenceCategory::Transport),
        intelligence.has(RaidIntelligenceCategory::Resource),
        intelligence.has(RaidIntelligenceCategory::Enemy),
        recovery.value_or(""), loadout);
}

const char *readinessIssueName(LoadoutReadinessIssue issue) {
    switch (issue) {
    case LoadoutReadinessIssue::Weapon: return "WEAPON";
    case LoadoutReadinessIssue::CompatibleAmmunition: return "CARRIED AMMO";
    case LoadoutReadinessIssue::BodyArmor: return "BODY ARMOR";
    case LoadoutReadinessIssue::ChestRig: return "CHEST RIG";
    case LoadoutReadinessIssue::Backpack: return "BACKPACK";
    }
    return "UNKNOWN";
}
}

void App::resetBaseDeploymentUi() {
    // The shared warning also belongs to regional missions. Only a token made
    // by this page gives this adapter ownership of that shared warning.
    if (deploymentUi_.confirmationKey) deploymentWarningArmed_ = false;
    deploymentBoard_.reset();
    deploymentBoardClock_ = uiClockSeconds_;
    deploymentFeedbackUntil_ = 0;
    deploymentReceiptPending_ = false;
    deploymentKit_ = {};
    deploymentUi_ = {};
    deploymentProjection_ = {};
    deploymentProjectionRevision_.reset();
    deploymentViewKey_.clear();
    deploymentFeedback_.clear();
    pendingDeploymentKey_.reset();
    pendingDeploymentEvents_.clear();
}

void App::setDeploymentFeedback(std::string message) {
    deploymentFeedback_ = std::move(message);
    uiMessage_ = deploymentFeedback_;
    deploymentUi_.feedbackScroll = 0;
    deploymentReceiptPending_ = profileUiBusy();
    deploymentFeedbackUntil_ = uiClockSeconds_ + 3.f;
}

void App::refreshBaseDeploymentUi(bool force) {
    // Project readiness and the kit from one revision, including accepted moves
    // still in flight. The deploy barrier rechecks the durable profile below.
    const auto &profile = deploymentBoardReady_ ? gameSession_.profileForInventoryPresentation()
                                                : gameSession_.profile();
    const auto &content = publishedContentRegistry();
    const auto language = uiTextRenderer_.language();
    if (deploymentProjectionRevision_ && deploymentProjection_.profileId != profile.profileId)
        resetBaseDeploymentUi();
    // A completed profile transaction may have replaced the entire profile.
    // Rebuild the board even for a rejection without a revision change.
    if (deploymentBoardReady_ && deploymentReceiptPending_ && !profileUiBusy()) {
        setDeploymentFeedback(uiMessage_);
        force = true;
    }
    const MapDefinitionId mapId = content.maps().empty() ? MapDefinitionId{} : selectedRaidMap().id;
    auto &s = deploymentUi_;
    // Returning from an old subpage starts with an empty projection. Locate
    // its real selected map once, while retaining an explicitly preset page.
    // Later list paging must never pull the view back to the selected map.
    const bool locateInitialSelection = !deploymentProjectionRevision_ && s.mapPage == 0;
    const bool mapChanged = deploymentProjectionRevision_ && deploymentProjection_.selectedMapId != mapId;
    if (locateInitialSelection || mapChanged) {
        const auto map = std::find_if(content.maps().begin(), content.maps().end(),
            [&](const auto &value) { return value.id == mapId; });
        if (map != content.maps().end()) s.mapPage =
            static_cast<std::size_t>(map - content.maps().begin()) / uiDeploymentMapPageSize();
    }
    if (mapChanged) {
        s.interiorPage = 0;
        s.selectedInterior.reset();
        s.fireSupport.reset();
        s.squad.clear();
        s.specialistRescue.reset();
        s.squadOpen = false;
        s.briefingScroll = s.readinessScroll = 0;
        s.press.reset();
    }
    if (deploymentProjectionRevision_ && deploymentProjection_.language != language) {
        s.press.reset();
        s.briefingScroll = s.readinessScroll = s.feedbackScroll = 0;
        deploymentFeedback_.clear();
    }
    if (selectedRaidSelfRecoveryRecordId_) {
        s.fireSupport.reset();
        s.squad.clear();
        s.specialistRescue.reset();
        s.squadOpen = false;
    }
    const auto viewKey = uiDeploymentViewKey(s) + deploymentSelectionKey(
        mapId, selectedRaidIntelligence_, selectedRaidSelfRecoveryRecordId_, selectedLoadoutArchetypeIndex_);
    if (!force && deploymentProjectionRevision_ &&
        *deploymentProjectionRevision_ == profile.revision &&
        deploymentProjection_.worldMinute == profile.worldClock.elapsedWorldMinutes &&
        deploymentProjection_.language == language && deploymentViewKey_ == viewKey) return;

    deploymentProjection_ = projectUiDeployment(profile, content, language, mapId,
        selectedRaidIntelligence_, selectedRaidSelfRecoveryRecordId_, selectedLoadoutArchetypeIndex_, s);
    if (deploymentBoardReady_) deploymentKit_ = projectUiDeploymentKit(profile, content, language);
    const auto &p = deploymentProjection_;
    if (s.confirmationKey && *s.confirmationKey != p.contextKey) {
        s.confirmationKey.reset();
        deploymentWarningArmed_ = false;
    }
    s.mapPage = p.mapPage;
    s.interiorPage = p.interiorPage;
    s.selectedIntelligence = p.selectedIntelligence;
    s.selectedInterior = p.selectedInterior;
    selectedLoadoutArchetypeIndex_ = p.selectedLoadoutIndex;
    deploymentViewKey_ = uiDeploymentViewKey(s) + deploymentSelectionKey(
        mapId, selectedRaidIntelligence_, selectedRaidSelfRecoveryRecordId_, selectedLoadoutArchetypeIndex_);
    deploymentProjectionRevision_ = profile.revision;
    ++deploymentProjectionGeneration_;
}

bool App::deploymentInputAllowed() const {
    return gameFlow_.state() == GameFlowState::Base &&
        gameFlow_.activeBaseFacility() == BaseFacilityKind::RaidGate &&
        !regionalOperationsOpen_ && !lostRaidRecordsOpen_ && !pauseMenu_.isOpen() &&
        !inventoryOverlayState_.isOpen() && !developerWeaponPanelOpen_ &&
        !developerWeaponPanelBlocksGameplayThisFrame_ && windowHasInputFocus_ &&
        !baseSiegeWarningVisible() && !siegeWarningBlocksGameplayThisFrame_ &&
        !gameSession_.baseDefenseSaveBlocked() && !gameSession_.baseDailySaveBlocked() &&
        !baseDefenseResultVisible_ && !profileUiBusy() && !pendingInventoryBarrierAction_;
}

bool App::handleBaseDeploymentConfirm() {
    if (!deploymentInputAllowed() || deploymentConfirmConsumedThisFrame_) return false;
    // A stale screen-confirm event cannot skip the staged board.
    if (deploymentBoardReady_ && deploymentBoard_.page() != UiDeploymentBoard::Page::Intelligence &&
        deploymentBoard_.page() != UiDeploymentBoard::Page::Warning) return false;

    deploymentConfirmConsumedThisFrame_ = true;
    refreshBaseDeploymentUi(true);
    auto &s = deploymentUi_;
    s.press.reset();
    if (s.squadOpen) return false;
    if (gameSession_.inventoryPersistencePending()) {
        // The durable inventory may have a different readiness result. Resume
        // the same UI gesture after the save, with its normal risk checks.
        if (deferInventoryBarrier([this, expected = deploymentViewKey_, profileId = deploymentProjection_.profileId,
                                   origin = gameSession_.profile().regionalOperations.activeBaseNodeId] {
                if (!std::exchange(deploymentUi_.confirmAfterInventorySave, false) ||
                    gameSession_.profile().profileId != profileId ||
                    gameSession_.profile().regionalOperations.activeBaseNodeId != origin ||
                    gameFlow_.activeBaseFacility() != BaseFacilityKind::RaidGate) return;
                refreshBaseDeploymentUi(true);
                if (deploymentViewKey_ != expected) return;
                pendingDeploymentEvents_.clear();
                static_cast<void>(handleBaseDeploymentConfirm());
            })) {
            s.confirmAfterInventorySave = static_cast<bool>(pendingInventoryBarrierAction_);
            setDeploymentFeedback(uiMessage_);
            return false;
        }
        refreshBaseDeploymentUi(true);
    }
    if (!uiDeploymentEnabled(C::Deploy, s, deploymentProjection_)) {
        setDeploymentFeedback(uiDeploymentUnavailable({C::Deploy}, s, deploymentProjection_));
        gameAudio_.play(SoundEventId::UiDeny);
        return false;
    }
    const std::string context = deploymentProjection_.contextKey;
    // The old shared deploy path consults this cache. Force-querying above
    // must also refresh it when facts change without a revision bump.
    weaponSupplyCache_ = deploymentProjection_.weaponSupply;
    weaponSupplyCacheProfileId_ = deploymentProjection_.profileId;
    weaponSupplyCacheIncludesStash_ = false;
    // Consult the original carried-only readiness query for the actual gate.
    const bool risk = !weaponSupply(false).anyWeaponCanFire ||
        gameSession_.lostRaidAgingPreview().recordsExpiringOnNextSettlement > 0U;
    const bool confirmed = s.confirmationKey && *s.confirmationKey == context;
    deploymentWarningArmed_ = risk && confirmed;
    const bool transitioned = tryDeployFromBase({}, {}, {}, s.fireSupport, s.squad, s.specialistRescue);
    if (transitioned) {
        resetBaseDeploymentUi();
        profileAssetSelection_.reset();
        input_.suppressPrimaryPointerUntilRelease();
        return true;
    }
    if (risk && !confirmed && deploymentWarningArmed_) {
        s.confirmationKey = context;
    } else {
        // A second gesture spends its authorization even if deployment
        // subsequently fails. Retrying must start a fresh confirmation.
        s.confirmationKey.reset();
        deploymentWarningArmed_ = false;
    }
    setDeploymentFeedback(uiMessage_);
    refreshBaseDeploymentUi(true);
    return false;
}

void App::dispatchDeploymentBoardResult(UiDeploymentBoard::Result result) {
    if (result.clearWarning) {
        deploymentUi_.confirmationKey.reset();
        deploymentWarningArmed_ = false;
    }
    if (result.action) {
        applyDeploymentHit(*result.action);
    } else if (result.move) {
        if (moveDeploymentKit(*result.move)) {
            deploymentUi_.confirmationKey.reset();
            deploymentWarningArmed_ = false;
        }
    } else if (!result.feedback.empty()) {
        setDeploymentFeedback(std::move(result.feedback));
        gameAudio_.play(SoundEventId::UiDeny);
    }
}

void App::handleDeploymentBoardKey(UiDeploymentBoard::Key key, bool repeat, std::size_t index) {
    if (!deploymentBoardReady_ || deploymentUi_.squadOpen || !deploymentInputAllowed()) {
        deploymentBoard_.cancelPointer();
        return;
    }
    if (repeat) return;
    refreshBaseDeploymentUi(true);
    const auto page = deploymentBoard_.page();
    auto result = deploymentBoard_.key({deploymentProjection_, deploymentKit_, deploymentUi_}, key, false, index);
    if (page != deploymentBoard_.page()) {
        deploymentFeedback_.clear();
        refreshBaseDeploymentUi();
    }
    dispatchDeploymentBoardResult(std::move(result));
}

void App::handleBaseDeploymentEvent(const UiDeploymentEvent &event) {
    if (!deploymentInputAllowed()) {
        deploymentUi_.press.reset();
        deploymentBoard_.cancelPointer();
        return;
    }
    refreshBaseDeploymentUi(event.kind == K::Down || event.kind == K::Up);
    auto &s = deploymentUi_;
    const auto &p = deploymentProjection_;
    if (deploymentBoardReady_ && !s.squadOpen) {
        s.press.reset();
        const auto page = deploymentBoard_.page();
        auto result = deploymentBoard_.pointer({p, deploymentKit_, s}, event);
        if (page != deploymentBoard_.page()) {
            deploymentFeedback_.clear();
            refreshBaseDeploymentUi();
        }
        dispatchDeploymentBoardResult(std::move(result));
        return;
    }
    if (s.squadOpen) deploymentBoard_.cancelPointer();
    if (event.kind == K::Wheel) {
        s.press.reset();
        if (s.squadOpen) return;
        if (uiContains(uiDeploymentFeedbackRect(), event.position))
            s.feedbackScroll = std::clamp(s.feedbackScroll + event.delta * 2, 0, s.feedbackMaximum);
        else if (uiContains(uiDeploymentReadinessRect(p.fireSupport.mapEligible), event.position))
            s.readinessScroll = std::clamp(s.readinessScroll + event.delta * 2, 0, s.readinessMaximum);
        else if (uiContains(s.tab == T::Briefing ? uiDeploymentBriefingRect() : uiDeploymentIntelligenceDetailsRect(), event.position))
            s.briefingScroll = std::clamp(s.briefingScroll + event.delta * 2, 0, s.briefingMaximum);
        else if (uiContains({62, 164, 212, 348}, event.position)) {
            const auto count = uiDeploymentPageCount(p.maps.size(), uiDeploymentMapPageSize());
            s.mapPage = static_cast<std::size_t>(std::clamp(static_cast<int>(s.mapPage) + event.delta, 0, static_cast<int>(count) - 1));
        }
        return;
    }
    const auto hit = hitUiDeployment(event.position, s, p);
    if (event.kind == K::Move) {
        if (s.press && hit != s.press->hit) s.press.reset();
        return;
    }
    if (event.kind == K::Down) {
        s.press.reset();
        if (hit) s.press = UiDeploymentPress{*hit, uiTextRenderer_.language(), uiDeploymentActionKey(*hit, s, p), p.contextKey};
        return;
    }
    const auto press = std::move(s.press);
    s.press.reset();
    if (!press || !hit || *hit != press->hit || press->language != uiTextRenderer_.language()) return;
    if (press->action != uiDeploymentActionKey(*hit, s, p) || press->contextKey != p.contextKey) {
        setDeploymentFeedback(localizeUiText(uiTextRenderer_.language(), "DEPLOYMENT CHANGED - REVIEW AND CLICK AGAIN"));
        return;
    }
    applyDeploymentHit(*hit);
}

// Both the original squad overlay and the board use the same transaction,
// confirmation and navigation paths. Only the presentation owns hit testing.
void App::applyDeploymentHit(const UiDeploymentHit &action) {
    auto &s = deploymentUi_;
    const auto &p = deploymentProjection_;
    const auto control = action.control;
    if (control >= C::Squad) {
        if (uiDeploymentEnabled(control, s, p)) handleSquadDeployment(control);
        return;
    }
    if (control == C::Close) {
        resetBaseDeploymentUi();
        gameFlow_.closeBaseFacility();
        uiMessage_.clear();
        input_.suppressPrimaryPointerUntilRelease();
        return;
    }
    if (control == C::Regional || control == C::LostRecords) {
        resetBaseDeploymentUi();
        deploymentWarningArmed_ = false;
        resetRegionalOperationsUi();
        regionalOperationsOpen_ = control == C::Regional;
        lostRaidRecordsOpen_ = control == C::LostRecords;
        if (lostRaidRecordsOpen_) resetLostRecoveryUi();
        uiMessage_.clear();
        input_.suppressPrimaryPointerUntilRelease();
        return;
    }
    if (control == C::Briefing || control == C::Intelligence) {
        s.tab = control == C::Briefing ? T::Briefing : T::Intelligence;
        s.briefingScroll = 0;
        refreshBaseDeploymentUi(true);
        return;
    }
    if (control == C::Map) {
        const auto &maps = publishedContentRegistry().maps();
        const auto found = std::find_if(maps.begin(), maps.end(), [&](const auto &map) { return map.id == action.mapId; });
        if (found == maps.end()) return;
        const auto next = static_cast<std::size_t>(found - maps.begin());
        if (selectedRaidMapIndex_ % maps.size() != next) {
            selectedRaidMapIndex_ = next;
            selectedRaidIntelligence_ = {};
            selectedRaidSelfRecoveryRecordId_.reset();
            deploymentWarningArmed_ = false;
            s.confirmationKey.reset();
            deploymentFeedback_.clear();
            uiMessage_.clear();
            refreshBaseDeploymentUi(true);
        }
        return;
    }
    if (control == C::MapPrevious || control == C::MapNext) {
        const auto count = uiDeploymentPageCount(p.maps.size(), uiDeploymentMapPageSize());
        if (control == C::MapPrevious && s.mapPage) --s.mapPage;
        else if (control == C::MapNext && s.mapPage + 1 < count) ++s.mapPage;
        return;
    }
    if (control == C::BriefingDetails || control == C::ReadinessDetails) {
        if (control == C::BriefingDetails) { s.briefingDetails = !s.briefingDetails; s.briefingScroll = 0; }
        else { s.readinessDetails = !s.readinessDetails; s.readinessScroll = 0; }
        return;
    }
    if (control == C::IntelligenceRow || control == C::Interior) {
        if (control == C::IntelligenceRow) { s.selectedIntelligence = action.category; s.selectedInterior.reset(); }
        else { s.selectedInterior = action.interiorId; s.selectedIntelligence.reset(); }
        s.briefingScroll = 0;
        refreshBaseDeploymentUi(true);
        return;
    }
    if (control == C::InteriorPrevious || control == C::InteriorNext) {
        const auto count = uiDeploymentPageCount(p.interiors.size(), uiDeploymentInteriorPageSize());
        if (control == C::InteriorPrevious && s.interiorPage) --s.interiorPage;
        else if (control == C::InteriorNext && s.interiorPage + 1 < count) ++s.interiorPage;
        s.briefingScroll = 0;
        return;
    }
    if (control == C::LoadoutPrevious || control == C::LoadoutNext) {
        if (!p.loadouts.empty()) {
            const auto count = p.loadouts.size();
            selectedLoadoutArchetypeIndex_ = control == C::LoadoutPrevious
                ? (p.selectedLoadoutIndex + count - 1) % count : (p.selectedLoadoutIndex + 1) % count;
            s.readinessScroll = 0;
            refreshBaseDeploymentUi(true);
        }
        return;
    }
    if (control == C::RecoveryClear) {
        selectedRaidSelfRecoveryRecordId_.reset();
        refreshBaseDeploymentUi(true);
        return;
    }
    if (!uiDeploymentEnabled(control, s, p, action.index)) {
        setDeploymentFeedback(localizeUiText(uiTextRenderer_.language(), uiDeploymentUnavailable(action, s, p)));
        gameAudio_.play(SoundEventId::UiDeny);
        return;
    }
    if (control == C::FireSupportToggle) {
        if (s.fireSupport) s.fireSupport.reset();
        else s.fireSupport = RaidFireSupportLoadout{
            p.fireSupport.rifleAssetIds.empty() ? AssetInstanceId{} : p.fireSupport.rifleAssetIds.front(),
            std::nullopt};
    } else if (control == C::FireSupportRifle) {
        const auto &rifles = p.fireSupport.rifleAssetIds;
        auto next = std::find(rifles.begin(), rifles.end(), s.fireSupport->rifleAssetId);
        if (next == rifles.end() || ++next == rifles.end()) next = rifles.begin();
        s.fireSupport->rifleAssetId = *next;
    } else if (control == C::FireSupportMagazine) {
        const auto &magazines = p.fireSupport.spareMagazines;
        const auto current = std::find_if(magazines.begin(), magazines.end(), [&](const auto &entry) {
            return s.fireSupport->spareMagazineAssetId == entry.assetId;
        });
        const auto next = current == magazines.end() ? magazines.begin() : std::next(current);
        if (next == magazines.end()) s.fireSupport->spareMagazineAssetId.reset();
        else s.fireSupport->spareMagazineAssetId = next->assetId;
    }
    if (control == C::FireSupportToggle || control == C::FireSupportRifle ||
        control == C::FireSupportMagazine) {
        s.confirmationKey.reset();
        deploymentWarningArmed_ = false;
        deploymentFeedback_.clear();
        uiMessage_.clear();
        refreshBaseDeploymentUi(true);
        return;
    }
    if (control == C::Deploy) { static_cast<void>(handleBaseDeploymentConfirm()); return; }
    if (control == C::IntelligenceAction) {
        const auto category = action.category;
        handleRaidIntelligenceSelection(category);
    } else if (control == C::InteriorAction) {
        const RaidSpaceDefinitionId interiorId = action.interiorId;
        handleRaidInteriorIntelligencePurchase(interiorId);
    } else return;
    // A successful purchase may replace the Profile. No old projection or
    // Profile reference is consulted after the original service returns.
    setDeploymentFeedback(uiMessage_);
    refreshBaseDeploymentUi(true);
}

void App::renderBaseDeployment() {
    if (regionalOperationsOpen_) { renderRegionalOperations(); return; }
    if (lostRaidRecordsOpen_) { renderLostRaidRecords(); return; }
    refreshBaseDeploymentUi();
    const auto &p = deploymentProjection_;
    auto &s = deploymentUi_;
    const auto language = uiTextRenderer_.language();
    if (deploymentBoardReady_ && !s.squadOpen) {
        UiDeploymentBoard::Art art;
        art.item = [this](AssetInstanceId id, SDL_FRect bounds) {
            const auto &profile = gameSession_.profileForInventoryPresentation();
            const auto *asset = profile.assets.find(id);
            if (!asset) return false;
            const auto &content = publishedContentRegistry();
            const auto &def = content.item(asset->definitionId);
            const auto *icon = inventoryIconFor(asset->definitionId);
            if ((!icon || !icon->valid()) && !def.smokeUse && !def.fireZoneUse && !def.alarmUse &&
                !(def.weaponUse && gunsmithArt_.sprite(renderer_, profile, content, id))) return false;
            renderFieldKitItem(*asset, bounds, false, false);
            return true;
        };
        if (fieldKit_) {
            art.guide = [this](EquipmentSlotKind slot, SDL_FRect bounds, SDL_Color tint) {
                fieldKit_->drawSlotGuide(slot, bounds, tint);
            };
        }
        const float elapsed = uiClockSeconds_ - std::exchange(deploymentBoardClock_, uiClockSeconds_);
        const auto feedback = profileUiBusy() ? localizeUiText(language, "SAVING CHANGES")
            : (s.confirmAfterInventorySave || uiClockSeconds_ < deploymentFeedbackUntil_)
                ? localizeUiText(language, deploymentFeedback_) : std::string{};
        const bool ownedWarning = s.confirmationKey.has_value();
        if (deploymentBoard_.draw({p, deploymentKit_, s, feedback}, art, elapsed)) {
            if (ownedWarning && !s.confirmationKey) deploymentWarningArmed_ = false;
            return;
        }
        // Do not transfer an in-progress press or an armed warning to the fallback.
        deploymentBoard_.release();
        deploymentBoardReady_ = false;
        s.press.reset();
        s.confirmationKey.reset();
        if (ownedWarning) deploymentWarningArmed_ = false;
    }
    const auto tr = [&](std::string_view value) { return localizeUiText(language, value); };
    const auto fill = [&](SDL_FRect rect, SDL_Color color) {
        SDL_SetRenderDrawColor(renderer_, color.r, color.g, color.b, color.a);
        SDL_RenderFillRect(renderer_, &rect);
    };
    const auto text = [&](SDL_FRect rect, std::string_view value, int size = 14) {
        SDL_SetRenderDrawColor(renderer_, 222, 231, 226, 255);
        uiTextRenderer_.renderBox(renderer_, rect, value, {size, UiTextAlign::Left, 1});
    };
    const auto button = [&](C control, std::string_view value, bool selected = false) {
        renderFoundationButton(7300 + static_cast<int>(control), uiDeploymentControlRect(control),
            value, uiDeploymentEnabled(control, s, p), false, selected, {}, 14);
    };
    const auto scroll = [&](SDL_FRect rect, const std::string &value, int &offset, int &maximum) {
        const auto lines = wrapUiText(value, rect.w - 15, 0,
            [&](auto line) { return uiTextRenderer_.measure(line, 14); });
        constexpr float lineHeight = 21;
        const int visible = std::max(1, static_cast<int>(rect.h / lineHeight));
        maximum = std::max(0, static_cast<int>(lines.size()) - visible);
        offset = std::clamp(offset, 0, maximum);
        for (int row = 0; row < visible && row + offset < static_cast<int>(lines.size()); ++row)
            text({rect.x, rect.y + row * lineHeight, rect.w - 15, lineHeight}, lines[row + offset].text);
        if (maximum) {
            fill({rect.x + rect.w - 4, rect.y, 3, rect.h}, {51, 69, 69, 255});
            fill({rect.x + rect.w - 4, rect.y + (rect.h - 12) * offset / maximum, 3, 12}, {113, 191, 179, 255});
        }
    };
    const auto clock = [&](const WorldClockProjection &value) {
        return language == UiLanguage::English
            ? fmt::format("DAY {} {:02}:{:02} {}", value.day, value.hour, value.minute, tr(worldTimeOfDayName(value.timeOfDay)))
            : fmt::format("第{}天 {:02}:{:02} {}", value.day, value.hour, value.minute, tr(worldTimeOfDayName(value.timeOfDay)));
    };
    const auto minutes = [&](std::uint32_t value) {
        return fmt::format("{} {}", value, language == UiLanguage::English ? "min" : "分钟");
    };
    const auto append = [](std::string &value, const std::string &line) {
        if (!value.empty()) value += '\n';
        value += line;
    };

    SDL_BlendMode previous{};
    SDL_GetRenderDrawBlendMode(renderer_, &previous);
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
    fill(uiDeploymentPanelRect(), {21, 29, 31, 252});
    fill({50, 100, 238, 466}, {27, 38, 40, 255});
    fill({298, 154, 540, 412}, {27, 38, 40, 255});
    fill({860, 180, 366, 386}, {27, 38, 40, 255});
    fill({50, 606, 1176, 54}, {25, 35, 37, 255});
    text({64, 64, 750, 34}, "RAID DEPLOYMENT", 22);
    text({918, 72, 296, 22}, fmt::format("{}  ¥{}", tr("CURRENCY"), p.currency));
    text({62, 112, 212, 24}, "DEPLOYMENT MAPS");
    text({62, 138, 212, 20}, fmt::format("{} / {}", p.mapValid ? p.selectedMapIndex + 1 : 0, p.maps.size()), 12);
    const auto mapFirst = p.mapPage * uiDeploymentMapPageSize();
    for (std::size_t row = 0; row < uiDeploymentMapPageSize() && mapFirst + row < p.maps.size(); ++row) {
        const auto &map = p.maps[mapFirst + row];
        renderFoundationButton(7400 + static_cast<int>(row), uiDeploymentMapRect(row), map.name,
            true, false, map.id == p.selectedMapId, map.name, 14);
    }
    if (p.maps.empty()) text({62, 174, 212, 42}, "NO DEPLOYMENT MAPS");
    button(C::MapPrevious, "<");
    button(C::MapNext, ">");
    button(C::Briefing, "ACTION BRIEFING", s.tab == T::Briefing);
    button(C::Intelligence, "INTELLIGENCE", s.tab == T::Intelligence);
    if (s.tab == T::Briefing) {
        button(C::BriefingDetails, s.briefingDetails ? "COLLAPSE" : "DETAILS", s.briefingDetails);
        std::string briefing = tr(p.mapName);
        append(briefing, tr(fmt::format("DIFFICULTY {}", p.difficulty)));
        append(briefing, tr(p.warning));
        if (p.armedScavengerEncounter)
            append(briefing, tr("ARMED SCAVENGERS AT THE SOUTH BUS | PERIMETER OPEN"));
        if (p.fuelExit)
            append(briefing, tr("HIGH RISK FUEL EXIT | CARRY 1 CAN · 6s"));
        if (p.credentialUnlocked)
            append(briefing, tr(*p.credentialUnlocked
                ? "TRANSIT PERMIT REGISTERED | HIGH RISK CREDENTIAL EXIT AVAILABLE"
                : "TRANSIT PERMIT NOT REGISTERED | INVESTIGATE EXCHANGE OFFICE AND EXTRACT"));
        append(briefing, "");
        append(briefing, fmt::format("{}  {}", tr("DEPARTURE"), clock(p.travel.departure)));
        append(briefing, fmt::format("{}  {}", tr("ARRIVAL"), clock(p.travel.arrival)));
        if (const auto rendezvous = uiNightRendezvousArrivalText(p.nightRendezvous, language);
            !rendezvous.empty())
            append(briefing, rendezvous);
        append(briefing, fmt::format("{}  {}", tr("OUTBOUND TRAVEL"), minutes(p.travel.outboundMinutes)));
        if (!p.travel.reachable) append(briefing, tr("ROUTE IS NOT AVAILABLE"));
        if (s.briefingDetails) {
            append(briefing, "");
            append(briefing, tr(p.routeProfile));
            append(briefing, fmt::format("{}  {}{}", tr("ROUTE"), tr(p.routeName), p.travel.usesOnlineOutpost ? " · " + tr("OUTPOST") : ""));
            append(briefing, fmt::format("{}  {}", tr("RETURN TRAVEL"), minutes(p.travel.returnMinutes)));
            append(briefing, fmt::format("{}  {}", tr("FAILURE REGROUP"), minutes(p.travel.failureRegroupMinutes)));
            append(briefing, "");
            append(briefing, tr("EXPEDITION FOCUS"));
            append(briefing, tr(p.wishFocusName));
            append(briefing, tr(baseWishRelevanceName(p.wish.relevance)));
            append(briefing, tr(p.wish.reason));
            const auto guidance = firstRaidGuidanceStage(gameSession_.profile());
            if (p.mapValid && guidance != FirstRaidGuidanceStage::Hidden &&
                guidance != FirstRaidGuidanceStage::Survey && guidance != FirstRaidGuidanceStage::Return) {
                append(briefing, "");
                for (const auto &line : projectFirstRaidMapBriefing(selectedRaidMap()))
                    append(briefing, tr(line));
                append(briefing, tr("GEAR WARNINGS ARE ADVISORY; CONFIRM AGAIN TO DEPLOY | H HIDE HINTS"));
            }
        }
        scroll(uiDeploymentBriefingRect(), briefing, s.briefingScroll, s.briefingMaximum);
    } else {
        for (std::size_t row = 0; row < p.intelligence.size(); ++row) {
            const auto &intel = p.intelligence[row];
            const auto rowRect = uiDeploymentIntelligenceRect(row);
            const auto actionRect = uiDeploymentIntelligenceRect(row, true);
            renderFoundationButton(7500 + static_cast<int>(row), rowRect, intel.name,
                true, false, s.selectedIntelligence == intel.category, {}, 14);
            std::string action = intel.selected ? tr("DESELECT") : intel.owned ? tr("SELECT") :
                intel.price ? fmt::format("{} ¥{}", tr("BUY AND SELECT"), *intel.price) : tr("UNAVAILABLE");
            renderFoundationButton(7510 + static_cast<int>(row), actionRect, action,
                uiDeploymentEnabled(C::IntelligenceAction, s, p, row), false, intel.selected, intel.purchase.message, 14);
            text({rowRect.x + 12, rowRect.y + 33, rowRect.w - 24, 17},
                fmt::format("{} {}", tr("INTEL STOCK"), intel.owned), 12);
        }
        text({310, 328, 336, 22}, "PERMANENT INTERIOR PLANS");
        text({310, 356, 344, 22}, fmt::format("{} / {}", p.interiors.empty() ? 0 : p.interiorPage + 1,
            uiDeploymentPageCount(p.interiors.size(), uiDeploymentInteriorPageSize())), 12);
        button(C::InteriorPrevious, "<");
        button(C::InteriorNext, ">");
        const auto first = p.interiorPage * uiDeploymentInteriorPageSize();
        for (std::size_t row = 0; row < uiDeploymentInteriorPageSize() && first + row < p.interiors.size(); ++row) {
            const auto &interior = p.interiors[first + row];
            renderFoundationButton(7520 + static_cast<int>(row), uiDeploymentInteriorRect(row), interior.name,
                true, false, s.selectedInterior == interior.id, interior.name, 14);
            const auto action = interior.known ? tr("PERMANENTLY KNOWN") : interior.price
                ? fmt::format("{} ¥{}", tr("BUY"), *interior.price) : tr("UNAVAILABLE");
            renderFoundationButton(7530 + static_cast<int>(row), uiDeploymentInteriorRect(row, true), action,
                uiDeploymentEnabled(C::InteriorAction, s, p, first + row), false, interior.known, interior.purchase.message, 14);
        }
        if (p.interiors.empty()) text({310, 402, 516, 42}, "NO PUBLISHED INTERIOR PLANS");
        std::string detail;
        if (s.selectedIntelligence) {
            const auto &intel = p.intelligence[raidIntelligenceCategoryIndex(*s.selectedIntelligence)];
            detail = fmt::format("{} · {} {} · {}", tr(intel.name), tr("INTEL STOCK"), intel.owned,
                intel.selected ? tr("SELECTED") : tr("NOT SELECTED"));
            append(detail, !intel.owned && !intel.purchase.canCommit ? tr(intel.purchase.message) : tr("ONE USE PER SELECTED RAID - PURCHASE IS NOT REFUNDED ON CLOSE"));
        } else if (s.selectedInterior) {
            const auto interior = std::find_if(p.interiors.begin(), p.interiors.end(), [&](const auto &value) { return value.id == *s.selectedInterior; });
            if (interior != p.interiors.end()) {
                detail = tr(interior->name);
                append(detail, interior->known ? tr("INTERIOR LAYOUT PERMANENTLY KNOWN") :
                    !interior->purchase.canCommit ? tr(interior->purchase.message) : tr("PERMANENT PURCHASE - NO RAID SELECTION REQUIRED"));
            }
        }
        if (detail.empty()) detail = tr("VIEWING INTELLIGENCE DOES NOT PURCHASE IT");
        scroll(uiDeploymentIntelligenceDetailsRect(), detail, s.briefingScroll, s.briefingMaximum);
    }

    text({872, 108, 342, 28}, "PREPARATION SUMMARY");
    button(C::LoadoutPrevious, "<");
    button(C::LoadoutNext, ">");
    text({964, 150, 114, 21}, "REFERENCE", 12);
    button(C::ReadinessDetails, s.readinessDetails ? "COLLAPSE" : "DETAILS", s.readinessDetails);
    std::string readiness = tr("ACTUAL FIRE READINESS");
    append(readiness, tr(p.cannotFire ? "CANNOT FIRE NOW | CHECK WEAPON IN TAB INVENTORY" : "FIRE READY NOW | NOT THE SAME AS ROLE READY"));
    if (s.readinessDetails) {
        for (const auto &weapon : p.weaponSupply.weapons) {
            const auto name = weapon.definitionKnown ? publishedContentRegistry().item(weapon.weaponDefinitionId).displayName : tr("UNKNOWN WEAPON");
            append(readiness, tr(name));
            const auto facts = projectUiWeaponSupplyLines(weapon, p.weaponSupply, false, weapon.slot);
            // Reuse the accepted inventory's exact fire, chamber, candidate
            // magazine and spare facts. Its later optional advice stays in Tab.
            for (std::size_t line = 0; line < std::min<std::size_t>(4, facts.size()); ++line)
                append(readiness, tr(facts[line]));
        }
    }
    append(readiness, "");
    append(readiness, tr("LOADOUT REFERENCE"));
    if (p.selectedLoadout) {
        const auto &loadout = *p.selectedLoadout;
        append(readiness, tr(loadout.displayName));
        append(readiness, fmt::format("{} {}/{}", tr("CARRIED AMMO"), loadout.compatibleRoundCount, loadout.minimumCompatibleRounds));
        if (loadout.ready()) append(readiness, tr("ROLE READY | EQUIPMENT AND CARRIED AMMO MATCH"));
        else {
            std::string gaps = tr("MISSING");
            for (const auto issue : loadout.issues) gaps += " · " + tr(readinessIssueName(issue));
            append(readiness, gaps);
        }
        if (s.readinessDetails) {
            append(readiness, tr(loadout.description));
            append(readiness, fmt::format("{} {}{}", tr("ROLE TARGET"), tr(loadout.recommendedMapDisplayName),
                loadout.recommendsHighRisk ? " · " + tr("HIGH-RISK") : ""));
            append(readiness, tr("REFERENCE ONLY - DOES NOT CHANGE EQUIPMENT OR MAP"));
        }
    } else append(readiness, tr("NO LOADOUT REFERENCE"));
    append(readiness, "");
    if (p.recoveryRecordId) {
        append(readiness, tr("RAID RECOVERY"));
        if (p.recovery) {
            append(readiness, tr(p.recovery->mapDisplayName));
            append(readiness, fmt::format("{} {} · {}", p.recovery->assets.size(), tr("ASSETS"), tr("RESERVE SPACE")));
        }
        if (!p.recoveryValid || !p.recoveryMapMatches) append(readiness, tr("RAID RECOVERY TARGET IS NO LONGER AVAILABLE"));
    } else append(readiness, tr("NO SELF RECOVERY TARGET"));
    if (p.expiryRisk) append(readiness, fmt::format("{} {}", tr("RECORDS EXPIRING AFTER THIS RAID"), p.aging.recordsExpiringOnNextSettlement));
    scroll(uiDeploymentReadinessRect(p.fireSupport.mapEligible), readiness,
        s.readinessScroll, s.readinessMaximum);
    if (p.fireSupport.mapEligible && s.squad.empty()) {
        const auto &plan = p.fireSupport;
        button(C::FireSupportToggle, fmt::format("{} · {} {}", tr(s.fireSupport ? "FIRE SUPPORT TEAM" : "SOLO DEPLOYMENT"),
            tr("FIGHTERS READY"), plan.availableCombatResidents), s.fireSupport.has_value());
        if (s.fireSupport) {
            const auto &assets = gameSession_.profile().assets;
            const auto &registry = publishedContentRegistry();
            const auto rifle = std::find(plan.rifleAssetIds.begin(), plan.rifleAssetIds.end(), s.fireSupport->rifleAssetId);
            std::string rifleText = tr("SELECT AN EMPTY SERVICE RIFLE");
            if (rifle != plan.rifleAssetIds.end())
                if (const auto *asset = assets.find(*rifle)) {
                    rifleText = compactUiItemName(registry.item(asset->definitionId), language);
                    if (plan.rifleAssetIds.size() > 1U)
                        rifleText += fmt::format(" · {}/{}", rifle - plan.rifleAssetIds.begin() + 1, plan.rifleAssetIds.size());
                }
            button(C::FireSupportRifle, fmt::format("{} · {}  ›", tr("LOAN RIFLE"), rifleText));

            const auto magazine = std::find_if(plan.spareMagazines.begin(), plan.spareMagazines.end(),
                [&](const auto &entry) { return s.fireSupport->spareMagazineAssetId == entry.assetId; });
            std::string magazineText = tr(s.fireSupport->spareMagazineAssetId
                ? "SELECT A VALID SPARE MAGAZINE" : "NO SPARE MAGAZINE");
            if (magazine != plan.spareMagazines.end())
                if (const auto *asset = assets.find(magazine->assetId)) {
                    magazineText = fmt::format("{} · {} {}", compactUiItemName(registry.item(asset->definitionId), language),
                        magazine->roundCount, language == UiLanguage::SimplifiedChinese ? "发" : "rds");
                    if (plan.spareMagazines.size() > 1U)
                        magazineText += fmt::format(" · {}/{}", magazine - plan.spareMagazines.begin() + 1, plan.spareMagazines.size());
                }
            button(C::FireSupportMagazine, fmt::format("{}  ›", magazineText));
        }
        text({878, 515, 330, 20}, fmt::format("{} {}  ·  {} {}",
            tr("STASH STANDARD AMMO"), plan.preparationRoundCount,
            tr("TEAM COST"), kRaidFireSupportPreparationRoundCount), 12);
        if (s.fireSupport && plan.failure != RaidFireSupportLoadoutFailure::None)
            text({878, 536, 330, 20}, uiFireSupportLoadoutFailure(plan.failure), 12);
    }
    if (p.recoveryRecordId) button(C::RecoveryClear, "CLEAR TARGET");
    button(C::Regional, "REGIONS");
    button(C::LostRecords, "LOST ITEMS");
    const bool armed = s.confirmationKey && *s.confirmationKey == p.contextKey && deploymentWarningArmed_;
    button(C::Deploy, armed ? "CONFIRM DEPLOY AGAIN" : "DEPLOY ALPHA RAID", armed);
    button(C::Close, "CLOSE");
    std::string reasons;
    for (const auto &reason : p.riskReasons) append(reasons, tr(reason));
    if (!deploymentFeedback_.empty()) append(reasons, tr(deploymentFeedback_));
    if (reasons.empty()) reasons = tr("ENTER DEPLOY | TAB INVENTORY | ESC CLOSE");
    scroll(uiDeploymentFeedbackRect(), reasons, s.feedbackScroll, s.feedbackMaximum);
    if (p.fireSupport.mapEligible || p.recruitable) renderSquadDeployment();
    SDL_SetRenderDrawBlendMode(renderer_, previous);
}
