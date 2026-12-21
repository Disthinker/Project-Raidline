#include "content_registry.h"
#include "published_content_json.h"
#include <algorithm>

namespace
{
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
            (weapon.weaponUse && weapon.weaponUse->fixedCapacity) ||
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
        if (weapon.weaponUse && weapon.weaponUse->fixedCapacity)
        {
            const auto &round = item(ammunitionId);
            const auto &standard = item(*weapon.compatibleAmmunitionDefinitionId);
            return round.category == ItemCategory::Ammunition && round.ammunitionUse &&
                standard.ammunitionUse &&
                round.ammunitionUse->caliberDefinitionId == standard.ammunitionUse->caliberDefinitionId;
        }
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
