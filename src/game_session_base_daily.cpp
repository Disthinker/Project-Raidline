#include "profile_combat_domain.h"
#include "game_session_event.h"
#include "home_perimeter_domain.h"
#include "game_session.h"

#include "alpha_content_ids.h"
#include "base_world.h"
#include "home_founding_types.h"
#include "stable_random.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <utility>

namespace
{
    static_assert(kTownMinimumHealthLimit == kHomePerimeterRescueHealth);

    // Bounded Daily participants, keyed by the existing stable enemy identity.
    // No Registry, currency, ID allocation or whole-Profile assignment here.
    void checkpointPerimeterEnemies(HomePerimeterSiteSnapshot &site,
        const std::vector<HomePerimeterEnemySnapshot> &runtime,
        const std::vector<EnemyRemovalFact> &removals) noexcept
    {
        for (auto &saved : site.enemies)
        {
            if (std::any_of(removals.begin(), removals.end(), [&](const auto &fact) {
                return fact.id == saved.localId && fact.reason == EnemyRemovalReason::Death;
            }))
            {
                saved.health = 0;
                continue;
            }
            const auto live = std::find_if(runtime.begin(), runtime.end(),
                [&](const auto &enemy) { return enemy.localId == saved.localId; });
            if (live != runtime.end())
            {
                saved.health = live->health;
                saved.position = live->position;
            }
        }
    }
}

std::optional<BaseFacilityKind> GameSession::updateBaseWorld(
    BaseWorld &baseWorld,
    const GameplayInput &rawInput,
    float deltaTime)
{
    bindBasePlayerWorld(&baseWorld);
    if(profileUiCommitPending())return std::nullopt;
    GameplayInput input=rawInput;
    lastIncomingDamage_.reset();
    if (alphaRaidActive_ || profile_.pendingRaid.has_value() ||
        state_ != GameSessionState::BetweenRaids)
    {
        return std::nullopt;
    }
    if (baseDefenseActive() && !prepareBaseDefenseFrame(baseWorld))
        return std::nullopt;
    if (!baseDefenseActive() && !prepareBaseDailyFrame(deltaTime))
        return std::nullopt;
    if (baseDefenseActive())
        deltaTime = std::isfinite(deltaTime) ? std::clamp(deltaTime, 0.0F, 0.1F) : 0.0F;
    const RegionalBaseSiteDefinitionId perimeterSite{
        baseWorld.siteDefinitionId()};
    const auto existingPerimeter = profile_.homePerimeter.sites.find(perimeterSite);
    const bool needsPerimeter = !profile_.homePerimeter.activeOuting &&
        (existingPerimeter == profile_.homePerimeter.sites.end() ||
         existingPerimeter->second.cycleIndex != homePerimeterCycleIndex(profile_.worldClock));
    const bool indoors=baseWorld.townRoom()!=nullptr;
    const bool fixedTown=profile_.homeFounding.layoutVersion==kFixedHomeTownLayout &&
        perimeterSite==kFoundingRegion && !baseDefenseActive();
    const auto frameRevision=profile_.revision;
    if (profile_.homeFounding.established && !baseDefenseActive() && !fixedTown && needsPerimeter)
    {
        ProfileState candidate = profile_;
        std::erase_if(candidate.baseCorpses,[&](const auto &corpse){return corpse.activity.activity==WeaponActionActivity::BaseDaily && corpse.activity.baseSiteDefinitionId==perimeterSite;});
        HomePerimeterGenerationContext generation{
            perimeterSite,
            baseWorld.worldSize(),
            baseWorld.baseParcel(),
            baseWorld.layout().movementBlockers};
        const HomePerimeterEnsureReceipt ensured =
            ensureHomePerimeterSnapshot(
                candidate,
                publishedContentRegistry(),
                generation,
                CommandContext{
                    profile_.revision,
                    nextRaidTransaction("home-perimeter-generate")});
        if (!ensured.succeeded)
        {
            persistenceMessage_ = ensured.message;
            return std::nullopt;
        }
        if (ensured.changed) {
            auto prepared=std::make_shared<PreparedPlayerTransition>();prepared->kind=PreparedPlayerTransition::Kind::BaseSnapshot;
            prepared->restorePerimeterSite=perimeterSite;
            const auto queued=enqueuePreparedProfileUi(std::move(candidate),std::nullopt,ProfileUiCompletionKind::BaseSnapshot,std::nullopt,std::move(prepared));
            if(!queued.accepted || queued.pending)return std::nullopt;
        }
    }
    const auto perimeterSnapshot = profile_.homePerimeter.sites.find(
        perimeterSite);
    if (!fixedTown) baseWorld.configureHomePerimeter(
        perimeterSnapshot == profile_.homePerimeter.sites.end()
            ? nullptr : &perimeterSnapshot->second);
    const auto restorePerimeterRuntime = [&]()
    {
        baseWorld.discardUncommittedShot();
        if (fixedTown) {
            const auto &town=profile_.homeFounding.town;
            const auto saved=town.roomEnemies.find(indoors ? town.roomId : "street");
            const auto center=playerGameplayContext().playerCenter;
            if (saved!=town.roomEnemies.end())
                static_cast<void>(baseWorld.setTownRoom(town.roomId,center,saved->second,true));
            return;
        }
        baseWorld.configureHomePerimeter(nullptr);
        const auto persisted = profile_.homePerimeter.sites.find(perimeterSite);
        if (persisted != profile_.homePerimeter.sites.end())
            baseWorld.configureHomePerimeter(&persisted->second);
    };
    if (!baseDefenseActive())
    {
        baseWorld.configureGroundBlockers(
            projectBaseGroundMovementBlockers(
                profile_,
                publishedContentRegistry(),
                RegionalBaseSiteDefinitionId{baseWorld.siteDefinitionId()}, profile_.homeFounding.town.roomId));
        if (!indoors && !baseWorld.configureFortifications(profile_.baseFortifications, publishedContentRegistry()))
        {
            persistenceMessage_ = "Invalid base fortification projection";
            return std::nullopt;
        }
    }
    if (std::isfinite(deltaTime) && deltaTime > 0.0F)
    {
        baseCombatElapsedSeconds_ += deltaTime;
    }

    const auto meleeId=equippedAsset(profile_,EquipmentSlotKind::QuickMelee);
    baseWorld.configureMelee(currentMeleeDefinition(),currentMeleeUsable(),meleeId.value_or(0));
    prepareNoiseDecoyInput(input,rawInput);
    // A rejected swing still owns the V edge. Let the existing action cancel
    // and held-fire/reload/sprint suppression run before blocking the strike.
    const bool meleeSuppressesThisFrame = prepareMeleeInput(input, deltaTime, baseWorld.melee());
    if (state_ == GameSessionState::SettlementBlocked) return std::nullopt;
    if (fixedTown) {
        const auto &needs=profile_.homeFounding.town.survival;
        if (!townCanSprint(needs)) input.sprint=false;
        if (!townCanSwing(needs,false)) input.meleeJustPressed=false;
        if (!townCanSwing(needs,true)) input.meleeHeavyJustPressed=input.meleeHeavyHeld=false;
    }
    if(fireSuppressedUntilRelease_){if(rawInput.firePressed || rawInput.fireJustPressed)input.firePressed=input.fireJustPressed=false;else fireSuppressedUntilRelease_=false;}
    if(sprintSuppressedUntilRelease_){if(rawInput.sprint)input.sprint=false;else sprintSuppressedUntilRelease_=false;}
    const float weaponActionDelta=preparePlayerActionInput(input,deltaTime,meleeSuppressesThisFrame);
    if(state_==GameSessionState::SettlementBlocked)return std::nullopt;

    synchronizeActiveBaseWeapon(baseWorld);
    const std::optional<AssetInstanceId> weapon = activeAlphaWeapon();
    GameplayInput simulationInput = input;
    simulationInput.reloadJustPressed = false;
    simulationInput.healJustPressed = false;
    simulationInput.quitRaidJustPressed = false;

    int ammunitionPenetration{};
    int unarmoredDamageBonus{};
    std::optional<ItemDefinitionId> chamberedRound;
    std::optional<WeaponHandlingParameters> weaponHandling;
    if (weapon.has_value())
    {
        const AssetRecord *weaponAsset = profile_.assets.find(*weapon);
        if (weaponAsset != nullptr)
        {
            try
            {
                const ItemDefinition &definition =
                    publishedContentRegistry().item(
                        weaponAsset->definitionId);
                if (definition.weaponUse.has_value())
                {
                    if (const auto index =
                            developerWeaponOverrideIndex(*weapon))
                    {
                        weaponHandling = effectiveDeveloperHandling(
                            developerWeaponOverrides_[*index]);
                    }
                    else
                    {
                        weaponHandling = deriveWeaponHandling(
                            effectiveWeaponUse(profile_, publishedContentRegistry(), weaponAsset->instanceId));
                    }
                }
                if (weaponAsset->chamberedRound)
                    chamberedRound = weaponAsset->chamberedRound->definitionId;
                const auto &ammunitionId =
                    chamberedRound ? chamberedRound
                                   : definition.compatibleAmmunitionDefinitionId;
                if (ammunitionId.has_value())
                {
                    const ItemDefinition &ammunition =
                        publishedContentRegistry().item(*ammunitionId);
                    if (ammunition.ammunitionUse.has_value())
                    {
                        ammunitionPenetration =
                            ammunition.ammunitionUse->penetration;
                        unarmoredDamageBonus =
                            ammunition.ammunitionUse->unarmoredDamageBonus;
                    }
                }
            }
            catch (...)
            {
            }
        }
    }
    baseWorld.configureWeaponAmmunition(ammunitionPenetration, unarmoredDamageBonus);
    baseWorld.setDaylight(worldClockProjection().timeOfDay == WorldTimeOfDay::Day);
    prepareWeaponTrigger(simulationInput,rawInput,weapon,
        !input.inventoryOpen && !input.freezeObservationDirection && !input.throwableModal &&
        !baseWorld.playerControlled() && !fireSuppressedUntilRelease_ && !decoyFireSuppressedUntilRelease_ &&
        !playerThrowFlightActive() && !baseWorld.grenade().active());
    if(raidActionState_.active()) {
        weaponTriggerGate_.cancelPending();simulationInput.firePressed=simulationInput.fireJustPressed=false;
        simulationInput.interactPressed=simulationInput.interactJustPressed=false;
    }
    preparePlayerCombatInput(simulationInput,input,deltaTime,weaponHandling);
    gateOpticInteraction(input, simulationInput, deltaTime);
    advancePlayerLights(updatePlayerLightGesture(input, deltaTime), input, deltaTime);

    std::optional<FireWeaponCommand> pendingFireCommand;
    std::optional<std::string> pendingFireTransaction;
    if (weapon.has_value() && !input.inventoryOpen &&
        (simulationInput.fireJustPressed ||
         simulationInput.firePressed))
    {
        Pcg32 faultRandom{
            profile_.revision ^ 0x776561706f6e2d66ULL,
            weaponFaultSequence_ + 0x626173652d666972ULL};
        const FireWeaponCommand command{
            *weapon,
            faultRandom.bounded(10000U),
            faultRandom.next(), EmptyChamberPolicy::RequireExplicitChamber};
        const WeaponAmmoPlan fire = queryFireWeapon(
            profile_, publishedContentRegistry(), command);
        if (!input.developerInfiniteAmmo && fire.canCommit &&
            fire.result == WeaponAmmoResult::Chambered)
        {
            const WeaponAmmoReceipt chambered = executeFireWeapon(
                profile_,
                publishedContentRegistry(),
                command,
                CommandContext{
                    profile_.revision,
                    nextRaidTransaction("base-fire-chamber")});
            simulationInput.fireJustPressed = false;
            simulationInput.firePressed = false;
            if (chambered.succeeded &&
                chambered.result == WeaponAmmoResult::Chambered)
            {
                worldClockDirty_ = true;
                presentationEvents_.push_back(
                    GameSessionPresentationEvent::WeaponChambered);
            }
            else
            {
                persistenceMessage_ = chambered.message;
            }
        }
        else if (fire.canCommit &&
                 (fire.result == WeaponAmmoResult::Fired ||
                  (input.developerInfiniteAmmo &&
                   fire.result == WeaponAmmoResult::Chambered)))
        {
            if (!input.developerInfiniteAmmo)
            {
                pendingFireTransaction.emplace(nextRaidTransaction("base-fire"));
                if (pendingFireTransaction->empty())
                {
                    weaponTriggerGate_.cancelUntilRelease();
                    simulationInput.fireJustPressed = simulationInput.firePressed = false;
                }
                else pendingFireCommand = command;
            }
        }
        else
        {
            weaponTriggerGate_.cancelUntilRelease();
            simulationInput.fireJustPressed = false;
            simulationInput.firePressed = false;
            if (fire.result == WeaponAmmoResult::Dry)
            {
                presentationEvents_.push_back(
                    GameSessionPresentationEvent::WeaponDryFire);
            }
        }
    }
    else if (!weapon.has_value() || input.inventoryOpen)
    {
        simulationInput.fireJustPressed = false;
        simulationInput.firePressed = false;
    }

    std::optional<IncomingDamageCommand> dailyGrenadeDamage;
    const auto beforeMovement=baseWorld.playerPosition();
    const std::optional<BaseFacilityKind> facility =
        baseWorld.update(simulationInput, deltaTime, [this,&dailyGrenadeDamage]{return processGrenadeExplosion(&dailyGrenadeDamage);});
    if (baseWorld.shotFiredLastUpdate() &&
        !input.developerInfiniteAmmo && pendingFireCommand.has_value())
    {
        const WeaponAmmoReceipt committed = executeFireWeapon(
            profile_,
            publishedContentRegistry(),
            *pendingFireCommand,
            CommandContext{
                profile_.revision,
                *pendingFireTransaction});
        if (!committed.succeeded ||
            committed.firedAmmunitionDefinitionId != chamberedRound ||
            (committed.result != WeaponAmmoResult::Fired &&
             committed.result != WeaponAmmoResult::FiredAndMalfunctioned))
        {
            if (baseDefenseActive())
            {
                baseDefenseSimulationRejected_ = baseDefenseSaveBlocked_ = true;
                persistenceMessage_ = "DEFENSE SIMULATION REJECTED | RETRY RELOADS LAST CHECKPOINT";
                return std::nullopt;
            }
            restorePerimeterRuntime();
            persistenceMessage_ = committed.message.empty()
                ? "base shot could not be saved"
                : committed.message;
            return facility;
        }
        worldClockDirty_ = true;
        ++weaponFaultSequence_;
    }
    if (baseWorld.shotFiredLastUpdate())
    {
        weaponTriggerGate_.acceptedShot();
        const AssetRecord *currentWeapon = weapon.has_value()
            ? profile_.assets.find(*weapon)
            : nullptr;
        if (currentWeapon != nullptr &&
            currentWeapon->weaponMalfunction != WeaponMalfunctionType::None)
        {
            weaponClearGesture_.reset();
            persistenceMessage_ = "weapon malfunction";
            weaponTriggerGate_.cancelUntilRelease();
        }
    }

    if (baseDefenseActive())
    {
        // The two live overlays drain presentation events and return before
        // the normal client's direct world audio pass. Forward only their steps.
        if (rawInput.inventoryOpen && deltaTime > 0.0F)
        {
            const auto pulses = baseWorld.noiseDecoy().pulsesLastUpdate();
            for (unsigned i = 0; i < pulses; ++i)
                presentationEvents_.push_back(GameSessionPresentationEvent::DefenseDecoyPulse);
            if (baseWorld.grenadeExplodedLastUpdate())
                presentationEvents_.push_back(GameSessionPresentationEvent::DefenseGrenadeExplosion);
        }
        finishBaseDefenseFrame(baseWorld, deltaTime);
        if(baseDefenseActive())finishBasePlayerFrame(input,deltaTime,weaponActionDelta);
        return facility;
    }
    if (fixedTown) {
        const auto &content=publishedContentRegistry();
        const auto damage=baseWorld.perimeterDamageObservation();
        const bool hasHit=damage && damage->baseDamage>0;
        auto needs=profile_.homeFounding.town.survival;
        const auto afterMovement=baseWorld.playerPosition();
        const bool sprintMoved=simulationInput.sprint &&
            (afterMovement.x!=beforeMovement.x || afterMovement.y!=beforeMovement.y);
        const auto &melee=baseWorld.melee();
        const bool swung=melee.result().attempted && !melee.result().committed &&
            commitPlayerMelee(baseWorld,true) && melee.result().committed;
        // Neither winding up nor striking is rest. Cancelled wind-ups never pay
        // the strike cost or restart the one-second recovery delay.
        if ((swung || melee.chargingHeavy()) && std::isfinite(deltaTime) && deltaTime>0)
            needs.recoveryDelay=std::max(needs.recoveryDelay,static_cast<double>(deltaTime));
        const auto deprivation=advanceTownSurvival(needs,deltaTime,sprintMoved);
        if (swung) chargeTownSwing(needs,melee.heavySwing());
        if (deprivation || hasHit || dailyGrenadeDamage || !baseWorld.perimeterRemovalsLastUpdate().empty()) {
            if (profile_.revision==std::numeric_limits<ProfileRevision>::max()) {
                restorePerimeterRuntime();
                persistenceMessage_="小镇存档版本已满";
                return facility;
            }
            ProfileState candidate=profile_;
            auto &town=candidate.homeFounding.town;
            town.roomEnemies[indoors ? town.roomId : "street"]=baseWorld.townRoomEnemySnapshots();
            town.playerPosition=playerGameplayContext().playerCenter; town.hasPlayerPosition=true;
            for (const auto &enemy:baseWorld.perimeterRemovalsLastUpdate()) {
                if (enemy.reason!=EnemyRemovalReason::Death) continue;
                const auto identity="town-removed:"+town.roomId+":"+std::to_string(enemy.id);
                if (!candidate.committedTransactions.insert(identity).second) continue;
                static_cast<void>(candidate.assets.create(content.item(alpha_content::lootScrap),
                    BaseGroundAssetLocation{perimeterSite,enemy.position,town.roomId}));
            }
            const auto hit=[&](const IncomingDamageCommand &command) {
                const auto receipt=executeIncomingDamageForHomePerimeterCandidate(candidate,content,command,
                    {candidate.revision,nextRaidTransaction("town-room-hit")},perimeterSite);
                if (!receipt.succeeded) {persistenceMessage_=receipt.message; return false;}
                lastIncomingDamage_=receipt.resolution;
                return true;
            };
            if (dailyGrenadeDamage && !hit(*dailyGrenadeDamage)) return facility;
            if (hasHit && candidate.currentHealth>0 && !hit({damage->baseDamage,damage->region,damage->penetration,
                damage->armorDamage,damage->weakPoint,{}})) return facility;
            // No weapon impact, armor wear or wound roll. Publish both health
            // values together and use the same rescue as a lethal combat hit.
            town.survival=needs;
            candidate.currentHealth=std::max(0,candidate.currentHealth-deprivation);
            const bool rescued=candidate.currentHealth<=0;
            if (rescued) {
                // The survey has no Base clock/economy yet. Use the same rescue health
                // as a normal outing while preserving its zero-clock invariant.
                if (candidate.homeFounding.established && homePerimeterOutingActive(candidate,perimeterSite) &&
                    !prepareDailyOutingEndCandidate(candidate,baseWorld,true)) return facility;
                candidate.currentHealth=kHomePerimeterRescueHealth; candidate.medicalStatus={};
                auto point=kHomeTownSurveyCamp.position;
                point.x+=kHomeTownSurveyCamp.size.x/2; point.y+=kHomeTownSurveyCamp.size.y/2;
                if (candidate.homeFounding.established)
                    point=homePlotDefinition(candidate.homeFounding.plots.at(kFoundingRegion),kFixedHomeTownLayout)->corePosition;
                town.roomId.clear(); town.playerPosition=point;
                candidate.basePlayerEffects.reset();
            }
            if (candidate.revision==profile_.revision) ++candidate.revision;
            if (!commitProfileCandidate(std::move(candidate),rescued)) {restorePerimeterRuntime();return facility;}
            worldClockDirty_=true;
            if (rescued) {
                raidActionState_.cancel(); cancelPlayerControlIntent();
                static_cast<void>(baseWorld.setTownRoom({},profile_.homeFounding.town.playerPosition));
            } else if (hasHit) baseWorld.applyPlayerImpactSlow(.18F);
        } else if (profile_.homeFounding.town.survival!=needs) {
            // Ordinary effort still shares the coalesced town checkpoint.
            profile_.homeFounding.town.survival=needs;
            townProgressDirty_=true;
        }
        finishBasePlayerFrame(input,deltaTime,weaponActionDelta,frameRevision);
        finishBaseDailyFrame();
        return facility;
    }
    if (!profile_.homeFounding.established) {
        finishBasePlayerFrame(input,deltaTime,weaponActionDelta);
        finishBaseDailyFrame();
        return facility;
    }
    std::optional<ProfileState> grenadeCandidate;
    if(dailyGrenadeDamage) {
        grenadeCandidate=profile_;
        if(!homePerimeterOutingActive(*grenadeCandidate,perimeterSite)) {
            // An already armed legal flight can outlive a completed return.
            // Re-enter this real site's outing before resolving its self-hit.
            const auto begun=beginHomePerimeterOuting(*grenadeCandidate,perimeterSite,
                {grenadeCandidate->revision,nextRaidTransaction("home-perimeter-outing")});
            if(!begun.succeeded){persistenceMessage_=begun.message;restorePerimeterRuntime();return facility;}
        }
        const auto damaged=executeIncomingDamageForHomePerimeterCandidate(*grenadeCandidate,publishedContentRegistry(),
            *dailyGrenadeDamage,{grenadeCandidate->revision,nextRaidTransaction("base-grenade-damage")},perimeterSite);
        if(!damaged.succeeded){persistenceMessage_=damaged.message;restorePerimeterRuntime();return facility;}
        lastIncomingDamage_=damaged.resolution;
        if(damaged.resolution.damageApplied>0)baseWorld.applyPlayerImpactSlow(.18F);
    }
    // A daily hit can be followed by a return/rescue save transaction. Keep
    // only the knife participant until that transaction accepts; rejected
    // saves must restore both its wear and the enemy roster, without copying
    // the entire inventory on every attack.
    struct DailyMeleeRollback
    {
        ProfileState &profile;
        bool &dirty;
        const decltype(restorePerimeterRuntime) &restore;
        std::optional<AssetInstanceId> asset;
        std::uint32_t durability{};
        ProfileRevision revision{};
        bool wasDirty{};
        void rollback()
        {
            if (!asset) return;
            profile.assets.findMutable(*asset)->currentDurability=durability;
            profile.revision=revision;dirty=wasDirty;asset.reset();restore();
        }
        ~DailyMeleeRollback(){rollback();}
        void accept() noexcept {asset.reset();}
    } meleeRollback{profile_,worldClockDirty_,restorePerimeterRuntime,
        baseWorld.melee().result().contact ? equippedAsset(profile_,EquipmentSlotKind::QuickMelee):std::nullopt,
        0,profile_.revision,worldClockDirty_};
    if(meleeRollback.asset)meleeRollback.durability=profile_.assets.find(*meleeRollback.asset)->currentDurability;
    ProfileState &meleeProfile=grenadeCandidate?*grenadeCandidate:profile_;
    bool meleeAllowed=meleeProfile.currentHealth>0;
    if(baseWorld.melee().result().attempted)
    {
        if(const auto damage=baseWorld.perimeterDamageObservation();meleeAllowed && damage && damage->baseDamage>0)
        {
            const auto expected=queryIncomingDamage(meleeProfile,publishedContentRegistry(),
                {damage->baseDamage,damage->region,damage->penetration,damage->armorDamage,damage->weakPoint,{}});
            meleeAllowed=expected.canCommit && expected.resolution.damageApplied<meleeProfile.currentHealth;
        }
        if(!commitPlayerMelee(baseWorld,meleeAllowed,grenadeCandidate?&*grenadeCandidate:nullptr)){restorePerimeterRuntime();return facility;}
    }
    const auto runtimeSnapshot = baseWorld.perimeterEnemySnapshots();
    const auto currentSite = profile_.homePerimeter.sites.find(perimeterSite);
    const bool enemyChanged = currentSite != profile_.homePerimeter.sites.end() &&
        std::any_of(currentSite->second.enemies.begin(), currentSite->second.enemies.end(),
            [&](const HomePerimeterEnemySnapshot &saved) {
                if (saved.health > 0 && std::any_of(baseWorld.perimeterRemovalsLastUpdate().begin(),
                    baseWorld.perimeterRemovalsLastUpdate().end(), [&](const EnemyRemovalFact &fact) {
                        return fact.id == saved.localId && fact.reason == EnemyRemovalReason::Death;
                    })) return true;
                const auto live = std::find_if(runtimeSnapshot.begin(), runtimeSnapshot.end(),
                    [&](const auto &enemy) { return enemy.localId == saved.localId; });
                return live != runtimeSnapshot.end() && live->health != saved.health;
            });
    const bool outing = homePerimeterOutingActive(profile_, perimeterSite);
    const auto zone = baseWorld.playerSafetyZone();
    const auto damageObservation = baseWorld.perimeterDamageObservation();
    const bool otherPerimeterFact = dailyGrenadeDamage.has_value() || (damageObservation && damageObservation->baseDamage > 0) ||
        (!outing && zone == HomeRegionSafetyZone::Perimeter) ||
        (outing && zone == HomeRegionSafetyZone::SafeCore) || profile_.currentHealth <= 0;
    // No full Profile copy on idle/movement frames. Movement remains transient;
    // only accepted discrete facts need a candidate, not every frame or shot.
    if (!enemyChanged && !otherPerimeterFact) {
        meleeRollback.accept();
        finishBasePlayerFrame(input,deltaTime,weaponActionDelta);
        finishBaseDailyFrame();
        return facility;
    }
    if (enemyChanged && !otherPerimeterFact)
    {
        if (profile_.revision == std::numeric_limits<ProfileRevision>::max())
        {
            persistenceMessage_ = "Home perimeter revision overflow";
            return facility;
        }
        // Ordinary hits/deaths change only this small, already validated site
        // participant. Keeping a thousand unrelated inventory assets out of
        // the transaction is as important as keeping disk I/O off this frame.
        checkpointPerimeterEnemies(currentSite->second, runtimeSnapshot,
            baseWorld.perimeterRemovalsLastUpdate());
        ++profile_.revision;
        recordBaseEnemyDeaths(profile_);
        worldClockDirty_ = true;
        meleeRollback.accept();
        finishBasePlayerFrame(input,deltaTime,weaponActionDelta);
        finishBaseDailyFrame();
        return facility;
    }
    bool perimeterChanged=dailyGrenadeDamage.has_value();
    ProfileState perimeterCandidate = grenadeCandidate?std::move(*grenadeCandidate):profile_;
    auto candidateSite = perimeterCandidate.homePerimeter.sites.find(
        perimeterSite);
    if (candidateSite != perimeterCandidate.homePerimeter.sites.end())
    {
        checkpointPerimeterEnemies(candidateSite->second, runtimeSnapshot,
            baseWorld.perimeterRemovalsLastUpdate());
        perimeterChanged = perimeterChanged || enemyChanged;
    }

    // Enter the real Daily outing before applying contact damage. Its private
    // candidate may pass through zero HP only until the rescue below resolves.
    const ProfileRevision damageWoundRevision=perimeterCandidate.revision;
    const HomeRegionSafetyZone zoneAfter = baseWorld.playerSafetyZone();
    if (!homePerimeterOutingActive(perimeterCandidate, perimeterSite) &&
        zoneAfter == HomeRegionSafetyZone::Perimeter)
    {
        const HomePerimeterEnsureReceipt begun = beginHomePerimeterOuting(
            perimeterCandidate,
            perimeterSite,
            CommandContext{
                perimeterCandidate.revision,
                nextRaidTransaction("home-perimeter-outing")});
        if (!begun.succeeded)
        {
            persistenceMessage_ = begun.message;
            return facility;
        }
        perimeterChanged = perimeterChanged || begun.changed;
    }

    if (const auto damage = baseWorld.perimeterDamageObservation();
        perimeterCandidate.currentHealth>0 && damage && damage->baseDamage > 0)
    {
        Pcg32 woundRandom{
            damageWoundRevision ^
                perimeterCandidate.worldClock.elapsedWorldMinutes,
            0x686f6d652d776f75ULL};
        const IncomingDamageReceipt damaged = executeIncomingDamageForHomePerimeterCandidate(
            perimeterCandidate,
            publishedContentRegistry(),
            IncomingDamageCommand{
                damage->baseDamage,
                damage->region,
                damage->penetration,
                damage->armorDamage,
                damage->weakPoint,
                WoundRollCommand{
                    damage->woundSource,
                    woundRandom.bounded(10000U),
                    15000U + woundRandom.bounded(10001U)}},
            CommandContext{
                perimeterCandidate.revision,
                nextRaidTransaction("home-perimeter-damage")},perimeterSite);
        if (!damaged.succeeded)
        {
            persistenceMessage_ = damaged.message;
            return facility;
        }
        lastIncomingDamage_=damaged.resolution;
        if(damaged.resolution.damageApplied>0) {
            baseWorld.applyPlayerImpactSlow(0.18F);
        }
        perimeterChanged = true;
    }

    const bool rescue = perimeterCandidate.currentHealth <= 0;
    const bool returned =
        homePerimeterOutingActive(perimeterCandidate, perimeterSite) &&
        zoneAfter == HomeRegionSafetyZone::SafeCore;
    if (rescue || returned)
    {
        if(!prepareDailyOutingEndCandidate(perimeterCandidate,baseWorld,rescue))return facility;
        perimeterChanged = true;
    }
    else if (perimeterChanged &&
             perimeterCandidate.revision == profile_.revision)
    {
        if (perimeterCandidate.revision ==
            std::numeric_limits<ProfileRevision>::max())
        {
            persistenceMessage_ = "Home perimeter revision overflow";
            return facility;
        }
        ++perimeterCandidate.revision;
    }

    // Movement stays runtime-only. Whenever another discrete perimeter fact is
    // already being saved, checkpoint the current finite enemy positions too
    // so process recovery resumes the same encounter without adding per-frame
    // persistence work.
    // Damage/result commands may replace their candidate Profile. Never keep
    // a map iterator into the previous candidate across those transactions.
    candidateSite = perimeterCandidate.homePerimeter.sites.find(perimeterSite);
    if (perimeterChanged &&
        candidateSite != perimeterCandidate.homePerimeter.sites.end())
    {
        checkpointPerimeterEnemies(candidateSite->second, runtimeSnapshot,
            baseWorld.perimeterRemovalsLastUpdate());
    }

    if(perimeterChanged)recordBaseEnemyDeaths(perimeterCandidate);
    if(rescue || returned) {
        const auto valid=validateProfileState(perimeterCandidate,publishedContentRegistry());
        if(!valid.valid){persistenceMessage_=valid.message;return facility;}
        auto prepared=std::make_shared<PreparedPlayerTransition>();prepared->kind=PreparedPlayerTransition::Kind::DailyEnd;
        prepared->restorePerimeterSite=perimeterSite;prepared->rescued=rescue;
        prepared->resumeBaseFrame=true;prepared->resumeInput=input;prepared->resumeDelta=deltaTime;prepared->resumeWeaponActionDelta=weaponActionDelta;
        // Queue against the original authority. The immutable candidate owns
        // this frame's accepted wear/damage/tombstones until it is durable.
        const bool hadMelee=meleeRollback.asset.has_value();meleeRollback.rollback();
        if(!hadMelee)restorePerimeterRuntime();
        static_cast<void>(enqueuePreparedProfileUi(std::move(perimeterCandidate),std::nullopt,ProfileUiCompletionKind::DailyEnd,std::nullopt,std::move(prepared)));
        return facility;
    }
    if (perimeterChanged &&
        !commitProfileCandidate(std::move(perimeterCandidate), false))
    {
        restorePerimeterRuntime();
        return facility;
    }
    if (perimeterChanged) worldClockDirty_ = true;
    meleeRollback.accept();
    finishBasePlayerFrame(input,deltaTime,weaponActionDelta);
    finishBaseDailyFrame();
    return facility;
}
