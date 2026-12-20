#include "alpha_content_ids.h"
#include "game_flow.h"
#include "home_founding_domain.h"
#include "home_town_rooms.h"
#include "home_town_supply.h"
#include "save_repository.h"
#include "test_temp_directory.h"

#include <algorithm>
#include <memory>
#include <gtest/gtest.h>

namespace {
class HomeTownSupplyFlowTest : public ::testing::Test
{
protected:
    raidline::test::TemporaryDirectory dir{"raidline-town-supply-"};
    GameFlow flow;
    const HomeTownRoom &shop = *findHomeTownRoom("food");

    const HomeTownSupply &supply() const { return flow.gameSession().profile().homeFounding.town.supply; }
    void stand(Vec2 center)
    {
        const auto size = flow.baseWorld().playerSize();
        ASSERT_TRUE(flow.baseWorld().restorePlayerBody(
            {center.x-size.x*.5F,center.y-size.y*.5F},{1,0},0,0));
    }
    void hold(int frames, bool edge = true)
    {
        BaseInput input;
        input.interactPressed = true;
        for (int i=0; i<frames; ++i) {
            input.interactJustPressed = edge && !i;
            flow.updateBase(input, .05F);
        }
    }
    void release() { flow.updateBase({}, .05F); }
    void enter(const char *id = "supply-0")
    {
        flow.configurePersistence(dir.path());
        ASSERT_TRUE(flow.startNewGame(id,true,kFixedHomeTownLayout));
        stand(shop.doors.front().outdoorPoint);
        ASSERT_TRUE(flow.townSupplyContext());
        ASSERT_TRUE(flow.townInteractionPrompt().starts_with("F "));
        hold(16);
        ASSERT_EQ(flow.baseWorld().townRoom(),&shop) << flow.takeTownNotice();
        release();
    }
    void transfer(int i,const char *action) {
        auto &world=flow.baseWorld();
        auto pos=world.playerPosition(),size=world.playerSize();
        auto receipt=flow.gameSession().operateTownSupply(i,action,{pos.x+size.x/2,pos.y+size.y/2});
        ASSERT_TRUE(receipt.succeeded)<<receipt.message;
    }
    void takeTool()
    {
        stand(townSupplyPoint(3));
        ASSERT_EQ(flow.townSupplyTarget(),3);
        hold(16);
        release();
        ASSERT_TRUE(supply().known[3]);
        ASSERT_FALSE(flow.gameSession().raidLockpickCarried());
        hold(1);
        release();
        ASSERT_FALSE(flow.gameSession().raidLockpickCarried());
        transfer(3,"take");
        ASSERT_TRUE(flow.gameSession().raidLockpickCarried()) << flow.takeTownNotice();
        stand(townSupplyPoint(6));
        ASSERT_EQ(flow.townSupplyTarget(),6);
    }
};

TEST_F(HomeTownSupplyFlowTest, SupplyUsesStoryPermissionForBothPhysicalAndManagementEntry)
{
    const auto &content=publishedContentRegistry();
    auto p=makeNewHomeProfile("supply-access",content,kFixedHomeTownLayout);
    const auto &plot=homePlotDefinitions(kFixedHomeTownLayout).back();
    ASSERT_TRUE(executeHomeFounding(p,content,plot.id,kFoundingRegion,plot.corePosition,
        {p.revision,"establish"}).succeeded);
    p.homeFounding.town.hasPlayerPosition=true;
    p.homeFounding.town.playerPosition=plot.corePosition;
    ASSERT_TRUE(SaveRepository(dir.path()).save(p,content.contentVersion()).succeeded);
    // Exercise both states with the same early inventory and unchanged town progress.
    const auto supply=BaseFacilityKind::Supply;
    for (bool unlocked : {false,true}) {
        auto session=std::make_unique<GameFlow>();
        GameFlow::MerchantUnlockQuery query=nullptr;
        if (unlocked) query=[](const ProfileState &) { return true; };
        session->configurePersistence(dir.path(),query);
        ASSERT_TRUE(session->continueGame());
        EXPECT_EQ(session->merchantAvailable(),unlocked);
        const auto &w=session->baseWorld();
        const auto &buildings=w.facilities();
        const auto it=std::find_if(buildings.begin(),buildings.end(),[&](const auto &b){return b.kind==supply;});
        ASSERT_NE(it,buildings.end());
        const Vec2 point{it->bounds.position.x+it->bounds.size.x/2,
                         it->bounds.position.y+it->bounds.size.y+45};
        const auto size=w.playerSize();
        ASSERT_TRUE(session->baseWorld().restorePlayerBody(
            {point.x-size.x/2,point.y-size.y/2},{1,0},0,0));
        ASSERT_EQ(w.interactableFacility(),supply);
        BaseInput input;
        input.interactPressed=input.interactJustPressed=true;
        session->updateBase(input,0.016F);
        EXPECT_EQ(session->activeBaseFacility()==supply,unlocked);
        session->closeBaseFacility();
        EXPECT_EQ(session->openBaseFacilityForManagement(supply),unlocked);
        session->closeBaseFacility();
        EXPECT_TRUE(session->openBaseFacilityForManagement(BaseFacilityKind::Storage));
    }
}

TEST_F(HomeTownSupplyFlowTest, WheelSelectsOnlyLegalTargetsAndCancelsUnfinishedStack)
{
    enter();
    stand({224,412});
    ASSERT_EQ(flow.townSupplyTarget(),0);
    ASSERT_EQ(flow.townSupplyTargets().size(),2U);
    hold(3);
    ASSERT_TRUE(supply().opened[0]);
    ASSERT_TRUE(flow.cycleTownSupply(1));
    EXPECT_EQ(flow.townSupplyTarget(),1);
    hold(12,false);
    EXPECT_FALSE(supply().known[0]);
    EXPECT_FALSE(supply().opened[1]);
    release();
    hold(8);
    EXPECT_FALSE(supply().known[1]);
    hold(1,false);
    EXPECT_TRUE(supply().known[1]);
    stand(townSupplyPoint(3));
    EXPECT_FALSE(flow.cycleTownSupply(-1));
    EXPECT_EQ(flow.townSupplyTarget(),3);
}

TEST_F(HomeTownSupplyFlowTest, OnePressOpensAndInspectsButCannotTakeOrRepeatAfterInterrupt)
{
    enter();
    stand(townSupplyPoint(0));
    ASSERT_EQ(flow.townSupplyTarget(),0);
    EXPECT_EQ(flow.townInteractionPrompt().find("罐装餐食"),std::string::npos);
    hold(5);
    EXPECT_TRUE(supply().opened[0]);
    EXPECT_FALSE(supply().known[0]);
    EXPECT_GT(flow.townSupplyProgress(),0.F);
    BaseInput interrupted;
    interrupted.inventoryOpen = true;
    flow.updateBase(interrupted,.05F);
    hold(20,false);
    EXPECT_EQ(flow.townSupplyProgress(),0.F);
    EXPECT_FALSE(supply().known[0]);
    release();
    hold(1);
    for (int i=0;i<17;++i) release();
    ASSERT_TRUE(supply().known[0]) << flow.takeTownNotice();
    EXPECT_EQ(supply().remaining[0],1);
    EXPECT_EQ(flow.townInteractionPrompt().find("罐装餐食"),std::string::npos);
    hold(25);
    ASSERT_EQ(supply().remaining[0],1);
    transfer(0,"take");
    ASSERT_EQ(supply().remaining[0],0) << flow.takeTownNotice();
    EXPECT_NE(flow.townInteractionPrompt().find("空"),std::string::npos);
    stand(townSupplyPoint(1));
    hold(22,false);
    EXPECT_FALSE(supply().opened[1]);
    release();
    stand(townSupplyPoint(0));
    hold(20);
    ASSERT_EQ(supply().remaining[0],0);
    transfer(0,"put");
    ASSERT_EQ(supply().remaining[0],1) << flow.takeTownNotice();
    EXPECT_EQ(flow.townInteractionPrompt().find("空"),std::string::npos);
    release();
    stand({182,331});
    hold(3);
    interrupted = {};
    interrupted.freezeObservationDirection = true;
    flow.updateBase(interrupted,.05F);
    ASSERT_TRUE(flow.returnToMainMenu());
    ASSERT_TRUE(flow.continueGame()) << flow.gameSession().persistenceMessage();
    EXPECT_TRUE(supply().known[0]);
    EXPECT_TRUE(supply().opened[2]);
    EXPECT_FALSE(supply().known[2]);
    EXPECT_EQ(flow.townSupplyProgress(),0.F);
}

TEST_F(HomeTownSupplyFlowTest, MissingToolInterruptionFailureAndRetryUseSeparatePresses)
{
    // This profile draws failure then success from the lock's private stream.
    enter("supply-0");
    stand(townSupplyPoint(6));
    hold(90);
    release();
    ASSERT_EQ(supply().attempts,0U);
    ASSERT_FALSE(supply().doorOpen);
    takeTool();
    hold(55);
    EXPECT_GT(flow.townSupplyProgress(),.5F);
    release();
    EXPECT_EQ(flow.townSupplyProgress(),0.F);
    hold(45,false);
    EXPECT_EQ(supply().attempts,0U);
    release();
    hold(81);
    EXPECT_GT(flow.townSupplyFailure(),0.F);
    hold(89,false);
    EXPECT_EQ(flow.townSupplyFailure(),0.F);
    EXPECT_EQ(supply().attempts,1U);
    ASSERT_FALSE(supply().doorOpen);
    EXPECT_NE(flow.takeTownNotice().find("失败"),std::string::npos);
    release();
    ASSERT_TRUE(flow.returnToMainMenu());
    ASSERT_TRUE(flow.continueGame()) << flow.gameSession().persistenceMessage();
    ASSERT_EQ(supply().attempts,1U);
    hold(70);
    EXPECT_FALSE(supply().doorOpen);
    hold(11,false);
    ASSERT_TRUE(supply().doorOpen) << flow.takeTownNotice();
    EXPECT_FALSE(supply().doorBroken);
    EXPECT_EQ(supply().attempts,2U);
    EXPECT_EQ(flow.townSupplyTarget(),-1);
    const auto center = townSupplyPoint(6);
    EXPECT_FALSE(flow.gameSession().operateTownSupply(5,"open",center).succeeded);
    stand(townSupplyPoint(5));
    hold(20,false);
    EXPECT_FALSE(supply().opened[5]);
    release();
    hold(15);
    EXPECT_TRUE(supply().known[5]);
    ASSERT_TRUE(flow.returnToMainMenu());
    ASSERT_TRUE(flow.continueGame()) << flow.gameSession().persistenceMessage();
    EXPECT_EQ(flow.townSupplyTarget(),5);
    EXPECT_TRUE(supply().doorOpen);
    EXPECT_TRUE(supply().known[5]);
}

TEST_F(HomeTownSupplyFlowTest, ThresholdAlsoBlocksDroppedItemAndPickupByIdWhileDoorIsOpen)
{
    enter("supply-1");
    takeTool();
    hold(81);
    release();
    ASSERT_TRUE(supply().doorOpen) << flow.takeTownNotice();
    const auto &profile = flow.gameSession().profile();
    AssetInstanceId tool{};
    for (const auto &[id,asset] : profile.assets.records())
        if (asset.definitionId==kRaidLockpickId) tool=id;
    ASSERT_NE(tool,0U);
    const Vec2 inside{292,250}, outside{292,302};
    stand(outside);
    EXPECT_FALSE(flow.queryBaseGroundDropAt(tool,1,ItemOrientation::Degrees0,inside).canCommit);
    stand(inside);
    const auto result=flow.dropBaseGroundAssetAt(tool,1,ItemOrientation::Degrees0,inside,"stock-drop");
    ASSERT_TRUE(result.succeeded) << result.message;
    ASSERT_TRUE(flow.nearestBaseGroundAsset());
    stand(outside);
    EXPECT_TRUE(flow.baseGroundAssets().empty());
    EXPECT_FALSE(flow.nearestBaseGroundAsset());
    EXPECT_FALSE(flow.pickupBaseGroundAsset(tool,"stock-cross").succeeded);
    stand(inside);
    EXPECT_TRUE(flow.pickupBaseGroundAsset(tool,"stock-pickup").succeeded);
}

TEST_F(HomeTownSupplyFlowTest, CommittedMeleeRequiresAContactArcAndSavesDoorAndWearTogether)
{
    enter();
    stand(townSupplyPoint(6));
    const auto &session = flow.gameSession();
    const auto knife = equippedAsset(session.profile(),EquipmentSlotKind::QuickMelee);
    ASSERT_TRUE(knife);
    const auto durability = [&] { return session.profile().assets.find(*knife)->currentDurability; };
    const auto use = publishedContentRegistry().item(alpha_content::utilityKnife).meleeUse;
    ASSERT_TRUE(use);
    const auto original = durability();
    const auto strike = [&](Vec2 point, bool heavy, bool failSave = false) {
        SCOPED_TRACE(::testing::Message() << "aim y=" << point.y
                     << " heavy=" << heavy << " failSave=" << failSave);
        BaseInput aim;
        aim.aimWorldPosition = point;
        for (int i=0;i<30;++i) flow.updateBase(aim,.05F);

        // Aim frames can queue a daily save. Drain it before blocking the light
        // strike's own write, or save protection can pause input before the hit.
        const auto blocked = dir.path()/"profile.tmp.json";
        if (failSave) {
            ASSERT_TRUE(flow.gameSession().checkpointWorldClock());
            ASSERT_FALSE(session.baseDailyCheckpointStatus().outstanding());
            ASSERT_FALSE(session.baseDailySaveBlocked());
            static_cast<void>(flow.takeTownNotice());
            ASSERT_TRUE(std::filesystem::create_directory(blocked));
        }
        const auto effortBefore=session.profile().homeFounding.town.survival.stamina;
        aim.meleeHeavyJustPressed = aim.meleeHeavyHeld = heavy;
        aim.meleeJustPressed = aim.meleePressed = !heavy;
        flow.updateBase(aim,.05F);
        if (failSave) {
            ASSERT_TRUE(std::filesystem::remove(blocked));
            EXPECT_EQ(flow.takeTownNotice(),"temporary save could not be written");
            EXPECT_FALSE(session.baseDailySaveBlocked());
            EXPECT_EQ(supply().doorDamage,0);
            EXPECT_EQ(durability(),original);
        }
        aim.meleeJustPressed = aim.meleeHeavyJustPressed = false;
        if (heavy)
            for (int i=0;i<9;++i) flow.updateBase(aim,.05F);
        ASSERT_TRUE(flow.baseWorld().melee().result().attempted);
        ASSERT_TRUE(flow.baseWorld().melee().result().committed);
        EXPECT_EQ(flow.baseWorld().melee().heavySwing(),heavy);
        EXPECT_NEAR(session.profile().homeFounding.town.survival.stamina,
                    effortBefore-(heavy ? 25.0 : 12.0),0.001);
        for (int i=0;i<3;++i) flow.updateBase(aim,.05F);
        release();
    };
    ASSERT_NO_FATAL_FAILURE(strike({292,480},false));
    EXPECT_EQ(supply().doorDamage,0);
    EXPECT_EQ(durability(),original);
    ASSERT_NO_FATAL_FAILURE(strike({292,160},false,true));
    EXPECT_EQ(supply().doorDamage,0);
    EXPECT_EQ(durability(),original);
    ASSERT_NO_FATAL_FAILURE(strike({292,160},false));
    EXPECT_EQ(supply().doorDamage,use->damage) << flow.takeTownNotice();
    EXPECT_EQ(durability(),original-use->wearPerHitCenti);
    ASSERT_NO_FATAL_FAILURE(strike({292,160},true));
    EXPECT_EQ(supply().doorDamage,3*use->damage) << flow.takeTownNotice();
    EXPECT_EQ(durability(),original-2*use->wearPerHitCenti);
    ASSERT_TRUE(flow.returnToMainMenu());
    ASSERT_TRUE(flow.continueGame());
    EXPECT_EQ(supply().doorDamage,3*use->damage);
    EXPECT_EQ(durability(),original-2*use->wearPerHitCenti);
}

TEST_F(HomeTownSupplyFlowTest, FailedRoomCommitKeepsActiveLightAndDoesNotSpendItTwice)
{
    const auto &content = publishedContentRegistry();
    auto profile = makeNewHomeProfile("town-door-rollback",content,kFixedHomeTownLayout);
    auto &town = profile.homeFounding.town;
    const auto door = shop.doors.front().outdoorPoint;
    town.hasPlayerPosition = true;
    town.playerPosition = door;
    const auto &flare = content.item(kThrownIlluminationItemId);
    AssetInstanceId id{};
    for (const auto &[assetId, asset] : profile.assets.records()) {
        if (asset.definitionId != alpha_content::chestRig) continue;
        const auto &pockets = content.item(asset.definitionId).containerCompartments;
        for (std::uint32_t i = 0; i < pockets.size(); ++i) {
            if (pockets[i].pocketKind != ContainerPocketKind::General) continue;
            const auto slot = ProfileContainerId::compartment(assetId,i);
            if (const auto fit = findFirstProfileFit(profile,content,slot,flare,ItemOrientation::Degrees0)) {
                id = profile.assets.create(flare,StoredAssetLocation{slot,*fit},2);
                break;
            }
        }
        break;
    }
    ASSERT_NE(id,0U);
    const auto saved=SaveRepository{dir.path()}.save(profile,content.contentVersion());
    ASSERT_TRUE(saved.succeeded) << saved.message;
    flow.configurePersistence(dir.path());
    ASSERT_TRUE(flow.continueGame()) << flow.gameSession().persistenceMessage();
    auto &session = flow.gameSession();
    const auto &world = flow.baseWorld();
    ASSERT_TRUE(world.nearbyTownDoor());
    const CommandContext command{session.profile().revision,"street-flare"};
    const auto thrown = session.throwThrowable(id,{door.x,door.y+100},command);
    ASSERT_TRUE(thrown.succeeded) << thrown.message;
    for (int i=0; i<12; ++i) release();
    ASSERT_TRUE(world.thrownIllumination().source());
    ASSERT_TRUE(session.checkpointWorldClock());
    ASSERT_FALSE(session.baseDailyCheckpointStatus().outstanding());
    const auto blocked = dir.path()/"profile.tmp.json";
    static_cast<void>(flow.takeTownNotice());
    ASSERT_TRUE(std::filesystem::create_directory(blocked));
    hold(1);
    ASSERT_TRUE(std::filesystem::remove(blocked));
    EXPECT_FALSE(flow.takeTownNotice().empty());
    EXPECT_FALSE(world.townRoom());
    EXPECT_TRUE(session.profile().homeFounding.town.roomId.empty());
    ASSERT_TRUE(world.thrownIllumination().source());
    EXPECT_EQ(world.thrownIllumination().source()->landing.effectIdentity,command.transactionId);
    ASSERT_TRUE(session.profile().assets.find(id));
    EXPECT_EQ(session.profile().assets.find(id)->quantity,1U);
    if (session.baseDailySaveBlocked()) ASSERT_TRUE(session.retryBaseDailySave());
    release();
    hold(1);
    EXPECT_EQ(world.townRoom(),&shop) << flow.takeTownNotice();
    EXPECT_FALSE(world.thrownIllumination().active());
    ASSERT_TRUE(session.profile().assets.find(id));
    EXPECT_EQ(session.profile().assets.find(id)->quantity,1U);
}

TEST_F(HomeTownSupplyFlowTest, RealWeaponMissLeavesDoorIntactAndOnlyActualImpactBreaksIt)
{
    // A legal in-memory profile with the last point of door durability left.
    // Fire real rounds, including a miss, without writing to the player's slot.
    const auto &content = publishedContentRegistry();
    auto profile = makeNewHomeProfile("supply-shot",content,kFixedHomeTownLayout);
    auto &town = profile.homeFounding.town;
    town.supply.doorDamage = kTownSupplyDoorHealth-1;
    town.roomId = shop.id;
    town.playerPosition = {246,348};
    town.hasPlayerPosition = true;
    const auto gun = profile.assets.create(content.item(alpha_content::pistol),
        EquippedAssetLocation{EquipmentSlotKind::Sidearm});
    const auto mag = profile.assets.create(content.item(alpha_content::pistolMagazine),
        InstalledMagazineLocation{gun});
    profile.assets.findMutable(mag)->magazineRounds.assign(5U,{alpha_content::ammunition,std::nullopt});
    profile.assets.findMutable(gun)->chamberedRound = MagazineRoundRecord{alpha_content::ammunition,std::nullopt};
    const auto written = SaveRepository{dir.path()}.save(profile,content.contentVersion());
    ASSERT_TRUE(written.succeeded) << written.message;
    flow.configurePersistence(dir.path());
    ASSERT_TRUE(flow.continueGame()) << flow.gameSession().persistenceMessage();
    ASSERT_NE(flow.townSupplyTarget(),6);
    const auto shoot = [&](Vec2 target) {
        BaseInput aim;
        aim.aimWorldPosition = target;
        for (int i=0;i<30;++i) flow.updateBase(aim,.04F);
        aim.firePressed=aim.fireJustPressed=aim.firePhysicallyPressed=true;
        flow.updateBase(aim,.04F);
        ASSERT_TRUE(flow.baseWorld().shotFiredLastUpdate()) << flow.gameSession().persistenceMessage();
        for (int i=0;i<10;++i) release();
    };
    shoot({520,350});
    ASSERT_FALSE(supply().doorOpen);
    EXPECT_EQ(supply().doorDamage,kTownSupplyDoorHealth-1);
    shoot({292,269});
    ASSERT_TRUE(supply().doorBroken) << flow.takeTownNotice();
    EXPECT_TRUE(supply().doorOpen);
    EXPECT_EQ(supply().attempts,0U);
    EXPECT_EQ(flow.gameSession().profile().assets.find(mag)->magazineRounds.size(),3U);
    ASSERT_TRUE(flow.returnToMainMenu());
    ASSERT_TRUE(flow.continueGame());
    EXPECT_TRUE(supply().doorBroken);
    EXPECT_TRUE(supply().doorOpen);
}
} // namespace

TEST_F(HomeTownSupplyFlowTest, SprintUsesResolvedTravelAndHeavyChargeCanBeCancelled) {
    enter();
    const auto &state=flow.gameSession().profile().homeFounding.town.survival;
    stand({400,486});
    BaseInput input;
    input.sprint=true;
    input.moveDown=true;
    for(int i=0;i<4;++i) flow.updateBase(input,.05F);
    const auto blocked=state.stamina;
    for(int i=0;i<6;++i) flow.updateBase(input,.05F);
    EXPECT_NEAR(state.stamina,blocked,0.001);
    input.moveDown=false;
    input.moveLeft=true;
    for(int i=0;i<4;++i) flow.updateBase(input,.05F);
    EXPECT_NEAR(state.stamina,blocked-2.4,0.001);
    release();
    const auto before=state.stamina;
    BaseInput charge;
    charge.meleeHeavyHeld=charge.meleeHeavyJustPressed=true;
    flow.updateBase(charge,.05F);
    release();
    EXPECT_NEAR(state.stamina,before,0.001);
    ASSERT_TRUE(flow.returnToMainMenu());
    ASSERT_TRUE(flow.continueGame());
    EXPECT_NEAR(flow.gameSession().profile().homeFounding.town.survival.stamina,before,0.001);
}

TEST_F(HomeTownSupplyFlowTest, SecondApproachIsTheOnlySourceAfterInterruptedInspection) {
    enter();
    stand({204,378});
    auto targets=flow.townSupplyTargets();
    ASSERT_EQ(targets.size(),2U);
    ASSERT_EQ(targets[0],0);
    ASSERT_EQ(targets[1],2);
    ASSERT_TRUE(flow.cycleTownSupply(1));
    const auto selected=flow.townSupplyTarget();
    ASSERT_EQ(selected,targets[1]);
    RecordProperty("first",std::to_string(targets[0])+","+std::string(townSupplyItemId(targets[0])));
    RecordProperty("second",std::to_string(selected)+","+std::string(townSupplyItemId(selected)));
    RecordProperty("beforeQty",supply().remaining[selected]);
    hold(1);
    RecordProperty("openedQty",supply().remaining[selected]);
    ASSERT_TRUE(supply().opened[selected]);
    stand(townSupplyPoint(3));release();
    RecordProperty("cancelQty",supply().remaining[selected]);
    EXPECT_FALSE(supply().known[selected]);
    // The cooler's targeting point remains unchanged. Approach from the
    // aisle instead of teleporting onto that point inside the new footprint.
    stand({204,344});
    BaseInput approach;
    approach.moveLeft=true;
    flow.updateBase(approach,.05F);
    flow.updateBase(approach,.05F);
    release();
    ASSERT_FLOAT_EQ(flow.baseWorld().playerPosition().x+flow.baseWorld().playerSize().x*.5F,190.F);
    ASSERT_EQ(flow.townSupplyTarget(),selected);
    hold(20);release();
    ASSERT_TRUE(supply().known[selected]);
    hold(1);release();
    ASSERT_EQ(supply().remaining[selected],1);
    transfer(selected,"take");
    ASSERT_EQ(supply().remaining[selected],0);
    EXPECT_EQ(supply().remaining[targets[0]],1);
    const auto &p=flow.gameSession().profile();
    const auto carried=carriedAssetIds(p);
    ASSERT_TRUE(std::ranges::any_of(carried,[&](const auto id){
        return p.assets.find(id)->definitionId.value()==townSupplyItemId(selected);
    }));
}

TEST_F(HomeTownSupplyFlowTest, OldIslandBodyAndAnchorRestoreIndependently)
{
    enter();
    stand({204,344});
    hold(1);
    release();
    auto p=flow.gameSession().profile();
    ASSERT_TRUE(p.basePlayerEffects);
    const auto size=flow.baseWorld().playerSize();
    p.homeFounding.town.playerPosition={164,353};
    p.basePlayerEffects->playerPosition={286-size.x*.5F,350-size.y*.5F};
    const auto &content=publishedContentRegistry();
    const auto restored=deserializeProfileEnvelope(serializeProfileEnvelope(p,content.contentVersion()),content);
    ASSERT_TRUE(restored.profile)<<restored.message;
    ASSERT_TRUE(restored.profile->basePlayerEffects);
    const auto anchor=restored.profile->homeFounding.town.playerPosition;
    const auto pos=restored.profile->basePlayerEffects->playerPosition;
    EXPECT_FLOAT_EQ(anchor.x,164.F);
    EXPECT_FLOAT_EQ(anchor.y,331.F);
    EXPECT_FLOAT_EQ(pos.x+size.x*.5F,286.F);
    EXPECT_FLOAT_EQ(pos.y+size.y*.5F,331.F);
}
