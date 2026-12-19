#include "town_needs.h"
#include "economy_domain.h"
#include "content_registry.h"
#include <gtest/gtest.h>
namespace {
const ItemDefinitionId bolts{"item.loot.industrial_fasteners"};
void emptyBolts(ProfileState &p) {
    std::vector<AssetInstanceId> initial;
    for (const auto &[id,a]:p.assets.records()) if (a.definitionId==bolts) initial.push_back(id);
    for(auto id:initial) ASSERT_TRUE(p.assets.erase(id));
}
TEST(TownNeedsTest, BaseAndCarriedAreDisjointAndLossRestoresDeficit) {
    const auto &c=publishedContentRegistry();
    auto p=makeNewPublishedProfile("quantity",c);
    emptyBolts(p);
    AssetInstanceId pack{};
    for(const auto &[id,a]:p.assets.records())
        if(a.definitionId==ItemDefinitionId{"item.container.backpack_expedition"}) pack=id;
    ASSERT_TRUE(executeInventory(p,c,InventoryEquipCommand{pack,EquipmentSlotKind::Backpack},{p.revision,"pack"}).succeeded);
    auto place=[&](ProfileContainerId container,unsigned n) {
        const auto &def=c.item(bolts);
        const auto fit=findFirstProfileFit(p,c,container,def,ItemOrientation::Degrees0);
        return p.assets.create(def,StoredAssetLocation{container,fit.value()},n);
    };
    auto need=[&] { return projectTownNeeds(p,c).at(bolts); };
    const CommandContext ctx{p.revision,"five"};
    ASSERT_TRUE(executeEconomy(p,c,SetSupplyTargetCommand{bolts,5},ctx).succeeded);
    ASSERT_TRUE(executeEconomy(p,c,SetSupplyTargetCommand{bolts,5},ctx).alreadyCommitted);
    const auto stash=place(ProfileContainerId::stash(),2);
    EXPECT_EQ(need().missing(),3);
    const auto carried=place(ProfileContainerId::compartment(pack,0),3);
    EXPECT_EQ(need().base,2);
    EXPECT_EQ(need().carried,3);
    EXPECT_EQ(need().missing(),0);
    p.assets.findMutable(carried)->quantity=2;
    EXPECT_EQ(need().missing(),1);
    ASSERT_TRUE(p.assets.erase(carried));
    EXPECT_EQ(need().missing(),3);
    ASSERT_TRUE(p.assets.find(stash));
    const auto current=p.revision;
    EXPECT_FALSE(executeEconomy(p,c,SetSupplyTargetCommand{bolts,10000},{current,"overflow"}).succeeded);
    EXPECT_EQ(p.revision,current);
    ASSERT_TRUE(executeEconomy(p,c,SetSupplyTargetCommand{bolts,0},{current,"clear"}).succeeded);
    EXPECT_TRUE(p.supplyTargets.empty());
    EXPECT_EQ(need().missing(),0);
}
TEST(TownNeedsTest, ActiveShortageOnlyAndNoDoubleChargeForReserve) {
    const auto &c=publishedContentRegistry();
    auto p=makeNewPublishedProfile("demand",c);
    emptyBolts(p);
    p.basePriority.wishes.clear();
    p.baseSupplyPolicy.assignments[bolts]=BaseSupplyCategory::Security;
    p.baseResources.pool.security=0;
    p.baseResources.lastShortfall.security=18;
    p.supplyTargets[bolts]=2;
    EXPECT_EQ(projectTownNeeds(p,c).at(bolts).missing(),3);
    p.baseResources.pool.security=18;
    EXPECT_EQ(projectTownNeeds(p,c).at(bolts).missing(),2);
}
}

TEST(TownNeedsTest, WishesUseUnassignedSubstitutesAndDoNotSpendSameStockTwice) {
    const auto &c=publishedContentRegistry();
    auto p=makeNewPublishedProfile("wish",c);
    p.assets={};
    p.baseSupplyPolicy.assignments.clear();
    p.basePriority.wishes={{BasePriorityDefinitionId{"base_priority.reinforce_perimeter"},false}};
    auto need=[&] {return projectTownNeeds(p,c).at(bolts).missing();};
    EXPECT_EQ(need(),3);
    const auto &def=c.item(bolts);
    const auto fit=findFirstProfileFit(p,c,ProfileContainerId::stash(),def,ItemOrientation::Degrees0);
    ASSERT_TRUE(fit);
    ASSERT_NE(p.assets.create(def,StoredAssetLocation{ProfileContainerId::stash(),*fit},3),0U);
    EXPECT_EQ(need(),0);
    p.baseSupplyPolicy.assignments[bolts]=BaseSupplyCategory::Security;
    p.baseResources.pool.security=0;
    p.baseResources.lastShortfall.security=12;
    EXPECT_EQ(need(),2);
    p.basePriority.wishes.front().fulfilled=true;
    EXPECT_EQ(need(),0);
}

TEST(TownNeedsTest, ExistingTownMealAndWaterDoNotAcquireUnlimitedStock) {
    const auto &c=publishedContentRegistry();
    auto p=makeNewPublishedProfile("no-grant",c);
    const auto before=profileStateFingerprint(p);
    for(const auto *name:{"item.loot.canned_meal","item.loot.sealed_water"}) {
        MerchantTradeCommand order{ItemDefinitionId{name},0,ProfileContainerId::stash(),1,1};
        EXPECT_EQ(queryMerchantLimit(p,c,order).maximum,0U);
        EXPECT_FALSE(executeEconomy(p,c,order,{p.revision,name}).succeeded);
    }
    EXPECT_EQ(profileStateFingerprint(p),before);
}
