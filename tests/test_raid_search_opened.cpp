#include <gtest/gtest.h>

#include <algorithm>

#include "frontier_scene_projection.h"
#include "profile_ui_test_wait.h"

namespace
{
namespace frontier = raidline::frontier;

class RaidSearchOpenedTest : public testing::Test
{
protected:
    GameSession session;
    const ContentRegistry &content = publishedContentRegistry();
    AssetInstanceId box{}, bag{}, first{}, last{};
    ContentRect officeExit{};
    static constexpr Vec2 desk{410, 190};

    void move(Vec2 center)
    {
        auto &player = const_cast<Player &>(session.world().player());
        const float half = player.size() * .5F;
        ASSERT_TRUE(player.setPosition({center.x - half, center.y - half}));
    }

    void useDoor(ContentRect door)
    {
        ASSERT_NO_FATAL_FAILURE(move({door.position.x + door.size.x * .5F, door.position.y + door.size.y * .5F}));
        GameplayInput enter;
        enter.interactJustPressed = true;
        session.update(enter, 0.F);
    }

    void SetUp() override
    {
        ASSERT_TRUE(session.startNewProfile("raid-search-opened"));
        auto &profile = const_cast<ProfileState &>(session.profile());
        bag = profile.assets.create(content.item(ItemDefinitionId{"item.container.backpack_expedition"}),
                                    EquippedAssetLocation{EquipmentSlotKind::Backpack});
        ASSERT_TRUE(session.deployAlpha(9917, kFreightCrateMapId));
        ASSERT_TRUE(profile.pendingRaid);
        const auto &rooms = profile.pendingRaid->interiors;
        const auto office = std::ranges::find_if(rooms, [](const auto &room) { return room.id == kRaidPickBoxOffice; });
        ASSERT_NE(office, rooms.end());
        officeExit = office->interiorExit;
        ASSERT_NO_FATAL_FAILURE(useDoor(office->exteriorEntrance));
        ASSERT_EQ(session.world().activeRaidSpaceId(), kRaidPickBoxOffice);
        ASSERT_NO_FATAL_FAILURE(move(desk));
        session.update({}, 0.F);
        for (auto id : session.raidSearchTargets())
            if (const auto body = frontier::box(session, id); body && body->kind == frontier::BoxKind::Storage)
                box = id;
        ASSERT_NE(box, 0U);
        const auto items = assetsInContainer(profile, ProfileContainerId::compartment(box, 0));
        ASSERT_EQ(items.size(), 2U);
        first = items.front()->instanceId;
        last = items.back()->instanceId;
    }

    void withdraw(AssetInstanceId id, const char *transaction, bool beforeOpening = false)
    {
        auto &profile = const_cast<ProfileState &>(session.profile());
        const auto *item = profile.assets.find(id);
        ASSERT_NE(item, nullptr);
        const auto backpack = ProfileContainerId::compartment(bag, 0);
        const auto fit = findFirstProfileFit(profile, content, backpack, content.item(item->definitionId), item->orientation);
        ASSERT_TRUE(fit);
        const InventoryMoveCommand take{id, 0, {backpack, *fit}, item->orientation};
        if (beforeOpening)
        {
            // Populate an initially empty fixture without creating a search receipt.
            const RaidSceneContainerAccess access{box, kRaidPickBoxOffice, desk,
                session.world().raidObservation(), session.world().raidObservationKey()};
            ASSERT_TRUE(executeInventory(profile, content, take, {profile.revision, transaction}, &access).succeeded);
        }
        else
            ASSERT_TRUE(session.executeRaidSceneContainerInventory(box, take, transaction).succeeded);
    }

    void expectState(frontier::SearchState state, bool takenEmpty)
    {
        const auto prompt = frontier::SearchTargets{session}.prompt(box, true);
        ASSERT_TRUE(prompt);
        EXPECT_EQ(prompt->state, state);
        EXPECT_EQ(session.raidSearchOpened(box), state != frontier::SearchState::Unsearched);
        EXPECT_EQ(session.raidSearchEmptiedByTransfer(box), takenEmpty);
    }
};

TEST_F(RaidSearchOpenedTest, ImmediateCloseCountsAsOpenedWithoutRevealingAnything)
{
    const auto before = profileStateFingerprint(session.profile());
    expectState(frontier::SearchState::Unsearched, false);
    session.beginRaidSearch(box);
    session.endRaidSearch();
    expectState(frontier::SearchState::Incomplete, false);
    EXPECT_FALSE(session.raidSearchKnown(first));
    EXPECT_FALSE(session.raidSearchKnown(last));
    EXPECT_EQ(before, profileStateFingerprint(session.profile()));
    EXPECT_FALSE(frontier::SearchTargets{session}.prompt(box, false));
}

TEST_F(RaidSearchOpenedTest, OnlySuccessfulLastWithdrawalMarksEmptyAndSettlementClearsIt)
{
    const auto &profile = session.profile();
    const auto original = std::get<StoredAssetLocation>(profile.assets.find(first)->location);
    session.beginRaidSearch(box);
    session.advanceRaidSearch(5.F);
    expectState(frontier::SearchState::Remaining, false);
    ASSERT_NO_FATAL_FAILURE(withdraw(first, "take-first"));
    expectState(frontier::SearchState::Remaining, false);
    const InventoryMoveCommand rejected{last, 0, {ProfileContainerId::compartment(bag, 0), {99, 99}}};
    EXPECT_FALSE(session.executeRaidSceneContainerInventory(box, rejected, "blocked").succeeded);
    expectState(frontier::SearchState::Remaining, false);
    ASSERT_NO_FATAL_FAILURE(withdraw(last, "take-last"));
    expectState(frontier::SearchState::Empty, true);
    session.endRaidSearch();
    const InventoryMoveCommand deposit{first, 0, original, profile.assets.find(first)->orientation};
    EXPECT_FALSE(session.executeRaidSceneContainerInventory(box, deposit, "closed-root").succeeded);
    expectState(frontier::SearchState::Empty, true);
    session.beginRaidSearch(box);
    expectState(frontier::SearchState::Empty, true);
    ASSERT_TRUE(session.executeRaidSceneContainerInventory(box, deposit, "refill").succeeded);
    expectState(frontier::SearchState::Remaining, false);
    ASSERT_NO_FATAL_FAILURE(withdraw(first, "withdraw-refill"));
    expectState(frontier::SearchState::Empty, true);
    session.endRaidSearch();

    ASSERT_NO_FATAL_FAILURE(useDoor(officeExit));
    ASSERT_TRUE(session.world().inOutdoorRaidSpace());
    EXPECT_TRUE(session.raidSearchEmptiedByTransfer(box));
    EXPECT_FALSE(frontier::SearchTargets{session}.prompt(box, true));
    const auto exit = session.world().extractionPoint().bounds();
    ASSERT_NO_FATAL_FAILURE(move({exit.position.x + exit.size.x * .5F, exit.position.y + exit.size.y * .5F}));
    session.update({}, 3.1F);
    ASSERT_TRUE(waitForProfileUiDurability(session));
    ASSERT_EQ(session.state(), GameSessionState::BetweenRaids);
    EXPECT_FALSE(session.raidSearchOpened(box));
    EXPECT_FALSE(session.raidSearchEmptiedByTransfer(box));
    EXPECT_FALSE(session.raidSearchComplete(box));
    ASSERT_TRUE(session.deployAlpha(9917, kFreightCrateMapId));
    EXPECT_FALSE(session.raidSearchOpened(box));
    EXPECT_FALSE(session.raidSearchEmptiedByTransfer(box));
}

TEST_F(RaidSearchOpenedTest, OrdinaryBayStorageTracksFirstOpenAndLastTakeWithoutOfficeArt)
{
    ASSERT_NO_FATAL_FAILURE(useDoor(officeExit));
    const auto &profile = session.profile();
    const auto &rooms = profile.pendingRaid->interiors;
    const auto bay = std::ranges::find_if(rooms, [](const auto &r) { return r.id == kFreightCrateSpaceId; });
    ASSERT_NE(bay, rooms.end());
    ASSERT_NO_FATAL_FAILURE(useDoor(bay->exteriorEntrance));
    ASSERT_EQ(session.world().activeRaidSpaceId(), kFreightCrateSpaceId);
    box = 0;
    for (const auto &[id, asset] : profile.assets.records())
    {
        const auto *root = std::get_if<RaidSceneContainerAssetLocation>(&asset.location);
        if (!root || root->spaceId != kFreightCrateSpaceId || session.isRaidFreightCrate(id)) continue;
        box = id;
        ASSERT_NO_FATAL_FAILURE(move(root->position));
        break;
    }
    ASSERT_NE(box, 0U);
    session.update({}, 0.F);
    ASSERT_TRUE(session.canOpenRaidSceneContainer(box));
    EXPECT_FALSE(frontier::box(session, box));
    EXPECT_FALSE(session.raidSearchOpened(box));
    session.beginRaidSearch(box);
    session.endRaidSearch();
    EXPECT_TRUE(session.raidSearchOpened(box));
    EXPECT_FALSE(session.raidSearchComplete(box));
    EXPECT_FALSE(session.raidSearchEmptiedByTransfer(box));
    session.beginRaidSearch(box);
    session.advanceRaidSearch(5.F);
    ASSERT_TRUE(session.raidSearchComplete(box));
    const auto items = assetsInContainer(profile, ProfileContainerId::compartment(box, 0));
    ASSERT_EQ(items.size(), 2U);
    const auto a = items.front()->instanceId;
    const auto b = items.back()->instanceId;
    ASSERT_NO_FATAL_FAILURE(withdraw(a, "take-bay-a"));
    EXPECT_FALSE(session.raidSearchEmptiedByTransfer(box));
    ASSERT_NO_FATAL_FAILURE(withdraw(b, "take-bay-b"));
    session.endRaidSearch();
    EXPECT_TRUE(session.raidSearchOpened(box));
    EXPECT_TRUE(session.raidSearchEmptiedByTransfer(box));
}

TEST_F(RaidSearchOpenedTest, InitiallyEmptyStaysUnmarkedUntilRefilledAndTaken)
{
    const auto &profile = session.profile();
    const auto original = std::get<StoredAssetLocation>(profile.assets.find(first)->location);
    ASSERT_NO_FATAL_FAILURE(withdraw(first, "fixture-first", true));
    ASSERT_NO_FATAL_FAILURE(withdraw(last, "fixture-last", true));
    expectState(frontier::SearchState::Unsearched, false);
    session.beginRaidSearch(box);
    session.endRaidSearch();
    session.beginRaidSearch(box);
    expectState(frontier::SearchState::Empty, false);
    const InventoryMoveCommand deposit{first, 0, original, profile.assets.find(first)->orientation};
    ASSERT_TRUE(session.executeRaidSceneContainerInventory(box, deposit, "put-back").succeeded);
    expectState(frontier::SearchState::Remaining, false);
    ASSERT_NO_FATAL_FAILURE(withdraw(first, "withdraw-again"));
    expectState(frontier::SearchState::Empty, true);
}
}
