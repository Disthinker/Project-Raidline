#include "gun_catalog.h"
#include "content_registry.h"
#include <gtest/gtest.h>
#include <algorithm>
#include <set>

TEST(GunCatalogTest, SharedFeedKeepsLegacyDefaultsAndRejectsCrossPlatformIllustrations) {
    const auto& c=publishedContentRegistry();
    const auto fits=[&](const char* gun,const char* mag) {
        const auto& ids=c.item(ItemDefinitionId{gun}).compatibleMagazineDefinitionIds;
        return std::find(ids.begin(),ids.end(),ItemDefinitionId{mag})!=ids.end();
    };
    EXPECT_TRUE(fits("item.weapon.g17","item.magazine.9mm_15_pistol"));
    EXPECT_TRUE(fits("item.weapon.g17","item.magazine.g17_17"));
    EXPECT_TRUE(fits("item.weapon.g18","item.magazine.g17_17"));
    EXPECT_FALSE(fits("item.weapon.m1911","item.magazine.g17_25"));
    EXPECT_FALSE(fits("item.weapon.awm","item.magazine.r93_15"));
    EXPECT_FALSE(fits("item.weapon.thompson","item.magazine.uzi_45"));
}
TEST(GunCatalogTest, NativePartsHaveRealDefinitionsAndNoUnpublishedPaths) {
    const auto& c=publishedContentRegistry();
    std::set<std::string> guns;
    int mounts{}, components{}, added{};
    for (const auto& d:c.items()) {
        if(d.weaponUse&&!d.compatibilityOnly) guns.emplace(d.definitionId.value());
        if(!gun39::isExpansion(d.definitionId.value()))continue;
        ++added;
        EXPECT_TRUE(d.visualAssetsPublished);
        EXPECT_EQ(d.inventoryTexturePath.find("unpublished"),std::string::npos);
        EXPECT_EQ(d.worldTexturePath.find("unpublished"),std::string::npos);
        if(!d.weaponComponent)continue;
        ++components;
        ASSERT_FALSE(d.weaponComponent->mounts.empty());
        for(const auto& rule:d.weaponComponent->mounts){
            ++mounts;
            EXPECT_TRUE(c.item(rule.weapon).weaponUse);
            EXPECT_TRUE(weaponComponentSlotFor(d,rule.weapon));
        }
    }
    EXPECT_EQ(guns.size(),39U);
    EXPECT_EQ(components,228);
    EXPECT_EQ(mounts,1993);
    EXPECT_EQ(added,342);
}
TEST(GunCatalogTest, PositionConflictsAreSymmetricAndIndependentOfPreviousPreview) {
    constexpr auto gun="item.weapon.m4a1";
    constexpr auto barrel="item.component.native_f_ar_barrel_int";
    constexpr auto tip="item.component.native_u_mz_rifle_sup";
    const auto original=gun39::resolve(gun,{});
    ASSERT_TRUE(original.valid);
    EXPECT_TRUE(gun39::resolve(gun,{tip}).valid);
    EXPECT_TRUE(gun39::resolve(gun,{barrel}).valid);
    EXPECT_FALSE(gun39::conflicts(gun,{barrel,tip}).empty());
    EXPECT_FALSE(gun39::conflicts(gun,{tip,barrel}).empty());
    EXPECT_FALSE(gun39::resolve(gun,{barrel,tip}).valid);
    EXPECT_EQ(original.layers,gun39::resolve(gun,{}).layers);
    EXPECT_FALSE(gun39::resolve("item.weapon.unknown",{}).valid);
    EXPECT_FALSE(gun39::resolve(gun,{"item.component.no_such_part"}).valid);
}
TEST(GunCatalogTest, MultiLayerProjectionPreservesActualFeedAndAssemblyOrigin) {
    constexpr auto gun="item.weapon.g17";
    std::vector<std::string> parts{"item.component.native_f_g_optic_slide","item.component.native_u_opt_micro","item.magazine.g17_25"};
    const auto a=gun39::resolve(gun,parts);
    ASSERT_TRUE(a.valid);
    EXPECT_EQ(a.layers.size(),a.keys.size());
    EXPECT_EQ(std::count(a.keys.begin(),a.keys.end(),"optic"),1);
    EXPECT_EQ(std::count(a.keys.begin(),a.keys.end(),"feed"),1);
    std::reverse(parts.begin(),parts.end());
    EXPECT_EQ(gun39::resolve(gun,parts).layers,a.layers);
    EXPECT_FALSE(gun39::resolve(gun,{"item.component.native_u_opt_micro"}).valid);
}
