#include "ui_merchant_projection.h"

#include "alpha_content_ids.h"
#include "economy_domain.h"
#include "home_founding_domain.h"

#include <algorithm>
#include <set>

#include <gtest/gtest.h>

namespace {
constexpr auto zh = UiLanguage::SimplifiedChinese;
const ItemDefinitionId cell{"item.battery.universal"};

const UiMerchantItem *findRow(const UiMerchantPocket &pocket, AssetInstanceId id) {
    const auto it = std::find_if(pocket.items.begin(), pocket.items.end(),
                                 [id](const auto &row) { return row.instance == id; });
    return it == pocket.items.end() ? nullptr : &*it;
}

const UiMerchantItem *findOffer(const UiMerchantProjection &view, const ItemDefinitionId &id) {
    for (const auto &stock : view.stock)
        for (const auto &offer : stock)
            if (offer.definition == id)
                return &offer;
    return nullptr;
}

TEST(UiMerchantProjectionTest, PublishedPricesAndRealFootprintsArePartitionedExactlyOnce) {
    const auto &content = publishedContentRegistry();
    const auto profile = makeNewPublishedProfile("merchant-stock", content);
    const auto before = profileStateFingerprint(profile);
    const auto view = projectUiMerchant(profile, content, zh);
    EXPECT_EQ(view.profile, profile.profileId);
    EXPECT_EQ(view.revision, profile.revision);
    EXPECT_EQ(view.cash, profile.currency);
    std::set<ItemDefinitionId> seen;
    for (const auto &stock : view.stock) {
        EXPECT_FALSE(stock.empty());
        for (const auto &offer : stock) {
            EXPECT_TRUE(seen.insert(offer.definition).second);
            const auto &d = content.item(offer.definition);
            EXPECT_GT(d.marketBuyPrice, 0U);
            EXPECT_EQ(offer.price, d.marketBuyPrice);
            EXPECT_EQ(offer.instance, 0U);
            EXPECT_EQ(offer.count, 1U);
            EXPECT_NE(offer.group, UiMerchantGroup::All);
            EXPECT_EQ(offer.w, d.inventoryWidthCells);
            EXPECT_EQ(offer.h, d.inventoryHeightCells);
            EXPECT_FALSE(offer.description.empty());
        }
    }
    EXPECT_EQ(seen.size(), content.fixedSupplyItemIds().size());
    for (const auto &id : content.fixedSupplyItemIds())
        EXPECT_TRUE(seen.contains(id));
    const auto *bandage = findOffer(view, alpha_content::bandage);
    ASSERT_NE(bandage, nullptr);
    EXPECT_EQ(bandage->group, UiMerchantGroup::Medical);
    EXPECT_EQ(bandage->name, "绷带");
    EXPECT_TRUE(std::any_of(view.stock[0].begin(), view.stock[0].end(),
                            [](const auto &offer) { return offer.definition == alpha_content::bandage; }));
    const auto en = projectUiMerchant(profile, content, UiLanguage::English);
    ASSERT_NE(findOffer(en, alpha_content::bandage), nullptr);
    EXPECT_EQ(findOffer(en, alpha_content::bandage)->name, "Bandage");
    EXPECT_EQ(profileStateFingerprint(profile), before);
}

TEST(UiMerchantProjectionTest, MissingPackThenEquippedPackUsesSourcePositionsAndRotation) {
    const auto &c = publishedContentRegistry();
    ProfileState p;
    const auto missing = projectUiMerchant(p, c, zh);
    EXPECT_EQ(missing.pockets[0].owner, 0U);
    EXPECT_TRUE(missing.pockets[0].items.empty());
    EXPECT_FALSE(missing.pockets[0].name.empty());
    const auto pack = p.assets.create(c.item(ItemDefinitionId{"item.container.backpack_expedition"}),
                                      EquippedAssetLocation{EquipmentSlotKind::Backpack});
    const auto item = p.assets.create(c.item(ItemDefinitionId{"item.loot.copper_wire_spool"}),
                                      StoredAssetLocation{ProfileContainerId::compartment(pack, 0), {7, 5}});
    p.assets.findMutable(item)->orientation = ItemOrientation::Degrees90;
    const auto other =
        p.assets.create(c.item(cell), StoredAssetLocation{ProfileContainerId::stash(), {23, 15}}, 4);
    const auto view = projectUiMerchant(p, c, zh);
    const auto &bag = view.pockets[0];
    EXPECT_EQ(bag.owner, pack);
    EXPECT_EQ(bag.cols, 9);
    EXPECT_EQ(bag.rows, 6);
    EXPECT_EQ(bag.used, 2);
    ASSERT_EQ(bag.items.size(), 1U);
    const auto &row = bag.items.front();
    EXPECT_EQ(row.instance, item);
    EXPECT_EQ(row.orientation, ItemOrientation::Degrees90);
    EXPECT_EQ(row.x, 7);
    EXPECT_EQ(row.y, 5);
    EXPECT_EQ(row.w, 2);
    EXPECT_EQ(row.h, 1);
    const auto &stash = view.pockets[1];
    EXPECT_EQ(stash.cols, 24);
    EXPECT_EQ(stash.rows, 16);
    EXPECT_EQ(stash.used, 1);
    ASSERT_EQ(stash.items.size(), 1U);
    EXPECT_EQ(stash.items[0].instance, other);
    EXPECT_EQ(stash.items[0].x, 23);
    EXPECT_EQ(stash.items[0].y, 15);
    EXPECT_EQ(stash.items[0].count, 4U);
    EXPECT_EQ(stash.items[0].price, c.item(cell).marketRecyclePrice);
}

TEST(UiMerchantProjectionTest, StoredRoundsBlockQuotesInBothPockets) {
    const auto &c = publishedContentRegistry();
    ProfileState p;
    const auto pack = p.assets.create(c.item(alpha_content::backpack), EquippedAssetLocation{EquipmentSlotKind::Backpack});
    for (const auto container : {ProfileContainerId::stash(), ProfileContainerId::compartment(pack, 0)}) {
        const auto mag = p.assets.create(c.item(alpha_content::magazine), StoredAssetLocation{container, {0, 0}});
        const auto gun = p.assets.create(c.item(alpha_content::pistol), StoredAssetLocation{container, {1, 0}});
        p.assets.findMutable(mag)->magazineRounds.push_back({alpha_content::ammunition, "aid-ammo"});
        p.assets.findMutable(gun)->chamberedRound = MagazineRoundRecord{alpha_content::ammunition};
        const auto before = profileStateFingerprint(p);
        for (auto lang : {zh, UiLanguage::English}) {
            const auto view = projectUiMerchant(p, c, lang);
            for (const auto id : {mag, gun}) {
                const auto *row = findRow(view.pockets[container.ownerAssetId ? 0 : 1], id);
                ASSERT_NE(row, nullptr);
                EXPECT_FALSE(row->price);
                EXPECT_FALSE(row->blocked.empty());
            }
        }
        EXPECT_EQ(profileStateFingerprint(p), before);
    }
}

TEST(UiMerchantProjectionTest, ProtectedAndNestedAssetsDoNotOfferASecondSale) {
    const auto &c = publishedContentRegistry();
    ProfileState p;
    const auto stash = ProfileContainerId::stash();
    const auto pack = p.assets.create(c.item(alpha_content::backpack), StoredAssetLocation{stash, {0, 0}});
    const auto inside =
        p.assets.create(c.item(cell), StoredAssetLocation{ProfileContainerId::compartment(pack, 0), {0, 0}});
    const auto relief =
        p.assets.create(c.item(alpha_content::bandage), StoredAssetLocation{stash, {4, 0}}, 1, "relief");
    const auto view = projectUiMerchant(p, c, zh);
    const auto &stock = view.pockets[1];
    EXPECT_EQ(stock.items.size(), 2U);
    EXPECT_EQ(findRow(stock, inside), nullptr);
    for (auto id : {pack, relief}) {
        const auto *item = findRow(stock, id);
        ASSERT_NE(item, nullptr);
        EXPECT_FALSE(item->price);
        EXPECT_FALSE(item->blocked.empty());
    }
}

TEST(UiMerchantProjectionTest, DeviceQuoteMatchesActualReceiptAndCountsBatteryOnlyOnce) {
    const auto &c = publishedContentRegistry();
    auto p = makeNewAlphaProfile("merchant-offer", c);
    const auto &device = c.item(ItemDefinitionId{"item.component.weapon_flashlight_basic"});
    const auto at = findFirstProfileFit(p, c, ProfileContainerId::stash(), device, ItemOrientation::Degrees0);
    ASSERT_TRUE(at);
    const auto root = p.assets.create(device, StoredAssetLocation{ProfileContainerId::stash(), *at});
    const auto child = p.assets.create(c.item(cell), InstalledDeviceBatteryLocation{root});
    const auto view = projectUiMerchant(p, c, zh);
    const auto *row = findRow(view.pockets[1], root);
    ASSERT_NE(row, nullptr);
    ASSERT_TRUE(row->price);
    EXPECT_EQ(*row->price, device.marketRecyclePrice + c.item(cell).marketRecyclePrice);
    EXPECT_EQ(findRow(view.pockets[1], child), nullptr);
    const auto receipt = executeEconomy(p, c, RecycleCommand{root}, {p.revision, "merchant-sale"});
    ASSERT_TRUE(receipt.succeeded) << receipt.message;
    EXPECT_EQ(receipt.currencyDelta, static_cast<std::int64_t>(*row->price));
}

TEST(UiMerchantProjectionTest, EveryDisplayedOfferCanActuallyBeBoughtFromAnOpenStore) {
    const auto &content = publishedContentRegistry();
    auto initial = makeNewHomeProfile("merchant-catalog",content,kFixedHomeTownLayout);
    const auto &plot = homePlotDefinitions(kFixedHomeTownLayout).back();
    ASSERT_TRUE(executeHomeFounding(initial,content,plot.id,kFoundingRegion,plot.corePosition,
        {initial.revision,"establish"}).succeeded);
    ASSERT_FALSE(initial.homeFounding.town.depletedRooms.contains("police"));
    const auto stash = ProfileContainerId::stash();
    const auto view = projectUiMerchant(initial,content,zh);
    unsigned guns{}, magazines{}, rounds{};
    for (std::size_t side=0; side<view.stock.size(); ++side) {
        const auto &stock = view.stock[side];
        ASSERT_FALSE(stock.empty());
        for (const auto &offer : stock) {
            SCOPED_TRACE(std::string(offer.definition.value()));
            const auto &d = content.item(offer.definition);
            ASSERT_TRUE(offer.blocked.empty()) << offer.blocked;
            ASSERT_EQ(offer.price,d.marketBuyPrice);
            const MerchantTradeCommand buy{offer.definition,0,stash,1,d.marketBuyPrice};
            auto p = initial;
            p.currency = d.marketBuyPrice;
            const auto count = [&] {
                unsigned total{};
                for (const auto *a:assetsInContainer(p,stash))
                    if (a->definitionId==offer.definition) total+=a->quantity;
                return total;
            };
            const auto before = count();
            ASSERT_EQ(queryMerchantLimit(p,content,buy).maximum,1U);
            const CommandContext action{p.revision,"one-item"};
            const auto receipt = executeEconomy(p,content,buy,action);
            ASSERT_TRUE(receipt.succeeded) << receipt.message;
            EXPECT_EQ(p.currency,0U);
            EXPECT_EQ(count(),before+1);
            EXPECT_TRUE(executeEconomy(p,content,buy,action).alreadyCommitted);
            EXPECT_EQ(count(),before+1);
            EXPECT_TRUE(validateProfileState(p,content).valid);
            if (d.weaponUse || d.ammunitionUse || d.magazineUse) {
                guns += d.weaponUse ? 1 : 0;
                magazines += d.magazineUse ? 1 : 0;
                rounds += d.ammunitionUse ? 1 : 0;
                auto legacy = initial;
                legacy.currency = d.marketBuyPrice;
                EXPECT_TRUE(executeEconomy(legacy,content,PurchaseCommand{offer.definition,1},
                    {legacy.revision,"old-purchase"}).succeeded);
            }
        }
        RecordProperty(side==0?"ordinary":"blackMarket",static_cast<int>(stock.size()));
    }
    EXPECT_GT(guns,0U);
    EXPECT_GT(magazines,0U);
    EXPECT_GT(rounds,0U);
    RecordProperty("weapons",guns);
    RecordProperty("magazines",magazines);
    RecordProperty("ammo",rounds);
}
} // namespace
