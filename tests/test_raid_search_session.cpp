#include <gtest/gtest.h>

#include <algorithm>
#include <string>

#include "alpha_content_ids.h"
#include "frontier_scene_projection.h"
#include "game_session.h"

namespace
{
TEST(RaidSearchSessionTest, DurationUsesFiveTiersWithoutPricingQuestKeysAsJunk)
{
    const auto &content = publishedContentRegistry();
    EXPECT_FLOAT_EQ(RaidSearch::itemSeconds(content.item(alpha_content::bandage)), .30F);
    EXPECT_FLOAT_EQ(RaidSearch::itemSeconds(content.item(alpha_content::lootCola)), .45F);
    EXPECT_FLOAT_EQ(RaidSearch::itemSeconds(content.item(ItemDefinitionId{"item.loot.cleaning_supplies"})), .60F);
    EXPECT_FLOAT_EQ(RaidSearch::itemSeconds(content.item(alpha_content::lootElectronics)), .85F);
    EXPECT_FLOAT_EQ(RaidSearch::itemSeconds(content.item(kFreightCrateKeyId)), .85F);
    EXPECT_FLOAT_EQ(RaidSearch::itemSeconds(content.item(kFreightCrateSupplyId)), 1.20F);
}

TEST(RaidSearchSessionTest, RepricingAnyDefinitionCannotChangeRecognitionTime)
{
    const auto &content = publishedContentRegistry();
    for (auto item : content.items())
    {
        SCOPED_TRACE(item.definitionId.value());
        const auto duration = RaidSearch::itemSeconds(item);
        EXPECT_TRUE(duration == .30F || duration == .45F || duration == .60F || duration == .85F || duration == 1.20F);
        for (const auto price : {0U, 11U, 21U, 35U, 70U, 900U})
        {
            item.marketBuyPrice = price * 2U;
            item.marketRecyclePrice = price;
            EXPECT_FLOAT_EQ(RaidSearch::itemSeconds(item), duration);
        }
    }
    EXPECT_FLOAT_EQ(RaidSearch::itemSeconds(content.item(ItemDefinitionId{"item.loot.sealed_water"})), .30F);
    EXPECT_FLOAT_EQ(RaidSearch::itemSeconds(content.item(ItemDefinitionId{"item.loot.canned_meal"})), .45F);
}

class RaidSearchOfficeTest : public testing::Test
{
protected:
    GameSession session;
    AssetInstanceId box{}, locked{}, bag{}, first{}, second{};
    static constexpr Vec2 desk{410, 190};

    void stand(Vec2 center)
    {
        auto &player = const_cast<Player &>(session.world().player());
        const float half = player.size() * .5F;
        ASSERT_TRUE(player.setPosition({center.x - half, center.y - half}));
        session.update({}, 0.F);
    }

    void SetUp() override
    {
        ASSERT_TRUE(session.startNewProfile("rummage"));
        auto &profile = const_cast<ProfileState &>(session.profile());
        bag = profile.assets.create(publishedContentRegistry().item(ItemDefinitionId{"item.container.backpack_expedition"}),
                                    EquippedAssetLocation{EquipmentSlotKind::Backpack});
        ASSERT_TRUE(session.deployAlpha(9917, MapDefinitionId{"map.raid.frontier_exchange"}));
        ASSERT_TRUE(profile.pendingRaid);
        ASSERT_TRUE(profile.pendingRaid->pickBox);
        locked = profile.pendingRaid->pickBox->containerAssetId;
        const auto &rooms = profile.pendingRaid->interiors;
        const auto office = std::ranges::find_if(rooms, [](const auto &room) { return room.id == kRaidPickBoxOffice; });
        ASSERT_NE(office, rooms.end());
        const auto door = office->exteriorEntrance;
        ASSERT_NO_FATAL_FAILURE(stand({door.position.x + door.size.x * .5F, door.position.y + door.size.y * .5F}));
        GameplayInput enter;
        enter.interactJustPressed = true;
        session.update(enter, 0.F);
        ASSERT_EQ(session.world().activeRaidSpaceId(), kRaidPickBoxOffice);
        ASSERT_NO_FATAL_FAILURE(stand(desk));
        for (const auto &[id, asset] : profile.assets.records())
            if (const auto *loc = std::get_if<RaidSceneContainerAssetLocation>(&asset.location);
                loc && loc->spaceId == kRaidPickBoxOffice && loc->position.x == desk.x && loc->position.y == desk.y)
                box = id;
        ASSERT_NE(box, 0U);
        ASSERT_NE(box, locked);
        ASSERT_TRUE(session.raidSceneContainerAvailable(box));
        const auto grid = ProfileContainerId::compartment(box, 0);
        const auto items = assetsInContainer(profile, grid);
        ASSERT_EQ(items.size(), 2U);
        const auto topLeft = profileAssetAtCell(profile, publishedContentRegistry(), grid, {0, 0});
        ASSERT_TRUE(topLeft);
        first = *topLeft;
        second = items.front()->instanceId == first ? items.back()->instanceId : items.front()->instanceId;
    }

    float duration(AssetInstanceId id) const
    {
        return RaidSearch::itemSeconds(publishedContentRegistry().item(session.profile().assets.find(id)->definitionId));
    }
};

namespace frontier = raidline::frontier;

TEST(RaidSearchSessionTest, ExchangeEnvironmentDoesNotApplyAtBaseOrOnOtherMaps)
{
    GameSession session;
    ASSERT_TRUE(session.startNewProfile("exchange-scope"));
    EXPECT_FALSE(frontier::environment(session, 15.F));
    ASSERT_TRUE(session.deployAlpha(9917, MapDefinitionId{"map.raid.hospital_district"}));
    ASSERT_TRUE(session.world().inOutdoorRaidSpace());
    EXPECT_FALSE(frontier::environment(session, 15.F));
}

TEST_F(RaidSearchOfficeTest, LidSurvivesInterruptionAndContentsFollowCommittedMoves)
{
    using enum frontier::SearchState;
    const auto before = profileStateFingerprint(session.profile());
    auto view = frontier::box(session, box);
    ASSERT_TRUE(view);
    EXPECT_EQ(view->kind, frontier::BoxKind::Storage);
    EXPECT_FLOAT_EQ(view->bounds.position.x + view->bounds.size.x * .5F, desk.x);
    EXPECT_FLOAT_EQ(view->bounds.position.y + view->bounds.size.y * .5F, desk.y);
    EXPECT_FLOAT_EQ(view->bounds.size.x, 48.F);
    EXPECT_FLOAT_EQ(view->bounds.size.y, 36.F);
    EXPECT_FALSE(view->lidOpen());
    EXPECT_EQ(view->state, Unsearched);
    EXPECT_FALSE(frontier::box(session, first));
    EXPECT_FALSE(frontier::box(session, bag));
    EXPECT_FALSE(frontier::box(session, 0));
    session.beginRaidSearch(box);
    view = frontier::box(session, box);
    ASSERT_TRUE(view);
    EXPECT_TRUE(view->lidOpen());
    EXPECT_TRUE(view->searching);
    EXPECT_EQ(view->state, Incomplete);
    session.advanceRaidSearch(duration(first) + .1F);
    session.endRaidSearch();
    view = frontier::box(session, box);
    ASSERT_TRUE(view);
    EXPECT_TRUE(view->lidOpen());
    EXPECT_FALSE(view->searching);
    EXPECT_EQ(view->state, Incomplete);
    const auto interrupted = frontier::SearchTargets{session}.prompt(box, true);
    ASSERT_TRUE(interrupted);
    EXPECT_EQ(interrupted->state, Incomplete);
    EXPECT_EQ(before, profileStateFingerprint(session.profile()));

    session.beginRaidSearch(box);
    EXPECT_EQ(session.raidSearchCurrent(), second);
    EXPECT_FLOAT_EQ(session.raidSearchElapsed(), 0.F);
    EXPECT_TRUE(session.raidSearchKnown(first));
    EXPECT_FALSE(session.raidSearchKnown(second));
    session.advanceRaidSearch(duration(second));
    view = frontier::box(session, box);
    ASSERT_TRUE(view);
    EXPECT_EQ(view->state, Remaining);
    EXPECT_FALSE(view->searching);

    const auto &profile = session.profile();
    const auto original = std::get<StoredAssetLocation>(profile.assets.find(first)->location);
    const auto backpack = ProfileContainerId::compartment(bag, 0);
    const auto &content = publishedContentRegistry();
    for (const auto item : {first, second})
    {
        const auto &asset = *profile.assets.find(item);
        const auto fit = findFirstProfileFit(profile, content, backpack, content.item(asset.definitionId), asset.orientation);
        ASSERT_TRUE(fit);
        const InventoryMoveCommand take{item, 0, {backpack, *fit}, asset.orientation};
        ASSERT_TRUE(session.executeRaidSceneContainerInventory(box, take, "loot-" + std::to_string(item)).succeeded);
        view = frontier::box(session, box);
        ASSERT_TRUE(view);
        EXPECT_TRUE(view->lidOpen());
        EXPECT_EQ(view->state, item == first ? Remaining : Empty);
    }
    session.endRaidSearch();
    auto hint = frontier::SearchTargets{session}.prompt(box, true);
    ASSERT_TRUE(hint);
    EXPECT_EQ(hint->state, Empty);
    EXPECT_FALSE(frontier::SearchTargets{session}.prompt(box, false));
    const InventoryMoveCommand deposit{first, 0, original, profile.assets.find(first)->orientation};
    EXPECT_FALSE(session.executeRaidSceneContainerInventory(box, deposit, "not-open").succeeded);
    hint = frontier::SearchTargets{session}.prompt(box, true);
    ASSERT_TRUE(hint);
    EXPECT_EQ(hint->state, Empty);
    session.beginRaidSearch(box);
    ASSERT_TRUE(session.executeRaidSceneContainerInventory(box, deposit, "put-back").succeeded);
    session.endRaidSearch();
    hint = frontier::SearchTargets{session}.prompt(box, true);
    ASSERT_TRUE(hint);
    EXPECT_EQ(hint->state, Remaining);
    EXPECT_TRUE(session.raidSearchKnown(first));
    EXPECT_TRUE(session.raidSearchComplete(box));
}

TEST_F(RaidSearchOfficeTest, StreetOfficeAndBayUseTheirOwnWallsAndNeverShareSearchTargets)
{
    const auto &rooms = session.profile().pendingRaid->interiors;
    const auto portal = [&](const RaidSpaceDefinitionId &roomId, bool enter) {
        const auto found = std::ranges::find_if(rooms, [&](const auto &r) { return r.id == roomId; });
        ASSERT_NE(found, rooms.end());
        const auto doorway = enter ? found->exteriorEntrance : found->interiorExit;
        ASSERT_NO_FATAL_FAILURE(stand({doorway.position.x + doorway.size.x * .5F,
                                      doorway.position.y + doorway.size.y * .5F}));
        GameplayInput input;
        input.interactJustPressed = true;
        session.update(input, 0.F);
        ASSERT_EQ(session.world().inOutdoorRaidSpace(), !enter);
        if (enter) ASSERT_EQ(session.world().activeRaidSpaceId(), roomId);
    };
    ASSERT_TRUE(session.profile().pendingRaid->sealedFreightCrate);
    const auto freight = session.profile().pendingRaid->sealedFreightCrate->containerAssetId;
    const auto office = frontier::environment(session, 15.F);
    ASSERT_TRUE(office);
    EXPECT_FALSE(office->outdoors);
    EXPECT_FLOAT_EQ(office->wind, 0.F);
    EXPECT_EQ(office->space, kRaidPickBoxOffice.value());
    EXPECT_EQ(office->light, session.world().spaceLightEnvironment());
    EXPECT_EQ(&office->walls, &session.world().raidPresentationBlockers());
    EXPECT_FALSE(office->walls.hasLineOfSight({210,190}, desk));
    EXPECT_TRUE(office->walls.hasLineOfSight({360,190}, desk));
    EXPECT_FALSE(frontier::box(session, freight));
    session.beginRaidSearch(box);
    session.advanceRaidSearch(duration(first));
    session.endRaidSearch();
    ASSERT_NO_FATAL_FAILURE(stand({210,190}));
    const auto hidden = frontier::box(session, box);
    ASSERT_TRUE(hidden);
    EXPECT_FALSE(session.world().raidBoundsObservable(hidden->bounds));
    EXPECT_FALSE(frontier::SearchTargets{session}.prompt(box, true));
    EXPECT_FALSE(session.canOpenRaidSceneContainer(box));
    ASSERT_NO_FATAL_FAILURE(portal(kRaidPickBoxOffice, false));
    const auto street = frontier::environment(session, 15.F);
    ASSERT_TRUE(street);
    EXPECT_TRUE(street->outdoors);
    EXPECT_FLOAT_EQ(street->wind, 15.F);
    EXPECT_EQ(street->space, outdoorRaidSpaceId().value());
    EXPECT_EQ(&street->walls, &session.world().raidPresentationBlockers());
    EXPECT_FALSE(frontier::box(session, box));
    EXPECT_FALSE(frontier::box(session, locked));
    EXPECT_FALSE(frontier::box(session, freight));
    ASSERT_NO_FATAL_FAILURE(portal(kFreightCrateSpaceId, true));
    const auto bay = frontier::environment(session, 15.F);
    ASSERT_TRUE(bay);
    EXPECT_FALSE(bay->outdoors);
    EXPECT_FLOAT_EQ(bay->wind, 0.F);
    EXPECT_EQ(bay->space, kFreightCrateSpaceId.value());
    EXPECT_EQ(&bay->walls, &session.world().raidPresentationBlockers());
    EXPECT_FALSE(bay->walls.hasLineOfSight({220,100},{650,100}));
    EXPECT_FALSE(frontier::box(session, box));
    EXPECT_FALSE(frontier::SearchTargets{session}.prompt(freight, true));
    unsigned bayContainers = 0;
    for (const auto &[id, asset] : session.profile().assets.records())
    {
        const auto *root = std::get_if<RaidSceneContainerAssetLocation>(&asset.location);
        if (!root || root->spaceId != kFreightCrateSpaceId) continue;
        ++bayContainers;
        EXPECT_EQ(frontier::box(session, id).has_value(), id == freight);
    }
    EXPECT_EQ(bayContainers, 2U);
    ASSERT_NO_FATAL_FAILURE(portal(kFreightCrateSpaceId, false));
    ASSERT_NO_FATAL_FAILURE(portal(kRaidPickBoxOffice, true));
    ASSERT_NO_FATAL_FAILURE(stand(desk));
    const auto view = frontier::box(session, box);
    ASSERT_TRUE(view);
    EXPECT_EQ(view->state, frontier::SearchState::Incomplete);
    EXPECT_TRUE(view->lidOpen());
    session.beginRaidSearch(box);
    EXPECT_EQ(session.raidSearchCurrent(), second);
}

TEST_F(RaidSearchOfficeTest, CarriesExtraTimeButDiscardsOnlyActiveProgressWhenInterrupted)
{
    const auto fingerprint = profileStateFingerprint(session.profile());
    session.beginRaidSearch(box);
    EXPECT_EQ(session.raidSearchCurrent(), first);
    EXPECT_TRUE(session.raidSearchKnown(bag));
    EXPECT_FALSE(session.raidSearchKnown(second));
    session.advanceRaidSearch(duration(first) + .1F);
    EXPECT_TRUE(session.raidSearchKnown(first));
    EXPECT_EQ(session.raidSearchCurrent(), second);
    EXPECT_NEAR(session.raidSearchElapsed(), .1F, 1e-5F);
    session.endRaidSearch();
    session.advanceRaidSearch(5.F);
    session.beginRaidSearch(box);
    EXPECT_EQ(session.raidSearchCurrent(), second);
    EXPECT_FLOAT_EQ(session.raidSearchElapsed(), 0.F);
    session.advanceRaidSearch(.2F);
    ASSERT_NO_FATAL_FAILURE(stand({desk.x - 160.F, desk.y}));
    session.advanceRaidSearch(5.F);
    EXPECT_EQ(session.raidSearchCurrent(), 0U);
    EXPECT_FALSE(session.raidSearchKnown(second));
    ASSERT_NO_FATAL_FAILURE(stand(kRaidPickBoxPosition));
    session.beginRaidSearch(locked);
    session.advanceRaidSearch(5.F);
    EXPECT_FALSE(session.raidSearchOpened(locked));
    EXPECT_FALSE(session.raidSearchComplete(locked));
    ASSERT_NO_FATAL_FAILURE(stand(desk));
    session.beginRaidSearch(box);
    EXPECT_EQ(session.raidSearchCurrent(), second);
    session.advanceRaidSearch(duration(second));
    EXPECT_TRUE(session.raidSearchComplete(box));
    EXPECT_EQ(profileStateFingerprint(session.profile()), fingerprint);
}

TEST_F(RaidSearchOfficeTest, RejectsUnopenedAndClosedRootsEvenWhenWithinReach)
{
    const auto &profile = session.profile();
    const auto initial = profileStateFingerprint(profile);
    const InventoryMoveCommand take{first, 0, {ProfileContainerId::compartment(bag, 0), {0, 0}},
                                    profile.assets.find(first)->orientation};
    EXPECT_FALSE(session.queryRaidSceneContainerInventory(box, take).canCommit);
    EXPECT_FALSE(session.executeRaidSceneContainerInventory(box, take, "unopened").succeeded);
    EXPECT_EQ(profileStateFingerprint(profile), initial);

    session.beginRaidSearch(box);
    session.advanceRaidSearch(duration(first));
    ASSERT_TRUE(session.queryRaidSceneContainerInventory(box, take).canCommit);
    session.endRaidSearch();
    ASSERT_TRUE(session.raidSceneContainerAvailable(box));
    ASSERT_TRUE(session.raidSearchKnown(first));
    EXPECT_FALSE(session.queryRaidSceneContainerInventory(box, take).canCommit);
    EXPECT_FALSE(session.executeRaidSceneContainerInventory(box, take, "closed").succeeded);
    EXPECT_EQ(profileStateFingerprint(profile), initial);
    session.beginRaidSearch(box);
    EXPECT_TRUE(session.queryRaidSceneContainerInventory(box, take).canCommit);
}

TEST_F(RaidSearchOfficeTest, DeniesUnknownPreviewAndCommitThenAllowsTakeAndDepositDuringSearch)
{
    session.beginRaidSearch(box);
    const auto &profile = session.profile();
    const auto original = std::get<StoredAssetLocation>(profile.assets.find(first)->location);
    const auto orientation = profile.assets.find(first)->orientation;
    const InventoryMoveCommand take{first, 0, {ProfileContainerId::compartment(bag, 0), {0, 0}}, orientation};
    const auto revision = profile.revision;
    EXPECT_FALSE(session.queryRaidSceneContainerInventory(box, take).canCommit);
    EXPECT_FALSE(session.executeRaidSceneContainerInventory(box, take, "early").succeeded);
    EXPECT_EQ(profile.revision, revision);
    session.advanceRaidSearch(duration(first) + .1F);
    EXPECT_TRUE(session.queryRaidSceneContainerInventory(box, take).canCommit);
    ASSERT_TRUE(session.executeRaidSceneContainerInventory(box, take, "take").succeeded);
    const auto unseen = std::get<StoredAssetLocation>(profile.assets.find(second)->location);
    const InventoryMoveCommand overlap{first, 0, unseen, orientation};
    const auto beforeOverlap = profileStateFingerprint(profile);
    EXPECT_FALSE(session.queryRaidSceneContainerInventory(box, overlap).canCommit);
    EXPECT_FALSE(session.executeRaidSceneContainerInventory(box, overlap, "overlap").succeeded);
    EXPECT_EQ(profileStateFingerprint(profile), beforeOverlap);

    const InventoryMoveCommand deposit{first, 0, original, orientation};
    ASSERT_TRUE(session.executeRaidSceneContainerInventory(box, deposit, "put-back").succeeded);
    EXPECT_TRUE(session.raidSearchKnown(first));
    EXPECT_FALSE(session.raidSearchKnown(second));
    EXPECT_EQ(session.raidSearchCurrent(), second);
    EXPECT_NEAR(session.raidSearchElapsed(), .1F, 1e-5F);
    session.endRaidSearch();
    session.beginRaidSearch(box);
    EXPECT_EQ(session.raidSearchCurrent(), second);
}

TEST_F(RaidSearchOfficeTest, EmptyOnFirstOpenIsCompleteAndStaysCompleteAfterDeposit)
{
    // Arrange an empty fixture using the same physical access and transaction
    // checks as ordinary storage, without opening a search in this session.
    auto &profile = const_cast<ProfileState &>(session.profile());
    const RaidSceneContainerAccess access{box, kRaidPickBoxOffice, desk,
        session.world().raidObservation(), session.world().raidObservationKey()};
    ASSERT_TRUE(raidSceneContainerAccessible(profile, access));
    const auto &content = publishedContentRegistry();
    const auto backpack = ProfileContainerId::compartment(bag, 0);
    for (const auto item : {first, second})
    {
        const auto *asset = profile.assets.find(item);
        ASSERT_NE(asset, nullptr);
        const auto fit = findFirstProfileFit(profile, content, backpack, content.item(asset->definitionId), asset->orientation);
        ASSERT_TRUE(fit);
        const InventoryMoveCommand take{item, 0, {backpack, *fit}, asset->orientation};
        ASSERT_TRUE(executeInventory(profile, content, take,
            {profile.revision, "clear-" + std::to_string(item)}, &access).succeeded);
    }
    EXPECT_FALSE(session.raidSearchComplete(box));
    const auto unseen = frontier::SearchTargets{session}.prompt(box, true);
    ASSERT_TRUE(unseen);
    EXPECT_EQ(unseen->state, frontier::SearchState::Unsearched);
    session.beginRaidSearch(box);
    EXPECT_TRUE(session.raidSearchComplete(box));
    const auto opened = frontier::SearchTargets{session}.prompt(box, true);
    ASSERT_TRUE(opened);
    EXPECT_EQ(opened->state, frontier::SearchState::Empty);
    EXPECT_EQ(session.raidSearchCurrent(), 0U);
    const InventoryMoveCommand put{first, 0, {ProfileContainerId::compartment(box, 0), {0, 0}},
                                   profile.assets.find(first)->orientation};
    ASSERT_TRUE(session.executeRaidSceneContainerInventory(box, put, "deposit").succeeded);
    session.endRaidSearch();
    session.beginRaidSearch(box);
    EXPECT_TRUE(session.raidSearchComplete(box));
    EXPECT_TRUE(session.raidSearchKnown(first));
}
}
