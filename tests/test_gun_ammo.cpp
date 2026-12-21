#include "developer_test_range.h"
#include "enemy_lifecycle.h"
#include "gun_ammo.h"
#include "save_repository.h"
#include "weapon_handling_fixture.h"
#include "weapon_supply_projection.h"
#include "world_shooting_runtime.h"

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <set>

namespace
{
constexpr std::array<const char *, 39> guns{
    "g17", "g18", "m1911", "rev357", "desert_eagle", "mp5", "uzi", "vector", "p90",
    "thompson", "m870", "m1014", "s12k", "shotgun725", "m4a1", "car15", "m16a4",
    "k416", "akm", "ak12", "aks74u", "aug", "qbz95", "scarh", "m14", "sks", "sr25",
    "svd", "vss", "m700", "awm", "sv98", "m82", "m249", "pkm", "qjb201", "93r",
    "mini14", "r93"};

ItemDefinitionId gunId(const char *key)
{
    return ItemDefinitionId{std::string{"item.weapon."} + key};
}

GameplayInput trigger()
{
    GameplayInput input;
    input.firePressed = input.fireJustPressed = true;
    return input;
}

std::size_t loaded(const ProfileState &profile, AssetInstanceId gun)
{
    const auto *weapon = profile.assets.find(gun);
    return magazineRoundCount(profile, installedMagazine(profile, gun).value_or(gun)) +
        (weapon->chamberedRound ? 1U : 0U);
}
}

TEST(GunAmmoTest, EveryNativeGunConsumesOneRoundAndReloadsThroughTheSession)
{
    const auto &content = publishedContentRegistry();
    for (const char *key : guns)
    {
        SCOPED_TRACE(key);
        const auto &def = content.item(gunId(key));
        ASSERT_TRUE(def.weaponUse);
        ASSERT_TRUE(def.weaponCondition);
        ASSERT_TRUE(def.compatibleAmmunitionDefinitionId);
        GameSession session;
        ASSERT_TRUE(session.startDeveloperRange());
        ASSERT_TRUE(session.grantDeveloperRangeLoadout(def.definitionId,
            *def.compatibleAmmunitionDefinitionId, std::nullopt));
        ASSERT_TRUE(session.activeAlphaWeapon());
        const auto id = *session.activeAlphaWeapon();
        auto &profile = WeaponHandlingTestAccess::profile(session);
        const auto fixed = fixedFeedCapacity(def);
        const bool manual = def.weaponUse->manualCycle;
        const std::string name{key};
        EXPECT_EQ(manual, name == "m870" || name == "m700" || name == "awm" ||
                          name == "sv98" || name == "r93");
        EXPECT_EQ(fixed, name == "rev357" ? 6U : name == "m870" || name == "m1014" ? 5U :
                         name == "shotgun725" ? 2U : name == "sks" ? 10U : 0U);
        const auto before = loaded(profile, id);
        const auto durability = profile.assets.find(id)->currentDurability;
        session.update(trigger(), 0.001F);
        ASSERT_TRUE(session.world().shotFiredLastUpdate());
        ASSERT_EQ(loaded(profile, id), before - 1);
        EXPECT_EQ(session.world().shotFeedbackPresentationSnapshots().size(), 1U);
        EXPECT_EQ(profile.assets.find(id)->currentDurability + def.weaponCondition->wearPerSuccessfulShotCenti,
                  durability);
        if (manual)
        {
            EXPECT_FALSE(profile.assets.find(id)->chamberedRound);
            ASSERT_TRUE(session.raidActionState().active());
            EXPECT_TRUE(std::holds_alternative<ChamberRaidAction>(*session.raidActionState().active()));
        }
        for (int i = 0; i < 25; ++i) session.update({}, 0.1F);
        ASSERT_TRUE(profile.assets.find(id)->chamberedRound);
        std::optional<AssetInstanceId> spare;
        if (!fixed)
        {
            const auto rig = equippedAsset(profile, EquipmentSlotKind::ChestRig);
            ASSERT_TRUE(rig);
            const auto &mag = content.item(def.compatibleMagazineDefinitionIds.front());
            const auto pocket = ProfileContainerId::compartment(*rig, 0);
            const auto fit = findFirstProfileFit(profile, content, pocket, mag, ItemOrientation::Degrees0);
            ASSERT_TRUE(fit);
            spare = profile.assets.create(mag, StoredAssetLocation{pocket, *fit});
            const auto stacks = handlingAssets(profile, *def.compatibleAmmunitionDefinitionId);
            ASSERT_FALSE(stacks.empty());
            ASSERT_TRUE(executeWeaponAmmo(profile, content, LoadMagazineCommand{*spare, stacks.front(), 1},
                {profile.revision, "fill-spare"}).succeeded);
        }
        session.update(handlingReloadIntent(id), 0.F);
        ASSERT_TRUE(session.raidActionState().active());
        for (int i = 0; i < 25; ++i) session.update({}, 0.1F);
        EXPECT_FALSE(session.raidActionState().active());
        EXPECT_EQ(installedMagazine(profile, id), spare);
        EXPECT_EQ(loaded(profile, id), fixed ? fixed : 2U);
        EXPECT_TRUE(validateProfileState(profile, content).valid);
    }
}

TEST(GunAmmoTest, FixedFeedsRejectMagazinesRespectCapacityAndRestoreExactRoundOwnership)
{
    const auto &content = publishedContentRegistry();
    for (const char *key : {"rev357", "shotgun725", "m870", "m1014", "sks"})
    {
        SCOPED_TRACE(key);
        const auto &def = content.item(gunId(key));
        GameSession session;
        ASSERT_TRUE(session.startDeveloperRange());
        ASSERT_TRUE(session.grantDeveloperRangeLoadout(def.definitionId,
            *def.compatibleAmmunitionDefinitionId, std::nullopt));
        const auto weapon = *session.activeAlphaWeapon();
        auto profile = session.profile();
        EXPECT_FALSE(installedMagazine(profile, weapon));
        EXPECT_FALSE(def.compatibleMagazineDefinitionId);
        EXPECT_TRUE(def.compatibleMagazineDefinitionIds.empty());
        const auto &standard = content.item(*def.compatibleAmmunitionDefinitionId);
        ASSERT_TRUE(standard.ammunitionUse);
        for (const auto &item : content.items())
        {
            EXPECT_NE(item.definitionId.value(), "item.magazine.rev357_6");
            if (item.magazineUse)
                EXPECT_FALSE(content.magazineFitsWeapon(item.definitionId, def.definitionId));
            if (item.ammunitionUse)
                EXPECT_EQ(content.ammunitionFitsWeapon(item.definitionId, def.definitionId),
                          item.ammunitionUse->caliberDefinitionId == standard.ammunitionUse->caliberDefinitionId);
        }
        const auto stack = handlingAssets(profile, *def.compatibleAmmunitionDefinitionId).front();
        const auto initial = profileStateFingerprint(profile);
        EXPECT_FALSE(executeWeaponAmmo(profile, content, LoadMagazineCommand{weapon, stack, 1},
            {profile.revision, "overfill"}).succeeded);
        EXPECT_EQ(profileStateFingerprint(profile), initial);
        const auto supply = projectWeaponSupply(profile, content);
        ASSERT_EQ(supply.weapons.size(), 1U);
        EXPECT_EQ(supply.weapons.front().installedMagazineRounds + 1, fixedFeedCapacity(def));
        const auto saved = deserializeProfileEnvelope(
            serializeProfileEnvelope(profile, content.contentVersion()), content);
        ASSERT_TRUE(saved.profile) << saved.message;
        EXPECT_EQ(profileStateFingerprint(*saved.profile), initial);
        auto &gun = *profile.assets.findMutable(weapon);
        gun.magazineRounds.push_back(*gun.chamberedRound);
        EXPECT_FALSE(validateProfileState(profile, content).valid);
        gun.magazineRounds.pop_back();
        gun.magazineRounds.front().definitionId = ItemDefinitionId{"item.ammunition.9mm_basic"};
        EXPECT_FALSE(validateProfileState(profile, content).valid);
    }
}

TEST(GunAmmoTest, RetainedMagazinesRoundTripButNeverMixWithTheNewChamberCaliber)
{
    const auto &content = publishedContentRegistry();
    for (const auto &[key, oldAmmo] : std::array{
             std::pair{"akm", "item.ammunition.5_45x39_standard"},
             std::pair{"m4a1", "item.ammunition.5_45x39_standard"},
             std::pair{"s12k", "item.ammunition.9mm_basic"},
             std::pair{"awm", "item.ammunition.7_62x51_standard"},
             std::pair{"pkm", "item.ammunition.7_62x51_standard"}})
    {
        SCOPED_TRACE(key);
        GameSession session;
        ASSERT_TRUE(session.startDeveloperRange());
        ASSERT_TRUE(session.grantDeveloperRangeLoadout(gunId(key), ItemDefinitionId{oldAmmo}, std::nullopt));
        auto &profile = WeaponHandlingTestAccess::profile(session);
        const auto weapon = *session.activeAlphaWeapon();
        const auto old = installedMagazine(profile, weapon);
        ASSERT_TRUE(old);
        const auto &def = content.item(gunId(key));
        const auto &current = content.item(*def.compatibleMagazineDefinitionId);
        EXPECT_FALSE(content.ammunitionFitsMagazine(ItemDefinitionId{oldAmmo}, current.definitionId));
        const auto rig = equippedAsset(profile, EquipmentSlotKind::ChestRig);
        ASSERT_TRUE(rig);
        const auto pocket = ProfileContainerId::compartment(*rig, 0);
        const auto fit = findFirstProfileFit(profile, content, pocket, current, ItemOrientation::Degrees0);
        ASSERT_TRUE(fit);
        const auto fresh = profile.assets.create(current, StoredAssetLocation{pocket, *fit});
        profile.assets.findMutable(fresh)->magazineRounds.push_back(
            {*def.compatibleAmmunitionDefinitionId, std::nullopt});
        const auto before = profileStateFingerprint(profile);
        const auto saved = deserializeProfileEnvelope(
            serializeProfileEnvelope(profile, content.contentVersion()), content);
        ASSERT_TRUE(saved.profile) << saved.message;
        EXPECT_EQ(profileStateFingerprint(*saved.profile), before);
        EXPECT_FALSE(selectRaidReloadMagazine(profile, content, weapon));
        EXPECT_FALSE(executeWeaponAmmo(profile, content, InstallMagazineCommand{weapon, fresh},
            {profile.revision, "mixed-chamber"}).succeeded);
        EXPECT_EQ(profileStateFingerprint(profile), before);
        profile.assets.findMutable(weapon)->chamberedRound->definitionId = *def.compatibleAmmunitionDefinitionId;
        EXPECT_FALSE(validateProfileState(profile, content).valid);
        profile.assets.findMutable(weapon)->chamberedRound.reset();
        EXPECT_EQ(selectRaidReloadMagazine(profile, content, weapon), fresh);
    }
}

TEST(GunAmmoTest, InterruptingTubeReloadRetainsOnlyCommittedShellsAndLeavesOtherStacksAlone)
{
    const auto &content = publishedContentRegistry();
    const auto &def = content.item(gunId("m1014"));
    GameSession session;
    ASSERT_TRUE(session.startDeveloperRange());
    ASSERT_TRUE(session.grantDeveloperRangeLoadout(def.definitionId,
        *def.compatibleAmmunitionDefinitionId, std::nullopt));
    const auto id = *session.activeAlphaWeapon();
    auto &profile = WeaponHandlingTestAccess::profile(session);
    ASSERT_TRUE(session.startAlphaUnloadMagazine(id));
    for (int i = 0; i < 31; ++i) session.update({}, 0.1F);
    ASSERT_EQ(loaded(profile, id), 0U);
    const auto stack = selectFixedFeedAmmunition(profile, content, id);
    ASSERT_TRUE(stack);
    const auto count = profile.assets.find(*stack)->quantity;
    session.update(handlingReloadIntent(id), 0.F);
    session.update({}, 0.49F);
    EXPECT_EQ(loaded(profile, id), 0U);
    session.update({}, 0.02F);
    EXPECT_EQ(loaded(profile, id), 1U);
    ASSERT_TRUE(session.raidActionState().active());
    GameplayInput interrupt;
    interrupt.sprint = true;
    session.update(interrupt, 0.1F);
    EXPECT_FALSE(session.raidActionState().active());
    EXPECT_EQ(loaded(profile, id), 1U);
    EXPECT_EQ(profile.assets.find(*stack)->quantity, count - 1U);
    session.update(handlingReloadIntent(id), 0.F);
    for (int i = 0; i < 25; ++i) session.update({}, 0.1F);
    EXPECT_EQ(loaded(profile, id), 5U);
    EXPECT_EQ(profile.assets.find(*stack)->quantity, count - 5U);
}

TEST(GunAmmoTest, EveryAlternateNativeMagazineCarriesItsOwnCapacityAcrossFireAndRemoval)
{
    const auto &content = publishedContentRegistry();
    std::uint32_t largest{};
    for (const char *key : guns)
    {
        const auto &gun = content.item(gunId(key));
        if (fixedFeedCapacity(gun)) continue;
        for (const auto &magazineId : gun.compatibleMagazineDefinitionIds)
        {
            if (magazineId == gun.compatibleMagazineDefinitionId ||
                !content.ammunitionFitsMagazine(*gun.compatibleAmmunitionDefinitionId, magazineId))
                continue;
            SCOPED_TRACE(std::string{key} + " / " + std::string{magazineId.value()});
            GameSession session;
            ASSERT_TRUE(session.startDeveloperRange());
            ASSERT_TRUE(session.grantDeveloperRangeLoadout(gun.definitionId,
                *gun.compatibleAmmunitionDefinitionId, std::nullopt));
            auto &profile = WeaponHandlingTestAccess::profile(session);
            const auto weapon = *session.activeAlphaWeapon();
            const auto rig = equippedAsset(profile, EquipmentSlotKind::ChestRig);
            ASSERT_TRUE(rig);
            const auto pocket = ProfileContainerId::compartment(*rig, 0);
            const auto &mag = content.item(magazineId);
            const auto fit = findFirstProfileFit(profile, content, pocket, mag, ItemOrientation::Degrees0);
            ASSERT_TRUE(fit);
            const auto spare = profile.assets.create(mag, StoredAssetLocation{pocket, *fit});
            largest = std::max(largest, mag.magazineCapacity);
            for (unsigned i = 0; magazineRoundCount(profile, spare) < mag.magazineCapacity; ++i)
            {
                ASSERT_LT(i, 5U);
                if (i) ASSERT_TRUE(session.grantDeveloperRangeItem(*gun.compatibleAmmunitionDefinitionId));
                auto stacks = handlingAssets(profile, *gun.compatibleAmmunitionDefinitionId);
                ASSERT_FALSE(stacks.empty());
                ASSERT_TRUE(executeWeaponAmmo(profile, content, LoadMagazineCommand{spare, stacks.front(), 0},
                    {profile.revision, "fill-" + std::to_string(i)}).succeeded);
            }
            ASSERT_EQ(magazineRoundCount(profile, spare), mag.magazineCapacity);
            const auto original = installedMagazine(profile, weapon);
            ASSERT_TRUE(original);
            ASSERT_TRUE(executeWeaponAmmo(profile, content, InstallMagazineCommand{weapon, spare},
                {profile.revision, "insert"}).succeeded);
            ASSERT_EQ(installedMagazine(profile, weapon), spare);
            const auto fired = executeFireWeapon(profile, content, FireWeaponCommand{weapon},
                {profile.revision, "fire"});
            ASSERT_EQ(fired.result, WeaponAmmoResult::Fired);
            EXPECT_EQ(loaded(profile, weapon), mag.magazineCapacity);
            ASSERT_TRUE(executeWeaponAmmo(profile, content, InstallMagazineCommand{weapon, *original},
                {profile.revision, "replace"}).succeeded);
            EXPECT_EQ(magazineRoundCount(profile, spare),
                      mag.magazineCapacity - (gun.weaponUse->manualCycle ? 0U : 1U));
            EXPECT_TRUE(validateProfileState(profile, content).valid);
        }
    }
    EXPECT_EQ(largest, 200U);
}

TEST(GunAmmoTest, OneShellMakesDistinctBoundedFlightsOneImpulseAndRestorableDamage)
{
    for (const char *key : {"m870", "m1014", "s12k", "shotgun725"})
    {
        SCOPED_TRACE(key);
        const auto &use = *publishedContentRegistry().item(gunId(key)).weaponUse;
        ASSERT_EQ(use.pelletCount, 8U);
        WorldShootingRuntime shooting;
        shooting.configureWeapon(use);
        EnemyRoster<> enemies;
        auto input = trigger();
        input.aimWorldPosition = Vec2{1200, 1000};
        shooting.beginFrame(0.001F);
        shooting.updateAim(input, {1000, 1000}, {1, 0}, {4000, 4000}, 0.001F);
        static_cast<void>(shooting.advanceShots(input, 0.001F, {1000, 1000}, 52, false, false,
            {4000, 4000}, enemies, {}));
        EXPECT_EQ(shooting.shotFeedbackPresentationSnapshots().size(), 1U);
        ASSERT_EQ(shooting.logicalBallistics().size(), use.pelletCount);
        std::set<ShotId> ids;
        std::set<float> directions;
        int damage = 0;
        for (const auto &flight : shooting.logicalBallistics())
        {
            ids.insert(flight.shotId());
            directions.insert(flight.direction().y);
            damage += flight.damage();
            EXPECT_LE(std::abs(flight.direction().y / flight.direction().x) * 200.F,
                      shooting.accuracyProjection().worldRadius + .01F);
        }
        EXPECT_EQ(ids.size(), use.pelletCount);
        EXPECT_EQ(directions.size(), use.pelletCount);
        EXPECT_EQ(damage, use.baseDamage);
        WorldShootingRuntime restored;
        restored.configureWeapon(use);
        ASSERT_TRUE(restored.restoreCheckpoint(shooting.checkpoint()));
        EXPECT_EQ(restored.checkpoint(), shooting.checkpoint());
    }
}
