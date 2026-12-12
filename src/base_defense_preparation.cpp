#include "base_defense_preparation.h"
#include "base_construction_domain.h"
#include "base_ground_domain.h"
#include "base_defense_positions.h"
#include "base_facility_layout_domain.h"
#include "base_siege_domain.h"
#include "base_world.h"
#include "home_town_progress.h"

void configureProfileBaseSite(BaseWorld &world, const ProfileState &profile)
{
    if (world.baseDefenseActive()) return;
    const auto &home = profile.homeFounding;
    const auto &site = home.established
        ? profile.regionalOperations.technologyCore.baseSiteDefinitionId : kFoundingRegion;
    const auto selected = home.plots.find(site);
    const std::string plot = !home.established ? "survey"
        : selected == home.plots.end() ? "" : selected->second;
    const auto version = plot.empty() ? 1U : home.layoutVersion;
    const bool sameLayout = world.siteDefinitionId() == site.value() &&
        world.plotId() == plot && world.layout().layoutVersion == version;
    const auto parcel = sameLayout ? world.baseParcel()
        : plot.empty() ? generateHomeRegionLayout(site.value()).baseParcel
        : generateFoundingHomeRegionLayout(site.value(), plot, version).baseParcel;

    std::vector<BaseFacilitySpatialOverride> overrides;
    for (const auto &facility : projectBaseFacilityLayout(profile, site, parcel))
        if (const auto kind = baseFacilityPlacementKind(facility.facilityDefinitionId))
            overrides.push_back({*kind, facility.worldCenter,
                baseFacilityInstalled(profile, facility.facilityDefinitionId)});
    world.configureSite(site.value(), std::move(overrides), plot, version);
    if (version == kFixedHomeTownLayout)
        world.setTownClearanceStage(
            static_cast<unsigned>(home.town.clearanceSeconds / kHomeTownClearStageSeconds));
}

BaseDefenseWarningSnapshot prepareBaseDefenseWarning(const ProfileState &p,
                                                     const ContentRegistry &content)
{
    BaseDefenseWarningSnapshot warning{baseSiegeEventId(p), {}};
    BaseWorld world;
    configureProfileBaseSite(world, p);
    const RegionalBaseSiteDefinitionId site{world.siteDefinitionId()};
    const auto &plot = world.plotId();
    world.configureGroundBlockers(projectBaseGroundMovementBlockers(p, content, site));
    BaseDefenseSnapshot s;
    s.eventId = warning.eventId;
    s.siegeSequence = p.baseSiege.siegeSequence;
    s.rulesVersion = kFortifiedBaseDefenseRulesVersion;
    // FNV over explicit identity only: inventory/revision/countdown cannot reroll lanes.
    s.seed = 14695981039346656037ULL;
    for (const auto part : std::initializer_list<std::string_view>{s.eventId, site.value(), plot})
    {
        for (unsigned char c : part) { s.seed ^= c; s.seed *= 1099511628211ULL; }
        s.seed ^= 255U; s.seed *= 1099511628211ULL;
    }
    s.frozenPopulation = p.basePopulation.ordinaryResidents;
    s.frozenMoraleTier = static_cast<std::uint32_t>(p.baseMorale.tier);
    s.frozenSiteThreat = content.regionalBaseSite(site).dailyBaseThreatUnits;
    for (const auto &[id, record] : p.baseFortifications.instances)
    {
        if (!record.slot) continue;
        const auto *definition = content.findFortification(record.definition);
        if (!definition) return warning;
        const auto slots = baseDefensePositionCandidates(world.layout(), plot, *definition);
        const auto side = static_cast<std::size_t>(record.slot->side);
        if (side >= slots.size() || slots[side].key != *record.slot || !slots[side].available)
            return warning;
        const auto &bounds = slots[side].footprint;
        s.fortifications.push_back({id, record.definition, *record.slot,
            {bounds.position, bounds.size}, definition->maximumDurability,
            definition->maximumDurability, definition->maximumDurability});
    }
    // Prove with every installed remnant repaired, so allowed warning repairs
    // cannot close a previously accepted route. No source world is rebuilt.
    warning.layout = world.prepareBaseDefenseSnapshot(std::move(s),
        content.enemyCombatDefinition(ordinaryInfectedDefinitionId()));
    return warning;
}
