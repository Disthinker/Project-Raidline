#include "content_registry_reader.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <utility>
#include <nlohmann/json.hpp>

using namespace content_json;

namespace content_json
{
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
    bool mustBePositive)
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
} // namespace content_json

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
        // The first failing contract is part of the existing content diagnostics.
        Reader reader{registry, root};
        reader.readCombatDefinitions();
        reader.readBaseServices();
        reader.readMoraleAndWorkforce();
        reader.readRegionalOperations();
        reader.readBaseConstruction();
        reader.readResourcesAndCalibers();
        reader.readItems();
        reader.validateItemLinks();
        reader.readPriorities();
        reader.readManufacturing();
        reader.readLootTables();
        reader.readEnemyDeployments();
        reader.readMaps();
        reader.readLoadouts();
        reader.validateRegionLinks();
        reader.validateRegionalActivities();
        reader.validateItemSources();
        reader.validateHospitalAndFreight();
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

void ContentRegistry::Reader::readCombatDefinitions()
{
    requiresEnemyDefinitionReferences =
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
}

int ContentRegistry::Reader::enemyMaximumHealth(const Json &value) const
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
}

void ContentRegistry::Reader::readResourcesAndCalibers()
{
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
}

void ContentRegistry::Reader::readLootTables()
{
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
}

void ContentRegistry::Reader::readEnemyDeployments()
{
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
}

void ContentRegistry::Reader::readLoadouts()
{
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
    const auto validateArchetypeItems = [this](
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
}
