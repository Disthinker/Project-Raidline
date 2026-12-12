#include <gtest/gtest.h>

#include "alpha_content_ids.h"
#include "ui_deployment_board.h"

namespace {
class UiDeploymentBoardTest : public ::testing::Test {
  protected:
    using Key = UiDeploymentBoard::Key;
    using Page = UiDeploymentBoard::Page;
    using Event = UiDeploymentEventKind;
    static constexpr UiLanguage language = UiLanguage::SimplifiedChinese;
    const ContentRegistry &content = publishedContentRegistry();
    ProfileState profile = makeNewPublishedProfile("ui-deployment-board", content);
    AssetInstanceId rig{}, pack{}, bandage{}, cola{};
    UiDeploymentState ui;
    UiDeploymentProjection raid;
    UiDeploymentKit kit;
    UiDeploymentBoard board;

    void SetUp() override {
        for (const auto &[id, asset] : profile.assets.records()) {
            if (asset.definitionId == ItemDefinitionId{"item.container.chest_rig_assault"})
                rig = id;
            if (asset.definitionId == ItemDefinitionId{"item.container.backpack_expedition"})
                pack = id;
        }
        ASSERT_NE(rig, 0U);
        ASSERT_NE(pack, 0U);
        ASSERT_TRUE(executeInventory(profile, content,
                                     InventoryEquipCommand{rig, EquipmentSlotKind::ChestRig},
                                     CommandContext{profile.revision, "rig"})
                        .succeeded);
        ASSERT_TRUE(executeInventory(profile, content,
                                     InventoryEquipCommand{pack, EquipmentSlotKind::Backpack},
                                     CommandContext{profile.revision, "pack"})
                        .succeeded);
        bandage = profile.assets.create(content.item(alpha_content::bandage),
                                        StoredAssetLocation{ProfileContainerId::compartment(rig, 0), {0, 0}});
        cola = profile.assets.create(content.item(alpha_content::lootCola),
                                     StoredAssetLocation{ProfileContainerId::compartment(pack, 0), {1, 0}});
        profile.currency = 1000;
        kit = projectUiDeploymentKit(profile, content, language);
        raid = projectUiDeployment(profile, content, language, MapDefinitionId{"map.raid.frontier_exchange"},
                                   {}, std::nullopt, 0, ui);
        ASSERT_TRUE(raid.mapValid);
    }

    using Control = UiDeploymentControl;
    using Category = RaidIntelligenceCategory;

    void refresh(RaidIntelligenceLoadout carried = {}) {
        raid = projectUiDeployment(profile, content, language, MapDefinitionId{"map.raid.frontier_exchange"},
                                   carried, std::nullopt, 0, ui);
        kit = projectUiDeploymentKit(profile, content, language);
    }

    UiDeploymentBoard::Result click(float x, float y) {
        (void)board.pointer(view(), {Event::Down, {x, y}});
        return board.pointer(view(), {Event::Up, {x, y}});
    }

    void enterIntel() {
        EXPECT_FALSE(board.key(view(), Key::Accept).action);
        ASSERT_EQ(board.page(), Page::Kit);
        EXPECT_FALSE(board.key(view(), Key::Accept).action);
        refresh();
        ASSERT_EQ(board.page(), Page::Intelligence);
    }
    UiDeploymentBoard::View view() { return {raid, kit, ui}; }
};

TEST_F(UiDeploymentBoardTest, KitAlignsBothCarriedGridsWithEquipmentAndExcludesWarehouse) {
    ASSERT_EQ(kit.grids.size(), 2U);
    const auto &[upper, lower] = kit.grids;
    EXPECT_EQ(kit.weightGrams, carriedWeightGrams(profile, content));
    EXPECT_EQ(kit.slots[2].id, rig);
    EXPECT_EQ(kit.slots[3].id, pack);
    EXPECT_EQ(upper.id, rig);
    EXPECT_EQ(lower.id, pack);
    EXPECT_EQ(upper.rect.x, 400);
    EXPECT_EQ(lower.rect.x, upper.rect.x);
    EXPECT_EQ(upper.rect.y, 176);
    EXPECT_EQ(lower.rect.y, 412);
    EXPECT_EQ(kit.slots[0].rect.y, upper.rect.y);
    EXPECT_EQ(kit.slots[4].rect.y, lower.rect.y);
    EXPECT_EQ(upper.rect.w, 200);
    EXPECT_EQ(upper.rect.h, 160);
    EXPECT_EQ(lower.rect.w, 360);
    EXPECT_EQ(lower.rect.h, 240);
    ASSERT_EQ(upper.items.size(), 1U);
    ASSERT_EQ(lower.items.size(), 1U);
    EXPECT_EQ(upper.items.front().id, bandage);
    EXPECT_EQ(lower.items.front().id, cola);
    EXPECT_EQ(lower.items.front().rect.x, lower.rect.x + lower.cellSize);
    EXPECT_FALSE(beginUiDeploymentKitDrag(kit, {840, 196}));
    EXPECT_FALSE(beginUiDeploymentKitDrag(kit, {460, 196}));
}

TEST_F(UiDeploymentBoardTest, DropsOnlyOfferWholeStackIntentsIntoVacantCells) {
    const auto before = profileStateFingerprint(profile);
    const auto drag = beginUiDeploymentKitDrag(kit, {420, 196});
    ASSERT_TRUE(drag);
    EXPECT_EQ(drag->id, bandage);
    EXPECT_FALSE(dropUiDeploymentKitDrag(kit, *drag, {420, 196}));
    EXPECT_FALSE(dropUiDeploymentKitDrag(kit, *drag, {460, 432}));
    EXPECT_FALSE(dropUiDeploymentKitDrag(kit, *drag, {760, 432}));
    const auto move = dropUiDeploymentKitDrag(kit, *drag, {420, 432});
    ASSERT_TRUE(move);
    EXPECT_EQ(move->instanceId, bandage);
    EXPECT_EQ(move->quantity, 0U);
    EXPECT_EQ(move->destination, (StoredAssetLocation{ProfileContainerId::compartment(pack, 0), {0, 0}}));
    EXPECT_TRUE(queryInventory(profile, content, *move).canCommit);
    EXPECT_EQ(profileStateFingerprint(profile), before);
}

TEST_F(UiDeploymentBoardTest, UnequalCellSizesPreserveGrabbedCellAndCheckEntireFootprint) {
    ASSERT_EQ(kit.grids[0].items.size(), 1U);
    auto &item = kit.grids[0].items.front();
    item.footprint = {2, 1};
    item.orientation = ItemOrientation::Degrees90;
    item.rect.w = 80;
    kit.grids[1].cellSize = 32;
    kit.grids[1].rect = {400, 412, 288, 192};
    const auto drag = beginUiDeploymentKitDrag(kit, {460, 196});
    ASSERT_TRUE(drag);
    EXPECT_EQ(drag->grabbedCell, (GridPosition{1, 0}));
    EXPECT_FALSE(dropUiDeploymentKitDrag(kit, *drag, {416, 428}));
    EXPECT_FALSE(dropUiDeploymentKitDrag(kit, *drag, {448, 428}));
    const auto move = dropUiDeploymentKitDrag(kit, *drag, {512, 428});
    ASSERT_TRUE(move);
    EXPECT_EQ(move->destination.origin, (GridPosition{2, 0}));
    EXPECT_EQ(move->destinationOrientation, item.orientation);
}

TEST_F(UiDeploymentBoardTest, StaleDragRejectedAcrossRevisionAndUnsavedChanges) {
    const auto drag = beginUiDeploymentKitDrag(kit, {420, 196});
    ASSERT_TRUE(drag);
    ++profile.revision;
    const auto revised = projectUiDeploymentKit(profile, content, language);
    EXPECT_EQ(revised.contentsKey, kit.contentsKey);
    EXPECT_FALSE(dropUiDeploymentKitDrag(revised, *drag, {420, 432}));
    const auto resumed = beginUiDeploymentKitDrag(revised, {420, 196});
    ASSERT_TRUE(resumed);
    (void)profile.assets.create(content.item(alpha_content::bandage),
                                StoredAssetLocation{ProfileContainerId::compartment(rig, 0), {2, 0}});
    const auto changed = projectUiDeploymentKit(profile, content, language);
    EXPECT_NE(changed.contentsKey, revised.contentsKey);
    EXPECT_FALSE(dropUiDeploymentKitDrag(changed, *resumed, {420, 432}));
}

TEST_F(UiDeploymentBoardTest, KitInputRequiresSeparateConfirmAndCancelsLostPointer) {
    const auto before = profileStateFingerprint(profile);
    ASSERT_EQ(board.page(), Page::Map);
    EXPECT_FALSE(board.key(view(), Key::Accept).action);
    EXPECT_FALSE(board.key(view(), Key::Accept, true).action);
    ASSERT_EQ(board.page(), Page::Kit);
    EXPECT_FALSE(board.pointer(view(), {Event::Down, {420, 196}}).move);
    board.cancelPointer();
    EXPECT_FALSE(board.pointer(view(), {Event::Up, {420, 432}}).move);
    EXPECT_FALSE(board.pointer(view(), {Event::Down, {420, 196}}).move);
    const auto drop = board.pointer(view(), {Event::Up, {420, 432}});
    ASSERT_TRUE(drop.move);
    EXPECT_TRUE(queryInventory(profile, content, *drop.move).canCommit);
    EXPECT_FALSE(board.key(view(), Key::Accept).action);
    EXPECT_EQ(board.page(), Page::Intelligence);
    EXPECT_EQ(ui.tab, UiDeploymentTab::Intelligence);
    EXPECT_FALSE(board.key(view(), Key::Back).action);
    EXPECT_EQ(board.page(), Page::Kit);
    EXPECT_EQ(ui.tab, UiDeploymentTab::Briefing);
    EXPECT_EQ(profileStateFingerprint(profile), before);
}

TEST_F(UiDeploymentBoardTest, SelectionIsBoundToTheMapAndReleaseContext) {
    ASSERT_GE(raid.maps.size(), 2U);
    const auto next = (raid.selectedMapIndex + 1) % raid.maps.size();
    const auto selected = board.key(view(), Key::Next);
    ASSERT_TRUE(selected.action);
    EXPECT_EQ(selected.action->control, Control::Map);
    EXPECT_EQ(selected.action->mapId, raid.maps[next].id);
    EXPECT_TRUE(selected.clearWarning);
    EXPECT_FALSE(board.key(view(), Key::MapIndex, false, raid.maps.size()).action);
    (void)board.pointer(view(), {Event::Down, {1110, 613}});
    ++profile.revision;
    refresh();
    const auto stale = board.pointer(view(), {Event::Up, {1110, 613}});
    EXPECT_FALSE(stale.action);
    EXPECT_FALSE(stale.feedback.empty());
    EXPECT_EQ(board.page(), Page::Map);
}

TEST_F(UiDeploymentBoardTest, FirstReviewThenPurchaseThenChooseOwnedIntel) {
    enterIntel();
    const auto funds = profile.currency;
    ASSERT_EQ(raid.intelligence[0].owned, 0U);
    ASSERT_TRUE(raid.intelligence[0].price);
    const auto price = *raid.intelligence[0].price;
    EXPECT_FALSE(click(665, 252).action);
    ASSERT_EQ(board.page(), Page::Purchase);
    EXPECT_FALSE(board.key(view(), Key::Accept, true).action);
    const auto order = board.key(view(), Key::Accept);
    ASSERT_TRUE(order.action);
    EXPECT_EQ(order.action->control, Control::IntelligenceAction);
    EXPECT_EQ(order.action->mapId, raid.selectedMapId);
    EXPECT_EQ(order.action->category, Category::Transport);
    EXPECT_EQ(profile.currency, funds);
    ASSERT_TRUE(executeRaidIntelligencePurchase(profile, content,
                                                {order.action->mapId, order.action->category},
                                                {profile.revision, "board-buy"})
                    .succeeded);
    refresh();
    EXPECT_EQ(profile.currency, funds - price);
    EXPECT_EQ(raid.intelligence[0].owned, 1U);
    EXPECT_FALSE(raid.intelligence[0].selected);
    const auto choose = click(665, 252);
    ASSERT_TRUE(choose.action);
    EXPECT_EQ(choose.action->category, Category::Transport);
    EXPECT_EQ(board.page(), Page::Intelligence);
    RaidIntelligenceLoadout selected;
    selected.set(choose.action->category, true);
    refresh(selected);
    EXPECT_TRUE(raid.intelligence[0].selected);
    EXPECT_EQ(profile.currency, funds - price);
}

TEST_F(UiDeploymentBoardTest, CancelOrChangedBalanceNeverCommitsTheOldOffer) {
    enterIntel();
    EXPECT_FALSE(click(665, 252).action);
    ASSERT_EQ(board.page(), Page::Purchase);
    EXPECT_FALSE(board.key(view(), Key::Back).action);
    EXPECT_EQ(board.page(), Page::Intelligence);
    EXPECT_FALSE(click(665, 252).action);
    ASSERT_EQ(board.page(), Page::Purchase);
    // Even an unsaved change where the player can still afford it must
    // invalidate the quote. Require a new gesture with the current balance.
    --profile.currency;
    refresh();
    EXPECT_FALSE(board.key(view(), Key::Accept).action);
    ASSERT_EQ(board.page(), Page::Intelligence);
    EXPECT_FALSE(click(665, 252).action);
    ASSERT_EQ(board.page(), Page::Purchase);
    profile.currency = 0;
    ++profile.revision;
    refresh();
    const auto rejected = board.key(view(), Key::Accept);
    EXPECT_FALSE(rejected.action);
    EXPECT_FALSE(rejected.feedback.empty());
    EXPECT_EQ(board.page(), Page::Intelligence);
    EXPECT_FALSE(click(665, 252).action);
    EXPECT_EQ(board.page(), Page::Intelligence);
    EXPECT_EQ(raid.intelligence[0].owned, 0U);
}

TEST_F(UiDeploymentBoardTest, PermanentPlansAreSeparateAndAlreadyKnownCannotBeBoughtTwice) {
    enterIntel();
    ASSERT_FALSE(raid.interiors.empty());
    EXPECT_FALSE(click(110, 615).action);
    ASSERT_EQ(board.page(), Page::Plans);
    EXPECT_FALSE(click(665, 252).action);
    ASSERT_EQ(board.page(), Page::Purchase);
    const auto order = board.key(view(), Key::Accept);
    ASSERT_TRUE(order.action);
    EXPECT_EQ(order.action->control, Control::InteriorAction);
    EXPECT_EQ(order.action->interiorId, raid.interiors.front().id);
    ASSERT_TRUE(executeRaidInteriorIntelligencePurchase(profile, content, {order.action->interiorId},
                                                        {profile.revision, "board-plan"})
                    .succeeded);
    refresh();
    EXPECT_TRUE(raid.interiors.front().known);
    EXPECT_FALSE(click(665, 252).action);
    EXPECT_EQ(board.page(), Page::Plans);
    EXPECT_FALSE(board.key(view(), Key::Back).action);
    EXPECT_EQ(board.page(), Page::Intelligence);
    for (const auto &row : raid.intelligence)
        EXPECT_FALSE(row.selected);
}

TEST_F(UiDeploymentBoardTest, RecheckKitIfInventoryChangedAndReselectIfMapChanged) {
    enterIntel();
    const auto drag = beginUiDeploymentKitDrag(kit, {420, 196});
    ASSERT_TRUE(drag);
    const auto move = dropUiDeploymentKitDrag(kit, *drag, {420, 432});
    ASSERT_TRUE(move);
    ASSERT_TRUE(executeInventory(profile, content, *move, {profile.revision, "board-change"}).succeeded);
    refresh();
    EXPECT_FALSE(board.key(view(), Key::Accept).action);
    EXPECT_EQ(board.page(), Page::Kit);
    ASSERT_FALSE(board.key(view(), Key::Accept).action);
    ASSERT_EQ(board.page(), Page::Intelligence);
    raid = projectUiDeployment(profile, content, language, MapDefinitionId{"map.raid.riverside"}, {},
                               std::nullopt, 0, ui);
    ASSERT_TRUE(raid.mapValid);
    EXPECT_FALSE(board.key(view(), Key::Accept).action);
    EXPECT_EQ(board.page(), Page::Map);
    EXPECT_EQ(ui.tab, UiDeploymentTab::Briefing);
}

TEST_F(UiDeploymentBoardTest, WarningRequiresHostLatchAndSeparateInput) {
    enterIntel();
    raid.requiresConfirmation = true;
    raid.squadReady = false;
    EXPECT_FALSE(board.key(view(), Key::Accept).action);
    raid.squadReady = true;
    const auto request = board.key(view(), Key::Accept);
    ASSERT_TRUE(request.action);
    EXPECT_EQ(request.action->control, Control::Deploy);
    EXPECT_FALSE(ui.confirmationKey);
    ui.confirmationKey = raid.contextKey;
    EXPECT_FALSE(board.key(view(), Key::Accept, true).action);
    const auto cancel = board.key(view(), Key::Back);
    EXPECT_TRUE(cancel.clearWarning);
    EXPECT_FALSE(cancel.action);
    EXPECT_FALSE(ui.confirmationKey);
    ASSERT_EQ(board.page(), Page::Intelligence);
    ui.confirmationKey = raid.contextKey;
    (void)board.pointer(view(), {Event::Move, {0, 0}});
    EXPECT_EQ(board.page(), Page::Warning);
    const auto confirmed = board.key(view(), Key::Accept);
    ASSERT_TRUE(confirmed.action);
    EXPECT_EQ(confirmed.action->control, Control::Deploy);
    EXPECT_EQ(confirmed.action->mapId, raid.selectedMapId);
}

TEST_F(UiDeploymentBoardTest, FocusBackAndExclusiveOverlaysDoNotLeakPresses) {
    EXPECT_FALSE(board.key(view(), Key::Travel).action);
    EXPECT_EQ(board.page(), Page::Travel);
    EXPECT_FALSE(board.key(view(), Key::Back).action);
    EXPECT_EQ(board.page(), Page::Map);
    (void)board.pointer(view(), {Event::Down, {1100, 614}});
    ui.squadOpen = true;
    EXPECT_FALSE(board.key(view(), Key::Accept).action);
    ui.squadOpen = false;
    EXPECT_FALSE(board.pointer(view(), {Event::Up, {1100, 614}}).action);
    EXPECT_EQ(board.page(), Page::Map);
    ui.confirmAfterInventorySave = true;
    EXPECT_FALSE(click(1100, 614).action);
    EXPECT_EQ(board.page(), Page::Map);
    ui.confirmAfterInventorySave = false;
    EXPECT_FALSE(board.key(view(), Key::FocusPrevious).action);
    EXPECT_FALSE(board.key(view(), Key::Accept).action);
    EXPECT_EQ(board.page(), Page::Kit);
    EXPECT_FALSE(board.key(view(), Key::Back).action);
    const auto close = board.key(view(), Key::Back);
    ASSERT_TRUE(close.action);
    EXPECT_EQ(close.action->control, Control::Close);
}
} // namespace
