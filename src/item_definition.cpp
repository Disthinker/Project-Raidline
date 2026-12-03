#include "item_definition.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>

#include "content_registry.h"

namespace
{
    constexpr std::size_t toIndex(
        ItemId id) noexcept
    {
        return static_cast<std::size_t>(id);
    }

    const std::array<ItemDefinitionId, itemCount()> &
    legacyDefinitionIds()
    {
        static const std::array<ItemDefinitionId, itemCount()> ids{
            ItemDefinitionId{"item.loot.cola_basic"},
            ItemDefinitionId{"item.medical.medkit_basic"},
            ItemDefinitionId{"item.weapon.g17"},
            ItemDefinitionId{"item.weapon.mp5"},
            ItemDefinitionId{"item.ammunition.9mm_basic"}};
        return ids;
    }

    constexpr std::array<std::string_view, itemCount()>
        kLegacyNames{
            "cola",
            "medkit",
            "pistol",
            "rifle",
            "ammo_9mm"};
}

WeaponHandlingParameters deriveWeaponHandling(
    const WeaponUseDefinition &definition) noexcept
{
    const auto attribute = [](std::uint32_t value)
    {
        return static_cast<float>(std::min(value, 100U));
    };
    const float recoilControl = attribute(definition.recoilControl);
    const float stability = attribute(definition.stability);
    const float handling = attribute(definition.handlingSpeed);
    const float ergonomics = attribute(definition.ergonomics);
    const float accuracy = attribute(definition.accuracy);

    const float minimumSpread = 1.60F - 0.014F * accuracy;
    const float maximumSpread = 12.0F - 0.09F * stability;
    const float switchDuration = 0.95F - 0.007F * handling;
    const float spreadPerShot = 1.80F - 0.012F * stability;
    // Direct mouse aiming must remain responsive, so weapon weight is
    // communicated through a readable spread response instead of cursor lag.
    // Stability still reduces the response, but even a stable weapon opens
    // visibly during a fast flick.
    const float reticleMotionSpread = 24.0F - 0.08F * stability;

    return WeaponHandlingParameters{
        switchDuration,
        std::clamp(switchDuration * 0.30F, 0.12F, 0.25F),
        5000.0F,
        3000.0F + 60.0F * ergonomics,
        720.0F - 5.8F * recoilControl,
        1000.0F + 24.0F * ergonomics,
        0.55F,
        0.060F,
        minimumSpread,
        std::max(minimumSpread, maximumSpread),
        spreadPerShot,
        0.16F,
        3.0F + 0.15F * handling,
        0.50F - 0.0035F * ergonomics,
        0.65F,
        0.55F,
        0.70F,
        0.75F,
        0.95F,
        reticleMotionSpread,
        0.04F,
        0.10F,
        30.0F,
        0.85F,
        0.095F};
}

bool isWeaponEquipmentSlot(EquipmentSlotKind slot) noexcept
{
    return slot == EquipmentSlotKind::PrimaryWeapon ||
           slot == EquipmentSlotKind::SecondaryWeapon ||
           slot == EquipmentSlotKind::Sidearm;
}

bool itemCanEquipInSlot(
    const ItemDefinition &definition,
    EquipmentSlotKind slot) noexcept
{
    if (definition.equipmentSlot == slot)
    {
        return true;
    }
    return std::find(
               definition.compatibleEquipmentSlots.begin(),
               definition.compatibleEquipmentSlots.end(),
               slot) != definition.compatibleEquipmentSlots.end();
}

std::vector<EquipmentSlotKind> itemEquipmentSlots(
    const ItemDefinition &definition)
{
    std::vector<EquipmentSlotKind> result =
        definition.compatibleEquipmentSlots;
    if (definition.equipmentSlot.has_value() &&
        std::find(result.begin(), result.end(), *definition.equipmentSlot) ==
            result.end())
    {
        result.insert(result.begin(), *definition.equipmentSlot);
    }
    return result;
}

const ItemDefinitionCatalog &
itemDefinitions()
{
    static const ItemDefinitionCatalog catalog{
        itemDefinition(ItemId::Cola),
        itemDefinition(ItemId::Medkit),
        itemDefinition(ItemId::Pistol),
        itemDefinition(ItemId::Rifle),
        itemDefinition(ItemId::Ammo9mm)};
    return catalog;
}

const ItemDefinition &
itemDefinition(ItemId id)
{
    return publishedContentRegistry().item(
        legacyItemDefinitionId(id));
}

const ItemDefinitionId &
legacyItemDefinitionId(ItemId id)
{
    const std::size_t index = toIndex(id);
    const auto &ids = legacyDefinitionIds();

    if (index >= ids.size())
    {
        throw std::out_of_range{
            "ItemId does not refer to a valid content definition"};
    }

    return ids[index];
}

std::optional<ItemId>
legacyItemId(
    const ItemDefinitionId &id) noexcept
{
    const auto &ids = legacyDefinitionIds();
    for (std::size_t index = 0; index < ids.size(); ++index)
    {
        if (ids[index] == id)
        {
            return static_cast<ItemId>(index);
        }
    }

    return std::nullopt;
}

std::optional<ItemId>
legacyItemId(
    std::string_view legacyName) noexcept
{
    for (
        std::size_t index = 0;
        index < kLegacyNames.size();
        ++index)
    {
        if (kLegacyNames[index] == legacyName)
        {
            return static_cast<ItemId>(index);
        }
    }

    return std::nullopt;
}

std::string_view legacyItemName(ItemId id)
{
    const std::size_t index = toIndex(id);
    if (index >= kLegacyNames.size())
    {
        throw std::out_of_range{
            "ItemId does not have a legacy content name"};
    }

    return kLegacyNames[index];
}

bool isValidItemOrientation(
    ItemOrientation orientation) noexcept
{
    switch (orientation)
    {
    case ItemOrientation::Degrees0:
    case ItemOrientation::Degrees90:
    case ItemOrientation::Degrees180:
    case ItemOrientation::Degrees270:
        return true;
    }

    return false;
}

ItemOrientation rotatedClockwise(
    ItemOrientation orientation) noexcept
{
    switch (orientation)
    {
    case ItemOrientation::Degrees0:
        return ItemOrientation::Degrees90;
    case ItemOrientation::Degrees90:
        return ItemOrientation::Degrees180;
    case ItemOrientation::Degrees180:
        return ItemOrientation::Degrees270;
    case ItemOrientation::Degrees270:
        return ItemOrientation::Degrees0;
    }

    return ItemOrientation::Degrees0;
}

bool canUseItemOrientation(
    const ItemDefinition &definition,
    ItemOrientation orientation) noexcept
{
    if (!isValidItemOrientation(orientation))
    {
        return false;
    }

    return orientation == ItemOrientation::Degrees0 ||
           definition.canRotate;
}

InventoryFootprint inventoryFootprint(
    const ItemDefinition &definition,
    ItemOrientation orientation) noexcept
{
    if (!canUseItemOrientation(definition, orientation))
    {
        return InventoryFootprint{};
    }

    if (orientation == ItemOrientation::Degrees90 ||
        orientation == ItemOrientation::Degrees270)
    {
        return InventoryFootprint{
            definition.inventoryHeightCells,
            definition.inventoryWidthCells};
    }

    return InventoryFootprint{
        definition.inventoryWidthCells,
        definition.inventoryHeightCells};
}

Vec2 orientedSize(
    Vec2 baseSize,
    ItemOrientation orientation) noexcept
{
    if (orientation == ItemOrientation::Degrees90 ||
        orientation == ItemOrientation::Degrees270)
    {
        return Vec2{baseSize.y, baseSize.x};
    }

    return baseSize;
}

const WeaponMountRule *WeaponComponentDefinition::mountFor(const ItemDefinitionId &weapon) const noexcept
{
    for (const auto &mount : mounts)
        if (mount.weapon == weapon) return &mount;
    return nullptr;
}

std::optional<WeaponComponentSlot> weaponComponentSlotFor(
    const WeaponComponentDefinition &part, const ItemDefinitionId &weapon) noexcept
{
    if (part.unassigned) return std::nullopt;
    if (part.mounts.empty() && part.weaponDefinitionId == weapon) return part.slot;
    const auto *mount = part.mountFor(weapon);
    if (mount) return mount->slot;
    return std::nullopt;
}

std::optional<WeaponComponentSlot> weaponComponentSlotFor(const ItemDefinition &item, const ItemDefinitionId &weapon) noexcept
{
    return item.weaponComponent ? weaponComponentSlotFor(*item.weaponComponent, weapon) : std::nullopt;
}
std::string_view weaponComponentSlotKey(WeaponComponentSlot slot) noexcept
{
    constexpr std::array<std::string_view, static_cast<std::size_t>(WeaponComponentSlot::Count)> keys{
        "barrel", "handguard", "grip", "light", "muzzle", "optic", "stock",
        "magazine", "rear_grip", "special", "tactical", "aux_light", "laser"};
    const auto index = static_cast<std::size_t>(slot);
    return index < keys.size() ? keys[index] : std::string_view{};
}
