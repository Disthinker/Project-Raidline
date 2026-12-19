#include "home_founding_domain.h"
#include "home_town_progress.h"
#include "home_town_rooms.h"
#include "home_town_supply.h"
#include "save_envelope_contract.h"
#include "save_repository.h"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

namespace {
const auto &content=publishedContentRegistry();
using Json=nlohmann::json;

ProfileState station(int target=kTownPoliceGun) {
    auto p=makeNewHomeProfile("police-test",content,kFixedHomeTownLayout);
    auto &town=p.homeFounding.town;
    town.roomId="police";
    town.hasPlayerPosition=true;
    town.playerPosition=townSupplyPoint(target);
    return p;
}

bool act(ProfileState &p,int index,std::string_view verb,
         std::optional<GridPosition> cell={},std::optional<StoredAssetLocation> dest={}) {
    return operateHomeTownSupply(p,content,index,verb,p.homeFounding.town.playerPosition,0,0,dest,cell).succeeded;
}

void reopen(ProfileState &p) {
    auto restored=deserializeProfileEnvelope(serializeProfileEnvelope(p,content.contentVersion()),content);
    ASSERT_TRUE(restored.profile)<<restored.message;
    ASSERT_EQ(profileStateFingerprint(*restored.profile),profileStateFingerprint(p));
    p=std::move(*restored.profile);
}

auto load(Json doc) {
    doc["payload_checksum"]=raidline::save::checksum(doc["payload"].dump());
    return deserializeProfileEnvelope(doc.dump(),content);
}

const ItemDefinition &definition(int index) {
    return content.item(ItemDefinitionId{std::string{townSupplyItemId(index)}});
}
}

TEST(HomeTownArmamentTest, FileIsOptionalAndSeparateFromSingleSafe) {
    auto p=station(kTownPoliceNote);
    EXPECT_EQ(townSupplySize(kTownPoliceNote),(InventoryGridSize{6,4}));
    EXPECT_EQ(townSupplySize(kTownPoliceGun),(InventoryGridSize{8,6}));
    EXPECT_FALSE(act(p,kTownPoliceGun,"open"));
    EXPECT_FALSE(homeTownSearch(p,content,"police").succeeded);
    ASSERT_TRUE(act(p,kTownPoliceNote,"open"));
    ASSERT_TRUE(act(p,kTownPoliceNote,"identify"));
    const auto next=p.assets.nextAssetId();
    ASSERT_TRUE(act(p,kTownPoliceNote,"take"));
    reopen(p);
    ASSERT_NE(p.assets.find(next),nullptr);
    EXPECT_EQ(p.assets.find(next)->definitionId,kFieldIntelligenceDocumentId);
    EXPECT_TRUE(assetIsCarried(p,next));
    EXPECT_FALSE(act(p,kTownPoliceNote,"take"));
    EXPECT_FALSE(p.homeFounding.town.supply.opened[kTownPoliceGun]);
    EXPECT_FALSE(p.homeFounding.town.depletedRooms.contains("police"));
}

TEST(HomeTownArmamentTest, PartialSearchAndRealTransfersSurviveRevisit) {
    auto p=station();
    auto &town=p.homeFounding.town;
    auto &s=town.supply;
    const auto pristine=profileStateFingerprint(p);
    EXPECT_FALSE(act(p,kTownPoliceMagazine,"open"));
    EXPECT_FALSE(act(p,kTownPoliceGun,"identify"));
    EXPECT_FALSE(act(p,kTownPoliceAmmo,"take"));
    EXPECT_EQ(pristine,profileStateFingerprint(p));
    ASSERT_TRUE(act(p,kTownPoliceGun,"open"));
    EXPECT_FALSE(act(p,kTownPoliceAmmo,"identify"));
    EXPECT_TRUE(townSupplyStacks(s,kTownPoliceGun).empty());
    ASSERT_TRUE(act(p,kTownPoliceGun,"identify"));
    reopen(p);
    EXPECT_EQ(townSupplyNextUnknown(s,kTownPoliceGun),kTownPoliceMagazine);
    EXPECT_EQ(townSupplyStacks(s,kTownPoliceGun).size(),1U);
    EXPECT_FALSE(act(p,kTownPoliceGun,"take",GridPosition{2,0}));
    ASSERT_TRUE(act(p,kTownPoliceMagazine,"identify"));
    const auto magazine=p.assets.nextAssetId();
    ASSERT_TRUE(act(p,kTownPoliceGun,"take",GridPosition{2,0}));
    ASSERT_NE(p.assets.find(magazine),nullptr);
    EXPECT_EQ(p.assets.find(magazine)->definitionId,definition(kTownPoliceMagazine).definitionId);
    EXPECT_EQ(definition(kTownPoliceMagazine).magazineCapacity,15U);
    EXPECT_TRUE(p.assets.find(magazine)->magazineRounds.empty());
    EXPECT_TRUE(assetIsCarried(p,magazine));
    reopen(p);
    ASSERT_TRUE(act(p,kTownPoliceAmmo,"identify"));
    EXPECT_EQ(townSupplyNextUnknown(s,kTownPoliceGun),-1);
    const auto visible=townSupplyStacks(s,kTownPoliceGun);
    ASSERT_EQ(visible.size(),2U);
    EXPECT_EQ(visible.back().x,3);
    EXPECT_EQ(visible.back().quantity,6U);
    const auto rounds=p.assets.nextAssetId();
    ASSERT_TRUE(act(p,kTownPoliceGun,"take",GridPosition{3,0}));
    ASSERT_NE(p.assets.find(rounds),nullptr);
    EXPECT_EQ(p.assets.find(rounds)->quantity,6U);
    EXPECT_TRUE(assetIsCarried(p,rounds));
    EXPECT_FALSE(town.depletedRooms.contains("police"));
    EXPECT_FALSE(s.empty(kTownPoliceGun));
    reopen(p);
    const auto gun=p.assets.nextAssetId();
    ASSERT_TRUE(act(p,kTownPoliceGun,"take",GridPosition{0,0}));
    EXPECT_TRUE(s.empty(kTownPoliceGun));
    EXPECT_TRUE(town.depletedRooms.contains("police"));
    EXPECT_FALSE(s.radioContact);
    ASSERT_NE(p.assets.find(gun),nullptr);
    EXPECT_EQ(p.assets.find(gun)->definitionId,definition(kTownPoliceGun).definitionId);
    EXPECT_TRUE(std::holds_alternative<StoredAssetLocation>(p.assets.find(gun)->location));
    EXPECT_FALSE(p.assets.find(gun)->chamberedRound);
    EXPECT_TRUE(assetIsCarried(p,gun));
    EXPECT_FALSE(s.opened[kTownPoliceNote]);
    reopen(p);
    const auto after=profileStateFingerprint(p);
    EXPECT_FALSE(homeTownSearch(p,content,"police").succeeded);
    for (int i=kTownPoliceGun;i<=kTownPoliceAmmo;++i) {
        EXPECT_FALSE(act(p,i,"take"));
        EXPECT_FALSE(act(p,i,"put"));
    }
    EXPECT_EQ(profileStateFingerprint(p),after);
}

TEST(HomeTownArmamentTest, RejectsFullBagAndForbiddenDestinationWithoutEquippingOrSpending) {
    auto p=station();
    ASSERT_TRUE(act(p,kTownPoliceGun,"open"));
    for (int i=kTownPoliceGun;i<=kTownPoliceAmmo;++i)
        ASSERT_TRUE(act(p,i,"identify"));
    const auto pack=equippedAsset(p,EquipmentSlotKind::Backpack);
    ASSERT_TRUE(pack);
    const StoredAssetLocation first{ProfileContainerId::compartment(*pack,0),{0,0}};
    const auto stack=p.assets.create(definition(kTownPoliceAmmo),first,55);
    const auto before=profileStateFingerprint(p);
    EXPECT_FALSE(act(p,kTownPoliceGun,"take",GridPosition{3,0},first));
    EXPECT_FALSE(act(p,kTownPoliceGun,"take",GridPosition{0,0},
                     StoredAssetLocation{ProfileContainerId::stash(),{0,0}}));
    EXPECT_EQ(profileStateFingerprint(p),before);
    p.assets.findMutable(stack)->quantity=54;
    ASSERT_TRUE(act(p,kTownPoliceGun,"take",GridPosition{3,0},first));
    EXPECT_EQ(p.assets.find(stack)->quantity,60U);
    while (storeTownLoot(p,content,definition(kTownPoliceMagazine),1,false)) {}
    const auto full=profileStateFingerprint(p);
    EXPECT_FALSE(act(p,kTownPoliceGun,"take"));
    EXPECT_FALSE(act(p,kTownPoliceMagazine,"take"));
    EXPECT_FALSE(equippedAsset(p,EquipmentSlotKind::Sidearm));
    EXPECT_EQ(profileStateFingerprint(p),full);
    reopen(p);
}

TEST(HomeTownArmamentTest, GunAloneMarksAcquisitionAndRadioRequiresFoundingEvenAfterLoss) {
    auto p=station();
    auto &t=p.homeFounding.town;
    ASSERT_TRUE(act(p,kTownPoliceGun,"open"));
    ASSERT_TRUE(act(p,kTownPoliceGun,"identify"));
    const auto gun=p.assets.nextAssetId();
    ASSERT_TRUE(act(p,kTownPoliceGun,"take"));
    EXPECT_FALSE(t.supply.empty(kTownPoliceGun));
    ASSERT_TRUE(p.assets.erase(gun));
    reopen(p);
    EXPECT_TRUE(t.depletedRooms.contains("police"));
    EXPECT_FALSE(act(p,kTownPoliceGun,"take"));
    t.supply.radioContact=true;
    EXPECT_FALSE(validHomeTownProgress(p.homeFounding));
    t.supply.radioContact=false;
    const auto &plot=homePlotDefinitions(kFixedHomeTownLayout).front();
    t.roomId.clear();
    t.playerPosition=plot.corePosition;
    ASSERT_TRUE(executeHomeFounding(p,content,plot.id,kFoundingRegion,plot.corePosition,
                                    {p.revision,"found-armament"}).succeeded);
    const auto pending=profileStateFingerprint(p);
    t.supply.radioContact=true;
    EXPECT_NE(pending,profileStateFingerprint(p));
    reopen(p);
    EXPECT_TRUE(t.supply.radioContact);
    EXPECT_EQ(t.supply.remaining[kTownPoliceAmmo],6);
}

TEST(HomeTownArmamentTest, LegacyPoliceCacheNeverRecreatesLostItemsOrGrantsContact) {
    auto p=station();
    auto &body=p.basePlayerEffects.emplace();
    body.scope={WeaponActionActivity::BaseDaily,kFoundingRegion,std::string{kFoundingRegion.value()}};
    body.worldSize=findHomeTownRoom("police")->size;
    body.playerPosition={620,760}; // Former front door center (640,786).
    const auto ground=p.assets.create(definition(kTownPoliceMagazine),
        BaseGroundAssetLocation{kFoundingRegion,{625,420},"police"});
    const auto original=Json::parse(serializeProfileEnvelope(p,content.contentVersion()));
    for (int version=0;version<=3;++version) for (const bool taken:{false,true}) {
        SCOPED_TRACE(version);
        auto doc=original;
        auto &t=doc["payload"]["home_founding"]["town"];
        if (version==0) {
            t.erase("supply_version");
            t.erase("supply");
        } else {
            t["supply_version"]=version;
            auto &s=t["supply"];
            s.erase("radio_contact");
            for (std::size_t i=version==1 ? 7 : kTownPoliceNote;i<kTownSupplyKeys.size();++i)
                s["containers"].erase(std::string{kTownSupplyKeys[i]});
            if (version<3) for (auto &slot:s["containers"]) slot.erase("deposits");
        }
        if (taken) t["depleted"]={"police"};
        t["player_x"]=640;
        t["player_y"]=786;
        t["room_enemies"]["police"]={{{"id",10002},{"x",160},{"y",125},{"hp",5}}};
        auto result=load(doc);
        ASSERT_TRUE(result.profile)<<result.message;
        auto &next=*result.profile;
        reopen(next);
        const auto &town=next.homeFounding.town;
        EXPECT_TRUE(validHomeTownArrival("police",town.playerPosition,kHomePlayerSize,{}));
        ASSERT_TRUE(next.basePlayerEffects);
        const auto pos=next.basePlayerEffects->playerPosition;
        EXPECT_TRUE(validHomeTownArrival("police",{pos.x+20,pos.y+26},kHomePlayerSize,{}));
        ASSERT_NE(next.assets.find(ground),nullptr);
        const auto &location=std::get<BaseGroundAssetLocation>(next.assets.find(ground)->location);
        EXPECT_EQ(location.townRoomId,"police");
        EXPECT_TRUE(validHomeTownArrival("police",location.position,kHomePlayerSize,{}));
        ASSERT_EQ(town.roomEnemies.at("police").size(),1U);
        EXPECT_EQ(town.roomEnemies.at("police").front().health,5);
        EXPECT_EQ(town.supply.empty(kTownPoliceGun),taken);
        EXPECT_EQ(town.supply.remaining[kTownPoliceAmmo],taken ? 0 : 6);
        EXPECT_EQ(town.supply.remaining[kTownPoliceGun],taken ? 0 : 1);
        EXPECT_FALSE(town.supply.radioContact);
        EXPECT_EQ(next.assets.nextAssetId(),p.assets.nextAssetId());
    }
}

TEST(HomeTownArmamentTest, StreetMigrationMovesOnlyNewExteriorOverlaps) {
    auto p=station();
    auto &town=p.homeFounding.town;
    town.roomId.clear();
    town.playerPosition={11316,3340};
    town.roomEnemies["street"]={{20001,{11180,3314},6},{20002,{11700,5000},4}};
    auto doc=Json::parse(serializeProfileEnvelope(p,content.contentVersion()));
    auto &t=doc["payload"]["home_founding"]["town"];
    t["supply_version"]=3;
    t["supply"].erase("radio_contact");
    for (std::size_t i=kTownPoliceNote;i<kTownSupplyKeys.size();++i)
        t["supply"]["containers"].erase(std::string{kTownSupplyKeys[i]});
    auto loaded=load(doc);
    ASSERT_TRUE(loaded.profile)<<loaded.message;
    const auto &migrated=loaded.profile->homeFounding.town;
    EXPECT_NE(migrated.playerPosition.y,town.playerPosition.y);
    const auto &guards=migrated.roomEnemies.at("street");
    ASSERT_EQ(guards.size(),2U);
    EXPECT_NE(guards.front().position.y,3314.F);
    EXPECT_EQ(guards.back(),town.roomEnemies.at("street").back());
    reopen(*loaded.profile);
}

TEST(HomeTownArmamentTest, RejectsMalformedOwnershipAndProgressEvenWithValidChecksum) {
    const auto p=station();
    const auto original=Json::parse(serializeProfileEnvelope(p,content.contentVersion()));
    for (int i=0;i<8;++i) {
        auto doc=original;
        auto &t=doc["payload"]["home_founding"]["town"];
        auto &s=t["supply"];
        auto &slots=s["containers"];
        switch(i) {
            case 0: s.erase("radio_contact"); break;
            case 1: s["radio_contact"]=true; break;
            case 2: slots.erase("police.safe.g17"); break;
            case 3: slots["police.safe.ammo"]["remaining"]=5; break;
            case 4: slots["police.safe.magazine"]["opened"]=true; break;
            case 5: t["depleted"]={"police"}; break;
            case 6: slots["police.safe.g17"]["remaining"]=0; break;
            case 7: t["player_x"]=0; break;
        }
        EXPECT_FALSE(load(doc).profile)<<i;
    }
}
