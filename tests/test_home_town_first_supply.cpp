#include "game_session.h"
#include "home_founding_domain.h"
#include "home_town_progress.h"
#include "home_town_rooms.h"
#include "home_town_supply.h"
#include "test_temp_directory.h"

#include <gtest/gtest.h>
#include <filesystem>
#include <limits>

namespace {
const auto &content=publishedContentRegistry();

ProfileState inStore() {
    auto profile=makeNewHomeProfile("town-first-supply",content,kFixedHomeTownLayout);
    auto &town=profile.homeFounding.town;
    town.roomId="food";
    town.hasPlayerPosition=true;
    town.playerPosition=townSupplyPoint(0);
    return profile;
}

HomeTownActionResult operate(ProfileState &p,int i,std::string_view action,int damage=0) {
    return operateHomeTownSupply(p,content,i,action,p.homeFounding.town.playerPosition,damage);
}

void collect(ProfileState &p,int i) {
    p.homeFounding.town.playerPosition=townSupplyPoint(i);
    for (const auto action:{"open","identify","take"}) {
        const auto result=operate(p,i,action);
        ASSERT_TRUE(result.succeeded)<<i<<" "<<action<<" "<<result.message;
    }
}

unsigned count(const ProfileState &p,int i,bool carried) {
    unsigned quantity{};
    for (const auto &[id,asset]:p.assets.records())
        if (asset.definitionId.value()==townSupplyItemId(i) && assetIsCarried(p,id)==carried)
            quantity+=asset.quantity;
    return quantity;
}

void reload(ProfileState &p) {
    auto restored=deserializeProfileEnvelope(serializeProfileEnvelope(p,content.contentVersion()),content);
    ASSERT_TRUE(restored.profile)<<restored.message;
    ASSERT_EQ(profileStateFingerprint(*restored.profile),profileStateFingerprint(p));
    p=std::move(*restored.profile);
}
}

TEST(HomeTownFirstSupplyTest, IndividualSearchSurvivesInterruptionAndPutBackDoesNotDuplicate) {
    auto p=inStore();
    const auto before=profileStateFingerprint(p);
    EXPECT_FALSE(homeTownSearch(p,content,"food").succeeded);
    EXPECT_FALSE(operate(p,0,"identify").succeeded);
    EXPECT_FALSE(operate(p,-1,"open").succeeded);
    EXPECT_FALSE(operate(p,7,"open").succeeded);
    EXPECT_FALSE(operate(p,3,"open").succeeded);
    EXPECT_FALSE(operateHomeTownSupply(p,content,3,"open",townSupplyPoint(3)).succeeded);
    EXPECT_EQ(profileStateFingerprint(p),before);
    ASSERT_TRUE(operate(p,0,"open").succeeded);
    reload(p);
    EXPECT_TRUE(p.homeFounding.town.supply.opened[0]);
    EXPECT_FALSE(p.homeFounding.town.supply.known[0]);
    EXPECT_FALSE(operate(p,0,"take").succeeded);
    ASSERT_TRUE(operate(p,0,"identify").succeeded);
    reload(p);
    EXPECT_EQ(p.homeFounding.town.supply.remaining[0],1);
    ASSERT_TRUE(operate(p,0,"take").succeeded);
    EXPECT_FALSE(operate(p,0,"take").succeeded);
    EXPECT_EQ(count(p,0,true),1U);
    EXPECT_FALSE(p.homeFounding.town.supply.opened[1]);
    EXPECT_EQ(p.homeFounding.town.supply.remaining[2],1);
    ASSERT_TRUE(operate(p,0,"put").succeeded);
    EXPECT_FALSE(operate(p,0,"put").succeeded);
    EXPECT_EQ(count(p,0,true),0U);
    reload(p);
    EXPECT_TRUE(p.homeFounding.town.supply.known[0]);
    EXPECT_EQ(p.homeFounding.town.supply.remaining[0],1);
    ASSERT_TRUE(operate(p,0,"take").succeeded);
    EXPECT_EQ(count(p,0,true),1U);
}

TEST(HomeTownFirstSupplyTest, OnlyCarriedToolCountsAndStockRequiresPhysicalCrossing) {
    auto p=inStore();
    auto &town=p.homeFounding.town;
    town.playerPosition=townSupplyPoint(6);
    static_cast<void>(p.assets.create(content.item(kRaidLockpickId),
        StoredAssetLocation{ProfileContainerId::stash(),{0,0}}));
    EXPECT_FALSE(operate(p,6,"unlock").succeeded);
    EXPECT_FALSE(operate(p,6,"fail").succeeded);
    EXPECT_EQ(town.supply.attempts,0U);
    collect(p,3);
    EXPECT_FALSE(operate(p,3,"take").succeeded);
    EXPECT_FALSE(operate(p,6,"unlock").succeeded);
    town.playerPosition=townSupplyPoint(6);
    ASSERT_TRUE(operate(p,6,"fail").succeeded);
    EXPECT_FALSE(town.supply.doorOpen);
    reload(p);
    EXPECT_EQ(p.homeFounding.town.supply.attempts,1U);
    ASSERT_TRUE(operate(p,6,"unlock").succeeded);
    EXPECT_FALSE(p.homeFounding.town.supply.doorBroken);
    EXPECT_FALSE(operate(p,5,"open").succeeded);
    collect(p,4);
    collect(p,5);
    reload(p);
    EXPECT_TRUE(p.homeFounding.town.supply.doorOpen);
    EXPECT_EQ(p.homeFounding.town.supply.attempts,2U);
    EXPECT_FALSE(operate(p,5,"take").succeeded);
    EXPECT_FALSE(operate(p,0,"open").succeeded);
}

TEST(HomeTownFirstSupplyTest, DoorDamageAccumulatesAndSaturatesAcrossReload) {
    auto p=inStore();
    EXPECT_FALSE(operate(p,6,"hit",0).succeeded);
    EXPECT_FALSE(operate(p,6,"hit",-10).succeeded);
    ASSERT_TRUE(operate(p,6,"hit",37).succeeded);
    reload(p);
    EXPECT_EQ(p.homeFounding.town.supply.doorDamage,37);
    EXPECT_FALSE(p.homeFounding.town.supply.doorOpen);
    ASSERT_TRUE(operate(p,6,"hit",std::numeric_limits<int>::max()).succeeded);
    EXPECT_FALSE(operate(p,6,"hit",1).succeeded);
    reload(p);
    EXPECT_TRUE(p.homeFounding.town.supply.doorOpen);
    EXPECT_TRUE(p.homeFounding.town.supply.doorBroken);
    EXPECT_EQ(p.homeFounding.town.supply.doorDamage,kTownSupplyDoorHealth);
    EXPECT_FALSE(operate(p,4,"open").succeeded);
}

TEST(HomeTownFirstSupplyTest, DoorMeleeWearRequiresAReachableHitAndUsableWeapon) {
    auto p=inStore();
    const auto id=equippedAsset(p,EquipmentSlotKind::QuickMelee);
    ASSERT_TRUE(id);
    auto *tool=p.assets.findMutable(*id);
    const auto &use=content.item(tool->definitionId).meleeUse;
    ASSERT_TRUE(use);
    const auto initial=tool->currentDurability;
    EXPECT_FALSE(operate(p,6,"melee",use->damage).succeeded);
    p.homeFounding.town.playerPosition=townSupplyPoint(6);
    EXPECT_FALSE(operate(p,6,"melee",0).succeeded);
    EXPECT_EQ(tool->currentDurability,initial);
    ASSERT_TRUE(operate(p,6,"melee",use->damage).succeeded);
    EXPECT_EQ(tool->currentDurability,initial-use->wearPerHitCenti);
    EXPECT_EQ(p.homeFounding.town.supply.doorDamage,use->damage);
    tool->currentDurability=0;
    const auto before=profileStateFingerprint(p);
    EXPECT_FALSE(operate(p,6,"melee",use->damage).succeeded);
    EXPECT_EQ(profileStateFingerprint(p),before);
}

TEST(HomeTownFirstSupplyTest, TransferOneFromStackOrUseHouseMealWithoutVisitingShop) {
    for (const bool house:{false,true}) {
        auto p=inStore();
        if (house) {
            auto &town=p.homeFounding.town;
            town.roomId="house";
            town.playerPosition=findHomeTownRoom("house")->doors.front().insidePoint;
            ASSERT_TRUE(homeTownSearch(p,content,"house").succeeded);
        } else {
            collect(p,0);
            collect(p,1);
            EXPECT_EQ(count(p,0,true),2U);
            for (const auto &[id,a]:p.assets.records())
                if (a.definitionId.value()==townSupplyItemId(0)) EXPECT_EQ(a.quantity,2U);
        }
        const auto &plot=homePlotDefinitions(kFixedHomeTownLayout).front();
        p.homeFounding.town.roomId.clear();
        p.homeFounding.town.playerPosition=plot.corePosition;
        EXPECT_FALSE(homeTownDeliverFood(p,content).succeeded);
        ASSERT_TRUE(executeHomeFounding(p,content,plot.id,kFoundingRegion,plot.corePosition,
                                        {p.revision,"house-choose"}).succeeded);
        p.homeFounding.town.playerPosition.x+=200;
        EXPECT_FALSE(homeTownDeliverFood(p,content).succeeded);
        p.homeFounding.town.playerPosition=plot.corePosition;
        ASSERT_TRUE(homeTownDeliverFood(p,content).succeeded);
        reload(p);
        EXPECT_FALSE(homeTownDeliverFood(p,content).succeeded);
        EXPECT_EQ(count(p,0,true),house?0U:1U);
        EXPECT_EQ(count(p,0,false),1U);
        EXPECT_EQ(p.homeFounding.town.supply.remaining[0],house?1:0);
        EXPECT_FALSE(p.homeFounding.town.supply.doorOpen);
    }
}

TEST(HomeTownFirstSupplyTest, FullBagAndFullStashPreserveItemsAndProgress) {
    auto p=inStore();
    collect(p,0);
    const auto &filler=content.item(kRaidLockpickId);
    while (storeTownLoot(p,content,filler,1)) {}
    p.homeFounding.town.playerPosition=townSupplyPoint(2);
    ASSERT_TRUE(operate(p,2,"open").succeeded);
    ASSERT_TRUE(operate(p,2,"identify").succeeded);
    const auto fullPack=profileStateFingerprint(p);
    EXPECT_FALSE(operate(p,2,"take").succeeded);
    EXPECT_EQ(profileStateFingerprint(p),fullPack);
    const auto &plot=homePlotDefinitions(kFixedHomeTownLayout).back();
    p.homeFounding.town.roomId.clear();
    p.homeFounding.town.playerPosition=plot.corePosition;
    ASSERT_TRUE(executeHomeFounding(p,content,plot.id,kFoundingRegion,plot.corePosition,
                                    {p.revision,"home"}).succeeded);
    const auto stash=ProfileContainerId::stash();
    const auto size=profileContainerSize(p,content,stash);
    for (int y=0; y<size.height; ++y)
        for (int x=0; x<size.width; ++x)
            static_cast<void>(p.assets.create(filler,StoredAssetLocation{stash,{x,y}}));
    EXPECT_TRUE(validateProfileState(p,content).valid);
    const auto fullStash=profileStateFingerprint(p);
    EXPECT_FALSE(homeTownDeliverFood(p,content).succeeded);
    EXPECT_EQ(profileStateFingerprint(p),fullStash);
}

TEST(HomeTownFirstSupplyTest, FailedSavesAndStaleMovementCannotResetOrDuplicateInventory) {
    raidline::test::TemporaryDirectory dir{"raidline-town-supply-"};
    GameSession session;
    session.configurePersistence(dir.path());
    ASSERT_TRUE(session.startNewProfile("supply-write",true,kFixedHomeTownLayout));
    const auto &plot=homePlotDefinitions(kFixedHomeTownLayout).front();
    ASSERT_TRUE(session.establishHome(plot.id,kFoundingRegion,plot.corePosition));
    auto town=session.profile().homeFounding.town;
    town.roomId="food";
    town.hasPlayerPosition=true;
    town.playerPosition=townSupplyPoint(0);
    ASSERT_TRUE(session.saveHomeTownProgress(town).succeeded);
    for (const auto action:{"open","identify"})
        ASSERT_TRUE(session.operateTownSupply(0,action,town.playerPosition).succeeded);
    const auto block=dir.path()/"profile.tmp.json";
    const auto before=profileStateFingerprint(session.profile());
    ASSERT_TRUE(std::filesystem::create_directory(block));
    EXPECT_FALSE(session.operateTownSupply(0,"take",town.playerPosition).succeeded);
    EXPECT_EQ(profileStateFingerprint(session.profile()),before);
    ASSERT_TRUE(std::filesystem::remove(block));
    ASSERT_TRUE(session.operateTownSupply(0,"take",town.playerPosition).succeeded);
    town.roomId.clear();
    town.playerPosition=plot.corePosition;
    ASSERT_TRUE(session.saveHomeTownProgress(town).succeeded);
    EXPECT_EQ(session.profile().homeFounding.town.supply.remaining[0],0);
    const auto beforeDelivery=profileStateFingerprint(session.profile());
    ASSERT_TRUE(std::filesystem::create_directory(block));
    EXPECT_FALSE(session.deliverHomeTownFood().succeeded);
    EXPECT_EQ(profileStateFingerprint(session.profile()),beforeDelivery);
    ASSERT_TRUE(std::filesystem::remove(block));
    ASSERT_TRUE(session.deliverHomeTownFood().succeeded);
    GameSession restored;
    restored.configurePersistence(dir.path());
    ASSERT_TRUE(restored.continueProfile());
    EXPECT_TRUE(restored.profile().homeFounding.town.returnedFood);
    EXPECT_EQ(count(restored.profile(),0,false),1U);
    EXPECT_FALSE(restored.deliverHomeTownFood().succeeded);
}
