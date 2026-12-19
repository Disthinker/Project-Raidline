#include "ui_merchant.h"

#include <algorithm>
#include <gtest/gtest.h>

namespace {
using Action = UiMerchant::Action;
using Pointer = UiMerchant::Pointer;

constexpr Vec2 first{232, 231}, confirm{700, 470}, cancel{520, 470}, input{648, 345};
constexpr Vec2 market{388, 150}, ordinary{226, 150}, bag{728, 150}, stash{835, 150};

UiMerchantItem product(const char *id, UiMerchantGroup group, std::uint64_t price) {
    UiMerchantItem item;
    item.definition = ItemDefinitionId{id};
    item.name = id;
    item.group = group;
    item.price = price;
    return item;
}

class UiMerchantTest : public ::testing::Test {
  protected:
    UiMerchant shop;
    UiMerchantProjection data;
    bool busy{};
    std::uint32_t limit{70};

    void SetUp() override {
        data.profile = "merchant-controls";
        data.language = UiLanguage::SimplifiedChinese;
        data.revision = 8;
        data.cash = 10000;
        data.stock[0].push_back(product("item.test.water", UiMerchantGroup::Tools, 3));
        data.stock[1].push_back(product("item.test.radio", UiMerchantGroup::Tools, 11));
        auto &pack = data.pockets[0];
        pack.owner = 82;
        pack.cols = 9;
        pack.rows = 6;
        auto &warehouse = data.pockets[1];
        warehouse.cols = 24;
        warehouse.rows = 16;
        auto stack = product("item.test.water", UiMerchantGroup::Tools, 2);
        stack.instance = 61;
        stack.count = 6;
        pack.items.push_back(stack);
        stack.instance = 90;
        warehouse.items.push_back(stack);
    }

    UiMerchant::View view() {
        return {data,
                [this](const UiMerchant::Request &r) -> UiMerchant::Limit {
                    if (!r.stash && !data.pockets[0].owner)
                        return {0, "No backpack"};
                    const auto &pocket = data.pockets[r.stash ? 1 : 0];
                    if (r.owner != pocket.owner || r.revision != data.revision)
                        return {0, "Stale trade"};
                    if (!r.instance)
                        return {limit, "Limit reached"};
                    for (const auto &item : pocket.items)
                        if (item.instance == r.instance)
                            return {std::min(limit, item.count), "Not enough items"};
                    return {0, "Missing stack"};
                },
                busy};
    }
    UiMerchant::Result pointer(Pointer kind, Vec2 at, int delta = 0) {
        return shop.pointer(view(), {kind, at, delta});
    }
    UiMerchant::Result click(Vec2 at) {
        EXPECT_EQ(pointer(Pointer::Down, at).action, Action::None);
        return pointer(Pointer::Up, at);
    }
    UiMerchant::Result key(SDL_Keycode code, bool repeated = false) {
        return shop.key(view(), code, repeated);
    }
};

TEST_F(UiMerchantTest, MultiCellFootprintIncludesAllCornersAndNoOutsidePixels) {
    data.stock[0][0].w = 3;
    data.stock[0][0].h = 2;
    for (const float x : {214.5f, 267.0f, 321.5f}) {
        for (const float y : {213.5f, 248.0f, 284.5f}) {
            EXPECT_EQ(click({x, y}).action, Action::None);
            ASSERT_TRUE(shop.dialogOpen());
            EXPECT_EQ(click(cancel).action, Action::None);
            EXPECT_FALSE(shop.dialogOpen());
        }
    }
    EXPECT_EQ(click({323, 224}).action, Action::None);
    EXPECT_EQ(click({242, 286}).action, Action::None);
    EXPECT_FALSE(shop.dialogOpen());
}

TEST_F(UiMerchantTest, LeavingTargetAndCancellingOwnershipBothDropThePress) {
    EXPECT_EQ(pointer(Pointer::Move, first).action, Action::None);
    EXPECT_FALSE(shop.dialogOpen());
    EXPECT_EQ(pointer(Pointer::Down, first).action, Action::None);
    EXPECT_EQ(pointer(Pointer::Move, {640, 550}).action, Action::None);
    EXPECT_EQ(pointer(Pointer::Up, first).action, Action::None);
    EXPECT_FALSE(shop.dialogOpen());
    EXPECT_EQ(pointer(Pointer::Down, first).action, Action::None);
    shop.cancelPointer();
    EXPECT_EQ(pointer(Pointer::Up, first).action, Action::None);
    EXPECT_FALSE(shop.dialogOpen());
    EXPECT_EQ(click(first).action, Action::None);
    ASSERT_TRUE(shop.dialogOpen());
    EXPECT_EQ(pointer(Pointer::Down, confirm).action, Action::None);
    EXPECT_EQ(pointer(Pointer::Cancel, confirm).action, Action::None);
    EXPECT_EQ(pointer(Pointer::Up, confirm).action, Action::None);
}

TEST_F(UiMerchantTest, SelectingASellerAndDestinationBindsOneTradeToTheCurrentVersion) {
    click(market);
    click(stash);
    click(first);
    ASSERT_TRUE(shop.dialogOpen());
    const auto order = click(confirm);
    ASSERT_EQ(order.action, Action::Trade);
    EXPECT_TRUE(order.request.blackMarket);
    EXPECT_TRUE(order.request.stash);
    EXPECT_EQ(order.request.owner, 0U);
    EXPECT_EQ(order.request.definition, data.stock[1][0].definition);
    EXPECT_EQ(order.request.quantity, 1U);
    EXPECT_EQ(order.request.unitPrice, 11U);
    EXPECT_EQ(order.request.revision, data.revision);
    EXPECT_EQ(order.request.instance, 0U);
    shop.finish(true);
    click(ordinary);
    click(bag);
    click(first);
    const auto second = click(confirm);
    ASSERT_EQ(second.action, Action::Trade);
    EXPECT_FALSE(second.request.blackMarket);
    EXPECT_FALSE(second.request.stash);
    EXPECT_EQ(second.request.owner, 82U);
    EXPECT_EQ(second.request.definition, data.stock[0][0].definition);
    EXPECT_EQ(second.request.unitPrice, 3U);
}

TEST_F(UiMerchantTest, CategoryReplacesOffersWithoutMovingPlayerInventory) {
    const auto medical = product("item.test.bandage", UiMerchantGroup::Medical, 12);
    data.stock[0].push_back(medical);
    click({179, 303});
    click(first);
    const auto order = click(confirm);
    ASSERT_EQ(order.action, Action::Trade);
    EXPECT_EQ(order.request.definition, medical.definition);
    shop.finish(true);
    click({762, 303});
    ASSERT_TRUE(shop.dialogOpen());
    const auto sale = click(confirm);
    ASSERT_EQ(sale.action, Action::Trade);
    EXPECT_EQ(sale.request.instance, 61U);
}

TEST_F(UiMerchantTest, NumericInputCreatesOneBatchWithoutMutatingProjection) {
    click(first);
    click(input);
    EXPECT_EQ(key(SDLK_3).action, Action::None);
    EXPECT_EQ(key(SDLK_0).action, Action::None);
    EXPECT_EQ(key(SDLK_RETURN, true).action, Action::None);
    const auto order = key(SDLK_RETURN);
    ASSERT_EQ(order.action, Action::Trade);
    EXPECT_EQ(order.request.quantity, 30U);
    EXPECT_EQ(order.request.unitPrice, 3U);
    EXPECT_EQ(data.cash, 10000U);
    EXPECT_EQ(data.pockets[0].items.front().count, 6U);
}

TEST_F(UiMerchantTest, SaleUsesExactStackAndSamePriceAtBothMerchants) {
    for (bool black : {false, true}) {
        click(black ? market : ordinary);
        for (bool warehouse : {false, true}) {
            click(warehouse ? stash : bag);
            click(warehouse ? Vec2{708, 249} : Vec2{762, 303});
            ASSERT_TRUE(shop.dialogOpen());
            click(input);
            key(SDLK_2);
            const auto sale = click(confirm);
            ASSERT_EQ(sale.action, Action::Trade);
            EXPECT_EQ(sale.request.blackMarket, black);
            EXPECT_EQ(sale.request.stash, warehouse);
            EXPECT_EQ(sale.request.owner, warehouse ? 0U : 82U);
            EXPECT_EQ(sale.request.instance, warehouse ? 90U : 61U);
            EXPECT_EQ(sale.request.quantity, 2U);
            EXPECT_EQ(sale.request.unitPrice, 2U);
            shop.finish(true);
        }
    }
}

TEST_F(UiMerchantTest, StepperMaximumAndSliderRespectHostLimit) {
    limit = 42;
    click(first);
    click({731, 345});
    click({731, 345});
    click({562, 345});
    const auto two = click(confirm);
    ASSERT_EQ(two.action, Action::Trade);
    EXPECT_EQ(two.request.quantity, 2U);
    shop.finish(true);
    click(first);
    click({780, 345});
    const auto max = click(confirm);
    ASSERT_EQ(max.action, Action::Trade);
    EXPECT_EQ(max.request.quantity, 42U);
    shop.finish(true);
    click(first);
    pointer(Pointer::Down, {475, 390});
    pointer(Pointer::Move, {806, 390});
    pointer(Pointer::Up, {806, 390});
    const auto drag = click(confirm);
    ASSERT_EQ(drag.action, Action::Trade);
    EXPECT_EQ(drag.request.quantity, 42U);
}

TEST_F(UiMerchantTest, InvalidQuantitiesAndZeroLimitCannotSubmit) {
    limit = 4;
    click(first);
    click(input);
    key(SDLK_5);
    EXPECT_EQ(click(confirm).action, Action::None);
    ASSERT_TRUE(shop.dialogOpen());
    click(input);
    key(SDLK_0);
    EXPECT_EQ(key(SDLK_RETURN).action, Action::None);
    EXPECT_EQ(key(SDLK_ESCAPE).action, Action::None);
    EXPECT_FALSE(shop.dialogOpen());
    limit = 0;
    click(first);
    EXPECT_EQ(click(confirm).action, Action::None);
}

TEST_F(UiMerchantTest, BatchCapAndWheelStayWithinThreeDigits) {
    limit = 1500;
    click(first);
    click({780, 345});
    const auto cap = click(confirm);
    ASSERT_EQ(cap.action, Action::Trade);
    EXPECT_EQ(cap.request.quantity, 999U);
    shop.finish(true);
    click(first);
    EXPECT_EQ(pointer(Pointer::Wheel, input, 1).action, Action::None);
    const auto incremented = click(confirm);
    ASSERT_EQ(incremented.action, Action::Trade);
    EXPECT_EQ(incremented.request.quantity, 2U);
}

TEST_F(UiMerchantTest, BusyAndPendingStatesRejectRepeatedCommitsUntilReceipt) {
    click(first);
    ASSERT_TRUE(shop.dialogOpen());
    busy = true;
    EXPECT_EQ(click(confirm).action, Action::None);
    EXPECT_EQ(key(SDLK_RETURN).action, Action::None);
    busy = false;
    ASSERT_EQ(click(confirm).action, Action::Trade);
    EXPECT_EQ(click(confirm).action, Action::None);
    EXPECT_EQ(key(SDLK_RETURN).action, Action::None);
    shop.finish(true);
    EXPECT_FALSE(shop.dialogOpen());
    click(first);
    ASSERT_EQ(click(confirm).action, Action::Trade);
    shop.finish(false, "Inventory changed");
    EXPECT_EQ(data.cash, 10000U);
}

TEST_F(UiMerchantTest, RevisionChangeCancelsPressedItemAndStaleConfirmation) {
    pointer(Pointer::Down, first);
    ++data.revision;
    EXPECT_EQ(pointer(Pointer::Up, first).action, Action::None);
    EXPECT_FALSE(shop.dialogOpen());
    click(first);
    ASSERT_TRUE(shop.dialogOpen());
    ++data.revision;
    EXPECT_EQ(click(confirm).action, Action::None);
    shop.reset();
    click(first);
    ASSERT_TRUE(shop.dialogOpen());
    data.profile = "another-profile";
    EXPECT_EQ(key(SDLK_RETURN).action, Action::None);
}

TEST_F(UiMerchantTest, MissingBackpackCannotProduceAnUnownedPurchase) {
    data.pockets[0] = {};
    click(first);
    const auto firstResult = click(confirm);
    if (firstResult.action == Action::Trade) {
        EXPECT_TRUE(firstResult.request.stash);
        shop.finish(true);
    } else if (shop.dialogOpen()) {
        click(cancel);
    }
    click(stash);
    click(first);
    const auto order = click(confirm);
    ASSERT_EQ(order.action, Action::Trade);
    EXPECT_TRUE(order.request.stash);
    EXPECT_EQ(order.request.owner, 0U);
}

TEST_F(UiMerchantTest, ServicesAndExitRemainSeparateFromShopTransactions) {
    EXPECT_EQ(click({512, 149}).action, Action::Services);
    shop.reset();
    EXPECT_EQ(click({1112, 149}).action, Action::Close);
    shop.reset();
    EXPECT_EQ(key(SDLK_ESCAPE).action, Action::Close);
}
TEST_F(UiMerchantTest, NoPackDefaultsToStashAndExplicitEmptyPackCannotBuy) {
    data.pockets[0] = {};
    click(first);
    const auto result = click(confirm);
    ASSERT_EQ(result.action, Action::Trade);
    ASSERT_TRUE(result.request.stash);
    shop.finish(true);
    click(bag);
    click(first);
    EXPECT_EQ(click(confirm).action, Action::None);
}

TEST_F(UiMerchantTest, MultiCellOverflowUsesWholeNewShelfAndResetsOnCategorySwitch) {
    auto &list = data.stock[0];
    list.clear();
    for (int i = 0; i < 11; ++i) {
        auto d = product(("item.test.block_" + std::to_string(i)).c_str(), UiMerchantGroup::Tools, 1);
        d.w = 4;
        d.h = 3;
        list.push_back(d);
    }
    pointer(Pointer::Wheel, first, 1);
    click({345, 310});
    const auto result = click(confirm);
    ASSERT_EQ(result.action, Action::Trade);
    EXPECT_EQ(result.request.definition, list[9].definition);
    shop.finish(true);
    click({179, 327});
    click(first);
    const auto again = click(confirm);
    ASSERT_EQ(again.action, Action::Trade);
    EXPECT_EQ(again.request.definition, list[0].definition);
}

TEST_F(UiMerchantTest, SellFromSecondVisualPageUsesUnderlyingIdAndIgnoresAnotherContainer) {
    auto &items = data.pockets[1].items;
    auto item = items.front();
    items.clear();
    for (int i = 0; i < 109; ++i) {
        item.instance = 100 + i;
        item.x = i % 24;
        item.y = i / 24;
        items.push_back(item);
    }
    click(stash);
    pointer(Pointer::Wheel, {725, 243}, 1);
    click({700, 244});
    const auto result = click(confirm);
    ASSERT_EQ(result.action, Action::Trade);
    EXPECT_EQ(result.request.instance, 208u);
    EXPECT_TRUE(result.request.stash);
    EXPECT_EQ(result.request.quantity, 6u);
}

TEST_F(UiMerchantTest, LaterStackReceivesFocusAfterPurchaseRatherThanUnchangedFullStack) {
    auto &items = data.pockets[1].items;
    auto item = items.front();
    items.clear();
    for (int i = 0; i < 109; ++i) {
        item.instance = 100 + i;
        item.x = i % 24;
        item.y = i / 24;
        item.count = i == 108 ? 1 : 6;
        items.push_back(item);
    }
    click(stash);
    click(first);
    ASSERT_EQ(click(confirm).action, Action::Trade);
    shop.finish(true);
    ++data.revision;
    ++items.back().count;
    click({700, 244});
    const auto result = click(confirm);
    ASSERT_EQ(result.action, Action::Trade);
    EXPECT_EQ(result.request.instance, 208u);
    EXPECT_EQ(result.request.quantity, 2u);
}

TEST_F(UiMerchantTest, RevalidationRejectsAnOrderIfHostCapacityShrinks) {
    click(first);
    key(SDLK_2);
    key(SDLK_0);
    limit = 5;
    EXPECT_EQ(click(confirm).action, Action::None);
    EXPECT_TRUE(shop.dialogOpen());
    key(SDLK_HOME);
    const auto result = key(SDLK_RETURN);
    ASSERT_EQ(result.action, Action::Trade);
    EXPECT_EQ(result.request.quantity, 1u);
}

} // namespace
