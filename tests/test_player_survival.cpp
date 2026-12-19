#include "game_session.h"
#include "alpha_content_ids.h"
#include "base_ground_domain.h"
#include "base_medical_service_domain.h"
#include "base_resource_domain.h"
#include "economy_domain.h"
#include "game_flow.h"
#include "medical_domain.h"
#include "profile_ui_command.h"
#include "profile_ui_test_wait.h"
#include "test_temp_directory.h"
#include "home_founding_domain.h"
#include "home_town_progress.h"
#include "home_town_supply.h"
#include "player_survival.h"
#include <gtest/gtest.h>
#include <cmath>
#include <limits>

namespace {
const auto &registry=publishedContentRegistry();
ProfileState freshTown() {
    return makeNewHomeProfile("town-survival",registry,kFixedHomeTownLayout);
}
}
TEST(TownSurvival, ActiveTimeAndRecoveryDelayAreIndependentOfUpdateRate) {
    for (const int hz : {30,60,120}) {
        PlayerSurvival s;
        for (int i=0;i<5*hz;++i) advanceTownSurvival(s,1.0/hz,true);
        EXPECT_NEAR(s.stamina,40,0.00001);
        EXPECT_NEAR(s.satiety,69.625,0.00001);
        EXPECT_NEAR(s.water,74.5,0.00001);
        for (int i=0;i<2*hz;++i) advanceTownSurvival(s,1.0/hz,false);
        EXPECT_NEAR(s.stamina,55,0.00001);
        const auto old=s;
        advanceTownSurvival(s,0,true);
        advanceTownSurvival(s,std::numeric_limits<double>::quiet_NaN(),true);
        EXPECT_EQ(s,old);
    }
}
TEST(TownSurvival, EmptyNeedsLimitEffortButPermitWalkingAndRecovery) {
    PlayerSurvival s{0,0,50};
    EXPECT_EQ(townStaminaLimit(s),50);
    EXPECT_EQ(townStaminaRecovery(s),5);
    chargeTownSwing(s,true);
    chargeTownSwing(s,false);
    EXPECT_FALSE(townCanSwing(s,true));
    EXPECT_TRUE(townCanSwing(s,false));
    advanceTownSurvival(s,2,true);
    EXPECT_FALSE(townCanSprint(s));
    advanceTownSurvival(s,4,false);
    EXPECT_EQ(s.stamina,15);
    EXPECT_FALSE(townCanSprint(s));
    advanceTownSurvival(s,2,false);
    EXPECT_TRUE(townCanSprint(s));
    EXPECT_TRUE(validPlayerSurvival(s));
}
TEST(TownSurvival, EitherEmptyNeedStartsOneClockAndBothOnlyIncreaseItsDamage) {
    for (const int hz : {30,60,120}) {
        PlayerSurvival s{0,3,50}; // Water reaches zero 45 seconds into the same clock.
        int lost{};
        for (int i=1;i<=60*hz;++i) {
            lost+=advanceTownSurvival(s,1.0/hz,false);
            if (i==30*hz-1) EXPECT_EQ(lost,0);
            if (i==30*hz || i==60*hz-1) EXPECT_EQ(lost,1);
        }
        EXPECT_EQ(lost,3);
        EXPECT_EQ(s.effectiveHealthLimit,97);
        EXPECT_NEAR(s.deprivationSeconds,0,1e-6);
        EXPECT_TRUE(validPlayerSurvival(s));
    }
    PlayerSurvival batch{0,3,50};
    EXPECT_EQ(advanceTownSurvival(batch,60,false),3);
    PlayerSurvival crossing{70,1,100};
    EXPECT_EQ(advanceTownSurvival(crossing,44,false),0);
    EXPECT_NEAR(crossing.deprivationSeconds,29,1e-6);
    EXPECT_EQ(advanceTownSurvival(crossing,1,false),1);
    crossing.effectiveHealthLimit=kTownMinimumHealthLimit;
    EXPECT_EQ(advanceTownSurvival(crossing,30,false),1);
    EXPECT_EQ(crossing.effectiveHealthLimit,kTownMinimumHealthLimit);
}

TEST(TownSurvival, OnlyReplenishingBothNeedsStopsTheClockAndFoodRestoresStaminaLimitGradually) {
    PlayerSurvival s{0,0,50};
    EXPECT_EQ(advanceTownSurvival(s,29,false),0);
    applyTownNutrition(s,70,0);
    EXPECT_EQ(townStaminaLimit(s),50);
    EXPECT_EQ(advanceTownSurvival(s,1,false),1);
    EXPECT_EQ(townStaminaLimit(s),52);
    EXPECT_EQ(s.stamina,52);
    EXPECT_EQ(advanceTownSurvival(s,7,false),0);
    applyTownNutrition(s,s.satiety,80);
    EXPECT_EQ(s.deprivationSeconds,0);
    EXPECT_EQ(s.effectiveHealthLimit,99);
    EXPECT_EQ(advanceTownSurvival(s,30,false),0);
    EXPECT_EQ(s.effectiveHealthLimit,99);
    EXPECT_EQ(townStaminaLimit(s),100);
    EXPECT_TRUE(validPlayerSurvival(s));
    EXPECT_FALSE(townProvisionIsDrink("item.loot.canned_meal"));
    EXPECT_TRUE(townProvisionIsDrink("item.loot.sealed_water"));
    EXPECT_TRUE(townProvisionIsDrink("item.loot.cola_basic"));
}

TEST(TownSurvival, MedicalSuppliesRespectTheDamagedLimitAndOnlyPaidTreatmentRepairsIt) {
    auto p=freshTown();
    p.currentHealth=83;
    p.homeFounding.town.survival.effectiveHealthLimit=85;
    const auto kit=p.assets.nextAssetId();
    ASSERT_TRUE(storeTownLoot(p,registry,registry.item(alpha_content::medkit),1));
    auto legacy=p;
    ASSERT_TRUE(executeHeal(legacy,registry,kit,HealAccess::CarriedOnly,{legacy.revision,"legacy-heal"}).succeeded);
    EXPECT_EQ(legacy.currentHealth,85);
    const auto treated=executeMedicalUse(p,registry,kit,MedicalAccess::CarriedOnly,{p.revision,"personal"});
    ASSERT_TRUE(treated.succeeded)<<treated.message;
    EXPECT_EQ(treated.healedAmount,2);
    EXPECT_EQ(p.currentHealth,85);
    EXPECT_FALSE(queryMedicalUse(p,registry,kit,MedicalAccess::CarriedOnly).canCommit);
    const auto charges=p.assets.find(kit)->remainingCharges;
    const auto plan=queryBaseMedicalService(p,registry);
    EXPECT_EQ(plan.missingHealth,15);
    p.currency=plan.quotedCurrency;
    const auto paid=executeBaseMedicalService(p,registry,{},{p.revision,"repair-limit"});
    ASSERT_TRUE(paid.succeeded)<<paid.message;
    EXPECT_EQ(playerHealthLimit(p),100);
    EXPECT_EQ(p.currentHealth,100);
    EXPECT_EQ(p.currency,0U);
    EXPECT_EQ(p.assets.find(kit)->remainingCharges,charges);
}

TEST(TownSurvival, LiveTownClockResumesAtTheLastFractionAndLethalDeprivationUsesRescue) {
    for (int hp : {77,1}) {
        raidline::test::TemporaryDirectory dir{"raidline-deprivation-"};
        auto p=freshTown();
        p.currentHealth=hp;
        p.homeFounding.town.survival={0,0,50,0,false,50,29.95,80};
        ASSERT_TRUE(SaveRepository{dir.path()}.save(p,registry.contentVersion()).succeeded);
        GameFlow flow;
        flow.configurePersistence(dir.path());
        ASSERT_TRUE(flow.continueGame())<<flow.gameSession().persistenceMessage();
        flow.updateBase({},0.F);
        EXPECT_EQ(flow.gameSession().profile().currentHealth,hp);
        flow.updateBase({},.1F);
        const auto &profile=flow.gameSession().profile();
        EXPECT_EQ(profile.currentHealth,hp==1 ? kTownMinimumHealthLimit : hp-2);
        EXPECT_EQ(playerHealthLimit(profile),78);
        EXPECT_NEAR(profile.homeFounding.town.survival.deprivationSeconds,.05,1e-6);
        ASSERT_TRUE(flow.returnToMainMenu())<<flow.gameSession().persistenceMessage();
        ASSERT_TRUE(flow.continueGame());
        EXPECT_EQ(flow.gameSession().profile().currentHealth,hp==1 ? kTownMinimumHealthLimit : hp-2);
        EXPECT_EQ(playerHealthLimit(flow.gameSession().profile()),78);
    }
}

TEST(TownSurvival, RejectedMeleeStillCancelsMedicalAndBlocksSimultaneousFireUntilRelease) {
    for (bool heavy : {false,true}) {
        raidline::test::TemporaryDirectory dir{"raidline-exhausted-"};
        auto p=freshTown();
        p.currentHealth=75;
        p.homeFounding.town.survival={70,75,0,1,true};
        const auto kit=p.assets.nextAssetId();
        ASSERT_TRUE(storeTownLoot(p,registry,registry.item(alpha_content::medkit),1));
        const auto gun=p.assets.create(registry.item(alpha_content::pistol),EquippedAssetLocation{EquipmentSlotKind::Sidearm});
        const auto mag=p.assets.create(registry.item(alpha_content::pistolMagazine),InstalledMagazineLocation{gun});
        p.assets.findMutable(mag)->magazineRounds.assign(5U,{alpha_content::ammunition,std::nullopt});
        p.assets.findMutable(gun)->chamberedRound=MagazineRoundRecord{alpha_content::ammunition,std::nullopt};
        ASSERT_TRUE(SaveRepository{dir.path()}.save(p,registry.contentVersion()).succeeded);
        GameFlow flow;
        flow.configurePersistence(dir.path());
        ASSERT_TRUE(flow.continueGame());
        auto &session=flow.gameSession();
        BaseInput input;
        input.aimWorldPosition=flow.baseWorld().playerPosition();
        input.aimWorldPosition->x+=300.F;
        flow.updateBase(input,.04F);
        ASSERT_TRUE(session.startAlphaMedical(kit))<<session.persistenceMessage();
        input.meleeHeavyHeld=input.meleeHeavyJustPressed=heavy;
        input.meleePressed=input.meleeJustPressed=!heavy;
        input.firePhysicallyPressed=input.firePressed=input.fireJustPressed=true;
        flow.updateBase(input,.04F);
        EXPECT_FALSE(session.raidActionState().active());
        EXPECT_FALSE(flow.baseWorld().shotFiredLastUpdate());
        EXPECT_FALSE(flow.baseWorld().melee().result().attempted);
        EXPECT_FALSE(flow.baseWorld().melee().chargingHeavy());
        input.meleeHeavyHeld=input.meleeHeavyJustPressed=input.meleePressed=input.meleeJustPressed=false;
        input.fireJustPressed=false;
        flow.updateBase(input,.04F);
        EXPECT_FALSE(flow.baseWorld().shotFiredLastUpdate());
        EXPECT_EQ(session.profile().assets.find(mag)->magazineRounds.size(),5U);
        input.firePressed=input.firePhysicallyPressed=false;
        for (int i=0;i<30;++i) flow.updateBase(input,.04F);
        input.firePhysicallyPressed=input.firePressed=input.fireJustPressed=true;
        flow.updateBase(input,.04F);
        EXPECT_TRUE(flow.baseWorld().shotFiredLastUpdate())<<session.persistenceMessage();
    }
}

TEST(TownSurvival, SaveRoundTripIncludesRecoveryAndRejectsInvalidValues) {
    auto p=freshTown();
    const auto before=profileStateFingerprint(p);
    auto &s=p.homeFounding.town.survival;
    p.currentHealth=91;
    s={34.25,0,5.5,0.6,true,61.5,17.25,95};
    EXPECT_NE(before,profileStateFingerprint(p));
    auto loaded=deserializeProfileEnvelope(serializeProfileEnvelope(p,registry.contentVersion()),registry);
    ASSERT_TRUE(loaded.profile)<<loaded.message;
    EXPECT_EQ(loaded.profile->homeFounding.town.survival,s);
    EXPECT_EQ(profileStateFingerprint(*loaded.profile),profileStateFingerprint(p));
    auto &restored=loaded.profile->homeFounding.town.survival;
    EXPECT_EQ(advanceTownSurvival(restored,12.75,false),1);
    EXPECT_EQ(restored.effectiveHealthLimit,94);
    const auto fingerprint=profileStateFingerprint(p);
    for (int field=0;field<4;++field) {
        auto other=p;
        auto &town=other.homeFounding.town;
        if (field==0) ++town.survival.staminaLimit;
        if (field==1) ++town.survival.deprivationSeconds;
        if (field==2) --town.survival.effectiveHealthLimit;
        if (field==3) town.emergencyMealIssued=true;
        EXPECT_NE(profileStateFingerprint(other),fingerprint);
    }
    s.stamina=100;
    EXPECT_FALSE(validHomeTownProgress(p.homeFounding));
    s={};
    s.water=std::numeric_limits<double>::infinity();
    EXPECT_FALSE(validHomeTownProgress(p.homeFounding));
}

TEST(TownSurvival, ActualCarriedStackAndTransactionAreConsumedExactlyOnce) {
    auto p=freshTown();
    const auto &meal=registry.item(ItemDefinitionId{"item.loot.canned_meal"});
    ASSERT_TRUE(storeTownLoot(p,registry,meal,2));
    AssetInstanceId id{};
    for (const auto &[key,a]:p.assets.records()) if (a.definitionId==meal.definitionId) id=key;
    ASSERT_NE(id,0U);
    const CommandContext tx{p.revision,"meal/1"};
    const auto before=profileStateFingerprint(p);
    EXPECT_FALSE(consumeTownProvision(p,id,{p.revision+1,"stale"}).succeeded);
    EXPECT_EQ(profileStateFingerprint(p),before);
    auto result=prepareProfileUiCommand(p,registry,ProfileUiTownProvisionCommand{id},tx);
    ASSERT_TRUE(result.canCommit)<<result.message;
    EXPECT_EQ(p.assets.find(id)->quantity,1U);
    EXPECT_EQ(p.homeFounding.town.survival.satiety,100);
    EXPECT_EQ(p.homeFounding.town.survival.water,75);
    const auto once=profileStateFingerprint(p);
    EXPECT_TRUE(consumeTownProvision(p,id,tx).alreadyCommitted);
    EXPECT_FALSE(consumeTownProvision(p,id,{p.revision,"full"}).succeeded);
    EXPECT_EQ(profileStateFingerprint(p),once);
    auto loaded=deserializeProfileEnvelope(serializeProfileEnvelope(p,registry.contentVersion()),registry);
    ASSERT_TRUE(loaded.profile)<<loaded.message;
    EXPECT_TRUE(consumeTownProvision(*loaded.profile,id,tx).alreadyCommitted);
    EXPECT_EQ(profileStateFingerprint(*loaded.profile),once);
}
TEST(TownSurvival, DrinksRemoveOneUnitAndCannotConsumeStorageOrNonFood) {
    auto p=freshTown();
    auto &s=p.homeFounding.town.survival;
    s.water=10;
    for (const auto index:{2,4,5}) {
        const auto &def=registry.item(ItemDefinitionId{std::string(townSupplyItemId(index))});
        ASSERT_TRUE(storeTownLoot(p,registry,def,1));
        AssetInstanceId id{};
        for (const auto &[key,a]:p.assets.records()) if (a.definitionId==def.definitionId) id=key;
        ASSERT_NE(id,0U);
        const auto tx="use/"+std::to_string(index);
        EXPECT_EQ(consumeTownProvision(p,id,{p.revision,tx}).succeeded,index!=5);
        EXPECT_EQ(p.assets.find(id)==nullptr,index!=5);
    }
    EXPECT_EQ(s.water,80);
    EXPECT_EQ(s.satiety,75);
    const auto &water=registry.item(ItemDefinitionId{"item.loot.sealed_water"});
    const auto id=p.assets.create(water,StoredAssetLocation{ProfileContainerId::stash(),{0,0}},1);
    const auto old=profileStateFingerprint(p);
    EXPECT_FALSE(consumeTownProvision(p,id,{p.revision,"stash"}).succeeded);
    EXPECT_EQ(profileStateFingerprint(p),old);
}

TEST(TownSurvival, LastMealFallbackOnlyAtHomeWithNoRecoverableSource) {
    auto p=freshTown();
    const auto &plot=homePlotDefinitions(kFixedHomeTownLayout).front();
    auto &town=p.homeFounding.town;
    town.playerPosition=plot.corePosition;
    town.hasPlayerPosition=true;
    ASSERT_TRUE(executeHomeFounding(p,registry,plot.id,kFoundingRegion,plot.corePosition,
                                    {p.revision,"town-establish"}).succeeded);
    EXPECT_FALSE(needsTownEmergencyMeal(p));
    for (int i=0;i<2;++i) {
        town.supply.opened[i]=town.supply.known[i]=true;
        town.supply.remaining[i]=0;
    }
    EXPECT_FALSE(needsTownEmergencyMeal(p));
    town.supply.opened[7]=town.supply.known[7]=true;
    town.supply.remaining[7]=0;
    ASSERT_TRUE(needsTownEmergencyMeal(p));
    const auto &meal=registry.item(ItemDefinitionId{"item.loot.canned_meal"});
    const auto dropped=p.assets.create(meal,BaseGroundAssetLocation{kFoundingRegion,plot.corePosition,{}});
    EXPECT_FALSE(needsTownEmergencyMeal(p));
    EXPECT_FALSE(homeTownDeliverFood(p,registry).succeeded);
    p.assets.findMutable(dropped)->location=StoredAssetLocation{ProfileContainerId::stash(),{0,0}};
    EXPECT_FALSE(needsTownEmergencyMeal(p));
    ASSERT_TRUE(p.assets.erase(dropped));
    auto full=p;
    const auto stash=ProfileContainerId::stash();
    const auto size=profileContainerSize(full,registry,stash);
    for (int y=0;y<size.height;++y)
        for (int x=0;x<size.width;++x)
            static_cast<void>(full.assets.create(registry.item(kRaidLockpickId),StoredAssetLocation{stash,{x,y}}));
    const auto fingerprint=profileStateFingerprint(full);
    EXPECT_FALSE(homeTownDeliverFood(full,registry).succeeded);
    EXPECT_EQ(fingerprint,profileStateFingerprint(full));
    auto packed=p;
    const auto &pick=registry.item(kRaidLockpickId);
    for (auto slot : {EquipmentSlotKind::Backpack,EquipmentSlotKind::ChestRig}) {
        const auto owner=equippedAsset(packed,slot);
        ASSERT_TRUE(owner);
        const auto &bag=registry.item(packed.assets.find(*owner)->definitionId);
        for (std::uint32_t i=0;i<bag.containerCompartments.size();++i) {
            const auto container=ProfileContainerId::compartment(*owner,i);
            const auto grid=profileContainerSize(packed,registry,container);
            for (int y=0;y<grid.height;++y)
                for (int x=0;x<grid.width;++x)
                    static_cast<void>(packed.assets.create(pick,StoredAssetLocation{container,{x,y}}));
        }
    }
    ASSERT_TRUE(validateProfileState(packed,registry).valid);
    const auto packedFingerprint=profileStateFingerprint(packed);
    EXPECT_FALSE(homeTownDeliverFood(packed,registry).succeeded);
    EXPECT_EQ(packedFingerprint,profileStateFingerprint(packed));
    const auto before=p.assets.records().size();
    const auto relief=p.assets.nextAssetId();
    ASSERT_TRUE(homeTownDeliverFood(p,registry).succeeded);
    EXPECT_EQ(before+1,p.assets.records().size());
    EXPECT_TRUE(assetIsCarried(p,relief));
    EXPECT_TRUE(p.homeFounding.town.emergencyMealIssued);
    EXPECT_FALSE(p.homeFounding.town.returnedFood);
    EXPECT_EQ(p.assets.find(relief)->reliefBatchId,"town.emergency");
    const auto issued=profileStateFingerprint(p);
    EXPECT_FALSE(consumeTownProvision(p,relief,{p.revision,"eat-relief"}).succeeded);
    EXPECT_FALSE(executeEconomy(p,registry,RecycleCommand{relief},{p.revision,"sell-relief"}).succeeded);
    const BaseGroundAccess ground{kFoundingRegion,plot.corePosition,plot.corePosition,true};
    const auto carrier=std::get<StoredAssetLocation>(p.assets.find(relief)->location).container.ownerAssetId;
    ASSERT_NE(carrier,0U);
    for (const auto id : {relief,carrier}) {
        const DropBaseGroundAssetCommand drop{id,0,ItemOrientation::Degrees0,ground};
        EXPECT_FALSE(queryBaseGround(p,registry,drop).canCommit);
        EXPECT_FALSE(executeBaseGround(p,registry,drop,{p.revision,"drop-relief"}).succeeded);
    }
    auto nearPack=p;
    const auto bag=nearPack.assets.create(registry.item(alpha_content::backpack),
        BaseGroundAssetLocation{kFoundingRegion,plot.corePosition,{}});
    const StoredAssetLocation pocket{ProfileContainerId::compartment(bag,0),{0,0}};
    const InventoryMoveCommand move{relief,1,pocket};
    ASSERT_TRUE(queryBaseGroundContainerAccess(nearPack,registry,bag,ground).canCommit);
    ASSERT_FALSE(queryBaseGroundContainerInventory(nearPack,registry,bag,ground,move).canCommit);
    const auto beforeMove=profileStateFingerprint(nearPack);
    EXPECT_FALSE(executeInventory(nearPack,registry,move,{nearPack.revision,"move-relief"}).succeeded);
    EXPECT_EQ(profileStateFingerprint(nearPack),beforeMove);
    const auto ordinary=nearPack.assets.nextAssetId();
    ASSERT_TRUE(storeTownLoot(nearPack,registry,meal,1));
    EXPECT_TRUE(queryBaseGroundContainerInventory(nearPack,registry,bag,ground,
        InventoryMoveCommand{ordinary,1,pocket}).canCommit);
    EXPECT_FALSE(queryBaseResourceContribution(p,registry,{relief}).canCommit);
    EXPECT_FALSE(queryBaseSupplyAssignment(p,registry,{meal.definitionId,BaseSupplyCategory::Food}).canCommit);
    auto assigned=p;
    assigned.baseResources.pool.food=0;
    assigned.baseSupplyPolicy.assignments[meal.definitionId]=BaseSupplyCategory::Food;
    EXPECT_EQ(projectBaseSupplyReadiness(assigned,registry).authorizedContribution.food,0U);
    const auto demand=applyBaseDailyDemandWithSupplyThrough(assigned,registry,
        assigned.baseResources.resolvedDemandCycleCount+1,kBaseDailyDemand);
    EXPECT_EQ(demand.latestShortfall.food,kBaseDailyDemand.food);
    EXPECT_TRUE(assigned.assets.find(relief));
    EXPECT_EQ(profileStateFingerprint(p),issued);
    auto loaded=deserializeProfileEnvelope(serializeProfileEnvelope(p,registry.contentVersion()),registry);
    ASSERT_TRUE(loaded.profile)<<loaded.message;
    EXPECT_EQ(profileStateFingerprint(*loaded.profile),issued);
    EXPECT_FALSE(loaded.profile->homeFounding.town.returnedFood);
    EXPECT_FALSE(needsTownEmergencyMeal(*loaded.profile));
    ASSERT_TRUE(homeTownDeliverFood(*loaded.profile,registry).succeeded);
    EXPECT_TRUE(loaded.profile->homeFounding.town.returnedFood);
    EXPECT_FALSE(townMealReserved(*loaded.profile,*loaded.profile->assets.find(relief)));
    EXPECT_TRUE(queryBaseSupplyAssignment(*loaded.profile,registry,{meal.definitionId,BaseSupplyCategory::Food}).canCommit);
    EXPECT_FALSE(assetIsCarried(*loaded.profile,relief));
    ASSERT_TRUE(std::holds_alternative<StoredAssetLocation>(loaded.profile->assets.find(relief)->location));
    EXPECT_EQ(std::get<StoredAssetLocation>(loaded.profile->assets.find(relief)->location).container,stash);
    EXPECT_FALSE(homeTownDeliverFood(*loaded.profile,registry).succeeded);
    EXPECT_EQ(before+1,loaded.profile->assets.records().size());
    EXPECT_FALSE(homeTownExpeditionReady(*loaded.profile));
}

TEST(TownSurvival, MealAndNeedCommitTogetherAfterFailedWriteAndRetry) {
    raidline::test::TemporaryDirectory dir{"raidline-survival-"};
    auto p=freshTown();
    const auto &meal=registry.item(ItemDefinitionId{"item.loot.canned_meal"});
    ASSERT_TRUE(storeTownLoot(p,registry,meal,2));
    AssetInstanceId id{};
    for (const auto &[key,a]:p.assets.records()) if (a.definitionId==meal.definitionId) id=key;
    ASSERT_NE(id,0U);
    SaveRepository repo{dir.path()};
    ASSERT_TRUE(repo.save(p,registry.contentVersion()).succeeded);
    GameSession session;
    session.configurePersistence(dir.path());
    ASSERT_TRUE(session.continueProfile());
    const auto before=profileStateFingerprint(session.profile());
    const auto blocker=dir.path()/"profile.tmp.json";
    ASSERT_TRUE(std::filesystem::create_directory(blocker));
    const auto submitted=session.requestProfileUiCommand(ProfileUiTownProvisionCommand{id},"eat-1");
    ASSERT_TRUE(submitted.accepted)<<submitted.message;
    EXPECT_FALSE(waitForProfileUiDurability(session));
    EXPECT_EQ(profileStateFingerprint(session.profile()),before);
    auto old=repo.load(registry);
    ASSERT_TRUE(old.profile)<<old.message;
    EXPECT_EQ(old.profile->assets.find(id)->quantity,2U);
    EXPECT_EQ(old.profile->homeFounding.town.survival.satiety,70);
    ASSERT_TRUE(std::filesystem::remove(blocker));
    ASSERT_TRUE(session.retryProfileUiCommit().accepted);
    ASSERT_TRUE(waitForProfileUiDurability(session))<<session.persistenceMessage();
    auto loaded=repo.load(registry);
    ASSERT_TRUE(loaded.profile)<<loaded.message;
    EXPECT_EQ(loaded.profile->assets.find(id)->quantity,1U);
    EXPECT_EQ(loaded.profile->homeFounding.town.survival.satiety,100);
    EXPECT_TRUE(consumeTownProvision(*loaded.profile,id,{p.revision,"eat-1"}).alreadyCommitted);
}

TEST(TownSurvival, HungerAndThirstEachDamageTheLiveProfileAcrossReload) {
    for (const auto mode:{"hungry","thirsty","both","reload"}) {
        const std::string key=mode;
        raidline::test::TemporaryDirectory dir{"raidline-survival-clock-"};
        auto p=freshTown();
        p.currentHealth=77;
        auto &s=p.homeFounding.town.survival;
        s={key=="thirsty"?70.:0.,key=="hungry"?75.:0.,50,0,false,50,29.95,80};
        ASSERT_TRUE(SaveRepository{dir.path()}.save(p,registry.contentVersion()).succeeded);
        GameFlow flow;
        flow.configurePersistence(dir.path());
        ASSERT_TRUE(flow.continueGame());
        if (key=="reload") {
            ASSERT_TRUE(flow.returnToMainMenu());
            ASSERT_TRUE(flow.continueGame());
        }
        const auto &profile=flow.gameSession().profile();
        RecordProperty(key+"Start",std::to_string(profile.currentHealth)+","+std::to_string(playerHealthLimit(profile)));
        flow.updateBase({},.1F);
        RecordProperty(key+"End",std::to_string(profile.currentHealth)+","+std::to_string(playerHealthLimit(profile)));
        EXPECT_LT(profile.currentHealth,77);
        EXPECT_LT(playerHealthLimit(profile),80);
    }
}
