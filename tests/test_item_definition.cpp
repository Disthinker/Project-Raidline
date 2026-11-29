#include <gtest/gtest.h>

#include <filesystem>
#include <stdexcept>
#include <string_view>

#include "content_registry.h"
#include "item_definition.h"

namespace
{
    void expectSize(
        const Vec2 &actual,
        float expectedWidth,
        float expectedHeight)
    {
        EXPECT_FLOAT_EQ(actual.x, expectedWidth);
        EXPECT_FLOAT_EQ(actual.y, expectedHeight);
    }
}

TEST(
    ItemDefinitionTest,
    CatalogContainsFiveDefinitions)
{
    EXPECT_EQ(itemCount(), 5u);
    EXPECT_EQ(itemDefinitions().size(), 5u);
}

TEST(ItemDefinitionTest, ExistingItemsRemainNonStackable)
{
    EXPECT_EQ(itemDefinition(ItemId::Cola).maxStackSize, 1U);
    EXPECT_EQ(itemDefinition(ItemId::Medkit).maxStackSize, 1U);
    EXPECT_EQ(itemDefinition(ItemId::Pistol).maxStackSize, 1U);
    EXPECT_EQ(itemDefinition(ItemId::Rifle).maxStackSize, 1U);
}

TEST(ItemDefinitionTest, NineMillimeterAmmoIsAStackablePublishedItem)
{
    const ItemDefinition &ammo =
        itemDefinition(ItemId::Ammo9mm);

    EXPECT_EQ(ammo.id, ItemId::Ammo9mm);
    EXPECT_EQ(ammo.category, ItemCategory::Ammunition);
    EXPECT_EQ(ammo.inventoryWidthCells, 1);
    EXPECT_EQ(ammo.inventoryHeightCells, 1);
    EXPECT_FALSE(ammo.canRotate);
    EXPECT_EQ(ammo.maxStackSize, 60U);
    EXPECT_TRUE(ammo.visualAssetsPublished);
    EXPECT_EQ(
        ammo.inventoryTexturePath,
        std::string_view{
            "items/inventory/"
            "item_ammo_9mm_basic_v1_64x64.png"});
    EXPECT_EQ(
        ammo.worldTexturePath,
        std::string_view{
            "items/world/"
            "item_ammo_9mm_basic_v1_32x32.png"});
}

TEST(
    ItemDefinitionTest,
    ColaMatchesDefinitionContract)
{
    const ItemDefinition &definition =
        itemDefinition(ItemId::Cola);

    EXPECT_EQ(definition.id, ItemId::Cola);
    EXPECT_EQ(
        definition.displayName,
        std::string_view{"Cola"});
    EXPECT_EQ(
        definition.category,
        ItemCategory::Consumable);

    EXPECT_EQ(definition.inventoryWidthCells, 1);
    EXPECT_EQ(definition.inventoryHeightCells, 1);

    expectSize(
        definition.worldRenderSize,
        32.0f,
        32.0f);

    expectSize(
        definition.pickupSize,
        48.0f,
        48.0f);

    EXPECT_EQ(
        definition.worldTexturePath,
        std::string_view{
            "items/world/"
            "item_cola_basic_v1_32x32.png"});
}

TEST(
    ItemDefinitionTest,
    MedkitMatchesDefinitionContract)
{
    const ItemDefinition &definition =
        itemDefinition(ItemId::Medkit);

    EXPECT_EQ(definition.id, ItemId::Medkit);
    EXPECT_EQ(
        definition.displayName,
        std::string_view{"Medical Kit"});
    EXPECT_EQ(
        definition.category,
        ItemCategory::Medical);

    EXPECT_EQ(definition.inventoryWidthCells, 2);
    EXPECT_EQ(definition.inventoryHeightCells, 2);

    expectSize(
        definition.worldRenderSize,
        64.0f,
        64.0f);

    expectSize(
        definition.pickupSize,
        72.0f,
        72.0f);
}

TEST(
    ItemDefinitionTest,
    PistolMatchesDefinitionContract)
{
    const ItemDefinition &definition =
        itemDefinition(ItemId::Pistol);

    EXPECT_EQ(definition.id, ItemId::Pistol);
    EXPECT_EQ(
        definition.category,
        ItemCategory::Weapon);

    EXPECT_EQ(definition.inventoryWidthCells, 2);
    EXPECT_EQ(definition.inventoryHeightCells, 1);

    expectSize(
        definition.worldRenderSize,
        64.0f,
        32.0f);

    expectSize(
        definition.pickupSize,
        72.0f,
        48.0f);
}

TEST(
    ItemDefinitionTest,
    RifleUsesManifestGridAndWorldSize)
{
    const ItemDefinition &definition =
        itemDefinition(ItemId::Rifle);

    EXPECT_EQ(definition.id, ItemId::Rifle);
    EXPECT_EQ(
        definition.category,
        ItemCategory::Weapon);

    EXPECT_EQ(definition.inventoryWidthCells, 4);
    EXPECT_EQ(definition.inventoryHeightCells, 2);

    expectSize(
        definition.worldRenderSize,
        128.0f,
        64.0f);

    expectSize(
        definition.pickupSize,
        136.0f,
        72.0f);
}

TEST(
    ItemDefinitionTest,
    EnumValuesMapToMatchingDefinitions)
{
    EXPECT_EQ(
        itemDefinition(ItemId::Cola).id,
        ItemId::Cola);

    EXPECT_EQ(
        itemDefinition(ItemId::Medkit).id,
        ItemId::Medkit);

    EXPECT_EQ(
        itemDefinition(ItemId::Pistol).id,
        ItemId::Pistol);

    EXPECT_EQ(
        itemDefinition(ItemId::Rifle).id,
        ItemId::Rifle);

    EXPECT_EQ(
        itemDefinition(ItemId::Ammo9mm).id,
        ItemId::Ammo9mm);
}

TEST(
    ItemDefinitionTest,
    InventoryAndWorldSizesAreIndependent)
{
    const ItemDefinition &rifle =
        itemDefinition(ItemId::Rifle);

    // 4×2 是逻辑格子占用；
    // 128×64 是世界渲染像素尺寸。
    EXPECT_EQ(rifle.inventoryWidthCells, 4);
    EXPECT_EQ(rifle.inventoryHeightCells, 2);

    EXPECT_FLOAT_EQ(
        rifle.worldRenderSize.x,
        128.0f);

    EXPECT_FLOAT_EQ(
        rifle.worldRenderSize.y,
        64.0f);
}

TEST(
    ItemDefinitionTest,
    RejectsCountSentinel)
{
    EXPECT_THROW(
        itemDefinition(ItemId::Count),
        std::out_of_range);
}

TEST(
    ItemDefinitionTest,
    RejectsUnknownEnumValue)
{
    const ItemId invalidId =
        static_cast<ItemId>(999);

    EXPECT_THROW(
        itemDefinition(invalidId),
        std::out_of_range);
}

TEST(
    ItemDefinitionTest,
    DefinitionsProvideSeparateInventoryTextures)
{
    EXPECT_EQ(
        itemDefinition(ItemId::Cola)
            .inventoryTexturePath,
        std::string_view{
            "items/inventory/"
            "item_cola_basic_v1_64x64.png"});

    EXPECT_EQ(
        itemDefinition(ItemId::Medkit)
            .inventoryTexturePath,
        std::string_view{
            "items/inventory/"
            "item_medkit_basic_v1_128x128.png"});

    EXPECT_EQ(itemDefinition(ItemId::Pistol).inventoryTexturePath, "gunsmith/v1/inventory/g17.png");
    EXPECT_EQ(itemDefinition(ItemId::Rifle).inventoryTexturePath, "gunsmith/v1/inventory/mp5.png");

    const auto &content = publishedContentRegistry();
    const auto &oldPistol = content.item(ItemDefinitionId{"item.weapon.pistol_basic"});
    const auto &oldRifle = content.item(ItemDefinitionId{"item.weapon.rifle_basic"});
    EXPECT_EQ(oldPistol.inventoryTexturePath, "items/inventory/item_pistol_basic_v1_128x64.png");
    EXPECT_EQ(oldRifle.inventoryTexturePath, "items/inventory/item_rifle_basic_v1_256x128.png");
    EXPECT_EQ(oldPistol.worldTexturePath, "items/world/item_pistol_basic_v1_64x32.png");
    EXPECT_EQ(oldRifle.worldTexturePath, "items/world/item_rifle_basic_v1_128x64.png");
}

TEST(
    ItemDefinitionTest,
    InventoryAndWorldTexturePathsAreIndependent)
{
    const ItemDefinition &rifle =
        itemDefinition(ItemId::Rifle);

    EXPECT_NE(
        rifle.inventoryTexturePath,
        rifle.worldTexturePath);

    const auto assetRoot = std::filesystem::path{__FILE__}.parent_path().parent_path() / "assets";
    std::size_t count{};
    for (const auto &definition : publishedContentRegistry().items()) {
        if (!definition.inventoryTexturePath.starts_with("gunsmith/v1/")) continue;
        SCOPED_TRACE(definition.definitionId.value());
        ++count;
        EXPECT_NE(definition.inventoryTexturePath, definition.worldTexturePath);
        EXPECT_TRUE(definition.worldTexturePath.starts_with("gunsmith/v1/"));
        EXPECT_TRUE(std::filesystem::is_regular_file(assetRoot / definition.inventoryTexturePath));
        EXPECT_TRUE(std::filesystem::is_regular_file(assetRoot / definition.worldTexturePath));
    }
    EXPECT_EQ(count, 23U);
}

TEST(ItemDefinitionTest, RectangularWeaponsSupportFourWayRotation)
{
    const ItemDefinition &rifle =
        itemDefinition(ItemId::Rifle);

    EXPECT_TRUE(rifle.canRotate);
    EXPECT_EQ(
        inventoryFootprint(rifle, ItemOrientation::Degrees0),
        (InventoryFootprint{4, 2}));
    EXPECT_EQ(
        inventoryFootprint(rifle, ItemOrientation::Degrees90),
        (InventoryFootprint{2, 4}));
    EXPECT_EQ(
        inventoryFootprint(rifle, ItemOrientation::Degrees180),
        (InventoryFootprint{4, 2}));
    EXPECT_EQ(
        inventoryFootprint(rifle, ItemOrientation::Degrees270),
        (InventoryFootprint{2, 4}));
}

TEST(ItemDefinitionTest, SquareItemsRejectNonDefaultOrientation)
{
    const ItemDefinition &medkit =
        itemDefinition(ItemId::Medkit);

    EXPECT_FALSE(medkit.canRotate);
    EXPECT_TRUE(canUseItemOrientation(
        medkit,
        ItemOrientation::Degrees0));
    EXPECT_FALSE(canUseItemOrientation(
        medkit,
        ItemOrientation::Degrees90));
}

TEST(ItemDefinitionTest, ClockwiseOrientationCyclesBackToZero)
{
    ItemOrientation orientation = ItemOrientation::Degrees0;

    orientation = rotatedClockwise(orientation);
    EXPECT_EQ(orientation, ItemOrientation::Degrees90);
    orientation = rotatedClockwise(orientation);
    EXPECT_EQ(orientation, ItemOrientation::Degrees180);
    orientation = rotatedClockwise(orientation);
    EXPECT_EQ(orientation, ItemOrientation::Degrees270);
    orientation = rotatedClockwise(orientation);
    EXPECT_EQ(orientation, ItemOrientation::Degrees0);
}

TEST(ItemDefinitionTest, FiveWeaponAttributesHaveDistinctHandlingEffects)
{
    WeaponUseDefinition baseline{
        false, 0.20F, 50U, 50U, 50U, 50U, 50U, 4,
        400.0F, 700.0F, 6000.0F};

    WeaponUseDefinition improved = baseline;
    improved.recoilControl = 90U;
    improved.stability = 90U;
    improved.handlingSpeed = 90U;
    improved.ergonomics = 90U;
    improved.accuracy = 90U;

    const WeaponHandlingParameters base = deriveWeaponHandling(baseline);
    const WeaponHandlingParameters better = deriveWeaponHandling(improved);
    EXPECT_LT(better.recoilInitialSpeed, base.recoilInitialSpeed);
    EXPECT_LT(better.maximumSpreadDegrees, base.maximumSpreadDegrees);
    EXPECT_LT(better.switchDurationSeconds, base.switchDurationSeconds);
    EXPECT_GT(
        better.spreadRecoveryDegreesPerSecond,
        base.spreadRecoveryDegreesPerSecond);
    EXPECT_LT(
        better.aimDownSightsDurationSeconds,
        base.aimDownSightsDurationSeconds);
    EXPECT_GT(
        better.reticleControlAcceleration,
        base.reticleControlAcceleration);
    EXPECT_GT(
        better.recoilDeceleration,
        base.recoilDeceleration);
    EXPECT_LT(better.minimumSpreadDegrees, base.minimumSpreadDegrees);
    EXPECT_FLOAT_EQ(base.maximumReticleSpeed, 5000.0F);
    EXPECT_FLOAT_EQ(better.maximumReticleSpeed, 5000.0F);
    EXPECT_LT(better.spreadPerShotDegrees, base.spreadPerShotDegrees);
    EXPECT_LT(
        better.reticleMotionSpreadDegreesPerSecond,
        base.reticleMotionSpreadDegreesPerSecond);
    EXPECT_GE(better.reticleMotionSpreadDegreesPerSecond, 14.0F);
    EXPECT_FLOAT_EQ(base.spreadRecoveryDegreesPerSecond, 10.5F);
    EXPECT_FLOAT_EQ(base.reticleMotionSpreadDegreesPerSecond, 20.0F);
    EXPECT_FLOAT_EQ(base.movingSpreadFraction, 0.75F);
    EXPECT_FLOAT_EQ(better.movingSpreadFraction, 0.75F);
    EXPECT_FLOAT_EQ(base.sprintingSpreadFraction, 0.95F);
    EXPECT_FLOAT_EQ(better.sprintingSpreadFraction, 0.95F);
    EXPECT_FLOAT_EQ(better.nearDistanceSpreadScale, base.nearDistanceSpreadScale);
    EXPECT_FLOAT_EQ(base.distanceBloomAtEffectiveRange, 0.10F);
    EXPECT_FLOAT_EQ(base.recoilLateralRatio, 0.55F);
    EXPECT_FLOAT_EQ(base.recoilBendDurationSeconds, 0.060F);
    EXPECT_FLOAT_EQ(base.weakTracerLength, 30.0F);
    EXPECT_FLOAT_EQ(base.weakTracerOpacity, 0.85F);
    EXPECT_FLOAT_EQ(base.weakTracerLifetimeSeconds, 0.095F);
}
