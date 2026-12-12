#include "content_registry_reader.h"
#include <algorithm>
#include <limits>

using content_json::fail;

void ContentRegistry::Reader::validateRegionLinks()
{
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
}

void ContentRegistry::Reader::validateRegionalActivities()
{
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
}

void ContentRegistry::Reader::validateItemSources()
{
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
}

void ContentRegistry::Reader::validateHospitalAndFreight()
{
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
}
