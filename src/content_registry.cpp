#include "content_registry.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <optional>
#include <set>
#include <utility>

#include <nlohmann/json.hpp>

#include "published_content_json.h"

namespace
{
    using Json = nlohmann::json;

    [[noreturn]]
    void fail(const std::string &message)
    {
        throw ContentRegistryError{message};
    }

    const Json &requiredObject(
        const Json &parent,
        std::string_view field)
    {
        const Json &value = parent.at(std::string{field});
        if (!value.is_object())
        {
            fail(std::string{field} + " must be an object");
        }
        return value;
    }

    const Json &requiredArray(
        const Json &parent,
        std::string_view field)
    {
        const Json &value = parent.at(std::string{field});
        if (!value.is_array())
        {
            fail(std::string{field} + " must be an array");
        }
        return value;
    }

    std::string requiredString(
        const Json &parent,
        std::string_view field)
    {
        const Json &value = parent.at(std::string{field});
        if (!value.is_string())
        {
            fail(std::string{field} + " must be a string");
        }

        std::string result = value.get<std::string>();
        if (result.empty())
        {
            fail(std::string{field} + " must not be empty");
        }
        return result;
    }

    bool requiredBool(
        const Json &parent,
        std::string_view field)
    {
        const Json &value = parent.at(std::string{field});
        if (!value.is_boolean())
        {
            fail(std::string{field} + " must be a boolean");
        }
        return value.get<bool>();
    }

    std::optional<std::string> optionalString(
        const Json &parent,
        std::string_view field)
    {
        const auto found = parent.find(std::string{field});
        if (found == parent.end())
        {
            return std::nullopt;
        }
        if (!found->is_string() || found->get<std::string>().empty())
        {
            fail(std::string{field} + " must be a non-empty string");
        }
        return found->get<std::string>();
    }

    std::uint32_t optionalUint(
        const Json &parent,
        std::string_view field)
    {
        const auto found = parent.find(std::string{field});
        if (found == parent.end())
        {
            return 0;
        }
        if ((!found->is_number_unsigned() && !found->is_number_integer()) ||
            found->get<std::int64_t>() < 0 ||
            static_cast<std::uint64_t>(found->get<std::int64_t>()) >
                std::numeric_limits<std::uint32_t>::max())
        {
            fail(std::string{field} + " must be a uint32");
        }
        return static_cast<std::uint32_t>(found->get<std::uint64_t>());
    }

    std::uint32_t requiredPositiveUint(
        const Json &parent,
        std::string_view field)
    {
        const Json &value = parent.at(std::string{field});
        if (!value.is_number_unsigned() &&
            !value.is_number_integer())
        {
            fail(std::string{field} + " must be an integer");
        }

        const std::int64_t signedValue = value.get<std::int64_t>();
        if (signedValue <= 0 ||
            static_cast<std::uint64_t>(signedValue) >
                std::numeric_limits<std::uint32_t>::max())
        {
            fail(std::string{field} + " must be a positive uint32");
        }
        return static_cast<std::uint32_t>(signedValue);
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

    BaseResidentProfession parseResidentProfession(
        const Json &parent,
        std::string_view field)
    {
        const std::string value = requiredString(parent, field);
        if (value == "general")
            return BaseResidentProfession::General;
        if (value == "medical")
            return BaseResidentProfession::Medical;
        if (value == "engineering")
            return BaseResidentProfession::Engineering;
        if (value == "combat")
            return BaseResidentProfession::Combat;
        fail(std::string{field} + " is not a supported resident profession");
    }

    BaseSupplyCategory parseBaseSupplyCategory(
        const Json &parent,
        std::string_view field)
    {
        const std::string value = requiredString(parent, field);
        if (value == "food")
            return BaseSupplyCategory::Food;
        if (value == "hygiene" || value == "medical")
            return BaseSupplyCategory::Medical;
        if (value == "morale" || value == "recreation")
            return BaseSupplyCategory::Recreation;
        if (value == "security")
            return BaseSupplyCategory::Security;
        fail(std::string{field} + " is not a supported Base supply category");
    }

    RaidDistrictKind parseRaidDistrictKind(
        const Json &parent,
        std::string_view field)
    {
        const std::string value = requiredString(parent, field);
        if (value == "industrial")
            return RaidDistrictKind::Industrial;
        if (value == "logistics")
            return RaidDistrictKind::Logistics;
        if (value == "highway")
            return RaidDistrictKind::Highway;
        if (value == "open_ground")
            return RaidDistrictKind::OpenGround;
        if (value == "greenbelt")
            return RaidDistrictKind::Greenbelt;
        if (value == "roadside_service")
            return RaidDistrictKind::RoadsideService;
        fail(std::string{field} + " is not a supported Raid district kind");
    }

    RaidResourcePointKind parseRaidResourcePointKind(
        const Json &parent,
        std::string_view field)
    {
        const std::string value = requiredString(parent, field);
        if (value == "ordinary")
            return RaidResourcePointKind::Ordinary;
        if (value == "high_value")
            return RaidResourcePointKind::HighValue;
        if (value == "landmark_specific")
            return RaidResourcePointKind::LandmarkSpecific;
        fail(std::string{field} + " is not a supported Raid resource point kind");
    }

    RaidEncounterKind parseRaidEncounterKind(
        const Json &parent,
        std::string_view field)
    {
        const std::string value = requiredString(parent, field);
        if (value == "patrol")
            return RaidEncounterKind::Patrol;
        if (value == "guard")
            return RaidEncounterKind::Guard;
        if (value == "ambush")
            return RaidEncounterKind::Ambush;
        fail(std::string{field} + " is not a supported Raid encounter kind");
    }

    int requiredPositiveInt(
        const Json &parent,
        std::string_view field)
    {
        const std::uint32_t value =
            requiredPositiveUint(parent, field);
        if (value > static_cast<std::uint32_t>(
                        std::numeric_limits<int>::max()))
        {
            fail(std::string{field} + " exceeds int range");
        }
        return static_cast<int>(value);
    }

    std::int32_t requiredSignedInt(
        const Json &parent,
        std::string_view field)
    {
        const Json &value = parent.at(std::string{field});
        if (!value.is_number_integer())
        {
            fail(std::string{field} + " must be an integer");
        }
        const std::int64_t parsed = value.get<std::int64_t>();
        if (parsed < std::numeric_limits<std::int32_t>::min() ||
            parsed > std::numeric_limits<std::int32_t>::max())
        {
            fail(std::string{field} + " exceeds int32 range");
        }
        return static_cast<std::int32_t>(parsed);
    }

    float requiredFiniteFloat(
        const Json &parent,
        std::string_view field,
        bool mustBePositive = false)
    {
        const Json &value = parent.at(std::string{field});
        if (!value.is_number())
        {
            fail(std::string{field} + " must be numeric");
        }

        const double parsed = value.get<double>();
        if (!std::isfinite(parsed) ||
            parsed < -std::numeric_limits<float>::max() ||
            parsed > std::numeric_limits<float>::max() ||
            (mustBePositive && parsed <= 0.0))
        {
            fail(std::string{field} + " is outside its valid range");
        }
        return static_cast<float>(parsed);
    }

    Vec2 parseVec2(
        const Json &parent,
        std::string_view field)
    {
        const Json &object = requiredObject(parent, field);
        return Vec2{
            requiredFiniteFloat(object, "x"),
            requiredFiniteFloat(object, "y")};
    }

    ContentGridSize parseGridSize(
        const Json &parent,
        std::string_view field)
    {
        const Json &object = requiredObject(parent, field);
        return ContentGridSize{
            requiredPositiveInt(object, "width"),
            requiredPositiveInt(object, "height")};
    }

    ContentRect parseRect(
        const Json &parent,
        std::string_view field)
    {
        const Json &object = requiredObject(parent, field);
        const Vec2 position = parseVec2(object, "position");
        const Vec2 size = parseVec2(object, "size");
        if (size.x <= 0.0F || size.y <= 0.0F)
        {
            fail(std::string{field} + " size must be positive");
        }
        return ContentRect{position, size};
    }

    bool hasPrefix(
        std::string_view value,
        std::string_view prefix) noexcept
    {
        return value.starts_with(prefix);
    }

    bool safeResourcePath(std::string_view path) noexcept
    {
        return !path.empty() &&
               path.front() != '/' &&
               path.find('\\') == std::string_view::npos &&
               path.find("..") == std::string_view::npos &&
               path.find(':') == std::string_view::npos;
    }

    void requirePublishedResource(
        const std::set<std::string> &resources,
        const std::string &path,
        std::string_view owner)
    {
        if (!safeResourcePath(path) ||
            !resources.contains(path))
        {
            fail(std::string{owner} +
                 " references an unpublished resource: " +
                 path);
        }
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

    bool pointInside(
        Vec2 point,
        const ContentRect &bounds) noexcept
    {
        return point.x >= bounds.position.x &&
               point.y >= bounds.position.y &&
               point.x <= bounds.position.x + bounds.size.x &&
               point.y <= bounds.position.y + bounds.size.y;
    }

    bool rectInside(
        const ContentRect &inner,
        const ContentRect &outer) noexcept
    {
        return inner.position.x >= outer.position.x &&
               inner.position.y >= outer.position.y &&
               inner.position.x + inner.size.x <=
                   outer.position.x + outer.size.x &&
               inner.position.y + inner.size.y <=
                   outer.position.y + outer.size.y;
    }

    bool rectsOverlap(
        const ContentRect &first,
        const ContentRect &second) noexcept
    {
        return first.position.x < second.position.x + second.size.x &&
               first.position.x + first.size.x > second.position.x &&
               first.position.y < second.position.y + second.size.y &&
               first.position.y + first.size.y > second.position.y;
    }

    template <typename Id, typename Definition>
    const Definition &lookup(
        const std::map<Id, std::size_t> &index,
        const std::vector<Definition> &definitions,
        const Id &id,
        std::string_view kind)
    {
        const auto found = index.find(id);
        if (found == index.end())
        {
            throw std::out_of_range{
                std::string{kind} + " definition was not found"};
        }
        return definitions[found->second];
    }
}

const RaidSpaceDefinitionId &outdoorRaidSpaceId()
{
    static const RaidSpaceDefinitionId id{"raid_space.outdoor"};
    return id;
}

ContentRegistry ContentRegistry::fromJson(
    std::string_view jsonText)
{
    try
    {
        const Json root = Json::parse(
            jsonText.begin(),
            jsonText.end());
        if (!root.is_object())
        {
            fail("content root must be an object");
        }

        if (requiredPositiveUint(root, "schema_version") != 1U)
        {
            fail("unsupported content schema version");
        }

        ContentRegistry registry;
        registry.contentVersion_ =
            requiredString(root, "content_version");
        const bool requiresEnemyDefinitionReferences =
            registry.contentVersion_ == "enemy-combat-contract-content-60" ||
            registry.contentVersion_ == "base-fortification-foundation-content-61" ||
            registry.contentVersion_ == "hospital-raid-theme-content-62" ||
            registry.contentVersion_ == "weapon-components-content-63" ||
            (registry.contentVersion_ == "raid-armored-infected-content-64" || registry.contentVersion_ == "weapon-flashlight-battery-content-65" || registry.contentVersion_ == "quick-melee-self-defense-content-66" || registry.contentVersion_ == "raid-noise-decoy-content-67" || registry.contentVersion_ == "ui-unified-chest-rig-content-68" || registry.contentVersion_ == "raid-credential-extraction-content-69" || registry.contentVersion_ == "base-field-medical-supplies-content-70" || registry.contentVersion_ == "weapon-suppressor-acoustics-content-71" || registry.contentVersion_ == "raid-fragmentation-grenade-content-72" || runnerCompatibleContent(registry.contentVersion_));

        if (root.contains("fortifications"))
        {
            for (const auto &value : requiredArray(root, "fortifications"))
            {
                FortificationDefinition definition{
                    FortificationDefinitionId{requiredString(value, "id")},
                    requiredString(value, "display_name"),
                    requiredPositiveUint(value, "maximum_durability"),
                    requiredPositiveUint(value, "build_material_units"),
                    requiredPositiveUint(value, "repair_per_material_unit"),
                    value.at("length").get<float>(), value.at("depth").get<float>()};
                if (definition.id != kWoodBarricadeDefinition ||
                    definition.maximumDurability > 10000 || definition.buildMaterialUnits > 10000 ||
                    definition.repairPerMaterialUnit > definition.maximumDurability ||
                    !std::isfinite(definition.length) || !std::isfinite(definition.depth) ||
                    definition.length < 32 || definition.length > 240 ||
                    definition.depth < 16 || definition.depth > 80 ||
                    !registry.fortifications_.emplace(definition.id, definition).second)
                    fail("invalid or duplicate fortification definition");
            }
        }
        if ((registry.contentVersion_ == "base-fortification-foundation-content-61" ||
             registry.contentVersion_ == "hospital-raid-theme-content-62" ||
             registry.contentVersion_ == "weapon-components-content-63" ||
             (registry.contentVersion_ == "raid-armored-infected-content-64" || registry.contentVersion_ == "weapon-flashlight-battery-content-65" || registry.contentVersion_ == "quick-melee-self-defense-content-66" || registry.contentVersion_ == "raid-noise-decoy-content-67" || registry.contentVersion_ == "ui-unified-chest-rig-content-68" || registry.contentVersion_ == "raid-credential-extraction-content-69" || registry.contentVersion_ == "base-field-medical-supplies-content-70" || registry.contentVersion_ == "weapon-suppressor-acoustics-content-71" || registry.contentVersion_ == "raid-fragmentation-grenade-content-72" || runnerCompatibleContent(registry.contentVersion_))) &&
            !registry.fortifications_.contains(kWoodBarricadeDefinition))
            fail("wood barricade definition is required by content 61");

        // Legacy content keeps its inline spawn values. Current published
        // content has one authoritative definition for ordinary infected.
        if (root.contains("enemy_combat_definitions"))
        {
            for (const Json &value : requiredArray(root, "enemy_combat_definitions"))
            {
                EnemyCombatDefinition definition{
                    EnemyCombatDefinitionId{requiredString(value, "id")},
                    requiredPositiveInt(value, "maximum_health")};
                if (value.contains("torso_armor"))
                {
                    const auto &armor = requiredObject(value, "torso_armor");
                    definition.torsoArmor = EnemyArmorState{
                        requiredPositiveInt(armor, "protection_requirement"),
                        requiredPositiveUint(armor, "durability"),
                        requiredPositiveUint(armor, "durability_loss_basis_points")};
                    if (!definition.torsoArmor->valid()) fail("invalid enemy torso armor");
                }
                if (value.contains("movement"))
                {
                    const auto &movement = requiredObject(value, "movement");
                    EnemyMovementProfile profile{
                        requiredFiniteFloat(movement, "normal_move_speed", true),
                        std::nullopt, kStandardInfectedAttackProfileVersion};
                    const auto &pursuit = movement.at("visible_pursuit_move_speed");
                    if (!pursuit.is_null())
                        profile.visiblePursuitMoveSpeed = requiredFiniteFloat(
                            movement, "visible_pursuit_move_speed", true);
                    const auto attackProfile = requiredString(movement, "attack_profile");
                    if (attackProfile == kLowLungeInfectedAttackProfileId)
                        profile.attackProfileVersion = kLowLungeInfectedAttackProfileVersion;
                    else if (attackProfile != kStandardInfectedAttackProfileId)
                        fail("unknown enemy attack profile");
                    const auto kind = enemyVariantKindFromDefinitionId(definition.id.value());
                    if (!kind || !validEnemyVariantSnapshot({*kind, profile}))
                        fail("invalid versioned enemy movement profile");
                    definition.movement = profile;
                }
                if (definition.id == EnemyCombatDefinitionId{"enemy.infected.runner"} &&
                    (definition.maximumHealth != 8 || definition.torsoArmor ||
                     definition.movement != std::optional{runnerEnemyVariantSnapshot().movement}))
                    fail("invalid runner combat definition");
                if (definition.id == kHospitalLowLungeEnemyId &&
                    (definition.maximumHealth != 12 || definition.torsoArmor ||
                     definition.movement != std::optional{lowLungeEnemyVariantSnapshot().movement}))
                    fail("invalid hospital low-lunge combat definition");
                if (!hasPrefix(definition.id.value(), "enemy.") ||
                    !registry.enemyCombatDefinitions_.emplace(definition.id, definition).second)
                    fail("invalid or duplicate enemy combat definition ID");
            }
            if (!registry.enemyCombatDefinitions_.contains(ordinaryInfectedDefinitionId()))
                fail("ordinary infected combat definition is required");
            if (runnerCompatibleContent(registry.contentVersion_) &&
                !registry.enemyCombatDefinitions_.contains(EnemyCombatDefinitionId{"enemy.infected.runner"}))
                fail("runner combat definition is required by content 73");
            if (supportsRaidFractureContent(registry.contentVersion()) &&
                !registry.enemyCombatDefinitions_.contains(kHospitalLowLungeEnemyId))
                fail("hospital low-lunge combat definition is required by content 90");
        }
        else
        {
            if (requiresEnemyDefinitionReferences)
                fail("enemy combat definitions are required by content 60");
            registry.enemyCombatDefinitions_.emplace(
                ordinaryInfectedDefinitionId(),
                EnemyCombatDefinition{ordinaryInfectedDefinitionId(), 12});
        }
        const auto enemyMaximumHealth = [&](const Json &value)
        {
            if (const auto id = optionalString(value, "enemy_combat_definition"))
            {
                if (value.contains("maximum_health"))
                    fail("enemy spawn cannot override its combat definition");
                const auto found = registry.enemyCombatDefinitions_.find(EnemyCombatDefinitionId{*id});
                if (found == registry.enemyCombatDefinitions_.end())
                    fail("unknown enemy combat definition");
                return found->second.maximumHealth;
            }
            if (requiresEnemyDefinitionReferences)
                fail("current enemy spawns must reference a combat definition");
            return requiredPositiveInt(value, "maximum_health");
        };

        const Json &baseServices = requiredObject(root, "base_services");
        const Json &gunsmith = requiredObject(
            baseServices,
            "gunsmith_full_maintenance");
        registry.gunsmithFullMaintenance_ =
            GunsmithFullMaintenanceDefinition{
                requiredPositiveUint(gunsmith, "base_cost"),
                requiredPositiveUint(
                    gunsmith,
                    "current_durability_cost_per_point"),
                requiredPositiveUint(
                    gunsmith,
                    "maximum_durability_cost_per_point")};
        constexpr std::uint32_t maximumServiceUnitCost = 1000U;
        if (registry.gunsmithFullMaintenance_
                    .currentDurabilityCostPerPoint > maximumServiceUnitCost ||
            registry.gunsmithFullMaintenance_
                    .maximumDurabilityCostPerPoint > maximumServiceUnitCost)
        {
            fail("gunsmith full-maintenance definition is invalid");
        }

        const Json &playerMedical = requiredObject(
            baseServices,
            "player_medical");
        registry.playerBaseMedical_ = PlayerBaseMedicalDefinition{
            requiredPositiveUint(
                playerMedical,
                "missing_health_cost_per_point"),
            requiredPositiveUint(playerMedical, "light_bleeding_cost"),
            requiredPositiveUint(playerMedical, "heavy_bleeding_cost"),
            supportsRaidFractureContent(registry.contentVersion())
                ? requiredPositiveUint(playerMedical, "fracture_cost") : 0U};
        constexpr std::uint32_t maximumMedicalUnitCost = 10000U;
        if (registry.playerBaseMedical_.missingHealthCostPerPoint >
                maximumMedicalUnitCost ||
            registry.playerBaseMedical_.lightBleedingCost >
                maximumMedicalUnitCost ||
            registry.playerBaseMedical_.heavyBleedingCost >
                maximumMedicalUnitCost ||
            registry.playerBaseMedical_.heavyBleedingCost <
                registry.playerBaseMedical_.lightBleedingCost ||
            registry.playerBaseMedical_.fractureCost > maximumMedicalUnitCost)
        {
            fail("player Base medical definition is invalid");
        }

        const Json &residentMedical = requiredObject(
            baseServices,
            "resident_medical");
        registry.residentMedical_ = ResidentMedicalDefinition{
            requiredPositiveUint(
                residentMedical,
                "required_contribution"),
            requiredPositiveUint(
                residentMedical,
                "duration_minutes")};
        if (registry.residentMedical_.requiredContribution > 1000U ||
            registry.residentMedical_.durationMinutes > 30U * 24U * 60U)
        {
            fail("resident medical definition is invalid");
        }

        const Json &baseOperations = requiredObject(
            root,
            "base_operations");
        registry.baseOperations_ = BaseOperationsDefinition{
            requiredPositiveUint(
                baseOperations,
                "strained_below_reserve_days"),
            requiredPositiveUint(
                baseOperations,
                "supported_at_reserve_days")};
        const BaseOperationsDefinition &operations = registry.baseOperations_;
        constexpr std::uint32_t maximumReserveDays = 30U;
        if (operations.strainedBelowReserveDays <= 1U ||
            operations.strainedBelowReserveDays >=
                operations.supportedAtReserveDays ||
            operations.supportedAtReserveDays > maximumReserveDays)
        {
            fail("Base operations definition is invalid");
        }

        const Json &baseMorale = requiredObject(root, "base_morale");
        const Json &manufacturingDuration = requiredObject(
            baseMorale,
            "manufacturing_duration_percent");
        registry.baseMorale_ = BaseMoraleDefinition{
            requiredPositiveUint(baseMorale, "recovery_days_from_low"),
            requiredPositiveUint(manufacturingDuration, "low"),
            requiredPositiveUint(manufacturingDuration, "stable"),
            requiredPositiveUint(manufacturingDuration, "high"),
            requiredPositiveUint(baseMorale, "event_cycle_days")};
        const BaseMoraleDefinition &morale = registry.baseMorale_;
        if (morale.recoveryDaysFromLow > 30U ||
            morale.eventCycleDays > 30U ||
            morale.lowManufacturingDurationPercent < 100U ||
            morale.lowManufacturingDurationPercent > 150U ||
            morale.stableManufacturingDurationPercent != 100U ||
            morale.highManufacturingDurationPercent < 75U ||
            morale.highManufacturingDurationPercent > 100U ||
            morale.lowManufacturingDurationPercent <
                morale.stableManufacturingDurationPercent ||
            morale.stableManufacturingDurationPercent <
                morale.highManufacturingDurationPercent)
        {
            fail("Base morale definition is invalid");
        }
        for (const Json &eventValue : requiredArray(baseMorale, "events"))
        {
            if (!eventValue.is_object())
            {
                fail("Base community event must be an object");
            }
            BaseCommunityEventDefinition definition{
                BaseCommunityEventDefinitionId{
                    requiredString(eventValue, "id")},
                requiredString(eventValue, "display_name"),
                requiredString(eventValue, "description"),
                requiredSignedInt(eventValue, "morale_effect")};
            if (!hasPrefix(definition.id.value(), "base_event.") ||
                definition.moraleEffect == 0 ||
                definition.moraleEffect < -1 ||
                definition.moraleEffect > 1)
            {
                fail("Base community event definition is invalid");
            }
            const std::size_t index = registry.baseCommunityEvents_.size();
            if (!registry.baseCommunityEventIndex_
                     .emplace(definition.id, index)
                     .second)
            {
                fail("duplicate Base community event definition ID");
            }
            registry.baseCommunityEvents_.push_back(std::move(definition));
        }
        if (registry.baseCommunityEvents_.size() < 2U)
        {
            fail("at least two Base community events are required");
        }

        const Json &baseWorkforce = requiredObject(root, "base_workforce");
        registry.baseWorkforce_ = BaseWorkforceDefinition{
            requiredPositiveUint(
                baseWorkforce, "general_fallback_duration_percent"),
            requiredPositiveUint(
                baseWorkforce, "workshop_level_2_duration_percent"),
            requiredPositiveUint(
                baseWorkforce, "medical_level_2_duration_percent")};
        const BaseWorkforceDefinition &workforce = registry.baseWorkforce_;
        if (workforce.generalFallbackDurationPercent < 100U ||
            workforce.generalFallbackDurationPercent > 300U ||
            workforce.workshopLevel2DurationPercent < 50U ||
            workforce.workshopLevel2DurationPercent > 100U ||
            workforce.medicalLevel2DurationPercent < 50U ||
            workforce.medicalLevel2DurationPercent > 100U)
        {
            fail("Base workforce definition is invalid");
        }

        const Json &regional = requiredObject(root, "regional_operations");
        registry.regionalOperations_.initialBaseNodeId =
            RegionNodeDefinitionId{
                requiredString(regional, "initial_base_node_id")};
        registry.regionalOperations_.maximumEstablishedOutposts =
            requiredPositiveUint(
                regional, "maximum_established_outposts");
        if (registry.regionalOperations_.maximumEstablishedOutposts > 16U)
        {
            fail("regional outpost capacity is invalid");
        }
        for (const Json &nodeValue : requiredArray(regional, "nodes"))
        {
            const std::string kindName = requiredString(nodeValue, "kind");
            RegionNodeKind kind{};
            if (kindName == "base")
            {
                kind = RegionNodeKind::Base;
            }
            else if (kindName == "raid")
            {
                kind = RegionNodeKind::Raid;
            }
            else if (kindName == "outpost")
            {
                kind = RegionNodeKind::Outpost;
            }
            else
            {
                fail("regional node kind is invalid");
            }
            const std::optional<std::string> mapId = optionalString(
                nodeValue, "map_definition_id");
            RegionNodeDefinition definition{
                RegionNodeDefinitionId{requiredString(nodeValue, "id")},
                requiredString(nodeValue, "display_name"),
                kind,
                mapId.has_value()
                    ? std::optional<MapDefinitionId>{MapDefinitionId{*mapId}}
                    : std::nullopt};
            if (!hasPrefix(definition.id.value(), "region_node.") ||
                definition.displayName.empty() ||
                (definition.kind == RegionNodeKind::Raid) !=
                    definition.mapDefinitionId.has_value())
            {
                fail("regional node definition is invalid");
            }
            const std::size_t index =
                registry.regionalOperations_.nodes.size();
            if (!registry.regionNodeIndex_.emplace(
                    definition.id, index).second)
            {
                fail("duplicate regional node definition ID");
            }
            registry.regionalOperations_.nodes.push_back(
                std::move(definition));
        }
        const auto initialBase = registry.regionNodeIndex_.find(
            registry.regionalOperations_.initialBaseNodeId);
        if (initialBase == registry.regionNodeIndex_.end() ||
            registry.regionalOperations_.nodes[initialBase->second].kind !=
                RegionNodeKind::Base)
        {
            fail("regional initial Base node is invalid");
        }
        for (const Json &outpostValue :
             requiredArray(regional, "outposts"))
        {
            RegionalOutpostDefinition definition{
                RegionalOutpostDefinitionId{
                    requiredString(outpostValue, "id")},
                requiredString(outpostValue, "display_name"),
                RegionNodeDefinitionId{
                    requiredString(outpostValue, "node_id")},
                requiredBool(outpostValue, "initially_unlocked"),
                requiredPositiveUint(outpostValue, "required_staff"),
                requiredPositiveUint(
                    outpostValue, "safe_shortcut_operations"),
                MapDefinitionId{requiredString(
                    outpostValue, "restoration_map_definition_id")}};
            const auto node = registry.regionNodeIndex_.find(
                definition.nodeId);
            if (!hasPrefix(
                    definition.id.value(), "regional_outpost.") ||
                definition.displayName.empty() ||
                definition.requiredStaff > 16U ||
                definition.safeShortcutOperations > 1000U ||
                node == registry.regionNodeIndex_.end() ||
                registry.regionalOperations_.nodes[node->second].kind !=
                    RegionNodeKind::Outpost)
            {
                fail("regional outpost definition is invalid");
            }
            const std::size_t index =
                registry.regionalOperations_.outposts.size();
            if (!registry.regionalOutpostIndex_.emplace(
                    definition.id, index).second)
            {
                fail("duplicate regional outpost definition ID");
            }
            registry.regionalOperations_.outposts.push_back(
                std::move(definition));
        }
        if (registry.regionalOperations_.outposts.empty() ||
            registry.regionalOperations_.maximumEstablishedOutposts >
                registry.regionalOperations_.outposts.size())
        {
            fail("regional outpost definitions are incomplete");
        }
        for (const Json &siteValue :
             requiredArray(regional, "base_sites"))
        {
            const std::string tierName = requiredString(siteValue, "tier");
            RegionalBaseSiteTier tier{};
            if (tierName == "basic")
            {
                tier = RegionalBaseSiteTier::Basic;
            }
            else if (tierName == "mature")
            {
                tier = RegionalBaseSiteTier::Mature;
            }
            else if (tierName == "strategic")
            {
                tier = RegionalBaseSiteTier::Strategic;
            }
            else
            {
                fail("regional Base site tier is invalid");
            }
            const std::optional<std::string> clearanceMap = optionalString(
                siteValue, "clearance_map_definition_id");
            const std::optional<std::string> outpostId = optionalString(
                siteValue, "outpost_definition_id");
            RegionalBaseSiteDefinition definition{
                RegionalBaseSiteDefinitionId{
                    requiredString(siteValue, "id")},
                requiredString(siteValue, "display_name"),
                RegionNodeDefinitionId{
                    requiredString(siteValue, "node_id")},
                tier,
                requiredBool(siteValue, "initially_unlocked"),
                clearanceMap.has_value()
                    ? std::optional<MapDefinitionId>{
                          MapDefinitionId{*clearanceMap}}
                    : std::nullopt,
                outpostId.has_value()
                    ? std::optional<RegionalOutpostDefinitionId>{
                          RegionalOutpostDefinitionId{*outpostId}}
                    : std::nullopt,
                requiredString(siteValue, "advantage"),
                requiredString(siteValue, "disadvantage"),
                requiredString(siteValue, "unique_feature"),
                requiredBool(
                    siteValue, "unique_feature_initially_repaired"),
                optionalUint(
                    siteValue,
                    "unique_feature_repair_material_units"),
                optionalUint(
                    siteValue, "unique_feature_repair_minutes"),
                requiredPositiveUint(
                    siteValue,
                    "unique_feature_manufacturing_duration_percent"),
                requiredPositiveUint(
                    siteValue,
                    "daily_base_threat_units"),
                MapDefinitionId{requiredString(
                    siteValue,
                    "perimeter_sweep_map_definition_id")},
                requiredPositiveUint(
                    siteValue,
                    "perimeter_sweep_threat_reduction_units"),
                requiredPositiveUint(siteValue, "migration_minutes"),
                requiredPositiveUint(siteValue, "core_facility_slots")};
            const auto node = registry.regionNodeIndex_.find(
                definition.nodeId);
            if (!hasPrefix(
                    definition.id.value(), "regional_base_site.") ||
                definition.displayName.empty() ||
                definition.advantage.empty() ||
                definition.disadvantage.empty() ||
                definition.uniqueFeature.empty() ||
                definition.uniqueFeatureRepairMaterialUnits > 100U ||
                definition.uniqueFeatureRepairMinutes >
                    7U * 24U * 60U ||
                definition.uniqueFeatureManufacturingDurationPercent < 25U ||
                definition.uniqueFeatureManufacturingDurationPercent > 100U ||
                definition.dailyBaseThreatUnits > 20U ||
                definition.perimeterSweepThreatReductionUnits <= 20U ||
                definition.perimeterSweepThreatReductionUnits > 100U ||
                (!definition.uniqueFeatureInitiallyRepaired &&
                 (definition.uniqueFeatureRepairMaterialUnits == 0U ||
                  definition.uniqueFeatureRepairMinutes == 0U ||
                  definition.uniqueFeatureManufacturingDurationPercent ==
                      100U)) ||
                definition.migrationMinutes > 7U * 24U * 60U ||
                definition.coreFacilitySlots < 4U ||
                definition.coreFacilitySlots > 16U ||
                node == registry.regionNodeIndex_.end() ||
                registry.regionalOperations_.nodes[node->second].kind !=
                    RegionNodeKind::Base ||
                (!definition.initiallyUnlocked &&
                 (!definition.clearanceMapDefinitionId.has_value() ||
                  !definition.outpostDefinitionId.has_value())) ||
                (definition.outpostDefinitionId.has_value() &&
                 !registry.regionalOutpostIndex_.contains(
                     *definition.outpostDefinitionId)))
            {
                fail("regional Base site definition is invalid");
            }
            const std::size_t index =
                registry.regionalOperations_.baseSites.size();
            if (!registry.regionalBaseSiteIndex_.emplace(
                    definition.id, index).second)
            {
                fail("duplicate regional Base site definition ID");
            }
            registry.regionalOperations_.baseSites.push_back(
                std::move(definition));
        }
        const auto initialSite = std::find_if(
            registry.regionalOperations_.baseSites.begin(),
            registry.regionalOperations_.baseSites.end(),
            [&](const RegionalBaseSiteDefinition &site)
            {
                return site.nodeId ==
                    registry.regionalOperations_.initialBaseNodeId;
            });
        if (initialSite == registry.regionalOperations_.baseSites.end() ||
            !initialSite->initiallyUnlocked)
        {
            fail("regional initial Base site is invalid");
        }
        std::set<std::pair<RegionNodeDefinitionId, RegionNodeDefinitionId>>
            routePairs;
        for (const Json &routeValue : requiredArray(regional, "routes"))
        {
            const std::optional<std::string> requiredOutpost =
                optionalString(routeValue, "requires_online_outpost_id");
            RegionRouteDefinition definition{
                RegionRouteDefinitionId{requiredString(routeValue, "id")},
                requiredString(routeValue, "display_name"),
                RegionNodeDefinitionId{requiredString(routeValue, "from")},
                RegionNodeDefinitionId{requiredString(routeValue, "to")},
                requiredPositiveUint(routeValue, "travel_minutes"),
                requiredOutpost.has_value()
                    ? std::optional<RegionalOutpostDefinitionId>{
                          RegionalOutpostDefinitionId{*requiredOutpost}}
                    : std::nullopt};
            auto pair = std::minmax(definition.from, definition.to);
            if (!hasPrefix(definition.id.value(), "region_route.") ||
                definition.displayName.empty() ||
                definition.from == definition.to ||
                definition.travelMinutes > 7U * 24U * 60U ||
                !registry.regionNodeIndex_.contains(definition.from) ||
                !registry.regionNodeIndex_.contains(definition.to) ||
                (definition.requiredOnlineOutpostId.has_value() &&
                 !registry.regionalOutpostIndex_.contains(
                     *definition.requiredOnlineOutpostId)) ||
                !routePairs.emplace(pair.first, pair.second).second)
            {
                fail("regional route definition is invalid");
            }
            const std::size_t index =
                registry.regionalOperations_.routes.size();
            if (!registry.regionRouteIndex_.emplace(
                    definition.id, index).second)
            {
                fail("duplicate regional route definition ID");
            }
            registry.regionalOperations_.routes.push_back(
                std::move(definition));
        }

        const Json &baseConstruction = requiredObject(
            root,
            "base_construction");
        registry.maximumBaseConstructionMaterials_ = requiredPositiveUint(
            baseConstruction,
            "maximum_material_units");
        constexpr std::uint32_t maximumConstructionMaterials = 10000U;
        if (registry.maximumBaseConstructionMaterials_ >
            maximumConstructionMaterials)
        {
            fail("Base construction material capacity is invalid");
        }
        const bool hasEmergencyPower =
            supportsEmergencyPowerContent(registry.contentVersion());
        std::size_t requiredMigrationFacilities{};
        for (const Json &facilityValue :
             requiredArray(baseConstruction, "facilities"))
        {
            BaseFacilityDefinition definition{
                BaseFacilityDefinitionId{
                    requiredString(facilityValue, "id")},
                requiredString(facilityValue, "display_name"),
                requiredBool(facilityValue, "required_for_migration"),
                requiredBool(facilityValue, "initially_owned"),
                requiredBool(facilityValue, "initially_installed")};
            if (definition.id == kBaseGeneratorFacilityId)
            {
                if (!hasEmergencyPower)
                    continue;
                if (definition.requiredForMigration || definition.initiallyOwned)
                    fail("Generator facility must start unowned and be optional for migration");
            }
            if (!hasPrefix(definition.id.value(), "base_facility.") ||
                definition.displayName.empty() ||
                (definition.initiallyInstalled && !definition.initiallyOwned))
            {
                fail("Base facility definition is invalid");
            }
            requiredMigrationFacilities += definition.requiredForMigration
                ? 1U : 0U;
            const std::size_t index = registry.baseFacilities_.size();
            if (!registry.baseFacilityIndex_.emplace(
                    definition.id, index).second)
            {
                fail("duplicate Base facility definition ID");
            }
            registry.baseFacilities_.push_back(std::move(definition));
        }
        if (registry.baseFacilities_.empty() ||
            requiredMigrationFacilities != 4U ||
            (hasEmergencyPower && !registry.baseFacilityIndex_.contains(kBaseGeneratorFacilityId)))
        {
            fail("Base facility definitions are incomplete");
        }
        for (const RegionalBaseSiteDefinition &site :
             registry.regionalOperations_.baseSites)
        {
            if (site.coreFacilitySlots < requiredMigrationFacilities)
            {
                fail("regional Base site lacks migration facility slots");
            }
        }
        for (const Json &projectValue :
             requiredArray(baseConstruction, "projects"))
        {
            if (!projectValue.is_object())
            {
                fail("Base construction project must be an object");
            }
            const BaseConstructionProjectDefinitionId projectId{
                requiredString(projectValue, "id")};
            if (!hasEmergencyPower && projectId == kBaseGeneratorProjectId)
                continue;
            const std::string targetFacility = requiredString(
                projectValue, "target_facility");
            BaseFacilityUpgradeTarget target{};
            if (targetFacility == "dormitory")
            {
                target = BaseFacilityUpgradeTarget::Dormitory;
            }
            else if (targetFacility == "kitchen_water")
            {
                target = BaseFacilityUpgradeTarget::KitchenWater;
            }
            else if (targetFacility == "workshop")
            {
                target = BaseFacilityUpgradeTarget::Workshop;
            }
            else if (targetFacility == "medical")
            {
                target = BaseFacilityUpgradeTarget::Medical;
            }
            else if (targetFacility == "generator" && hasEmergencyPower)
            {
                target = BaseFacilityUpgradeTarget::Generator;
            }
            else
            {
                fail("Base construction target facility is invalid");
            }
            BaseConstructionProjectDefinition definition{
                projectId,
                requiredString(projectValue, "display_name"),
                target,
                optionalUint(projectValue, "required_level"),
                requiredPositiveUint(projectValue, "target_level"),
                requiredPositiveUint(projectValue, "material_cost"),
                requiredPositiveUint(projectValue, "worker_count"),
                requiredPositiveUint(projectValue, "duration_minutes"),
                optionalUint(projectValue, "bed_capacity_after")};
            if (!hasPrefix(definition.id.value(), "base_construction.") ||
                definition.displayName.empty() ||
                definition.targetLevel != definition.requiredLevel + 1U ||
                definition.materialCost >
                    registry.maximumBaseConstructionMaterials_ ||
                definition.workerCount > 1000U ||
                definition.durationMinutes > 30U * 24U * 60U ||
                definition.bedCapacityAfter > 1000U ||
                (definition.target == BaseFacilityUpgradeTarget::Dormitory &&
                 definition.bedCapacityAfter == 0U) ||
                (definition.target != BaseFacilityUpgradeTarget::Dormitory &&
                 definition.bedCapacityAfter != 0U))
            {
                fail("Base construction project definition is invalid");
            }
            if ((definition.target == BaseFacilityUpgradeTarget::Generator) !=
                    (definition.id == kBaseGeneratorProjectId) ||
                (definition.target == BaseFacilityUpgradeTarget::Generator &&
                 (definition.requiredLevel != 0U || definition.materialCost != 6U ||
                  definition.workerCount != 2U || definition.durationMinutes != 480U)))
            {
                fail("Generator construction project definition is invalid");
            }
            const std::size_t index =
                registry.baseConstructionProjects_.size();
            if (!registry.baseConstructionProjectIndex_
                     .emplace(definition.id, index)
                     .second)
            {
                fail("duplicate Base construction project definition ID");
            }
            registry.baseConstructionProjects_.push_back(
                std::move(definition));
        }
        if (registry.baseConstructionProjects_.empty())
        {
            fail("at least one Base construction project is required");
        }
        if (hasEmergencyPower &&
            !registry.baseConstructionProjectIndex_.contains(kBaseGeneratorProjectId))
        {
            fail("Generator construction project is missing");
        }

        std::set<std::string> resources;
        for (const Json &resourceValue :
             requiredArray(root, "published_resources"))
        {
            if (!resourceValue.is_string())
            {
                fail("published resource must be a string");
            }
            std::string resource =
                resourceValue.get<std::string>();
            if (!safeResourcePath(resource) ||
                !resources.insert(resource).second)
            {
                fail("published resource is invalid or duplicated: " +
                     resource);
            }
            registry.publishedResources_.push_back(
                std::move(resource));
        }

        for (const Json &caliberValue : requiredArray(root, "calibers"))
        {
            if (!caliberValue.is_object())
            {
                fail("caliber definition must be an object");
            }
            CaliberDefinition definition{
                CaliberDefinitionId{requiredString(caliberValue, "id")},
                requiredString(caliberValue, "display_name")};
            if (!hasPrefix(definition.id.value(), "caliber.") ||
                definition.displayName.empty())
            {
                fail("caliber definition is invalid");
            }
            const std::size_t index = registry.calibers_.size();
            if (!registry.caliberIndex_.emplace(definition.id, index).second)
            {
                fail("duplicate caliber definition ID");
            }
            registry.calibers_.push_back(std::move(definition));
        }
        if (registry.calibers_.empty())
        {
            fail("at least one caliber definition is required");
        }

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
            if (definition.weaponUse) definition.visualRecoilFamily = parseVisualRecoilFamily(itemValue);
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
                    (component.slot != WeaponComponentSlot::Muzzle && acoustics != WeaponAcousticsDefinition{}))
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
                    definition.compatibleMagazineDefinitionIds.empty() ||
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
                    definition.compatibleMagazineDefinitionIds.empty() ||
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
                [&registry](const std::optional<ItemDefinitionId> &id)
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
                for (const ItemDefinitionId &magazineId :
                     definition.compatibleMagazineDefinitionIds)
                {
                    const ItemDefinition &magazine = registry.item(magazineId);
                    if (definition.compatibleAmmunitionDefinitionId.has_value() &&
                        !registry.ammunitionFitsMagazine(
                            *definition.compatibleAmmunitionDefinitionId,
                            magazineId))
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

        const Json &basePriorities = requiredObject(
            root,
            "base_priorities");
        registry.basePriorityCycleMinutes_ = requiredPositiveUint(
            basePriorities,
            "cycle_minutes");
        constexpr std::uint32_t maximumPriorityCycleMinutes =
            30U * 24U * 60U;
        if (registry.basePriorityCycleMinutes_ >
            maximumPriorityCycleMinutes)
        {
            fail("Base priority cycle is outside its valid range");
        }
        for (const Json &tierValue :
             requiredArray(basePriorities, "population_tiers"))
        {
            if (!tierValue.is_object())
            {
                fail("Base priority population tier must be an object");
            }
            BasePriorityPopulationTier tier{
                optionalUint(tierValue, "minimum_population"),
                requiredPositiveUint(tierValue, "wish_count")};
            if (tier.wishCount > 3U ||
                (!registry.basePriorityPopulationTiers_.empty() &&
                 tier.minimumPopulation <= registry
                     .basePriorityPopulationTiers_.back()
                     .minimumPopulation))
            {
                fail("Base priority population tiers are invalid");
            }
            registry.basePriorityPopulationTiers_.push_back(tier);
        }
        if (registry.basePriorityPopulationTiers_.empty() ||
            registry.basePriorityPopulationTiers_.front()
                    .minimumPopulation != 0U)
        {
            fail("Base priority population tiers must start at zero");
        }
        for (const Json &priorityValue :
             requiredArray(basePriorities, "requests"))
        {
            if (!priorityValue.is_object())
            {
                fail("Base priority definition must be an object");
            }
            BasePriorityDefinition definition{
                BasePriorityDefinitionId{
                    requiredString(priorityValue, "id")},
                requiredString(priorityValue, "display_name"),
                parseBaseSupplyCategory(priorityValue, "category"),
                requiredPositiveUint(priorityValue, "required_contribution"),
                requiredString(priorityValue, "source_hint")};
            if (!hasPrefix(definition.id.value(), "base_priority."))
            {
                fail("Base priority definition ID must use its namespace");
            }
            if (definition.requiredContribution > 100U)
            {
                fail("Base priority contribution requirement is invalid");
            }
            const std::size_t index = registry.basePriorities_.size();
            if (!registry.basePriorityIndex_
                     .emplace(definition.id, index)
                     .second)
            {
                fail("duplicate Base priority definition ID");
            }
            registry.basePriorities_.push_back(std::move(definition));
        }
        if (registry.basePriorities_.empty())
        {
            fail("at least one Base priority definition is required");
        }
        for (const BasePriorityDefinition &priority :
             registry.basePriorities_)
        {
            const bool hasContributor = std::any_of(
                registry.items_.begin(),
                registry.items_.end(),
                [&priority](const ItemDefinition &item)
                {
                    if (!item.baseContribution.has_value())
                        return false;
                    const BaseResourceBundle &value =
                        *item.baseContribution;
                    switch (priority.category)
                    {
                    case BaseSupplyCategory::Food:
                        return value.food > 0U;
                    case BaseSupplyCategory::Medical:
                        return value.hygiene > 0U;
                    case BaseSupplyCategory::Recreation:
                        return value.morale > 0U;
                    case BaseSupplyCategory::Security:
                        return value.security > 0U;
                    }
                    return false;
                });
            if (!hasContributor)
            {
                fail("Base priority category has no contributing item");
            }
        }

        const Json &baseManufacturing = requiredObject(
            root,
            "base_manufacturing");
        for (const Json &recipeValue :
             requiredArray(baseManufacturing, "recipes"))
        {
            if (!recipeValue.is_object())
            {
                fail("Base manufacturing recipe must be an object");
            }
            BaseManufacturingRecipeDefinition definition;
            definition.id = BaseManufacturingRecipeDefinitionId{
                requiredString(recipeValue, "id")};
            definition.displayName = requiredString(
                recipeValue, "display_name");
            definition.workerCount = requiredPositiveUint(
                recipeValue, "worker_count");
            definition.durationMinutes = requiredPositiveUint(
                recipeValue, "duration_minutes");
            if (!hasPrefix(definition.id.value(), "base_manufacturing.") ||
                definition.id == kArmorRepairResearchId ||
                definition.displayName.empty() ||
                definition.workerCount > 1000U ||
                definition.durationMinutes > 30U * 24U * 60U)
            {
                fail("Base manufacturing recipe definition is invalid");
            }

            std::set<ItemDefinitionId> inputIds;
            for (const Json &inputValue :
                 requiredArray(recipeValue, "inputs"))
            {
                if (!inputValue.is_object())
                {
                    fail("Base manufacturing input must be an object");
                }
                BaseManufacturingInputDefinition input{
                    ItemDefinitionId{requiredString(inputValue, "item")},
                    requiredPositiveUint(inputValue, "quantity")};
                const ItemDefinition &item = registry.item(
                    input.itemDefinitionId);
                const bool quantityAllowed = definition.id == kFreightBreachRecipeId
                    ? (input.itemDefinitionId.value() == "item.loot.scrap_parts" && input.quantity == 2U) ||
                      (input.itemDefinitionId.value() == "item.loot.industrial_fasteners" && input.quantity == 1U)
                    : input.quantity == 1U && item.maxStackSize == 1U;
                if (!inputIds.insert(input.itemDefinitionId).second ||
                    !quantityAllowed ||
                    !item.containerCompartments.empty())
                {
                    fail("Base manufacturing input contract is invalid");
                }
                definition.inputs.push_back(std::move(input));
            }
            if (definition.inputs.empty())
            {
                fail("Base manufacturing recipe requires an input");
            }

            const Json &output = requiredObject(recipeValue, "output");
            definition.outputItemDefinitionId = ItemDefinitionId{
                requiredString(output, "item")};
            definition.outputQuantity = requiredPositiveUint(
                output, "quantity");
            const ItemDefinition &outputItem = registry.item(
                definition.outputItemDefinitionId);
            if (definition.outputQuantity > outputItem.maxStackSize)
            {
                fail("Base manufacturing output quantity is invalid");
            }

            std::uint64_t inputRecycleValue{};
            for (const BaseManufacturingInputDefinition &input :
                 definition.inputs)
            {
                inputRecycleValue +=
                    static_cast<std::uint64_t>(
                        registry.item(input.itemDefinitionId)
                            .marketRecyclePrice) *
                    input.quantity;
            }
            const std::uint64_t outputRecycleValue =
                static_cast<std::uint64_t>(
                    outputItem.marketRecyclePrice) *
                definition.outputQuantity;
            if (outputRecycleValue > inputRecycleValue)
            {
                fail("Base manufacturing recipe creates recycle value");
            }

            const std::size_t index =
                registry.baseManufacturingRecipes_.size();
            if (!registry.baseManufacturingRecipeIndex_
                     .emplace(definition.id, index)
                     .second)
            {
                fail("duplicate Base manufacturing recipe ID");
            }
            registry.baseManufacturingRecipes_.push_back(
                std::move(definition));
        }
        if (registry.baseManufacturingRecipes_.empty())
        {
            fail("at least one Base manufacturing recipe is required");
        }

        for (const Json &lootValue :
             requiredArray(root, "loot_tables"))
        {
            if (!lootValue.is_object())
            {
                fail("loot table definition must be an object");
            }

            LootTableDefinition definition;
            definition.id = LootTableDefinitionId{
                requiredString(lootValue, "id")};
            if (!hasPrefix(definition.id.value(), "loot."))
            {
                fail("loot table ID must use the loot namespace");
            }
            definition.rollCount =
                requiredPositiveUint(lootValue, "roll_count");

            const auto readEntries = [&](const char *key, std::vector<LootContentEntry> &entries)
            {
                std::uint64_t totalWeight{};
                for (const Json &entryValue :
                     requiredArray(lootValue, key))
                {
                    const ItemDefinitionId itemId{
                        requiredString(entryValue, "item")};
                    const auto itemIndex = registry.itemIndex_.find(itemId);
                    if (itemIndex == registry.itemIndex_.end())
                    {
                        fail("loot table references an unknown item");
                    }

                    LootContentEntry entry{
                        itemId,
                        requiredPositiveUint(entryValue, "weight"),
                        requiredPositiveUint(entryValue, "minimum_quantity"),
                        requiredPositiveUint(entryValue, "maximum_quantity")};
                    const ItemDefinition &item =
                        registry.items_[itemIndex->second];
                    if (entry.minimumQuantity > entry.maximumQuantity ||
                        entry.maximumQuantity > item.maxStackSize)
                    {
                        fail("loot entry violates its item definition");
                    }

                    totalWeight += entry.weight;
                    if (totalWeight >
                        std::numeric_limits<std::uint32_t>::max())
                    {
                        fail("loot table weight exceeds uint32 range");
                    }
                    entries.push_back(std::move(entry));
                }

                if (entries.empty())
                {
                    fail("loot table must contain at least one entry");
                }
            };
            readEntries("entries", definition.entries);
            if (lootValue.contains("legacy_gunsmith_entries")) {
                readEntries("legacy_gunsmith_entries", definition.legacyGunsmithEntries);
                if (registry.contentVersion_ != kGunsmithFirstBatchContentVersion)
                    definition.entries = std::move(definition.legacyGunsmithEntries);
            }

            const std::size_t index = registry.lootTables_.size();
            if (!registry.lootTableIndex_
                     .emplace(definition.id, index)
                     .second)
            {
                fail("duplicate loot table definition ID");
            }
            registry.lootTables_.push_back(std::move(definition));
        }

        for (const Json &deploymentValue :
             requiredArray(root, "enemy_deployments"))
        {
            if (!deploymentValue.is_object())
            {
                fail("enemy deployment must be an object");
            }

            EnemyDeploymentDefinition definition;
            definition.id = EnemyDeploymentDefinitionId{
                requiredString(deploymentValue, "id")};
            if (!hasPrefix(
                    definition.id.value(),
                    "enemy_deployment."))
            {
                fail("enemy deployment ID uses the wrong namespace");
            }

            for (const Json &enemyValue :
                 requiredArray(deploymentValue, "enemies"))
            {
                const Vec2 size = parseVec2(enemyValue, "size");
                if (size.x <= 0.0F || size.y <= 0.0F)
                {
                    fail("enemy size must be positive");
                }
                definition.enemies.push_back(
                    EnemySpawnDefinition{
                        parseVec2(enemyValue, "position"),
                        size,
                        enemyMaximumHealth(enemyValue)});
            }

            if (definition.enemies.empty())
            {
                fail("enemy deployment must contain at least one enemy");
            }

            const std::size_t index =
                registry.enemyDeployments_.size();
            if (!registry.enemyDeploymentIndex_
                     .emplace(definition.id, index)
                     .second)
            {
                fail("duplicate enemy deployment definition ID");
            }
            registry.enemyDeployments_.push_back(
                std::move(definition));
        }

        std::set<RescueDefinitionId> rescueDefinitionIds;
        std::set<RaidExtractionPermissionDefinitionId> extractionPermissionIds;
        std::set<std::string> investigationPointIds;
        std::set<RaidSpaceDefinitionId> raidSpaceDefinitionIds{
            outdoorRaidSpaceId()};
        for (const Json &mapValue :
             requiredArray(root, "maps"))
        {
            if (!mapValue.is_object())
            {
                fail("map definition must be an object");
            }

            MapDefinition definition;
            definition.id = MapDefinitionId{
                requiredString(mapValue, "id")};
            if (!hasPrefix(definition.id.value(), "map."))
            {
                fail("map definition ID must use the map namespace");
            }

            definition.displayName =
                requiredString(mapValue, "display_name");
            definition.routeProfile =
                requiredString(mapValue, "route_profile");
            if (definition.displayName.empty() ||
                definition.routeProfile.empty())
            {
                fail("map display metadata must not be empty");
            }

            if (mapValue.contains("procedural_outdoor"))
            {
                const Json &procedural =
                    requiredObject(mapValue, "procedural_outdoor");
                auto &value = definition.proceduralOutdoor;
                value.enabled = true;
                value.roadNetworkV1 = procedural.value("road_network_v1", false);
                value.layoutVersion =
                    requiredPositiveUint(procedural, "layout_version");
                value.columns = requiredPositiveUint(procedural, "columns");
                value.rows = requiredPositiveUint(procedural, "rows");
                value.districtColumns =
                    requiredPositiveUint(procedural, "district_columns");
                value.districtRows =
                    requiredPositiveUint(procedural, "district_rows");
                value.chunkSizeCells =
                    requiredPositiveUint(procedural, "chunk_size_cells");
                value.minimumBranchRoads = requiredPositiveUint(
                    procedural, "minimum_branch_roads");
                value.maximumBranchRoads = requiredPositiveUint(
                    procedural, "maximum_branch_roads");
                value.minimumBlockers =
                    requiredPositiveUint(procedural, "minimum_blockers");
                value.maximumBlockers =
                    requiredPositiveUint(procedural, "maximum_blockers");
                value.minimumDecorativeProps = requiredPositiveUint(
                    procedural, "minimum_decorative_props");
                value.maximumDecorativeProps = requiredPositiveUint(
                    procedural, "maximum_decorative_props");
                value.minimumRoadObstacles = requiredPositiveUint(
                    procedural, "minimum_road_obstacles");
                value.maximumRoadObstacles = requiredPositiveUint(
                    procedural, "maximum_road_obstacles");
                value.minimumPuddlePatches = requiredPositiveUint(
                    procedural, "minimum_puddle_patches");
                value.maximumPuddlePatches = requiredPositiveUint(
                    procedural, "maximum_puddle_patches");
                value.minimumInitialEnemies = optionalUint(
                    procedural, "minimum_initial_enemies");
                value.maximumInitialEnemies = optionalUint(
                    procedural, "maximum_initial_enemies");
                value.minimumEnemySpawnDistance = requiredFiniteFloat(
                    procedural, "minimum_enemy_spawn_distance", true);
                value.maximumAttempts =
                    requiredPositiveUint(procedural, "maximum_attempts");
                value.anchorClearanceCells =
                    optionalUint(procedural, "anchor_clearance_cells");
                std::set<std::string> districtIds;
                std::uint32_t districtInstances{};
                for (const Json &district :
                     requiredArray(procedural, "district_archetypes"))
                {
                    RaidDistrictArchetypeDefinition archetype;
                    archetype.id = requiredString(district, "id");
                    archetype.displayName =
                        requiredString(district, "display_name");
                    archetype.kind = parseRaidDistrictKind(district, "kind");
                    archetype.instanceCount =
                        requiredPositiveUint(district, "instance_count");
                    if (!districtIds.insert(archetype.id).second ||
                        archetype.instanceCount > 4U)
                    {
                        fail("procedural district archetype is invalid");
                    }
                    districtInstances += archetype.instanceCount;
                    value.districtArchetypes.push_back(std::move(archetype));
                }
                std::set<std::string> landmarkIds;
                if (procedural.contains("anchor_district_kinds"))
                {
                    const auto &constraints = requiredObject(procedural, "anchor_district_kinds");
                    const std::set<std::string> allowedRoles{
                        "player_spawn", "normal_extraction", "emergency_extraction",
                        "conditional_extraction", "high_risk_control", "advanced_resource", "rescue"};
                    for (const auto &[role, kinds] : constraints.items())
                    {
                        if (!allowedRoles.contains(role) || !kinds.is_array() || kinds.empty())
                            fail("invalid thematic anchor district constraint");
                        auto &allowed = value.anchorDistrictKinds[role];
                        for (const auto &kind : kinds)
                        {
                            const auto parsed = parseRaidDistrictKind(Json{{"kind", kind}}, "kind");
                            if (std::find(allowed.begin(), allowed.end(), parsed) != allowed.end() ||
                                std::none_of(value.districtArchetypes.begin(), value.districtArchetypes.end(),
                                    [&](const auto &district) { return district.kind == parsed; }))
                                fail("thematic anchor refers to a missing or duplicate district kind");
                            allowed.push_back(parsed);
                        }
                    }
                }
                for (const Json &landmark :
                     requiredArray(procedural, "landmark_templates"))
                {
                    RaidLandmarkTemplateDefinition landmarkDefinition;
                    landmarkDefinition.id = requiredString(landmark, "id");
                    landmarkDefinition.displayName =
                        requiredString(landmark, "display_name");
                    landmarkDefinition.districtKind =
                        parseRaidDistrictKind(landmark, "district_kind");
                    landmarkDefinition.footprintCells =
                        parseVec2(landmark, "footprint_cells");
                    if (!landmarkIds.insert(landmarkDefinition.id).second ||
                        landmarkDefinition.footprintCells.x < 4.0F ||
                        landmarkDefinition.footprintCells.y < 4.0F ||
                        landmarkDefinition.footprintCells.x > 24.0F ||
                        landmarkDefinition.footprintCells.y > 24.0F)
                    {
                        fail("procedural landmark template is invalid");
                    }
                    if (landmark.contains("structures"))
                    {
                        const auto &structures = requiredArray(landmark, "structures");
                        if (structures.empty() || structures.size() > 16U)
                            fail("landmark structures must contain 1 to 16 footprints");
                        for (const Json &structure : structures)
                        {
                            const ContentRect rect = parseRect(structure, "bounds");
                            // Keep an exterior margin and a southern approach to
                            // the existing road sockets. Bounds are normalized.
                            if (rect.position.x < 0.04F || rect.position.y < 0.04F ||
                                rect.position.x + rect.size.x > 0.96F ||
                                rect.position.y + rect.size.y > 0.90F)
                                fail("landmark structure is outside the reserved interior");
                            for (const auto &other : landmarkDefinition.structures)
                                if (rect.position.x < other.position.x + other.size.x &&
                                    rect.position.x + rect.size.x > other.position.x &&
                                    rect.position.y < other.position.y + other.size.y &&
                                    rect.position.y + rect.size.y > other.position.y)
                                    fail("landmark structures overlap");
                            landmarkDefinition.structures.push_back(rect);
                        }
                    }
                    value.landmarkTemplates.push_back(
                        std::move(landmarkDefinition));
                }
                std::set<std::string> resourcePointIds;
                if (procedural.contains("resource_point_archetypes"))
                {
                    for (const Json &resourcePoint : requiredArray(
                             procedural, "resource_point_archetypes"))
                    {
                        RaidResourcePointArchetypeDefinition archetype;
                        archetype.id = requiredString(resourcePoint, "id");
                        archetype.displayName =
                            requiredString(resourcePoint, "display_name");
                        archetype.kind = parseRaidResourcePointKind(
                            resourcePoint, "kind");
                        archetype.lootTableId = LootTableDefinitionId{
                            requiredString(resourcePoint, "loot_table")};
                        archetype.minimumInstances = requiredPositiveUint(
                            resourcePoint, "minimum_instances");
                        archetype.maximumInstances = requiredPositiveUint(
                            resourcePoint, "maximum_instances");
                        archetype.capacity = requiredPositiveUint(
                            resourcePoint, "capacity");
                        archetype.riskTier = requiredPositiveUint(
                            resourcePoint, "risk_tier");
                        archetype.footprintCells = parseVec2(
                            resourcePoint, "footprint_cells");
                        if (resourcePoint.contains("allowed_district_kinds"))
                        {
                            for (const Json &kind : requiredArray(
                                     resourcePoint,
                                     "allowed_district_kinds"))
                            {
                                const RaidDistrictKind parsed =
                                    parseRaidDistrictKind(
                                        Json{{"kind", kind}}, "kind");
                                if (std::find(
                                        archetype.allowedDistrictKinds.begin(),
                                        archetype.allowedDistrictKinds.end(),
                                        parsed) !=
                                    archetype.allowedDistrictKinds.end())
                                {
                                    fail("resource point district kind is duplicated");
                                }
                                archetype.allowedDistrictKinds.push_back(parsed);
                            }
                        }
                        archetype.landmarkDefinitionId = optionalString(
                            resourcePoint, "landmark_definition_id")
                            .value_or("");
                        const bool landmarkSpecific = archetype.kind ==
                            RaidResourcePointKind::LandmarkSpecific;
                        const bool knownLandmark =
                            archetype.landmarkDefinitionId.empty() ||
                            landmarkIds.contains(archetype.landmarkDefinitionId);
                        if (!resourcePointIds.insert(archetype.id).second ||
                            archetype.displayName.empty() ||
                            !registry.lootTableIndex_.contains(
                                archetype.lootTableId) ||
                            archetype.minimumInstances >
                                archetype.maximumInstances ||
                            archetype.maximumInstances > 12U ||
                            archetype.capacity > 4U ||
                            archetype.riskTier > 3U ||
                            archetype.footprintCells.x < 2.0F ||
                            archetype.footprintCells.y < 2.0F ||
                            archetype.footprintCells.x > 8.0F ||
                            archetype.footprintCells.y > 8.0F ||
                            !knownLandmark ||
                            (landmarkSpecific !=
                             !archetype.landmarkDefinitionId.empty()) ||
                            (landmarkSpecific &&
                             !archetype.allowedDistrictKinds.empty()) ||
                            (!landmarkSpecific &&
                             archetype.allowedDistrictKinds.empty()))
                        {
                            fail("procedural resource point archetype is invalid");
                        }
                        value.resourcePointArchetypes.push_back(
                            std::move(archetype));
                    }
                }
                std::set<std::string> encounterIds;
                if (procedural.contains("encounter_archetypes"))
                {
                    for (const Json &encounter : requiredArray(
                             procedural, "encounter_archetypes"))
                    {
                        RaidEncounterArchetypeDefinition archetype;
                        archetype.id = requiredString(encounter, "id");
                        archetype.kind = parseRaidEncounterKind(
                            encounter, "kind");
                        archetype.minimumGroups = requiredPositiveUint(
                            encounter, "minimum_groups");
                        archetype.maximumGroups = requiredPositiveUint(
                            encounter, "maximum_groups");
                        archetype.minimumMembers = requiredPositiveUint(
                            encounter, "minimum_members");
                        archetype.maximumMembers = requiredPositiveUint(
                            encounter, "maximum_members");
                        archetype.activationDistance = requiredFiniteFloat(
                            encounter, "activation_distance", true);
                        archetype.patrolRadius = requiredFiniteFloat(
                            encounter, "patrol_radius", true);
                        for (const Json &kind : requiredArray(
                                 encounter, "allowed_district_kinds"))
                        {
                            const RaidDistrictKind parsed =
                                parseRaidDistrictKind(
                                    Json{{"kind", kind}}, "kind");
                            if (std::find(
                                    archetype.allowedDistrictKinds.begin(),
                                    archetype.allowedDistrictKinds.end(),
                                    parsed) !=
                                archetype.allowedDistrictKinds.end())
                            {
                                fail("encounter district kind is duplicated");
                            }
                            archetype.allowedDistrictKinds.push_back(parsed);
                        }
                        if (!encounterIds.insert(archetype.id).second ||
                            archetype.allowedDistrictKinds.empty() ||
                            archetype.minimumGroups > archetype.maximumGroups ||
                            archetype.maximumGroups > 8U ||
                            archetype.minimumMembers > archetype.maximumMembers ||
                            archetype.minimumMembers < 2U ||
                            archetype.maximumMembers > 8U ||
                            !std::isfinite(archetype.activationDistance) ||
                            archetype.activationDistance < 100.0F ||
                            archetype.activationDistance > 800.0F ||
                            !std::isfinite(archetype.patrolRadius) ||
                            archetype.patrolRadius < 80.0F ||
                            archetype.patrolRadius > 800.0F)
                        {
                            fail("procedural encounter archetype is invalid");
                        }
                        if (const auto id = optionalString(encounter, "armored_member_definition"))
                        {
                            const auto found = registry.enemyCombatDefinitions_.find(EnemyCombatDefinitionId{*id});
                            if (found == registry.enemyCombatDefinitions_.end() || !found->second.torsoArmor ||
                                archetype.kind != RaidEncounterKind::Guard ||
                                found->second.maximumHealth != registry.enemyCombatDefinitions_.at(ordinaryInfectedDefinitionId()).maximumHealth)
                                fail("invalid armored guard definition");
                            archetype.armoredMemberDefinition = found->first;
                        }
                        if (const auto id = optionalString(encounter, "runner_member_definition"))
                        {
                            const auto found = registry.enemyCombatDefinitions_.find(EnemyCombatDefinitionId{*id});
                            if (definition.id != MapDefinitionId{"map.raid.frontier_exchange"} ||
                                archetype.id != "encounter.frontier.route_ambush" ||
                                archetype.kind != RaidEncounterKind::Ambush || archetype.armoredMemberDefinition ||
                                archetype.minimumGroups != 2U || archetype.maximumGroups != 3U ||
                                archetype.minimumMembers != 3U || archetype.maximumMembers != 5U ||
                                found == registry.enemyCombatDefinitions_.end() ||
                                found->first != EnemyCombatDefinitionId{"enemy.infected.runner"} ||
                                found->second.maximumHealth != 8 || found->second.torsoArmor ||
                                found->second.movement != std::optional{runnerEnemyVariantSnapshot().movement})
                                fail("invalid runner ambush member definition");
                            archetype.runnerMemberDefinition = found->first;
                        }
                        value.encounterArchetypes.push_back(
                            std::move(archetype));
                    }
                }
                if (runnerCompatibleContent(registry.contentVersion_) &&
                    definition.id == MapDefinitionId{"map.raid.frontier_exchange"} &&
                    std::none_of(value.encounterArchetypes.begin(), value.encounterArchetypes.end(),
                        [](const auto &group) { return group.runnerMemberDefinition.has_value(); }))
                    fail("Frontier runner encounter is required by content 73");
                if (!value.encounterArchetypes.empty())
                {
                    std::uint64_t requiredPopulation{}, maximumCapacity{};
                    for (const auto &archetype : value.encounterArchetypes)
                    {
                        requiredPopulation += static_cast<std::uint64_t>(archetype.maximumGroups) * archetype.minimumMembers;
                        maximumCapacity += static_cast<std::uint64_t>(archetype.maximumGroups) * archetype.maximumMembers;
                    }
                    if (requiredPopulation > value.minimumInitialEnemies ||
                        maximumCapacity < value.maximumInitialEnemies)
                        fail("encounter groups cannot support every configured enemy population");
                }
                if (isHospitalHybridLayoutVersion(value.layoutVersion))
                {
                    // The authored street fronts and landmark footprints use this hospital grid.
                    const std::set<std::string> requiredDistricts{
                        "district.hospital.campus", "district.hospital.parking", "district.hospital.access",
                        "district.hospital.shops", "district.hospital.residential", "district.hospital.park",
                        "district.hospital.service_yard", "district.hospital.waste_ground"};
                    const std::set<std::string> requiredLandmarks{
                        "landmark.hospital.main_building", "landmark.hospital.service_clinic",
                        "landmark.hospital.transport_depot"};
                    if (definition.id != kHospitalFloorplanMapId || value.columns != 160U || value.rows != 90U ||
                        value.districtColumns != 40U || value.districtRows != 18U ||
                        districtIds != requiredDistricts || districtInstances != requiredDistricts.size() ||
                        landmarkIds != requiredLandmarks)
                        fail("hybrid hospital grid, districts or landmarks do not match the authored plan");
                }
                const std::uint64_t cells =
                    static_cast<std::uint64_t>(value.columns) * value.rows;
                if ((value.layoutVersion != 3U &&
                     value.layoutVersion != 4U &&
                     !isHospitalHybridLayoutVersion(value.layoutVersion)) ||
                    value.columns < 8U || value.columns > 512U ||
                    value.rows < 6U || value.rows > 288U ||
                    value.districtColumns < 4U ||
                    value.districtRows < 3U ||
                    value.columns % value.districtColumns != 0U ||
                    value.rows % value.districtRows != 0U ||
                    value.chunkSizeCells < 4U ||
                    value.chunkSizeCells > 32U ||
                    value.columns % value.chunkSizeCells != 0U ||
                    value.minimumBranchRoads > value.maximumBranchRoads ||
                    value.maximumBranchRoads > 16U ||
                    value.minimumBlockers > value.maximumBlockers ||
                    value.maximumBlockers > cells / 2U ||
                    value.minimumDecorativeProps >
                        value.maximumDecorativeProps ||
                    value.maximumDecorativeProps > cells ||
                    value.minimumRoadObstacles >
                        value.maximumRoadObstacles ||
                    value.maximumRoadObstacles > cells / 4U ||
                    value.minimumPuddlePatches >
                        value.maximumPuddlePatches ||
                    value.maximumPuddlePatches > cells / 4U ||
                    value.minimumInitialEnemies >
                        value.maximumInitialEnemies ||
                    value.maximumInitialEnemies > 128U ||
                    ((value.minimumInitialEnemies == 0U) !=
                     (value.maximumInitialEnemies == 0U)) ||
                    value.maximumAttempts > 32U ||
                    value.anchorClearanceCells > 4U ||
                    (!isHospitalHybridLayoutVersion(value.layoutVersion) &&
                     (districtInstances != 8U || value.landmarkTemplates.size() != 3U)) ||
                    (value.layoutVersion >= 4U &&
                     (value.resourcePointArchetypes.empty() ||
                      value.minimumInitialEnemies == 0U ||
                      value.minimumEnemySpawnDistance < 800.0F ||
                      value.minimumEnemySpawnDistance > 4000.0F)) ||
                    (value.layoutVersion >= 4U &&
                     value.encounterArchetypes.empty()) ||
                    (value.layoutVersion < 4U &&
                     (!value.resourcePointArchetypes.empty() ||
                      !value.encounterArchetypes.empty())))
                {
                    fail("procedural outdoor map settings are invalid");
                }
            }

            const Json &operationBriefing =
                requiredObject(mapValue, "operation_briefing");
            definition.operationBriefing.difficulty =
                requiredString(operationBriefing, "difficulty");
            definition.operationBriefing.warning =
                requiredString(operationBriefing, "warning");
            definition.operationBriefing.prices = {
                requiredPositiveUint(operationBriefing, "transport_price"),
                requiredPositiveUint(operationBriefing, "resource_price"),
                requiredPositiveUint(operationBriefing, "enemy_price")};
            if (definition.operationBriefing.difficulty.empty() ||
                definition.operationBriefing.warning.empty())
            {
                fail("map operation briefing metadata must not be empty");
            }

            const Json &travel = requiredObject(mapValue, "travel");
            definition.travel = RaidTravelDefinition{
                requiredPositiveUint(travel, "outbound_minutes"),
                requiredPositiveUint(travel, "return_minutes"),
                requiredPositiveUint(travel, "failure_regroup_minutes")};
            constexpr std::uint32_t maximumTravelMinutes =
                7U * 24U * 60U;
            if (definition.travel.outboundMinutes > maximumTravelMinutes ||
                definition.travel.returnMinutes > maximumTravelMinutes ||
                definition.travel.failureRegroupMinutes >
                    maximumTravelMinutes ||
                definition.travel.failureRegroupMinutes <
                    definition.travel.returnMinutes)
            {
                fail("map travel definition is invalid");
            }

            const Json &recovery = requiredObject(mapValue, "recovery");
            definition.recovery = RaidRecoveryDefinition{
                requiredPositiveUint(recovery, "service_fee"),
                requiredPositiveUint(recovery, "duration_minutes")};
            if (definition.recovery.serviceFee > 1000000U ||
                definition.recovery.durationMinutes >
                    30U * 24U * 60U)
            {
                fail("map recovery definition is invalid");
            }

            definition.backgroundTexturePath =
                requiredString(mapValue, "background_texture");
            const Json &backgroundTint =
                requiredObject(mapValue, "background_tint");
            if (!backgroundTint.contains("red") ||
                !backgroundTint.contains("green") ||
                !backgroundTint.contains("blue"))
            {
                fail("map background tint requires red, green, and blue");
            }
            const std::uint32_t red = optionalUint(backgroundTint, "red");
            const std::uint32_t green = optionalUint(backgroundTint, "green");
            const std::uint32_t blue = optionalUint(backgroundTint, "blue");
            if (red > 255U || green > 255U || blue > 255U)
            {
                fail("map background tint channel exceeds 255");
            }
            definition.backgroundTint = ContentColor{
                static_cast<std::uint8_t>(red),
                static_cast<std::uint8_t>(green),
                static_cast<std::uint8_t>(blue)};
            requirePublishedResource(
                resources,
                definition.backgroundTexturePath,
                definition.id.value());
            definition.worldSize = parseVec2(mapValue, "world_size");
            if (definition.worldSize.x <= 0.0F ||
                definition.worldSize.y <= 0.0F)
            {
                fail("map world size must be positive");
            }

            definition.walkableBounds =
                parseRect(mapValue, "walkable_bounds");
            definition.playerSpawn =
                parseVec2(mapValue, "player_spawn");
            definition.defaultInventorySize =
                parseGridSize(mapValue, "default_inventory");

            if (mapValue.contains("ballistic_blockers"))
            {
                std::set<std::string> blockerIds;
                for (const Json &blockerValue :
                     requiredArray(mapValue, "ballistic_blockers"))
                {
                    BallisticBlockerDefinition blocker{
                        requiredString(blockerValue, "id"),
                        parseRect(blockerValue, "bounds")};
                    if (blocker.id.empty() ||
                        !blockerIds.insert(blocker.id).second)
                    {
                        fail("map ballistic blocker IDs must be unique");
                    }
                    definition.ballisticBlockers.push_back(
                        std::move(blocker));
                }
            }

            for (const Json &groundValue :
                 requiredArray(mapValue, "ground_items"))
            {
                const ItemDefinitionId itemId{
                    requiredString(groundValue, "item")};
                const auto itemIndex = registry.itemIndex_.find(itemId);
                if (itemIndex == registry.itemIndex_.end())
                {
                    fail("map ground item references an unknown item");
                }

                GroundItemDefinition groundItem{
                    itemId,
                    parseVec2(groundValue, "position"),
                    requiredPositiveUint(groundValue, "quantity")};
                if (groundItem.quantity >
                    registry.items_[itemIndex->second].maxStackSize)
                {
                    fail("map ground item exceeds its stack limit");
                }
                definition.groundItems.push_back(
                    std::move(groundItem));
            }

            const Json &cabinet =
                requiredObject(mapValue, "storage_cabinet");
            definition.storageCabinet = StorageCabinetDefinition{
                parseRect(cabinet, "bounds"),
                requiredFiniteFloat(
                    cabinet,
                    "interaction_range",
                    true),
                parseGridSize(cabinet, "inventory")};
            definition.extractionPoint =
                parseRect(mapValue, "extraction_point");

            const Json &raidRules =
                requiredObject(mapValue, "raid_rules");
            definition.raidRules = RaidRuleDefinition{
                requiredFiniteFloat(
                    raidRules,
                    "duration_seconds",
                    true),
                requiredFiniteFloat(
                    raidRules,
                    "extraction_duration_seconds",
                    true)};

            const auto parseRescue = [&](std::string_view key)
            {
                const Json &rescue = requiredObject(mapValue, key);
                const std::string subjectKind =
                    requiredString(rescue, "subject_kind");
                if (subjectKind != "ordinary_residents")
                {
                    fail("map rescue subject kind is not supported");
                }
                RaidRescueDefinition rescueDefinition{
                    RescueDefinitionId{requiredString(rescue, "id")},
                    RaidRescueSubjectKind::OrdinaryResidents,
                    parseRect(rescue, "transfer_point"),
                    requiredFiniteFloat(
                        rescue, "interaction_duration_seconds", true),
                    requiredPositiveUint(rescue, "ordinary_resident_count"),
                    optionalUint(rescue, "injured_resident_count"),
                    parseResidentProfession(rescue, "profession")};
                if (!hasPrefix(rescueDefinition.id.value(), "rescue.") ||
                    !rescueDefinitionIds.insert(rescueDefinition.id).second ||
                    rescueDefinition.interactionDurationSeconds > 30.0F ||
                    rescueDefinition.ordinaryResidentCount > 16U ||
                    rescueDefinition.injuredResidentCount >
                        rescueDefinition.ordinaryResidentCount)
                {
                    fail("map rescue definition is invalid or duplicated");
                }
                return rescueDefinition;
            };
            if (mapValue.contains("rescue") &&
                (definition.id != kHospitalFloorplanMapId ||
                 supportsHospitalMedicalReserveContent(registry.contentVersion())))
            {
                definition.rescue = parseRescue("rescue");
            }
            if (mapValue.contains("night_rendezvous") &&
                supportsRaidNightRendezvousContent(registry.contentVersion()))
            {
                RaidRescueDefinition rendezvous = parseRescue("night_rendezvous");
                constexpr float diameter = kRaidNightRendezvousCoverRadius * 2.0F;
                if (definition.id != kRaidNightRendezvousMapId ||
                    rendezvous.id != kRaidNightRendezvousRescueId ||
                    rendezvous.transferPoint.size.x != diameter ||
                    rendezvous.transferPoint.size.y != diameter ||
                    rendezvous.interactionDurationSeconds != kRaidNightRendezvousDurationSeconds ||
                    rendezvous.ordinaryResidentCount != 1U ||
                    rendezvous.injuredResidentCount != 0U ||
                    rendezvous.profession != BaseResidentProfession::Engineering)
                {
                    fail("night rendezvous definition is invalid");
                }
                definition.nightRendezvous = std::move(rendezvous);
            }
            if (mapValue.contains("high_risk"))
            {
                const Json &highRisk =
                    requiredObject(mapValue, "high_risk");
                definition.highRisk.enabled = true;
                definition.highRisk.regularPhaseDurationSeconds =
                    requiredFiniteFloat(
                        highRisk,
                        "regular_phase_duration_seconds",
                        true);
                definition.highRisk.emergencyExtractionPoint =
                    parseRect(highRisk, "emergency_extraction_point");
                definition.highRisk.emergencyExtractionDurationSeconds =
                    requiredFiniteFloat(
                        highRisk,
                        "emergency_extraction_duration_seconds",
                        true);
                definition.highRisk.conditionalExtractionPoint =
                    parseRect(highRisk, "conditional_extraction_point");
                definition.highRisk.conditionalExtractionDurationSeconds =
                    requiredFiniteFloat(
                        highRisk,
                        "conditional_extraction_duration_seconds",
                        true);
                definition.highRisk
                    .conditionalExtractionMaximumWeightGrams =
                    requiredPositiveUint(
                        highRisk,
                        "conditional_extraction_maximum_weight_grams");
                definition.highRisk.initialWaveDelaySeconds =
                    requiredFiniteFloat(
                        highRisk,
                        "initial_wave_delay_seconds",
                        true);
                definition.highRisk.waveIntervalSeconds =
                    requiredFiniteFloat(
                        highRisk,
                        "wave_interval_seconds",
                        true);
                definition.highRisk.waveSize =
                    requiredPositiveUint(highRisk, "wave_size");
                definition.highRisk.activeEnemyCap =
                    requiredPositiveUint(highRisk, "active_enemy_cap");
                for (const Json &spawnValue :
                     requiredArray(highRisk, "pressure_spawns"))
                {
                    const Vec2 size = parseVec2(spawnValue, "size");
                    if (size.x <= 0.0F || size.y <= 0.0F)
                    {
                        fail("high-risk pressure spawn size must be positive");
                    }
                    definition.highRisk.pressureSpawns.push_back(
                        EnemySpawnDefinition{
                            parseVec2(spawnValue, "position"),
                            size,
                            enemyMaximumHealth(spawnValue)});
                }
                definition.highRisk.activationControlPoint =
                    parseRect(highRisk, "activation_control_point");
                definition.highRisk.activationDurationSeconds =
                    requiredFiniteFloat(
                        highRisk, "activation_duration_seconds", true);
                definition.highRisk.advancedResourceArea =
                    parseRect(highRisk, "advanced_resource_area");
                definition.highRisk.advancedLootTableId = LootTableDefinitionId{
                    requiredString(highRisk, "advanced_loot_table")};
                if (!registry.lootTableIndex_.contains(
                        definition.highRisk.advancedLootTableId))
                {
                    fail("high-risk configuration references an unknown Loot "
                         "table");
                }
                for (const Json &slotValue :
                     requiredArray(highRisk, "advanced_loot_slots"))
                {
                    definition.highRisk.advancedLootSlots.push_back(
                        RaidLootSlotDefinition{
                            requiredString(slotValue, "id"),
                            "high_risk",
                            parseVec2(slotValue, "position")});
                }
                if (highRisk.contains("crises"))
                {
                    std::set<std::string> crisisIds;
                    for (const Json &crisisValue :
                         requiredArray(highRisk, "crises"))
                    {
                        HighRiskCrisisDefinition crisis;
                        crisis.id = requiredString(crisisValue, "id");
                        crisis.displayName =
                            requiredString(crisisValue, "display_name");
                        crisis.warning =
                            requiredString(crisisValue, "warning");
                        std::set<RaidDistrictKind> districtKinds;
                        for (const Json &kindValue : requiredArray(
                                 crisisValue, "allowed_district_kinds"))
                        {
                            if (!kindValue.is_string())
                                fail("high-risk crisis district kind must be a string");
                            const Json kindObject{{"kind", kindValue}};
                            const RaidDistrictKind kind =
                                parseRaidDistrictKind(kindObject, "kind");
                            if (!districtKinds.insert(kind).second)
                                fail("high-risk crisis district kind is duplicated");
                            crisis.allowedDistrictKinds.push_back(kind);
                        }
                        crisis.initialWaveDelaySeconds = requiredFiniteFloat(
                            crisisValue, "initial_wave_delay_seconds", true);
                        crisis.waveIntervalSeconds = requiredFiniteFloat(
                            crisisValue, "wave_interval_seconds", true);
                        crisis.waveSize =
                            requiredPositiveUint(crisisValue, "wave_size");
                        crisis.activeEnemyCap = requiredPositiveUint(
                            crisisValue, "active_enemy_cap");
                        crisis.pressureSpawnCount = requiredPositiveUint(
                            crisisValue, "pressure_spawn_count");
                        crisis.advancedLootTableId = LootTableDefinitionId{
                            requiredString(crisisValue, "advanced_loot_table")};
                        if (!crisisIds.insert(crisis.id).second ||
                            !hasPrefix(crisis.id, "crisis.") ||
                            crisis.displayName.empty() || crisis.warning.empty() ||
                            crisis.allowedDistrictKinds.empty() ||
                            crisis.waveSize > crisis.activeEnemyCap ||
                            crisis.pressureSpawnCount >
                                definition.highRisk.pressureSpawns.size() ||
                            !registry.lootTableIndex_.contains(
                                crisis.advancedLootTableId))
                        {
                            fail("high-risk crisis definition is invalid");
                        }
                        definition.highRisk.crises.push_back(
                            std::move(crisis));
                    }
                }
            }

            definition.storageLootTableId = LootTableDefinitionId{
                requiredString(mapValue, "storage_loot_table")};
            definition.enemyDeploymentId =
                EnemyDeploymentDefinitionId{
                    requiredString(mapValue, "enemy_deployment")};
            if (!registry.lootTableIndex_.contains(
                    definition.storageLootTableId) ||
                !registry.enemyDeploymentIndex_.contains(
                    definition.enemyDeploymentId))
            {
                fail("map references an unknown loot table or deployment");
            }

            if (mapValue.contains("spawn_extraction_pairs"))
            {
                for (const Json &pairValue :
                     requiredArray(mapValue, "spawn_extraction_pairs"))
                {
                    SpawnExtractionPairDefinition pair;
                    pair.id = requiredString(pairValue, "id");
                    pair.playerSpawn = parseVec2(pairValue, "player_spawn");
                    pair.extractionPoint =
                        parseRect(pairValue, "extraction_point");
                    definition.spawnExtractionPairs.push_back(
                        std::move(pair));
                }
                for (const Json &deploymentValue :
                     requiredArray(mapValue, "raid_enemy_deployments"))
                {
                    EnemyDeploymentDefinitionId id{
                        deploymentValue.get<std::string>()};
                    if (!registry.enemyDeploymentIndex_.contains(id))
                    {
                        fail("Alpha map references an unknown deployment");
                    }
                    definition.raidEnemyDeploymentIds.push_back(
                        std::move(id));
                }
                for (const Json &slotValue :
                     requiredArray(mapValue, "raid_loot_slots"))
                {
                    definition.raidLootSlots.push_back(
                        RaidLootSlotDefinition{
                            requiredString(slotValue, "id"),
                            requiredString(slotValue, "route"),
                            parseVec2(slotValue, "position")});
                }
                definition.raidLootTableId = LootTableDefinitionId{
                    requiredString(mapValue, "raid_loot_table")};
                if (!registry.lootTableIndex_.contains(
                        definition.raidLootTableId))
                {
                    fail("Alpha map references an unknown Raid Loot table");
                }
            }

            if (mapValue.contains("interiors"))
            {
                for (const Json &interiorValue :
                     requiredArray(mapValue, "interiors"))
                {
                    RaidInteriorDefinition interior;
                    interior.id = RaidSpaceDefinitionId{
                        requiredString(interiorValue, "id")};
                    if (!hasPrefix(interior.id.value(), "raid_space.") ||
                        !raidSpaceDefinitionIds.insert(interior.id).second)
                    {
                        fail("Raid interior space ID is invalid or duplicate");
                    }
                    interior.displayName =
                        requiredString(interiorValue, "display_name");
                    if (interiorValue.contains("landmark_definition_id"))
                    {
                        interior.landmarkDefinitionId = requiredString(interiorValue, "landmark_definition_id");
                        const auto &landmarks = definition.proceduralOutdoor.landmarkTemplates;
                        if (std::none_of(landmarks.begin(), landmarks.end(), [&](const auto &landmark)
                            { return landmark.id == interior.landmarkDefinitionId; }))
                            fail("Raid interior refers to an unknown exterior landmark");
                    }
                    interior.intelligencePrice = requiredPositiveUint(
                        interiorValue, "intelligence_price");
                    interior.worldSize =
                        parseVec2(interiorValue, "world_size");
                    if (interiorValue.contains("room_labels"))
                    {
                        const auto &labels = requiredArray(interiorValue, "room_labels");
                        if (labels.size() > 16U) fail("too many Raid room labels");
                        std::set<std::string> ids;
                        for (const auto &value : labels)
                        {
                            RaidRoomLabelDefinition label{
                                requiredString(value, "id"),
                                requiredString(value, "display_name"),
                                parseRect(value, "bounds")};
                            const auto &b = label.bounds;
                            if (label.id.empty() || label.displayName.empty() ||
                                !ids.insert(label.id).second || b.position.x < 0 || b.position.y < 0 ||
                                b.position.x + b.size.x > interior.worldSize.x ||
                                b.position.y + b.size.y > interior.worldSize.y)
                                fail("invalid Raid room label");
                            interior.roomLabels.push_back(std::move(label));
                        }
                    }
                    std::set<std::string> exteriorPlacementIds;
                    for (const Json &placementValue :
                         requiredArray(
                             interiorValue, "exterior_placements"))
                    {
                        RaidExteriorPlacementDefinition placement{
                            requiredString(placementValue, "id"),
                            parseRect(placementValue, "entrance"),
                            parseVec2(placementValue, "return_point")};
                        if (placement.id.empty() ||
                            !exteriorPlacementIds.insert(placement.id).second)
                        {
                            fail("Raid exterior placement IDs must be unique");
                        }
                        interior.exteriorPlacements.push_back(
                            std::move(placement));
                    }
                    if (interior.exteriorPlacements.size() < 2U ||
                        interior.exteriorPlacements.size() > 8U)
                    {
                        fail("Raid interior exterior placement count is invalid");
                    }
                    interior.exteriorEntrance =
                        interior.exteriorPlacements.front().entrance;
                    interior.exteriorReturn =
                        interior.exteriorPlacements.front().returnPoint;
                    interior.interiorSpawn =
                        parseVec2(interiorValue, "interior_spawn");
                    interior.interiorExit =
                        parseRect(interiorValue, "interior_exit");
                    std::set<std::string> blockerIds;
                    for (const Json &blockerValue :
                         requiredArray(interiorValue, "ballistic_blockers"))
                    {
                        BallisticBlockerDefinition blocker{
                            requiredString(blockerValue, "id"),
                            parseRect(blockerValue, "bounds")};
                        if (!blockerIds.insert(blocker.id).second)
                        {
                            fail("Raid interior blocker IDs must be unique");
                        }
                        interior.ballisticBlockers.push_back(
                            std::move(blocker));
                    }
                    for (const Json &enemyValue :
                         requiredArray(interiorValue, "enemies"))
                    {
                        const Vec2 size = parseVec2(enemyValue, "size");
                        interior.enemies.push_back(
                            EnemySpawnDefinition{
                                parseVec2(enemyValue, "position"),
                                size,
                                enemyMaximumHealth(enemyValue)});
                    }
                    interior.lootTableId = LootTableDefinitionId{
                        requiredString(interiorValue, "loot_table")};
                    if (!registry.lootTableIndex_.contains(
                            interior.lootTableId))
                    {
                        fail("Raid interior references an unknown Loot table");
                    }
                    std::set<std::string> slotIds;
                    for (const Json &slotValue :
                         requiredArray(interiorValue, "loot_slots"))
                    {
                        RaidLootSlotDefinition slot{
                            requiredString(slotValue, "id"),
                            "interior",
                            parseVec2(slotValue, "position")};
                        if (!slotIds.insert(slot.id).second)
                        {
                            fail("Raid interior Loot slot IDs must be unique");
                        }
                        interior.lootSlots.push_back(std::move(slot));
                    }
                    if (interior.worldSize.x <= 0.0F ||
                        interior.worldSize.y <= 0.0F ||
                        interior.enemies.empty() ||
                        interior.enemies.size() > 6U ||
                        interior.lootSlots.empty() ||
                        interior.lootSlots.size() > 6U)
                    {
                        fail("Raid interior content counts are invalid");
                    }
                    definition.interiors.push_back(std::move(interior));
                }
                if (definition.interiors.size() > 4U)
                {
                    fail("Raid map has too many interior instances");
                }
                if (definition.proceduralOutdoor.layoutVersion == kHospitalLandmarkInteriorLayoutVersion)
                {
                    const auto &spaces = definition.interiors;
                    if (spaces.size() != 2U || spaces[0].id != kHospitalFloorplanSpaceId ||
                        spaces[0].landmarkDefinitionId != "landmark.hospital.main_building" ||
                        spaces[1].id != kHospitalDepotSpaceId ||
                        spaces[1].landmarkDefinitionId != "landmark.hospital.transport_depot" ||
                        spaces[1].lootSlots.size() != 2U || spaces[1].enemies.size() != 1U)
                        fail("Hospital landmark interiors require a main building and service depot");
                }
            }

            const ContentRect worldBounds{
                Vec2{},
                definition.worldSize};
            if (!rectInside(
                    definition.walkableBounds,
                    worldBounds) ||
                !pointInside(
                    definition.playerSpawn,
                    definition.walkableBounds) ||
                !rectInside(
                    definition.storageCabinet.bounds,
                    definition.walkableBounds) ||
                !rectInside(
                    definition.extractionPoint,
                    definition.walkableBounds) ||
                (definition.rescue.has_value() &&
                 !rectInside(
                     definition.rescue->transferPoint,
                     definition.walkableBounds)))
            {
                fail("map anchors are outside the connected walkable bounds");
            }

            for (const GroundItemDefinition &groundItem :
                 definition.groundItems)
            {
                if (!pointInside(
                        groundItem.position,
                        definition.walkableBounds))
                {
                    fail("map ground item is outside walkable bounds");
                }
            }

            for (const BallisticBlockerDefinition &blocker :
                 definition.ballisticBlockers)
            {
                if (!rectInside(blocker.bounds, definition.walkableBounds))
                {
                    fail("map ballistic blocker is outside walkable bounds");
                }
                if (definition.rescue.has_value() &&
                    rectsOverlap(
                        definition.rescue->transferPoint,
                        blocker.bounds))
                {
                    fail("map rescue overlaps a ballistic blocker");
                }
            }

            for (const RaidInteriorDefinition &interior :
                 definition.interiors)
            {
                const ContentRect interiorBounds{Vec2{}, interior.worldSize};
                if (!pointInside(interior.interiorSpawn, interiorBounds) ||
                    !rectInside(interior.interiorExit, interiorBounds))
                {
                    fail("Raid interior portal geometry is outside its space");
                }
                for (const RaidExteriorPlacementDefinition &placement :
                     interior.exteriorPlacements)
                {
                    if (!rectInside(
                            placement.entrance,
                            definition.walkableBounds) ||
                        !pointInside(
                            placement.returnPoint,
                            definition.walkableBounds))
                    {
                        fail("Raid exterior placement is outside walkable bounds");
                    }
                    if (rectsOverlap(
                            placement.entrance,
                            definition.extractionPoint) ||
                        (definition.rescue.has_value() &&
                         rectsOverlap(
                             placement.entrance,
                             definition.rescue->transferPoint)) ||
                        rectsOverlap(
                            placement.entrance,
                            definition.highRisk.emergencyExtractionPoint) ||
                        rectsOverlap(
                            placement.entrance,
                            definition.highRisk.conditionalExtractionPoint) ||
                        rectsOverlap(
                            placement.entrance,
                            definition.highRisk.activationControlPoint) ||
                        rectsOverlap(
                            placement.entrance,
                            definition.highRisk.advancedResourceArea) ||
                        std::any_of(
                            definition.ballisticBlockers.begin(),
                            definition.ballisticBlockers.end(),
                            [&](const BallisticBlockerDefinition &blocker)
                            {
                                return rectsOverlap(
                                    placement.entrance, blocker.bounds) ||
                                    pointInside(
                                        placement.returnPoint, blocker.bounds);
                            }))
                    {
                        fail("Raid exterior placement overlaps a fixed anchor");
                    }
                }
                for (std::size_t left{};
                     left < interior.exteriorPlacements.size(); ++left)
                {
                    for (std::size_t right = left + 1U;
                         right < interior.exteriorPlacements.size(); ++right)
                    {
                        if (rectsOverlap(
                                interior.exteriorPlacements[left].entrance,
                                interior.exteriorPlacements[right].entrance))
                        {
                            fail("Raid exterior placements overlap each other");
                        }
                    }
                }
                for (const BallisticBlockerDefinition &blocker :
                     interior.ballisticBlockers)
                {
                    if (!rectInside(blocker.bounds, interiorBounds) ||
                        rectsOverlap(blocker.bounds, interior.interiorExit))
                    {
                        fail("Raid interior blocker geometry is invalid");
                    }
                }
                for (const EnemySpawnDefinition &enemy : interior.enemies)
                {
                    const ContentRect enemyBounds{enemy.position, enemy.size};
                    if (enemy.size.x <= 0.0F || enemy.size.y <= 0.0F ||
                        !rectInside(enemyBounds, interiorBounds) ||
                        rectsOverlap(enemyBounds, interior.interiorExit) ||
                        std::any_of(
                            interior.ballisticBlockers.begin(),
                            interior.ballisticBlockers.end(),
                            [&](const BallisticBlockerDefinition &blocker)
                            { return rectsOverlap(enemyBounds, blocker.bounds); }))
                    {
                        fail("Raid interior enemy geometry is invalid");
                    }
                }
                for (const RaidLootSlotDefinition &slot : interior.lootSlots)
                {
                    if (!pointInside(slot.position, interiorBounds) ||
                        std::any_of(
                            interior.ballisticBlockers.begin(),
                            interior.ballisticBlockers.end(),
                            [&](const BallisticBlockerDefinition &blocker)
                            { return pointInside(slot.position, blocker.bounds); }))
                    {
                        fail("Raid interior Loot slot is outside its space");
                    }
                }
            }
            for (std::size_t left{}; left < definition.interiors.size(); ++left)
            {
                for (std::size_t right = left + 1U;
                     right < definition.interiors.size(); ++right)
                {
                    const bool overlapsAnotherInterior = std::any_of(
                        definition.interiors[left].exteriorPlacements.begin(),
                        definition.interiors[left].exteriorPlacements.end(),
                        [&](const RaidExteriorPlacementDefinition &leftPlacement)
                        {
                            return std::any_of(
                                definition.interiors[right]
                                    .exteriorPlacements.begin(),
                                definition.interiors[right]
                                    .exteriorPlacements.end(),
                                [&](const RaidExteriorPlacementDefinition &
                                        rightPlacement)
                                {
                                    return rectsOverlap(
                                        leftPlacement.entrance,
                                        rightPlacement.entrance);
                                });
                        });
                    if (overlapsAnotherInterior)
                    {
                        fail("Raid interior exterior portals overlap");
                    }
                }
            }


            if (!definition.spawnExtractionPairs.empty())
            {
                if (definition.spawnExtractionPairs.size() != 3 ||
                    definition.raidEnemyDeploymentIds.size() != 3 ||
                    definition.raidLootSlots.size() < 9 ||
                    definition.raidLootSlots.size() > 12 ||
                    !definition.highRisk.enabled)
                {
                    fail("Raid map configuration counts are invalid");
                }
                if (!rectInside(
                        definition.highRisk.emergencyExtractionPoint,
                        definition.walkableBounds) ||
                    !rectInside(
                        definition.highRisk.conditionalExtractionPoint,
                        definition.walkableBounds) ||
                    !rectInside(definition.highRisk.activationControlPoint,
                                definition.walkableBounds) ||
                    !rectInside(definition.highRisk.advancedResourceArea,
                                definition.walkableBounds) ||
                    definition.highRisk.waveSize >
                        definition.highRisk.activeEnemyCap ||
                    definition.highRisk.pressureSpawns.size() < 3U ||
                    definition.highRisk.pressureSpawns.size() > 8U ||
                    definition.highRisk.advancedLootSlots.empty() ||
                    definition.highRisk.advancedLootSlots.size() > 4U ||
                    definition.highRisk
                            .conditionalExtractionMaximumWeightGrams >
                        250000U)
                {
                    fail("Raid high-risk configuration is invalid");
                }
                if (definition.proceduralOutdoor.enabled &&
                    !definition.highRisk.crises.empty())
                {
                    std::set<RaidDistrictKind> publishedDistrictKinds;
                    for (const RaidDistrictArchetypeDefinition &district :
                         definition.proceduralOutdoor.districtArchetypes)
                    {
                        publishedDistrictKinds.insert(district.kind);
                    }
                    for (const HighRiskCrisisDefinition &crisis :
                         definition.highRisk.crises)
                    {
                        if (crisis.activeEnemyCap <
                                definition.proceduralOutdoor
                                    .maximumInitialEnemies ||
                            std::none_of(
                                crisis.allowedDistrictKinds.begin(),
                                crisis.allowedDistrictKinds.end(),
                                [&](RaidDistrictKind kind)
                                { return publishedDistrictKinds.contains(kind); }))
                        {
                            fail("high-risk crisis cannot be used by this map");
                        }
                    }
                }
                for (const BallisticBlockerDefinition &blocker :
                     definition.ballisticBlockers)
                {
                    if (rectsOverlap(
                            definition.highRisk.emergencyExtractionPoint,
                            blocker.bounds))
                    {
                        fail("high-risk extraction overlaps a ballistic "
                             "blocker");
                    }
                    if (rectsOverlap(
                            definition.highRisk.conditionalExtractionPoint,
                            blocker.bounds))
                    {
                        fail("conditional extraction overlaps a ballistic "
                             "blocker");
                    }
                    if (rectsOverlap(definition.highRisk.activationControlPoint,
                                     blocker.bounds))
                    {
                        fail("high-risk control point overlaps a ballistic "
                             "blocker");
                    }
                }
                if (rectsOverlap(
                        definition.highRisk.emergencyExtractionPoint,
                        definition.highRisk.conditionalExtractionPoint) ||
                    rectsOverlap(
                        definition.highRisk.conditionalExtractionPoint,
                        definition.highRisk.activationControlPoint) ||
                    rectsOverlap(
                        definition.highRisk.conditionalExtractionPoint,
                        definition.highRisk.advancedResourceArea) ||
                    rectsOverlap(
                        definition.highRisk.emergencyExtractionPoint,
                        definition.highRisk.activationControlPoint) ||
                    rectsOverlap(
                        definition.highRisk.emergencyExtractionPoint,
                        definition.highRisk.advancedResourceArea) ||
                    rectsOverlap(
                        definition.highRisk.activationControlPoint,
                        definition.highRisk.advancedResourceArea))
                {
                    fail("high-risk interaction regions overlap");
                }
                if (definition.rescue.has_value() &&
                    (rectsOverlap(
                         definition.rescue->transferPoint,
                         definition.highRisk.emergencyExtractionPoint) ||
                     rectsOverlap(
                         definition.rescue->transferPoint,
                         definition.highRisk.conditionalExtractionPoint) ||
                     rectsOverlap(
                         definition.rescue->transferPoint,
                         definition.highRisk.activationControlPoint) ||
                     rectsOverlap(
                         definition.rescue->transferPoint,
                         definition.highRisk.advancedResourceArea)))
                {
                    fail("map rescue overlaps another interaction region");
                }
                for (const EnemySpawnDefinition &spawn :
                     definition.highRisk.pressureSpawns)
                {
                    const ContentRect spawnBounds{spawn.position, spawn.size};
                    if (!rectInside(spawnBounds, definition.walkableBounds))
                    {
                        fail("high-risk pressure spawn is outside map bounds");
                    }
                    for (const BallisticBlockerDefinition &blocker :
                         definition.ballisticBlockers)
                    {
                        if (rectsOverlap(spawnBounds, blocker.bounds))
                        {
                            fail("high-risk pressure spawn overlaps a "
                                 "ballistic blocker");
                        }
                    }
                }
                std::set<std::string> advancedSlotIds;
                for (const RaidLootSlotDefinition &slot :
                     definition.highRisk.advancedLootSlots)
                {
                    if (slot.id.empty() ||
                        !advancedSlotIds.insert(slot.id).second ||
                        !pointInside(slot.position,
                                     definition.highRisk.advancedResourceArea))
                    {
                        fail("high-risk advanced Loot slot is invalid");
                    }
                }
                std::set<std::string> pairIds;
                for (const SpawnExtractionPairDefinition &pair :
                     definition.spawnExtractionPairs)
                {
                    if (pair.id.empty() || !pairIds.insert(pair.id).second ||
                        !pointInside(pair.playerSpawn, definition.walkableBounds) ||
                        !rectInside(pair.extractionPoint, definition.walkableBounds))
                    {
                        fail("Raid spawn/extraction pair is invalid");
                    }
                    if (rectsOverlap(
                            pair.extractionPoint,
                            definition.highRisk.emergencyExtractionPoint) ||
                        rectsOverlap(
                            pair.extractionPoint,
                            definition.highRisk.conditionalExtractionPoint) ||
                        rectsOverlap(
                            pair.extractionPoint,
                            definition.highRisk.activationControlPoint) ||
                        rectsOverlap(
                            pair.extractionPoint,
                            definition.highRisk.advancedResourceArea) ||
                        (definition.rescue.has_value() &&
                         rectsOverlap(
                             pair.extractionPoint,
                             definition.rescue->transferPoint)))
                    {
                        fail("Raid extraction overlaps another interaction "
                             "region");
                    }
                }
                std::set<std::string> routes;
                std::set<std::string> slotIds;
                for (const RaidLootSlotDefinition &slot :
                     definition.raidLootSlots)
                {
                    routes.insert(slot.route);
                    if (slot.id.empty() || !slotIds.insert(slot.id).second ||
                        !pointInside(slot.position, definition.walkableBounds))
                    {
                        fail("Raid Loot slot is invalid");
                    }
                }
                if (!routes.contains("central") ||
                    !routes.contains("perimeter") ||
                    !routes.contains("resource"))
                {
                    fail("Raid Loot slots do not cover every route");
                }
                for (const EnemyDeploymentDefinitionId &id :
                     definition.raidEnemyDeploymentIds)
                {
                    const auto &alphaDeployment =
                        registry.enemyDeployment(id);
                    if (alphaDeployment.enemies.size() < 4 ||
                        alphaDeployment.enemies.size() > 6 ||
                        alphaDeployment.enemies.size() >
                            definition.highRisk.activeEnemyCap)
                    {
                        fail("Raid enemy deployment count is invalid");
                    }
                    for (const EnemySpawnDefinition &enemy :
                         alphaDeployment.enemies)
                    {
                        const ContentRect enemyBounds{
                            enemy.position,
                            enemy.size};
                        if (!rectInside(
                                enemyBounds,
                                definition.walkableBounds))
                        {
                            fail("Raid enemy deployment is outside map bounds");
                        }
                        for (const BallisticBlockerDefinition &blocker :
                             definition.ballisticBlockers)
                        {
                            if (rectsOverlap(enemyBounds, blocker.bounds))
                            {
                                fail("Raid enemy deployment overlaps a "
                                     "ballistic blocker");
                            }
                        }
                    }
                }
                if (definition.proceduralOutdoor.enabled &&
                    definition.proceduralOutdoor.layoutVersion >= 4U &&
                    definition.proceduralOutdoor.maximumInitialEnemies >
                        definition.highRisk.activeEnemyCap)
                {
                    fail("procedural initial enemy population exceeds high-risk active cap");
                }
            }

            const EnemyDeploymentDefinition &deployment =
                registry.enemyDeployment(
                    definition.enemyDeploymentId);
            for (const EnemySpawnDefinition &enemy : deployment.enemies)
            {
                const ContentRect enemyBounds{enemy.position, enemy.size};
                if (!rectInside(
                        enemyBounds,
                        definition.walkableBounds))
                {
                    fail("map enemy deployment is outside walkable bounds");
                }
                for (const BallisticBlockerDefinition &blocker :
                     definition.ballisticBlockers)
                {
                    if (rectsOverlap(enemyBounds, blocker.bounds))
                    {
                        fail("map enemy deployment overlaps a ballistic "
                             "blocker");
                    }
                }
            }

            if (mapValue.contains("credential_extraction"))
            {
                const Json &value = requiredObject(mapValue, "credential_extraction");
                RaidCredentialExtractionDefinition credential{
                    RaidExtractionPermissionDefinitionId{requiredString(value, "permission_id")},
                    requiredString(value, "investigation_point_id"),
                    RaidSpaceDefinitionId{requiredString(value, "investigation_space_id")},
                    parseVec2(value, "investigation_point"),
                    requiredFiniteFloat(value, "investigation_radius", true),
                    requiredFiniteFloat(value, "investigation_duration_seconds", true),
                    parseRect(value, "extraction_point"),
                    requiredFiniteFloat(value, "extraction_duration_seconds", true)};
                const auto interior = std::find_if(
                    definition.interiors.begin(), definition.interiors.end(),
                    [&](const RaidInteriorDefinition &candidate)
                    { return candidate.id == credential.investigationSpaceId; });
                if (!hasPrefix(credential.permissionId.value(), "raid_permission.") ||
                    !hasPrefix(credential.investigationPointId, "investigation.") ||
                    !extractionPermissionIds.insert(credential.permissionId).second ||
                    !investigationPointIds.insert(credential.investigationPointId).second ||
                    interior == definition.interiors.end() || !definition.highRisk.enabled ||
                    credential.investigationRadius > 160.0F ||
                    credential.investigationDurationSeconds > 30.0F ||
                    credential.extractionDurationSeconds > 30.0F ||
                    !rectInside(credential.extractionPoint, definition.walkableBounds))
                    fail("map credential extraction definition is invalid or duplicated");
                const ContentRect interiorBounds{Vec2{}, interior->worldSize};
                const ContentRect pointBounds{
                    Vec2{credential.investigationPoint.x - 12.0F,
                         credential.investigationPoint.y - 12.0F},
                    Vec2{24.0F, 24.0F}};
                if (!rectInside(pointBounds, interiorBounds) ||
                    rectsOverlap(pointBounds, interior->interiorExit) ||
                    std::any_of(interior->ballisticBlockers.begin(), interior->ballisticBlockers.end(),
                        [&](const auto &blocker) { return rectsOverlap(pointBounds, blocker.bounds); }) ||
                    std::any_of(interior->lootSlots.begin(), interior->lootSlots.end(),
                        [&](const auto &slot)
                        { const Vec2 delta{slot.position.x - credential.investigationPoint.x,
                                           slot.position.y - credential.investigationPoint.y};
                          return delta.x * delta.x + delta.y * delta.y < 96.0F * 96.0F; }))
                    fail("credential investigation point overlaps an existing interior interaction");
                definition.credentialExtraction = std::move(credential);
            }

            if (supportsFieldIntelligenceTradeContent(registry.contentVersion()) &&
                (definition.id == kFieldIntelligenceSourceMapId ||
                 mapValue.contains("field_intelligence_trade_positions")))
            {
                const auto &positions = requiredArray(mapValue, "field_intelligence_trade_positions");
                if (definition.id != kFieldIntelligenceSourceMapId ||
                    positions.size() != 2U || definition.proceduralOutdoor.enabled ||
                    std::none_of(definition.raidLootSlots.begin(), definition.raidLootSlots.end(),
                        [](const auto &slot) { return slot.route == "resource"; }))
                    fail("field intelligence trade requires two positions and Riverside resource Loot");

                constexpr float interactionRadius = 72.0F;
                for (const auto &value : positions)
                {
                    const auto position = parseVec2(value, "position");
                    const ContentRect stand{
                        {position.x - 12.0F, position.y - 12.0F}, {24.0F, 24.0F}};
                    const ContentRect interaction{
                        {position.x - interactionRadius, position.y - interactionRadius},
                        {2.0F * interactionRadius, 2.0F * interactionRadius}};
                    if (!rectInside(stand, definition.walkableBounds) ||
                        pointInside(definition.playerSpawn, interaction) ||
                        rectsOverlap(interaction, definition.storageCabinet.bounds) ||
                        rectsOverlap(interaction, definition.extractionPoint) ||
                        (definition.rescue && rectsOverlap(interaction, definition.rescue->transferPoint)) ||
                        (definition.highRisk.enabled &&
                         (rectsOverlap(interaction, definition.highRisk.emergencyExtractionPoint) ||
                          rectsOverlap(interaction, definition.highRisk.conditionalExtractionPoint) ||
                          rectsOverlap(interaction, definition.highRisk.activationControlPoint) ||
                          rectsOverlap(interaction, definition.highRisk.advancedResourceArea))) ||
                        std::any_of(definition.ballisticBlockers.begin(), definition.ballisticBlockers.end(),
                            [&](const auto &blocker) { return rectsOverlap(stand, blocker.bounds); }) ||
                        std::any_of(definition.spawnExtractionPairs.begin(), definition.spawnExtractionPairs.end(),
                            [&](const auto &pair) { return pointInside(pair.playerSpawn, interaction) ||
                                rectsOverlap(interaction, pair.extractionPoint); }) ||
                        std::any_of(definition.fieldIntelligenceTradePositions.begin(),
                            definition.fieldIntelligenceTradePositions.end(),
                            [&](Vec2 other) { return pointInside(other, interaction); }))
                        fail("field intelligence trade position overlaps an existing interaction");
                    definition.fieldIntelligenceTradePositions.push_back(position);
                }
            }

            const std::size_t index = registry.maps_.size();
            if (!registry.mapIndex_
                     .emplace(definition.id, index)
                     .second)
            {
                fail("duplicate map definition ID");
            }
            registry.maps_.push_back(std::move(definition));
        }

        const auto parseItemIdArray = [](
            const Json &parent,
            std::string_view field)
        {
            std::vector<ItemDefinitionId> result;
            const Json &values = requiredArray(parent, field);
            for (const Json &value : values)
            {
                if (!value.is_string())
                {
                    fail(std::string{field} + " must contain item IDs");
                }
                const ItemDefinitionId id{value.get<std::string>()};
                if (std::find(result.begin(), result.end(), id) != result.end())
                {
                    fail(std::string{field} + " contains a duplicate item ID");
                }
                result.push_back(id);
            }
            return result;
        };
        const auto validateArchetypeItems = [&registry](
            const std::vector<ItemDefinitionId> &ids,
            ItemCategory category,
            std::optional<EquipmentSlotKind> slot,
            std::string_view field)
        {
            if (ids.empty())
            {
                fail(std::string{field} + " must not be empty");
            }
            for (const ItemDefinitionId &id : ids)
            {
                if (!registry.itemIndex_.contains(id))
                {
                    fail(std::string{field} + " references an unknown item");
                }
                const ItemDefinition &item = registry.item(id);
                if (item.category != category ||
                    (slot.has_value() && item.equipmentSlot != slot))
                {
                    fail(std::string{field} + " references an invalid item");
                }
            }
        };
        for (const Json &value : requiredArray(root, "loadout_archetypes"))
        {
            if (!value.is_object())
            {
                fail("loadout archetype must be an object");
            }
            LoadoutArchetypeDefinition definition{
                LoadoutArchetypeDefinitionId{requiredString(value, "id")},
                requiredString(value, "display_name"),
                requiredString(value, "description"),
                parseItemIdArray(value, "weapons"),
                parseItemIdArray(value, "body_armor"),
                parseItemIdArray(value, "chest_rigs"),
                parseItemIdArray(value, "backpacks"),
                requiredPositiveUint(value, "minimum_compatible_rounds"),
                MapDefinitionId{requiredString(value, "recommended_map")},
                requiredBool(value, "recommends_high_risk")};
            if (!hasPrefix(definition.id.value(), "loadout_archetype.") ||
                definition.displayName.empty() ||
                definition.description.empty() ||
                definition.minimumCompatibleRounds > 600U ||
                !registry.mapIndex_.contains(
                    definition.recommendedMapDefinitionId))
            {
                fail("loadout archetype metadata is invalid");
            }
            validateArchetypeItems(
                definition.weaponDefinitionIds,
                ItemCategory::Weapon,
                std::nullopt,
                "loadout weapons");
            for (const ItemDefinitionId &weaponId :
                 definition.weaponDefinitionIds)
            {
                if (!registry.item(weaponId).weaponUse.has_value())
                {
                    fail("loadout weapon has no weapon capability");
                }
            }
            validateArchetypeItems(
                definition.bodyArmorDefinitionIds,
                ItemCategory::ProtectiveGear,
                EquipmentSlotKind::BodyArmor,
                "loadout body armor");
            validateArchetypeItems(
                definition.chestRigDefinitionIds,
                ItemCategory::Container,
                EquipmentSlotKind::ChestRig,
                "loadout chest rigs");
            validateArchetypeItems(
                definition.backpackDefinitionIds,
                ItemCategory::Container,
                EquipmentSlotKind::Backpack,
                "loadout backpacks");
            const std::size_t index = registry.loadoutArchetypes_.size();
            if (!registry.loadoutArchetypeIndex_
                     .emplace(definition.id, index)
                     .second)
            {
                fail("duplicate loadout archetype definition ID");
            }
            registry.loadoutArchetypes_.push_back(std::move(definition));
        }

        if (registry.items_.empty() ||
            registry.lootTables_.empty() ||
            registry.enemyDeployments_.empty() ||
            registry.maps_.empty() ||
            registry.loadoutArchetypes_.size() < 3U)
        {
            fail("content schema v1 requires every current definition domain");
        }

        std::set<MapDefinitionId> regionalMapIds;
        for (const RegionNodeDefinition &node :
             registry.regionalOperations_.nodes)
        {
            if (!node.mapDefinitionId.has_value())
            {
                continue;
            }
            if (!registry.mapIndex_.contains(*node.mapDefinitionId) ||
                !regionalMapIds.insert(*node.mapDefinitionId).second)
            {
                fail("regional Raid node map reference is invalid");
            }
        }
        if (regionalMapIds.size() != registry.maps_.size())
        {
            fail("every Raid map requires one regional node");
        }
        for (const RegionalOutpostDefinition &outpost :
             registry.regionalOperations_.outposts)
        {
            if (!registry.mapIndex_.contains(
                    outpost.restorationMapDefinitionId))
            {
                fail("regional outpost restoration map is invalid");
            }
        }
        for (const RegionalBaseSiteDefinition &site :
             registry.regionalOperations_.baseSites)
        {
            if (site.clearanceMapDefinitionId.has_value() &&
                !registry.mapIndex_.contains(
                    *site.clearanceMapDefinitionId))
            {
                fail("regional Base site clearance map is invalid");
            }
            if (!registry.mapIndex_.contains(
                    site.perimeterSweepMapDefinitionId))
            {
                fail("regional Base perimeter sweep map is invalid");
            }
        }
        std::map<RegionNodeDefinitionId, std::uint64_t> directDistances;
        for (const RegionNodeDefinition &node :
             registry.regionalOperations_.nodes)
        {
            directDistances.emplace(
                node.id, std::numeric_limits<std::uint64_t>::max());
        }
        directDistances[registry.regionalOperations_.initialBaseNodeId] = 0U;
        for (std::size_t pass{};
             pass < registry.regionalOperations_.nodes.size(); ++pass)
        {
            bool changed{};
            for (const RegionRouteDefinition &route :
                 registry.regionalOperations_.routes)
            {
                if (route.requiredOnlineOutpostId.has_value())
                {
                    continue;
                }
                const auto relax = [&](const RegionNodeDefinitionId &from,
                                       const RegionNodeDefinitionId &to)
                {
                    if (directDistances[from] ==
                        std::numeric_limits<std::uint64_t>::max())
                    {
                        return;
                    }
                    const std::uint64_t candidate =
                        directDistances[from] + route.travelMinutes;
                    if (candidate < directDistances[to])
                    {
                        directDistances[to] = candidate;
                        changed = true;
                    }
                };
                relax(route.from, route.to);
                relax(route.to, route.from);
            }
            if (!changed)
            {
                break;
            }
        }
        for (const RegionNodeDefinition &node :
             registry.regionalOperations_.nodes)
        {
            if (!node.mapDefinitionId.has_value())
            {
                continue;
            }
            const MapDefinition &map = registry.map(*node.mapDefinitionId);
            if (directDistances[node.id] != map.travel.outboundMinutes)
            {
                fail("regional direct route must preserve published map travel");
            }
        }

        if (hospitalNightCompatibleContent(registry.contentVersion()))
        {
            if (!registry.itemIndex_.contains(kHospitalNightVisionId) ||
                !registry.item(kHospitalNightVisionId).nightVision ||
                registry.item(kHospitalNightVisionId).nightVision->helmetDefinitionId.value() !=
                    "item.protective_gear.helmet_basic")
                fail("hospital night operations requires the basic helmet night vision device");
            const MapDefinitionId hospitalId{"map.raid.hospital_district"};
            if (registry.mapIndex_.contains(hospitalId))
            {
                const auto &hospital = registry.map(hospitalId);
                const bool anchor = std::any_of(hospital.interiors.begin(), hospital.interiors.end(), [&](const auto &interior) {
                    return std::any_of(interior.lootSlots.begin(), interior.lootSlots.end(), [&](const auto &slot) {
                        return isHospitalNightVisionLootSlot(hospital.id, interior.id, slot.id);
                    });
                });
                if (!anchor) fail("hospital night vision Loot anchor is missing");
            }
        }
        if (crossMapFreightCompatibleContent(registry.contentVersion()))
        {
            if (!registry.itemIndex_.contains(kFreightCrateKeyId))
                fail("cross-map freight requires a crate key");
            const auto &key = registry.item(kFreightCrateKeyId);
            if (key.category != ItemCategory::Loot || key.inventoryWidthCells != 1 ||
                key.inventoryHeightCells != 1 || key.maxStackSize != 1 ||
                key.unitWeightGrams != 50 || key.marketBuyPrice || key.marketRecyclePrice ||
                key.baseContribution || key.baseConstructionMaterialValue)
                fail("freight crate key definition is invalid");
            const auto inLootTable = [](const LootTableDefinition &table) {
                return std::any_of(table.entries.begin(), table.entries.end(), [](const auto &entry) {
                    return entry.itemDefinitionId == kFreightCrateKeyId;
                });
            };
            if (std::any_of(registry.lootTables_.begin(), registry.lootTables_.end(), inLootTable) ||
                std::any_of(registry.baseManufacturingRecipes_.begin(), registry.baseManufacturingRecipes_.end(),
                    [](const auto &recipe) { return recipe.outputItemDefinitionId == kFreightCrateKeyId; }))
                fail("freight crate key requires its fixed field source");
            if (registry.mapIndex_.contains(kFreightKeySourceMapId))
            {
                const auto &source = registry.map(kFreightKeySourceMapId);
                if ((source.proceduralOutdoor.enabled && source.proceduralOutdoor.layoutVersion >= 4U) ||
                    std::none_of(source.raidLootSlots.begin(), source.raidLootSlots.end(),
                        [](const auto &slot) { return slot.route == "central"; }))
                    fail("freight crate key requires a selected central Loot slot");
            }
            if (registry.mapIndex_.contains(kFreightCrateMapId))
            {
                const auto &interiors = registry.map(kFreightCrateMapId).interiors;
                const auto bay = std::find_if(interiors.begin(), interiors.end(),
                    [](const auto &interior) { return interior.id == kFreightCrateSpaceId; });
                if (bay == interiors.end() || bay->lootSlots.size() < 4U ||
                    bay->lootSlots[3].id != kFreightCrateSlotId)
                    fail("freight crate requires the fourth service bay Loot slot");
                if (supportsFuelExtractionContent(registry.contentVersion()) &&
                    bay->lootSlots[2].id != kRaidFuelLootSlotId)
                    fail("extraction fuel requires the third service bay Loot slot");
            }
        }
        if (supportsFieldIntelligenceTradeContent(registry.contentVersion()))
        {
            if (!registry.itemIndex_.contains(kFieldIntelligenceDocumentId))
                fail("field intelligence trade requires a raw intelligence document");
            const auto &document = registry.item(kFieldIntelligenceDocumentId);
            if (document.category != ItemCategory::Loot || document.inventoryWidthCells != 1 ||
                document.inventoryHeightCells != 1 || document.maxStackSize != 1 ||
                document.marketBuyPrice || document.marketRecyclePrice != 35U ||
                document.baseContribution || document.baseConstructionMaterialValue)
                fail("raw intelligence document definition is invalid");
            if (std::any_of(registry.lootTables_.begin(), registry.lootTables_.end(),
                    [](const auto &table) { return std::any_of(table.entries.begin(), table.entries.end(),
                        [](const auto &entry) { return entry.itemDefinitionId == kFieldIntelligenceDocumentId; }); }) ||
                std::any_of(registry.maps_.begin(), registry.maps_.end(),
                    [](const auto &map) { return std::any_of(map.groundItems.begin(), map.groundItems.end(),
                        [](const auto &item) { return item.itemDefinitionId == kFieldIntelligenceDocumentId; }); }) ||
                std::any_of(registry.baseManufacturingRecipes_.begin(), registry.baseManufacturingRecipes_.end(),
                    [](const auto &recipe) { return recipe.outputItemDefinitionId == kFieldIntelligenceDocumentId; }))
                fail("raw intelligence document requires its selected field source");
            if (registry.mapIndex_.contains(kFieldIntelligenceSourceMapId))
            {
                const auto &source = registry.map(kFieldIntelligenceSourceMapId);
                if (!registry.mapIndex_.contains(kFieldIntelligenceTargetMapId) ||
                    source.operationBriefing.price(RaidIntelligenceCategory::Transport) != 36U ||
                    source.operationBriefing.price(RaidIntelligenceCategory::Resource) != 48U ||
                    source.operationBriefing.price(RaidIntelligenceCategory::Enemy) != 42U ||
                    registry.map(kFieldIntelligenceTargetMapId).operationBriefing.price(
                        RaidIntelligenceCategory::Transport) != 58U)
                    fail("field intelligence trade requires matching briefing prices");
            }
        }
        if (supportsFrontierHighRiskBlockadeContent(registry.contentVersion()))
        {
            if (!registry.itemIndex_.contains(kBlockadeSalvageItemId))
                fail("road blockade requires a machine tool set");
            const auto &salvage = registry.item(kBlockadeSalvageItemId);
            if (salvage.category != ItemCategory::Loot || salvage.inventoryWidthCells != 2 ||
                salvage.inventoryHeightCells != 2 || salvage.maxStackSize != 1 ||
                salvage.unitWeightGrams != 3200U || salvage.marketRecyclePrice != 55U ||
                salvage.baseConstructionMaterialValue != 5U ||
                salvage.baseContribution != BaseResourceBundle{0U, 0U, 0U, 16U} ||
                salvage.maximumCharges || salvage.armorProtection || salvage.weaponCondition ||
                salvage.meleeUse || salvage.weaponLight || salvage.nightVision || salvage.weaponUse)
                fail("road blockade machine tool set definition is invalid");
        }
        if (supportsFuelExtractionContent(registry.contentVersion()))
        {
            if (!registry.itemIndex_.contains(kRaidFuelCanId))
                fail("fuel extraction requires a fuel can");
            const auto &fuel = registry.item(kRaidFuelCanId);
            if (fuel.category != ItemCategory::Loot || fuel.inventoryWidthCells != 2 ||
                fuel.inventoryHeightCells != 2 || fuel.maxStackSize != 1 ||
                fuel.unitWeightGrams != 3000 || fuel.marketBuyPrice || fuel.marketRecyclePrice ||
                fuel.baseContribution || fuel.baseConstructionMaterialValue)
                fail("extraction fuel definition is invalid");
            const auto inLootTable = [](const LootTableDefinition &table) {
                return std::any_of(table.entries.begin(), table.entries.end(), [](const auto &entry) {
                    return entry.itemDefinitionId == kRaidFuelCanId;
                });
            };
            const auto inMapGroundItems = [](const MapDefinition &map) {
                return std::any_of(map.groundItems.begin(), map.groundItems.end(), [](const auto &item) {
                    return item.itemDefinitionId == kRaidFuelCanId;
                });
            };
            if (std::any_of(registry.lootTables_.begin(), registry.lootTables_.end(), inLootTable) ||
                std::any_of(registry.maps_.begin(), registry.maps_.end(), inMapGroundItems) ||
                std::any_of(registry.baseManufacturingRecipes_.begin(), registry.baseManufacturingRecipes_.end(),
                    [](const auto &recipe) { return recipe.outputItemDefinitionId == kRaidFuelCanId; }))
                fail("extraction fuel requires its fixed field source");
        }
        if (supportsArmorReadinessContent(registry.contentVersion()))
        {
            if (!registry.itemIndex_.contains(kArmorRepairBlueprintId) ||
                !registry.baseManufacturingRecipeIndex_.contains(kArmorRepairRecipeId))
                fail("armor repair research requires a blueprint and recipe");
            const auto &blueprint = registry.item(kArmorRepairBlueprintId);
            if (blueprint.category != ItemCategory::Loot || blueprint.inventoryWidthCells != 1 ||
                blueprint.inventoryHeightCells != 1 || blueprint.maxStackSize != 1 ||
                blueprint.marketBuyPrice || blueprint.marketRecyclePrice ||
                blueprint.baseContribution || blueprint.baseConstructionMaterialValue)
                fail("armor repair blueprint definition is invalid");

            const auto inLootTable = [](const LootTableDefinition &table) {
                return std::any_of(table.entries.begin(), table.entries.end(), [](const auto &entry) {
                    return entry.itemDefinitionId == kArmorRepairBlueprintId;
                });
            };
            const auto inMapGroundItems = [](const MapDefinition &map) {
                return std::any_of(map.groundItems.begin(), map.groundItems.end(), [](const auto &item) {
                    return item.itemDefinitionId == kArmorRepairBlueprintId;
                });
            };
            if (std::any_of(registry.lootTables_.begin(), registry.lootTables_.end(), inLootTable) ||
                std::any_of(registry.maps_.begin(), registry.maps_.end(), inMapGroundItems) ||
                std::any_of(registry.baseManufacturingRecipes_.begin(), registry.baseManufacturingRecipes_.end(),
                    [](const auto &recipe) { return recipe.outputItemDefinitionId == kArmorRepairBlueprintId; }))
                fail("armor repair blueprint requires its fixed field source");

            const auto &source = registry.map(kArmorRepairBlueprintMapId);
            if ((source.proceduralOutdoor.enabled && source.proceduralOutdoor.layoutVersion >= 4U) ||
                std::none_of(source.raidLootSlots.begin(), source.raidLootSlots.end(),
                    [](const auto &slot) { return slot.route == "resource"; }))
                fail("armor repair blueprint requires a selected resource Loot slot");
        }
        if (supportsThrownIlluminationContent(registry.contentVersion()))
        {
            if (!registry.itemIndex_.contains(kThrownIlluminationItemId) ||
                !registry.baseManufacturingRecipeIndex_.contains(kThrownIlluminationRecipeId))
                fail("thrown illumination requires a field flare and recipe");
            const auto &flare = registry.item(kThrownIlluminationItemId);
            const auto &recipe = registry.baseManufacturingRecipe(kThrownIlluminationRecipeId);
            if (!flare.thrownIlluminationUse || flare.marketBuyPrice || flare.marketRecyclePrice ||
                recipe.outputItemDefinitionId != kThrownIlluminationItemId || recipe.outputQuantity != 2U)
                fail("field flare must be produced by its workshop recipe");
            if (std::any_of(registry.lootTables_.begin(), registry.lootTables_.end(), [](const auto &table) {
                    return std::any_of(table.entries.begin(), table.entries.end(), [](const auto &entry) {
                        return entry.itemDefinitionId == kThrownIlluminationItemId;
                    });
                }) || std::any_of(registry.maps_.begin(), registry.maps_.end(), [](const auto &map) {
                    return std::any_of(map.groundItems.begin(), map.groundItems.end(), [](const auto &item) {
                        return item.itemDefinitionId == kThrownIlluminationItemId;
                    });
                }) || std::count_if(registry.baseManufacturingRecipes_.begin(),
                    registry.baseManufacturingRecipes_.end(), [](const auto &entry) {
                        return entry.outputItemDefinitionId == kThrownIlluminationItemId;
                    }) != 1)
                fail("field flare is workshop-only");
        }
        if (supportsHospitalFloorplanRoutesContent(registry.contentVersion()))
        {
            if (!registry.itemIndex_.contains(kHospitalFloorplanItemId))
                fail("hospital floor plan requires a physical item");
            const auto &floorplan = registry.item(kHospitalFloorplanItemId);
            if (floorplan.category != ItemCategory::Loot || floorplan.inventoryWidthCells != 1 ||
                floorplan.inventoryHeightCells != 1 || floorplan.maxStackSize != 1 ||
                floorplan.marketBuyPrice || floorplan.marketRecyclePrice != 35U ||
                floorplan.baseContribution || floorplan.baseConstructionMaterialValue)
                fail("hospital floor plan definition is invalid");

            if (registry.mapIndex_.contains(kHospitalFloorplanMapId))
            {
                const auto &hospital = registry.map(kHospitalFloorplanMapId);
                const bool hasReceptionSlot = std::any_of(
                    hospital.interiors.begin(), hospital.interiors.end(), [&](const auto &interior) {
                        return std::any_of(interior.lootSlots.begin(), interior.lootSlots.end(),
                            [&](const auto &slot) {
                                return isHospitalFloorplanLootSlot(hospital.id, interior.id, slot.id);
                            });
                    });
                if (!hasReceptionSlot) fail("hospital floor plan reception slot is missing");
            }
            if (std::any_of(registry.lootTables_.begin(), registry.lootTables_.end(), [](const auto &table) {
                    return std::any_of(table.entries.begin(), table.entries.end(), [](const auto &entry) {
                        return entry.itemDefinitionId == kHospitalFloorplanItemId;
                    });
                }) || std::any_of(registry.maps_.begin(), registry.maps_.end(), [](const auto &map) {
                    return std::any_of(map.groundItems.begin(), map.groundItems.end(), [](const auto &item) {
                        return item.itemDefinitionId == kHospitalFloorplanItemId;
                    });
                }) || std::any_of(registry.baseManufacturingRecipes_.begin(),
                    registry.baseManufacturingRecipes_.end(), [](const auto &recipe) {
                        return recipe.outputItemDefinitionId == kHospitalFloorplanItemId;
                    }))
                fail("hospital floor plan requires its fixed reception source");
        }
        if (supportsRaidFractureContent(registry.contentVersion()))
        {
            if (!registry.itemIndex_.contains(kRaidFieldSplintId) ||
                !registry.baseManufacturingRecipeIndex_.contains(kRaidFieldSplintRecipeId))
                fail("content 90 requires the workshop field splint");
            const auto &splint = registry.item(kRaidFieldSplintId);
            const auto &recipe = registry.baseManufacturingRecipe(kRaidFieldSplintRecipeId);
            const auto usesOne = [&](std::string_view id)
            {
                return std::any_of(recipe.inputs.begin(), recipe.inputs.end(), [&](const auto &input) {
                    return input.itemDefinitionId.value() == id && input.quantity == 1U;
                });
            };
            if (splint.category != ItemCategory::Medical || splint.inventoryWidthCells != 1U ||
                splint.inventoryHeightCells != 1U || splint.maxStackSize != 1U ||
                splint.unitWeightGrams != 300U || splint.marketBuyPrice ||
                splint.marketRecyclePrice != 10U || splint.baseContribution ||
                splint.baseConstructionMaterialValue ||
                !splint.medicalUse || splint.medicalUse->effect != MedicalItemEffect::StabilizeFracture ||
                recipe.inputs.size() != 2U || !usesOne("item.medical.bandage_basic") ||
                !usesOne("item.loot.scrap_parts") || recipe.outputItemDefinitionId != kRaidFieldSplintId ||
                recipe.outputQuantity != 1U || recipe.workerCount != 1U || recipe.durationMinutes != 90U)
                fail("hospital field splint definition or recipe is invalid");

            if (registry.mapIndex_.contains(kHospitalFloorplanMapId))
            {
                const auto &hospital = registry.map(kHospitalFloorplanMapId);
                const int ordinaryHealth =
                    registry.enemyCombatDefinition(ordinaryInfectedDefinitionId()).maximumHealth;
                const auto interior = std::find_if(hospital.interiors.begin(), hospital.interiors.end(),
                    [](const auto &space) { return space.id == kHospitalFloorplanSpaceId; });
                if (interior == hospital.interiors.end() ||
                    std::count_if(interior->enemies.begin(), interior->enemies.end(), [ordinaryHealth](const auto &enemy) {
                        return enemy.position.x == kHospitalLowLungeSpawnPosition.x &&
                            enemy.position.y == kHospitalLowLungeSpawnPosition.y &&
                            enemy.maximumHealth == ordinaryHealth;
                    }) != 1 ||
                    !std::any_of(interior->lootSlots.begin(), interior->lootSlots.end(),
                        [&](const auto &slot) { return isHospitalFractureLootSlot(hospital.id, interior->id, slot.id); }))
                    fail("hospital fracture encounter source is missing");
            }
            const auto offersSplint = [](const auto &source) { return source.itemDefinitionId == kRaidFieldSplintId; };
            if (std::any_of(registry.lootTables_.begin(), registry.lootTables_.end(), [&](const auto &table) {
                    return std::any_of(table.entries.begin(), table.entries.end(), offersSplint);
                }) || std::any_of(registry.maps_.begin(), registry.maps_.end(), [&](const auto &map) {
                    return std::any_of(map.groundItems.begin(), map.groundItems.end(), offersSplint);
                }) || std::any_of(registry.baseManufacturingRecipes_.begin(),
                    registry.baseManufacturingRecipes_.end(), [](const auto &candidate) {
                        return candidate.outputItemDefinitionId == kRaidFieldSplintId &&
                            candidate.id != kRaidFieldSplintRecipeId;
                    }))
                fail("field splint requires its fixed encounter or workshop source");
        }
        if (supportsFreightBreachContent(registry.contentVersion()))
        {
            if (!registry.itemIndex_.contains(kFreightBreachWedgesId) ||
                !registry.baseManufacturingRecipeIndex_.contains(kFreightBreachRecipeId))
                fail("freight breach requires workshop wedges");
            const auto &wedges = registry.item(kFreightBreachWedgesId);
            const auto &recipe = registry.baseManufacturingRecipe(kFreightBreachRecipeId);
            if (wedges.category != ItemCategory::Loot || wedges.inventoryWidthCells != 1 ||
                wedges.inventoryHeightCells != 1 || wedges.maxStackSize != 1 ||
                wedges.marketBuyPrice || recipe.inputs.size() != 2U ||
                recipe.outputItemDefinitionId != kFreightBreachWedgesId ||
                recipe.outputQuantity != 1U || recipe.workerCount != 1U || recipe.durationMinutes != 90U)
                fail("freight breach wedges contract is invalid");
        }
        if (supportsHospitalMedicalReserveContent(registry.contentVersion()) &&
            registry.mapIndex_.contains(kHospitalFloorplanMapId))
        {
            const auto &hospital = registry.map(kHospitalFloorplanMapId);
            const auto &districts = hospital.proceduralOutdoor.districtArchetypes;
            const auto hasDistrict = [&](std::string_view id)
            {
                return std::any_of(districts.begin(), districts.end(),
                    [id](const auto &district) {
                        return district.id == id && district.instanceCount == 1U;
                    });
            };
            const bool hasPharmacySlot = std::any_of(
                hospital.interiors.begin(), hospital.interiors.end(), [&](const auto &interior) {
                    return std::any_of(interior.lootSlots.begin(), interior.lootSlots.end(),
                        [&](const auto &slot) {
                            return isHospitalPharmacyLootSlot(hospital.id, interior.id, slot.id);
                        });
                });
            if (!hospital.rescue || hospital.rescue->id != kHospitalMedicalRescueId ||
                hospital.rescue->profession != BaseResidentProfession::Medical ||
                hospital.rescue->ordinaryResidentCount != 1U ||
                hospital.rescue->injuredResidentCount != 1U ||
                hospital.rescue->interactionDurationSeconds != 2.0F ||
                hospital.proceduralOutdoor.layoutVersion < 3U ||
                !hasDistrict(kHospitalRescueParkingDistrict) ||
                !hasDistrict(kHospitalRescueCampusDistrict) ||
                !hasPharmacySlot || !registry.itemIndex_.contains(kHospitalFirstAidStockId))
                fail("hospital rescue and pharmacy require their published content");
        }
        return registry;
    }
    catch (const ContentRegistryError &)
    {
        throw;
    }
    catch (const std::exception &error)
    {
        throw ContentRegistryError{
            std::string{"content JSON is invalid: "} + error.what()};
    }
}

const std::string &
ContentRegistry::contentVersion() const noexcept
{
    return contentVersion_;
}

const std::vector<std::string> &
ContentRegistry::publishedResources() const noexcept
{
    return publishedResources_;
}

const std::vector<ItemDefinition> &
ContentRegistry::items() const noexcept
{
    return items_;
}

const std::vector<ItemDefinitionId> &
ContentRegistry::fixedSupplyItemIds() const noexcept
{
    return fixedSupplyItemIds_;
}

const std::vector<CaliberDefinition> &
ContentRegistry::calibers() const noexcept
{
    return calibers_;
}

const std::vector<LootTableDefinition> &
ContentRegistry::lootTables() const noexcept
{
    return lootTables_;
}

const std::vector<EnemyDeploymentDefinition> &
ContentRegistry::enemyDeployments() const noexcept
{
    return enemyDeployments_;
}

const std::vector<MapDefinition> &
ContentRegistry::maps() const noexcept
{
    return maps_;
}

const std::vector<LoadoutArchetypeDefinition> &
ContentRegistry::loadoutArchetypes() const noexcept
{
    return loadoutArchetypes_;
}

const LoadoutArchetypeDefinition &ContentRegistry::loadoutArchetype(
    const LoadoutArchetypeDefinitionId &id) const
{
    return lookup(
        loadoutArchetypeIndex_,
        loadoutArchetypes_,
        id,
        "loadout archetype");
}

const GunsmithFullMaintenanceDefinition &
ContentRegistry::gunsmithFullMaintenance() const noexcept
{
    return gunsmithFullMaintenance_;
}

const PlayerBaseMedicalDefinition &
ContentRegistry::playerBaseMedical() const noexcept
{
    return playerBaseMedical_;
}

const ResidentMedicalDefinition &
ContentRegistry::residentMedical() const noexcept
{
    return residentMedical_;
}

const BaseOperationsDefinition &ContentRegistry::baseOperations() const noexcept
{
    return baseOperations_;
}

const BaseMoraleDefinition &ContentRegistry::baseMorale() const noexcept
{
    return baseMorale_;
}

const BaseWorkforceDefinition &ContentRegistry::baseWorkforce() const noexcept
{
    return baseWorkforce_;
}

const RegionalOperationsDefinition &
ContentRegistry::regionalOperations() const noexcept
{
    return regionalOperations_;
}

const RegionNodeDefinition &ContentRegistry::regionNode(
    const RegionNodeDefinitionId &id) const
{
    return lookup(regionNodeIndex_, regionalOperations_.nodes, id,
                  "regional node");
}

const RegionalOutpostDefinition &ContentRegistry::regionalOutpost(
    const RegionalOutpostDefinitionId &id) const
{
    return lookup(regionalOutpostIndex_, regionalOperations_.outposts, id,
                  "regional outpost");
}

const RegionalBaseSiteDefinition &ContentRegistry::regionalBaseSite(
    const RegionalBaseSiteDefinitionId &id) const
{
    return lookup(
        regionalBaseSiteIndex_, regionalOperations_.baseSites, id,
        "regional Base site");
}

const RegionRouteDefinition &ContentRegistry::regionRoute(
    const RegionRouteDefinitionId &id) const
{
    return lookup(regionRouteIndex_, regionalOperations_.routes, id,
                  "regional route");
}

const std::vector<BaseCommunityEventDefinition> &
ContentRegistry::baseCommunityEvents() const noexcept
{
    return baseCommunityEvents_;
}

const BaseCommunityEventDefinition &ContentRegistry::baseCommunityEvent(
    const BaseCommunityEventDefinitionId &id) const
{
    return lookup(
        baseCommunityEventIndex_,
        baseCommunityEvents_,
        id,
        "Base community event");
}

std::uint32_t ContentRegistry::basePriorityCycleMinutes() const noexcept
{
    return basePriorityCycleMinutes_;
}

const std::vector<BasePriorityDefinition> &
ContentRegistry::basePriorities() const noexcept
{
    return basePriorities_;
}

const std::vector<BasePriorityPopulationTier> &
ContentRegistry::basePriorityPopulationTiers() const noexcept
{
    return basePriorityPopulationTiers_;
}

const BasePriorityDefinition &ContentRegistry::basePriority(
    const BasePriorityDefinitionId &id) const
{
    return lookup(
        basePriorityIndex_,
        basePriorities_,
        id,
        "Base priority");
}

std::uint32_t ContentRegistry::maximumBaseConstructionMaterials() const noexcept
{
    return maximumBaseConstructionMaterials_;
}

const std::vector<BaseConstructionProjectDefinition> &
ContentRegistry::baseConstructionProjects() const noexcept
{
    return baseConstructionProjects_;
}

const std::vector<BaseFacilityDefinition> &
ContentRegistry::baseFacilities() const noexcept
{
    return baseFacilities_;
}

const BaseFacilityDefinition &ContentRegistry::baseFacility(
    const BaseFacilityDefinitionId &id) const
{
    return lookup(
        baseFacilityIndex_, baseFacilities_, id, "Base facility");
}

const BaseConstructionProjectDefinition &
ContentRegistry::baseConstructionProject(
    const BaseConstructionProjectDefinitionId &id) const
{
    return lookup(
        baseConstructionProjectIndex_,
        baseConstructionProjects_,
        id,
        "Base construction project");
}

const std::vector<BaseManufacturingRecipeDefinition> &
ContentRegistry::baseManufacturingRecipes() const noexcept
{
    return baseManufacturingRecipes_;
}

const BaseManufacturingRecipeDefinition &
ContentRegistry::baseManufacturingRecipe(
    const BaseManufacturingRecipeDefinitionId &id) const
{
    return lookup(
        baseManufacturingRecipeIndex_,
        baseManufacturingRecipes_,
        id,
        "Base manufacturing recipe");
}

const ItemDefinition &
ContentRegistry::item(
    const ItemDefinitionId &id) const
{
    return lookup(itemIndex_, items_, id, "item");
}

const CaliberDefinition &ContentRegistry::caliber(
    const CaliberDefinitionId &id) const
{
    return lookup(caliberIndex_, calibers_, id, "caliber");
}

bool ContentRegistry::ammunitionFitsMagazine(
    const ItemDefinitionId &ammunitionId,
    const ItemDefinitionId &magazineId) const noexcept
{
    try
    {
        const ItemDefinition &ammunition = item(ammunitionId);
        const ItemDefinition &magazine = item(magazineId);
        if (ammunition.category != ItemCategory::Ammunition ||
            magazine.category != ItemCategory::Magazine)
        {
            return false;
        }
        if (ammunition.ammunitionUse.has_value() &&
            magazine.magazineUse.has_value())
        {
            return ammunition.ammunitionUse->caliberDefinitionId ==
                magazine.magazineUse->caliberDefinitionId;
        }
        return magazine.compatibleAmmunitionDefinitionId == ammunitionId;
    }
    catch (...)
    {
        return false;
    }
}

bool ContentRegistry::magazineFitsWeapon(
    const ItemDefinitionId &magazineId,
    const ItemDefinitionId &weaponId) const noexcept
{
    try
    {
        const ItemDefinition &weapon = item(weaponId);
        const ItemDefinition &magazine = item(magazineId);
        if (weapon.category != ItemCategory::Weapon ||
            magazine.category != ItemCategory::Magazine)
        {
            return false;
        }
        return std::find(
                   weapon.compatibleMagazineDefinitionIds.begin(),
                   weapon.compatibleMagazineDefinitionIds.end(),
                   magazineId) != weapon.compatibleMagazineDefinitionIds.end();
    }
    catch (...)
    {
        return false;
    }
}

bool ContentRegistry::ammunitionFitsWeapon(
    const ItemDefinitionId &ammunitionId,
    const ItemDefinitionId &weaponId) const noexcept
{
    try
    {
        const ItemDefinition &weapon = item(weaponId);
        return std::any_of(
            weapon.compatibleMagazineDefinitionIds.begin(),
            weapon.compatibleMagazineDefinitionIds.end(),
            [this, &ammunitionId](const ItemDefinitionId &magazineId)
            {
                return ammunitionFitsMagazine(ammunitionId, magazineId);
            });
    }
    catch (...)
    {
        return false;
    }
}

const LootTableDefinition &
ContentRegistry::lootTable(
    const LootTableDefinitionId &id) const
{
    return lookup(
        lootTableIndex_,
        lootTables_,
        id,
        "loot table");
}

const EnemyDeploymentDefinition &
ContentRegistry::enemyDeployment(
    const EnemyDeploymentDefinitionId &id) const
{
    return lookup(
        enemyDeploymentIndex_,
        enemyDeployments_,
        id,
        "enemy deployment");
}

const MapDefinition &
ContentRegistry::map(
    const MapDefinitionId &id) const
{
    return lookup(mapIndex_, maps_, id, "map");
}

const EnemyCombatDefinition &ContentRegistry::enemyCombatDefinition(
    const EnemyCombatDefinitionId &id) const
{
    const auto found = enemyCombatDefinitions_.find(id);
    if (found == enemyCombatDefinitions_.end())
        throw ContentRegistryError{"unknown enemy combat definition ID"};
    return found->second;
}

const RaidInteriorDefinition &ContentRegistry::raidInterior(
    const RaidSpaceDefinitionId &id) const
{
    for (const MapDefinition &mapDefinition : maps_)
    {
        const auto found = std::find_if(
            mapDefinition.interiors.begin(),
            mapDefinition.interiors.end(),
            [&](const RaidInteriorDefinition &interior)
            { return interior.id == id; });
        if (found != mapDefinition.interiors.end())
        {
            return *found;
        }
    }
    throw ContentRegistryError{"unknown Raid interior definition ID"};
}

std::string_view publishedContentJson() noexcept
{
    return kPublishedContentJson;
}

const ContentRegistry &publishedContentRegistry()
{
    static const ContentRegistry registry =
        ContentRegistry::fromJson(publishedContentJson());
    return registry;
}

const MapDefinition &defaultV0MapDefinition()
{
    static const MapDefinitionId id{"map.v0.test"};
    return publishedContentRegistry().map(id);
}
