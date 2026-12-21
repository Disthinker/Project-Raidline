#include "developer_test_range.h"
#include "developer_range_panel.h"
#include "game_flow.h"
#include "test_temp_directory.h"
#include "alpha_content_ids.h"
#include <gtest/gtest.h>
#include <filesystem>
#include <fstream>
#include <chrono>
#include <set>

namespace {
const auto &content() { return publishedContentRegistry(); }
std::string read(const std::filesystem::path &path) {
    std::ifstream stream(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(stream), {}};
}
}

TEST(DeveloperRangeTest, EveryPublishedWeaponAndAmmoCanEquipAValidatedDisposableKit)
{
    GameSession session;
    ASSERT_TRUE(session.startDeveloperRange());
    ASSERT_TRUE(session.developerRangeAtConsole());
    EXPECT_FALSE(session.profile().pendingRaid);
    for (const auto &weapon : developerRangeWeapons()) {
        const auto rounds = developerRangeAmmunition(weapon);
        ASSERT_FALSE(rounds.empty());
        for (const auto &ammo : rounds) {
            SCOPED_TRACE(std::string{weapon.value()} + " / " + std::string{ammo.value()});
            ASSERT_TRUE(session.grantDeveloperRangeLoadout(weapon, ammo, std::nullopt));
            EXPECT_TRUE(validateProfileState(session.profile(), content()).valid);
            ASSERT_TRUE(session.activeAlphaWeapon());
            const auto id = *session.activeAlphaWeapon();
            EXPECT_EQ(session.profile().assets.find(id)->chamberedRound->definitionId, ammo);
            const auto magazine = installedMagazine(session.profile(), id);
            const auto fixed = content().item(weapon).weaponUse->fixedCapacity;
            if (fixed) {
                EXPECT_FALSE(magazine);
                EXPECT_EQ(session.profile().assets.find(id)->magazineRounds.size() + 1U, fixed);
            } else {
                ASSERT_TRUE(magazine);
                EXPECT_FALSE(session.profile().assets.find(*magazine)->magazineRounds.empty());
            }
        }
    }
}

TEST(DeveloperRangeTest, IncompatibleKitAndFullBackpackRejectAtomically)
{
    GameSession session;
    ASSERT_TRUE(session.startDeveloperRange());
    ASSERT_TRUE(session.grantDeveloperRangeLoadout(alpha_content::rifle, alpha_content::ammunition, alpha_content::bodyArmor));
    auto before = profileStateFingerprint(session.profile());
    EXPECT_FALSE(session.grantDeveloperRangeLoadout(alpha_content::rifle, alpha_content::medkit, std::nullopt));
    EXPECT_EQ(before, profileStateFingerprint(session.profile()));
    bool full{};
    for (int i = 0; i < 100; ++i) {
        before = profileStateFingerprint(session.profile());
        if (!session.grantDeveloperRangeItem(alpha_content::medkit)) {
            full = true;
            EXPECT_EQ(before, profileStateFingerprint(session.profile()));
            break;
        }
    }
    EXPECT_TRUE(full);
}

TEST(DeveloperRangeTest, FixedPadsReplaceTargetsWithNewIdentityAndRejectInvalidCounts)
{
    GameSession session;
    ASSERT_TRUE(session.startDeveloperRange());
    const EnemyCombatDefinitionId armored{"enemy.infected.armored"};
    for (std::size_t pad = 0; pad < 3; ++pad) {
        ASSERT_TRUE(session.resetDeveloperRangeEnemies(armored, pad, 3));
        ASSERT_EQ(session.world().enemies().size(), 3U);
        EXPECT_EQ(session.world().enemies()[0].position().x, kDeveloperRangePads[pad].x);
        EXPECT_EQ(session.world().enemies()[0].torsoArmor()->durability, 9U);
    }
    const auto oldId = session.world().enemies()[0].combatTargetId();
    ASSERT_TRUE(session.resetDeveloperRangeEnemies(ordinaryInfectedDefinitionId(), 0, 1));
    EXPECT_GT(session.world().enemies()[0].combatTargetId(), oldId);
    EXPECT_FALSE(session.world().enemies()[0].torsoArmor());
    EXPECT_FALSE(session.resetDeveloperRangeEnemies(armored, 3, 1));
    EXPECT_FALSE(session.resetDeveloperRangeEnemies(armored, 0, 6));
    ASSERT_EQ(session.world().enemies().size(), 1U);
    EXPECT_TRUE(session.resetDeveloperRangeEnemies(armored, 0, 0));
    EXPECT_TRUE(session.world().enemies().empty());
    GameplayWorld ordinary;
    EXPECT_FALSE(ordinary.resetDeveloperRangeEnemies(content().enemyCombatDefinition(armored), 0, 1));
}

TEST(DeveloperRangeTest, RealShootingConsumesAmmoAndConsoleDistanceControlsGrants)
{
    GameSession session;
    ASSERT_TRUE(session.startDeveloperRange());
    ASSERT_TRUE(session.grantDeveloperRangeLoadout(alpha_content::rifle, alpha_content::ammunition, std::nullopt));
    ASSERT_TRUE(session.resetDeveloperRangeEnemies(ordinaryInfectedDefinitionId(), 0, 1));
    const auto weapon = *session.activeAlphaWeapon();
    const auto magazine = *installedMagazine(session.profile(), weapon);
    const auto rounds = session.profile().assets.find(magazine)->magazineRounds.size();
    GameplayInput input;
    input.aimWorldPosition = {750, 440};
    input.fireJustPressed = true;
    session.update(input, 0.016F);
    EXPECT_LT(session.profile().assets.find(magazine)->magazineRounds.size(), rounds);
    // Reset clears live flights before new stable targets are installed.
    ASSERT_TRUE(session.resetDeveloperRangeEnemies(ordinaryInfectedDefinitionId(), 0, 1));
    EXPECT_TRUE(session.world().logicalBallistics().empty());
    input = {};
    input.moveRight = true;
    for (int i = 0; i < 30; ++i) session.update(input, 0.1F);
    EXPECT_FALSE(session.developerRangeAtConsole());
    EXPECT_FALSE(session.grantDeveloperRangeItem(alpha_content::medkit));
    EXPECT_FALSE(session.resetDeveloperRangeEnemies(ordinaryInfectedDefinitionId(), 0, 1));
}

TEST(DeveloperRangeTest, ExitAndActiveQuitRestoreExactOriginalSessionAndSaveBytes)
{
    const auto path = std::filesystem::temp_directory_path() / ("raidline-range-" +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    {
        GameFlow flow;
        flow.configurePersistence(path);
        ASSERT_TRUE(flow.startNewGame("range-isolation"));
        ASSERT_TRUE(flow.gameSession().checkpointWorldClock());
        const auto before = profileStateFingerprint(flow.gameSession().profile());
        SaveRepository repository(path);
        const auto bytes = read(repository.primaryPath());
        auto *address = &flow.gameSession();
        auto *originalWorld = &flow.gameSession().world();
        for (bool quit : {false, true}) {
            ASSERT_TRUE(flow.enterDeveloperRange());
            EXPECT_EQ(&flow.gameSession(), address);
            EXPECT_FALSE(flow.gameSession().hasSavedProfile());
            ASSERT_TRUE(flow.gameSession().grantDeveloperRangeLoadout(alpha_content::rifle, alpha_content::ammunition, std::nullopt));
            if (quit) { GameplayInput input; input.quitRaidJustPressed = true; flow.update(input, 0.1F); }
            else EXPECT_TRUE(flow.leaveDeveloperRange());
            EXPECT_EQ(flow.state(), GameFlowState::Base);
            EXPECT_EQ(&flow.gameSession().world(), originalWorld);
            EXPECT_EQ(profileStateFingerprint(flow.gameSession().profile()), before);
            EXPECT_EQ(read(repository.primaryPath()), bytes);
        }
        ASSERT_TRUE(flow.enterDeveloperRange());
        ASSERT_TRUE(flow.returnToMainMenu());
        EXPECT_EQ(profileStateFingerprint(flow.gameSession().profile()), before);
        EXPECT_EQ(read(repository.primaryPath()), bytes);
    }
    std::filesystem::remove_all(path);
}

TEST(DeveloperRangeTest, RangeControlsHaveDisjointClickableBounds)
{
    for (int i = 0; i < 20; ++i) {
        const auto action = static_cast<RangePanelAction>(i);
        const auto bounds = rangePanelButton(action);
        EXPECT_EQ(rangePanelActionAt({bounds.x+2, bounds.y+2}), action);
    }
    EXPECT_FALSE(rangePanelActionAt({0, 0}));
    EXPECT_EQ(developerPanelActionAt({680, 120}, 25)->kind, DeveloperPanelActionKind::EnterTestRange);
}

TEST(DeveloperRangeTest, DeathReturnsToBaseWithoutAResultAndProductionRaidRejectsEntry)
{
    GameFlow flow;
    ASSERT_TRUE(flow.startNewGame("range-death"));
    ASSERT_TRUE(flow.gameSession().checkpointWorldClock());
    const auto before = profileStateFingerprint(flow.gameSession().profile());
    ASSERT_TRUE(flow.enterDeveloperRange());
    ASSERT_TRUE(flow.gameSession().world().damagePlayer(1000));
    flow.update({}, 0.016F);
    EXPECT_EQ(flow.state(), GameFlowState::Base);
    EXPECT_EQ(profileStateFingerprint(flow.gameSession().profile()), before);
    EXPECT_FALSE(flow.gameSession().profile().lastRaidResult);
    ASSERT_TRUE(flow.deploy());
    const auto raid = profileStateFingerprint(flow.gameSession().profile());
    EXPECT_FALSE(flow.enterDeveloperRange());
    EXPECT_EQ(profileStateFingerprint(flow.gameSession().profile()), raid);
}

#ifndef NDEBUG
namespace {
void stepIgnitionRange(GameSession &session, unsigned frames = 1)
{
    GameplayInput input;
    input.aimWorldPosition = kDeveloperIgnitionTarget;
    constexpr float step = 0.05F;
    for (unsigned i = 0; i < frames; ++i) {
        session.advanceDeveloperIgnition(step);
        session.update(input, step);
    }
}
}

TEST(DeveloperLightingRangeTest, IgnitionReplayCommitsOnlyOneExplosionPerSelection)
{
    raidline::test::TemporaryDirectory temp;
    temp.claim("raidline-lighting-", "ignition");
    GameFlow flow;
    flow.configurePersistence(temp.path() / "test-profiles" / "lighting-console-v6");
    for (const auto preset : {DeveloperLightingPreset::IgnitionGrenade, DeveloperLightingPreset::IgnitionBarrel}) {
        const bool barrel = preset == DeveloperLightingPreset::IgnitionBarrel;
        for (int replay = 0; replay < 2; ++replay) {
            ASSERT_TRUE(flow.enterLightingRange(preset));
            auto &session = flow.gameSession();
            const auto &world = session.world();
            ASSERT_EQ(world.volatileBarrels().size(), barrel ? 1U : 0U);
            if (barrel) EXPECT_FALSE(world.volatileBarrels().front().spent);
            EXPECT_TRUE(world.explosionsLastUpdate().empty());
            unsigned count{};
            bool sawFlight = false, sawFuse = false;
            for (int frame = 0; frame < 80; ++frame) {
                stepIgnitionRange(session);
                sawFlight |= world.grenade().flight().has_value();
                sawFuse |= world.grenade().fuse().has_value();
                for (const auto &event : world.explosionsLastUpdate()) {
                    ++count;
                    EXPECT_EQ(event.volatileBarrel, barrel);
                    EXPECT_EQ(event.space, world.activeRaidSpaceId());
                    EXPECT_FLOAT_EQ(event.point.x, kDeveloperIgnitionTarget.x);
                    EXPECT_FLOAT_EQ(event.point.y, kDeveloperIgnitionTarget.y);
                }
            }
            EXPECT_EQ(sawFlight, !barrel);
            EXPECT_EQ(sawFuse, !barrel);
            EXPECT_EQ(count, 1U);
            if (barrel) {
                EXPECT_TRUE(world.volatileBarrels().front().spent);
                EXPECT_FALSE(session.world().queueDeveloperBarrelExplosion());
            }
            EXPECT_FALSE(world.hasPendingRaidExplosion());
            EXPECT_FALSE(session.profile().pendingRaid);
            EXPECT_EQ(session.state(), GameSessionState::InRaid);
        }
    }
    ASSERT_TRUE(flow.leaveDeveloperRange());
    EXPECT_FALSE(flow.gameSession().developerLightingPreset());
}

TEST(DeveloperLightingRangeTest, BottleFlightUsesLiveCornerAndDoorCoverage)
{
    for (const auto preset : {DeveloperLightingPreset::BottleOpen, DeveloperLightingPreset::BottleCorner,
                              DeveloperLightingPreset::BottleDoor}) {
        SCOPED_TRACE(static_cast<int>(preset));
        GameSession session;
        ASSERT_TRUE(session.startDeveloperRange(preset));
        const auto &world = session.world();
        session.advanceDeveloperIgnition(0.0F);
        EXPECT_FALSE(world.fireZones().flight());
        stepIgnitionRange(session, 9);
        ASSERT_TRUE(world.fireZones().flight());
        EXPECT_TRUE(world.fireZones().zones().empty());
        stepIgnitionRange(session, 12);
        ASSERT_EQ(world.fireZones().zones().size(), 1U);
        const auto &zone = world.fireZones().zones().front();
        EXPECT_FLOAT_EQ(zone.point.x, kDeveloperIgnitionTarget.x);
        EXPECT_FLOAT_EQ(zone.point.y, kDeveloperIgnitionTarget.y);
        EXPECT_FLOAT_EQ(zone.radius, content().item(kRaidFireBottleItemId).fireZoneUse->radius);
        EXPECT_FALSE(world.previewFireZone(kDeveloperIgnitionTarget, zone.use));
        auto check = [&](Vec2 probe, bool visible) {
            EXPECT_EQ(world.fireZoneReaches(zone, probe), visible);
            const auto shape = world.fireZoneCoverage(zone);
            ASSERT_TRUE(shape);
            EXPECT_EQ(shape->queries[0].pointVisible(probe) || shape->queries[1].pointVisible(probe), visible);
        };
        check({800, 650}, true);
        check({895, 640}, preset != DeveloperLightingPreset::BottleCorner);
        check({820, 566}, preset != DeveloperLightingPreset::BottleCorner);
        if (preset == DeveloperLightingPreset::BottleDoor) {
            check({882, 590}, false);
            ASSERT_TRUE(session.developerLightingDoorOpen());
            ASSERT_TRUE(session.toggleDeveloperLightingDoor());
            check({895, 640}, false);
            ASSERT_TRUE(session.toggleDeveloperLightingDoor());
            check({895, 640}, true);
        }
    }
}

TEST(DeveloperLightingRangeTest, BottleOverlapRetainsSecondFieldAfterFirstExpires)
{
    GameSession session;
    ASSERT_TRUE(session.startDeveloperRange(DeveloperLightingPreset::BottleOverlap));
    const auto &world = session.world();
    stepIgnitionRange(session, 24);
    ASSERT_EQ(world.fireZones().zones().size(), 1U);
    ASSERT_TRUE(world.fireZones().flight());
    stepIgnitionRange(session, 11);
    const auto pair = world.fireZones().zones();
    ASSERT_EQ(pair.size(), 2U);
    EXPECT_LT(pair.front().remainingSeconds, pair.back().remainingSeconds);
    for (const auto &zone : pair) EXPECT_TRUE(world.fireZoneReaches(zone, {860, 650}));
    stepIgnitionRange(session, 105);
    ASSERT_EQ(world.fireZones().zones().size(), 1U);
    EXPECT_FLOAT_EQ(world.fireZones().zones().front().point.x, kDeveloperIgnitionOverlapTarget.x);
    stepIgnitionRange(session, 30);
    EXPECT_TRUE(world.fireZones().zones().empty());
    EXPECT_FALSE(world.fireZones().flight());
    EXPECT_EQ(session.state(), GameSessionState::InRaid);
}

TEST(DeveloperLightingRangeTest, DarkroomReplaysRealSourcesFromBothDoorStates)
{
    raidline::test::TemporaryDirectory temp;
    temp.claim("raidline-lighting-", "light-effects");
    GameFlow flow;
    flow.configurePersistence(temp.path() / "test-profiles" / "lighting-console-v6");
    using Preset = DeveloperLightingPreset;
    ASSERT_TRUE(flow.enterLightingRange(Preset::LightGrenade));
    ASSERT_TRUE(flow.gameSession().developerLightingDoorOpen());
    for (const bool open : {false, true}) {
        SCOPED_TRACE(open);
        ASSERT_TRUE(flow.gameSession().toggleDeveloperLightingDoor());
        for (const auto preset : {Preset::LightGrenade, Preset::LightBarrel, Preset::LightBottle, Preset::LightFlare}) {
            SCOPED_TRACE(static_cast<int>(preset));
            ASSERT_TRUE(flow.enterLightingRange(preset));
            auto &session = flow.gameSession();
            const auto &world = session.world();
            ASSERT_FALSE(world.inOutdoorRaidSpace());
            EXPECT_EQ(world.raidObservationKey().environment, RaidLightEnvironment::WeakIndoor);
            EXPECT_EQ(session.developerLightingDoorOpen(), open);
            EXPECT_FALSE(session.activeWeaponLight().switchOn);
            EXPECT_FALSE(session.profile().pendingRaid);
            EXPECT_FALSE(world.thrownIllumination().active());
            EXPECT_TRUE(world.fireZones().zones().empty());
            const bool barrel = preset == Preset::LightBarrel;
            ASSERT_EQ(world.volatileBarrels().size(), barrel ? 1U : 0U);
            if (barrel) EXPECT_FALSE(world.volatileBarrels().front().spent);

            unsigned explosions{};
            bool sawFlareFlight = false;
            for (int frame = 0; frame < 80; ++frame) {
                stepIgnitionRange(session);
                sawFlareFlight |= world.thrownIllumination().flight().has_value();
                for (const auto &event : world.explosionsLastUpdate()) {
                    ++explosions;
                    EXPECT_EQ(event.volatileBarrel, barrel);
                    EXPECT_EQ(event.space, world.activeRaidSpaceId());
                    EXPECT_FLOAT_EQ(event.point.x, kDeveloperIgnitionTarget.x);
                    EXPECT_FLOAT_EQ(event.point.y, kDeveloperIgnitionTarget.y);
                }
            }
            EXPECT_EQ(explosions, (barrel || preset == Preset::LightGrenade) ? 1U : 0U);
            if (barrel) EXPECT_TRUE(world.volatileBarrels().front().spent);
            ASSERT_EQ(world.fireZones().zones().size(), preset == Preset::LightBottle ? 1U : 0U);
            if (preset == Preset::LightBottle) {
                const auto &zone = world.fireZones().zones().front();
                EXPECT_TRUE(world.fireZoneReaches(zone, {800, 640}));
                EXPECT_EQ(world.fireZoneReaches(zone, {895, 640}), open);
            }
            EXPECT_EQ(sawFlareFlight, preset == Preset::LightFlare);
            if (preset == Preset::LightFlare) {
                ASSERT_TRUE(world.thrownIllumination().source());
                const auto &landing = world.thrownIllumination().source()->landing;
                EXPECT_EQ(landing.space, world.activeRaidSpaceId());
                EXPECT_FLOAT_EQ(landing.point.x, kDeveloperIgnitionTarget.x);
                EXPECT_FLOAT_EQ(landing.point.y, kDeveloperIgnitionTarget.y);
                EXPECT_FALSE(landing.effectIdentity.empty());
                stepIgnitionRange(session, 360);
                EXPECT_FALSE(world.thrownIllumination().active());
            }
            EXPECT_EQ(session.developerLightingDoorOpen(), open);
            EXPECT_EQ(session.state(), GameSessionState::InRaid);
        }
    }
    ASSERT_TRUE(flow.leaveDeveloperRange());
    EXPECT_FALSE(flow.gameSession().developerLightingPreset());
}

TEST(DeveloperLightingRangeTest, PresetsRestoreRealLoadoutClockGeometryAndEffectsWithoutSaving)
{
    raidline::test::TemporaryDirectory temp;
    temp.claim("raidline-lighting-", "presets");
    const auto &scratch = temp.path();
    const auto path = scratch / "test-profiles" / "lighting-console-v6";
    std::filesystem::create_directories(path);
    SaveRepository repository{path};
    const auto original = makeNewPublishedProfile("lighting-sentinel", content());
    ASSERT_TRUE(repository.save(original, content().contentVersion()).succeeded);
    ASSERT_TRUE(repository.save(original, content().contentVersion()).succeeded);
    const auto primary = read(repository.primaryPath()), backup = read(repository.backupPath());

    GameFlow flow;
    EXPECT_FALSE(flow.enterLightingRange(DeveloperLightingPreset::Day));
    flow.configurePersistence(scratch / "normal-profile");
    EXPECT_FALSE(flow.enterLightingRange(DeveloperLightingPreset::Day));
    flow.configurePersistence(scratch / "test-profiles" / "other-trial");
    EXPECT_FALSE(flow.enterLightingRange(DeveloperLightingPreset::Day));
    flow.configurePersistence(path);
    for (auto preset : {DeveloperLightingPreset::Day, DeveloperLightingPreset::Night,
                        DeveloperLightingPreset::DarkRoom, DeveloperLightingPreset::DarkRoom}) {
        SCOPED_TRACE(static_cast<int>(preset));
        ASSERT_TRUE(flow.enterLightingRange(preset));
        auto &session = flow.gameSession();
        const auto &world = session.world();
        EXPECT_EQ(flow.state(), GameFlowState::Raid);
        EXPECT_EQ(session.developerLightingPreset(), preset);
        EXPECT_TRUE(validateProfileState(session.profile(), content()).valid);
        EXPECT_FALSE(session.profile().pendingRaid);
        EXPECT_FALSE(session.hasSavedProfile());
        EXPECT_FLOAT_EQ(world.player().position().x, kDeveloperLightingSpawn.x);
        EXPECT_FLOAT_EQ(world.player().position().y, kDeveloperLightingSpawn.y);
        EXPECT_EQ(world.inOutdoorRaidSpace(), preset != DeveloperLightingPreset::DarkRoom);
        EXPECT_EQ(world.configuredWeaponOptic(), WeaponOpticMode::Low);
        EXPECT_FALSE(world.thrownIllumination().active());
        const auto light = session.activeWeaponLight();
        EXPECT_FALSE(light.switchOn);
        ASSERT_GT(light.capacityMs, 0U);
        EXPECT_EQ(light.remainingMs, light.capacityMs);
        GameplayInput aim;
        aim.aimWorldPosition = {1070, 640};
        aim.lightJustPressed = aim.lightPressed = true;
        flow.update(aim, 0.04F);
        aim.lightJustPressed = aim.lightPressed = false;
        aim.lightJustReleased = true;
        flow.update(aim, 0.02F);
        EXPECT_TRUE(session.activeWeaponLight().output);
        EXPECT_LT(session.activeWeaponLight().remainingMs, light.capacityMs);
        const auto key = world.raidObservationKey();
        const auto environment = preset == DeveloperLightingPreset::Day ? RaidLightEnvironment::DayOutdoor :
            preset == DeveloperLightingPreset::Night ? RaidLightEnvironment::NightOutdoor : RaidLightEnvironment::WeakIndoor;
        EXPECT_EQ(key.environment, environment);
        ASSERT_NE(key.lightAssetId, 0U);
        EXPECT_GT(key.direction.x, 0.98F);
        const Vec2 behindDoor{990, 640};
        ASSERT_TRUE(session.developerLightingDoorOpen());
        ASSERT_TRUE(world.raidObservation().pointVisible(behindDoor));
        ASSERT_TRUE(session.toggleDeveloperLightingDoor());
        EXPECT_FALSE(session.developerLightingDoorOpen());
        EXPECT_GT(world.raidObservationKey().geometryRevision, key.geometryRevision);
        EXPECT_FALSE(world.raidObservation().pointVisible(behindDoor));
        ASSERT_TRUE(session.toggleDeveloperLightingDoor());
        EXPECT_TRUE(world.raidObservation().pointVisible(behindDoor));
        AssetInstanceId flare{};
        for (const auto &[id, asset] : session.profile().assets.records()) {
            if (asset.definitionId == kThrownIlluminationItemId) {
                EXPECT_EQ(asset.quantity, 2U);
                flare = id;
            }
        }
        ASSERT_NE(flare, 0U);
        ASSERT_TRUE(session.beginThrowableSelection());
        const auto thrown = session.throwThrowable(flare, behindDoor, {session.profile().revision, "debug-throw"});
        ASSERT_TRUE(thrown.succeeded) << thrown.message;
        EXPECT_TRUE(world.thrownIllumination().flight());
        EXPECT_EQ(session.profile().assets.find(flare)->quantity, 1U);
        EXPECT_EQ(read(repository.primaryPath()), primary);
        EXPECT_EQ(read(repository.backupPath()), backup);
    }
    ASSERT_TRUE(flow.returnToMainMenu());
    EXPECT_EQ(flow.state(), GameFlowState::MainMenu);
    EXPECT_FALSE(flow.gameSession().developerLightingPreset());
    ASSERT_TRUE(flow.continueGame());
    EXPECT_EQ(flow.gameSession().profile().profileId, original.profileId);
    EXPECT_FALSE(flow.enterLightingRange(DeveloperLightingPreset::Night));
}
#endif

TEST(DeveloperRangeTest, MuzzleStationEquipsEveryHeldDefinitionOnlyInAnIsolatedLightingScene)
{
    GameSession range;
    ASSERT_TRUE(range.startDeveloperRange());
    EXPECT_FALSE(range.equipMuzzleCalibrationWeapon(alpha_content::rifle));
    GameSession calibration;
    ASSERT_TRUE(calibration.startDeveloperRange(DeveloperLightingPreset::Night));
    // The calibration station retains six earlier service models alongside
    // the 39 native guns, even when a service model is not sold.
    ASSERT_EQ(muzzleCalibrationWeapons().size(), 39U + 6U);
    std::set<std::string> calibrated;
    for (const auto &id : muzzleCalibrationWeapons()) {
        SCOPED_TRACE(std::string{id.value()});
        ASSERT_TRUE(calibrated.emplace(id.value()).second);
        ASSERT_TRUE(calibration.equipMuzzleCalibrationWeapon(id));
        const auto equipped=calibration.activeAlphaWeapon();
        ASSERT_TRUE(equipped);
        const auto &profile=calibration.profile();
        ASSERT_EQ(profile.assets.find(*equipped)->definitionId,id);
        ASSERT_TRUE(profile.assets.find(*equipped)->chamberedRound);
        EXPECT_TRUE(validateProfileState(profile,content()).valid);
        if (id.value()=="item.weapon.rifle_5_45_service" || id.value()=="item.weapon.m14") {
            const auto expected=id.value()=="item.weapon.m14" ? "item.component.m14_tactical_frame" : "item.component.suppressor_5_45";
            EXPECT_TRUE(std::any_of(profile.assets.records().begin(),profile.assets.records().end(),
                [&](const auto &row){return row.second.definitionId.value()==expected;}));
        }
    }
}
