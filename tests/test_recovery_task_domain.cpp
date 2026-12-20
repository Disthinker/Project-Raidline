#include "test_fill_container.h"
#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <tuple>
#include <vector>

#include "alpha_content_ids.h"
#include "economy_domain.h"
#include "weapon_ammo_domain.h"
#include "inventory_domain.h"
#include "base_emergency_power_domain.h"
#include "world_clock.h"
#include "raid_lifecycle.h"
#include "recovery_task_domain.h"

namespace
{
AssetInstanceId firstAsset(
    const ProfileState &profile,
    const ItemDefinitionId &definitionId)
{
    const auto found = std::find_if(
        profile.assets.records().begin(),
        profile.assets.records().end(),
        [&definitionId](const auto &entry)
        { return entry.second.definitionId == definitionId; });
    return found == profile.assets.records().end() ? 0U : found->first;
}

void equipRecoveryLoadout(ProfileState &profile)
{
    for (const auto &[definitionId, slot, transaction] :
         std::vector<std::tuple<
             ItemDefinitionId, EquipmentSlotKind, std::string>>{
             {alpha_content::rifle,
              EquipmentSlotKind::PrimaryWeapon,
              "recovery-equip-rifle"},
             {alpha_content::chestRig,
              EquipmentSlotKind::ChestRig,
              "recovery-equip-rig"},
             {alpha_content::backpack,
              EquipmentSlotKind::Backpack,
              "recovery-equip-pack"}})
    {
        ASSERT_TRUE(executeInventory(
            profile,
            publishedContentRegistry(),
            InventoryEquipCommand{
                firstAsset(profile, definitionId), slot},
            CommandContext{profile.revision, transaction}).succeeded);
    }
}

std::string createLostRecord(ProfileState &profile, std::string suffix)
{
    equipRecoveryLoadout(profile);
    const std::string settlement = "recovery-settlement-" + suffix;
    const DeployReceipt deployed = executeDeploy(
        profile,
        publishedContentRegistry(),
        DeployCommand{
            "recovery-raid-" + suffix,
            settlement,
            8100U,
            MapDefinitionId{"map.v0.test"},
            {}},
        CommandContext{
            profile.revision, "recovery-deploy-" + suffix});
    if (!deployed.succeeded)
    {
        ADD_FAILURE() << deployed.message;
        return {};
    }
    const RaidSettlementReceipt settled = settlePendingRaid(
        profile,
        publishedContentRegistry(),
        settlement,
        RaidResultOutcome::PlayerDead);
    if (!settled.succeeded)
    {
        ADD_FAILURE() << settled.message;
        return {};
    }
    return settlement;
}
}

namespace
{
const MapDefinitionId recoveryTripMap{"map.v0.test"};

void prepareRecoveryTrip(ProfileState &profile, std::uint64_t remaining)
{
    const auto &content = publishedContentRegistry();
    const auto lost = createLostRecord(profile, "trip");
    ASSERT_FALSE(lost.empty());
    const auto started = executeStartRecoveryTask(
        profile, content, lost, {profile.revision, "paid-trip-recovery"});
    ASSERT_TRUE(started.succeeded) << started.message;
    ASSERT_TRUE(profile.recoveryTask);
    const auto duration = profile.recoveryTask->completionWorldMinute -
                          profile.worldClock.elapsedWorldMinutes;
    ASSERT_LT(remaining, duration);
    const auto elapsed = advanceWorldClock(profile.worldClock, duration - remaining);
    ASSERT_EQ(elapsed.minutesApplied, duration - remaining);
    static_cast<void>(synchronizeBaseWorkThrough(profile, content, elapsed.minutesApplied));
    static_cast<void>(applyRecoveryTaskThrough(profile));
    ASSERT_EQ(profile.recoveryTask->readyForCollection, remaining == 0U);
    const auto valid = validateProfileState(profile, content);
    ASSERT_TRUE(valid.valid) << valid.message;
}

void deployRecoveryTrip(ProfileState &profile)
{
    const auto deployed = executeDeploy(
        profile, publishedContentRegistry(),
        DeployCommand{"paid-return", "paid-settle", 8111U, recoveryTripMap, {}},
        {profile.revision, "paid-deploy"});
    ASSERT_TRUE(deployed.succeeded) << deployed.message;
    ASSERT_TRUE(profile.pendingRaid);
}

void settleRecoveryOnReturn(RaidResultOutcome outcome)
{
    const auto &content = publishedContentRegistry();
    auto p = makeNewAlphaProfile("recovery-on-return", content);
    const auto route = queryRaidTravel(p, content, content.map(recoveryTripMap));
    ASSERT_TRUE(route.reachable);
    ASSERT_GT(route.failureRegroupMinutes, route.returnMinutes);
    const auto back = outcome == RaidResultOutcome::PlayerDead
        ? route.failureRegroupMinutes : route.returnMinutes;
    ASSERT_NO_FATAL_FAILURE(prepareRecoveryTrip(p, route.outboundMinutes + back));
    auto expected = *p.recoveryTask;
    const auto paidBalance = p.currency;
    ASSERT_NO_FATAL_FAILURE(deployRecoveryTrip(p));
    ASSERT_EQ(p.recoveryTask, std::optional<RecoveryTask>{expected});
    ASSERT_EQ(p.worldClock.elapsedWorldMinutes + back, expected.completionWorldMinute);
    const auto result = settlePendingRaid(p, content, "paid-settle", outcome);
    ASSERT_TRUE(result.succeeded) << result.message;
    EXPECT_FALSE(result.alreadyCommitted);
    expected.readyForCollection = true;
    EXPECT_EQ(p.recoveryTask, std::optional<RecoveryTask>{expected});
    EXPECT_EQ(p.worldClock.elapsedWorldMinutes, expected.completionWorldMinute);
    EXPECT_EQ(p.currency, paidBalance);
    EXPECT_TRUE(validateProfileState(p, content).valid);
    const auto frozen = profileStateFingerprint(p);
    EXPECT_TRUE(settlePendingRaid(p, content, "paid-settle", outcome).alreadyCommitted);
    EXPECT_EQ(profileStateFingerprint(p), frozen);
}
} // namespace

TEST(RecoveryTaskDomainTest, TripRecoveryOutboundAndRollbackRespectTheDepartureMinute)
{
    const auto &content = publishedContentRegistry();
    for (unsigned remaining : {1U, 0U})
    {
        SCOPED_TRACE(remaining);
        auto p = makeNewAlphaProfile("recovery-outbound", content);
        ASSERT_NO_FATAL_FAILURE(prepareRecoveryTrip(p, remaining));
        const auto departure = p.worldClock;
        const auto paidTask = *p.recoveryTask;
        const auto balance = p.currency;
        ASSERT_NO_FATAL_FAILURE(deployRecoveryTrip(p));
        ASSERT_TRUE(p.recoveryTask);
        EXPECT_TRUE(p.recoveryTask->readyForCollection);
        const auto rollback = rollbackPendingRaidToBase(p, content);
        ASSERT_TRUE(rollback.succeeded) << rollback.message;
        EXPECT_EQ(p.worldClock, departure);
        EXPECT_EQ(p.recoveryTask, std::optional<RecoveryTask>{paidTask});
        EXPECT_EQ(p.currency, balance);
        EXPECT_TRUE(validateProfileState(p, content).valid);
    }
}

TEST(RecoveryTaskDomainTest, TripRecoverySimulationCompletionRewindsOnAbnormalExit)
{
    const auto &content = publishedContentRegistry();
    auto p = makeNewAlphaProfile("recovery-in-raid", content);
    const auto route = queryRaidTravel(p, content, content.map(recoveryTripMap));
    ASSERT_TRUE(route.reachable);
    ASSERT_NO_FATAL_FAILURE(prepareRecoveryTrip(p, route.outboundMinutes + 1U));
    const auto departure = p.worldClock;
    const auto paidTask = *p.recoveryTask;
    ASSERT_NO_FATAL_FAILURE(deployRecoveryTrip(p));
    ASSERT_TRUE(p.recoveryTask);
    ASSERT_FALSE(p.recoveryTask->readyForCollection);
    ASSERT_EQ(advanceWorldClock(p.worldClock, 1U).minutesApplied, 1U);
    static_cast<void>(synchronizeBaseWorkThrough(p, content, 1U));
    // Mirror active gameplay on the original build as well as the unified clock path.
    static_cast<void>(applyRecoveryTaskThrough(p));
    ASSERT_TRUE(p.recoveryTask->readyForCollection);
    ASSERT_TRUE(validateProfileState(p, content).valid);
    const auto rollback = rollbackPendingRaidToBase(p, content);
    ASSERT_TRUE(rollback.succeeded) << rollback.message;
    EXPECT_EQ(p.worldClock, departure);
    EXPECT_EQ(p.recoveryTask, std::optional<RecoveryTask>{paidTask});
    EXPECT_TRUE(validateProfileState(p, content).valid);
}

TEST(RecoveryTaskDomainTest, TripRecoveryReadyAtExactExtractionReturn)
{
    settleRecoveryOnReturn(RaidResultOutcome::Extracted);
}

TEST(RecoveryTaskDomainTest, TripRecoveryReadyAtExactDeathRegroup)
{
    settleRecoveryOnReturn(RaidResultOutcome::PlayerDead);
}

namespace
{
void loseOnlyLoadedKit(ProfileState &p, AssetInstanceId &weapon, AssetInstanceId &mag)
{
    const auto &c = publishedContentRegistry();
    const MapDefinitionId map{"map.v0.test"};
    p.assets = AssetRegistry{};
    p.currency = c.map(map).recovery.serviceFee;
    weapon = p.assets.create(c.item(alpha_content::rifle),
        EquippedAssetLocation{EquipmentSlotKind::PrimaryWeapon});
    mag = p.assets.create(c.item(alpha_content::magazine), InstalledMagazineLocation{weapon});
    const auto ammo = p.assets.create(c.item(alpha_content::ammunition),
        StoredAssetLocation{ProfileContainerId::stash(), {0, 0}}, 30U);
    const auto loaded = executeWeaponAmmo(p, c, LoadMagazineCommand{mag, ammo, 30U},
        {p.revision, "stock-load"});
    ASSERT_TRUE(loaded.succeeded) << loaded.message;
    ASSERT_TRUE(executeWeaponAmmo(p, c, ChamberWeaponCommand{weapon},
        {p.revision, "stock-chamber"}).succeeded);
    ASSERT_EQ(magazineRoundCount(p, mag), 29U);
    ASSERT_TRUE(hasMinimumRaidCapability(p, c));
    const auto deployed = executeDeploy(p, c, DeployCommand{
        "stock-loss", "stock-lost", 8100U, map, {}}, {p.revision, "stock-deploy"});
    ASSERT_TRUE(deployed.succeeded) << deployed.message;
    const auto death = settlePendingRaid(p, c, "stock-lost", RaidResultOutcome::PlayerDead);
    ASSERT_TRUE(death.succeeded) << death.message;
    ASSERT_TRUE(p.lostRaidRecords.contains("stock-lost"));
    ASSERT_FALSE(hasMinimumRaidCapability(p, c));
}
} // namespace

TEST(RecoveryTaskDomainTest, CustodyInventoryCannotWithdrawFromOrDepositIntoUncollectedGear)
{
    const auto &c = publishedContentRegistry();
    auto weaponOnly = makeNewAlphaProfile("inventory-custody", c);
    AssetInstanceId weapon{}, mag{};
    ASSERT_NO_FATAL_FAILURE(loseOnlyLoadedKit(weaponOnly, weapon, mag));
    auto loadout = makeNewAlphaProfile("pack-custody", c);
    const auto lost = createLostRecord(loadout, "pack-custody");
    const auto pack = firstAsset(loadout, alpha_content::backpack);
    ASSERT_NE(pack, 0U);
    const auto ammo = loadout.assets.create(c.item(alpha_content::ammunition),
        StoredAssetLocation{ProfileContainerId::stash(),{23,15}}, 1U);
    const auto rejected = [&](const ProfileState &p, const InventoryCommand &command) {
        auto copy = p;
        ASSERT_TRUE(validateProfileState(copy,c).valid);
        const auto before = profileStateFingerprint(copy);
        EXPECT_FALSE(queryInventory(copy,c,command).canCommit);
        EXPECT_FALSE(executeInventory(copy,c,command,{copy.revision,"inventory-custody"}).succeeded);
        EXPECT_EQ(before,profileStateFingerprint(copy));
        EXPECT_TRUE(validateProfileState(copy,c).valid);
    };
    for (int phase=0;phase<3;++phase) {
        SCOPED_TRACE(phase);
        if (phase==1) {
            ASSERT_TRUE(executeStartRecoveryTask(weaponOnly,c,"stock-lost",{weaponOnly.revision,"hire"}).succeeded);
            ASSERT_TRUE(executeStartRecoveryTask(loadout,c,lost,{loadout.revision,"hire"}).succeeded);
        }
        if (phase==2) {
            for (auto *p : {&weaponOnly,&loadout}) {
                ASSERT_TRUE(p->recoveryTask);
                p->worldClock.elapsedWorldMinutes=p->recoveryTask->completionWorldMinute;
                ASSERT_TRUE(applyRecoveryTaskThrough(*p).becameReady);
            }
        }
        rejected(weaponOnly,InventoryEquipCommand{weapon,EquipmentSlotKind::PrimaryWeapon});
        rejected(weaponOnly,InventoryMoveCommand{weapon,0,{ProfileContainerId::stash(),{0,0}}});
        rejected(loadout,InventoryMoveCommand{ammo,0,{ProfileContainerId::compartment(pack,0),{0,0}}});
    }
}

TEST(RecoveryTaskDomainTest, StockProtectionCommissionDoesNotProvideUsableEquipmentBeforeCollection)
{
    const auto &c = publishedContentRegistry();
    auto p = makeNewAlphaProfile("stock-relief", c);
    AssetInstanceId weapon{}, mag{};
    ASSERT_NO_FATAL_FAILURE(loseOnlyLoadedKit(p, weapon, mag));
    const auto started = executeStartRecoveryTask(p, c, "stock-lost", {p.revision, "stock-hire"});
    ASSERT_TRUE(started.succeeded) << started.message;
    ASSERT_TRUE(p.recoveryTask);
    ASSERT_EQ(p.currency, 0U);
    ASSERT_EQ(recoveryTaskForAsset(p, mag), p.recoveryTask->taskId);
    EXPECT_FALSE(hasMinimumRaidCapability(p, c));
    EXPECT_TRUE(isReliefEligible(p, c));
    const auto task = *p.recoveryTask;
    auto relief = p;
    const CommandContext claim{relief.revision, "stock-aid"};
    const auto granted = executeEconomy(relief, c, ClaimReliefCommand{"stock-batch"}, claim);
    EXPECT_TRUE(granted.succeeded) << granted.message;
    if (granted.succeeded) {
        EXPECT_EQ(relief.recoveryTask, std::optional<RecoveryTask>{task});
        EXPECT_TRUE(hasMinimumRaidCapability(relief, c));
        EXPECT_FALSE(isReliefEligible(relief, c));
        const auto frozen = profileStateFingerprint(relief);
        EXPECT_TRUE(executeEconomy(relief, c, ClaimReliefCommand{"stock-batch"}, claim).alreadyCommitted);
        EXPECT_FALSE(executeEconomy(relief, c, ClaimReliefCommand{"stock-other"},
            {relief.revision, "stock-duplicate"}).succeeded);
        EXPECT_EQ(profileStateFingerprint(relief), frozen);
    }
    p.worldClock.elapsedWorldMinutes = task.completionWorldMinute;
    ASSERT_TRUE(applyRecoveryTaskThrough(p).becameReady);
    ASSERT_TRUE(validateProfileState(p, c).valid);
    EXPECT_FALSE(hasMinimumRaidCapability(p, c));
    EXPECT_TRUE(isReliefEligible(p, c));
}

TEST(RecoveryTaskDomainTest, StockProtectionLostAndCommissionedRoundsCannotBeWithdrawnOrFired)
{
    const auto &c = publishedContentRegistry();
    auto p = makeNewAlphaProfile("stock-ownership", c);
    AssetInstanceId weapon{}, mag{};
    ASSERT_NO_FATAL_FAILURE(loseOnlyLoadedKit(p, weapon, mag));
    for (bool commissioned : {false, true}) {
        SCOPED_TRACE(commissioned);
        if (commissioned) {
            const auto started = executeStartRecoveryTask(p, c, "stock-lost", {p.revision, "stock-hire"});
            ASSERT_TRUE(started.succeeded) << started.message;
        }
        const auto frozen = profileStateFingerprint(p);
        const auto reject = [&](const WeaponAmmoCommand &command) {
            auto copy = p;
            EXPECT_FALSE(queryWeaponAmmo(copy, c, command).canCommit);
            EXPECT_FALSE(executeWeaponAmmo(copy, c, command, {copy.revision, "unowned"}).succeeded);
            EXPECT_EQ(profileStateFingerprint(copy), frozen);
        };
        reject(UnloadMagazineCommand{mag, ProfileContainerId::stash()});
        reject(UninstallMagazineCommand{weapon, {ProfileContainerId::stash(), {0, 0}}});
        reject(FireWeaponCommand{weapon});
        auto copy = p;
        EXPECT_FALSE(queryFireWeapon(copy, c, FireWeaponCommand{weapon}).canCommit);
        EXPECT_FALSE(executeFireWeapon(copy, c, FireWeaponCommand{weapon},
            {copy.revision, "stock-fire"}).succeeded);
        EXPECT_EQ(profileStateFingerprint(copy), frozen);
    }
}

TEST(RecoveryTaskDomainTest,
     StartAtomicallyPaysAndMovesOneWholeRecordIntoExclusiveOwnership)
{
    ProfileState profile = makeNewAlphaProfile(
        "recovery-start", publishedContentRegistry());
    const std::string recordId = createLostRecord(profile, "start");
    const std::uint32_t currencyBefore = profile.currency;
    const RecoveryTaskQuote quote = queryStartRecoveryTask(
        profile, publishedContentRegistry(), recordId);
    ASSERT_TRUE(quote.canCommit) << quote.message;
    EXPECT_EQ(quote.serviceFee, 60U);
    EXPECT_EQ(quote.durationMinutes, 360U);
    EXPECT_GT(quote.highTendencyAssets, 0U);
    EXPECT_GT(quote.lowTendencyAssets, 0U);

    const RecoveryTaskReceipt started = executeStartRecoveryTask(
        profile,
        publishedContentRegistry(),
        recordId,
        CommandContext{profile.revision, "recovery-start-task"});

    ASSERT_TRUE(started.succeeded) << started.message;
    EXPECT_EQ(profile.currency, currencyBefore - quote.serviceFee);
    EXPECT_FALSE(profile.lostRaidRecords.contains(recordId));
    ASSERT_TRUE(profile.recoveryTask.has_value());
    EXPECT_EQ(profile.recoveryTask->sourceRecord.recordId, recordId);
    EXPECT_TRUE(validateProfileState(
        profile, publishedContentRegistry()).valid);
    for (const auto &[assetId, asset] : profile.assets.records())
    {
        static_cast<void>(asset);
        if (recoveryTaskForAsset(profile, assetId).has_value())
        {
            EXPECT_EQ(
                *recoveryTaskForAsset(profile, assetId), started.taskId);
        }
    }

    const std::uint64_t fingerprint = profileStateFingerprint(profile);
    const RecoveryTaskReceipt replay = executeStartRecoveryTask(
        profile,
        publishedContentRegistry(),
        recordId,
        CommandContext{profile.revision, "recovery-start-task"});
    EXPECT_TRUE(replay.succeeded);
    EXPECT_TRUE(replay.alreadyCommitted);
    EXPECT_EQ(profileStateFingerprint(profile), fingerprint);
}

TEST(RecoveryTaskDomainTest,
     CancelReturnsTheLockedRecordWithoutRefundOrRetroactiveAging)
{
    ProfileState profile = makeNewAlphaProfile(
        "recovery-cancel", publishedContentRegistry());
    const std::string recordId = createLostRecord(profile, "cancel");
    profile.lostRaidRecords.at(recordId).subsequentRaidSettlementCount = 2U;
    ASSERT_TRUE(executeStartRecoveryTask(
        profile,
        publishedContentRegistry(),
        recordId,
        CommandContext{profile.revision, "recovery-cancel-start"}).succeeded);
    const std::uint32_t paidBalance = profile.currency;
    profile.worldClock.elapsedWorldMinutes += 120U;

    const RecoveryTaskReceipt cancelled = executeCancelRecoveryTask(
        profile,
        publishedContentRegistry(),
        CommandContext{profile.revision, "recovery-cancel-task"});

    ASSERT_TRUE(cancelled.succeeded) << cancelled.message;
    EXPECT_EQ(profile.currency, paidBalance);
    EXPECT_FALSE(profile.recoveryTask.has_value());
    ASSERT_TRUE(profile.lostRaidRecords.contains(recordId));
    EXPECT_EQ(
        profile.lostRaidRecords.at(recordId)
            .subsequentRaidSettlementCount,
        2U);
    EXPECT_TRUE(validateProfileState(
        profile, publishedContentRegistry()).valid);
}

TEST(RecoveryTaskDomainTest,
     WorldTimeMakesFrozenResultReadyAndCollectionEndsTaskExactlyOnce)
{
    ProfileState profile = makeNewAlphaProfile(
        "recovery-collect", publishedContentRegistry());
    const std::string recordId = createLostRecord(profile, "collect");
    ASSERT_TRUE(executeStartRecoveryTask(
        profile,
        publishedContentRegistry(),
        recordId,
        CommandContext{profile.revision, "recovery-collect-start"}).succeeded);
    ASSERT_TRUE(profile.recoveryTask.has_value());
    const RecoveryTaskId taskId = profile.recoveryTask->taskId;
    const std::size_t total = std::count_if(
        profile.assets.records().begin(),
        profile.assets.records().end(),
        [&profile, taskId](const auto &entry)
        {
            return recoveryTaskForAsset(profile, entry.first) == taskId;
        });
    profile.worldClock.elapsedWorldMinutes =
        profile.recoveryTask->completionWorldMinute;
    EXPECT_TRUE(applyRecoveryTaskThrough(profile).becameReady);
    EXPECT_FALSE(applyRecoveryTaskThrough(profile).becameReady);

    const RecoveryTaskReceipt collected = executeCollectRecoveryTask(
        profile,
        publishedContentRegistry(),
        CommandContext{profile.revision, "recovery-collect-task"});

    ASSERT_TRUE(collected.succeeded) << collected.message;
    EXPECT_EQ(
        collected.recoveredAssetCount + collected.lostAssetCount,
        total);
    EXPECT_FALSE(profile.recoveryTask.has_value());
    EXPECT_TRUE(validateProfileState(
        profile, publishedContentRegistry()).valid);
    const std::uint64_t fingerprint = profileStateFingerprint(profile);
    const RecoveryTaskReceipt replay = executeCollectRecoveryTask(
        profile,
        publishedContentRegistry(),
        CommandContext{profile.revision, "recovery-collect-task"});
    EXPECT_TRUE(replay.succeeded);
    EXPECT_TRUE(replay.alreadyCommitted);
    EXPECT_EQ(profileStateFingerprint(profile), fingerprint);
}

TEST(RecoveryTaskDomainTest,
     CollectionCapacityFailureLeavesTaskAssetsAndProfileUnchanged)
{
    ProfileState profile = makeNewAlphaProfile(
        "recovery-capacity", publishedContentRegistry());
    const std::string recordId = createLostRecord(profile, "capacity");
    ASSERT_TRUE(executeStartRecoveryTask(
        profile,
        publishedContentRegistry(),
        recordId,
        CommandContext{profile.revision, "recovery-capacity-start"})
                    .succeeded);
    ASSERT_TRUE(profile.recoveryTask.has_value());
    const RecoveryTaskId taskId = profile.recoveryTask->taskId;
    const auto root = std::find_if(
        profile.assets.records().begin(),
        profile.assets.records().end(),
        [taskId](const auto &entry)
        {
            const auto *location =
                std::get_if<RecoveryTaskAssetLocation>(
                    &entry.second.location);
            return location != nullptr && location->taskId == taskId;
        });
    ASSERT_NE(root, profile.assets.records().end());
    profile.recoveryTask->recoveredAssetIds.insert(root->first);
    const ItemDefinition &filler = publishedContentRegistry().item(
        alpha_content::ammunition);
    raidline::test::fillContainer(profile, publishedContentRegistry(), ProfileContainerId::stash(), filler);
    profile.worldClock.elapsedWorldMinutes =
        profile.recoveryTask->completionWorldMinute;
    ASSERT_TRUE(applyRecoveryTaskThrough(profile).becameReady);
    ASSERT_TRUE(validateProfileState(
        profile, publishedContentRegistry()).valid);
    const std::uint64_t fingerprint = profileStateFingerprint(profile);

    const RecoveryTaskReceipt collected = executeCollectRecoveryTask(
        profile,
        publishedContentRegistry(),
        CommandContext{profile.revision, "recovery-capacity-collect"});

    EXPECT_FALSE(collected.succeeded);
    EXPECT_EQ(collected.error, DomainErrorCode::Capacity);
    EXPECT_EQ(profileStateFingerprint(profile), fingerprint);
}

TEST(RecoveryTaskDomainTest,
     LaterRaidFailureCreatesAnotherRecordWithoutAgingOrReplacingTask)
{
    ProfileState profile = makeNewAlphaProfile(
        "recovery-concurrent-failure", publishedContentRegistry());
    const std::string firstRecord = createLostRecord(profile, "locked");
    ASSERT_TRUE(executeStartRecoveryTask(
        profile,
        publishedContentRegistry(),
        firstRecord,
        CommandContext{profile.revision, "recovery-lock-record"})
                    .succeeded);
    ASSERT_TRUE(profile.recoveryTask.has_value());
    const RecoveryTaskId taskId = profile.recoveryTask->taskId;
    ASSERT_TRUE(executeInventory(
        profile,
        publishedContentRegistry(),
        InventoryEquipCommand{
            firstAsset(profile, alpha_content::pistol),
            EquipmentSlotKind::Sidearm},
        CommandContext{profile.revision, "recovery-equip-second-raid"})
                    .succeeded);
    const std::string secondSettlement{"recovery-settlement-second"};
    ASSERT_TRUE(executeDeploy(
        profile,
        publishedContentRegistry(),
        DeployCommand{
            "recovery-raid-second",
            secondSettlement,
            8200U,
            MapDefinitionId{"map.v0.test"},
            {}},
        CommandContext{profile.revision, "recovery-deploy-second"})
                    .succeeded);
    ASSERT_TRUE(settlePendingRaid(
        profile,
        publishedContentRegistry(),
        secondSettlement,
        RaidResultOutcome::PlayerDead).succeeded);

    ASSERT_TRUE(profile.recoveryTask.has_value());
    EXPECT_EQ(profile.recoveryTask->taskId, taskId);
    EXPECT_EQ(
        profile.recoveryTask->sourceRecord
            .subsequentRaidSettlementCount,
        0U);
    ASSERT_EQ(profile.lostRaidRecords.size(), 1U);
    EXPECT_TRUE(profile.lostRaidRecords.contains(secondSettlement));
    EXPECT_TRUE(validateProfileState(
        profile, publishedContentRegistry()).valid);
}
