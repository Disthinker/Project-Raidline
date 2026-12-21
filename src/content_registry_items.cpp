#include "content_registry_reader.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <utility>
#include <nlohmann/json.hpp>

using namespace content_json;

namespace
{
// These five published pairs were serialized before the native gun catalog.
// They remain optional secondary feeds. Never use one to validate a changed
// primary caliber or to admit a different gun, magazine or ammunition ID.
bool retainedMagazine(const ItemDefinition &weapon, const ItemDefinitionId &magazine)
{
    if (!weapon.compatibleAmmunitionDefinitionId ||
        weapon.compatibleMagazineDefinitionId == magazine) return false;
    const auto gun = weapon.definitionId.value();
    const auto ammo = weapon.compatibleAmmunitionDefinitionId->value();
    const auto mag = magazine.value();
    return (mag == "item.magazine.5_45x39_30" &&
            ((gun == "item.weapon.akm" && ammo == "item.ammunition.762x39_standard") ||
             (gun == "item.weapon.m4a1" && ammo == "item.ammunition.556_standard"))) ||
           (gun == "item.weapon.s12k" && ammo == "item.ammunition.12g_standard" &&
            mag == "item.magazine.9mm_30") ||
           (gun == "item.weapon.awm" && ammo == "item.ammunition.338_standard" &&
            mag == "item.magazine.7_62x51_20") ||
           (gun == "item.weapon.pkm" && ammo == "item.ammunition.762x54r_standard" &&
            mag == "item.magazine.7_62x51_100_box");
}

std::uint32_t requiredWeaponAttribute(
    const Json &parent,
    std::string_view field)
{
    if (!parent.contains(std::string{field}))
    {
        fail(std::string{field} + " is required");
    }
    const std::uint32_t value = optionalUint(parent, field);
    if (value > 100U)
    {
        fail(std::string{field} + " must be between 0 and 100");
    }
    return value;
}

ItemCategory parseItemCategory(
    std::string_view value)
{
    if (value == "consumable")
    {
        return ItemCategory::Consumable;
    }
    if (value == "medical")
    {
        return ItemCategory::Medical;
    }
    if (value == "weapon")
    {
        return ItemCategory::Weapon;
    }
    if (value == "ammunition")
    {
        return ItemCategory::Ammunition;
    }
    if (value == "magazine")
    {
        return ItemCategory::Magazine;
    }
    if (value == "container")
    {
        return ItemCategory::Container;
    }
    if (value == "protective_gear")
    {
        return ItemCategory::ProtectiveGear;
    }
    if (value == "maintenance")
    {
        return ItemCategory::Maintenance;
    }
    if (value == "weapon_component") return ItemCategory::WeaponComponent;
    if (value == "battery") return ItemCategory::Battery;
    if (value == "melee_weapon") return ItemCategory::MeleeWeapon;
    if (value == "throwable") return ItemCategory::Throwable;
    if (value == "loot")
    {
        return ItemCategory::Loot;
    }

    fail("item category is not supported: " +
         std::string{value});
}

AmmunitionTier parseAmmunitionTier(std::string_view value)
{
    if (value == "standard")
    {
        return AmmunitionTier::Standard;
    }
    if (value == "enhanced")
    {
        return AmmunitionTier::Enhanced;
    }
    fail("ammunition tier is not supported: " + std::string{value});
}

EquipmentSlotKind parseEquipmentSlotName(std::string_view value)
{
    if (value == "primary_weapon")
    {
        return EquipmentSlotKind::PrimaryWeapon;
    }
    if (value == "secondary_weapon")
    {
        return EquipmentSlotKind::SecondaryWeapon;
    }
    if (value == "sidearm")
    {
        return EquipmentSlotKind::Sidearm;
    }
    if (value == "chest_rig")
    {
        return EquipmentSlotKind::ChestRig;
    }
    if (value == "backpack")
    {
        return EquipmentSlotKind::Backpack;
    }
    if (value == "helmet")
    {
        return EquipmentSlotKind::Helmet;
    }
    if (value == "body_armor")
    {
        return EquipmentSlotKind::BodyArmor;
    }
    if (value == "quick_melee") return EquipmentSlotKind::QuickMelee;
    fail("equipment slot is not supported: " + std::string{value});
}

std::optional<EquipmentSlotKind> parseEquipmentSlot(
    const Json &item)
{
    const std::optional<std::string> value =
        optionalString(item, "equipment_slot");
    return value.has_value()
        ? std::optional<EquipmentSlotKind>{parseEquipmentSlotName(*value)}
        : std::nullopt;
}

std::vector<EquipmentSlotKind> parseEquipmentSlots(const Json &item)
{
    const auto found = item.find("equipment_slots");
    if (found == item.end())
    {
        return {};
    }
    if (!found->is_array())
    {
        fail("equipment_slots must be an array");
    }
    std::vector<EquipmentSlotKind> result;
    for (const Json &entry : *found)
    {
        if (!entry.is_string())
        {
            fail("equipment_slots entries must be strings");
        }
        const EquipmentSlotKind slot = parseEquipmentSlotName(
            entry.get<std::string>());
        if (std::find(result.begin(), result.end(), slot) != result.end())
        {
            fail("equipment_slots contains a duplicate");
        }
        result.push_back(slot);
    }
    if (result.empty())
    {
        fail("equipment_slots must not be empty");
    }
    return result;
}

WeaponRecoilFamily parseVisualRecoilFamily(const Json &item)
{
    using F = WeaponRecoilFamily;
    const auto family = item.value("visual_recoil_family", std::string{"rifle"});
    if (family == "pistol") return F::Pistol;
    if (family == "compact") return F::Compact;
    if (family == "rifle") return F::Rifle;
    if (family == "support") return F::Support;
    if (family == "precision") return F::Precision;
    if (family == "sniper") return F::Sniper;
    if (family == "shotgun") return F::Shotgun;
    fail("unknown visual recoil family: " + family);
}

std::optional<WeaponUseDefinition> parseWeaponUse(const Json &item)
{
    const auto found = item.find("weapon_use");
    if (found == item.end())
    {
        return std::nullopt;
    }
    if (!found->is_object())
    {
        fail("weapon_use must be an object");
    }
    WeaponUseDefinition result{
        requiredBool(*found, "automatic_fire"),
        requiredFiniteFloat(*found, "shot_interval_seconds", true),
        requiredWeaponAttribute(*found, "recoil_control"),
        requiredWeaponAttribute(*found, "stability"),
        requiredWeaponAttribute(*found, "handling_speed"),
        requiredWeaponAttribute(*found, "ergonomics"),
        requiredWeaponAttribute(*found, "accuracy"),
        requiredPositiveInt(*found, "base_damage"),
        requiredFiniteFloat(*found, "effective_range", true),
        requiredFiniteFloat(*found, "maximum_range", true),
        requiredFiniteFloat(*found, "logical_ballistic_speed", true)};
    const auto parseMode = [](const std::string &mode) -> WeaponFireMode {
        if (mode == "semi_automatic") return WeaponFireMode::SemiAutomatic;
        if (mode == "three_round_burst") return WeaponFireMode::ThreeRoundBurst;
        if (mode == "automatic") return WeaponFireMode::Automatic;
        fail("unknown weapon fire mode: " + mode);
    };
    for (const Json &mode : requiredArray(*found, "supported_fire_modes"))
    {
        if (!mode.is_string()) fail("weapon fire mode must be a string");
        result.supportedFireModes.push_back(parseMode(mode.get<std::string>()));
    }
    result.defaultFireMode = parseMode(requiredString(*found, "default_fire_mode"));
    const auto &burst = found->at("burst_shot_count");
    if (!burst.is_number_unsigned() && !burst.is_number_integer())
        fail("burst_shot_count must be an integer");
    const auto burstCount = burst.get<std::int64_t>();
    if (burstCount < 0 || burstCount > 3) fail("invalid burst shot count");
    result.burstShotCount = static_cast<std::uint32_t>(burstCount);
    result.providesOpticMount = found->value("provides_optic_mount", false);
    return result;
}

std::optional<ArmorProtectionDefinition> parseArmorProtection(
    const Json &item)
{
    const auto found = item.find("armor");
    if (found == item.end())
    {
        return std::nullopt;
    }
    if (!found->is_object())
    {
        fail("armor must be an object");
    }
    const std::string coverage = requiredString(*found, "coverage");
    HitRegion region{};
    if (coverage == "head")
    {
        region = HitRegion::Head;
    }
    else if (coverage == "torso")
    {
        region = HitRegion::Torso;
    }
    else
    {
        fail("armor coverage is not supported: " + coverage);
    }
    const std::string materialName = requiredString(*found, "material");
    ArmorMaterial material{};
    if (materialName == "soft")
        material = ArmorMaterial::Soft;
    else if (materialName == "composite")
        material = ArmorMaterial::Composite;
    else if (materialName == "metal")
        material = ArmorMaterial::Metal;
    else
        fail("armor material is not supported: " + materialName);
    return ArmorProtectionDefinition{
        region,
        requiredPositiveInt(*found, "protection_requirement"),
        requiredPositiveUint(*found, "maximum_durability"),
        requiredPositiveUint(*found, "durability_loss_basis_points"),
        material};
}

std::optional<MedicalUseDefinition> parseMedicalUse(
    const Json &item)
{
    const auto found = item.find("medical_use");
    if (found == item.end())
    {
        return std::nullopt;
    }
    if (!found->is_object())
    {
        fail("medical_use must be an object");
    }
    const std::string effectName = requiredString(*found, "effect");
    MedicalItemEffect effect{};
    if (effectName == "restore_health")
        effect = MedicalItemEffect::RestoreHealth;
    else if (effectName == "stop_light_bleeding")
        effect = MedicalItemEffect::StopLightBleeding;
    else if (effectName == "stop_any_bleeding")
        effect = MedicalItemEffect::StopAnyBleeding;
    else if (effectName == "suppress_pain")
        effect = MedicalItemEffect::SuppressPain;
    else if (effectName == "stabilize_fracture")
        effect = MedicalItemEffect::StabilizeFracture;
    else
        fail("medical effect is not supported: " + effectName);

    return MedicalUseDefinition{
        effect,
        requiredPositiveUint(*found, "action_duration_ms"),
        requiredPositiveUint(*found, "effect_magnitude"),
        requiredBool(*found, "slow_movement")};
}

std::optional<BaseResourceBundle> parseBaseContribution(
    const Json &item)
{
    const auto found = item.find("base_contribution");
    if (found == item.end())
    {
        return std::nullopt;
    }
    if (!found->is_object())
    {
        fail("base_contribution must be an object");
    }
    const BaseResourceBundle contribution{
        optionalUint(*found, "food"),
        optionalUint(*found, "hygiene"),
        optionalUint(*found, "morale"),
        optionalUint(*found, "security")};
    if (contribution.empty() || contribution.food > 100U ||
        contribution.hygiene > 100U || contribution.morale > 100U ||
        contribution.security > 100U)
    {
        fail("base contribution must contain values from 1 to 100");
    }
    return contribution;
}

std::optional<WeaponConditionDefinition> parseWeaponCondition(
    const Json &item)
{
    const auto found = item.find("weapon_condition");
    if (found == item.end())
    {
        return std::nullopt;
    }
    if (!found->is_object())
    {
        fail("weapon_condition must be an object");
    }
    WeaponConditionDefinition result;
    result.maximumDurabilityCenti = requiredPositiveUint(
        *found, "maximum_durability_centi");
    result.wearPerSuccessfulShotCenti = requiredPositiveUint(
        *found, "wear_per_successful_shot_centi");
    result.reliabilityMultiplierBasisPoints = requiredPositiveUint(
        *found, "reliability_multiplier_basis_points");
    for (const Json &entry : requiredArray(*found, "malfunctions"))
    {
        if (!entry.is_object())
        {
            fail("weapon malfunction entry must be an object");
        }
        const std::string typeName = requiredString(entry, "type");
        WeaponMalfunctionType type{};
        if (typeName == "stovepipe")
        {
            type = WeaponMalfunctionType::Stovepipe;
        }
        else
        {
            fail("weapon malfunction type is not supported: " + typeName);
        }
        result.malfunctionWeights.push_back(WeaponMalfunctionWeight{
            type,
            requiredPositiveUint(entry, "weight")});
    }
    return result;
}

std::optional<WeaponMaintenanceDefinition> parseWeaponMaintenance(
    const Json &item)
{
    const auto found = item.find("weapon_maintenance");
    if (found == item.end())
    {
        return std::nullopt;
    }
    if (!found->is_object())
    {
        fail("weapon_maintenance must be an object");
    }
    return WeaponMaintenanceDefinition{
        requiredPositiveUint(*found, "capacity_centi"),
        requiredPositiveUint(*found, "raid_action_duration_ms"),
        requiredPositiveUint(
            *found, "raid_maximum_loss_basis_points")};
}

std::optional<ArmorMaintenanceDefinition> parseArmorMaintenance(
    const Json &item)
{
    const auto found = item.find("armor_maintenance");
    if (found == item.end())
    {
        return std::nullopt;
    }
    if (!found->is_object())
    {
        fail("armor_maintenance must be an object");
    }
    return ArmorMaintenanceDefinition{
        requiredPositiveUint(*found, "capacity_centi"),
        requiredPositiveUint(*found, "raid_action_duration_ms"),
        requiredPositiveUint(
            *found, "base_maximum_loss_basis_points"),
        requiredPositiveUint(
            *found, "raid_maximum_loss_basis_points"),
        requiredPositiveUint(
            *found, "soft_cost_per_durability_centi"),
        requiredPositiveUint(
            *found, "composite_cost_per_durability_centi"),
        requiredPositiveUint(
            *found, "metal_cost_per_durability_centi")};
}

std::vector<ContainerCompartmentDefinition>
parseContainerCompartments(const Json &item)
{
    const auto found = item.find("container_compartments");
    if (found == item.end())
    {
        return {};
    }
    if (!found->is_array())
    {
        fail("container_compartments must be an array");
    }

    std::vector<ContainerCompartmentDefinition> result;
    for (const Json &value : *found)
    {
        if (!value.is_object())
        {
            fail("container compartment must be an object");
        }
        const std::string pocket = requiredString(value, "pocket");
        ContainerPocketKind pocketKind{};
        if (pocket == "general")
        {
            pocketKind = ContainerPocketKind::General;
        }
        else if (pocket == "magazine_only")
        {
            pocketKind = ContainerPocketKind::MagazineOnly;
        }
        else
        {
            fail("container pocket kind is not supported: " + pocket);
        }
        result.push_back(ContainerCompartmentDefinition{
            requiredPositiveInt(value, "width"),
            requiredPositiveInt(value, "height"),
            pocketKind});
    }
    return result;
}

std::optional<BasePlacementDefinition> parseBasePlacement(
    const Json &item)
{
    const auto found = item.find("base_placement");
    if (found == item.end())
        return std::nullopt;
    if (!found->is_object())
        fail("base_placement must be an object");
    return BasePlacementDefinition{
        parseVec2(*found, "footprint"),
        requiredBool(*found, "parcel_only"),
        requiredBool(*found, "blocks_movement")};
}
}

void ContentRegistry::Reader::readItems()
{
    std::array<bool, itemCount()> legacyIdsSeen{};
    for (const Json &itemValue :
         requiredArray(root, "items"))
    {
        if (!itemValue.is_object())
        {
            fail("item definition must be an object");
        }

        const ItemDefinitionId definitionId{
            requiredString(itemValue, "id")};
        if (!hasPrefix(definitionId.value(), "item."))
        {
            fail("item definition ID must use the item namespace");
        }

        std::optional<ItemId> legacyId;
        if (const auto legacyName =
                optionalString(itemValue, "legacy_id"))
        {
            legacyId = ::legacyItemId(*legacyName);
            if (!legacyId.has_value() ||
                (legacyItemDefinitionId(*legacyId) != definitionId &&
                 !(*legacyId == ItemId::Pistol && definitionId.value() == "item.weapon.pistol_basic") &&
                 !(*legacyId == ItemId::Rifle && definitionId.value() == "item.weapon.rifle_basic")))
            {
                fail("item legacy adapter does not match its stable ID");
            }

            const std::size_t legacyIndex =
                static_cast<std::size_t>(*legacyId);
            if (legacyIdsSeen[legacyIndex])
            {
                fail("item legacy adapter is duplicated");
            }
            legacyIdsSeen[legacyIndex] = true;
        }

        const Json &inventory =
            requiredObject(itemValue, "inventory");
        const Json &world =
            requiredObject(itemValue, "world");
        const bool assetsPublished =
            requiredBool(itemValue, "visual_assets_published");
        std::string inventoryTexture =
            requiredString(itemValue, "inventory_texture");
        std::string worldTexture =
            requiredString(itemValue, "world_texture");

        if (assetsPublished)
        {
            requirePublishedResource(
                resources,
                inventoryTexture,
                definitionId.value());
            requirePublishedResource(
                resources,
                worldTexture,
                definitionId.value());
        }

        ItemDefinition definition{
            definitionId,
            legacyId.value_or(ItemId::Count),
            requiredString(itemValue, "display_name"),
            parseItemCategory(
                requiredString(itemValue, "category")),
            requiredPositiveInt(inventory, "width"),
            requiredPositiveInt(inventory, "height"),
            requiredBool(inventory, "can_rotate"),
            requiredPositiveUint(itemValue, "max_stack_size"),
            assetsPublished,
            parseVec2(world, "render_size"),
            parseVec2(world, "pickup_size"),
            std::move(inventoryTexture),
            std::move(worldTexture)};

        definition.compatibilityOnly = itemValue.value("compatibility_only", false) &&
            registry.contentVersion_ == kGunsmithFirstBatchContentVersion;
        definition.equipmentSlot = parseEquipmentSlot(itemValue);
        definition.compatibleEquipmentSlots =
            parseEquipmentSlots(itemValue);
        definition.containerCompartments =
            parseContainerCompartments(itemValue);
        definition.basePlacement = parseBasePlacement(itemValue);
        definition.marketBuyPrice =
            optionalUint(itemValue, "market_buy_price");
        definition.marketRecyclePrice =
            optionalUint(itemValue, "market_recycle_price");
        definition.maximumCharges =
            optionalUint(itemValue, "maximum_charges");
        definition.magazineCapacity =
            optionalUint(itemValue, "magazine_capacity");
        definition.armorProtection =
            parseArmorProtection(itemValue);
        definition.medicalUse = parseMedicalUse(itemValue);
        definition.weaponCondition = parseWeaponCondition(itemValue);
        definition.weaponMaintenance = parseWeaponMaintenance(itemValue);
        definition.armorMaintenance = parseArmorMaintenance(itemValue);
        definition.weaponUse = parseWeaponUse(itemValue);
        if (definition.weaponUse) {
            const auto &data = itemValue.at("weapon_use");
            auto &use = *definition.weaponUse;
            use.fixedCapacity = data.value("fixed_capacity", 0U);
            use.manualCycle = data.value("manual_cycle", false);
            use.pelletCount = data.value("pellet_count", 1U);
            use.pelletSpreadDegrees = data.value("pellet_spread", 0.0F);
            if (use.fixedCapacity > 100 || !use.pelletCount || use.pelletCount > 32 ||
                !(use.pelletSpreadDegrees >= 0 && use.pelletSpreadDegrees <= 45))
                fail("invalid feed or pellet specification");
        }
        if (definition.weaponUse) definition.visualRecoilFamily = parseVisualRecoilFamily(itemValue);
        readThrowables(itemValue, definition);
        readMeleeAndComponents(itemValue, definition);
        readDevices(itemValue, definition);
        readStorageAndContribution(itemValue, definition);
        readAmmunition(itemValue, definition);
        validateItem(definition);
        // Archived definitions remain resolvable for existing asset instances.
        if (definition.compatibilityOnly) definition.marketBuyPrice = 0;
        const std::size_t index = registry.items_.size();
        if (!registry.itemIndex_
                 .emplace(definitionId, index)
                 .second)
        {
            fail("duplicate item definition ID");
        }
        registry.items_.push_back(std::move(definition));
    }
}

void ContentRegistry::Reader::readThrowables(const Json &itemValue, ItemDefinition &definition) const
{
    if (itemValue.contains("noise_decoy_use"))
    {
        const auto &n = itemValue.at("noise_decoy_use");
        NoiseDecoyUseDefinition use{
            requiredFiniteFloat(n, "range", true),
            requiredFiniteFloat(n, "flight_seconds", true),
            requiredFiniteFloat(n, "radius", true),
            requiredFiniteFloat(n, "duration_seconds", true),
            requiredFiniteFloat(n, "pulse_interval_seconds", true)};
        if (definition.category != ItemCategory::Throwable || definition.equipmentSlot ||
            !definition.compatibleEquipmentSlots.empty() || !definition.containerCompartments.empty() ||
            definition.weaponUse || definition.medicalUse || definition.armorProtection ||
            definition.weaponCondition || definition.weaponMaintenance || definition.armorMaintenance ||
            definition.maximumCharges || definition.magazineCapacity || itemValue.contains("melee_use") ||
            itemValue.contains("weapon_component") || itemValue.contains("weapon_light") ||
            itemValue.contains("ammunition_use") || itemValue.contains("magazine_use") ||
            itemValue.value("battery", false) || itemValue.contains("grenade_use") ||
            use.range > 1000 || use.flightSeconds > 5 || use.radius > 1000 ||
            use.durationSeconds > 30 || use.pulseIntervalSeconds < 0.1F ||
            use.pulseIntervalSeconds > use.durationSeconds ||
            use.durationSeconds / use.pulseIntervalSeconds > 32 || definition.maxStackSize > 3)
            fail("invalid noise decoy capability");
        definition.noiseDecoyUse = use;
    }
    if (itemValue.contains("grenade_use"))
    {
        const auto &g = requiredObject(itemValue, "grenade_use");
        const auto boundedInteger = [&](std::string_view field, std::uint32_t maximum)
        {
            if (!g.contains(std::string{field})) fail(std::string{field} + " is required");
            const auto value = optionalUint(g, field);
            if (value > maximum) fail(std::string{field} + " exceeds grenade bounds");
            return static_cast<int>(value);
        };
        GrenadeUseDefinition use{
            requiredFiniteFloat(g, "range", true),
            requiredFiniteFloat(g, "flight_seconds", true),
            requiredFiniteFloat(g, "fuse_seconds", true),
            requiredFiniteFloat(g, "radius", true),
            requiredFiniteFloat(g, "core_radius", true),
            boundedInteger("core_damage", 1000U),
            boundedInteger("edge_damage", 1000U),
            boundedInteger("penetration", 100U),
            boundedInteger("armor_damage", 1000U),
            requiredFiniteFloat(g, "noise_radius", true)};
        if (!use.valid() || definition.category != ItemCategory::Throwable || definition.noiseDecoyUse ||
            definition.equipmentSlot || !definition.compatibleEquipmentSlots.empty() ||
            !definition.containerCompartments.empty() || definition.basePlacement ||
            definition.weaponUse || definition.medicalUse || definition.armorProtection ||
            definition.weaponCondition || definition.weaponMaintenance || definition.armorMaintenance ||
            definition.maximumCharges || definition.magazineCapacity || definition.maxStackSize > 2U ||
            itemValue.contains("melee_use") || itemValue.contains("weapon_component") ||
            itemValue.contains("weapon_light") || itemValue.contains("ammunition_use") ||
            itemValue.contains("magazine_use") || itemValue.contains("compatible_ammunition") ||
            itemValue.contains("compatible_magazine") || itemValue.contains("compatible_magazines") ||
            itemValue.contains("base_contribution") || itemValue.contains("base_construction_material") ||
            itemValue.value("battery", false))
            fail("invalid grenade capability");
        definition.grenadeUse = use;
    }
    if (itemValue.contains("thrown_illumination_use") || itemValue.contains("smoke_use") ||
        itemValue.contains("fire_zone_use"))
    {
        const bool smoke = itemValue.contains("smoke_use");
        const bool fire = itemValue.contains("fire_zone_use");
        const bool illumination = itemValue.contains("thrown_illumination_use");
        if (static_cast<int>(smoke) + static_cast<int>(fire) + static_cast<int>(illumination) != 1)
            fail("a thrown field item must select exactly one effect");
        const char *effectKey = fire ? "fire_zone_use" : (smoke ? "smoke_use" : "thrown_illumination_use");
        const auto &effect = requiredObject(itemValue, effectKey);
        const float range = requiredFiniteFloat(effect, "range", true);
        const float flight = requiredFiniteFloat(effect, "flight_seconds", true);
        const float radius = requiredFiniteFloat(effect, "radius", true);
        const float duration = requiredFiniteFloat(effect, "duration_seconds", true);
        if (definition.category != ItemCategory::Throwable ||
            definition.noiseDecoyUse || definition.grenadeUse ||
            definition.equipmentSlot || !definition.compatibleEquipmentSlots.empty() ||
            !definition.containerCompartments.empty() || definition.basePlacement ||
            definition.weaponUse || definition.medicalUse || definition.armorProtection ||
            definition.weaponCondition || definition.weaponMaintenance || definition.armorMaintenance ||
            definition.maximumCharges || definition.magazineCapacity ||
            definition.inventoryWidthCells != 1 || definition.inventoryHeightCells != 1 ||
            definition.maxStackSize != (smoke ? 3U : 2U) ||
            itemValue.contains("melee_use") || itemValue.contains("weapon_component") ||
            itemValue.contains("weapon_light") || itemValue.contains("night_vision") ||
            itemValue.contains("ammunition_use") || itemValue.contains("magazine_use") ||
            itemValue.contains("compatible_ammunition") || itemValue.contains("compatible_magazine") ||
            itemValue.contains("compatible_magazines") || itemValue.contains("base_contribution") ||
            itemValue.contains("base_construction_material") || itemValue.value("battery", false))
            fail("invalid throwable field effect capability");
        if (fire)
        {
            const FireZoneUseDefinition use{range, flight, radius, duration,
                requiredPositiveInt(effect, "damage_per_second")};
            if (!use.valid()) fail("invalid fire zone capability");
            definition.fireZoneUse = use;
        }
        else if (smoke)
        {
            const SmokeUseDefinition use{range, flight, radius, duration};
            if (!use.valid()) fail("invalid smoke capability");
            definition.smokeUse = use;
        }
        else
        {
            const ThrownIlluminationUseDefinition use{range, flight, radius, duration};
            if (!use.valid()) fail("invalid thrown illumination capability");
            definition.thrownIlluminationUse = use;
        }
    }
    if (itemValue.contains("proximity_alarm_use"))
    {
        const auto &alarm = requiredObject(itemValue, "proximity_alarm_use");
        const ProximityAlarmUseDefinition use{requiredFiniteFloat(alarm, "placement_range", true),
            requiredFiniteFloat(alarm, "trigger_radius", true), requiredFiniteFloat(alarm, "minimum_spacing", true)};
        if (!use.valid() || definition.category != ItemCategory::Consumable ||
            definition.inventoryWidthCells != 1 || definition.inventoryHeightCells != 1 ||
            definition.maxStackSize != 2 || definition.equipmentSlot || !definition.compatibleEquipmentSlots.empty() ||
            !definition.containerCompartments.empty() || definition.basePlacement || definition.maximumCharges)
            fail("invalid proximity alarm");
        for (const auto *otherUse : {"medical_use", "weapon_use", "smoke_use", "fire_zone_use",
                 "thrown_illumination_use", "grenade_use", "noise_decoy_use", "melee_use", "weapon_component",
                 "weapon_light", "night_vision", "ammunition_use", "magazine_use", "armor_protection"})
            if (itemValue.contains(otherUse)) fail("incompatible proximity alarm capability");
        definition.alarmUse = use;
    }
    if (definition.category == ItemCategory::Throwable && !definition.noiseDecoyUse &&
        !definition.grenadeUse && !definition.thrownIlluminationUse && !definition.smokeUse && !definition.fireZoneUse)
        fail("throwable requires exactly one supported capability");
}

void ContentRegistry::Reader::readMeleeAndComponents(const Json &itemValue, ItemDefinition &definition) const
{
    if (itemValue.contains("melee_use"))
    {
        const auto &m = itemValue.at("melee_use");
        MeleeUseDefinition use;
        use.damage = m.at("damage").get<int>();
        use.penetration = m.at("penetration").get<int>();
        use.armorDamage = m.at("armor_damage").get<int>();
        use.range = m.at("range").get<float>();
        use.angleDegrees = m.at("angle_degrees").get<float>();
        use.recoverySeconds = m.at("recovery_seconds").get<float>();
        use.maximumDurabilityCenti = m.at("maximum_durability_centi").get<std::uint32_t>();
        use.wearPerHitCenti = m.at("wear_per_hit_centi").get<std::uint32_t>();
        if (definition.category != ItemCategory::MeleeWeapon || definition.equipmentSlot != EquipmentSlotKind::QuickMelee ||
            !definition.compatibleEquipmentSlots.empty() || definition.maxStackSize != 1 ||
            definition.weaponUse || definition.weaponCondition || definition.weaponMaintenance || definition.armorProtection ||
            use.damage <= 0 || use.damage > 100 || use.penetration < 0 || use.penetration > 10 || use.armorDamage < 0 ||
            !std::isfinite(use.range) || use.range <= 0 || use.range > 100 ||
            !std::isfinite(use.angleDegrees) || use.angleDegrees <= 0 || use.angleDegrees > 180 ||
            !std::isfinite(use.recoverySeconds) || use.recoverySeconds <= 0 || use.recoverySeconds > 10 ||
            use.maximumDurabilityCenti != 10000 || use.wearPerHitCenti == 0 || use.wearPerHitCenti > 10000)
            fail("invalid melee capability");
        definition.meleeUse = use;
    }
    if ((definition.category == ItemCategory::MeleeWeapon || definition.equipmentSlot == EquipmentSlotKind::QuickMelee) && !definition.meleeUse)
        fail("melee slot and category require melee capability");
    if (itemValue.contains("weapon_component"))
    {
        const auto &c = itemValue.at("weapon_component");
        WeaponComponentDefinition component;
        const auto parseSlot = [](const std::string &name) -> WeaponComponentSlot {
            for (int i = 0; i < static_cast<int>(WeaponComponentSlot::Count); ++i) {
                const auto slot = static_cast<WeaponComponentSlot>(i);
                if (weaponComponentSlotKey(slot) == name) return slot;
            }
            fail("unknown weapon component slot");
        };
        component.unassigned = c.value("unassigned", false);
        if (component.unassigned && (!c.contains("mounts") || c.contains("weapon")))
            fail("unassigned component must use an empty explicit mount list");
        if (c.contains("mounts"))
        {
            std::set<ItemDefinitionId> platforms;
            const auto &mounts = c.at("mounts");
            if (!mounts.is_array() || mounts.empty() != component.unassigned)
                fail("component mount list disagrees with its assignment");
            for (const auto &row : mounts)
            {
                WeaponMountRule rule{ItemDefinitionId{requiredString(row, "weapon")},
                    parseSlot(requiredString(row, "slot")), {}, {}};
                if (!platforms.insert(rule.weapon).second) fail("duplicate component platform");
                const auto readRefs = [&](const char *key, auto &out) {
                    if (!row.contains(key)) return;
                    if (!row.at(key).is_array()) fail("weapon mount references must be an array");
                    for (const auto &value : row.at(key)) {
                        ItemDefinitionId id{value.get<std::string>()};
                        if (id == definition.definitionId || std::find(out.begin(),out.end(),id)!=out.end())
                            fail("invalid component mount reference");
                        out.push_back(id);
                    }
                };
                readRefs("requires_all", rule.requiresAll);
                readRefs("excludes", rule.excludes);
                component.mounts.push_back(std::move(rule));
            }
            if (component.unassigned) {
                component.slot = parseSlot(requiredString(c, "slot"));
            } else {
                component.weaponDefinitionId = component.mounts.front().weapon;
                component.slot = component.mounts.front().slot;
            }
        }
        else
        {
            component.weaponDefinitionId = ItemDefinitionId{requiredString(c, "weapon")};
            component.slot = parseSlot(requiredString(c, "slot"));
        }
        if (c.contains("optic_mode"))
        {
            const auto mode = requiredString(c, "optic_mode");
            if (mode == "low") component.optic = WeaponOpticMode::Low;
            else if (mode == "high") component.optic = WeaponOpticMode::High;
            else fail("unknown weapon optic mode");
        }
        component.providesUnderbarrel = c.value("provides_underbarrel", false);
        component.requiresUnderbarrel = c.value("requires_underbarrel", false);
        component.providesLightMount = c.value("provides_light_mount", false);
        component.requiresLightMount = c.value("requires_light_mount", false);
        component.recoilControl = c.value("recoil_control", 0);
        component.stability = c.value("stability", 0);
        component.handlingSpeed = c.value("handling_speed", 0);
        component.ergonomics = c.value("ergonomics", 0);
        component.accuracy = c.value("accuracy", 0);
        component.effectiveRange = c.value("effective_range", 0.0F);
        if (c.contains("acoustics"))
        {
            const auto &a = requiredObject(c, "acoustics");
            component.acoustics.noiseRadiusMultiplier = a.at("noise_radius_multiplier").get<float>();
            component.acoustics.fireGain = a.at("fire_gain").get<float>();
            component.acoustics.outdoorTailGain = a.at("outdoor_tail_gain").get<float>();
        }
        const auto &acoustics = component.acoustics;
        if (!std::isfinite(acoustics.noiseRadiusMultiplier) || acoustics.noiseRadiusMultiplier <= 0.0F || acoustics.noiseRadiusMultiplier > 1.0F ||
            !std::isfinite(acoustics.fireGain) || acoustics.fireGain < 0.0F || acoustics.fireGain > 1.0F ||
            !std::isfinite(acoustics.outdoorTailGain) || acoustics.outdoorTailGain < 0.0F || acoustics.outdoorTailGain > 1.0F ||
            (component.slot != WeaponComponentSlot::Muzzle &&
             !(component.slot == WeaponComponentSlot::Barrel &&
               (definition.definitionId.value()=="item.component.native_f_ar_barrel_int" ||
                definition.definitionId.value()=="item.component.native_x_mp5_integral")) &&
             acoustics != WeaponAcousticsDefinition{}))
            fail("invalid weapon component acoustics");
        const bool optic = component.slot == WeaponComponentSlot::Optic;
        if (!component.unassigned && component.mounts.empty() && (optic != (component.optic != WeaponOpticMode::None) ||
            (optic && (definition.inventoryWidthCells != 1 || definition.inventoryHeightCells != 1 ||
             definition.marketRecyclePrice != 0U || component.recoilControl || component.stability ||
             component.handlingSpeed || component.ergonomics || component.accuracy || component.effectiveRange != 0.0F))))
            fail("invalid weapon optic capability");
        const bool poweredSlot = component.slot == WeaponComponentSlot::Light ||
            component.slot == WeaponComponentSlot::AuxiliaryLight || component.slot == WeaponComponentSlot::Laser;
        if (definition.category != ItemCategory::WeaponComponent || definition.maxStackSize != 1 ||
            (component.providesUnderbarrel && component.slot != WeaponComponentSlot::Handguard) ||
            (component.providesLightMount && component.slot != WeaponComponentSlot::Handguard &&
             component.slot != WeaponComponentSlot::Special) ||
            (component.requiresLightMount && !poweredSlot) ||
            (component.requiresUnderbarrel && component.slot != WeaponComponentSlot::Grip) ||
            (component.recoilControl < -50 || component.recoilControl > 50) || (component.stability < -50 || component.stability > 50) ||
            (component.handlingSpeed < -50 || component.handlingSpeed > 50) || (component.ergonomics < -50 || component.ergonomics > 50) ||
            (component.accuracy < -50 || component.accuracy > 50) || !std::isfinite(component.effectiveRange) ||
            std::abs(component.effectiveRange) > 500)
            fail("invalid weapon component capability");
        definition.weaponComponent = component;
    }
    else if (definition.category == ItemCategory::WeaponComponent)
        fail("component definition requires capability");
}

void ContentRegistry::Reader::readDevices(const Json &itemValue, ItemDefinition &definition) const
{
    definition.battery = itemValue.value("battery", false);
    if (definition.battery && (definition.category != ItemCategory::Battery || definition.maximumCharges == 0 ||
        definition.maximumCharges > 3600000U || definition.maxStackSize > 10U)) fail("invalid battery capability");
    if (definition.category == ItemCategory::Battery && !definition.battery) fail("battery capability required");
    if (itemValue.contains("weapon_light"))
    {
        const auto &v = itemValue.at("weapon_light");
        WeaponLightDefinition light;
        light.angleDegrees = v.at("angle_degrees").get<float>();
        light.maximumDistance = v.at("maximum_distance").get<float>();
        light.backgroundRadius = v.at("background_radius").get<float>();
        light.lowBatteryPercent = v.at("low_battery_percent").get<std::uint32_t>();
        light.lowOutputIntervalMs = v.at("low_output_interval_ms").get<std::uint32_t>();
        light.flickerDurationMs = v.at("flicker_duration_ms").get<std::uint32_t>();
        const auto slot = definition.weaponComponent ? definition.weaponComponent->slot : WeaponComponentSlot::Count;
        if ((slot != WeaponComponentSlot::Light && slot != WeaponComponentSlot::AuxiliaryLight && slot != WeaponComponentSlot::Laser) ||
            !definition.weaponComponent->requiresLightMount || !std::isfinite(light.angleDegrees) || light.angleDegrees <= 0 || light.angleDegrees > 180 ||
            !std::isfinite(light.maximumDistance) || light.maximumDistance <= 0 || light.maximumDistance > 1500 ||
            !std::isfinite(light.backgroundRadius) || light.backgroundRadius < 0 || light.backgroundRadius > 200 ||
            light.lowBatteryPercent == 0 || light.lowBatteryPercent > 50 || light.lowOutputIntervalMs < 1000 ||
            light.lowOutputIntervalMs > 60000 || light.flickerDurationMs > 150) fail("invalid weapon light capability");
        definition.weaponLight = light;
    }
    else if (definition.weaponComponent && (definition.weaponComponent->slot == WeaponComponentSlot::Light ||
        definition.weaponComponent->slot == WeaponComponentSlot::AuxiliaryLight || definition.weaponComponent->slot == WeaponComponentSlot::Laser))
        fail("light slot requires light capability");

    if (itemValue.contains("night_vision"))
    {
        const auto &value = itemValue.at("night_vision");
        NightVisionDefinition nightVision{
            ItemDefinitionId{value.at("helmet").get<std::string>()},
            {value.at("outdoor_angle_degrees").get<float>(),
             value.at("outdoor_distance").get<float>(),
             value.at("indoor_angle_degrees").get<float>(),
             value.at("indoor_distance").get<float>(),
             requiredPositiveUint(value, "full_output_seconds")}};
        const auto &output = nightVision.output;
        const auto validSight = [](float angle, float distance) {
            return std::isfinite(angle) && angle > 0 && angle <= 180 &&
                std::isfinite(distance) && distance > 0 && distance <= 1500;
        };
        if (definition.category != ItemCategory::Loot || definition.maxStackSize != 1U ||
            definition.battery || definition.weaponLight || definition.weaponComponent ||
            definition.equipmentSlot || !definition.compatibleEquipmentSlots.empty() ||
            definition.marketBuyPrice || definition.marketRecyclePrice ||
            !validSight(output.outdoorAngleDegrees, output.outdoorDistance) ||
            !validSight(output.indoorAngleDegrees, output.indoorDistance) ||
            output.fullOutputSeconds < 30U || output.fullOutputSeconds > 600U)
            fail("invalid night vision capability");
        definition.nightVision = std::move(nightVision);
    }
}

void ContentRegistry::Reader::readStorageAndContribution(const Json &itemValue, ItemDefinition &definition) const
{
    definition.baseContribution = parseBaseContribution(itemValue);
    definition.baseConstructionMaterialValue = optionalUint(
        itemValue,
        "base_construction_material");
    definition.unitWeightGrams =
        requiredPositiveUint(itemValue, "unit_weight_grams");
    if (definition.nightVision && (definition.baseContribution ||
        definition.baseConstructionMaterialValue || definition.maximumCharges))
        fail("invalid night vision resource capability");
    if (definition.baseConstructionMaterialValue >
        registry.maximumBaseConstructionMaterials_)
    {
        fail("item Base construction material value is invalid");
    }

    if (definition.equipmentSlot.has_value() &&
        !definition.compatibleEquipmentSlots.empty())
    {
        fail("item cannot mix equipment_slot and equipment_slots");
    }
    if (!definition.compatibleEquipmentSlots.empty() &&
        definition.category != ItemCategory::Weapon)
    {
        fail("only weapons may declare equipment_slots");
    }
    if (definition.category == ItemCategory::Container)
    {
        const bool wearable = definition.equipmentSlot.has_value() &&
            (*definition.equipmentSlot == EquipmentSlotKind::ChestRig ||
             *definition.equipmentSlot == EquipmentSlotKind::Backpack);
        const bool placeable = definition.basePlacement.has_value();
        if (wearable == placeable ||
            definition.containerCompartments.empty())
        {
            fail("container requires one supported ownership capability and compartments");
        }
        std::uint32_t totalCells{};
        for (const ContainerCompartmentDefinition &compartment :
             definition.containerCompartments)
        {
            if (compartment.width > 12 || compartment.height > 12)
            {
                fail("container compartment exceeds supported dimensions");
            }
            totalCells += static_cast<std::uint32_t>(
                compartment.width * compartment.height);
        }
        if (totalCells > 80U ||
            (wearable &&
             *definition.equipmentSlot == EquipmentSlotKind::Backpack &&
             (definition.containerCompartments.size() != 1U ||
              definition.containerCompartments.front().pocketKind !=
                  ContainerPocketKind::General)))
        {
            fail("container compartment structure is invalid");
        }
    }
    else if (!definition.containerCompartments.empty())
    {
        fail("only containers may declare compartments");
    }
    if (definition.basePlacement.has_value())
    {
        const Vec2 footprint = definition.basePlacement->footprint;
        if (definition.category != ItemCategory::Container ||
            definition.maxStackSize != 1U ||
            !std::isfinite(footprint.x) ||
            !std::isfinite(footprint.y) ||
            footprint.x < 48.0F || footprint.y < 48.0F ||
            footprint.x > 512.0F || footprint.y > 512.0F)
        {
            fail("base placement capability is invalid");
        }
    }
}

void ContentRegistry::Reader::readAmmunition(const Json &itemValue, ItemDefinition &definition) const
{
    if (const auto ammunition =
            optionalString(itemValue, "compatible_ammunition"))
    {
        definition.compatibleAmmunitionDefinitionId =
            ItemDefinitionId{*ammunition};
    }
    if (const auto magazine =
            optionalString(itemValue, "compatible_magazine"))
    {
        definition.compatibleMagazineDefinitionId =
            ItemDefinitionId{*magazine};
        definition.compatibleMagazineDefinitionIds.push_back(
            *definition.compatibleMagazineDefinitionId);
    }
    if (const auto compatible = itemValue.find("compatible_magazines");
        compatible != itemValue.end())
    {
        if (!compatible->is_array())
        {
            fail("compatible_magazines must be an array");
        }
        for (const Json &magazineValue : *compatible)
        {
            if (!magazineValue.is_string())
            {
                fail("compatible magazine ID must be a string");
            }
            const ItemDefinitionId magazineId{
                magazineValue.get<std::string>()};
            if (std::find(
                    definition.compatibleMagazineDefinitionIds.begin(),
                    definition.compatibleMagazineDefinitionIds.end(),
                    magazineId) !=
                definition.compatibleMagazineDefinitionIds.end())
            {
                fail("compatible magazine ID is duplicated");
            }
            definition.compatibleMagazineDefinitionIds.push_back(
                magazineId);
        }
    }
    if (const auto ammunition = itemValue.find("ammunition_use");
        ammunition != itemValue.end())
    {
        if (!ammunition->is_object())
        {
            fail("ammunition_use must be an object");
        }
        const std::uint32_t unarmoredDamageBonus =
            optionalUint(*ammunition, "unarmored_damage_bonus");
        if (unarmoredDamageBonus > 1U)
            fail("ammunition unarmored damage bonus must be zero or one");
        definition.ammunitionUse = AmmunitionUseDefinition{
            CaliberDefinitionId{
                requiredString(*ammunition, "caliber")},
            parseAmmunitionTier(
                requiredString(*ammunition, "tier")),
            requiredPositiveInt(*ammunition, "penetration"),
            static_cast<int>(unarmoredDamageBonus)};
    }
    if (const auto caliber = optionalString(itemValue, "caliber"))
    {
        definition.magazineUse = MagazineUseDefinition{
            CaliberDefinitionId{*caliber}};
    }
}

void ContentRegistry::Reader::validateItem(const ItemDefinition &definition) const
{
    if (definition.marketBuyPrice != 0 &&
        (!definition.weaponComponent || definition.weaponComponent->slot != WeaponComponentSlot::Optic))
    {
        const std::uint32_t expectedRecyclePrice = std::max(
            1U,
            definition.marketBuyPrice / 4U);
        if (definition.marketRecyclePrice != expectedRecyclePrice)
        {
            fail("fixed supply recycle price violates Alpha baseline");
        }
    }

    if (definition.worldRenderSize.x <= 0.0F ||
        definition.worldRenderSize.y <= 0.0F ||
        definition.pickupSize.x <= 0.0F ||
        definition.pickupSize.y <= 0.0F)
    {
        fail("item world sizes must be positive");
    }
    if (definition.armorProtection.has_value())
    {
        const EquipmentSlotKind expectedSlot =
            definition.armorProtection->coverage == HitRegion::Head
                ? EquipmentSlotKind::Helmet
                : EquipmentSlotKind::BodyArmor;
        if (definition.category != ItemCategory::ProtectiveGear ||
            definition.equipmentSlot != expectedSlot ||
            definition.armorProtection->protectionRequirement > 10 ||
            definition.armorProtection->maximumDurability > 1000U ||
            definition.armorProtection->durabilityLossBasisPoints >
                30000U)
        {
            fail("armor capability and equipment slot disagree");
        }
    }
    else if (definition.category == ItemCategory::ProtectiveGear)
    {
        fail("protective gear requires armor capability");
    }
    if (definition.medicalUse.has_value())
    {
        if (definition.category != ItemCategory::Medical ||
            definition.maximumCharges == 0)
        {
            fail("medical capability requires charged medical item");
        }
        const MedicalUseDefinition &medical = *definition.medicalUse;
        if (medical.effect == MedicalItemEffect::RestoreHealth &&
            medical.effectMagnitude > 100)
        {
            fail("medical healing magnitude is invalid");
        }
        if (medical.effect == MedicalItemEffect::SuppressPain &&
            medical.effectMagnitude < medical.actionDurationMs)
        {
            fail("pain suppression duration is invalid");
        }
        if (medical.effect == MedicalItemEffect::StabilizeFracture &&
            (definition.definitionId != kRaidFieldSplintId || definition.maximumCharges != 1U ||
             medical.actionDurationMs != 4000U || medical.effectMagnitude != 1U || !medical.slowMovement))
            fail("field splint medical use is invalid");
    }
    else if (definition.category == ItemCategory::Medical &&
             definition.maximumCharges > 0)
    {
        fail("charged medical item requires medical capability");
    }
    const bool fixedFeed = definition.weaponUse && definition.weaponUse->fixedCapacity != 0;
    const bool validFeed = fixedFeed
        ? definition.compatibleAmmunitionDefinitionId.has_value() && definition.compatibleMagazineDefinitionIds.empty()
        : !definition.compatibleMagazineDefinitionIds.empty();
    if (definition.weaponCondition.has_value())
    {
        const WeaponConditionDefinition &condition =
            *definition.weaponCondition;
        std::set<WeaponMalfunctionType> types;
        std::uint64_t totalWeight{};
        for (const WeaponMalfunctionWeight &malfunction :
             condition.malfunctionWeights)
        {
            if (malfunction.type == WeaponMalfunctionType::None ||
                !types.insert(malfunction.type).second)
            {
                fail("weapon malfunction type is invalid or duplicated");
            }
            totalWeight += malfunction.weight;
        }
        if (definition.category != ItemCategory::Weapon ||
            !validFeed ||
            condition.maximumDurabilityCenti != 10000 ||
            condition.wearPerSuccessfulShotCenti >
                condition.maximumDurabilityCenti ||
            condition.reliabilityMultiplierBasisPoints < 7500 ||
            condition.reliabilityMultiplierBasisPoints > 15000 ||
            totalWeight == 0 ||
            totalWeight > std::numeric_limits<std::uint32_t>::max())
        {
            fail("weapon condition capability is invalid");
        }
    }
    if (definition.weaponUse.has_value())
    {
        const WeaponUseDefinition &use = *definition.weaponUse;
        const std::set<WeaponFireMode> modes(use.supportedFireModes.begin(), use.supportedFireModes.end());
        if (modes.empty() || modes.size() != use.supportedFireModes.size() ||
            !modes.contains(use.defaultFireMode) ||
            use.burstShotCount != (modes.contains(WeaponFireMode::ThreeRoundBurst) ? 3U : 0U))
            fail("weapon fire mode capability is invalid");
        if (definition.category != ItemCategory::Weapon ||
            definition.compatibleEquipmentSlots.empty() ||
            definition.equipmentSlot.has_value() ||
            !validFeed ||
            use.recoilControl > 100U || use.stability > 100U ||
            use.handlingSpeed > 100U || use.ergonomics > 100U ||
            use.accuracy > 100U ||
            !std::isfinite(use.logicalBallisticSpeed) ||
            use.logicalBallisticSpeed <= 0.0F ||
            use.effectiveRange > use.maximumRange)
        {
            fail("weapon use capability is invalid");
        }
        for (EquipmentSlotKind slot :
             definition.compatibleEquipmentSlots)
        {
            if (!isWeaponEquipmentSlot(slot))
            {
                fail("weapon declares a non-weapon equipment slot");
            }
        }
    }
    else if (definition.category == ItemCategory::Weapon &&
             definition.weaponCondition.has_value())
    {
        fail("durable weapon requires a weapon use capability");
    }
    if (definition.weaponMaintenance.has_value())
    {
        const WeaponMaintenanceDefinition &maintenance =
            *definition.weaponMaintenance;
        if (definition.category != ItemCategory::Maintenance ||
            definition.maximumCharges != maintenance.capacityCenti ||
            maintenance.raidMaximumLossBasisPoints >= 10000)
        {
            fail("weapon maintenance capability is invalid");
        }
    }
    if (definition.armorMaintenance.has_value())
    {
        const ArmorMaintenanceDefinition &maintenance =
            *definition.armorMaintenance;
        if (definition.category != ItemCategory::Maintenance ||
            definition.maximumCharges != maintenance.capacityCenti ||
            maintenance.baseMaximumLossBasisPoints >= 10000 ||
            maintenance.raidMaximumLossBasisPoints >= 10000 ||
            maintenance.raidMaximumLossBasisPoints <
                maintenance.baseMaximumLossBasisPoints)
        {
            fail("armor maintenance capability is invalid");
        }
    }
    if (definition.weaponMaintenance.has_value() &&
        definition.armorMaintenance.has_value())
    {
        fail("maintenance item cannot mix capabilities");
    }
    if (definition.category == ItemCategory::Maintenance &&
        !definition.weaponMaintenance.has_value() &&
        !definition.armorMaintenance.has_value())
    {
        fail("maintenance item requires a maintenance capability");
    }

    if (definition.category == ItemCategory::Ammunition)
    {
        if (!definition.ammunitionUse.has_value() ||
            definition.maxStackSize <= 1U ||
            definition.ammunitionUse->penetration > 100)
        {
            fail("ammunition requires caliber and tier capability");
        }
    }
    else if (definition.ammunitionUse.has_value())
    {
        fail("only ammunition may declare ammunition_use");
    }
    if (definition.category == ItemCategory::Magazine)
    {
        if (!definition.magazineUse.has_value() ||
            definition.magazineCapacity == 0U)
        {
            fail("magazine requires caliber and capacity");
        }
    }
    else if (definition.magazineUse.has_value())
    {
        fail("only magazines may declare caliber");
    }
}

void ContentRegistry::Reader::validateItemLinks()
{
    for (const ItemDefinition &definition : registry.items_)
    {
        if (definition.weaponComponent)
        {
            const auto &part = *definition.weaponComponent;
            if (!part.unassigned && part.mounts.empty()) {
                const auto &platform = registry.item(part.weaponDefinitionId).weaponUse;
                if (!platform) fail("component platform must be a weapon");
                if (part.slot == WeaponComponentSlot::Optic && !platform->providesOpticMount)
                    fail("optic platform requires an upper receiver mount");
            }
            for (const auto &mount : part.mounts) {
                if (!registry.item(mount.weapon).weaponUse) fail("component platform must be a weapon");
                if (part.optic != WeaponOpticMode::None && mount.slot != WeaponComponentSlot::Optic)
                    fail("magnifying optic requires optic mount");
                for (const auto &id : mount.requiresAll) {
                    const auto &required = registry.item(id).weaponComponent;
                    const auto slot = required ? weaponComponentSlotFor(*required, mount.weapon) : std::nullopt;
                    if (!slot || *slot == mount.slot ||
                        std::find(mount.excludes.begin(), mount.excludes.end(), id) != mount.excludes.end())
                        fail("unreachable weapon mount prerequisite");
                }
                for (const auto &id : mount.excludes)
                    if (!registry.item(id).weaponComponent) fail("weapon mount excludes a non-component");
            }
        }

        if (definition.marketBuyPrice > 0U)
        {
            registry.fixedSupplyItemIds_.push_back(
                definition.definitionId);
        }
    }

    if (opticsCompatibleContent(registry.contentVersion_))
    {
        const auto &fixedOptic = registry.item(fixedRaidOpticId(registry.contentVersion_ == kGunsmithFirstBatchContentVersion));
        if (!fixedOptic.weaponComponent ||
            fixedOptic.weaponComponent->optic != WeaponOpticMode::High ||
            fixedOptic.marketBuyPrice != 0U)
            fail("fixed Raid optic requires a non-purchasable high optic definition");
    }

    for (const ItemDefinition &definition : registry.items_)
    {
        const auto requireItemReference =
            [this](const std::optional<ItemDefinitionId> &id)
            {
                if (id.has_value() &&
                    !registry.itemIndex_.contains(*id))
                {
                    fail("item capability references an unknown item");
                }
            };
        requireItemReference(
            definition.compatibleAmmunitionDefinitionId);
        requireItemReference(
            definition.compatibleMagazineDefinitionId);
        if (definition.nightVision)
        {
            const auto &helmetId = definition.nightVision->helmetDefinitionId;
            const ItemDefinitionId batteryId{"item.battery.universal"};
            if (!registry.itemIndex_.contains(helmetId))
                fail("night vision references an unknown helmet");
            if (!registry.itemIndex_.contains(batteryId) || !registry.item(batteryId).battery)
                fail("night vision requires a universal battery");
            const auto &helmet = registry.item(helmetId);
            if (helmet.category != ItemCategory::ProtectiveGear ||
                helmet.equipmentSlot != EquipmentSlotKind::Helmet ||
                !helmet.armorProtection || helmet.armorProtection->coverage != HitRegion::Head)
                fail("night vision requires a helmet");
        }
        for (const ItemDefinitionId &magazineId :
             definition.compatibleMagazineDefinitionIds)
        {
            if (!registry.itemIndex_.contains(magazineId))
            {
                fail("weapon references an unknown compatible magazine");
            }
            if (registry.item(magazineId).category !=
                ItemCategory::Magazine)
            {
                fail("weapon compatible magazine is not a magazine");
            }
        }
        if (definition.ammunitionUse.has_value() &&
            !registry.caliberIndex_.contains(
                definition.ammunitionUse->caliberDefinitionId))
        {
            fail("ammunition references an unknown caliber");
        }
        if (definition.magazineUse.has_value() &&
            !registry.caliberIndex_.contains(
                definition.magazineUse->caliberDefinitionId))
        {
            fail("magazine references an unknown caliber");
        }
        if (definition.category == ItemCategory::Magazine &&
            definition.compatibleAmmunitionDefinitionId.has_value() &&
            !registry.ammunitionFitsMagazine(
                *definition.compatibleAmmunitionDefinitionId,
                definition.definitionId))
        {
            fail("magazine legacy ammunition disagrees with caliber");
        }
        if (definition.category == ItemCategory::Weapon)
        {
            if (definition.weaponUse && definition.weaponUse->fixedCapacity)
            {
                const auto &round = registry.item(*definition.compatibleAmmunitionDefinitionId);
                if (round.category != ItemCategory::Ammunition || !round.ammunitionUse)
                    fail("fixed feed requires ammunition with a caliber");
            }
            for (const ItemDefinitionId &magazineId :
                 definition.compatibleMagazineDefinitionIds)
            {
                const ItemDefinition &magazine = registry.item(magazineId);
                if (definition.compatibleAmmunitionDefinitionId.has_value() &&
                    !registry.ammunitionFitsMagazine(
                        *definition.compatibleAmmunitionDefinitionId,
                        magazineId) && !retainedMagazine(definition, magazineId))
                {
                    fail("weapon legacy ammunition is incompatible with magazine");
                }
                if (!magazine.magazineUse.has_value())
                {
                    fail("weapon magazine has no caliber capability");
                }
            }
        }
    }
}
