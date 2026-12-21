#include "gun_presets.h"
#include "economy_domain.h"
#include "game_session.h"
#include "raid_visibility_fixture.h"
#include "save_repository.h"
#include "tactical_device_domain.h"
#include "test_fill_container.h"
#include "test_temp_directory.h"
#include <fstream>

#include <algorithm>
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

namespace {
const ItemDefinitionId m14{"item.weapon.m14"};
const ItemDefinitionId frame{"item.component.m14_tactical_frame"};
const ItemDefinitionId lamp{"item.component.weapon_flashlight_basic"};
const ItemDefinitionId battery{"item.battery.universal"};

struct GunPresetsTest : testing::Test {
    const ContentRegistry &content=publishedContentRegistry();
    ProfileState p=makeNewAlphaProfile("presets",content);
    AssetInstanceId gun{};
    AssetInstanceId add(const ItemDefinitionId &id) {
        const auto &def=content.item(id);
        const auto stash=ProfileContainerId::stash();
        const auto cell=findFirstProfileFit(p,content,stash,def,ItemOrientation::Degrees0);
        if (!cell) return {};
        return p.assets.create(def,StoredAssetLocation{stash,*cell});
    }
    void SetUp() override {
        gun=add(m14);
        ASSERT_NE(gun,0U);
        p.currency=9999;
    }
    GunPreset equipped() const {
        auto target=currentGunPreset(p,gun);
        target.parts={frame,lamp};
        return target;
    }
};

TEST_F(GunPresetsTest, KnownTheoryRoundTripsWithoutPhantomAssetsOrKnowledgeFromBrowsing)
{
    const auto before=profileStateFingerprint(p);
    auto target=equipped();
    const auto unknown=queryGunPreset(p,content,gun,target);
    EXPECT_FALSE(unknown.canSave);
    EXPECT_FALSE(unknown.canApply);
    EXPECT_EQ(before,profileStateFingerprint(p));
    for (const auto &part : {frame,lamp}) {
        const auto purchase=executeEconomy(p,content,PurchaseCommand{part,1},{p.revision,std::string(part.value())});
        ASSERT_TRUE(purchase.succeeded) << purchase.message;
        ASSERT_TRUE(p.knownGunComponents.contains(part));
    }
    std::vector<AssetInstanceId> sold;
    for (const auto &[id,asset] : p.assets.records())
        if (target.parts.contains(asset.definitionId)) sold.push_back(id);
    for (const auto id : sold) ASSERT_TRUE(p.assets.erase(id));
    const auto missing=queryGunPreset(p,content,gun,target);
    EXPECT_TRUE(missing.canSave);
    EXPECT_FALSE(missing.canApply);
    EXPECT_EQ(std::ranges::count(missing.issues,GunPresetIssueKind::MissingPart,&GunPresetIssue::kind),2);
    const auto highWater=p.assets.nextAssetId();
    ASSERT_TRUE(executeGunPreset(p,content,{gun,target,"preset.a"},{p.revision,"remember"}).succeeded);
    EXPECT_EQ(highWater,p.assets.nextAssetId());
    EXPECT_TRUE(currentGunPreset(p,gun).parts.empty());
    const auto saved=profileStateFingerprint(p);
    EXPECT_FALSE(executeGunPreset(p,content,{gun,target,{}},{p.revision,"missing"}).succeeded);
    EXPECT_EQ(saved,profileStateFingerprint(p));
    const auto loaded=deserializeProfileEnvelope(serializeProfileEnvelope(p,content.contentVersion()),content);
    ASSERT_TRUE(loaded.profile) << loaded.message;
    EXPECT_EQ(saved,profileStateFingerprint(*loaded.profile));
    EXPECT_EQ(loaded.profile->gunPresets.at({m14,"preset.a"}),target);
    EXPECT_FALSE(loaded.profile->knownGunComponents.contains(battery));
}

TEST_F(GunPresetsTest, OneAtomicAssemblyKeepsInstanceBatteryAndFireMode)
{
    ASSERT_NE(add(frame),0U);
    const auto device=add(lamp), cell=add(battery);
    ASSERT_TRUE(executeDeviceBatteryChange(p,content,{device,cell},{},{p.revision,"cell"}).succeeded);
    auto target=equipped();
    target.mode=content.item(m14).weaponUse->supportedFireModes.back();
    const auto initial=currentGunPreset(p,gun);
    const auto idLimit=p.assets.nextAssetId();
    const auto before=profileStateFingerprint(p);
    const auto preview=queryGunPreset(p,content,gun,target);
    ASSERT_TRUE(preview.canApply);
    EXPECT_EQ(before,profileStateFingerprint(p));
    const auto revision=p.revision;
    ASSERT_TRUE(executeGunPreset(p,content,{gun,target,{}},{revision,"apply"}).succeeded);
    EXPECT_EQ(p.revision,revision+1);
    EXPECT_EQ(currentGunPreset(p,gun),target);
    EXPECT_EQ(p.assets.nextAssetId(),idLimit);
    EXPECT_EQ(effectiveWeaponUse(p,content,gun),preview.after);
    const auto committed=profileStateFingerprint(p);
    EXPECT_TRUE(executeGunPreset(p,content,{gun,target,{}},{revision,"apply"}).alreadyCommitted);
    EXPECT_FALSE(executeGunPreset(p,content,{gun,initial,{}},{revision,"stale"}).succeeded);
    EXPECT_EQ(profileStateFingerprint(p),committed);
    ASSERT_TRUE(executeGunPreset(p,content,{gun,initial,{}},{p.revision,"restore"}).succeeded);
    const auto *socket=std::get_if<InstalledDeviceBatteryLocation>(&p.assets.find(cell)->location);
    ASSERT_TRUE(socket);
    EXPECT_EQ(socket->deviceAssetId,device);
    EXPECT_EQ(currentGunPreset(p,gun),initial);
    EXPECT_TRUE(validateProfileState(p,content).valid);
}

TEST_F(GunPresetsTest, SessionReopensOnSecondInstanceWithoutTransferringAmmunitionAndRollsBackFailedWrites)
{
    const auto other=add(m14);
    ASSERT_NE(other,0U);
    ASSERT_NE(add(frame),0U);
    ASSERT_NE(add(lamp),0U);
    const auto &def=content.item(m14);
    ASSERT_FALSE(def.compatibleMagazineDefinitionIds.empty());
    ASSERT_TRUE(def.compatibleAmmunitionDefinitionId);
    const auto &feed=content.item(def.compatibleMagazineDefinitionIds.front());
    const auto magazine=p.assets.create(feed,InstalledMagazineLocation{other});
    const MagazineRoundRecord round{*def.compatibleAmmunitionDefinitionId,{}};
    p.assets.findMutable(magazine)->magazineRounds.push_back(round);
    p.assets.findMutable(other)->chamberedRound=round;
    const auto wear=p.assets.find(other)->currentDurability;
    raidline::test::TemporaryDirectory temp{"raidline-gun-presets-"};
    ASSERT_TRUE(SaveRepository(temp.path()).save(p,content.contentVersion()).succeeded);
    {
        GameSession session;
        session.configurePersistence(temp.path());
        ASSERT_TRUE(session.continueProfile());
        const auto saved=session.executeBaseGunPreset({gun,equipped(),"preset.b"},
                                                      {session.profile().revision,"save-b"});
        ASSERT_TRUE(saved.succeeded) << saved.message;
    }
    GameSession reopened;
    reopened.configurePersistence(temp.path());
    ASSERT_TRUE(reopened.continueProfile());
    const auto &profile=reopened.profile();
    const auto preset=profile.gunPresets.at({m14,"preset.b"});
    const auto applied=reopened.executeBaseGunPreset({other,preset,{}},{profile.revision,"apply-b"});
    ASSERT_TRUE(applied.succeeded) << applied.message;
    EXPECT_TRUE(currentGunPreset(profile,gun).parts.empty());
    EXPECT_EQ(currentGunPreset(profile,other),preset);
    EXPECT_EQ(installedMagazine(profile,other),magazine);
    EXPECT_EQ(profile.assets.find(other)->chamberedRound,round);
    EXPECT_EQ(profile.assets.find(other)->currentDurability,wear);
    EXPECT_EQ(profile.assets.find(magazine)->magazineRounds,std::vector<MagazineRoundRecord>{round});
    const auto blocked=temp.path()/"blocked";
    { std::ofstream file(blocked); file<<"blocked"; }
    reopened.configurePersistence(blocked);
    const auto before=profileStateFingerprint(profile);
    EXPECT_FALSE(reopened.executeBaseGunPreset({other,currentGunPreset(profile,gun),{}},
                                              {profile.revision,"failed"}).succeeded);
    EXPECT_EQ(before,profileStateFingerprint(profile));
}

TEST_F(GunPresetsTest, ReportsMountMissingPartAndCapacityWithoutPartialReturn)
{
    auto target=equipped();
    target.parts.erase(frame);
    p.knownGunComponents.insert(lamp);
    const auto incomplete=queryGunPreset(p,content,gun,target);
    EXPECT_FALSE(incomplete.canSave);
    EXPECT_FALSE(incomplete.canApply);
    EXPECT_EQ(std::ranges::count(incomplete.issues,GunPresetIssueKind::MissingPart,&GunPresetIssue::kind),1);
    EXPECT_GT(std::ranges::count(incomplete.issues,GunPresetIssueKind::MissingMount,&GunPresetIssue::kind),0);
    ASSERT_NE(add(frame),0U);
    ASSERT_NE(add(lamp),0U);
    const auto bare=currentGunPreset(p,gun);
    ASSERT_TRUE(executeGunPreset(p,content,{gun,equipped(),{}},{p.revision,"equip"}).succeeded);
    raidline::test::fillContainer(p,content,ProfileContainerId::stash(),content.item(battery));
    const auto before=profileStateFingerprint(p);
    const auto full=queryGunPreset(p,content,gun,bare);
    EXPECT_TRUE(full.canSave);
    EXPECT_FALSE(full.canApply);
    EXPECT_EQ(std::ranges::count(full.issues,GunPresetIssueKind::NoSpace,&GunPresetIssue::kind),2);
    EXPECT_FALSE(executeGunPreset(p,content,{gun,bare,{}},{p.revision,"full"}).succeeded);
    EXPECT_EQ(before,profileStateFingerprint(p));
}

TEST_F(GunPresetsTest, RejectsWrongModelNonPartsInvalidSlotAndMalformedKnowledge)
{
    auto target=currentGunPreset(p,gun);
    const auto before=profileStateFingerprint(p);
    EXPECT_FALSE(executeGunPreset(p,content,{gun,target,"invalid"},{p.revision,"bad-name"}).succeeded);
    target.weapon=ItemDefinitionId{"item.weapon.mp5"};
    EXPECT_FALSE(queryGunPreset(p,content,gun,target).canSave);
    EXPECT_EQ(before,profileStateFingerprint(p));
    p.knownGunComponents.insert(battery);
    EXPECT_FALSE(validateProfileState(p,content).valid);
}

TEST(GunPresetsKnowledgeTest, RealRaidPickupLearnsOnlyCollectedPartAndDeathKeepsIt)
{
    auto document=nlohmann::json::parse(publishedContentJson());
    document["content_version"]=kHospitalHybridOutdoorContentVersion;
    const auto content=ContentRegistry::fromJson(document.dump());
    const ItemDefinitionId rail{"item.component.rail_handguard"};
    for (std::uint64_t seed=1; seed<=32; ++seed) {
        auto p=makeNewAlphaProfile("learn",content);
        AssetInstanceId bag{};
        for (const auto &[id,asset] : p.assets.records())
            if (asset.definitionId.value()=="item.container.backpack_small") bag=id;
        ASSERT_NE(bag,0U);
        ASSERT_TRUE(executeInventory(p,content,InventoryEquipCommand{bag,EquipmentSlotKind::Backpack},
                                     {p.revision,"backpack"}).succeeded);
        ASSERT_TRUE(executeDeploy(p,content,DeployCommand{"learn","loss",seed,MapDefinitionId{"map.raid.industrial"},{},std::nullopt},
                                  {p.revision,"deploy"}).succeeded);
        AssetInstanceId loot{};
        for (const auto &entry : p.pendingRaid->loot) if (entry.definitionId==rail) {loot=entry.assetId;break;}
        if (!loot) continue;
        ASSERT_FALSE(p.knownGunComponents.contains(rail));
        ASSERT_TRUE(pickupObservedRaidLoot(p,content,loot,{p.revision,"pickup"}).succeeded);
        EXPECT_TRUE(p.knownGunComponents.contains(rail));
        ASSERT_TRUE(settlePendingRaid(p,content,"loss",RaidResultOutcome::PlayerDead).succeeded);
        EXPECT_TRUE(p.knownGunComponents.contains(rail));
        const auto loaded=deserializeProfileEnvelope(serializeProfileEnvelope(p,content.contentVersion()),content);
        ASSERT_TRUE(loaded.profile) << loaded.message;
        EXPECT_TRUE(loaded.profile->knownGunComponents.contains(rail));
        return;
    }
    FAIL()<<"missing historical component pickup fixture";
}
} // namespace
