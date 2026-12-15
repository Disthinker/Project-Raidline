#include <gtest/gtest.h>

#include <algorithm>

#include "alpha_content_ids.h"
#include "frontier_scene_projection.h"
#include "game_session.h"
#include "save_repository.h"

namespace
{
class RaidSearchLockTest : public testing::Test
{
protected:
    GameSession session;
    const ContentRegistry &content = publishedContentRegistry();
    AssetInstanceId box{}, freight{}, tool{};
    GameplayInput aim;

    void move(Vec2 center)
    {
        auto &player = const_cast<Player &>(session.world().player());
        const float half = player.size() * .5F;
        ASSERT_TRUE(player.setPosition({center.x - half, center.y - half}));
    }

    void deploy(const ItemDefinitionId *carry = nullptr, std::uint64_t seed = 9917,
                const RaidSpaceDefinitionId &space = kRaidPickBoxOffice)
    {
        ASSERT_TRUE(session.startNewProfile("search-locks"));
        auto &profile = const_cast<ProfileState &>(session.profile());
        if (carry)
        {
            const auto &assets = profile.assets.records();
            const auto bag = std::ranges::find_if(assets, [](const auto &entry) {
                return entry.second.definitionId == alpha_content::backpack;
            });
            ASSERT_NE(bag, assets.end());
            const auto bagId = bag->first;
            ASSERT_TRUE(executeInventory(profile, content, InventoryEquipCommand{bagId, EquipmentSlotKind::Backpack},
                {profile.revision, "equip-search-bag"}).succeeded);
            const auto storage = ProfileContainerId::compartment(bagId, 0);
            const auto &item = content.item(*carry);
            const auto cell = findFirstProfileFit(profile, content, storage, item, ItemOrientation::Degrees0);
            ASSERT_TRUE(cell);
            tool = profile.assets.create(item, StoredAssetLocation{storage, *cell});
        }

        ASSERT_TRUE(session.deployAlpha(seed, kFreightCrateMapId)) << session.persistenceMessage();
        ASSERT_TRUE(session.profile().pendingRaid);
        const auto &raid = *session.profile().pendingRaid;
        ASSERT_TRUE(raid.pickBox && raid.sealedFreightCrate);
        box = raid.pickBox->containerAssetId;
        freight = raid.sealedFreightCrate->containerAssetId;
        ASSERT_NE(box, freight);
        ASSERT_TRUE(raid.credentialExtraction);
        const auto &document = raid.credentialExtraction->definition;
        const float dx = document.investigationPoint.x - kRaidPickBoxPosition.x;
        const float dy = document.investigationPoint.y - kRaidPickBoxPosition.y;
        const float spacing = document.investigationRadius + 72.F;
        ASSERT_GT(dx*dx + dy*dy, spacing*spacing);
        const auto room = std::ranges::find_if(raid.interiors, [&](const auto &r) { return r.id == space; });
        ASSERT_NE(room, raid.interiors.end());
        const auto &portal = room->exteriorEntrance;
        ASSERT_NO_FATAL_FAILURE(move({portal.position.x + portal.size.x * .5F,
                                      portal.position.y + portal.size.y * .5F}));
        GameplayInput enter;
        enter.interactJustPressed = true;
        session.update(enter, 0.F);
        ASSERT_EQ(session.world().activeRaidSpaceId(), space);
        for (const auto &enemy : session.world().enemies())
            static_cast<void>(const_cast<Enemy &>(enemy).takeDamage(enemy.maxHealth()));
        session.update({}, 0.F);

        const auto target = space == kRaidPickBoxOffice ? box : freight;
        const auto *asset = session.profile().assets.find(target);
        ASSERT_NE(asset, nullptr);
        const auto point = std::get<RaidSceneContainerAssetLocation>(asset->location).position;
        ASSERT_NO_FATAL_FAILURE(move({point.x - 50.F, point.y}));
        aim.aimWorldPosition = point;
        aim.aimWorldBounds = Rect{{}, session.world().raidSpaceWorldSize()};
        session.update(aim, 0.F);
        session.focusRaidSearch(target);
        const auto lock = session.raidFreightUnlock();
        ASSERT_TRUE(lock);
        ASSERT_EQ(lock->containerAssetId, target);
    }

    void hold(unsigned steps, bool press = true)
    {
        auto input = aim;
        input.interactPressed = true;
        input.interactJustPressed = press;
        for (unsigned step = 0; step < steps; ++step)
        {
            session.update(input, .125F);
            input.interactJustPressed = false;
        }
    }

    const RaidPickBoxSnapshot &pick() const { return *session.profile().pendingRaid->pickBox; }

    void checkStoredState() const
    {
        const auto &profile = session.profile();
        const auto reload = deserializeProfileEnvelope(serializeProfileEnvelope(profile, content.contentVersion()), content);
        ASSERT_TRUE(reload.profile) << reload.message;
        ASSERT_TRUE(reload.profile->pendingRaid && reload.profile->pendingRaid->pickBox);
        const auto &saved = *reload.profile->pendingRaid->pickBox;
        EXPECT_EQ(saved.containerAssetId, box);
        EXPECT_EQ(saved.attempts, pick().attempts);
        EXPECT_EQ(saved.unlocked, pick().unlocked);
        EXPECT_EQ(profileStateFingerprint(*reload.profile), profileStateFingerprint(profile));
    }
};

namespace frontier = raidline::frontier;

TEST_F(RaidSearchLockTest, OfficeIdentityAndLidFollowFirstSearchNotTheUnlockTimer)
{
    ASSERT_NO_FATAL_FAILURE(deploy(&kRaidLockpickId));
    auto body = frontier::box(session, box);
    ASSERT_TRUE(body);
    EXPECT_EQ(body->kind, frontier::BoxKind::Lockbox);
    EXPECT_FALSE(body->lidOpen());
    const auto hint = frontier::SearchTargets{session}.prompt(box, true);
    ASSERT_TRUE(hint);
    EXPECT_EQ(hint->requirement, frontier::Requirement::Lockpick);
    EXPECT_FALSE(hint->missing);
    EXPECT_EQ(hint->state, frontier::SearchState::Locked);
    for (unsigned attempt = 0; attempt < 12 && !pick().unlocked; ++attempt)
    {
        session.update(aim, 0.F);
        hold(31);
        body = frontier::box(session, box);
        ASSERT_TRUE(body);
        EXPECT_FALSE(body->lidOpen());
        hold(1, false);
    }
    ASSERT_TRUE(pick().unlocked);
    EXPECT_EQ(session.takeOpenedRaidFreightCrate(), box);
    body = frontier::box(session, box);
    ASSERT_TRUE(body);
    EXPECT_EQ(body->kind, frontier::BoxKind::Lockbox);
    EXPECT_EQ(body->state, frontier::SearchState::Unsearched);
    EXPECT_FALSE(body->lidOpen());
    session.beginRaidSearch(box);
    body = frontier::box(session, box);
    ASSERT_TRUE(body);
    EXPECT_TRUE(body->lidOpen());
    EXPECT_TRUE(body->searching);
    session.advanceRaidSearch(2.F);
    body = frontier::box(session, box);
    ASSERT_TRUE(body);
    EXPECT_EQ(body->kind, frontier::BoxKind::Lockbox);
    EXPECT_EQ(body->state, frontier::SearchState::Remaining);
    EXPECT_TRUE(assetIsCarried(session.profile(), tool));
    ASSERT_NO_FATAL_FAILURE(checkStoredState());
}

TEST_F(RaidSearchLockTest, SealedIdentitySurvivesOpeningWithACarriedKey)
{
    ASSERT_NO_FATAL_FAILURE(deploy(&kFreightCrateKeyId, 9917, kFreightCrateSpaceId));
    auto hint = frontier::SearchTargets{session}.prompt(freight, true);
    ASSERT_TRUE(hint);
    EXPECT_EQ(hint->state, frontier::SearchState::Locked);
    EXPECT_EQ(hint->requirement, frontier::Requirement::FreightKey);
    EXPECT_FALSE(hint->missing);
    hold(15);
    EXPECT_FALSE(session.canOpenRaidSceneContainer(freight));
    hold(1, false);
    ASSERT_EQ(session.takeOpenedRaidFreightCrate(), freight);
    ASSERT_TRUE(session.canOpenRaidSceneContainer(freight));
    session.beginRaidSearch(freight);
    session.advanceRaidSearch(2.F);
    auto body = frontier::box(session, freight);
    ASSERT_TRUE(body);
    EXPECT_EQ(body->kind, frontier::BoxKind::SealedFreight);
    EXPECT_EQ(body->state, frontier::SearchState::Remaining);
    EXPECT_TRUE(body->lidOpen());
    EXPECT_TRUE(raidFreightCrateKeyCarried(session.profile()));
    ASSERT_NO_FATAL_FAILURE(checkStoredState());
}

TEST_F(RaidSearchLockTest, OfficeTargetsStayDistanceOrderedWhileFocusSelectsTheFurtherBox)
{
    ASSERT_NO_FATAL_FAILURE(deploy());
    // Both targets lie within 72 units. The desk at (410,190) is nearer.
    ASSERT_NO_FATAL_FAILURE(move({360, 148}));
    aim.aimWorldPosition = Vec2{410, 146};
    session.update(aim, 0.F);
    const auto targets = session.raidSearchTargets();
    ASSERT_EQ(targets.size(), 2U);
    const auto desk = targets.front();
    EXPECT_EQ(targets.back(), box);
    const frontier::SearchTargets visible{session};
    EXPECT_EQ(visible.ids, targets);
    EXPECT_FALSE(visible.prompt(box, false));
    EXPECT_FALSE(visible.prompt(desk, false));
    const auto lower = visible.prompt(desk, true);
    const auto upper = visible.prompt(box, true);
    ASSERT_TRUE(lower && upper);
    EXPECT_EQ(lower->state, frontier::SearchState::Unsearched);
    EXPECT_EQ(upper->state, frontier::SearchState::Locked);
    EXPECT_EQ(lower->requirement, frontier::Requirement::None);
    EXPECT_TRUE(upper->missing);
    EXPECT_TRUE(session.isRaidPickBox(box));
    EXPECT_FALSE(session.isRaidPickBox(desk));
    session.focusRaidSearch(desk);
    EXPECT_EQ(session.nearbyRaidSceneContainer(), desk);
    EXPECT_FALSE(session.raidFreightUnlock());
    session.focusRaidSearch(box);
    EXPECT_EQ(session.raidSearchTargets(), targets);
    EXPECT_FALSE(session.nearbyRaidSceneContainer());
    const auto lock = session.raidFreightUnlock();
    ASSERT_TRUE(lock);
    EXPECT_EQ(lock->containerAssetId, box);
    EXPECT_FALSE(lock->hasKey);
    hold(32);
    EXPECT_EQ(pick().attempts, 0U);
    EXPECT_FALSE(session.canOpenRaidSceneContainer(box));
}

TEST_F(RaidSearchLockTest, FreightKeyCannotPickOfficeBox)
{
    ASSERT_NO_FATAL_FAILURE(deploy(&kFreightCrateKeyId));
    EXPECT_TRUE(raidFreightCrateKeyCarried(session.profile()));
    EXPECT_FALSE(session.raidLockpickCarried());
    const auto hint = frontier::SearchTargets{session}.prompt(box, true);
    ASSERT_TRUE(hint);
    EXPECT_EQ(hint->requirement, frontier::Requirement::Lockpick);
    EXPECT_TRUE(hint->missing);
    hold(32);
    EXPECT_FALSE(pick().unlocked);
    EXPECT_EQ(pick().attempts, 0U);
    EXPECT_FALSE(session.takeOpenedRaidFreightCrate());
    EXPECT_TRUE(assetIsCarried(session.profile(), tool));
}

TEST_F(RaidSearchLockTest, LockpickCannotOpenTheSealedFreightCrate)
{
    ASSERT_NO_FATAL_FAILURE(deploy(&kRaidLockpickId, 9917, kFreightCrateSpaceId));
    EXPECT_TRUE(session.raidLockpickCarried());
    EXPECT_FALSE(raidFreightCrateKeyCarried(session.profile()));
    const auto hint = frontier::SearchTargets{session}.prompt(freight, true);
    ASSERT_TRUE(hint);
    EXPECT_EQ(hint->requirement, frontier::Requirement::FreightKey);
    EXPECT_TRUE(hint->missing);
    hold(32);
    EXPECT_FALSE(session.profile().pendingRaid->sealedFreightCrate->unlocked);
    EXPECT_FALSE(session.canOpenRaidSceneContainer(freight));
    EXPECT_FALSE(session.takeOpenedRaidFreightCrate());
    EXPECT_EQ(pick().attempts, 0U);
}

TEST_F(RaidSearchLockTest, ReleaseAndFailureRequireANewFourSecondHoldAndPreserveTheTool)
{
    // Exercise real outcomes without copying the random stream into the test.
    for (unsigned seed = 9917; seed < 9941; ++seed)
    {
        SCOPED_TRACE(seed);
        ASSERT_NO_FATAL_FAILURE(deploy(&kRaidLockpickId, seed));
        hold(16);
        ASSERT_TRUE(session.raidFreightUnlock());
        EXPECT_FLOAT_EQ(session.raidFreightUnlock()->progress, .5F);
        session.update(aim, 0.F);
        hold(16, false);
        EXPECT_EQ(pick().attempts, 0U);
        ASSERT_TRUE(session.raidFreightUnlock());
        EXPECT_FLOAT_EQ(session.raidFreightUnlock()->progress, 0.F);
        session.update(aim, 0.F);
        hold(31);
        EXPECT_EQ(pick().attempts, 0U);
        hold(1, false);
        ASSERT_EQ(pick().attempts, 1U);
        if (pick().unlocked) continue;

        EXPECT_GT(session.raidPickFailureSeconds(), 0.F);
        EXPECT_FALSE(session.takeOpenedRaidFreightCrate());
        ASSERT_NO_FATAL_FAILURE(checkStoredState());
        hold(32, false);
        EXPECT_EQ(pick().attempts, 1U);
        EXPECT_FALSE(session.canOpenRaidSceneContainer(box));
        for (unsigned attempt = 2; attempt <= 12 && !pick().unlocked; ++attempt)
        {
            session.update(aim, 0.F);
            hold(31);
            ASSERT_EQ(pick().attempts, attempt - 1);
            ASSERT_TRUE(session.raidFreightUnlock());
            EXPECT_FLOAT_EQ(session.raidFreightUnlock()->progress, 31.F / 32.F);
            hold(1, false);
            ASSERT_EQ(pick().attempts, attempt);
        }
        ASSERT_TRUE(pick().unlocked);
        EXPECT_EQ(session.takeOpenedRaidFreightCrate(), box);
        EXPECT_FALSE(session.takeOpenedRaidFreightCrate());
        EXPECT_TRUE(session.canOpenRaidSceneContainer(box));
        EXPECT_EQ(session.nearbyRaidSceneContainer(), box);
        ASSERT_TRUE(assetIsCarried(session.profile(), tool));
        EXPECT_EQ(session.profile().assets.find(tool)->quantity, 1U);
        EXPECT_FALSE(session.profile().pendingRaid->sealedFreightCrate->unlocked);
        ASSERT_NO_FATAL_FAILURE(checkStoredState());
        return;
    }
    FAIL() << "No failed lockpick attempt in the fixed deployment set";
}

TEST_F(RaidSearchLockTest, RejectsTamperedLocksButReadsAnOfficeWithLegacyGroundLoot)
{
    ASSERT_NO_FATAL_FAILURE(deploy());
    auto legacy = session.profile();
    auto &raid = *legacy.pendingRaid;
    raid.pickBox->unlocked = true;
    EXPECT_FALSE(validateProfileState(legacy, content).valid);
    raid.pickBox->unlocked = false;
    raid.pickBox->containerAssetId = freight;
    EXPECT_FALSE(validateProfileState(legacy, content).valid);
    raid.pickBox.reset();
    EXPECT_FALSE(validateProfileState(legacy, content).valid);

    // A pre-lockbox raid kept this exact roll on the floor.
    const auto roll = std::ranges::find_if(raid.loot, [&](const auto &loot) {
        return loot.sceneContainerAssetId == box;
    });
    ASSERT_NE(roll, raid.loot.end());
    const auto id = roll->assetId;
    const auto ground = RaidGroundAssetLocation{raid.raidId, roll->slotIndex};
    legacy.assets.findMutable(id)->location = ground;
    roll->sceneContainerAssetId = 0;
    ASSERT_TRUE(legacy.assets.erase(box));
    const auto reload = deserializeProfileEnvelope(serializeProfileEnvelope(legacy, content.contentVersion()), content);
    ASSERT_TRUE(reload.profile) << reload.message;
    ASSERT_TRUE(reload.profile->pendingRaid);
    EXPECT_FALSE(reload.profile->pendingRaid->pickBox);
    ASSERT_TRUE(reload.profile->pendingRaid->sealedFreightCrate);
    EXPECT_EQ(reload.profile->pendingRaid->sealedFreightCrate->containerAssetId, freight);
    ASSERT_NE(reload.profile->assets.find(id), nullptr);
    EXPECT_EQ(std::get<RaidGroundAssetLocation>(reload.profile->assets.find(id)->location), ground);
}
} // namespace
