#pragma once

#include "content_registry.h"
#include <set>
#include <nlohmann/json_fwd.hpp>

namespace content_json
{
using Json = nlohmann::json;

[[noreturn]]
void fail(const std::string &message);
const Json &requiredObject(
    const Json &parent,
    std::string_view field);
const Json &requiredArray(
    const Json &parent,
    std::string_view field);
std::string requiredString(
    const Json &parent,
    std::string_view field);
bool requiredBool(
    const Json &parent,
    std::string_view field);
std::optional<std::string> optionalString(
    const Json &parent,
    std::string_view field);
std::uint32_t optionalUint(
    const Json &parent,
    std::string_view field);
std::uint32_t requiredPositiveUint(
    const Json &parent,
    std::string_view field);
int requiredPositiveInt(
    const Json &parent,
    std::string_view field);
std::int32_t requiredSignedInt(
    const Json &parent,
    std::string_view field);
float requiredFiniteFloat(
    const Json &parent,
    std::string_view field,
    bool mustBePositive = false);
Vec2 parseVec2(
    const Json &parent,
    std::string_view field);
bool hasPrefix(
    std::string_view value,
    std::string_view prefix) noexcept;
void requirePublishedResource(
    const std::set<std::string> &resources,
    const std::string &path,
    std::string_view owner);
} // namespace content_json

// One reader owns the transient cross-table indexes for a single load.
// The public registry never exposes a JSON type or a partially built table.
struct ContentRegistry::Reader
{
    using Json = content_json::Json;

    ContentRegistry &registry;
    const Json &root;
    bool requiresEnemyDefinitionReferences{};
    std::set<std::string> resources;
    std::set<RescueDefinitionId> rescueDefinitionIds;
    std::set<RaidExtractionPermissionDefinitionId> extractionPermissionIds;
    std::set<std::string> investigationPointIds;
    std::set<RaidSpaceDefinitionId> raidSpaceDefinitionIds;

    Reader(ContentRegistry &target, const Json &source) : registry(target), root(source) {}

    void readCombatDefinitions();
    int enemyMaximumHealth(const Json &value) const;
    void readBaseServices();
    void readMoraleAndWorkforce();
    void readRegionalOperations();
    void readBaseConstruction();
    void readResourcesAndCalibers();
    void readItems();
    void readThrowables(const Json &itemValue, ItemDefinition &definition) const;
    void readMeleeAndComponents(const Json &itemValue, ItemDefinition &definition) const;
    void readDevices(const Json &itemValue, ItemDefinition &definition) const;
    void readStorageAndContribution(const Json &itemValue, ItemDefinition &definition) const;
    void readAmmunition(const Json &itemValue, ItemDefinition &definition) const;
    void validateItem(const ItemDefinition &definition) const;
    void validateItemLinks();
    void readPriorities();
    void readManufacturing();
    void readLootTables();
    void readEnemyDeployments();
    void readMaps();
    void readOutdoorGeneration(const Json &mapValue, MapDefinition &definition);
    void readMapLayout(const Json &mapValue, MapDefinition &definition);
    void readRescues(const Json &mapValue, MapDefinition &definition);
    void readHighRiskArea(const Json &mapValue, MapDefinition &definition);
    void readSpawnPairs(const Json &mapValue, MapDefinition &definition);
    void readInteriors(const Json &mapValue, MapDefinition &definition);
    void validateMapBounds(const MapDefinition &definition) const;
    void validateSpawnPairs(const MapDefinition &definition) const;
    void readMapAccess(const Json &mapValue, MapDefinition &definition);
    void readLoadouts();
    void validateRegionLinks();
    void validateRegionalActivities();
    void validateItemSources();
    void validateHospitalAndFreight();
};
