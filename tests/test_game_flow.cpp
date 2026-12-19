#include "home_town_supply.h"
#include <gtest/gtest.h>

#include "game_flow.h"
#include "home_town_progress.h"
#include "home_town_rooms.h"
#include "test_temp_directory.h"
#include "profile_ui_test_wait.h"

#include <algorithm>

namespace
{
    GameplayInput moveLeftInput()
    {
        GameplayInput input{};
        input.moveLeft = true;
        return input;
    }

    GameplayInput moveDownInput()
    {
        GameplayInput input{};
        input.moveDown = true;
        return input;
    }

    void enterRaid(GameFlow &flow)
    {
        ASSERT_TRUE(flow.startGame());
        ASSERT_TRUE(flow.deploy());
        ASSERT_EQ(flow.state(), GameFlowState::Raid);
    }

    void pickUpDefaultMedkit(GameFlow &flow)
    {
        flow.update(moveLeftInput(), 0.5F);
        flow.update(moveDownInput(), 0.25F);

        GameplayInput interact{};
        interact.interactJustPressed = true;
        flow.update(interact, 0.0F);

        ASSERT_EQ(
            flow.gameSession()
                .world()
                .inventory()
                .placedItems()
                .size(),
            1U);
    }

    void extractFromDefaultMedkitPosition(
        GameFlow &flow)
    {
        flow.update(moveLeftInput(), 1.5F);
        flow.update(moveDownInput(), 0.45F);
        flow.update(GameplayInput{}, 3.0F);
    }
}

TEST(GameFlowTest, DefaultsToMainMenuWithPreparedRaidOne)
{
    const GameFlow flow;

    EXPECT_EQ(flow.state(), GameFlowState::MainMenu);
    EXPECT_FALSE(flow.isRaidScreen());
    EXPECT_EQ(flow.gameSession().raidNumber(), 1U);
    EXPECT_EQ(
        flow.gameSession().state(),
        GameSessionState::InRaid);
    EXPECT_EQ(flow.gameSession().stash().stackCount(), 0U);
}

TEST(GameFlowTest, NonRaidScreensFreezePreparedWorld)
{
    GameFlow flow;
    const Vec2 originalPosition =
        flow.gameSession().world().player().position();
    const float originalTime =
        flow.gameSession()
            .world()
            .raidSession()
            .raidTimeRemaining();
    const Vec2 originalEnemyPosition =
        flow.gameSession().world().enemies().front().position();
    const RaidSettlementState originalSettlement =
        flow.gameSession().settlement().state();

    GameplayInput input{};
    input.moveRight = true;
    input.firePressed = true;
    input.fireJustPressed = true;
    flow.update(input, 5.0F);

    EXPECT_EQ(flow.state(), GameFlowState::MainMenu);
    EXPECT_FLOAT_EQ(
        flow.gameSession().world().player().position().x,
        originalPosition.x);
    EXPECT_FLOAT_EQ(
        flow.gameSession().world().player().position().y,
        originalPosition.y);
    EXPECT_FLOAT_EQ(
        flow.gameSession()
            .world()
            .raidSession()
            .raidTimeRemaining(),
        originalTime);
    EXPECT_TRUE(
        flow.gameSession().world().logicalBallistics().empty());
    EXPECT_FLOAT_EQ(
        flow.gameSession().world().enemies().front().position().x,
        originalEnemyPosition.x);
    EXPECT_FLOAT_EQ(
        flow.gameSession().world().enemies().front().position().y,
        originalEnemyPosition.y);
    EXPECT_EQ(
        flow.gameSession().settlement().state(),
        originalSettlement);

    ASSERT_TRUE(flow.startGame());
    flow.update(input, 5.0F);
    EXPECT_EQ(flow.state(), GameFlowState::Base);
    EXPECT_FLOAT_EQ(
        flow.gameSession()
            .world()
            .raidSession()
            .raidTimeRemaining(),
        originalTime);
}

TEST(GameFlowTest, StartAndFirstDeployUsePreparedRaidExactlyOnce)
{
    GameFlow flow;
    GameplayWorld *const preparedWorld =
        &flow.gameSession().world();

    ASSERT_TRUE(flow.startGame());
    EXPECT_FALSE(flow.startGame());
    EXPECT_EQ(flow.state(), GameFlowState::Base);

    ASSERT_TRUE(flow.deploy());
    EXPECT_EQ(flow.state(), GameFlowState::Raid);
    EXPECT_EQ(&flow.gameSession().world(), preparedWorld);
    EXPECT_EQ(flow.gameSession().raidNumber(), 1U);
    EXPECT_EQ(flow.gameSession().world().player().health(), 3);
    EXPECT_FALSE(flow.deploy());
    EXPECT_FALSE(flow.returnToBase());
}

TEST(GameFlowTest, DeathResultReturnsToBaseAndDeploysFreshRaid)
{
    GameFlow flow;
    enterRaid(flow);

    ASSERT_TRUE(
        flow.gameSession().world().damagePlayer(3));
    flow.update(GameplayInput{}, 0.0F);

    ASSERT_EQ(flow.state(), GameFlowState::RaidResult);
    ASSERT_EQ(
        flow.gameSession().settlement().state(),
        RaidSettlementState::PlayerDead);
    EXPECT_FALSE(flow.deploy());

    const Vec2 resultPosition =
        flow.gameSession().world().player().position();
    const float resultTime =
        flow.gameSession()
            .world()
            .raidSession()
            .raidTimeRemaining();
    GameplayInput resultInput{};
    resultInput.moveRight = true;
    resultInput.firePressed = true;
    resultInput.fireJustPressed = true;
    flow.update(resultInput, 5.0F);

    EXPECT_EQ(flow.state(), GameFlowState::RaidResult);
    EXPECT_FLOAT_EQ(
        flow.gameSession().world().player().position().x,
        resultPosition.x);
    EXPECT_FLOAT_EQ(
        flow.gameSession().world().player().position().y,
        resultPosition.y);
    EXPECT_FLOAT_EQ(
        flow.gameSession()
            .world()
            .raidSession()
            .raidTimeRemaining(),
        resultTime);
    EXPECT_TRUE(
        flow.gameSession().world().logicalBallistics().empty());

    ASSERT_TRUE(flow.returnToBase());
    EXPECT_EQ(flow.state(), GameFlowState::Base);
    EXPECT_EQ(flow.gameSession().raidNumber(), 1U);

    ASSERT_TRUE(flow.deploy());
    EXPECT_EQ(flow.state(), GameFlowState::Raid);
    EXPECT_EQ(flow.gameSession().raidNumber(), 2U);
    EXPECT_EQ(flow.gameSession().world().player().health(), 3);
    EXPECT_TRUE(
        flow.gameSession()
            .world()
            .inventory()
            .placedItems()
            .empty());
}

TEST(GameFlowTest, ExtractionPersistsStashAcrossBaseAndNextRaid)
{
    GameFlow flow;
    enterRaid(flow);
    pickUpDefaultMedkit(flow);
    extractFromDefaultMedkitPosition(flow);

    ASSERT_EQ(flow.state(), GameFlowState::RaidResult);
    ASSERT_EQ(
        flow.gameSession().settlement().state(),
        RaidSettlementState::Extracted);
    ASSERT_EQ(flow.gameSession().stash().stackCount(), 1U);
    const ItemInstanceId storedId =
        flow.gameSession()
            .stash()
            .inventory()
            .placedItems()
            .front()
            .item.instanceId();

    ASSERT_TRUE(flow.returnToBase());
    flow.update(moveLeftInput(), 30.0F);
    EXPECT_EQ(flow.state(), GameFlowState::Base);
    EXPECT_EQ(flow.gameSession().stash().stackCount(), 1U);

    ASSERT_TRUE(flow.deploy());
    EXPECT_EQ(flow.gameSession().raidNumber(), 2U);
    EXPECT_EQ(flow.gameSession().stash().stackCount(), 1U);
    EXPECT_EQ(
        flow.gameSession()
            .stash()
            .inventory()
            .placedItems()
            .front()
            .item.instanceId(),
        storedId);
    EXPECT_GT(flow.gameSession().nextItemInstanceId(), storedId);
}

TEST(GameFlowTest, TimeoutEntersResultBeforeReturningToBase)
{
    GameFlow flow;
    enterRaid(flow);

    flow.update(GameplayInput{}, 180.0F);

    ASSERT_EQ(flow.state(), GameFlowState::RaidResult);
    EXPECT_EQ(
        flow.gameSession().settlement().state(),
        RaidSettlementState::RaidEnded);
    EXPECT_EQ(
        flow.gameSession().state(),
        GameSessionState::BetweenRaids);
    EXPECT_FALSE(flow.deploy());
    EXPECT_TRUE(flow.returnToBase());
    EXPECT_EQ(flow.state(), GameFlowState::Base);
}

TEST(GameFlowTest, BlockedSettlementCannotReachBaseOrDeploy)
{
    GameFlow flow{{1, 1}};
    enterRaid(flow);
    pickUpDefaultMedkit(flow);
    extractFromDefaultMedkitPosition(flow);

    ASSERT_EQ(flow.state(), GameFlowState::Raid);
    EXPECT_EQ(
        flow.gameSession().state(),
        GameSessionState::SettlementBlocked);
    EXPECT_EQ(
        flow.gameSession().settlement().state(),
        RaidSettlementState::Blocked);
    EXPECT_FALSE(flow.returnToBase());
    EXPECT_FALSE(flow.deploy());
    EXPECT_EQ(flow.gameSession().raidNumber(), 1U);
    EXPECT_EQ(
        flow.gameSession()
            .world()
            .inventory()
            .placedItems()
            .size(),
        1U);
}

TEST(GameFlowTest, StateNamesAreStableForDebugOutput)
{
    EXPECT_STREQ(
        gameFlowStateName(GameFlowState::MainMenu),
        "MainMenu");
    EXPECT_STREQ(
        gameFlowStateName(GameFlowState::Base),
        "Base");
    EXPECT_STREQ(
        gameFlowStateName(GameFlowState::Raid),
        "Raid");
    EXPECT_STREQ(
        gameFlowStateName(GameFlowState::RaidResult),
        "RaidResult");
}

TEST(GameFlowTest, BaseManagementCanOpenEveryFixedFacilityWithoutProximity)
{
    GameFlow flow;
    ASSERT_TRUE(flow.startGame());
    for (const BaseFacility &facility : flow.baseWorld().facilities())
    {
        if (!facility.active)
        {
            EXPECT_FALSE(flow.openBaseFacilityForManagement(facility.kind));
            continue;
        }
        ASSERT_TRUE(flow.openBaseFacilityForManagement(facility.kind));
        EXPECT_EQ(flow.activeBaseFacility(), facility.kind);
        EXPECT_FALSE(flow.openBaseFacilityForManagement(facility.kind));
        flow.closeBaseFacility();
    }

    ASSERT_TRUE(flow.deploy());
    EXPECT_FALSE(flow.openBaseFacilityForManagement(
        BaseFacilityKind::Workshop));
}

TEST(GameFlowTest, GeneratorPhysicallyDeploysInEveryPublishedSiteAndPlot)
{
    const auto &content = publishedContentRegistry();
    for (const auto &site : content.regionalOperations().baseSites)
    {
        std::vector<std::string> plots{""};
        if (site.id == kFoundingRegion)
            for (const auto &plot : homePlotDefinitions())
                plots.emplace_back(plot.id);
        for (const auto &plot : plots)
        {
            SCOPED_TRACE(std::string{site.id.value()} + ":" + plot);
            raidline::test::TemporaryDirectory temporary;
            temporary.claim("raidline-generator-", "physical-placement");
            ProfileState profile = makeNewAlphaProfile("generator-placement", content);
            profile.regionalOperations.baseSites.at(site.id).unlocked = true;
            if (site.outpostDefinitionId)
                profile.regionalOperations.outposts.at(*site.outpostDefinitionId).unlocked = true;
            profile.regionalOperations.activeBaseNodeId = site.nodeId;
            profile.regionalOperations.technologyCore.baseSiteDefinitionId = site.id;
            if (!plot.empty())
            {
                profile.homeFounding.layoutVersion = 2U;
                profile.homeFounding.plots[site.id] = plot;
            }
            profile.baseConstruction.facilities[kBaseGeneratorFacilityId] =
                BaseConstructionState::FacilityPlacement::Reserve;
            profile.baseConstruction.facilityReserveStartedWorldMinutes[kBaseGeneratorFacilityId] =
                profile.worldClock.elapsedWorldMinutes;
            initializeBaseFacilityLayouts(profile, content);
            const HomeRegionLayout layout = plot.empty()
                ? generateHomeRegionLayout(site.id.value())
                : generateFoundingHomeRegionLayout(site.id.value(), plot);
            const auto perimeter = ensureHomePerimeterSnapshot(profile, content,
                {site.id, layout.worldSize, layout.baseParcel, layout.movementBlockers},
                {profile.revision, "seed-perimeter"});
            ASSERT_TRUE(perimeter.succeeded) << perimeter.message;
            const Vec2 center{layout.baseParcel.position.x + 1040.0F,
                              layout.baseParcel.position.y + 320.0F};
            const auto ground = profile.assets.create(
                content.item(ItemDefinitionId{"item.loot.cola_basic"}),
                BaseGroundAssetLocation{site.id, center});
            ASSERT_TRUE(SaveRepository{temporary.path()}.save(profile, content.contentVersion()).succeeded);

            GameFlow flow;
            flow.configurePersistence(temporary.path());
            ASSERT_TRUE(flow.continueGame()) << flow.gameSession().persistenceMessage();
            const BaseWorld &world = flow.baseWorld();
            const auto generator = std::find_if(world.facilities().begin(), world.facilities().end(),
                [](const BaseFacility &facility) { return facility.kind == BaseFacilityKind::Generator; });
            ASSERT_NE(generator, world.facilities().end());
            const Vec2 origin = world.baseParcel().position;
            EXPECT_FALSE(generator->active);
            EXPECT_FALSE(flow.openBaseFacilityForManagement(BaseFacilityKind::Generator));
            EXPECT_FALSE(flow.queryInstallBaseFacilityAt(BaseFacilityKind::Generator, origin).canCommit);
            EXPECT_FALSE(flow.queryInstallBaseFacilityAt(BaseFacilityKind::Generator, center).canCommit);
            ASSERT_TRUE(profile.assets.erase(ground));
            ASSERT_TRUE(SaveRepository{temporary.path()}.save(profile, content.contentVersion()).succeeded);
            GameFlow clearFlow;
            clearFlow.configurePersistence(temporary.path());
            ASSERT_TRUE(clearFlow.continueGame()) << clearFlow.gameSession().persistenceMessage();
            const BaseWorld &clearWorld = clearFlow.baseWorld();
            const auto preview = clearFlow.queryInstallBaseFacilityAt(BaseFacilityKind::Generator, center);
            ASSERT_TRUE(preview.canCommit) << preview.message;
            const auto installed = clearFlow.installBaseFacilityAt(
                BaseFacilityKind::Generator, center, "place-generator");
            ASSERT_TRUE(installed.succeeded) << installed.message;
            const auto deployed = std::find_if(clearWorld.facilities().begin(), clearWorld.facilities().end(),
                [](const BaseFacility &facility) { return facility.kind == BaseFacilityKind::Generator; });
            ASSERT_NE(deployed, clearWorld.facilities().end());
            EXPECT_TRUE(deployed->active);
            EXPECT_FLOAT_EQ(deployed->bounds.size.x, 180.0F);
            EXPECT_FLOAT_EQ(deployed->bounds.size.y, 120.0F);
            EXPECT_FLOAT_EQ(deployed->bounds.position.x + 90.0F, center.x);
            EXPECT_FLOAT_EQ(deployed->bounds.position.y + 60.0F, center.y);

            const Vec2 entrance = baseFacilityAccessGeometry(*deployed).entrancePoint;
            const Vec2 size = clearWorld.playerSize();
            ASSERT_TRUE(clearFlow.baseWorld().restorePlayerBody(
                {entrance.x - size.x * 0.5F, entrance.y + 20.0F - size.y * 0.5F},
                {0.0F, -1.0F}, 0.0F, 0.0F));
            EXPECT_EQ(clearWorld.interactableFacility(), BaseFacilityKind::Generator);
            BaseInput input{};
            input.interactJustPressed = true;
            clearFlow.updateBase(input, 0.0F);
            EXPECT_EQ(clearFlow.activeBaseFacility(), BaseFacilityKind::Generator);
        }
    }
}

TEST(GameFlowTest, BaseAndRaidCanReturnToMainMenuWithoutSettlement)
{
    GameFlow base;
    ASSERT_TRUE(base.startGame());
    EXPECT_TRUE(base.returnToMainMenu());
    EXPECT_EQ(base.state(), GameFlowState::MainMenu);
    EXPECT_FALSE(base.returnToMainMenu());

    GameFlow raid;
    enterRaid(raid);
    const RaidSettlementState settlementBefore =
        raid.gameSession().settlement().state();
    EXPECT_TRUE(raid.returnToMainMenu());
    EXPECT_EQ(raid.state(), GameFlowState::MainMenu);
    EXPECT_EQ(raid.gameSession().settlement().state(), settlementBefore);
    EXPECT_EQ(raid.gameSession().state(), GameSessionState::InRaid);
}


namespace {
void standInTown(GameFlow &flow, Vec2 center)
{
    const auto size=flow.baseWorld().playerSize();
    ASSERT_TRUE(flow.baseWorld().restorePlayerBody({center.x-size.x*.5F,center.y-size.y*.5F},{1,0},0,0));
}

void useTownAction(GameFlow &flow, int frames=1)
{
    for (int frame=0; frame<frames; ++frame) {
        BaseInput input;
        input.interactJustPressed=frame==0; input.interactPressed=true;
        flow.updateBase(input,.05F);
    }
    flow.updateBase({},.01F);
}

void visitTownRoom(GameFlow &flow, const HomeTownRoom &room, std::size_t door=0)
{
    ASSERT_FALSE(flow.baseWorld().townRoom());
    standInTown(flow,room.doors.at(door).outdoorPoint);
    useTownAction(flow);
    ASSERT_EQ(flow.baseWorld().townRoom(),&room) << flow.takeTownNotice();
}

void leaveTownRoom(GameFlow &flow, const HomeTownRoom &room, std::size_t door=0)
{
    ASSERT_EQ(flow.baseWorld().townRoom(),&room);
    standInTown(flow,room.doors.at(door).insidePoint);
    useTownAction(flow);
    ASSERT_EQ(flow.baseWorld().townRoom(),nullptr) << flow.takeTownNotice();
}
}

TEST(GameFlowTest, TownFoodPickupPersistsInItsRoomAndAllThreeHomesAcceptDelivery)
{
    const auto &food=*findHomeTownRoom("food");
    for (const auto &plot : homePlotDefinitions(kFixedHomeTownLayout)) {
        SCOPED_TRACE(plot.name);
        GameFlow flow;
        ASSERT_TRUE(flow.startNewGame("town-food",true,kFixedHomeTownLayout));
        EXPECT_FALSE(flow.deploy());
        visitTownRoom(flow,food);
        standInTown(flow,food.searchPoint);
        useTownAction(flow,17);
        ASSERT_TRUE(flow.gameSession().profile().homeFounding.town.supply.known[0]) << flow.takeTownNotice();
        ASSERT_EQ(flow.gameSession().profile().homeFounding.town.supply.remaining[0],1);
        useTownAction(flow,17);
        ASSERT_EQ(flow.gameSession().profile().homeFounding.town.supply.remaining[0],1);
        ASSERT_TRUE(flow.gameSession().operateTownSupply(0,"take",food.searchPoint).succeeded);
        const auto &supply=flow.gameSession().profile().homeFounding.town.supply;
        EXPECT_EQ(supply.remaining[0],0);
        EXPECT_EQ(supply.remaining[1],1);
        EXPECT_EQ(supply.remaining[2],1);
        EXPECT_FALSE(supply.doorOpen);
        leaveTownRoom(flow,food);
        standInTown(flow,plot.corePosition);
        ASSERT_TRUE(flow.establishHome(plot.id)) << flow.gameSession().persistenceMessage();
        standInTown(flow,plot.corePosition);
        useTownAction(flow);
        EXPECT_TRUE(flow.gameSession().profile().homeFounding.town.returnedFood) << flow.takeTownNotice();
        EXPECT_FALSE(homeTownExpeditionReady(flow.gameSession().profile()));
        for (const auto &other : homePlotDefinitions(kFixedHomeTownLayout)) {
            if (other.id==plot.id) continue;
            const auto *closed=findHomeTownRoom(other.id);
            ASSERT_NE(closed,nullptr);
            standInTown(flow,closed->doors[0].outdoorPoint);
            useTownAction(flow);
            EXPECT_EQ(flow.baseWorld().townRoom(),nullptr);
            EXPECT_NE(flow.townInteractionPrompt().find("院门已锁"),std::string::npos);
        }
        const auto *home=findHomeTownRoom(plot.id);
        ASSERT_NE(home,nullptr);
        visitTownRoom(flow,*home);
        standInTown(flow,home->searchPoint);
        useTownAction(flow);
        EXPECT_EQ(flow.activeBaseFacility(),BaseFacilityKind::Storage);
        flow.closeBaseFacility();
        if (plot.id=="home_plot.town_b") {
            standInTown(flow,kHomeTownWarehouseAnnex);
            useTownAction(flow,45);
            EXPECT_TRUE(flow.gameSession().profile().homeFounding.town.freightRoomRestored) << flow.takeTownNotice();
            EXPECT_FALSE(flow.baseGroundAssets().empty());
        }
    }
}

TEST(GameFlowTest, TownPoliceTwoDoorsReachOneTimedCacheAndRestoreWorldPosition)
{
    const auto &police=*findHomeTownRoom("police");
    raidline::test::TemporaryDirectory dir;
    dir.claim("raidline-town-", "police-reload");
    {
        GameFlow flow;
        flow.configurePersistence(dir.path());
        ASSERT_TRUE(flow.startNewGame("town-police",true,kFixedHomeTownLayout));
        visitTownRoom(flow,police,1);
        standInTown(flow,police.searchPoint);
        useTownAction(flow,20);
        EXPECT_FALSE(flow.gameSession().profile().homeFounding.town.depletedRooms.contains("police"));
        useTownAction(flow,55);
        const auto &station=flow.gameSession().profile().homeFounding.town;
        ASSERT_TRUE(station.supply.opened[kTownPoliceGun]);
        ASSERT_FALSE(station.depletedRooms.contains("police"));
        BaseInput read{};
        for (int frame=0;frame<100 && !station.supply.known[kTownPoliceGun];++frame)
            flow.updateTownSupply(read,.05F);
        ASSERT_TRUE(station.supply.known[kTownPoliceGun]);
        ASSERT_TRUE(flow.gameSession().operateTownSupply(kTownPoliceGun,"take",police.searchPoint,
                    0,{},std::nullopt,GridPosition{0,0}).succeeded);
        EXPECT_FALSE(flow.merchantAvailable());
        ASSERT_TRUE(flow.gameSession().profile().homeFounding.town.depletedRooms.contains("police")) << flow.takeTownNotice();
        ASSERT_TRUE(flow.returnToMainMenu()) << flow.gameSession().persistenceMessage();
    }
    GameFlow reload;
    reload.configurePersistence(dir.path());
    ASSERT_TRUE(reload.continueGame()) << reload.gameSession().persistenceMessage();
    ASSERT_EQ(reload.baseWorld().townRoom(),&police);
    const auto assetCount=reload.gameSession().profile().assets.records().size();
    useTownAction(reload,54);
    EXPECT_EQ(reload.gameSession().profile().assets.records().size(),assetCount);
    leaveTownRoom(reload,police,0);
    const auto &town=reload.gameSession().profile().homeFounding.town;
    EXPECT_TRUE(town.openedDoors.contains("police/side"));
    EXPECT_TRUE(town.openedDoors.contains("police/front"));
    EXPECT_FLOAT_EQ(town.playerPosition.x,police.doors[0].outdoorPoint.x);
}

TEST(GameFlowTest, TownFactoryRearAccessWideTowInterruptedCulvertAndReturn)
{
    const auto &factory=*findHomeTownRoom("factory");
    raidline::test::TemporaryDirectory dir;
    dir.claim("raidline-town-","factory-reload");
    {
        GameFlow flow;
        flow.configurePersistence(dir.path());
        ASSERT_TRUE(flow.startNewGame("town-factory",true,kFixedHomeTownLayout));
        const Vec2 device{11456,4920};
        standInTown(flow,device);
        useTownAction(flow,44);
        EXPECT_FALSE(flow.gameSession().profile().homeFounding.town.deviceRepaired);
        visitTownRoom(flow,factory,1);
        standInTown(flow,factory.searchPoint);
        useTownAction(flow,18);
        ASSERT_TRUE(flow.gameSession().profile().homeFounding.town.depletedRooms.contains("factory")) << flow.takeTownNotice();
        leaveTownRoom(flow,factory);
        standInTown(flow,device);
        useTownAction(flow,45);
        ASSERT_TRUE(flow.gameSession().profile().homeFounding.town.deviceRepaired) << flow.takeTownNotice();
        useTownAction(flow);
        const auto move=[&](BaseInput input,int frames) {
            for(int i=0;i<frames;++i) flow.updateBase(input,.05F);
        };
        BaseInput left; left.moveLeft=true;
        move(left,50);
        const auto stopped=flow.townTowBounds();
        ASSERT_TRUE(stopped);
        EXPECT_GE(stopped->position.x,11456-128);
        // After the failed attempt to leave the road, steer back to its
        // centerline, travel the front road and turn east at the junction.
        BaseInput right;right.moveRight=true;
        for(int i=0;i<80 && flow.baseWorld().playerPosition().x+flow.baseWorld().playerSize().x/2<11456;++i) move(right,1);
        BaseInput up;up.moveUp=true;
        for(int i=0;i<500 && flow.baseWorld().playerPosition().y+flow.baseWorld().playerSize().y/2>3520;++i) move(up,1);
        for(int i=0;i<300 && flow.baseWorld().playerPosition().x+flow.baseWorld().playerSize().x/2<12140;++i) move(right,1);
        ASSERT_NE(flow.townInteractionPrompt().find("货车"),std::string::npos) << flow.townInteractionPrompt();
        // Let the background writer close the travel snapshot before occupying
        // its temporary path. The first work tick must still park atomically.
        ASSERT_GT(flow.gameSession().baseDailyCheckpointStatus().requestedGeneration,0U);
        ASSERT_TRUE(flow.gameSession().checkpointWorldClock());
        const auto blocked=dir.path()/"profile.tmp.json";
        ASSERT_TRUE(std::filesystem::create_directory(blocked));
        useTownAction(flow,15);
        EXPECT_FLOAT_EQ(flow.gameSession().profile().homeFounding.town.clearanceSeconds,0);
        ASSERT_TRUE(std::filesystem::remove(blocked));
        // Use the same explicit retry as the existing save-protection UI;
        // simulation remains paused while an older checkpoint is blocked.
        ASSERT_TRUE(flow.gameSession().retryBaseDailySave()) << flow.gameSession().persistenceMessage();
        useTownAction(flow,95);
        const float progress=flow.gameSession().profile().homeFounding.town.clearanceSeconds;
        EXPECT_GE(progress,kHomeTownClearStageSeconds);
        EXPECT_LT(progress,kHomeTownClearTotalSeconds);
        ASSERT_TRUE(flow.returnToMainMenu()) << flow.gameSession().persistenceMessage();
    }
    GameFlow reload;
    reload.configurePersistence(dir.path());
    ASSERT_TRUE(reload.continueGame()) << reload.gameSession().persistenceMessage();
    const auto progress=reload.gameSession().profile().homeFounding.town.clearanceSeconds;
    ASSERT_GT(progress,0);
    reload.updateBase({},.08F);
    EXPECT_EQ(reload.gameSession().profile().homeFounding.town.clearanceSeconds,progress);
    useTownAction(reload,245);
    EXPECT_EQ(reload.gameSession().profile().homeFounding.town.clearanceSeconds,kHomeTownClearTotalSeconds);
    EXPECT_FALSE(homeTownExpeditionReady(reload.gameSession().profile()));
    const auto &food=*findHomeTownRoom("food");
    visitTownRoom(reload,food);
    standInTown(reload,food.searchPoint);
    useTownAction(reload,17);
    ASSERT_TRUE(reload.gameSession().operateTownSupply(0,"take",food.searchPoint).succeeded);
    leaveTownRoom(reload,food);
    const auto &plot=homePlotDefinitions(kFixedHomeTownLayout).front();
    standInTown(reload,plot.corePosition);
    ASSERT_TRUE(reload.establishHome(plot.id));
    useTownAction(reload);
    ASSERT_TRUE(homeTownExpeditionReady(reload.gameSession().profile()));
    EXPECT_FALSE(reload.gameSession().profile().homeFounding.town.depletedRooms.contains("police"));

    ASSERT_TRUE(reload.deploy()) << reload.gameSession().persistenceMessage();
    auto &session=reload.gameSession();
    const auto extraction=session.world().extractionPoint().bounds();
    ASSERT_TRUE(const_cast<Player&>(session.world().player()).setPosition(extraction.position));
    for(int i=0;i<60 && reload.state()==GameFlowState::Raid;++i) reload.update({},.1F);
    ASSERT_TRUE(waitForProfileUiDurability(session));
    reload.update({},0);
    ASSERT_EQ(reload.state(),GameFlowState::RaidResult);
    ASSERT_TRUE(session.profile().lastRaidResult);
    ASSERT_EQ(session.profile().lastRaidResult->outcome,RaidResultOutcome::Extracted);
    ASSERT_TRUE(reload.returnToBase());
    EXPECT_EQ(reload.baseWorld().plotId(),plot.id);
    EXPECT_TRUE(session.profile().homeFounding.town.returnedFood);
    EXPECT_TRUE(session.profile().homeFounding.town.depletedRooms.contains("factory"));
    EXPECT_EQ(session.profile().homeFounding.town.clearanceSeconds,kHomeTownClearTotalSeconds);
    const auto assets=session.profile().assets.records().size();
    ASSERT_TRUE(reload.returnToMainMenu());
    ASSERT_TRUE(reload.continueGame()) << session.persistenceMessage();
    EXPECT_EQ(session.profile().homeFounding.town.clearanceSeconds,kHomeTownClearTotalSeconds);
    EXPECT_TRUE(session.profile().homeFounding.town.returnedFood);
    EXPECT_EQ(session.profile().assets.records().size(),assets);
}
