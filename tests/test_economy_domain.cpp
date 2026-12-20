#include <gtest/gtest.h>

#include <algorithm>
#include <limits>
#include <map>
#include <stdexcept>
#include <vector>

#include "alpha_content_ids.h"
#include "base_construction_domain.h"
#include "base_service_domain.h"
#include "economy_domain.h"
#include "home_founding_domain.h"
#include "weapon_ammo_domain.h"

namespace
{
AssetInstanceId firstAsset(
    const ProfileState &profile,
    const ItemDefinitionId &definitionId)
{
    for (const auto &[id, asset] : profile.assets.records())
    {
        if (asset.definitionId == definitionId)
        {
            return id;
        }
    }
    return 0;
}

AssetInstanceId addSalvageTestAsset(ProfileState &profile, const ItemDefinitionId &id, std::uint32_t quantity = 1)
{
    const auto &content = publishedContentRegistry();
    const auto &definition = content.item(id);
    const auto origin = findFirstProfileFit(profile, content, ProfileContainerId::stash(), definition, ItemOrientation::Degrees0);
    if (!origin)
        throw std::logic_error("weapon salvage fixture has no storage space");
    return profile.assets.create(definition, StoredAssetLocation{ProfileContainerId::stash(), *origin}, quantity);
}
}

TEST(EconomyDomainTest, SalvageConsumesOnlyTheSelectedGunAndCreditsOneMaterialOnce)
{
    const auto &content = publishedContentRegistry();
    auto profile = makeNewAlphaProfile("salvage-selection", content);
    const auto firstGun = addSalvageTestAsset(profile, alpha_content::rifle);
    const auto chosenGun = addSalvageTestAsset(profile, alpha_content::rifle);
    const auto originalPart = addSalvageTestAsset(profile, kWeaponSalvageMaterialId);
    const auto originalCell = std::get<StoredAssetLocation>(profile.assets.find(originalPart)->location);
    const auto before = profileStateFingerprint(profile);
    const auto plan = queryWeaponSalvage(profile, content, chosenGun);
    ASSERT_TRUE(plan.canCommit) << plan.message;
    ASSERT_TRUE(plan.outputPosition);
    EXPECT_EQ(profileStateFingerprint(profile), before);
    const auto highWater = profile.assets.nextAssetId();
    const auto currency = profile.currency;
    const CommandContext context{profile.revision, "salvage-once"};
    auto result = executeEconomy(profile, content, SalvageWeaponCommand{chosenGun}, context);
    ASSERT_TRUE(result.succeeded) << result.message;
    EXPECT_FALSE(result.alreadyCommitted);
    EXPECT_EQ(result.currencyDelta, 0);
    EXPECT_EQ(profile.currency, currency);
    EXPECT_NE(profile.assets.find(firstGun), nullptr);
    EXPECT_EQ(profile.assets.find(chosenGun), nullptr);
    ASSERT_NE(profile.assets.find(highWater), nullptr);
    EXPECT_EQ(profile.assets.find(highWater)->definitionId, kWeaponSalvageMaterialId);
    EXPECT_EQ(profile.assets.find(highWater)->quantity, 1U);
    ASSERT_NE(profile.assets.find(originalPart), nullptr);
    EXPECT_EQ(profile.assets.find(originalPart)->quantity, 1U);
    EXPECT_EQ(std::get<StoredAssetLocation>(profile.assets.find(originalPart)->location), originalCell);
    EXPECT_NE(std::get<StoredAssetLocation>(profile.assets.find(highWater)->location), originalCell);
    EXPECT_EQ(profile.assets.nextAssetId(), highWater + 1U);
    const auto after = profileStateFingerprint(profile);
    EXPECT_TRUE(executeEconomy(profile, content, SalvageWeaponCommand{chosenGun}, context).alreadyCommitted);
    EXPECT_FALSE(executeEconomy(profile, content, SalvageWeaponCommand{chosenGun}, {profile.revision, "different-click"}).succeeded);
    EXPECT_EQ(profileStateFingerprint(profile), after);
    for (const auto &gun : content.items())
        if (gun.weaponUse && gun.marketBuyPrice)
            EXPECT_LT(content.item(kWeaponSalvageMaterialId).marketRecyclePrice * kWeaponSalvageMaterialQuantity, gun.marketBuyPrice);
}

TEST(EconomyDomainTest, SalvageRejectsUnsafeGunsAndUnavailableActivitiesWithoutMutation)
{
    const auto &content = publishedContentRegistry();
    auto base = makeNewAlphaProfile("salvage-rejections", content);
    const auto gun = addSalvageTestAsset(base, alpha_content::rifle);
    const auto expectRejected = [&](auto change) {
        auto profile = base;
        change(profile);
        const auto before = profileStateFingerprint(profile);
        const auto plan = queryWeaponSalvage(profile, content, gun);
        EXPECT_FALSE(plan.canCommit);
        auto receipt = executeEconomy(profile, content, SalvageWeaponCommand{gun}, {profile.revision, "rejected-salvage"});
        EXPECT_FALSE(receipt.succeeded);
        EXPECT_EQ(receipt.error, plan.error);
        EXPECT_EQ(profileStateFingerprint(profile), before);
    };
    expectRejected([&](auto &p) { p.assets.findMutable(gun)->chamberedRound = MagazineRoundRecord{alpha_content::ammunition}; });
    expectRejected([&](auto &p) { p.assets.findMutable(gun)->location = EquippedAssetLocation{EquipmentSlotKind::PrimaryWeapon}; });
    expectRejected([&](auto &p) { p.assets.findMutable(gun)->location = LostRaidAssetLocation{"lost-loadout"}; });
    expectRejected([&](auto &p) { p.assets.findMutable(gun)->location = BaseServiceAssetLocation{1U}; });
    expectRejected([&](auto &p) { p.assets.findMutable(gun)->reliefBatchId = "aid-batch"; });
    expectRejected([&](auto &p) {
        static_cast<void>(p.assets.create(content.item(alpha_content::magazine), InstalledMagazineLocation{gun}, 1));
    });
    expectRejected([&](auto &p) {
        static_cast<void>(p.assets.create(content.item(ItemDefinitionId{"item.component.rail_handguard"}),
            InstalledWeaponComponentLocation{gun}, 1));
    });
    expectRejected([&](auto &p) { p.baseReloadRecovery.emplace().weaponAssetId = gun; });
    expectRejected([](auto &p) { p.baseConstruction.facilities[baseFacilityDefinitionId(BaseFacilityUpgradeTarget::Workshop)] =
        BaseConstructionState::FacilityPlacement::Reserve; });
    expectRejected([](auto &p) { p.activeBaseDefense.emplace(); });
    expectRejected([](auto &p) { p.homePerimeter.activeOuting.emplace(); });
    expectRejected([](auto &p) { p.pendingRaid.emplace(); });
    EXPECT_FALSE(queryWeaponSalvage(base, content, firstAsset(base, alpha_content::magazine)).canCommit);
}

TEST(EconomyDomainTest, FullStashKeepsGunAndOneVerticalOpeningAllowsRotatedMaterial)
{
    const auto &content = publishedContentRegistry();
    auto profile = makeNewAlphaProfile("salvage-capacity", content);
    const auto gun = addSalvageTestAsset(profile, alpha_content::rifle);
    const auto &parts = content.item(kWeaponSalvageMaterialId);
    for (const auto &[id, record] : profile.assets.records())
        if (record.definitionId == kWeaponSalvageMaterialId)
            profile.assets.findMutable(id)->quantity = parts.maxStackSize;
    const auto &filler = content.item(alpha_content::ammunition);
    const auto stash = ProfileContainerId::stash();
    const auto size = profileContainerSize(profile, content, stash);
    std::map<std::pair<int, int>, AssetInstanceId> fillerIds;
    for (int y{}; y < size.height; ++y)
        for (int x{}; x < size.width; ++x)
            if (profilePlacementFits(profile, content, stash, {x, y}, filler, ItemOrientation::Degrees0))
            {
                fillerIds[{x,y}] = profile.assets.create(filler, StoredAssetLocation{stash, {x,y}}, 1);
            }
    ASSERT_FALSE(fillerIds.empty());
    const auto before = profileStateFingerprint(profile);
    const CommandContext context{profile.revision, "salvage-with-space"};
    EXPECT_EQ(executeEconomy(profile, content, SalvageWeaponCommand{gun}, context).error, DomainErrorCode::Capacity);
    EXPECT_EQ(profileStateFingerprint(profile), before);
    const auto top = std::find_if(fillerIds.begin(), fillerIds.end(), [&](const auto &entry) {
        const auto [x,y] = entry.first;
        return y % 8 != 7 && fillerIds.contains({x, y + 1});
    });
    ASSERT_NE(top, fillerIds.end());
    const auto [x,y] = top->first;
    const GridPosition expected{x,y};
    ASSERT_TRUE(profile.assets.erase(top->second));
    EXPECT_FALSE(queryWeaponSalvage(profile, content, gun).canCommit);
    ASSERT_TRUE(profile.assets.erase(fillerIds.at({x, y + 1})));
    const auto plan = queryWeaponSalvage(profile, content, gun);
    ASSERT_TRUE(plan.canCommit) << plan.message;
    ASSERT_TRUE(plan.outputPosition);
    EXPECT_EQ(*plan.outputPosition, expected);
    EXPECT_EQ(plan.outputOrientation, ItemOrientation::Degrees90);
    const auto output = profile.assets.nextAssetId();
    const auto receipt = executeEconomy(profile, content, SalvageWeaponCommand{gun}, context);
    ASSERT_TRUE(receipt.succeeded) << receipt.message;
    ASSERT_NE(profile.assets.find(output), nullptr);
    EXPECT_EQ(profile.assets.find(output)->definitionId, kWeaponSalvageMaterialId);
    EXPECT_EQ(std::get<StoredAssetLocation>(profile.assets.find(output)->location).origin, expected);
    EXPECT_EQ(profile.assets.find(output)->orientation, ItemOrientation::Degrees90);
}

TEST(EconomyDomainTest, MerchantFillsPaidStacksThenSplitsOncePerPurchaseInEitherDestination)
{
    const auto &content = publishedContentRegistry();
    const auto &item = content.item(alpha_content::ammunition);
    for (bool stash : {true, false})
    {
        SCOPED_TRACE(stash ? "stash" : "backpack");
        auto p = makeNewAlphaProfile("merchant-bulk", content);
        p.assets = AssetRegistry{};
        const auto bag = p.assets.create(content.item(alpha_content::backpack), EquippedAssetLocation{EquipmentSlotKind::Backpack});
        const auto target = stash ? ProfileContainerId::stash() : ProfileContainerId::compartment(bag, 0);
        const auto aid = p.assets.create(item, StoredAssetLocation{target, {0, 0}}, 1, "relief");
        const auto paid = p.assets.create(item, StoredAssetLocation{target, {1, 0}}, item.maxStackSize - 2);
        const auto next = p.assets.nextAssetId();
        const auto before = profileStateFingerprint(p);
        const auto cash = p.currency;
        const MerchantTradeCommand buy{item.definitionId, 0, target, item.maxStackSize + 5, item.marketBuyPrice};
        EXPECT_EQ(queryMerchantLimit(p, content, buy).maximum, cash / item.marketBuyPrice);
        EXPECT_EQ(profileStateFingerprint(p), before);

        const CommandContext tx{p.revision, "bulk"};
        const auto receipt = executeEconomy(p, content, buy, tx);
        ASSERT_TRUE(receipt.succeeded) << receipt.message;
        EXPECT_EQ(p.revision, tx.expectedRevision + 1);
        EXPECT_EQ(p.currency, cash - buy.quantity * item.marketBuyPrice);
        ASSERT_NE(p.assets.find(aid), nullptr);
        ASSERT_NE(p.assets.find(paid), nullptr);
        EXPECT_EQ(p.assets.find(aid)->quantity, 1U);
        EXPECT_EQ(p.assets.find(paid)->quantity, item.maxStackSize);
        ASSERT_EQ(p.assets.nextAssetId(), next + 2);
        for (const auto id : {next, next + 1})
        {
            const auto *stack = p.assets.find(id);
            ASSERT_NE(stack, nullptr);
            EXPECT_EQ(stack->definitionId, item.definitionId);
            EXPECT_FALSE(stack->reliefBatchId);
            EXPECT_EQ(stack->quantity, id == next ? item.maxStackSize : 3U);
            EXPECT_EQ(std::get<StoredAssetLocation>(stack->location).container, target);
        }
        const auto after = profileStateFingerprint(p);
        EXPECT_TRUE(executeEconomy(p, content, buy, tx).alreadyCommitted);
        EXPECT_EQ(executeEconomy(p, content, buy, {tx.expectedRevision, "stale"}).error, DomainErrorCode::StaleRevision);
        EXPECT_EQ(profileStateFingerprint(p), after);

        const MerchantTradeCommand sell{item.definitionId, paid, target, 7, item.marketRecyclePrice};
        EXPECT_EQ(queryMerchantLimit(p, content, sell).maximum, item.maxStackSize);
        const auto sale = executeEconomy(p, content, sell, {p.revision, "partial"});
        ASSERT_TRUE(sale.succeeded) << sale.message;
        EXPECT_EQ(sale.currencyDelta, 7 * item.marketRecyclePrice);
        EXPECT_EQ(p.currency, cash - buy.quantity * item.marketBuyPrice + 7 * item.marketRecyclePrice);
        ASSERT_NE(p.assets.find(paid), nullptr);
        EXPECT_EQ(p.assets.find(paid)->quantity, item.maxStackSize - 7);
        EXPECT_EQ(p.assets.nextAssetId(), next + 2);
    }
}

TEST(EconomyDomainTest, MerchantRejectsOverCapacityWithoutPartiallyFillingOrFallingBackToStash)
{
    const auto &content = publishedContentRegistry();
    auto p = makeNewAlphaProfile("merchant-full", content);
    const auto &item = content.item(alpha_content::ammunition);
    const auto bag = firstAsset(p, alpha_content::backpack);
    ASSERT_NE(bag, 0U);
    p.assets.findMutable(bag)->location = EquippedAssetLocation{EquipmentSlotKind::Backpack};
    const auto target = ProfileContainerId::compartment(bag, 0);
    const auto size = profileContainerSize(p, content, target);
    for (int y = 0; y < size.height; ++y)
        for (int x = 0; x < size.width; ++x)
            static_cast<void>(p.assets.create(item, StoredAssetLocation{target, {x, y}},
                item.maxStackSize - (x == 0 && y == 0 ? 1U : 0U)));
    MerchantTradeCommand buy{item.definitionId, 0, target, 1, item.marketBuyPrice};
    ASSERT_EQ(queryMerchantLimit(p, content, buy).maximum, 1U);
    const auto before = profileStateFingerprint(p);
    const CommandContext tx{p.revision, "last-unit"};
    buy.quantity = 2;
    EXPECT_FALSE(executeEconomy(p, content, buy, tx).succeeded);
    EXPECT_EQ(profileStateFingerprint(p), before);
    buy.quantity = 1;
    ASSERT_TRUE(executeEconomy(p, content, buy, tx).succeeded);
    EXPECT_EQ(queryMerchantLimit(p, content, buy).maximum, 0U);
}

TEST(EconomyDomainTest, MerchantEnforcesDialogCapAndPartialWalletHeadroom)
{
    const auto &content = publishedContentRegistry();
    const auto &item = content.item(alpha_content::ammunition);
    auto p = makeNewAlphaProfile("merchant-limit", content);
    const auto stash = ProfileContainerId::stash();
    p.currency = 1200 * item.marketBuyPrice;
    const MerchantTradeCommand buy{item.definitionId, 0, stash, 1000, item.marketBuyPrice};
    ASSERT_EQ(queryMerchantLimit(p, content, buy).maximum, 999U);
    const auto before = profileStateFingerprint(p);
    EXPECT_FALSE(executeEconomy(p, content, buy, {p.revision, "too-many"}).succeeded);
    EXPECT_EQ(profileStateFingerprint(p), before);
    const auto id = firstAsset(p, item.definitionId);
    ASSERT_NE(id, 0U);
    ASSERT_GT(p.assets.find(id)->quantity, 2U);
    p.currency = std::numeric_limits<std::uint32_t>::max() - 2 * item.marketRecyclePrice;
    MerchantTradeCommand sale{item.definitionId, id, stash, 3, item.marketRecyclePrice};
    ASSERT_EQ(queryMerchantLimit(p, content, sale).maximum, 2U);
    EXPECT_FALSE(executeEconomy(p, content, sale, {p.revision, "no-room"}).succeeded);
    sale.quantity = 2;
    ASSERT_TRUE(executeEconomy(p, content, sale, {p.revision, "exact-room"}).succeeded);
    EXPECT_EQ(p.currency, std::numeric_limits<std::uint32_t>::max());
    EXPECT_EQ(queryMerchantLimit(p, content, sale).maximum, 0U);
}

TEST(EconomyDomainTest, MerchantValidatesPricesLocationOwnershipAndQuantity)
{
    const auto &content = publishedContentRegistry();
    const auto &item = content.item(alpha_content::ammunition);
    const auto stash = ProfileContainerId::stash();
    auto p = makeNewAlphaProfile("merchant-reject", content);
    const auto bag = firstAsset(p, alpha_content::backpack);
    ASSERT_NE(bag, 0U);
    const auto pocket = ProfileContainerId::compartment(bag, 0);
    const auto granted = p.assets.create(item, StoredAssetLocation{pocket, {0, 0}}, 2, "aid");
    const auto paid = firstAsset(p, item.definitionId);
    ASSERT_NE(paid, 0U);
    ASSERT_NE(paid, granted);
    ASSERT_TRUE(validateProfileState(p, content).valid);
    const auto reject = [&](MerchantTradeCommand cmd) {
        const auto before = profileStateFingerprint(p);
        SCOPED_TRACE(cmd.instanceId);
        const auto limit = queryMerchantLimit(p, content, cmd);
        EXPECT_EQ(limit.maximum, 0U);
        EXPECT_FALSE(limit.message.empty());
        EXPECT_FALSE(executeEconomy(p, content, cmd, {p.revision, "refused"}).succeeded);
        EXPECT_EQ(profileStateFingerprint(p), before);
    };
    reject({item.definitionId, 0, stash, 1, item.marketBuyPrice + 1});
    reject({item.definitionId, 0, pocket, 1, item.marketBuyPrice});
    reject({item.definitionId, paid, stash, 1, item.marketRecyclePrice + 1});
    reject({alpha_content::backpack, bag, stash, 1, content.item(alpha_content::backpack).marketRecyclePrice});
    p.assets.findMutable(bag)->location = EquippedAssetLocation{EquipmentSlotKind::Backpack};
    reject({item.definitionId, granted, pocket, 1, item.marketRecyclePrice});
    reject({item.definitionId, paid, pocket, 1, item.marketRecyclePrice});
    const auto before = profileStateFingerprint(p);
    const MerchantTradeCommand zero{item.definitionId, 0, stash, 0, item.marketBuyPrice};
    EXPECT_FALSE(executeEconomy(p, content, zero, {p.revision, "empty"}).succeeded);
    const MerchantTradeCommand excess{item.definitionId, paid, stash, p.assets.find(paid)->quantity + 1, item.marketRecyclePrice};
    EXPECT_FALSE(executeEconomy(p, content, excess, {p.revision, "oversell"}).succeeded);
    EXPECT_EQ(profileStateFingerprint(p), before);

}

TEST(EconomyDomainTest, FixedSupplyCreatesRealAssetsAndDebitsCurrency)
{
    ProfileState profile = makeNewAlphaProfile(
        "economy-test",
        publishedContentRegistry());
    const std::size_t beforeCount = profile.assets.records().size();

    const EconomyReceipt receipt = executeEconomy(
        profile,
        publishedContentRegistry(),
        PurchaseCommand{alpha_content::ammunition, 30},
        CommandContext{profile.revision, "buy-ammo"});

    ASSERT_TRUE(receipt.succeeded) << receipt.message;
    EXPECT_EQ(receipt.currencyDelta, -30);
    EXPECT_EQ(profile.currency, 170U);
    EXPECT_EQ(profile.assets.records().size(), beforeCount + 1U);
}

TEST(EconomyDomainTest, RejectedPurchasePreservesCurrencyAndHighWater)
{
    ProfileState profile = makeNewAlphaProfile(
        "economy-test",
        publishedContentRegistry());
    const std::uint64_t before = profileStateFingerprint(profile);

    const EconomyReceipt receipt = executeEconomy(
        profile,
        publishedContentRegistry(),
        PurchaseCommand{alpha_content::rifle, 1},
        CommandContext{profile.revision, "too-expensive"});

    EXPECT_FALSE(receipt.succeeded);
    EXPECT_EQ(profileStateFingerprint(profile), before);
}

TEST(EconomyDomainTest, RecyclingCreditsFixedLowPriceAndDestroysOneAsset)
{
    ProfileState profile = makeNewAlphaProfile(
        "economy-test",
        publishedContentRegistry());
    AssetInstanceId rifle{};
    for (const auto &[id, asset] : profile.assets.records())
    {
        if (asset.definitionId == alpha_content::rifle)
        {
            rifle = id;
            break;
        }
    }
    ASSERT_NE(rifle, 0U);

    const EconomyReceipt receipt = executeEconomy(
        profile,
        publishedContentRegistry(),
        RecycleCommand{rifle},
        CommandContext{profile.revision, "recycle-rifle"});

    ASSERT_TRUE(receipt.succeeded) << receipt.message;
    EXPECT_EQ(receipt.currencyDelta, 75);
    EXPECT_EQ(profile.currency, 275U);
    EXPECT_EQ(profile.assets.find(rifle), nullptr);
}

TEST(EconomyDomainTest, ReliefIsConditionalSingleBatchAndNotRecyclable)
{
    ProfileState profile = makeNewAlphaProfile(
        "economy-test",
        publishedContentRegistry());
    std::vector<AssetInstanceId> ids;
    for (const auto &[id, asset] : profile.assets.records())
    {
        static_cast<void>(asset);
        ids.push_back(id);
    }
    for (AssetInstanceId id : ids)
    {
        ASSERT_TRUE(profile.assets.erase(id));
    }
    profile.currency = 0;
    ASSERT_TRUE(isReliefEligible(profile, publishedContentRegistry()));

    const EconomyReceipt relief = executeEconomy(
        profile,
        publishedContentRegistry(),
        ClaimReliefCommand{"relief-batch-1"},
        CommandContext{profile.revision, "claim-relief"});
    ASSERT_TRUE(relief.succeeded) << relief.message;
    EXPECT_TRUE(hasMinimumRaidCapability(profile, publishedContentRegistry()));
    EXPECT_FALSE(isReliefEligible(profile, publishedContentRegistry()));

    const AssetInstanceId reliefAsset = profile.assets.records().begin()->first;
    const std::uint64_t before = profileStateFingerprint(profile);
    const EconomyReceipt recycle = executeEconomy(
        profile,
        publishedContentRegistry(),
        RecycleCommand{reliefAsset},
        CommandContext{profile.revision, "sell-relief"});
    EXPECT_FALSE(recycle.succeeded);
    EXPECT_EQ(profileStateFingerprint(profile), before);
}

TEST(EconomyDomainTest, StoredRoundsBlockBothSalesUntilActuallyEmpty)
{
    const auto &content = publishedContentRegistry();
    const auto stash = ProfileContainerId::stash();
    for (const bool relief : {false, true})
    {
        SCOPED_TRACE(relief ? "relief rounds in ordinary equipment" : "ordinary rounds");
        auto profile = makeNewAlphaProfile("resale-rounds", content);
        const auto gun = firstAsset(profile, alpha_content::rifle);
        const auto mag = firstAsset(profile, alpha_content::magazine);
        const auto loose = firstAsset(profile, alpha_content::ammunition);
        ASSERT_TRUE(gun && mag && loose);
        if (relief) profile.assets.findMutable(loose)->reliefBatchId = "aid-ammo";
        const auto original = std::get<StoredAssetLocation>(profile.assets.find(mag)->location);
        ASSERT_EQ(original.container, stash);
        const auto expectProtected = [&](AssetInstanceId id) {
            SCOPED_TRACE(id);
            const auto &item = content.item(profile.assets.find(id)->definitionId);
            ASSERT_GT(item.marketRecyclePrice, 0U);
            const MerchantTradeCommand sell{item.definitionId, id, stash, 1, item.marketRecyclePrice};
            const auto before = profileStateFingerprint(profile);
            EXPECT_FALSE(queryUnitResale(profile, content, id).succeeded);
            EXPECT_EQ(queryMerchantLimit(profile, content, sell).maximum, 0U);
            EXPECT_EQ(profileStateFingerprint(profile), before);
            for (const auto &command : {EconomyCommand{sell}, EconomyCommand{RecycleCommand{id}}})
            {
                // Independent snapshots keep the second route meaningful on the old implementation.
                auto candidate = profile;
                const auto receipt = executeEconomy(candidate, content, command, {candidate.revision, "reject"});
                EXPECT_FALSE(receipt.succeeded);
                EXPECT_EQ(receipt.error, DomainErrorCode::IllegalDestination);
                EXPECT_EQ(receipt.currencyDelta, 0);
                EXPECT_EQ(candidate.currency, profile.currency);
                EXPECT_EQ(candidate.revision, profile.revision);
                EXPECT_EQ(candidate.assets.nextAssetId(), profile.assets.nextAssetId());
                EXPECT_EQ(profileStateFingerprint(candidate), before);
            }
        };
        const auto sellOnce = [&](AssetInstanceId id) {
            const auto &item = content.item(profile.assets.find(id)->definitionId);
            const MerchantTradeCommand sell{item.definitionId, id, stash, 1, item.marketRecyclePrice};
            const auto funds = profile.currency;
            const CommandContext ctx{profile.revision, "sell-" + std::to_string(id)};
            ASSERT_EQ(queryMerchantLimit(profile, content, sell).maximum, 1U);
            ASSERT_TRUE(executeEconomy(profile, content, sell, ctx).succeeded);
            EXPECT_EQ(profile.assets.find(id), nullptr);
            EXPECT_TRUE(executeEconomy(profile, content, sell, ctx).alreadyCommitted);
            EXPECT_EQ(profile.currency, funds + item.marketRecyclePrice);
        };
        ASSERT_TRUE(executeWeaponAmmo(profile, content, LoadMagazineCommand{mag, loose, 30},
                                      {profile.revision, "fill"}).succeeded);
        ASSERT_EQ(magazineRoundCount(profile, mag), 30U);
        expectProtected(mag);
        ASSERT_TRUE(executeWeaponAmmo(profile, content, InstallMagazineAndChamberCommand{gun, mag},
                                      {profile.revision, "insert"}).succeeded);
        ASSERT_TRUE(executeWeaponAmmo(profile, content, UninstallMagazineCommand{gun, original},
                                      {profile.revision, "remove"}).succeeded);
        ASSERT_EQ(magazineRoundCount(profile, mag), 29U);
        ASSERT_TRUE(profile.assets.find(gun)->chamberedRound);
        EXPECT_EQ(profile.assets.find(gun)->chamberedRound->reliefBatchId.has_value(), relief);
        EXPECT_EQ(profile.assets.find(mag)->magazineRounds.front().reliefBatchId.has_value(), relief);
        expectProtected(gun);
        expectProtected(mag);
        EXPECT_FALSE(queryWeaponSalvage(profile, content, gun).canCommit);

        ASSERT_TRUE(executeWeaponAmmo(profile, content, UnloadMagazineCommand{mag, stash},
                                      {profile.revision, "unload"}).succeeded);
        ASSERT_EQ(magazineRoundCount(profile, mag), 0U);
        sellOnce(mag);
        const FireWeaponCommand last{gun, 9999U, 0U, EmptyChamberPolicy::RequireExplicitChamber};
        if (relief)
        {
            // A broken gun can be serviced without deleting the protected chambered round.
            profile.assets.findMutable(gun)->currentDurability = 0;
            profile.currency = 100000U;
            EXPECT_EQ(queryFireWeapon(profile, content, last).result, WeaponAmmoResult::Broken);
            expectProtected(gun);
            ASSERT_TRUE(executeGunsmithMaintenance(profile, content, {gun},
                                                   {profile.revision, "repair"}).succeeded);
            ASSERT_TRUE(profile.assets.find(gun)->chamberedRound);
            EXPECT_TRUE(profile.assets.find(gun)->chamberedRound->reliefBatchId);
        }
        ASSERT_EQ(queryFireWeapon(profile, content, last).result, WeaponAmmoResult::Fired);
        ASSERT_EQ(executeFireWeapon(profile, content, last, {profile.revision, "fire"}).result,
                  WeaponAmmoResult::Fired);
        ASSERT_FALSE(profile.assets.find(gun)->chamberedRound);
        sellOnce(gun);
        EXPECT_TRUE(validateProfileState(profile, content).valid);
    }
}

TEST(EconomyDomainTest, LoadedAndChamberedRoundsCountTowardRaidCapability)
{
    ProfileState profile = makeNewAlphaProfile(
        "economy-loaded-capability",
        publishedContentRegistry());
    const AssetInstanceId rifle = firstAsset(profile, alpha_content::rifle);
    const AssetInstanceId magazine = firstAsset(profile, alpha_content::magazine);
    const AssetInstanceId ammunition = firstAsset(profile, alpha_content::ammunition);
    ASSERT_NE(rifle, 0U);
    ASSERT_NE(magazine, 0U);
    ASSERT_NE(ammunition, 0U);

    ASSERT_TRUE(executeWeaponAmmo(
        profile,
        publishedContentRegistry(),
        LoadMagazineCommand{magazine, ammunition, 30},
        CommandContext{profile.revision, "load-capability-magazine"}).succeeded);
    ASSERT_TRUE(executeWeaponAmmo(
        profile,
        publishedContentRegistry(),
        InstallMagazineCommand{rifle, magazine},
        CommandContext{profile.revision, "install-capability-magazine"}).succeeded);
    ASSERT_TRUE(executeWeaponAmmo(
        profile,
        publishedContentRegistry(),
        FireWeaponCommand{rifle},
        CommandContext{profile.revision, "chamber-capability-round"}).succeeded);

    std::vector<AssetInstanceId> looseAmmunition;
    for (const auto &[id, asset] : profile.assets.records())
    {
        if (asset.definitionId == alpha_content::ammunition)
        {
            looseAmmunition.push_back(id);
        }
    }
    for (const AssetInstanceId id : looseAmmunition)
    {
        ASSERT_TRUE(profile.assets.erase(id));
    }

    EXPECT_EQ(magazineRoundCount(profile, magazine), 29U);
    ASSERT_TRUE(profile.assets.find(rifle)->chamberedRound.has_value());
    EXPECT_TRUE(hasMinimumRaidCapability(profile, publishedContentRegistry()));
    EXPECT_FALSE(isReliefEligible(profile, publishedContentRegistry()));
}
