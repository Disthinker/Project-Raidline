#include "base_corpse_domain.h"
#include "weapon_ammo_domain.h"
#include "raid_corpse_search.h"
#include "raid_fire_support_domain.h"
#include "raid_squad_domain.h"
#include "raid_lifecycle.h"
#include "self_recovery_domain.h"
#include "chest_rig_layout_migration.h"
#include "tactical_device_domain.h"
#include "weapon_component_domain.h"
#include "profile_state.h"
#include "inventory_domain.h"
#include "base_fortification_domain.h"
#include "base_defense_ownership.h"
#include "home_founding_domain.h"
#include "home_town_progress.h"
#include "base_wish_expedition.h"

#include "base_engineering_training_domain.h"
#include "base_population_domain.h"
#include "base_morale_domain.h"
#include "base_resident_medical_domain.h"
#include "base_workforce_domain.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <bit>
#include <cmath>
#include <limits>
#include <iterator>
#include <numeric>
#include <stdexcept>
#include <type_traits>

#include "alpha_content_ids.h"
#include "base_construction_domain.h"
#include "base_facility_layout_domain.h"
#include "base_resource_domain.h"
#include "recovery_task_domain.h"
#include "regional_operations_domain.h"

namespace
{
constexpr InventoryGridSize kStashSize{24, 16};
constexpr InventoryGridSize kBaseIntakeSize{20, 12};
const std::string kWarehouseCatalogGrantTransaction{
    "bootstrap.warehouse_catalog.content_54"};
const std::string kHistoricalDeveloperWarehouseCatalogGrantTransaction{
    "developer.warehouse_catalog.content_63"};

class WarehouseCatalogCapacityError final : public std::runtime_error
{
public:
    using std::runtime_error::runtime_error;
};

bool validBasePriorityState(
    const BasePriorityState &state,
    std::uint64_t elapsedWorldMinutes,
    const ContentRegistry &content) noexcept
{
    try
    {
        const auto &definitions = content.basePriorities();
        const std::uint64_t cycleMinutes =
            content.basePriorityCycleMinutes();
        if (state.wishes.empty() || definitions.empty() ||
            cycleMinutes == 0U)
        {
            return false;
        }
        const std::uint64_t expectedCycle =
            elapsedWorldMinutes <= kInitialWorldMinute
                ? 0U
                : (elapsedWorldMinutes - kInitialWorldMinute) /
                      cycleMinutes;
        if (state.cycleIndex != expectedCycle ||
            state.frozenPopulation > kMaximumOrdinaryResidents ||
            state.wishes.size() > 3U)
        {
            return false;
        }
        std::set<BasePriorityDefinitionId> unique;
        if (state.focus && !isBaseWishActive(state, *state.focus))
            return false;
        for (const BasePriorityWishState &wish : state.wishes)
        {
            if (!wish.definitionId.valid() ||
                !unique.insert(wish.definitionId).second ||
                content.basePriority(wish.definitionId).id != wish.definitionId)
            {
                return false;
            }
        }
        if (state.migratedLegacyCycle)
        {
            return state.wishes.size() == 1U;
        }
        const std::vector<BasePriorityDefinitionId> expected =
            selectBasePriorityDefinitions(
                expectedCycle,
                state.frozenPopulation,
                content);
        return state.wishes.size() == expected.size();
    }
    catch (...)
    {
        return false;
    }
}

bool overlaps(
    GridPosition leftOrigin,
    InventoryFootprint left,
    GridPosition rightOrigin,
    InventoryFootprint right) noexcept
{
    return leftOrigin.x < rightOrigin.x + right.width &&
           leftOrigin.x + left.width > rightOrigin.x &&
           leftOrigin.y < rightOrigin.y + right.height &&
           leftOrigin.y + left.height > rightOrigin.y;
}

bool overlaps(ContentRect left, ContentRect right) noexcept
{
    return left.position.x < right.position.x + right.size.x &&
           left.position.x + left.size.x > right.position.x &&
           left.position.y < right.position.y + right.size.y &&
           left.position.y + left.size.y > right.position.y;
}

bool pointInside(
    GridPosition point,
    GridPosition origin,
    InventoryFootprint footprint) noexcept
{
    return point.x >= origin.x && point.y >= origin.y &&
           point.x < origin.x + footprint.width &&
           point.y < origin.y + footprint.height;
}

void hashBytes(std::uint64_t &hash, std::string_view value) noexcept
{
    for (const unsigned char byte : value)
    {
        hash ^= byte;
        hash *= 1099511628211ULL;
    }
}

template <typename Integer>
void hashInteger(std::uint64_t &hash, Integer value) noexcept
{
    using Unsigned = std::make_unsigned_t<Integer>;
    Unsigned unsignedValue = static_cast<Unsigned>(value);
    for (std::size_t index = 0; index < sizeof(Integer); ++index)
    {
        hash ^= static_cast<unsigned char>(unsignedValue & 0xffU);
        hash *= 1099511628211ULL;
        unsignedValue >>= 8U;
    }
}

void hashEmergencyPower(std::uint64_t &hash, const BaseEmergencyPowerState &power) noexcept
{
    hashBytes(hash, "base-emergency-power-v1");
    hashInteger(hash, static_cast<std::uint32_t>(power.target));
    hashInteger(hash, power.remainingMinutes);
    hashInteger(hash, power.activeJobId.value_or(0U));
    hashInteger(hash, power.advancedThroughWorldMinute);
}

bool validPowerJobBonus(std::uint32_t bonus, std::uint64_t start, std::uint64_t finish,
                        std::uint64_t current) noexcept
{
    return start <= current && start < finish && bonus <= current - start &&
        bonus <= (finish - start) / 2U + (finish - start) % 2U;
}

bool validResidentTreatmentCost(
    const ActiveResidentTreatment &treatment, const ContentRegistry &content)
{
    if (treatment.usesMedicalReserve)
        return supportsHospitalMedicalReserveContent(content.contentVersion()) &&
            treatment.consumedContribution == 0U;
    return treatment.consumedContribution >= content.residentMedical().requiredContribution;
}

bool validEmergencyPower(
    const BaseEmergencyPowerState &power, const BaseConstructionState &construction,
    std::uint64_t minute, std::optional<BaseServiceJobId> workshop,
    std::optional<BaseServiceJobId> medical)
{
    const auto generator = construction.facilities.find(kBaseGeneratorFacilityId);
    if (generator == construction.facilities.end() || power.remainingMinutes == 0 ||
        power.remainingMinutes > 180U || power.advancedThroughWorldMinute > minute ||
        (power.target != BaseEmergencyPowerTarget::Workshop &&
         power.target != BaseEmergencyPowerTarget::ResidentMedical))
        return false;
    if (!power.activeJobId) return true;
    const bool isWorkshop = power.target == BaseEmergencyPowerTarget::Workshop;
    static const BaseFacilityDefinitionId workshopId{"base_facility.workshop"};
    static const BaseFacilityDefinitionId medicalId{"base_facility.medical"};
    const auto targetFacility = construction.facilities.find(isWorkshop ? workshopId : medicalId);
    return generator->second == BaseConstructionState::FacilityPlacement::Installed &&
        targetFacility != construction.facilities.end() &&
        targetFacility->second == BaseConstructionState::FacilityPlacement::Installed &&
        power.activeJobId == (isWorkshop ? workshop : medical);
}

void hashFloat(std::uint64_t &hash, float value) noexcept
{
    hashInteger(hash, std::bit_cast<std::uint32_t>(value));
}

bool containerAccepts(
    const ProfileState &profile,
    const ContentRegistry &content,
    ProfileContainerId container,
    const ItemDefinition &item)
{
    if (container.kind == ProfileContainerKind::MedicalReserve)
        return isMedicalReserveItem(item.definitionId);
    if (container.kind != ProfileContainerKind::AssetCompartment)
    {
        return true;
    }

    const AssetRecord *owner = profile.assets.find(container.ownerAssetId);
    if (owner == nullptr)
    {
        return false;
    }
    const ItemDefinition &ownerDefinition =
        content.item(owner->definitionId);
    ContainerCompartmentDefinition compartment;
    try { compartment = profileCompartmentDefinition(profile,ownerDefinition,container.compartmentIndex); }
    catch (...) { return false; }
    return compartment.pocketKind == ContainerPocketKind::General ||
           item.category == ItemCategory::Magazine;
}

bool placementWithinContainer(
    const ProfileState &profile,
    const ContentRegistry &content,
    ProfileContainerId container,
    GridPosition origin,
    const ItemDefinition &definition,
    ItemOrientation orientation)
{
    InventoryGridSize size{};
    try
    {
        size = profileContainerSize(profile, content, container);
    }
    catch (...)
    {
        return false;
    }

    if (!containerAccepts(profile, content, container, definition))
    {
        return false;
    }

    const InventoryFootprint footprint =
        inventoryFootprint(definition, orientation);
    if (footprint.width <= 0 || footprint.height <= 0 ||
        origin.x < 0 || origin.y < 0 ||
        origin.x > size.width - footprint.width ||
        origin.y > size.height - footprint.height)
    {
        return false;
    }

    if (container.kind == ProfileContainerKind::Stash &&
        profile.stashLayoutVersion == 1 &&
        !stashFootprintFitsPage(origin, footprint))
        return false;

    return true;
}

bool placementFits(
    const ProfileState &profile,const ContentRegistry &content,ProfileContainerId container,
    GridPosition origin,const ItemDefinition &definition,ItemOrientation orientation,
    std::optional<AssetInstanceId> ignoredAsset)
{
    if(!placementWithinContainer(profile,content,container,origin,definition,orientation))return false;
    if (container.kind == ProfileContainerKind::Stash && profile.pendingRaid &&
        (profile.pendingRaid->fireSupport || !profile.pendingRaid->squadMembers.empty()) &&
        raidFireSupportReservedStashOverlap(profile, content, origin, definition, orientation, ignoredAsset))
        return false;
    const InventoryFootprint footprint=inventoryFootprint(definition,orientation);
    for (const AssetRecord *other : assetsInContainer(profile, container))
    {
        if (ignoredAsset.has_value() &&
            other->instanceId == *ignoredAsset)
        {
            continue;
        }
        const auto *stored = std::get_if<StoredAssetLocation>(&other->location);
        const ItemDefinition &otherDefinition =
            content.item(other->definitionId);
        if (overlaps(
                origin,
                footprint,
                stored->origin,
                inventoryFootprint(otherDefinition, other->orientation)))
        {
            return false;
        }
    }
    return true;
}

void placeNewAsset(
    ProfileState &profile,
    const ContentRegistry &content,
    const ItemDefinitionId &definitionId,
    std::uint32_t quantity = 1)
{
    const ItemDefinition &definition = content.item(definitionId);
    const auto origin = findFirstProfileFit(
        profile,
        content,
        ProfileContainerId::stash(),
        definition,
        ItemOrientation::Degrees0);
    if (!origin.has_value())
    {
        throw std::runtime_error{"new Alpha profile does not fit in Stash"};
    }
    static_cast<void>(profile.assets.create(
        definition,
        StoredAssetLocation{ProfileContainerId::stash(), *origin},
        quantity));
}

std::size_t populatePublishedWarehouseCatalog(
    ProfileState &profile,
    const ContentRegistry &content)
{
    std::vector<const ItemDefinition *> definitions;
    definitions.reserve(content.items().size());
    for (const ItemDefinition &definition : content.items())
    {
        if (definition.compatibilityOnly) continue;
        // Workshop-only outputs and fixed field loot are earned in play.
        if (definition.definitionId.value() == "item.medical.bandage_roll_basic" ||
            definition.definitionId == kExpanding545AmmunitionId ||
            definition.definitionId == kFreightCrateKeyId ||
            definition.definitionId == kRaidFuelCanId ||
            definition.definitionId == kArmorRepairBlueprintId ||
            definition.definitionId == kHospitalFloorplanItemId ||
            definition.definitionId == kFieldIntelligenceDocumentId ||
            definition.definitionId == kFreightBreachWedgesId ||
            definition.definitionId == kRaidFieldSplintId ||
            definition.definitionId == kThrownIlluminationItemId)
        {
            continue;
        }
        // Tactical equipment is purchased, never an automatic catalog grant.
        if (!definition.weaponLight && !definition.nightVision && !definition.battery && !definition.meleeUse && !definition.noiseDecoyUse && !definition.grenadeUse &&
            !definition.smokeUse && !definition.fireZoneUse && !definition.alarmUse &&
            !(definition.weaponComponent &&
              (definition.weaponComponent->slot == WeaponComponentSlot::Muzzle ||
               definition.weaponComponent->slot == WeaponComponentSlot::Optic)))
            definitions.push_back(&definition);
    }
    std::stable_sort(
        definitions.begin(),
        definitions.end(),
        [](const ItemDefinition *left, const ItemDefinition *right)
        {
            const int leftArea =
                left->inventoryWidthCells * left->inventoryHeightCells;
            const int rightArea =
                right->inventoryWidthCells * right->inventoryHeightCells;
            return leftArea != rightArea
                ? leftArea > rightArea
                : left->definitionId < right->definitionId;
        });

    std::size_t addedDefinitionCount{};
    for (const ItemDefinition *definition : definitions)
    {
        AssetRecord *ordinaryStack{};
        bool alreadyStored{};
        for (const auto &[assetId, asset] : profile.assets.records())
        {
            const auto *stored =
                std::get_if<StoredAssetLocation>(&asset.location);
            if (asset.definitionId != definition->definitionId ||
                stored == nullptr ||
                stored->container != ProfileContainerId::stash())
            {
                continue;
            }
            if (definition->maxStackSize == 1U)
            {
                alreadyStored = true;
                break;
            }
            if (!asset.reliefBatchId.has_value())
            {
                ordinaryStack = profile.assets.findMutable(assetId);
                alreadyStored = true;
                break;
            }
        }
        if (alreadyStored)
        {
            if (ordinaryStack != nullptr)
            {
                ordinaryStack->quantity = definition->maxStackSize;
            }
            continue;
        }

        const std::array<ItemOrientation, 2> orientations{
            ItemOrientation::Degrees0,
            ItemOrientation::Degrees90};
        std::optional<GridPosition> origin;
        ItemOrientation orientation{ItemOrientation::Degrees0};
        const std::size_t orientationCount = definition->canRotate ? 2U : 1U;
        for (std::size_t index = 0; index < orientationCount; ++index)
        {
            origin = findFirstProfileFit(
                profile,
                content,
                ProfileContainerId::stash(),
                *definition,
                orientations[index]);
            if (origin.has_value())
            {
                orientation = orientations[index];
                break;
            }
        }
        if (!origin.has_value())
        {
            throw WarehouseCatalogCapacityError{
                "warehouse has insufficient space for the published catalog"};
        }
        const AssetInstanceId assetId = profile.assets.create(
            *definition,
            StoredAssetLocation{ProfileContainerId::stash(), *origin},
            definition->maxStackSize);
        AssetRecord *created = profile.assets.findMutable(assetId);
        if (created == nullptr)
        {
            throw std::logic_error{"warehouse catalog asset was not created"};
        }
        created->orientation = orientation;
        ++addedDefinitionCount;
    }
    return addedDefinitionCount;
}

WarehouseCatalogGrantReceipt grantWarehouseCatalog(
    ProfileState &profile,
    const ContentRegistry &content,
    const std::string &transactionId,
    std::string_view pendingRaidMessage)
{
    if (profile.committedTransactions.contains(transactionId))
    {
        return {true, true, false, 0U, profile.revision, {}};
    }
    if (profile.pendingRaid.has_value())
    {
        return {false, false, false, 0U, profile.revision,
                std::string{pendingRaidMessage}};
    }
    if (profile.revision == std::numeric_limits<ProfileRevision>::max())
    {
        return {false, false, false, 0U, profile.revision,
                "profile revision cannot advance"};
    }

    ProfileState candidate = profile;
    std::size_t addedDefinitionCount{};
    try
    {
        addedDefinitionCount =
            populatePublishedWarehouseCatalog(candidate, content);
    }
    catch (const WarehouseCatalogCapacityError &error)
    {
        return {false, false, true, 0U, profile.revision, error.what()};
    }
    catch (const std::exception &error)
    {
        return {false, false, false, 0U, profile.revision, error.what()};
    }
    candidate.committedTransactions.emplace(transactionId);
    ++candidate.revision;
    const ProfileValidationResult validation =
        validateProfileState(candidate, content);
    if (!validation.valid)
    {
        return {false, false, false, 0U, profile.revision,
                validation.message};
    }
    profile = std::move(candidate);
    return {true, false, false, addedDefinitionCount, profile.revision, {}};
}
}

ProfileContainerId ProfileContainerId::stash() noexcept
{
    return ProfileContainerId{};
}

ProfileContainerId ProfileContainerId::baseIntake() noexcept
{
    return ProfileContainerId{ProfileContainerKind::BaseIntake, 0, 0};
}

ProfileContainerId ProfileContainerId::legacyOverflow() noexcept
{
    return ProfileContainerId{ProfileContainerKind::LegacyOverflow, 0, 0};
}

ProfileContainerId ProfileContainerId::medicalReserve() noexcept
{
    return {ProfileContainerKind::MedicalReserve, 0, 0};
}

bool isMedicalReserveItem(const ItemDefinitionId &definitionId) noexcept
{
    const auto value = definitionId.value();
    return definitionId == kHospitalFirstAidStockId || value == "item.medical.bandage_roll_basic" ||
        definitionId == alpha_content::medkit || definitionId == alpha_content::bandage ||
        definitionId == alpha_content::tourniquet;
}

bool isMedicalReserveAsset(const AssetRecord &asset) noexcept
{
    const auto *stored = std::get_if<StoredAssetLocation>(&asset.location);
    return stored && stored->container.kind == ProfileContainerKind::MedicalReserve;
}

ProfileContainerId ProfileContainerId::compartment(
    AssetInstanceId ownerAssetId,
    std::uint32_t compartmentIndex) noexcept
{
    return ProfileContainerId{
        ProfileContainerKind::AssetCompartment,
        ownerAssetId,
        compartmentIndex};
}

AssetInstanceId AssetRegistry::nextAssetId() const noexcept
{
    return nextAssetId_;
}

AssetRegistry &AssetRegistry::operator=(const AssetRegistry &source)
{
    if (this == &source) return *this;
    auto destination = records_.begin();
    for (const auto &[id, record] : source.records_)
    {
        while (destination != records_.end() && destination->first < id)
            destination = records_.erase(destination);
        if (destination != records_.end() && destination->first == id)
        {
            // Copy the complete value, including ordered magazine rounds,
            // chamber, location variant and future fields; never share it.
            destination->second = record;
            ++destination;
        }
        else
        {
            records_.emplace_hint(destination, id, record);
        }
    }
    records_.erase(destination, records_.end());
    nextAssetId_ = source.nextAssetId_;
    return *this;
}

void AssetRegistry::setNextAssetIdForLoad(AssetInstanceId nextAssetId)
{
    if (nextAssetId == 0)
    {
        throw std::invalid_argument{"next asset ID must be positive"};
    }
    nextAssetId_ = nextAssetId;
}

AssetInstanceId AssetRegistry::create(
    const ItemDefinition &definition,
    AssetLocation location,
    std::uint32_t quantity,
    std::optional<std::string> reliefBatchId)
{
    if (nextAssetId_ == 0 ||
        nextAssetId_ == std::numeric_limits<AssetInstanceId>::max() ||
        quantity == 0 || quantity > definition.maxStackSize)
    {
        throw std::invalid_argument{"invalid asset creation request"};
    }

    const AssetInstanceId id = nextAssetId_++;
    AssetRecord record{
        id,
        definition.definitionId,
        quantity,
        ItemOrientation::Degrees0,
        definition.maximumCharges,
        definition.armorProtection.has_value()
            ? definition.armorProtection->maximumDurability
            : definition.weaponCondition.has_value()
                ? definition.weaponCondition->maximumDurabilityCenti
                : definition.meleeUse ? definition.meleeUse->maximumDurabilityCenti : 0U,
        definition.armorProtection.has_value()
            ? definition.armorProtection->maximumDurability
            : definition.weaponCondition.has_value()
                ? definition.weaponCondition->maximumDurabilityCenti
                : definition.meleeUse ? definition.meleeUse->maximumDurabilityCenti : 0U,
        std::move(reliefBatchId),
        {},
        std::nullopt,
        WeaponMalfunctionType::None,
        std::move(location)};
    if (definition.weaponLight || definition.nightVision) record.deviceState = TacticalDeviceState{};
    if (definition.weaponUse) record.fireMode = definition.weaponUse->defaultFireMode;
    if (!records_.emplace(id, std::move(record)).second)
    {
        throw std::logic_error{"asset ID allocation collided"};
    }
    return id;
}

bool AssetRegistry::insertLoaded(AssetRecord record)
{
    if (record.instanceId == 0)
    {
        return false;
    }
    return records_.emplace(record.instanceId, std::move(record)).second;
}

bool AssetRegistry::erase(AssetInstanceId instanceId) noexcept
{
    return records_.erase(instanceId) == 1U;
}

const AssetRecord *AssetRegistry::find(AssetInstanceId instanceId) const noexcept
{
    const auto found = records_.find(instanceId);
    return found == records_.end() ? nullptr : &found->second;
}

AssetRecord *AssetRegistry::findMutable(AssetInstanceId instanceId) noexcept
{
    const auto found = records_.find(instanceId);
    return found == records_.end() ? nullptr : &found->second;
}

const std::map<AssetInstanceId, AssetRecord> &
AssetRegistry::records() const noexcept
{
    return records_;
}

WarehouseCatalogGrantReceipt grantPublishedWarehouseCatalog(
    ProfileState &profile,
    const ContentRegistry &content)
{
    return grantWarehouseCatalog(
        profile,
        content,
        kWarehouseCatalogGrantTransaction,
        "warehouse catalog cannot be granted during a Raid");
}

WarehouseCatalogGrantReceipt grantDeveloperWarehouseCatalog(
    ProfileState &profile,
    const ContentRegistry &content)
{
    return grantWarehouseCatalog(
        profile,
        content,
        content.contentVersion() == kGunsmithFirstBatchContentVersion
            ? kFirstBatchDeveloperWarehouseCatalogTransaction : kHistoricalDeveloperWarehouseCatalogGrantTransaction,
        "developer warehouse catalog cannot be granted during a Raid");
}

ProfileState makeNewAlphaProfile(
    std::string profileId,
    const ContentRegistry &content)
{
    if (profileId.empty())
    {
        throw std::invalid_argument{"profile ID must not be empty"};
    }

    ProfileState profile;
    profile.profileId = std::move(profileId);
    profile.currency = 200;
    profile.regionalOperations.activeBaseNodeId =
        content.regionalOperations().initialBaseNodeId;
    const auto initialSite = std::find_if(
        content.regionalOperations().baseSites.begin(),
        content.regionalOperations().baseSites.end(),
        [&](const RegionalBaseSiteDefinition &site)
        { return site.nodeId == profile.regionalOperations.activeBaseNodeId; });
    if (initialSite == content.regionalOperations().baseSites.end())
    {
        throw std::logic_error{"initial regional Base site is missing"};
    }
    profile.regionalOperations.technologyCore = TechnologyCoreState{
        "technology_core.primary", initialSite->id};
    for (const RegionalBaseSiteDefinition &site :
         content.regionalOperations().baseSites)
    {
        profile.regionalOperations.baseSites.emplace(
            site.id,
            RegionalBaseSiteState{
                site.initiallyUnlocked,
                site.uniqueFeatureInitiallyRepaired});
    }
    for (const RegionalOutpostDefinition &outpost :
         content.regionalOperations().outposts)
    {
        profile.regionalOperations.outposts.emplace(
            outpost.id,
            RegionalOutpostState{outpost.initiallyUnlocked});
    }
    for (const BaseFacilityDefinition &facility : content.baseFacilities())
    {
        if (facility.initiallyOwned)
        {
            profile.baseConstruction.facilities.emplace(
                facility.id,
                facility.initiallyInstalled
                    ? BaseConstructionState::FacilityPlacement::Installed
                    : BaseConstructionState::FacilityPlacement::Reserve);
            if (!facility.initiallyInstalled)
            {
                profile.baseConstruction.facilityReserveStartedWorldMinutes
                    .emplace(
                        facility.id,
                        profile.worldClock.elapsedWorldMinutes);
            }
        }
    }
    initializeBaseFacilityLayouts(profile, content);

    const bool currentArsenal = content.contentVersion() == kGunsmithFirstBatchContentVersion;
    placeNewAsset(profile, content, currentArsenal ? alpha_content::rifle : ItemDefinitionId{"item.weapon.rifle_basic"});
    placeNewAsset(profile, content, currentArsenal ? alpha_content::pistol : ItemDefinitionId{"item.weapon.pistol_basic"});
    placeNewAsset(profile, content, alpha_content::chestRig);
    placeNewAsset(profile, content, alpha_content::backpack);
    for (int index = 0; index < 3; ++index)
    {
        placeNewAsset(profile, content, alpha_content::magazine);
    }
    for (int index = 0; index < 2; ++index)
    {
        placeNewAsset(profile, content, alpha_content::pistolMagazine);
    }
    placeNewAsset(profile, content, alpha_content::ammunition, 60);
    placeNewAsset(profile, content, alpha_content::ammunition, 30);
    for (int index = 0; index < 2; ++index)
    {
        placeNewAsset(profile, content, alpha_content::medkit);
    }
    placeNewAsset(profile, content, alpha_content::bandage);
    placeNewAsset(profile, content, alpha_content::tourniquet);
    placeNewAsset(profile, content, alpha_content::painkiller);
    placeNewAsset(profile, content, alpha_content::helmet);
    placeNewAsset(profile, content, alpha_content::bodyArmor);
    placeNewAsset(profile, content, alpha_content::weaponMaintenanceKit);
    placeNewAsset(profile, content, alpha_content::armorMaintenanceKit);
    profile.committedTransactions.emplace(
        kWarehouseCatalogGrantTransaction);

    static_cast<void>(synchronizeBasePriorityThrough(profile, content));
    static_cast<void>(synchronizeBaseCommunityEventThrough(profile, content));

    const ProfileValidationResult validation =
        validateProfileState(profile, content);
    if (!validation.valid)
    {
        throw std::logic_error{validation.message};
    }
    return profile;
}

ProfileState makeNewPublishedProfile(
    std::string profileId,
    const ContentRegistry &content)
{
    ProfileState profile = makeNewAlphaProfile(
        std::move(profileId), content);
    static_cast<void>(populatePublishedWarehouseCatalog(profile, content));
    const ProfileValidationResult validation =
        validateProfileState(profile, content);
    if (!validation.valid)
    {
        throw std::runtime_error{validation.message};
    }
    return profile;
}

InventoryGridSize profileContainerSize(
    const ProfileState &profile,
    const ContentRegistry &content,
    ProfileContainerId container)
{
    if (container.kind != ProfileContainerKind::AssetCompartment &&
        (container.ownerAssetId != 0 || container.compartmentIndex != 0))
        throw std::out_of_range{"root container identity is invalid"};
    if (container.kind == ProfileContainerKind::LegacyOverflow)
    {
        if (profile.stashLayoutVersion != 1)
            throw std::out_of_range{"legacy warehouse cannot contain migration overflow"};
        return kStashSize;
    }
    if (container.kind == ProfileContainerKind::Stash)
    {
        return kStashSize;
    }
    if (container.kind == ProfileContainerKind::BaseIntake)
    {
        return kBaseIntakeSize;
    }
    if (container.kind == ProfileContainerKind::MedicalReserve)
    {
        if (!supportsHospitalMedicalReserveContent(content.contentVersion()))
            throw std::out_of_range{"medical reserve is unavailable in this content version"};
        return kMedicalReserveGridSize;
    }
    if (container.kind != ProfileContainerKind::AssetCompartment)
        throw std::out_of_range{"unknown container kind"};
    const AssetRecord *owner = profile.assets.find(container.ownerAssetId);
    if (owner == nullptr)
    {
        throw std::out_of_range{"container owner does not exist"};
    }
    const ItemDefinition &definition = content.item(owner->definitionId);
    const auto compartment = profileCompartmentDefinition(
        profile, definition, container.compartmentIndex);
    return InventoryGridSize{compartment.width, compartment.height};
}

std::vector<const AssetRecord *> assetsInContainer(
    const ProfileState &profile,
    ProfileContainerId container)
{
    std::vector<const AssetRecord *> result;
    for (const auto &[id, asset] : profile.assets.records())
    {
        static_cast<void>(id);
        const auto *stored = std::get_if<StoredAssetLocation>(&asset.location);
        if (stored != nullptr && stored->container == container)
        {
            result.push_back(&asset);
        }
    }
    return result;
}

std::optional<AssetInstanceId> equippedAsset(
    const ProfileState &profile,
    EquipmentSlotKind slot) noexcept
{
    for (const auto &[id, asset] : profile.assets.records())
    {
        const auto *equipped = std::get_if<EquippedAssetLocation>(&asset.location);
        if (equipped != nullptr && equipped->slot == slot)
        {
            return id;
        }
    }
    return std::nullopt;
}

std::optional<AssetInstanceId> installedMagazine(
    const ProfileState &profile,
    AssetInstanceId weaponAssetId) noexcept
{
    for (const auto &[id, asset] : profile.assets.records())
    {
        const auto *installed =
            std::get_if<InstalledMagazineLocation>(&asset.location);
        if (installed != nullptr &&
            installed->weaponAssetId == weaponAssetId)
        {
            return id;
        }
    }
    return std::nullopt;
}

bool assetIsCarried(
    const ProfileState &profile,
    AssetInstanceId instanceId) noexcept
{
    std::set<AssetInstanceId> visited;
    AssetInstanceId current = instanceId;
    while (current != 0 && visited.insert(current).second)
    {
        const AssetRecord *asset = profile.assets.find(current);
        if (asset == nullptr)
        {
            return false;
        }
        if (std::holds_alternative<EquippedAssetLocation>(asset->location))
        {
            return true;
        }
        if (const auto *stored =
                std::get_if<StoredAssetLocation>(&asset->location))
        {
            if (stored->container.kind !=
                ProfileContainerKind::AssetCompartment)
            {
                return false;
            }
            current = stored->container.ownerAssetId;
            continue;
        }
        if (const auto *installed =
                std::get_if<InstalledMagazineLocation>(&asset->location))
        {
            current = installed->weaponAssetId;
            continue;
        }
        if (const auto *installed =
                std::get_if<InstalledWeaponComponentLocation>(&asset->location))
        {
            current = installed->weaponAssetId;
            continue;
        }
        if(const auto *held=std::get_if<BaseReloadHeldMagazineLocation>(&asset->location))
        {current=held->weaponAssetId;continue;}
        if(const auto *held=std::get_if<TrainingHeldMagazineLocation>(&asset->location))
        {current=held->weaponAssetId;continue;}
        if (const auto *held = std::get_if<RaidReloadHeldMagazineLocation>(&asset->location))
        {
            current = held->weaponAssetId;
            continue;
        }
        if (const auto *battery = std::get_if<InstalledDeviceBatteryLocation>(&asset->location))
        {
            current = battery->deviceAssetId;
            continue;
        }
        if (const auto *mount = std::get_if<InstalledHelmetDeviceLocation>(&asset->location))
        {
            current = mount->helmetAssetId;
            continue;
        }
        return false;
    }
    return false;
}

bool publishedBaseFacilityLevel(
    const BaseConstructionState &state,
    BaseFacilityUpgradeTarget target,
    const ContentRegistry &content) noexcept
{
    const std::uint32_t level = baseFacilityLevel(state, target);
    if (level == 1U)
    {
        return true;
    }
    if (level == 0U)
    {
        return std::any_of(
            content.baseConstructionProjects().begin(),
            content.baseConstructionProjects().end(),
            [target](const BaseConstructionProjectDefinition &definition)
            {
                return definition.target == target &&
                    definition.requiredLevel == 0U;
            });
    }
    return std::any_of(
        content.baseConstructionProjects().begin(),
        content.baseConstructionProjects().end(),
        [target, level](const BaseConstructionProjectDefinition &definition)
        {
            return definition.target == target &&
                definition.targetLevel == level;
        });
}

namespace
{
bool validBaseMoraleSnapshot(
    const BaseMoraleState &morale,
    const BaseCommunityEventState &event,
    std::string_view profileId,
    const WorldClockState &worldClock,
    const ContentRegistry &content) noexcept
{
    try
    {
        const WorldClockProjection clock = projectWorldClock(worldClock);
        const bool validTier =
            morale.tier == BaseMoraleTier::Low ||
            morale.tier == BaseMoraleTier::Stable ||
            morale.tier == BaseMoraleTier::High;
        const bool validTrend =
            morale.trend == BaseMoraleTrend::Falling ||
            morale.trend == BaseMoraleTrend::Steady ||
            morale.trend == BaseMoraleTrend::Rising;
        const BaseResourceBundle &shortfall =
            morale.lastLedger.resourceShortfall;
        const std::uint64_t expectedCycle =
            clock.completedDays / content.baseMorale().eventCycleDays;
        return validTier && validTrend &&
            morale.resolvedDayCount <= clock.completedDays &&
            morale.supportedRecoveryDays <
                content.baseMorale().recoveryDaysFromLow &&
            (morale.tier == BaseMoraleTier::Low ||
             morale.consecutiveLowDays == 0U) &&
            morale.lastLedger.dayIndex <= morale.resolvedDayCount &&
            morale.lastLedger.bedShortfall <= kMaximumOrdinaryResidents &&
            morale.lastLedger.netScore >= -9 &&
            morale.lastLedger.netScore <= 9 &&
            shortfall.food <= kMaximumBaseResource &&
            shortfall.hygiene <= kMaximumBaseResource &&
            shortfall.morale <= kMaximumBaseResource &&
            shortfall.security <= kMaximumBaseResource &&
            event.definitionId.valid() &&
            event.cycleIndex == expectedCycle &&
            event.definitionId == selectBaseCommunityEvent(
                profileId,
                expectedCycle,
                content);
    }
    catch (...)
    {
        return false;
    }
}
}

bool assetIsBaseAccessible(
    const ProfileState &profile,
    AssetInstanceId instanceId) noexcept
{
    std::set<AssetInstanceId> visited;
    AssetInstanceId current = instanceId;
    while (current != 0 && visited.insert(current).second)
    {
        const AssetRecord *asset = profile.assets.find(current);
        if (asset == nullptr)
        {
            return false;
        }
        if (std::holds_alternative<EquippedAssetLocation>(asset->location))
        {
            return true;
        }
        if (const auto *stored =
                std::get_if<StoredAssetLocation>(&asset->location))
        {
            if (stored->container.kind == ProfileContainerKind::Stash ||
                stored->container.kind == ProfileContainerKind::BaseIntake)
            {
                return true;
            }
            if (stored->container.kind !=
                ProfileContainerKind::AssetCompartment)
            {
                return false;
            }
            current = stored->container.ownerAssetId;
            continue;
        }
        if (const auto *installed =
                std::get_if<InstalledMagazineLocation>(&asset->location))
        {
            current = installed->weaponAssetId;
            continue;
        }
        if (const auto *installed =
                std::get_if<InstalledWeaponComponentLocation>(&asset->location))
        {
            current = installed->weaponAssetId;
            continue;
        }
        if (const auto *battery = std::get_if<InstalledDeviceBatteryLocation>(&asset->location))
        {
            current = battery->deviceAssetId;
            continue;
        }
        if (const auto *mount = std::get_if<InstalledHelmetDeviceLocation>(&asset->location))
        {
            current = mount->helmetAssetId;
            continue;
        }
        return false;
    }
    return false;
}

namespace
{
const AssetRecord *inventoryOwnershipRoot(
    const AssetRegistry &assets, AssetInstanceId id) noexcept
{
    // A bounded walk fails closed on malformed ownership cycles.
    for (std::size_t depth = 0; depth < assets.records().size(); ++depth)
    {
        const auto *asset = assets.find(id);
        if (!asset)
            return nullptr;
        const auto &location = asset->location;
        if (const auto *stored = std::get_if<StoredAssetLocation>(&location);
            stored && stored->container.kind == ProfileContainerKind::AssetCompartment)
            id = stored->container.ownerAssetId;
        else if (const auto *magazine = std::get_if<InstalledMagazineLocation>(&location))
            id = magazine->weaponAssetId;
        else if (const auto *component = std::get_if<InstalledWeaponComponentLocation>(&location))
            id = component->weaponAssetId;
        else if (const auto *retained = std::get_if<RetainedRaidMagazineLocation>(&location))
            id = retained->weaponAssetId;
        else if (const auto *device = std::get_if<InstalledHelmetDeviceLocation>(&location))
            id = device->helmetAssetId;
        else if (const auto *battery = std::get_if<InstalledDeviceBatteryLocation>(&location))
            id = battery->deviceAssetId;
        else
            return asset;
    }
    return nullptr;
}
}

bool assetIsInStashOrEquipped(const ProfileState &profile, AssetInstanceId id) noexcept
{
    const auto *root = inventoryOwnershipRoot(profile.assets, id);
    if (!root) return false;
    const auto *stored = std::get_if<StoredAssetLocation>(&root->location);
    return std::holds_alternative<EquippedAssetLocation>(root->location) ||
        (stored && stored->container == ProfileContainerId::stash());
}

std::optional<AssetInstanceId> raidDroppedBackpackRoot(
    const ProfileState &profile, AssetInstanceId assetId) noexcept
{
    if (!profile.pendingRaid || !profile.pendingRaid->backpackRecoveryEnabled)
        return std::nullopt;
    const auto *root = inventoryOwnershipRoot(profile.assets, assetId);
    const auto *ground = root
        ? std::get_if<RaidDroppedBackpackLocation>(&root->location)
        : nullptr;
    if (ground && ground->raidId == profile.pendingRaid->raidId)
        return root->instanceId;
    return std::nullopt;
}

bool raidBackpackHasDeploymentOrigin(
    const PendingRaidSnapshot &raid, const AssetRecord &asset) noexcept
{
    if (raid.startingAssets)
    {
        const auto *original = raid.startingAssets->find(asset.instanceId);
        const auto *root = original && original->definitionId == asset.definitionId
            ? inventoryOwnershipRoot(*raid.startingAssets, asset.instanceId)
            : nullptr;
        if (root && std::holds_alternative<EquippedAssetLocation>(root->location) &&
            std::find(raid.carriedRootAssetIds.begin(), raid.carriedRootAssetIds.end(),
                root->instanceId) != raid.carriedRootAssetIds.end())
            return true;
    }
    return std::any_of(raid.loot.begin(), raid.loot.end(), [&](const auto &loot) {
        return loot.collected && loot.assetId == asset.instanceId &&
            loot.definitionId == asset.definitionId;
    });
}

std::vector<AssetInstanceId> carriedAssetIds(const ProfileState &profile)
{
    std::vector<AssetInstanceId> result;
    for (const auto &[id, asset] : profile.assets.records())
    {
        static_cast<void>(asset);
        if (assetIsCarried(profile, id))
        {
            result.push_back(id);
        }
    }
    return result;
}

std::uint64_t carriedWeightGrams(
    const ProfileState &profile,
    const ContentRegistry &content) noexcept
{
    constexpr std::uint64_t maximum =
        std::numeric_limits<std::uint64_t>::max();
    std::uint64_t total{};
    const auto add = [&total](std::uint64_t value)
    {
        if (value > maximum - total)
        {
            total = maximum;
            return;
        }
        total += value;
    };

    try
    {
        for (AssetInstanceId assetId : carriedAssetIds(profile))
        {
            const AssetRecord *asset = profile.assets.find(assetId);
            if (asset == nullptr)
            {
                return maximum;
            }
            const ItemDefinition &definition =
                content.item(asset->definitionId);
            add(static_cast<std::uint64_t>(definition.unitWeightGrams) *
                asset->quantity);

            for (const MagazineRoundRecord &round : asset->magazineRounds)
            {
                add(content.item(round.definitionId).unitWeightGrams);
            }
            if (asset->chamberedRound.has_value())
            {
                add(content.item(
                        asset->chamberedRound->definitionId)
                        .unitWeightGrams);
            }
        }
    }
    catch (...)
    {
        return maximum;
    }
    return total;
}

std::optional<AssetInstanceId> profileAssetAtCell(
    const ProfileState &profile,
    const ContentRegistry &content,
    ProfileContainerId container,
    GridPosition cell) noexcept
{
    try
    {
        for (const AssetRecord *asset : assetsInContainer(profile, container))
        {
            const auto &location = std::get<StoredAssetLocation>(asset->location);
            if (pointInside(
                    cell,
                    location.origin,
                    inventoryFootprint(
                        content.item(asset->definitionId),
                        asset->orientation)))
            {
                return asset->instanceId;
            }
        }
    }
    catch (...)
    {
    }
    return std::nullopt;
}

bool stashFootprintFitsPage(GridPosition origin, InventoryFootprint footprint) noexcept
{
    return origin.x >= 0 && origin.y >= 0 &&
        origin.x < 24 && origin.y < 16 &&
        footprint.width > 0 && footprint.height > 0 &&
        footprint.width <= 8 - origin.x % 8 &&
        footprint.height <= 8 - origin.y % 8;
}

bool assetIsLegacyOverflowAsset(
    const ProfileState &profile, AssetInstanceId instanceId) noexcept
{
    // Bound the walk without allocating from this noexcept query.
    for (std::size_t depth = 0; depth <= profile.assets.records().size(); ++depth)
    {
        const auto *asset = profile.assets.find(instanceId);
        if (!asset) return false;
        if (const auto *stored = std::get_if<StoredAssetLocation>(&asset->location))
        {
            if (stored->container.kind == ProfileContainerKind::LegacyOverflow) return true;
            if (stored->container.kind != ProfileContainerKind::AssetCompartment) return false;
            instanceId = stored->container.ownerAssetId;
        }
        else if (const auto *installed = std::get_if<InstalledMagazineLocation>(&asset->location))
            instanceId = installed->weaponAssetId;
        else if (const auto *component = std::get_if<InstalledWeaponComponentLocation>(&asset->location))
            instanceId = component->weaponAssetId;
        else if (const auto *battery = std::get_if<InstalledDeviceBatteryLocation>(&asset->location))
            instanceId = battery->deviceAssetId;
        else if (const auto *mount = std::get_if<InstalledHelmetDeviceLocation>(&asset->location))
            instanceId = mount->helmetAssetId;
        else return false;
    }
    return false;
}

ProfileValidationResult migrateLegacyStashPages(
    ProfileState &profile, const ContentRegistry &content)
{
    if (profile.stashLayoutVersion == 1) return {true, {}};
    if (profile.stashLayoutVersion != 0 || profile.pendingRaid ||
        profile.revision == std::numeric_limits<ProfileRevision>::max())
        return {false, "warehouse migration requires a recovered legacy profile"};
    const auto before = validateProfileState(profile, content);
    if (!before.valid) return before;
    ProfileState candidate = profile;
    struct Relocation { AssetInstanceId id; GridPosition origin; };
    std::vector<Relocation> crossed;
    for (const auto &[id, asset] : candidate.assets.records())
    {
        const auto *stored = std::get_if<StoredAssetLocation>(&asset.location);
        if (stored && stored->container == ProfileContainerId::stash() &&
            !stashFootprintFitsPage(stored->origin,
                inventoryFootprint(content.item(asset.definitionId), asset.orientation)))
            crossed.push_back({id, stored->origin});
    }
    candidate.stashLayoutVersion = 1;
    // Remove all crossed roots from placement consideration first. Original
    // coordinates are nonoverlapping and remain a safe fallback in overflow.
    for (const auto &move : crossed)
        candidate.assets.findMutable(move.id)->location =
            StoredAssetLocation{ProfileContainerId::legacyOverflow(), move.origin};
    for (const auto &move : crossed)
    {
        auto *asset = candidate.assets.findMutable(move.id);
        const auto &definition = content.item(asset->definitionId);
        std::optional<GridPosition> destination;
        const GridPosition pageOrigin{move.origin.x / 8 * 8, move.origin.y / 8 * 8};
        for (int y = 0; y < 8 && !destination; ++y)
            for (int x = 0; x < 8 && !destination; ++x)
            {
                GridPosition at{pageOrigin.x + x, pageOrigin.y + y};
                if (profilePlacementFits(candidate, content, ProfileContainerId::stash(),
                                         at, definition, asset->orientation, asset->instanceId))
                    destination = at;
            }
        if (!destination)
            destination = findFirstProfileFit(candidate, content, ProfileContainerId::stash(),
                                              definition, asset->orientation, asset->instanceId);
        if (destination)
            asset->location = StoredAssetLocation{ProfileContainerId::stash(), *destination};
    }
    ++candidate.revision;
    const auto after = validateProfileState(candidate, content);
    if (!after.valid) return after;
    profile = std::move(candidate);
    return {true, {}};
}

std::optional<GridPosition> findFirstProfileFit(
    const ProfileState &profile,
    const ContentRegistry &content,
    ProfileContainerId container,
    const ItemDefinition &definition,
    ItemOrientation orientation,
    std::optional<AssetInstanceId> ignoredAsset) noexcept
{
    try
    {
        // Migration overflow is never an automatic destination.
        if (container.kind == ProfileContainerKind::LegacyOverflow)
            return std::nullopt;
        const InventoryGridSize size =
            profileContainerSize(profile, content, container);
        if (container.kind == ProfileContainerKind::Stash &&
            profile.stashLayoutVersion == 1)
        {
            for (int page = 0; page < 6; ++page)
                for (int y = 0; y < 8; ++y)
                    for (int x = 0; x < 8; ++x)
                    {
                        GridPosition origin{(page % 3) * 8 + x, (page / 3) * 8 + y};
                        if (placementFits(profile, content, container, origin,
                                          definition, orientation, ignoredAsset))
                            return origin;
                    }
            return std::nullopt;
        }
        for (int y = 0; y < size.height; ++y)
        {
            for (int x = 0; x < size.width; ++x)
            {
                const GridPosition origin{x, y};
                if (placementFits(
                        profile,
                        content,
                        container,
                        origin,
                        definition,
                        orientation,
                        ignoredAsset))
                {
                    return origin;
                }
            }
        }
    }
    catch (...)
    {
    }
    return std::nullopt;
}

bool profilePlacementWithinContainer(
    const ProfileState &profile,const ContentRegistry &content,ProfileContainerId container,
    GridPosition origin,const ItemDefinition &definition,ItemOrientation orientation) noexcept
{
    try{return canUseItemOrientation(definition,orientation) && placementWithinContainer(profile,content,container,origin,definition,orientation);}
    catch(...){return false;}
}

bool profilePlacementFits(
    const ProfileState &profile,
    const ContentRegistry &content,
    ProfileContainerId container,
    GridPosition origin,
    const ItemDefinition &definition,
    ItemOrientation orientation,
    std::optional<AssetInstanceId> ignoredAsset) noexcept
{
    try
    {
        return placementFits(
            profile,
            content,
            container,
            origin,
            definition,
            orientation,
            ignoredAsset);
    }
    catch (...)
    {
        return false;
    }
}

ProfileValidationResult validateProfileState(
    const ProfileState &profile,
    const ContentRegistry &content)
{
    if (profile.rationPolicy != BaseRationPolicy::Standard && profile.rationPolicy != BaseRationPolicy::Conserve)
        return {false, "invalid base ration policy"};
    if (!supportsBaseRationPolicyContent(content.contentVersion()) &&
        (profile.rationPolicy != BaseRationPolicy::Standard || profile.baseMorale.lastLedger.rationPolicyLimited ||
         (profile.pendingRaid && profile.pendingRaid->travel.startingBaseMorale.lastLedger.rationPolicyLimited)))
        return {false, "base ration policy requires compatible content"};
    if (profile.chestRigLayoutVersion > 1)
        return {false, "unsupported chest rig layout version"};
    if (profile.stashLayoutVersion > 1)
        return {false, "unsupported warehouse layout version"};
    const auto knownExtractionPermission = [&content](const RaidExtractionPermissionDefinitionId &id)
    {
        return std::any_of(content.maps().begin(), content.maps().end(),
            [&](const MapDefinition &map)
            { return map.credentialExtraction && map.credentialExtraction->permissionId == id; });
    };
    for (const auto &id : profile.raidExtractionPermissions)
        if (!knownExtractionPermission(id))
            return {false, "Raid extraction permission is unknown"};
    if (const auto squad = validateRaidSquad(profile, content); !squad.valid) return squad;
    if (const auto components = validateWeaponComponents(profile, content); !components.valid)
        return components;
    if (const auto devices = validateTacticalDevices(profile, content); !devices.valid) return devices;
    if (const auto magazines = validateRaidMagazineLocations(profile, content); !magazines.valid) return magazines;
    if (const auto recovery = validateBaseMagazineRecovery(profile,content); !recovery.valid) return recovery;
    if (const auto corpses=validateBaseCorpseRecords(profile,content); !corpses.valid) return corpses;
    if(profile.basePlayerEffects)
        if(const auto effects=validateBasePlayerEffectsRecovery(*profile.basePlayerEffects,profile,content);!effects.valid)return effects;

    if (profile.profileId.empty() || profile.revision == 0 ||
        profile.nextBaseServiceJobId == 0 ||
        profile.assets.nextAssetId() == 0 ||
        profile.currentHealth < 0 || profile.currentHealth > 100 ||
        (profile.currentHealth == 0 && !profile.pendingRaid.has_value() && !profile.activeBaseDefense))
    {
        return {false, "profile header is invalid"};
    }
    if (!validMedicalStatus(profile.medicalStatus) ||
        (profile.medicalStatus.legFractured && !supportsRaidFractureContent(content.contentVersion())))
    {
        return {false, "profile medical status is invalid"};
    }
    const auto validIntelligenceArchive = [&content](
        const RaidIntelligenceArchiveState &archive) noexcept
    {
        for (const auto &[mapId, counts] : archive.counts)
        {
            try
            {
                static_cast<void>(content.map(mapId));
            }
            catch (...)
            {
                return false;
            }
            bool ownsAnyIntelligence = false;
            for (std::uint32_t count : counts)
            {
                if (count > kRaidIntelligenceArchiveLimit)
                {
                    return false;
                }
                ownsAnyIntelligence = ownsAnyIntelligence || count > 0U;
            }
            if (!ownsAnyIntelligence)
            {
                return false;
            }
        }
        return true;
    };
    if (!validIntelligenceArchive(profile.raidIntelligence))
    {
        return {false, "Raid intelligence archive is invalid"};
    }
    for (const RaidSpaceDefinitionId &interiorId :
         profile.raidInteriorIntelligence.knownLayouts)
    {
        try
        {
            static_cast<void>(content.raidInterior(interiorId));
        }
        catch (...)
        {
            return {false, "Raid interior intelligence archive is invalid"};
        }
    }
    try
    {
        if (content.regionNode(
                profile.regionalOperations.activeBaseNodeId).kind !=
            RegionNodeKind::Base)
        {
            return {false, "regional active Base node is invalid"};
        }
    }
    catch (...)
    {
        return {false, "regional active Base node is unknown"};
    }
    if (profile.regionalOperations.baseSites.size() !=
        content.regionalOperations().baseSites.size())
    {
        return {false, "regional Base site state set is incomplete"};
    }
    bool activeBaseSiteUnlocked{};
    const RegionalBaseSiteDefinition *activeBaseSite{};
    for (const RegionalBaseSiteDefinition &definition :
         content.regionalOperations().baseSites)
    {
        const auto found = profile.regionalOperations.baseSites.find(
            definition.id);
        if (found == profile.regionalOperations.baseSites.end())
        {
            return {false, "regional Base site state is missing"};
        }
        if (found->second.uniqueFeatureRepaired &&
            !found->second.unlocked &&
            !definition.uniqueFeatureInitiallyRepaired)
        {
            return {false,
                    "locked regional Base site has a repaired feature"};
        }
        if (definition.nodeId ==
            profile.regionalOperations.activeBaseNodeId)
        {
            activeBaseSiteUnlocked = found->second.unlocked;
            activeBaseSite = &definition;
        }
        if (definition.outpostDefinitionId.has_value())
        {
            const auto outpost = profile.regionalOperations.outposts.find(
                *definition.outpostDefinitionId);
            if (outpost == profile.regionalOperations.outposts.end() ||
                outpost->second.unlocked != found->second.unlocked)
            {
                return {false,
                        "regional Base site and outpost unlock state differ"};
            }
        }
    }
    if (!activeBaseSiteUnlocked)
    {
        return {false, "regional active Base site is locked"};
    }
    if (!validHomeFoundingState(profile))
        return {false, "Home founding state is invalid"};
    if (activeBaseSite == nullptr ||
        profile.regionalOperations.technologyCore.instanceId !=
            "technology_core.primary" ||
        (profile.homeFounding.established &&
         profile.regionalOperations.technologyCore.baseSiteDefinitionId !=
            activeBaseSite->id))
    {
        return {false, "technology core and active Base site disagree"};
    }
    std::uint32_t establishedOutposts{};
    BaseProfessionCounts regionalStaffByProfession{};
    if (profile.regionalOperations.outposts.size() !=
        content.regionalOperations().outposts.size())
    {
        return {false, "regional outpost state set is incomplete"};
    }
    for (const RegionalOutpostDefinition &definition :
         content.regionalOperations().outposts)
    {
        const auto found = profile.regionalOperations.outposts.find(
            definition.id);
        if (found == profile.regionalOperations.outposts.end())
        {
            return {false, "regional outpost state is missing"};
        }
        const RegionalOutpostState &state = found->second;
        std::uint32_t assigned{};
        for (std::size_t index{}; index < state.assignedStaff.size(); ++index)
        {
            assigned += state.assignedStaff[index];
            regionalStaffByProfession[index] += state.assignedStaff[index];
        }
        establishedOutposts += state.established ? 1U : 0U;
        if ((state.established && !state.unlocked) ||
            (state.disrupted && !state.established) ||
            assigned > definition.requiredStaff ||
            (!state.established && assigned != 0U) ||
            state.shortcutOperationsSinceRestoration >
                definition.safeShortcutOperations ||
            (!state.established &&
             state.shortcutOperationsSinceRestoration != 0U) ||
            (state.disrupted &&
             state.shortcutOperationsSinceRestoration !=
                 definition.safeShortcutOperations))
        {
            return {false, "regional outpost state is invalid"};
        }
        if (activeBaseSite->outpostDefinitionId ==
                std::optional<RegionalOutpostDefinitionId>{definition.id} &&
            (state.established || assigned != 0U))
        {
            return {false, "active Base cannot also operate as an outpost"};
        }
    }
    if (establishedOutposts >
        content.regionalOperations().maximumEstablishedOutposts)
    {
        return {false, "regional outpost capacity is exceeded"};
    }
    const BaseSiegeState &siege = profile.baseSiege;
    if (const auto result = validateBaseFortifications(profile, content); !result.valid)
        return result;
    if (const auto result = validateDefenseWarning(profile, content); !result.valid)
        return result;
    if (siege.raidThreatUnits > kBaseSiegeThreatThreshold ||
        siege.populationThreatUnits > kBaseSiegeThreatThreshold ||
        siege.siteThreatUnits > kBaseSiegeThreatThreshold ||
        static_cast<std::uint64_t>(siege.raidThreatUnits) +
                siege.populationThreatUnits + siege.siteThreatUnits >
            kBaseSiegeThreatThreshold ||
        siege.resolvedDayCount >
            projectWorldClock(profile.worldClock).completedDays ||
        siege.warningRemainingSeconds > kBaseSiegeWarningSeconds ||
        (!siege.warningActive && siege.warningRemainingSeconds != 0U) ||
        (siege.warningActive &&
         totalBaseThreat(siege) < kBaseSiegeThreatThreshold) ||
        (siege.lastOutcome == BaseSiegeOutcome::None &&
         (siege.lastSecuritySpent != 0U ||
          siege.lastPopulationLost != 0U)) ||
        siege.lastPopulationLost > 1U || siege.lastResolvedSequence > siege.siegeSequence)
    {
        return {false, "Base siege state is invalid"};
    }
    if (profile.activeBaseDefense)
    {
        const auto &defense = *profile.activeBaseDefense;
        std::string message;
        const auto plot=profile.homeFounding.plots.find(activeBaseSite->id);
        const std::string expectedPlot=plot==profile.homeFounding.plots.end()?"":plot->second;
        if ((profile.baseDefenseWarning && defense.rulesVersion != kFortifiedBaseDefenseRulesVersion) ||
            (defense.rulesVersion == kFortifiedBaseDefenseRulesVersion &&
             (!profile.baseDefenseWarning || !profile.baseDefenseWarning->layout ||
              !matchesDefenseWarning(defense, *profile.baseDefenseWarning->layout))) ||
            profile.pendingRaid || profile.homePerimeter.activeOuting || siege.warningActive ||
            defense.eventId != baseSiegeEventId(profile) ||
            defense.siegeSequence != siege.siegeSequence ||
            defense.siegeSequence <= siege.lastResolvedSequence ||
            defense.siteDefinitionId != activeBaseSite->id.value() || defense.plotId != expectedPlot ||
            !validateBaseDefenseSnapshot(defense,message) ||
            !validateDefenseFortificationOwnership(profile, content, defense).valid)
            return {false, "Base defense checkpoint is invalid: " + message};
    }
    const BaseResourceBundle &resources = profile.baseResources.pool;
    const BaseResourceBundle &shortfall =
        profile.baseResources.lastShortfall;
    if (resources.food > kMaximumBaseResource ||
        resources.hygiene > kMaximumBaseResource ||
        resources.morale > kMaximumBaseResource ||
        resources.security > kMaximumBaseResource ||
        shortfall.food > kMaximumBaseResource ||
        shortfall.hygiene > kMaximumBaseResource ||
        shortfall.morale > kMaximumBaseResource ||
        shortfall.security > kMaximumBaseResource)
    {
        return {false, "Base resource state is invalid"};
    }
    for (const auto &[definitionId, category] :
         profile.baseSupplyPolicy.assignments)
    {
        const ItemDefinition *definition{};
        try
        {
            definition = &content.item(definitionId);
        }
        catch (...)
        {
            return {false, "Base supply policy item is unknown"};
        }
        if (!definition->baseContribution.has_value())
        {
            return {false, "Base supply policy item has no contribution"};
        }
        const BaseResourceBundle &value = *definition->baseContribution;
        const bool valid =
            (category == BaseSupplyCategory::Food && value.food > 0U) ||
            (category == BaseSupplyCategory::Medical &&
             value.hygiene > 0U) ||
            (category == BaseSupplyCategory::Recreation &&
             value.morale > 0U) ||
            (category == BaseSupplyCategory::Security &&
             value.security > 0U);
        if (!valid)
        {
            return {false, "Base supply policy category is invalid"};
        }
    }
    const WorldClockProjection clock = projectWorldClock(profile.worldClock);
    if (profile.baseResources.resolvedDemandCycleCount > clock.completedDays)
    {
        return {false, "Base demand cycle is ahead of the world clock"};
    }
    if (!validBaseMoraleSnapshot(
            profile.baseMorale,
            profile.baseCommunityEvent,
            profile.profileId,
            profile.worldClock,
            content))
    {
        return {false, "Base morale state is invalid"};
    }
    std::uint64_t professionResidents{};
    std::uint64_t injuredByProfession{};
    for (std::size_t index = 0; index < kBaseResidentProfessionCount; ++index)
    {
        professionResidents +=
            profile.basePopulation.professionResidents[index];
        injuredByProfession +=
            profile.basePopulation.injuredByProfession[index];
        if (profile.basePopulation.injuredByProfession[index] >
            profile.basePopulation.professionResidents[index])
        {
            return {false, "Base profession injury state is invalid"};
        }
    }
    if (profile.basePopulation.ordinaryResidents >
            kMaximumOrdinaryResidents ||
        profile.basePopulation.bedCapacity > kMaximumBedCapacity ||
        profile.basePopulation.injuredResidents >
            profile.basePopulation.ordinaryResidents ||
        professionResidents != profile.basePopulation.ordinaryResidents ||
        injuredByProfession != profile.basePopulation.injuredResidents)
    {
        return {false, "Base population state is invalid"};
    }
    const BaseWorkforceProjection workforce = projectBaseWorkforce(profile);
    BaseProfessionCounts assignedByProfession{};
    for (const auto &worker : {
             profile.baseWorkforce.workshopWorker,
             profile.baseWorkforce.medicalWorker})
    {
        if (worker.has_value() &&
            baseProfessionIndex(*worker) < assignedByProfession.size())
        {
            ++assignedByProfession[baseProfessionIndex(*worker)];
        }
    }
    for (std::size_t index{}; index < assignedByProfession.size(); ++index)
    {
        assignedByProfession[index] += regionalStaffByProfession[index];
    }
    if (profile.activeEngineeringTraining)
        ++assignedByProfession[baseProfessionIndex(BaseResidentProfession::General)];
    if (profile.pendingRaid && profile.pendingRaid->fireSupport)
        ++assignedByProfession[baseProfessionIndex(BaseResidentProfession::Combat)];
    if (profile.pendingRaid)
        assignedByProfession[baseProfessionIndex(BaseResidentProfession::Combat)] +=
            static_cast<std::uint32_t>(profile.pendingRaid->squadMembers.size());
    bool professionAssignmentsValid = true;
    for (std::size_t index = 0; index < assignedByProfession.size(); ++index)
    {
        const std::uint32_t healthy =
            profile.basePopulation.professionResidents[index] -
            profile.basePopulation.injuredByProfession[index];
        professionAssignmentsValid = professionAssignmentsValid &&
            assignedByProfession[index] <= healthy;
    }
    if (workforce.assignedResidents > workforce.healthyResidents ||
        !professionAssignmentsValid ||
        (profile.baseWorkforce.workshopWorker.has_value() &&
         !baseFacilityAcceptsProfession(
             BaseFacilityStaffingKind::Workshop,
             *profile.baseWorkforce.workshopWorker)) ||
        (profile.baseWorkforce.medicalWorker.has_value() &&
         !baseFacilityAcceptsProfession(
             BaseFacilityStaffingKind::Medical,
             *profile.baseWorkforce.medicalWorker)))
    {
        return {false, "Base workforce assignment state is invalid"};
    }
    if (profile.baseConstruction.materialUnits >
        content.maximumBaseConstructionMaterials())
    {
        return {false, "Base construction material state is invalid"};
    }
    for (const auto &[definitionId, placement] :
         profile.baseConstruction.facilities)
    {
        try
        {
            static_cast<void>(content.baseFacility(definitionId));
        }
        catch (...)
        {
            return {false, "Base facility ownership is invalid"};
        }
        if (placement != BaseConstructionState::FacilityPlacement::Installed &&
            placement != BaseConstructionState::FacilityPlacement::Reserve)
        {
            return {false, "Base facility placement is invalid"};
        }
        const auto reserveStarted = profile.baseConstruction
            .facilityReserveStartedWorldMinutes.find(definitionId);
        if ((placement ==
                 BaseConstructionState::FacilityPlacement::Reserve) !=
                (reserveStarted != profile.baseConstruction
                    .facilityReserveStartedWorldMinutes.end()) ||
            (reserveStarted != profile.baseConstruction
                    .facilityReserveStartedWorldMinutes.end() &&
             reserveStarted->second >
                 profile.worldClock.elapsedWorldMinutes))
        {
            return {false, "Base facility reserve timing is invalid"};
        }
    }
    for (const auto &[definitionId, reserveStarted] :
         profile.baseConstruction.facilityReserveStartedWorldMinutes)
    {
        static_cast<void>(reserveStarted);
        if (!profile.baseConstruction.facilities.contains(definitionId))
        {
            return {false, "Base facility reserve owner is missing"};
        }
    }
    if (profile.baseFacilityLayout.placements.size() !=
        content.regionalOperations().baseSites.size())
    {
        return {false, "Base facility site layout is incomplete"};
    }
    for (const auto &[siteDefinitionId, placements] :
         profile.baseFacilityLayout.placements)
    {
        try
        {
            static_cast<void>(content.regionalBaseSite(siteDefinitionId));
        }
        catch (...)
        {
            return {false, "Base facility site layout is invalid"};
        }
        std::size_t expectedSpatialFacilities{};
        for (const auto &[definitionId, placement] :
             profile.baseConstruction.facilities)
        {
            static_cast<void>(placement);
            if (isSpatialBaseFacility(definitionId))
            {
                ++expectedSpatialFacilities;
                if (!placements.contains(definitionId))
                {
                    return {false,
                            "Base facility spatial layout is incomplete"};
                }
            }
        }
        if (placements.size() != expectedSpatialFacilities)
        {
            return {false, "Base facility spatial layout is invalid"};
        }
        for (const auto &[definitionId, normalizedCenter] : placements)
        {
            if (!isSpatialBaseFacility(definitionId) ||
                !std::isfinite(normalizedCenter.x) ||
                !std::isfinite(normalizedCenter.y) ||
                normalizedCenter.x <= 0.0F || normalizedCenter.x >= 1.0F ||
                normalizedCenter.y <= 0.0F || normalizedCenter.y >= 1.0F)
            {
                return {false, "Base facility spatial position is invalid"};
            }
        }
    }
    const auto ownsFacility = [&](std::string_view value)
    {
        return profile.baseConstruction.facilities.contains(
            BaseFacilityDefinitionId{std::string{value}});
    };
    if ((profile.homeFounding.established && !ownsFacility("base_facility.warehouse")) ||
        (profile.baseConstruction.dormitoryLevel > 0U) !=
            ownsFacility("base_facility.dormitory") ||
        (profile.baseConstruction.kitchenWaterLevel > 0U) !=
            ownsFacility("base_facility.kitchen_water") ||
        (profile.baseConstruction.workshopLevel > 0U) !=
            ownsFacility("base_facility.workshop") ||
        (profile.baseConstruction.medicalLevel > 0U) !=
            ownsFacility("base_facility.medical"))
    {
        return {false, "Base facility ownership and levels disagree"};
    }
    if (profile.homeFounding.established && (!publishedBaseFacilityLevel(
            profile.baseConstruction,
            BaseFacilityUpgradeTarget::Dormitory,
            content) ||
        !publishedBaseFacilityLevel(
            profile.baseConstruction,
            BaseFacilityUpgradeTarget::KitchenWater,
            content) ||
        !publishedBaseFacilityLevel(
            profile.baseConstruction,
            BaseFacilityUpgradeTarget::Workshop,
            content) ||
        !publishedBaseFacilityLevel(
            profile.baseConstruction,
            BaseFacilityUpgradeTarget::Medical,
            content)))
    {
        return {false, "Base facility level is invalid"};
    }
    if (profile.baseConstruction.activeProject.has_value())
    {
        const ActiveBaseConstructionProject &active =
            *profile.baseConstruction.activeProject;
        const BaseConstructionProjectDefinition *definition{};
        try
        {
            definition = &content.baseConstructionProject(
                active.definitionId);
        }
        catch (...)
        {
            return {false, "Base construction project is unknown"};
        }
        const std::uint32_t maximum =
            content.maximumBaseConstructionMaterials();
        std::uint64_t projectProgressWorldMinute =
            profile.worldClock.elapsedWorldMinutes;
        if (const std::optional<std::uint64_t> reserveStarted =
                baseFacilityReserveStartedWorldMinute(
                    profile,
                    baseFacilityDefinitionId(definition->target));
            reserveStarted.has_value())
        {
            projectProgressWorldMinute = *reserveStarted;
        }
        if (baseFacilityLevel(profile.baseConstruction, definition->target) !=
                definition->requiredLevel ||
            active.lockedMaterialUnits != definition->materialCost ||
            active.committedWorkers != definition->workerCount ||
            active.committedWorkers >
                profile.basePopulation.ordinaryResidents -
                    profile.basePopulation.injuredResidents ||
            active.startedWorldMinute >= active.completionWorldMinute ||
            active.completionWorldMinute - active.startedWorldMinute !=
                definition->durationMinutes ||
            active.completionWorldMinute <= projectProgressWorldMinute ||
            active.lockedMaterialUnits > maximum ||
            profile.baseConstruction.materialUnits >
                maximum - active.lockedMaterialUnits)
        {
            return {false, "Base construction project state is invalid"};
        }
    }
    const std::uint32_t constructionWorkers =
        profile.baseConstruction.activeProject.has_value()
        ? profile.baseConstruction.activeProject->committedWorkers
        : 0U;
    if (constructionWorkers >
            workforce.healthyResidents - workforce.assignedResidents)
    {
        return {false, "Base worker commitments are invalid"};
    }
    if (profile.baseManufacturing.activeOrder.has_value() &&
        !profile.baseManufacturing.activeOrder->outputReady &&
        (!profile.baseWorkforce.workshopWorker.has_value() ||
         profile.baseManufacturing.activeOrder->workerProfession !=
             *profile.baseWorkforce.workshopWorker))
    {
        return {false, "Base manufacturing worker state is invalid"};
    }
    if (profile.emergencyPower)
    {
        const auto &order = profile.baseManufacturing.activeOrder;
        const auto &treatment = profile.residentMedical.activeTreatment;
        const auto workshop = order && !order->outputReady && order->recipeDefinitionId != kArmorRepairResearchId
            ? std::optional{order->jobId} : std::nullopt;
        const auto medical = treatment ? std::optional{treatment->jobId} : std::nullopt;
        if (!supportsEmergencyPowerContent(content.contentVersion()) ||
            !validEmergencyPower(*profile.emergencyPower, profile.baseConstruction,
                                 profile.worldClock.elapsedWorldMinutes, workshop, medical))
            return {false, "Base emergency power state is invalid"};
    }
    if (profile.residentMedicalReservePolicy != ResidentMedicalReservePolicy{})
    {
        auto priority = profile.residentMedicalReservePolicy.professionPriority;
        auto expected = ResidentMedicalReservePolicy{}.professionPriority;
        std::sort(priority.begin(), priority.end());
        std::sort(expected.begin(), expected.end());
        if (!supportsHospitalMedicalReserveContent(content.contentVersion()) ||
            !profile.homeFounding.established || priority != expected)
            return {false, "Resident medical reserve policy is invalid"};
    }
    if (profile.residentMedical.activeTreatment.has_value())
    {
        const ActiveResidentTreatment &treatment =
            *profile.residentMedical.activeTreatment;
        const ResidentMedicalDefinition &definition = content.residentMedical();
        const auto treatmentMinute = (treatment.usesMedicalReserve || treatment.emergencyPowerBonusMinutes)
            ? baseFacilityReserveStartedWorldMinute(profile, BaseFacilityDefinitionId{"base_facility.medical"})
                  .value_or(profile.worldClock.elapsedWorldMinutes)
            : profile.worldClock.elapsedWorldMinutes;
        if (treatment.jobId == 0U ||
            treatment.jobId >= profile.nextBaseServiceJobId ||
            treatment.startedWorldMinute >= treatment.completionWorldMinute ||
            treatment.startedWorldMinute >
                profile.worldClock.elapsedWorldMinutes ||
            !validPowerJobBonus(treatment.emergencyPowerBonusMinutes, treatment.startedWorldMinute,
                               treatment.completionWorldMinute, treatmentMinute) ||
            treatment.completionWorldMinute - treatment.emergencyPowerBonusMinutes <=
                treatmentMinute ||
            treatment.completionWorldMinute - treatment.startedWorldMinute !=
                applyBaseFacilityTaskDuration(
                    definition.durationMinutes,
                    BaseFacilityStaffingKind::Medical,
                    treatment.workerProfession,
                    profile.baseConstruction.medicalLevel,
                    content.baseWorkforce()) ||
            !validResidentTreatmentCost(treatment, content) ||
            profile.basePopulation.injuredResidents == 0U ||
            baseProfessionIndex(treatment.patientProfession) >=
                kBaseResidentProfessionCount ||
            profile.basePopulation.injuredByProfession[
                baseProfessionIndex(treatment.patientProfession)] == 0U ||
            !profile.baseWorkforce.medicalWorker.has_value() ||
            treatment.workerProfession !=
                *profile.baseWorkforce.medicalWorker ||
            !baseFacilityAcceptsProfession(
                BaseFacilityStaffingKind::Medical,
                treatment.workerProfession))
        {
            return {false, "resident treatment state is invalid"};
        }
    }
    std::set<BaseServiceJobId> activeBaseServiceJobIds;
    const auto claimBaseServiceJob = [&activeBaseServiceJobIds](
        BaseServiceJobId jobId)
    {
        return jobId == 0U ||
            !activeBaseServiceJobIds.insert(jobId).second;
    };
    if ((profile.residentMedical.activeTreatment.has_value() &&
         claimBaseServiceJob(
             profile.residentMedical.activeTreatment->jobId)) ||
        (profile.gunsmithMaintenanceJob.has_value() &&
         claimBaseServiceJob(profile.gunsmithMaintenanceJob->jobId)) ||
        (profile.baseManufacturing.activeOrder.has_value() &&
         claimBaseServiceJob(
             profile.baseManufacturing.activeOrder->jobId)) ||
        (profile.activeEngineeringTraining &&
         claimBaseServiceJob(profile.activeEngineeringTraining->jobId)))
    {
        return {false, "Base service job identity is duplicated"};
    }
    if ((profile.nightRendezvousUnlocked || profile.activeEngineeringTraining) &&
        !supportsRaidNightRendezvousContent(content.contentVersion()))
        return {false, "night rendezvous and engineering training require compatible content"};
    if (profile.committedRescues.contains(kRaidNightRendezvousRescueId) &&
        !profile.nightRendezvousUnlocked)
        return {false, "night rendezvous receipt requires an unlocked profile"};
    for (const RescueDefinitionId &rescue : profile.committedRescues)
    {
        const bool published = std::any_of(
            content.maps().begin(),
            content.maps().end(),
            [&rescue](const MapDefinition &map)
            {
                return (map.rescue && map.rescue->id == rescue) ||
                    (map.nightRendezvous && map.nightRendezvous->id == rescue);
            });
        if (!rescue.valid() || !published)
        {
            return {false, "committed rescue ID is invalid or unknown"};
        }
    }
    if (const auto &replacement = profile.fireSupportReplacement)
    {
        if (!supportsRaidFireSupportContent(content.contentVersion()) ||
            replacement->deathSettlementId.empty() ||
            replacement->readyWorldMinute < kRaidFireSupportReplacementDelayMinutes ||
            !profile.committedSettlements.contains(replacement->deathSettlementId) ||
            profile.committedTransactions.contains(
                raidFireSupportReplacementTransactionId(replacement->deathSettlementId)))
            return {false, "fire-support replacement is invalid"};
    }
    const auto validLostRecordMetadata = [&profile, &content](
        const LostRaidRecord &record)
    {
        bool mapPublished{};
        try
        {
            static_cast<void>(content.map(record.mapDefinitionId));
            mapPublished = true;
        }
        catch (...)
        {
        }
        const bool playerFailure = record.outcome == RaidResultOutcome::PlayerDead ||
            record.outcome == RaidResultOutcome::ActiveQuit;
        bool validKind = record.kind == LostRaidRecordKind::Player && playerFailure &&
            record.settlementId == record.recordId;
        if (record.kind != LostRaidRecordKind::Player && isRaidFireSupportMap(record.mapDefinitionId) &&
            supportsRaidFireSupportContent(content.contentVersion()) && (playerFailure || record.outcome == RaidResultOutcome::Extracted)) {
            for (const auto role : {RaidSquadRole::Fire, RaidSquadRole::Support, RaidSquadRole::Sniper})
                if (record.kind == raidSquadLossKind(role))
                    validKind = record.recordId == raidSquadSourceId(record.settlementId,role);
        }
        return !record.recordId.empty() && !record.raidId.empty() &&
            !record.difficulty.empty() && mapPublished && validKind &&
            profile.committedSettlements.contains(record.settlementId) &&
            record.subsequentRaidSettlementCount <= kLostRaidRecordRetainedSettlementCount;
    };
    for (const auto &[recordId, record] : profile.lostRaidRecords)
    {
        if (record.recordId != recordId ||
            !validLostRecordMetadata(record))
        {
            return {false, "lost Raid record is invalid"};
        }
    }
    if (profile.nextRecoveryTaskId == 0U)
    {
        return {false, "recovery task high-water mark is invalid"};
    }
    if (profile.recoveryTask.has_value())
    {
        const RecoveryTask &task = *profile.recoveryTask;
        if (task.taskId == 0U || task.taskId >= profile.nextRecoveryTaskId ||
            !validLostRecordMetadata(task.sourceRecord) ||
            profile.lostRaidRecords.contains(task.sourceRecord.recordId) ||
            task.paidCurrency == 0U ||
            task.completionWorldMinute <= task.startedWorldMinute ||
            task.startedWorldMinute > profile.worldClock.elapsedWorldMinutes ||
            task.readyForCollection !=
                (profile.worldClock.elapsedWorldMinutes >=
                 task.completionWorldMinute))
        {
            return {false, "recovery task is invalid"};
        }
    }
    if (profile.homeFounding.established && !validBasePriorityState(
            profile.basePriority,
            profile.worldClock.elapsedWorldMinutes,
            content))
    {
        return {false, "Base priority state is invalid"};
    }
    if (profile.homeFounding.established && !profile.basePriority.migratedLegacyCycle)
    {
        const std::vector<BasePriorityDefinitionId> expected =
            selectBasePriorityDefinitions(
                profile.basePriority.cycleIndex,
                profile.basePriority.frozenPopulation,
                content);
        if (expected.size() != profile.basePriority.wishes.size() ||
            !std::equal(
                expected.begin(), expected.end(),
                profile.basePriority.wishes.begin(),
                [](const BasePriorityDefinitionId &left,
                   const BasePriorityWishState &right) {
                    return left == right.definitionId;
                }))
        {
            return {false, "Base priority selection is invalid"};
        }
    }

    AssetInstanceId maximumId{};
    std::set<EquipmentSlotKind> occupiedSlots;
    std::set<AssetInstanceId> installedWeaponIds;
    std::set<AssetInstanceId> groundAssetIds;
    std::set<AssetInstanceId> serviceAssetIds;
    std::set<std::pair<std::string, EquipmentSlotKind>> lostSourceSlots;
    std::set<std::string> lostRecordsWithRoots;
    std::set<EquipmentSlotKind> recoverySourceSlots;
    for (const auto &[id, asset] : profile.assets.records())
    {
        if (id == 0 || id != asset.instanceId)
        {
            return {false, "asset ID is invalid"};
        }
        maximumId = std::max(maximumId, id);

        const ItemDefinition *definition{};
        try
        {
            definition = &content.item(asset.definitionId);
        }
        catch (...)
        {
            return {false, "asset definition is unknown"};
        }
        if (bool(asset.fireMode) != bool(definition->weaponUse) ||
            (asset.fireMode && std::find(definition->weaponUse->supportedFireModes.begin(),
                definition->weaponUse->supportedFireModes.end(), *asset.fireMode) ==
                definition->weaponUse->supportedFireModes.end()))
            return {false, "weapon fire mode is missing or unsupported"};
        if (asset.quantity == 0 || asset.quantity > definition->maxStackSize ||
            !canUseItemOrientation(*definition, asset.orientation) ||
            asset.remainingCharges > definition->maximumCharges ||
            (definition->maximumCharges == 0 && asset.remainingCharges != 0))
        {
            return {false, "asset value is outside definition limits"};
        }
        if (definition->armorProtection.has_value())
        {
            if (asset.currentMaximumDurability == 0 ||
                asset.currentMaximumDurability >
                    definition->armorProtection->maximumDurability ||
                asset.currentDurability > asset.currentMaximumDurability)
            {
                return {false, "armor durability is outside definition limits"};
            }
        }
        else if (definition->meleeUse)
        {
            if (asset.currentMaximumDurability != definition->meleeUse->maximumDurabilityCenti ||
                asset.currentDurability > asset.currentMaximumDurability || asset.weaponMalfunction != WeaponMalfunctionType::None ||
                asset.chamberedRound || !asset.magazineRounds.empty())
                return {false, "melee durability or ammunition state is invalid"};
        }
        else if (definition->weaponCondition.has_value())
        {
            if (asset.currentMaximumDurability == 0 ||
                asset.currentMaximumDurability >
                    definition->weaponCondition->maximumDurabilityCenti ||
                asset.currentDurability > asset.currentMaximumDurability)
            {
                return {false, "weapon durability is outside definition limits"};
            }
        }
        else if (asset.currentMaximumDurability != 0 ||
                 asset.currentDurability != 0 ||
                 asset.weaponMalfunction != WeaponMalfunctionType::None)
        {
            return {false, "non-durable asset contains weapon state"};
        }
        if (asset.weaponMalfunction != WeaponMalfunctionType::None)
        {
            if (!definition->weaponCondition.has_value() ||
                asset.weaponMalfunction != WeaponMalfunctionType::Stovepipe)
            {
                return {false, "weapon malfunction is outside definition limits"};
            }
        }

        if (definition->category == ItemCategory::Magazine)
        {
            if (definition->magazineCapacity == 0 ||
                asset.magazineRounds.size() > definition->magazineCapacity ||
                !definition->magazineUse.has_value())
            {
                return {false, "magazine state is invalid"};
            }
            for (const MagazineRoundRecord &round : asset.magazineRounds)
            {
                if (!content.ammunitionFitsMagazine(
                        round.definitionId, definition->definitionId) ||
                    (round.reliefBatchId.has_value() &&
                     round.reliefBatchId->empty()))
                {
                    return {false, "magazine contains incompatible ammunition"};
                }
            }
        }
        else if (!asset.magazineRounds.empty())
        {
            return {false, "non-magazine asset contains rounds"};
        }

        if (asset.chamberedRound.has_value())
        {
            if (definition->category != ItemCategory::Weapon ||
                !content.ammunitionFitsWeapon(
                    asset.chamberedRound->definitionId,
                    definition->definitionId) ||
                (asset.chamberedRound->reliefBatchId.has_value() &&
                 asset.chamberedRound->reliefBatchId->empty()))
            {
                return {false, "weapon chamber state is invalid"};
            }
        }

        if (std::holds_alternative<InstalledWeaponComponentLocation>(asset.location) ||
            std::holds_alternative<InstalledHelmetDeviceLocation>(asset.location) ||
            std::holds_alternative<InstalledDeviceBatteryLocation>(asset.location))
            continue;

        if (const auto *equipped =
                std::get_if<EquippedAssetLocation>(&asset.location))
        {
            if (!itemCanEquipInSlot(*definition, equipped->slot) ||
                !occupiedSlots.insert(equipped->slot).second)
            {
                return {false, "equipment slot ownership is invalid"};
            }
            continue;
        }

        if (const auto *installed =
                std::get_if<InstalledMagazineLocation>(&asset.location))
        {
            const AssetRecord *weapon =
                profile.assets.find(installed->weaponAssetId);
            if (definition->category != ItemCategory::Magazine ||
                weapon == nullptr ||
                !installedWeaponIds.insert(installed->weaponAssetId).second)
            {
                return {false, "installed magazine ownership is invalid"};
            }
            const ItemDefinition *weaponDefinition{};
            try
            {
                weaponDefinition = &content.item(weapon->definitionId);
            }
            catch (...)
            {
                return {false, "installed magazine weapon is unknown"};
            }
            if (!content.magazineFitsWeapon(
                    definition->definitionId,
                    weaponDefinition->definitionId))
            {
                return {false, "installed magazine is incompatible"};
            }
            continue;
        }

        if (std::holds_alternative<RaidReloadHeldMagazineLocation>(asset.location) ||
            std::holds_alternative<RaidDroppedMagazineLocation>(asset.location) ||
            std::holds_alternative<RetainedRaidMagazineLocation>(asset.location) ||
            std::holds_alternative<BaseReloadHeldMagazineLocation>(asset.location) ||
            std::holds_alternative<TrainingHeldMagazineLocation>(asset.location) ||
            std::holds_alternative<TrainingDroppedMagazineLocation>(asset.location)) continue;
        if (const auto *backpack = std::get_if<RaidDroppedBackpackLocation>(&asset.location))
        {
            if (!profile.pendingRaid || !profile.pendingRaid->backpackRecoveryEnabled ||
                backpack->raidId != profile.pendingRaid->raidId || asset.quantity != 1U ||
                !itemCanEquipInSlot(*definition, EquipmentSlotKind::Backpack))
                return {false, "dropped Raid backpack ownership is invalid"};
            continue;
        }
        if (std::holds_alternative<RaidDroppedBatteryLocation>(asset.location)) continue; // Validated by device ownership contract.
        if (std::holds_alternative<RaidCorpseContainerAssetLocation>(asset.location)) continue; // Validated by the independent corpse contract below.
        if (const auto *scene = std::get_if<RaidSceneContainerAssetLocation>(&asset.location))
        {
            if (!profile.pendingRaid || !profile.pendingRaid->startingAssets || scene->raidId != profile.pendingRaid->raidId ||
                asset.definitionId != ItemDefinitionId{"item.container.base_storage_crate"} || asset.quantity != 1U)
                return {false, "Raid scene container ownership is invalid"};
            const auto &recovery = profile.pendingRaid->selfRecovery;
            if (recovery && recovery->pursuit && recovery->pursuit->corpseAssetId == id)
                continue; // The pursuit container is validated with its source record.
            const auto &map = content.map(profile.pendingRaid->mapDefinitionId);
            const auto interior = std::find_if(map.interiors.begin(), map.interiors.end(),
                [&](const auto &value) { return value.id == scene->spaceId; });
            if (interior == map.interiors.end() || interior->lootSlots.empty() ||
                (scene->spaceId != RaidSpaceDefinitionId{"raid_space.frontier_exchange.office"} &&
                 scene->spaceId != kFreightCrateSpaceId))
                return {false, "Raid scene container frozen placement is invalid"};
            const auto &sealed = profile.pendingRaid->sealedFreightCrate;
            const bool isSealed = sealed && sealed->containerAssetId == id;
            if (isSealed && (map.id != kFreightCrateMapId || scene->spaceId != kFreightCrateSpaceId ||
                interior->lootSlots.size() < 4U || interior->lootSlots[3].id != kFreightCrateSlotId))
                return {false, "sealed freight crate placement is invalid"};
            const Vec2 origin = interior->lootSlots[isSealed ? 3U : 0U].position;
            if (scene->position.x != origin.x || scene->position.y != origin.y)
                return {false, "Raid scene container frozen placement is invalid"};
            continue;
        }
        if (const auto *ground =
                std::get_if<RaidGroundAssetLocation>(&asset.location))
        {
            if (!profile.pendingRaid.has_value() || ground->raidId.empty() ||
                ground->raidId != profile.pendingRaid->raidId)
            {
                return {false, "Raid ground ownership is invalid"};
            }
            groundAssetIds.insert(id);
            continue;
        }

        if (const auto *ground =
                std::get_if<BaseGroundAssetLocation>(&asset.location))
        {
            if (ground->baseSiteDefinitionId.value().empty() ||
                (!ground->townRoomId.empty() &&
                 (profile.homeFounding.layoutVersion!=kFixedHomeTownLayout || ground->baseSiteDefinitionId!=kFoundingRegion ||
                  !homeTownRoomKnown(ground->townRoomId))) ||
                !std::isfinite(ground->position.x) ||
                !std::isfinite(ground->position.y) ||
                ground->position.x < 0.0F || ground->position.y < 0.0F)
            {
                return {false, "Base ground ownership is invalid"};
            }
            try
            {
                static_cast<void>(content.regionalBaseSite(
                    ground->baseSiteDefinitionId));
            }
            catch (...)
            {
                return {false, "Base ground site is unknown"};
            }
            const auto site = profile.regionalOperations.baseSites.find(
                ground->baseSiteDefinitionId);
            if (site == profile.regionalOperations.baseSites.end() ||
                !site->second.unlocked)
            {
                return {false, "Base ground site is not unlocked"};
            }
            continue;
        }

        if (const auto *service =
                std::get_if<BaseServiceAssetLocation>(&asset.location))
        {
            if (service->jobId == 0)
            {
                return {false, "Base service ownership is invalid"};
            }
            serviceAssetIds.insert(id);
            continue;
        }

        if (const auto *lost =
                std::get_if<LostRaidAssetLocation>(&asset.location))
        {
            const auto record = profile.lostRaidRecords.find(lost->recordId);
            if (record == profile.lostRaidRecords.end() ||
                !(record->second.kind != LostRaidRecordKind::Player
                    ? isRaidSquadLossRoot(content, record->second.kind, asset, lost->sourceSlot)
                    : itemCanEquipInSlot(*definition, lost->sourceSlot)) ||
                !lostSourceSlots.emplace(
                    lost->recordId, lost->sourceSlot).second)
            {
                return {false, "lost Raid asset ownership is invalid"};
            }
            lostRecordsWithRoots.insert(lost->recordId);
            continue;
        }

        if (const auto *task =
                std::get_if<RecoveryTaskAssetLocation>(&asset.location))
        {
            if (!profile.recoveryTask.has_value() ||
                task->taskId != profile.recoveryTask->taskId ||
                !(profile.recoveryTask->sourceRecord.kind != LostRaidRecordKind::Player
                    ? isRaidSquadLossRoot(content, profile.recoveryTask->sourceRecord.kind, asset, task->sourceSlot)
                    : itemCanEquipInSlot(*definition, task->sourceSlot)) ||
                !recoverySourceSlots.insert(task->sourceSlot).second)
            {
                return {false, "recovery task asset ownership is invalid"};
            }
            continue;
        }

        const auto &stored = std::get<StoredAssetLocation>(asset.location);
        if (isMedicalReserveAsset(asset) &&
            (!profile.homeFounding.established || asset.quantity != 1U ||
             (definition->medicalUse && asset.remainingCharges == 0U)))
            return {false, "medical reserve asset is invalid"};
        if (!placementFits(
                profile,
                content,
                stored.container,
                stored.origin,
                *definition,
                asset.orientation,
                id))
        {
            return {false, "asset placement is invalid"};
        }

        if (stored.container.kind == ProfileContainerKind::AssetCompartment)
        {
            if (stored.container.ownerAssetId == id)
            {
                return {false, "container owns itself"};
            }
            if (!definition->containerCompartments.empty())
            {
                for (const auto &[childId, child] : profile.assets.records())
                {
                    static_cast<void>(childId);
                    const auto *childStored =
                        std::get_if<StoredAssetLocation>(&child.location);
                    if (childStored != nullptr &&
                        childStored->container.kind ==
                            ProfileContainerKind::AssetCompartment &&
                        childStored->container.ownerAssetId == id)
                    {
                        return {false, "non-empty container is nested"};
                    }
                }
            }
        }
    }

    if (profile.assets.nextAssetId() <= maximumId)
    {
        return {false, "asset high-water mark moved backward"};
    }
    if (lostRecordsWithRoots.size() != profile.lostRaidRecords.size())
    {
        return {false, "lost Raid record has no owned asset root"};
    }
    if (profile.recoveryTask.has_value())
    {
        if (recoverySourceSlots.empty())
        {
            return {false, "recovery task has no owned asset root"};
        }
        std::set<AssetInstanceId> taskAssetIds;
        for (const auto &[assetId, asset] : profile.assets.records())
        {
            static_cast<void>(asset);
            const std::optional<RecoveryTaskId> owner =
                recoveryTaskForAsset(profile, assetId);
            if (owner.has_value() &&
                *owner == profile.recoveryTask->taskId)
            {
                taskAssetIds.insert(assetId);
            }
        }
        if (!std::includes(
                taskAssetIds.begin(), taskAssetIds.end(),
                profile.recoveryTask->recoveredAssetIds.begin(),
                profile.recoveryTask->recoveredAssetIds.end()))
        {
            return {false, "recovery result references an unowned asset"};
        }
    }
    else if (!recoverySourceSlots.empty())
    {
        return {false, "recovery task assets have no owner"};
    }

    std::set<AssetInstanceId> claimedServiceAssetIds;
    if (profile.gunsmithMaintenanceJob.has_value())
    {
        const GunsmithMaintenanceJob &job =
            *profile.gunsmithMaintenanceJob;
        const AssetRecord *weapon = profile.assets.find(job.weaponAssetId);
        const auto *service = weapon != nullptr
            ? std::get_if<BaseServiceAssetLocation>(&weapon->location)
            : nullptr;
        const ItemDefinition *definition{};
        try
        {
            if (weapon != nullptr)
            {
                definition = &content.item(weapon->definitionId);
            }
        }
        catch (...)
        {
        }
        if (job.jobId == 0 || job.weaponAssetId == 0 ||
            job.jobId >= profile.nextBaseServiceJobId ||
            job.completionWorldMinute <= job.startedWorldMinute ||
            job.startedWorldMinute > profile.worldClock.elapsedWorldMinutes ||
            job.paidCurrency == 0 ||
            job.targetFactoryDurabilityCenti == 0 ||
            weapon == nullptr || service == nullptr ||
            service->jobId != job.jobId || definition == nullptr ||
            !definition->weaponCondition.has_value() ||
            job.targetFactoryDurabilityCenti !=
                definition->weaponCondition->maximumDurabilityCenti ||
            job.returnOrigin.x < 0 || job.returnOrigin.y < 0 ||
            !serviceAssetIds.contains(job.weaponAssetId))
        {
            return {false, "gunsmith maintenance job is invalid"};
        }
        claimedServiceAssetIds.insert(job.weaponAssetId);
    }

    const bool armorReadinessContent =
        supportsArmorReadinessContent(content.contentVersion());
    if (profile.baseManufacturing.armorRepairRecipeUnlocked && !armorReadinessContent)
    {
        return {false, "Armor repair unlock requires compatible content"};
    }
    if (profile.baseManufacturing.activeOrder.has_value())
    {
        const BaseManufacturingOrder &order =
            *profile.baseManufacturing.activeOrder;
        const bool research = order.recipeDefinitionId == kArmorRepairResearchId;
        const bool armorRepair = order.recipeDefinitionId == kArmorRepairRecipeId;
        if ((research || armorRepair) &&
            (!armorReadinessContent ||
             profile.baseManufacturing.armorRepairRecipeUnlocked != armorRepair ||
             order.workerProfession != BaseResidentProfession::Engineering ||
             profile.baseConstruction.workshopLevel < 2U))
        {
            return {false, "Armor repair workshop order is invalid"};
        }
        const BaseManufacturingRecipeDefinition *recipe{};
        if (!research)
        {
            try
            {
                recipe = &content.baseManufacturingRecipe(order.recipeDefinitionId);
            }
            catch (...)
            {
                return {false, "Base manufacturing recipe is unknown"};
            }
        }
        const std::uint32_t baseDuration =
            research ? kArmorRepairResearchDurationMinutes : recipe->durationMinutes;
        const std::uint32_t workerCount = research ? 1U : recipe->workerCount;
        std::map<ItemDefinitionId, std::uint32_t> remainingInputUnits;
        if (research)
        {
            remainingInputUnits.emplace(kArmorRepairBlueprintId, 1U);
        }
        else
        {
            for (const BaseManufacturingInputDefinition &input : recipe->inputs)
            {
                remainingInputUnits.emplace(input.itemDefinitionId, input.quantity);
            }
        }
        if (order.completionWorldMinute <= order.startedWorldMinute)
            return {false, "Base manufacturing duration is invalid"};
        const auto adjustedDuration = order.completionWorldMinute - order.startedWorldMinute;
        if (order.expediteMinutesSaved &&
            (research || !supportsWorkshopExpediteContent(content.contentVersion()) ||
             order.expediteMinutesSaved > adjustedDuration ||
             adjustedDuration > std::numeric_limits<std::uint64_t>::max() - order.expediteMinutesSaved))
            return {false, "Base manufacturing expedite duration is invalid"};
        const auto frozenDuration = adjustedDuration + order.expediteMinutesSaved;
        const std::optional<std::uint64_t> workshopReserveStarted =
            baseFacilityReserveStartedWorldMinute(
                profile,
                BaseFacilityDefinitionId{"base_facility.workshop"});
        bool publishedDuration = false;
        for (BaseMoraleTier tier : {
                 BaseMoraleTier::Low,
                 BaseMoraleTier::Stable,
                 BaseMoraleTier::High})
        {
            const std::uint32_t moraleDuration =
                applyBaseMoraleDurationPercent(
                    baseDuration,
                    tier,
                    content.baseMorale());
            for (std::uint32_t facilityLevel = research || armorRepair ? 2U : 1U;
                 facilityLevel <= 2U; ++facilityLevel)
            {
                const std::uint32_t staffedDuration =
                    applyBaseFacilityTaskDuration(
                        moraleDuration,
                        BaseFacilityStaffingKind::Workshop,
                        order.workerProfession,
                        facilityLevel,
                        content.baseWorkforce());
                publishedDuration = publishedDuration ||
                    frozenDuration == staffedDuration;
                for (const RegionalBaseSiteDefinition &site :
                     content.regionalOperations().baseSites)
                {
                    const std::uint64_t adjusted =
                        (static_cast<std::uint64_t>(staffedDuration) *
                             site.uniqueFeatureManufacturingDurationPercent +
                         99U) /
                        100U;
                    publishedDuration = publishedDuration ||
                        frozenDuration ==
                            std::max<std::uint64_t>(1U, adjusted);
                }
            }
        }
        const bool timingValid =
            order.startedWorldMinute < order.completionWorldMinute &&
            order.startedWorldMinute <=
                profile.worldClock.elapsedWorldMinutes &&
            (!order.emergencyPowerBonusMinutes ||
             (!research && validPowerJobBonus(order.emergencyPowerBonusMinutes, order.startedWorldMinute,
                                            order.completionWorldMinute, workshopReserveStarted.value_or(
                                                profile.worldClock.elapsedWorldMinutes)))) &&
            publishedDuration;
        const auto adjustedCompletion = order.completionWorldMinute >= order.emergencyPowerBonusMinutes
            ? order.completionWorldMinute - order.emergencyPowerBonusMinutes : 0U;
        const bool phaseValid = order.outputReady
            ? !research && order.committedWorkers == 0U &&
                order.inputAssetIds.empty() &&
                adjustedCompletion <=
                    profile.worldClock.elapsedWorldMinutes
            : order.committedWorkers == workerCount &&
                (adjustedCompletion >
                     workshopReserveStarted.value_or(
                         profile.worldClock.elapsedWorldMinutes) ||
                  profile.pendingRaid.has_value());
        if (order.jobId == 0U ||
            order.jobId >= profile.nextBaseServiceJobId ||
            !baseFacilityAcceptsProfession(
                BaseFacilityStaffingKind::Workshop,
                order.workerProfession) ||
            !timingValid || !phaseValid)
        {
            return {false, "Base manufacturing order is invalid"};
        }
        if (research)
        {
            if (order.outputAssetId != 0U)
            {
                return {false, "Armor repair research cannot reserve an output"};
            }
        }
        else
        {
            const AssetRecord *output = profile.assets.find(order.outputAssetId);
            const ItemDefinition &outputDefinition = content.item(
                recipe->outputItemDefinitionId);
            const auto *outputService = output != nullptr
                ? std::get_if<BaseServiceAssetLocation>(&output->location)
                : nullptr;
            if (outputService == nullptr ||
                outputService->jobId != order.jobId ||
                output->definitionId != recipe->outputItemDefinitionId ||
                output->quantity != recipe->outputQuantity ||
                ((outputDefinition.medicalUse.has_value() || armorRepair) &&
                 output->remainingCharges != outputDefinition.maximumCharges) ||
                !claimedServiceAssetIds.insert(order.outputAssetId).second)
            {
                return {false, "Base manufacturing output is invalid"};
            }
        }
        for (AssetInstanceId inputId : order.inputAssetIds)
        {
            const AssetRecord *input = profile.assets.find(inputId);
            const auto *inputService = input != nullptr
                ? std::get_if<BaseServiceAssetLocation>(&input->location)
                : nullptr;
            if (input == nullptr || inputService == nullptr ||
                inputService->jobId != order.jobId ||
                !claimedServiceAssetIds.insert(inputId).second)
            {
                return {false, "Base manufacturing input is invalid"};
            }
            const auto expected = remainingInputUnits.find(input->definitionId);
            if (expected == remainingInputUnits.end() || input->quantity > expected->second)
            {
                return {false, "Base manufacturing input is invalid"};
            }
            expected->second -= input->quantity;
            if (expected->second == 0U)
            {
                remainingInputUnits.erase(expected);
            }
        }
        if (!order.outputReady && !remainingInputUnits.empty())
        {
            return {false, "Base manufacturing inputs are incomplete"};
        }
    }

    if (profile.activeEngineeringTraining)
    {
        const auto trainingValidation = validateBaseEngineeringTrainingOrder(profile);
        if (!trainingValidation.valid)
            return trainingValidation;
        for (const AssetInstanceId id : profile.activeEngineeringTraining->inputAssetIds)
        {
            if (!claimedServiceAssetIds.insert(id).second)
                return {false, "engineering training material is claimed by another job"};
        }
    }

    const auto corpseValidation = validateRaidCorpseBindings(profile, content);
    if (!corpseValidation.valid) return corpseValidation;

    if (claimedServiceAssetIds != serviceAssetIds)
    {
        return {false, "Base service asset exists without its typed job"};
    }


    if (profile.pendingRaid.has_value())
    {
        const PendingRaidSnapshot &raid = *profile.pendingRaid;
        const auto *pursuit = raid.selfRecovery && raid.selfRecovery->pursuit
            ? &*raid.selfRecovery->pursuit : nullptr;
        const MapDefinition *raidMap{};
        try
        {
            raidMap = &content.map(raid.mapDefinitionId);
        }
        catch (...)
        {
            return {false, "pending Raid map is invalid"};
        }
        if (!supportsRaidScavengerRetreatContent(content.contentVersion()) &&
            std::any_of(raid.armedScavengers.begin(), raid.armedScavengers.end(),
                [](const auto &actor) { return actor.retreatPoint.has_value() || actor.escaped; }))
            return {false, "scavenger retreat requires compatible content"};
        if (raid.fieldClueCache)
        {
            if (!supportsFieldClueCacheContent(content.contentVersion()) || raid.mapDefinitionId != kFieldIntelligenceSourceMapId ||
                !raid.fieldIntelligenceTrade || raid.selfRecovery || raid.outpostRestoration ||
                raid.baseSiteClearance || raid.basePerimeterSweep || !validRaidFieldClueCache(*raidMap, raid))
                return {false, "invalid frozen riverside cache"};
            if (const auto document = raid.fieldClueCache->decodedDocumentId)
            {
                const auto original = std::find_if(raid.loot.begin(), raid.loot.end(), [&](const auto &slot) {
                    return slot.assetId == *document && slot.definitionId == kFieldIntelligenceDocumentId &&
                        slot.quantity == 1 && slot.collected;
                });
                if (original == raid.loot.end() || profile.assets.find(*document))
                    return {false, "riverside cache clue must consume one collected field document"};
            }
        }
        if (!raid.volatileBarrels.empty())
        {
            if (!supportsRaidVolatileBarrelsContent(content.contentVersion()) ||
                raid.volatileBarrels.size() != 2 || raid.selfRecovery || raid.outpostRestoration ||
                raid.baseSiteClearance || raid.basePerimeterSweep ||
                (raid.mapDefinitionId != MapDefinitionId{"map.raid.frontier_exchange"} &&
                 raid.mapDefinitionId != kHospitalFloorplanMapId))
                return {false, "invalid volatile barrel deployment"};
            for (std::size_t index = 0; index < raid.volatileBarrels.size(); ++index)
            {
                const auto &barrel = raid.volatileBarrels[index];
                if (barrel.id != index + 1 ||
                    !validRaidVolatileBarrelPlacement(*raidMap, raid, barrel.center))
                    return {false, "invalid frozen volatile barrel position"};
            }
            const float dx = raid.volatileBarrels[0].center.x - raid.volatileBarrels[1].center.x;
            const float dy = raid.volatileBarrels[0].center.y - raid.volatileBarrels[1].center.y;
            if (dx * dx + dy * dy <
                4.0F * kRaidVolatileBarrelRadius * kRaidVolatileBarrelRadius)
                return {false, "overlapping frozen volatile barrels"};
        }
        if (raid.backpackRecoveryEnabled &&
            (!supportsRaidBackpackRecoveryContent(content.contentVersion()) || !raid.startingAssets ||
             raid.selfRecovery || raid.outpostRestoration || raid.baseSiteClearance || raid.basePerimeterSweep))
            return {false, "backpack recovery requires an ordinary Raid with exact pre-deploy assets"};
        const bool runnerEcologyRules = raid.rulesVersion == kRaidRunnerRulesVersion;
        if (runnerEcologyRules &&
            (raid.mapDefinitionId != MapDefinitionId{"map.raid.frontier_exchange"} ||
             raid.selfRecovery || raid.outpostRestoration || raid.baseSiteClearance || raid.basePerimeterSweep ||
             std::none_of(raidMap->proceduralOutdoor.encounterArchetypes.begin(),
                raidMap->proceduralOutdoor.encounterArchetypes.end(),
                [](const auto &group) { return group.id == "encounter.frontier.route_ambush" && group.runnerMemberDefinition.has_value(); })))
            return {false, "runner Raid rules are outside ordinary Frontier activity"};
        std::vector<EnemyVariantKind> expectedEnemyKinds;
        if (runnerEcologyRules) expectedEnemyKinds.resize(raid.enemies.size(), EnemyVariantKind::Basic);
        if (raid.credentialExtraction)
        {
            const auto &snapshot = *raid.credentialExtraction;
            const auto &frozen = snapshot.definition;
            if (!raidMap->credentialExtraction)
                return {false, "pending Raid credential belongs to a different map"};
            const auto &definition = *raidMap->credentialExtraction;
            const auto *anchor = findRaidAnchorPlacement(raid.spatialLayout, kRaidAnchorCredentialExtraction);
            const bool finiteExit = std::isfinite(frozen.extractionPoint.position.x) &&
                std::isfinite(frozen.extractionPoint.position.y) &&
                std::isfinite(frozen.extractionPoint.size.x) && std::isfinite(frozen.extractionPoint.size.y);
            const bool insideExit = finiteExit && frozen.extractionPoint.size.x > 0.0F &&
                frozen.extractionPoint.size.y > 0.0F &&
                frozen.extractionPoint.position.x >= raidMap->walkableBounds.position.x &&
                frozen.extractionPoint.position.y >= raidMap->walkableBounds.position.y &&
                frozen.extractionPoint.position.x + frozen.extractionPoint.size.x <=
                    raidMap->walkableBounds.position.x + raidMap->walkableBounds.size.x &&
                frozen.extractionPoint.position.y + frozen.extractionPoint.size.y <=
                    raidMap->walkableBounds.position.y + raidMap->walkableBounds.size.y;
            if (snapshot.rulesVersion != "credential-extraction-1" ||
                !supportsRaidCorpseRules(raid.rulesVersion) ||
                raid.selfRecovery || raid.outpostRestoration || raid.baseSiteClearance || raid.basePerimeterSweep ||
                frozen.permissionId != definition.permissionId ||
                frozen.investigationPointId != definition.investigationPointId ||
                frozen.investigationSpaceId != definition.investigationSpaceId ||
                frozen.investigationPoint.x != definition.investigationPoint.x ||
                frozen.investigationPoint.y != definition.investigationPoint.y ||
                frozen.investigationRadius != definition.investigationRadius ||
                frozen.investigationDurationSeconds != definition.investigationDurationSeconds ||
                frozen.extractionDurationSeconds != definition.extractionDurationSeconds ||
                frozen.extractionPoint.size.x != definition.extractionPoint.size.x ||
                frozen.extractionPoint.size.y != definition.extractionPoint.size.y ||
                !insideExit ||
                snapshot.unlockedAtDeploy != profile.raidExtractionPermissions.contains(frozen.permissionId) ||
                std::none_of(raid.interiors.begin(), raid.interiors.end(),
                    [&](const auto &interior) { return interior.id == frozen.investigationSpaceId; }) ||
                anchor == nullptr || anchor->kind != RaidMapAnchorKind::CredentialExtraction ||
                anchor->bounds != frozen.extractionPoint)
                return {false, "pending Raid credential snapshot is invalid"};
            if (std::any_of(raid.spatialLayout.anchorPlacements.begin(), raid.spatialLayout.anchorPlacements.end(),
                    [&](const auto &other)
                    { return other.id != kRaidAnchorCredentialExtraction &&
                             overlaps(other.bounds, frozen.extractionPoint); }) ||
                std::any_of(raid.spatialLayout.ballisticBlockers.begin(), raid.spatialLayout.ballisticBlockers.end(),
                    [&](ContentRect blocker) { return overlaps(blocker, frozen.extractionPoint); }))
                return {false, "pending Raid credential extraction overlaps an occupied anchor"};
        }
        else if (findRaidAnchorPlacement(raid.spatialLayout, kRaidAnchorCredentialExtraction) != nullptr)
            return {false, "pending Raid credential anchor is missing its snapshot"};
        std::set<RaidSpaceDefinitionId> sceneSpaces;
        bool foundSealedCrate{};
        for (const auto &[id, asset] : profile.assets.records())
            if (const auto *backpack = std::get_if<RaidDroppedBackpackLocation>(&asset.location))
            {
                if (!raidBackpackHasDeploymentOrigin(raid, asset) ||
                    !raidBackpackPlacementValid(raid, *raidMap, *backpack))
                    return {false, "dropped Raid backpack origin or placement is invalid"};
            }
            else if (const auto *scene = std::get_if<RaidSceneContainerAssetLocation>(&asset.location))
            {
                if (pursuit && pursuit->corpseAssetId == id)
                    continue;
                const bool isSealed = raid.sealedFreightCrate && raid.sealedFreightCrate->containerAssetId == id;
                if (isSealed)
                    foundSealedCrate = true;
                else if (!sceneSpaces.insert(scene->spaceId).second)
                    return {false, "duplicate Raid scene container"};
                const auto origins = std::count_if(raid.loot.begin(), raid.loot.end(),
                    [&](const auto &loot) { return loot.sceneContainerAssetId == id; });
                if (origins != (isSealed ? 1 : 2)) return {false, "Raid scene container frozen rolls are invalid"};
                if (isSealed && !raid.sealedFreightCrate->unlocked)
                {
                    const auto stored = std::count_if(profile.assets.records().begin(),
                        profile.assets.records().end(), [&](const auto &entry) {
                            const auto *location = std::get_if<StoredAssetLocation>(&entry.second.location);
                            return location && location->container == ProfileContainerId::compartment(id, 0);
                        });
                    if (stored != 1) return {false, "locked freight crate contents are invalid"};
                }
            }
        if (raid.sealedFreightCrate && !foundSealedCrate)
            return {false, "sealed freight crate is missing"};
        if (raid.startingAssets)
        {
            // Legacy rollback snapshots were created only for the two Frontier
            // scene containers. Backpack recovery also needs exact baselines on
            // ordinary maps that do not have these containers.
            std::size_t expectedSceneSpaces = 2U;
            if (raid.backpackRecoveryEnabled || pursuit)
                expectedSceneSpaces = static_cast<std::size_t>(std::count_if(
                    raidMap->interiors.begin(), raidMap->interiors.end(), [](const auto &interior) {
                        return interior.lootSlots.size() >= 2U &&
                            (interior.id == RaidSpaceDefinitionId{"raid_space.frontier_exchange.office"} ||
                             interior.id == kFreightCrateSpaceId);
                    }));
            if (sceneSpaces.size() != expectedSceneSpaces)
                return {false, "Raid scene container snapshot is incomplete"};
            const auto graph = validateInventoryAssetGraph(
                *raid.startingAssets, content, profile.stashLayoutVersion, profile.chestRigLayoutVersion);
            if (!graph.valid) return {false, "Raid scene rollback asset graph is invalid: " + graph.message};
            std::set<std::pair<AssetInstanceId, RaidReloadMagazineRole>> rollbackRetainedRoles;
            for (const auto &[id, asset] : raid.startingAssets->records())
            {
                if (std::holds_alternative<RaidGroundAssetLocation>(asset.location) ||
                    std::holds_alternative<RaidSceneContainerAssetLocation>(asset.location) ||
                    std::holds_alternative<RaidCorpseContainerAssetLocation>(asset.location) ||
                    std::holds_alternative<RaidReloadHeldMagazineLocation>(asset.location) ||
                    std::holds_alternative<RaidDroppedMagazineLocation>(asset.location) ||
                    std::holds_alternative<RaidDroppedBackpackLocation>(asset.location) ||
                    std::holds_alternative<BaseReloadHeldMagazineLocation>(asset.location) ||
                    std::holds_alternative<TrainingHeldMagazineLocation>(asset.location) ||
                    std::holds_alternative<TrainingDroppedMagazineLocation>(asset.location))
                    return {false, "Raid rollback contains generated scene assets"};
                if (const auto *retained = std::get_if<RetainedRaidMagazineLocation>(&asset.location))
                {
                    const auto *weapon = raid.startingAssets->find(retained->weaponAssetId);
                    const auto *lost = weapon ? std::get_if<LostRaidAssetLocation>(&weapon->location) : nullptr;
                    const auto *task = weapon ? std::get_if<RecoveryTaskAssetLocation>(&weapon->location) : nullptr;
                    const bool lostOwner = lost && (profile.lostRaidRecords.contains(lost->recordId) ||
                        (raid.selfRecovery && raid.selfRecovery->sourceRecord.recordId == lost->recordId));
                    const bool taskOwner = task && profile.recoveryTask && task->taskId == profile.recoveryTask->taskId;
                    const auto &magazineDefinition = content.item(asset.definitionId);
                    const bool roundsValid = asset.magazineRounds.size() <= magazineDefinition.magazineCapacity &&
                        std::all_of(asset.magazineRounds.begin(), asset.magazineRounds.end(), [&](const auto &round) {
                            return content.ammunitionFitsMagazine(round.definitionId, asset.definitionId) &&
                                (!round.reliefBatchId || !round.reliefBatchId->empty());
                        });
                    if ((!lostOwner && !taskOwner) ||
                        !roundsValid || !itemCanEquipInSlot(content.item(weapon->definitionId),
                            lost ? lost->sourceSlot : task->sourceSlot) ||
                        !rollbackRetainedRoles.emplace(retained->weaponAssetId, retained->role).second ||
                        (taskOwner && profile.recoveryTask->recoveredAssetIds.contains(id) !=
                            profile.recoveryTask->recoveredAssetIds.contains(retained->weaponAssetId)))
                        return {false, "Raid rollback retained magazine owner is invalid"};
                }
            }
        }
        const bool legacyPlayableOutdoorRules =
            raid.rulesVersion == "procedural-playable-outdoor-layout-21";
        const bool legacyDistrictLayoutRules =
            raid.rulesVersion == "procedural-frontier-district-layout-22";
        const bool legacyResourceEcologyRules =
            raid.rulesVersion == "procedural-frontier-resource-ecology-23";
        const bool highRiskCrisisRules =
            raid.rulesVersion == "procedural-frontier-high-risk-crisis-28" ||
            raid.rulesVersion == "content-beta-loot-economy-29" || supportsRaidCorpseRules(raid.rulesVersion);
        const bool frontierLootIdentityRules =
            raid.rulesVersion == "procedural-frontier-loot-identity-27" ||
            highRiskCrisisRules;
        const bool expandedResourceEcologyRules =
            raid.rulesVersion == "procedural-frontier-resource-ecology-24" ||
            raid.rulesVersion == "procedural-frontier-encounter-ecology-25" ||
            raid.rulesVersion == "procedural-frontier-encounter-ecology-26" ||
            frontierLootIdentityRules;
        const bool encounterEcologyRules =
            raid.rulesVersion == "procedural-frontier-encounter-ecology-25" ||
            raid.rulesVersion == "procedural-frontier-encounter-ecology-26" ||
            frontierLootIdentityRules;
        const bool protectedEncounterSpawnRules =
            raid.rulesVersion == "procedural-frontier-encounter-ecology-26" ||
            frontierLootIdentityRules;
        const bool resourceEcologyRules =
            legacyResourceEcologyRules || expandedResourceEcologyRules;
        const bool districtLayoutRules =
            legacyDistrictLayoutRules || resourceEcologyRules;
        const bool playableOutdoorRules =
            legacyPlayableOutdoorRules || districtLayoutRules;
        const bool advancedLootRules =
            raid.rulesVersion == "raid-control-resource-2" ||
            raid.rulesVersion == "raid-conditional-extraction-3" ||
            raid.rulesVersion == "raid-travel-time-4" ||
            raid.rulesVersion == "base-periodic-priority-5" ||
            raid.rulesVersion == "raid-ordinary-rescue-6" ||
            raid.rulesVersion == "raid-resident-medical-7" ||
            raid.rulesVersion == "base-morale-events-8" ||
            raid.rulesVersion == "base-workforce-facilities-9" ||
            raid.rulesVersion == "regional-map-intelligence-10" ||
            raid.rulesVersion == "procedural-outdoor-layout-11" ||
            raid.rulesVersion == "raid-interior-spaces-12" ||
            raid.rulesVersion == "raid-special-location-placement-13" ||
            raid.rulesVersion == "raid-building-intelligence-14" ||
            raid.rulesVersion == "raid-second-representative-location-15" ||
            raid.rulesVersion == "raid-self-recovery-16" ||
            raid.rulesVersion == "regional-route-network-17" ||
            raid.rulesVersion == "regional-outpost-restoration-18" ||
            raid.rulesVersion == "regional-base-site-clearance-19" ||
            raid.rulesVersion == "regional-base-perimeter-sweep-20" ||
            playableOutdoorRules;
        const bool travelRules =
            raid.rulesVersion == "raid-travel-time-4" ||
            raid.rulesVersion == "base-periodic-priority-5" ||
            raid.rulesVersion == "raid-ordinary-rescue-6" ||
            raid.rulesVersion == "raid-resident-medical-7" ||
            raid.rulesVersion == "base-morale-events-8" ||
            raid.rulesVersion == "base-workforce-facilities-9" ||
            raid.rulesVersion == "regional-map-intelligence-10" ||
            raid.rulesVersion == "procedural-outdoor-layout-11" ||
            raid.rulesVersion == "raid-interior-spaces-12" ||
            raid.rulesVersion == "raid-special-location-placement-13" ||
            raid.rulesVersion == "raid-building-intelligence-14" ||
            raid.rulesVersion == "raid-second-representative-location-15" ||
            raid.rulesVersion == "raid-self-recovery-16" ||
            raid.rulesVersion == "regional-route-network-17" ||
            raid.rulesVersion == "regional-outpost-restoration-18" ||
            raid.rulesVersion == "regional-base-site-clearance-19" ||
            raid.rulesVersion == "regional-base-perimeter-sweep-20" ||
            playableOutdoorRules;
        const bool spatialLayoutRules =
            raid.rulesVersion == "procedural-outdoor-layout-11" ||
            raid.rulesVersion == "raid-interior-spaces-12" ||
            raid.rulesVersion == "raid-special-location-placement-13" ||
            raid.rulesVersion == "raid-building-intelligence-14" ||
            raid.rulesVersion == "raid-second-representative-location-15" ||
            raid.rulesVersion == "raid-self-recovery-16" ||
            raid.rulesVersion == "regional-route-network-17" ||
            raid.rulesVersion == "regional-outpost-restoration-18" ||
            raid.rulesVersion == "regional-base-site-clearance-19" ||
            raid.rulesVersion == "regional-base-perimeter-sweep-20" ||
            playableOutdoorRules;
        const bool interiorRules =
            raid.rulesVersion == "raid-interior-spaces-12" ||
            raid.rulesVersion == "raid-special-location-placement-13" ||
            raid.rulesVersion == "raid-building-intelligence-14" ||
            raid.rulesVersion == "raid-second-representative-location-15" ||
            raid.rulesVersion == "raid-self-recovery-16" ||
            raid.rulesVersion == "regional-route-network-17" ||
            raid.rulesVersion == "regional-outpost-restoration-18" ||
            raid.rulesVersion == "regional-base-site-clearance-19" ||
            raid.rulesVersion == "regional-base-perimeter-sweep-20" ||
            playableOutdoorRules;
        const bool specialLocationRules =
            raid.rulesVersion == "raid-special-location-placement-13" ||
            raid.rulesVersion == "raid-building-intelligence-14" ||
            raid.rulesVersion == "raid-second-representative-location-15" ||
            raid.rulesVersion == "raid-self-recovery-16" ||
            raid.rulesVersion == "regional-route-network-17" ||
            raid.rulesVersion == "regional-outpost-restoration-18" ||
            raid.rulesVersion == "regional-base-site-clearance-19" ||
            raid.rulesVersion == "regional-base-perimeter-sweep-20" ||
            playableOutdoorRules;
        const bool buildingIntelligenceRules =
            raid.rulesVersion == "raid-building-intelligence-14" ||
            raid.rulesVersion == "raid-second-representative-location-15" ||
            raid.rulesVersion == "raid-self-recovery-16" ||
            raid.rulesVersion == "regional-route-network-17" ||
            raid.rulesVersion == "regional-outpost-restoration-18" ||
            raid.rulesVersion == "regional-base-site-clearance-19" ||
            raid.rulesVersion == "regional-base-perimeter-sweep-20" ||
            playableOutdoorRules;
        const bool multipleInteriorRules =
            raid.rulesVersion == "raid-second-representative-location-15" ||
            raid.rulesVersion == "raid-self-recovery-16" ||
            raid.rulesVersion == "regional-route-network-17" ||
            raid.rulesVersion == "regional-outpost-restoration-18" ||
            raid.rulesVersion == "regional-base-site-clearance-19" ||
            raid.rulesVersion == "regional-base-perimeter-sweep-20" ||
            playableOutdoorRules;
        const bool selfRecoveryRules =
            raid.rulesVersion == "raid-self-recovery-16" ||
            raid.rulesVersion == "regional-route-network-17" ||
            raid.rulesVersion == "regional-outpost-restoration-18" ||
            raid.rulesVersion == "regional-base-site-clearance-19" ||
            raid.rulesVersion == "regional-base-perimeter-sweep-20" ||
            playableOutdoorRules;
        const bool outpostRestorationRules =
            raid.rulesVersion == "regional-outpost-restoration-18" ||
            raid.rulesVersion == "regional-base-site-clearance-19" ||
            raid.rulesVersion == "regional-base-perimeter-sweep-20" ||
            playableOutdoorRules;
        const bool baseSiteClearanceRules =
            raid.rulesVersion == "regional-base-site-clearance-19" ||
            raid.rulesVersion == "regional-base-perimeter-sweep-20" ||
            playableOutdoorRules;
        const bool basePerimeterSweepRules =
            raid.rulesVersion == "regional-base-perimeter-sweep-20" ||
            playableOutdoorRules;
        std::set<AssetInstanceId> selfRecoveryRootIds;
        if (raid.selfRecovery.has_value())
        {
            for (const RaidSelfRecoveryRootSnapshot &root :
                 raid.selfRecovery->roots)
            {
                selfRecoveryRootIds.insert(root.assetId);
            }
        }
        const std::size_t advancedLootCount = static_cast<std::size_t>(
            std::count_if(raid.loot.begin(),
                          raid.loot.end(),
                          [](const RaidLootSnapshot &loot)
                          { return loot.requiresHighRisk; }));
        const std::size_t outdoorEnemyCount = static_cast<std::size_t>(
            std::count_if(
                raid.enemies.begin(), raid.enemies.end(),
                [](const RaidEnemySnapshot &enemy)
                { return enemy.spaceId == outdoorRaidSpaceId(); }));
        const std::size_t interiorEnemyCount =
            raid.enemies.size() - outdoorEnemyCount;
        const std::size_t outdoorRegularLootCount = static_cast<std::size_t>(
            std::count_if(
                raid.loot.begin(), raid.loot.end(),
                [&](const RaidLootSnapshot &loot)
                {
                    return !loot.requiresHighRisk &&
                        loot.spaceId == outdoorRaidSpaceId() &&
                        !selfRecoveryRootIds.contains(loot.assetId);
                }));
        const std::size_t interiorLootCount = static_cast<std::size_t>(
            std::count_if(
                raid.loot.begin(), raid.loot.end(),
                [](const RaidLootSnapshot &loot)
                { return loot.spaceId != outdoorRaidSpaceId(); }));
        const std::size_t expectedResourceLootCount = resourceEcologyRules
            ? std::accumulate(
                  raid.spatialLayout.resourcePoints.begin(),
                  raid.spatialLayout.resourcePoints.end(),
                  std::size_t{},
                  [](std::size_t total,
                     const RaidResourcePointSnapshot &resourcePoint)
                  { return total + resourcePoint.capacity; })
            : 0U;
        std::size_t expectedInteriorEnemyCount{};
        std::size_t expectedInteriorLootCount{};
        const bool hospitalDepotRaid = raid.spatialLayout.layoutVersion == kHospitalLandmarkInteriorLayoutVersion;
        const bool hospitalMap = raid.mapDefinitionId == kHospitalFloorplanMapId;
        if (hospitalDepotRaid && (!hospitalMap || raidMap->interiors.size() != 2U ||
            raidMap->interiors.back().id != kHospitalDepotSpaceId))
            return {false, "pending Raid hospital depot layout has no matching definitions"};
        // Older hospital layouts froze only the main building, including special missions.
        const bool singleInterior = !multipleInteriorRules || (hospitalMap && !hospitalDepotRaid);
        const std::size_t expectedInteriorCount = singleInterior
            ? std::min<std::size_t>(raidMap->interiors.size(), 1U) : raidMap->interiors.size();
        for (std::size_t index{}; index < expectedInteriorCount; ++index)
        {
            const RaidInteriorDefinition &interior = raidMap->interiors[index];
            expectedInteriorEnemyCount += interior.enemies.size();
            expectedInteriorLootCount += interior.id == kHospitalDepotSpaceId ? 1U : interior.lootSlots.size();
        }
        const auto budgetedOutdoorEnemyCount = outdoorEnemyCount + (hospitalDepotRaid ? 1U : 0U);
        if (raid.raidId.empty() || raid.settlementId.empty() ||
            raid.rulesVersion.empty() || raid.mapDefinitionId.value().empty() ||
            raid.spawnExtractionPairId.empty() ||
            raid.enemyDeploymentId.value().empty() || raid.seed == 0 ||
            raid.startingHealth <= 0 || raid.startingHealth > 100 ||
            !validMedicalStatus(raid.startingMedicalStatus) ||
            (raid.startingMedicalStatus.legFractured && !supportsRaidFractureContent(content.contentVersion())) ||
            (expandedResourceEcologyRules
                 ? budgetedOutdoorEnemyCount <
                           raidMap->proceduralOutdoor.minimumInitialEnemies ||
                       budgetedOutdoorEnemyCount >
                           raidMap->proceduralOutdoor.maximumInitialEnemies
                 : outdoorEnemyCount < 4 || outdoorEnemyCount > 6) ||
            (resourceEcologyRules
                 ? outdoorRegularLootCount != expectedResourceLootCount
                 : outdoorRegularLootCount < 6 ||
                       outdoorRegularLootCount > 9) ||
            (interiorRules &&
             (raid.interiors.size() != expectedInteriorCount ||
              interiorEnemyCount != expectedInteriorEnemyCount ||
              interiorLootCount != expectedInteriorLootCount)) ||
            (!interiorRules &&
             (!raid.interiors.empty() || interiorEnemyCount != 0U ||
              interiorLootCount != 0U)) ||
            (advancedLootRules &&
             advancedLootCount != raidMap->highRisk.advancedLootSlots.size()) ||
            (!advancedLootRules && advancedLootCount != 0U))
        {
            return {false, "pending Raid header is invalid"};
        }
        if (!selfRecoveryRules && raid.selfRecovery.has_value())
        {
            return {false, "pending Raid self-recovery rules are invalid"};
        }
        if (!outpostRestorationRules &&
            raid.outpostRestoration.has_value())
        {
            return {false,
                    "pending Raid outpost restoration rules are invalid"};
        }
        if (!baseSiteClearanceRules && raid.baseSiteClearance.has_value())
        {
            return {false,
                    "pending Raid Base site clearance rules are invalid"};
        }
        if (!basePerimeterSweepRules &&
            raid.basePerimeterSweep.has_value())
        {
            return {false,
                    "pending Raid Base perimeter sweep rules are invalid"};
        }
        const std::size_t regionalMissionCount =
            static_cast<std::size_t>(raid.selfRecovery.has_value()) +
            static_cast<std::size_t>(raid.outpostRestoration.has_value()) +
            static_cast<std::size_t>(raid.baseSiteClearance.has_value()) +
            static_cast<std::size_t>(raid.basePerimeterSweep.has_value());
        if (regionalMissionCount > 1U)
        {
            return {false, "pending Raid mission modes cannot be combined"};
        }
        if (raid.hospitalMedicalReserveEnabled &&
            (!supportsHospitalMedicalReserveContent(content.contentVersion()) ||
             raid.mapDefinitionId != kHospitalFloorplanMapId || regionalMissionCount != 0U ||
             (!raid.rescue && !profile.committedRescues.contains(kHospitalMedicalRescueId))))
            return {false, "pending Raid hospital medical reserve is outside ordinary hospital activity"};
        if (raid.rescue && raid.rescue->definitionId == kHospitalMedicalRescueId &&
            (!raid.hospitalMedicalReserveEnabled || raid.rescue->ordinaryResidentCount != 1U ||
             raid.rescue->injuredResidentCount != 1U || raid.rescue->interactionDurationSeconds != 2.0F))
            return {false, "pending Raid hospital rescue is invalid"};
        if (raid.freightBreachEnabled &&
            (regionalMissionCount != 0U || raid.mapDefinitionId != kFreightCrateMapId ||
             !supportsFreightBreachContent(content.contentVersion()) ||
             std::none_of(raid.interiors.begin(), raid.interiors.end(), [](const auto &interior) {
                 return interior.id == kFreightCrateSpaceId;
             })))
            return {false, "pending Raid freight breach requires an ordinary Frontier Exchange Raid"};
        if (raid.basePerimeterSweep.has_value())
        {
            try
            {
                const BasePerimeterSweepSnapshot &sweep =
                    *raid.basePerimeterSweep;
                const RegionalBaseSiteDefinition &definition =
                    content.regionalBaseSite(sweep.baseSiteDefinitionId);
                if (definition.nodeId != raid.travel
                        .startingRegionalOperations.activeBaseNodeId ||
                    definition.perimeterSweepMapDefinitionId !=
                        raid.mapDefinitionId ||
                    definition.perimeterSweepThreatReductionUnits !=
                        sweep.threatReductionUnits ||
                    sweep.threatReductionUnits == 0U ||
                    totalBaseThreat(raid.travel.startingBaseSiege) <
                        kBasePerimeterSweepMinimumThreat)
                {
                    return {false,
                            "pending Raid Base perimeter sweep is invalid"};
                }
            }
            catch (...)
            {
                return {false,
                        "pending Raid Base perimeter sweep is invalid"};
            }
        }
        if (raid.baseSiteClearance.has_value())
        {
            if (raid.selfRecovery.has_value() ||
                raid.outpostRestoration.has_value())
            {
                return {false,
                        "pending Raid mission modes cannot be combined"};
            }
            try
            {
                const RegionalBaseSiteDefinition &definition =
                    content.regionalBaseSite(
                        raid.baseSiteClearance->baseSiteDefinitionId);
                const auto state = raid.travel.startingRegionalOperations
                    .baseSites.find(definition.id);
                const auto outpost = definition.outpostDefinitionId.has_value()
                    ? raid.travel.startingRegionalOperations.outposts.find(
                          *definition.outpostDefinitionId)
                    : raid.travel.startingRegionalOperations.outposts.end();
                if (!definition.clearanceMapDefinitionId.has_value() ||
                    *definition.clearanceMapDefinitionId !=
                        raid.mapDefinitionId ||
                    !definition.outpostDefinitionId.has_value() ||
                    state == raid.travel.startingRegionalOperations
                        .baseSites.end() ||
                    state->second.unlocked ||
                    outpost == raid.travel.startingRegionalOperations
                        .outposts.end() ||
                    outpost->second.unlocked)
                {
                    return {false,
                            "pending Raid Base site clearance is invalid"};
                }
            }
            catch (...)
            {
                return {false,
                        "pending Raid Base site clearance is invalid"};
            }
        }
        if (raid.outpostRestoration.has_value())
        {
            if (raid.selfRecovery.has_value())
            {
                return {false,
                        "pending Raid mission modes cannot be combined"};
            }
            try
            {
                const RegionalOutpostRestorationSnapshot &restoration =
                    *raid.outpostRestoration;
                const RegionalOutpostDefinition &definition =
                    content.regionalOutpost(
                        restoration.outpostDefinitionId);
                const auto state = raid.travel.startingRegionalOperations
                    .outposts.find(definition.id);
                if (definition.restorationMapDefinitionId !=
                        raid.mapDefinitionId ||
                    state == raid.travel.startingRegionalOperations
                        .outposts.end() ||
                    !state->second.unlocked ||
                    !state->second.established ||
                    !state->second.disrupted ||
                    assignedRegionalOutpostStaff(state->second) !=
                        definition.requiredStaff)
                {
                    return {false,
                            "pending Raid outpost restoration is invalid"};
                }
            }
            catch (...)
            {
                return {false,
                        "pending Raid outpost restoration is invalid"};
            }
        }
        if (pursuit)
        {
            const auto &recovery = *raid.selfRecovery;
            const auto &source = recovery.sourceRecord;
            const auto record = profile.lostRaidRecords.find(source.recordId);
            if (!supportsLostWeaponPursuitContent(content.contentVersion()) ||
                raid.mapDefinitionId != kFieldIntelligenceSourceMapId ||
                source.mapDefinitionId != raid.mapDefinitionId ||
                !validLostRecordMetadata(source) || recovery.opened || recovery.roots.size() != 1U ||
                !raid.startingAssets || (pursuit->claimed && !pursuit->deathPosition) ||
                (record != profile.lostRaidRecords.end() && record->second != source) ||
                (!pursuit->claimed && record == profile.lostRaidRecords.end()) ||
                (profile.recoveryTask && profile.recoveryTask->sourceRecord.recordId == source.recordId))
                return {false, "pending Raid pursuit record is invalid"};

            const auto &root = recovery.roots.front();
            const auto selected = selectRaidPursuitWeapon(*raid.startingAssets, content, source);
            const auto *before = raid.startingAssets->find(root.assetId);
            const auto *gun = profile.assets.find(root.assetId);
            const auto *lostBefore = before ? std::get_if<LostRaidAssetLocation>(&before->location) : nullptr;
            const auto *lostNow = gun ? std::get_if<LostRaidAssetLocation>(&gun->location) : nullptr;
            if (selected != root.assetId || !lostBefore || lostBefore->sourceSlot != root.sourceSlot ||
                !gun || gun->definitionId != before->definitionId || gun->quantity != 1U ||
                (pursuit->claimed
                    ? lostNow != nullptr
                    : !lostNow || lostNow->recordId != source.recordId || lostNow->sourceSlot != root.sourceSlot) ||
                std::any_of(raid.loot.begin(), raid.loot.end(),
                    [&](const auto &loot) { return loot.assetId == root.assetId; }))
                return {false, "pending Raid pursuit weapon ownership is invalid"};

            const auto *asset = profile.assets.find(pursuit->corpseAssetId);
            const auto *corpse = asset ? std::get_if<RaidSceneContainerAssetLocation>(&asset->location) : nullptr;
            const Vec2 position = pursuit->deathPosition.value_or(pursuit->fallbackSearchPosition);
            if (!corpse || asset->definitionId != kRaidLostWeaponPursuitCorpseId || corpse->raidId != raid.raidId ||
                corpse->spaceId != outdoorRaidSpaceId() || corpse->position.x != position.x || corpse->position.y != position.y ||
                raid.startingAssets->find(pursuit->corpseAssetId) ||
                !raidLostWeaponCorpsePointClear(*raidMap, raid, position) ||
                std::any_of(profile.assets.records().begin(), profile.assets.records().end(),
                    [&](const auto &entry)
                    {
                        const auto *stored = std::get_if<StoredAssetLocation>(&entry.second.location);
                        return stored && stored->container.kind == ProfileContainerKind::AssetCompartment &&
                            stored->container.ownerAssetId == pursuit->corpseAssetId;
                    }))
                return {false, "pending Raid pursuit corpse is invalid"};
        }
        else if (raid.selfRecovery.has_value())
        {
            const RaidSelfRecoverySnapshot &recovery = *raid.selfRecovery;
            const auto record = profile.lostRaidRecords.find(
                recovery.sourceRecord.recordId);
            const bool sourceOwnershipValid = recovery.opened
                ? record == profile.lostRaidRecords.end()
                : record != profile.lostRaidRecords.end() &&
                    record->second == recovery.sourceRecord;
            const RaidAnchorPlacementSnapshot *recoveryAnchor =
                districtLayoutRules
                    ? findRaidAnchorPlacement(
                          raid.spatialLayout, kRaidAnchorSelfRecovery)
                    : nullptr;
            const bool cacheMatches = districtLayoutRules
                ? recoveryAnchor != nullptr &&
                    recovery.cachePosition.x ==
                        recoveryAnchor->bounds.position.x +
                            recoveryAnchor->bounds.size.x * 0.5F &&
                    recovery.cachePosition.y ==
                        recoveryAnchor->bounds.position.y +
                            recoveryAnchor->bounds.size.y * 0.5F
                : std::any_of(
                      raidMap->raidLootSlots.begin(),
                      raidMap->raidLootSlots.end(),
                      [&](const RaidLootSlotDefinition &slot)
                      {
                          return slot.position.x == recovery.cachePosition.x &&
                              slot.position.y == recovery.cachePosition.y;
                      });
            std::set<EquipmentSlotKind> sourceSlots;
            std::set<std::uint32_t> recoverySlots;
            bool rootsValid = !recovery.roots.empty();
            for (const RaidSelfRecoveryRootSnapshot &root : recovery.roots)
            {
                const AssetRecord *asset = profile.assets.find(root.assetId);
                const auto *lost = asset != nullptr
                    ? std::get_if<LostRaidAssetLocation>(&asset->location)
                    : nullptr;
                const auto *ground = asset != nullptr
                    ? std::get_if<RaidGroundAssetLocation>(&asset->location)
                    : nullptr;
                const bool carried = asset != nullptr &&
                    assetIsCarried(profile, root.assetId);
                const auto loot = std::find_if(
                    raid.loot.begin(), raid.loot.end(),
                    [&](const RaidLootSnapshot &candidate)
                    { return candidate.assetId == root.assetId; });
                const bool phaseValid = recovery.opened
                    ? asset != nullptr && (carried ||
                        (ground != nullptr &&
                         ground->raidId == raid.raidId &&
                         ground->lootSlotIndex == root.lootSlotIndex)) &&
                        loot != raid.loot.end() &&
                        loot->slotIndex == root.lootSlotIndex &&
                        loot->position.x == root.position.x &&
                        loot->position.y == root.position.y &&
                        loot->collected == carried
                    : lost != nullptr &&
                        lost->recordId == recovery.sourceRecord.recordId &&
                        lost->sourceSlot == root.sourceSlot &&
                        loot == raid.loot.end();
                rootsValid = rootsValid && root.assetId != 0U &&
                    (recovery.sourceRecord.kind == LostRaidRecordKind::Player ||
                        (asset && isRaidSquadLossRoot(content, recovery.sourceRecord.kind, *asset, root.sourceSlot))) &&
                    std::isfinite(root.position.x) &&
                    std::isfinite(root.position.y) && phaseValid &&
                    sourceSlots.insert(root.sourceSlot).second &&
                    recoverySlots.insert(root.lootSlotIndex).second;
            }
            if (!validLostRecordMetadata(recovery.sourceRecord) ||
                recovery.sourceRecord.mapDefinitionId != raid.mapDefinitionId ||
                !std::isfinite(recovery.cachePosition.x) ||
                !std::isfinite(recovery.cachePosition.y) ||
                !std::isfinite(recovery.interactionDurationSeconds) ||
                recovery.interactionDurationSeconds <= 0.0F ||
                recovery.interactionDurationSeconds > 10.0F ||
                !cacheMatches || !sourceOwnershipValid || !rootsValid)
            {
                return {false, "pending Raid self-recovery snapshot is invalid"};
            }
        }
        if (spatialLayoutRules)
        {
            const auto insideWalkable = [raidMap](ContentRect rect) noexcept
            {
                return std::isfinite(rect.position.x) &&
                    std::isfinite(rect.position.y) &&
                    std::isfinite(rect.size.x) &&
                    std::isfinite(rect.size.y) && rect.size.x > 0.0F &&
                    rect.size.y > 0.0F &&
                    rect.position.x >=
                        raidMap->walkableBounds.position.x &&
                    rect.position.y >=
                        raidMap->walkableBounds.position.y &&
                    rect.position.x + rect.size.x <=
                        raidMap->walkableBounds.position.x +
                            raidMap->walkableBounds.size.x &&
                    rect.position.y + rect.size.y <=
                        raidMap->walkableBounds.position.y +
                            raidMap->walkableBounds.size.y;
            };
            const ProceduralOutdoorDefinition &procedural =
                raidMap->proceduralOutdoor;
            const bool legacyScatterLayoutRules =
                spatialLayoutRules && !playableOutdoorRules;
            const bool generatedCountValid = !procedural.enabled ||
                raid.spatialLayout.usedFallback ||
                (legacyScatterLayoutRules
                     ? raid.spatialLayout.ballisticBlockers.size() >= 18U &&
                           raid.spatialLayout.ballisticBlockers.size() <= 26U
                     : legacyPlayableOutdoorRules
                         ? raid.spatialLayout.ballisticBlockers.size() >= 70U &&
                               raid.spatialLayout.ballisticBlockers.size() <= 95U
                         : raid.spatialLayout.ballisticBlockers.size() >=
                                   procedural.minimumBlockers &&
                               raid.spatialLayout.ballisticBlockers.size() <=
                                   procedural.maximumBlockers);
            const auto frozenVersion = raid.spatialLayout.layoutVersion;
            bool districtVersionValid = frozenVersion == (legacyDistrictLayoutRules ? 3U : procedural.layoutVersion);
            if (!legacyDistrictLayoutRules && raid.mapDefinitionId == kHospitalFloorplanMapId &&
                (procedural.layoutVersion == kHospitalLegacyOutdoorLayoutVersion ||
                 isHospitalHybridLayoutVersion(procedural.layoutVersion)))
            {
                districtVersionValid = frozenVersion == kHospitalLegacyOutdoorLayoutVersion ||
                    (isHospitalHybridLayoutVersion(frozenVersion) && regionalMissionCount == 0U &&
                     supportsHospitalHybridOutdoorContent(content.contentVersion()));
            }
            const bool layoutVersionValid = !playableOutdoorRules ||
                (!procedural.enabled
                     ? raid.spatialLayout.layoutVersion == 0U &&
                           raid.spatialLayout.roadCells.empty()
                     : legacyPlayableOutdoorRules
                         ? raid.spatialLayout.layoutVersion == 2U &&
                               !raid.spatialLayout.roadCells.empty()
                         : districtVersionValid &&
                               !raid.spatialLayout.roadCells.empty());
            const bool fallbackStateValid =
                raid.spatialLayout.usedFallback
                    ? raid.spatialLayout.fallbackReason ==
                          RaidMapFallbackReason::AttemptsExhausted
                    : raid.spatialLayout.fallbackReason ==
                          RaidMapFallbackReason::None;
            bool fixedLayoutValid = procedural.enabled ||
                raid.spatialLayout.ballisticBlockers.size() ==
                    raidMap->ballisticBlockers.size();
            if (!procedural.enabled && fixedLayoutValid)
            {
                for (std::size_t index{};
                     index < raidMap->ballisticBlockers.size();
                     ++index)
                {
                    fixedLayoutValid = fixedLayoutValid &&
                        raid.spatialLayout.ballisticBlockers[index] ==
                            raidMap->ballisticBlockers[index].bounds;
                }
            }
            RaidMapGenerationAnchors anchors;
            anchors.playerSpawn = raid.playerSpawn;
            anchors.extractionPoint = raid.extractionPoint;
            anchors.occupiedRegions = {
                raidMap->highRisk.emergencyExtractionPoint,
                raidMap->highRisk.conditionalExtractionPoint,
                raidMap->highRisk.activationControlPoint,
                raidMap->highRisk.advancedResourceArea};
            if (raid.credentialExtraction)
            {
                const auto bounds = raid.credentialExtraction->definition.extractionPoint;
                anchors.occupiedRegions.push_back(bounds);
                anchors.reachablePoints.push_back(Vec2{
                    bounds.position.x + bounds.size.x * 0.5F,
                    bounds.position.y + bounds.size.y * 0.5F});
            }
            for (const RaidEnemySnapshot &enemy : raid.enemies)
            {
                if (enemy.spaceId != outdoorRaidSpaceId())
                {
                    continue;
                }
                anchors.occupiedRegions.push_back(
                    ContentRect{enemy.position, enemy.size});
                anchors.reachablePoints.push_back(
                    Vec2{enemy.position.x + enemy.size.x * 0.5F,
                         enemy.position.y + enemy.size.y * 0.5F});
            }
            for (const RaidLootSnapshot &loot : raid.loot)
            {
                if (loot.spaceId != outdoorRaidSpaceId())
                {
                    continue;
                }
                if (selfRecoveryRootIds.contains(loot.assetId))
                {
                    continue;
                }
                anchors.reachablePoints.push_back(loot.position);
            }
            if (raid.selfRecovery.has_value() && !pursuit)
            {
                anchors.reachablePoints.push_back(
                    raid.selfRecovery->cachePosition);
            }
            for (const EnemySpawnDefinition &spawn :
                 raidMap->highRisk.pressureSpawns)
            {
                anchors.occupiedRegions.push_back(
                    ContentRect{spawn.position, spawn.size});
            }
            const auto addRegion = [&anchors](ContentRect region)
            {
                anchors.reachablePoints.push_back(
                    Vec2{region.position.x + region.size.x * 0.5F,
                         region.position.y + region.size.y * 0.5F});
            };
            addRegion(raidMap->highRisk.emergencyExtractionPoint);
            addRegion(raidMap->highRisk.conditionalExtractionPoint);
            addRegion(raidMap->highRisk.activationControlPoint);
            addRegion(raidMap->highRisk.advancedResourceArea);
            if (raid.rescue.has_value())
            {
                anchors.occupiedRegions.push_back(
                    raid.rescue->transferPoint);
                addRegion(raid.rescue->transferPoint);
            }
            for (std::size_t interiorIndex{};
                 interiorIndex < raid.interiors.size(); ++interiorIndex)
            {
                const RaidInteriorSnapshot &interior =
                    raid.interiors[interiorIndex];
                if (specialLocationRules && !districtLayoutRules)
                {
                    const RaidInteriorDefinition &definition =
                        raidMap->interiors[interiorIndex];
                    const auto placement = std::find_if(
                        definition.exteriorPlacements.begin(),
                        definition.exteriorPlacements.end(),
                        [&](const RaidExteriorPlacementDefinition &candidate)
                        {
                            return candidate.entrance ==
                                    interior.exteriorEntrance &&
                                candidate.returnPoint.x ==
                                    interior.exteriorReturn.x &&
                                candidate.returnPoint.y ==
                                    interior.exteriorReturn.y;
                        });
                    if (placement == definition.exteriorPlacements.end() ||
                        !raidExteriorPlacementIsLegal(*placement, anchors))
                    {
                        return {false,
                                "pending Raid special location is invalid"};
                    }
                }
                if (multipleInteriorRules)
                {
                    appendRaidExteriorPlacementAnchors(
                        anchors,
                        RaidExteriorPlacementDefinition{
                            {},
                            interior.exteriorEntrance,
                            interior.exteriorReturn});
                }
                else
                {
                    anchors.occupiedRegions.push_back(
                        interior.exteriorEntrance);
                    addRegion(interior.exteriorEntrance);
                }
            }
            const std::uint64_t expectedLayoutHash = playableOutdoorRules
                ? raidMapLayoutHash(raid.spatialLayout)
                : raidMapLayoutHash(raid.spatialLayout.ballisticBlockers);
            bool districtSnapshotValid = true;
            if (districtLayoutRules)
            {
                std::set<std::string> anchorIds;
                std::set<std::uint16_t> districtIds;
                for (const RaidDistrictSnapshot &district :
                     raid.spatialLayout.districts)
                    districtSnapshotValid = districtSnapshotValid &&
                        district.instanceId != 0U &&
                        districtIds.insert(district.instanceId).second &&
                        !district.definitionId.empty() &&
                        !district.displayName.empty() &&
                        !district.cells.empty();
                for (const RaidAnchorPlacementSnapshot &placement :
                     raid.spatialLayout.anchorPlacements)
                    districtSnapshotValid = districtSnapshotValid &&
                        !placement.id.empty() &&
                        anchorIds.insert(placement.id).second &&
                        districtIds.contains(placement.districtInstanceId) &&
                        insideWalkable(placement.bounds);
                const auto matchesRect = [&](std::string_view id,
                                             RaidMapAnchorKind kind,
                                             ContentRect bounds)
                {
                    const auto *placement = findRaidAnchorPlacement(
                        raid.spatialLayout, id);
                    return placement != nullptr && placement->kind == kind &&
                        placement->bounds == bounds;
                };
                const auto matchesPoint = [&](std::string_view id,
                                              RaidMapAnchorKind kind,
                                              Vec2 point,
                                              bool useCenter)
                {
                    const auto *placement = findRaidAnchorPlacement(
                        raid.spatialLayout, id);
                    if (placement == nullptr || placement->kind != kind)
                        return false;
                    const Vec2 expected = useCenter
                        ? Vec2{placement->bounds.position.x +
                                   placement->bounds.size.x * 0.5F,
                               placement->bounds.position.y +
                                   placement->bounds.size.y * 0.5F}
                        : placement->bounds.position;
                    return point.x == expected.x && point.y == expected.y;
                };
                const bool hybridHospital = isHospitalHybridLayoutVersion(frozenVersion);
                // Each authored hospital district occupies one connected region.
                const auto expectedDistricts = hybridHospital ? procedural.districtArchetypes.size() : 8U;
                const auto expectedLandmarks = hybridHospital ? procedural.landmarkTemplates.size() : 3U;
                districtSnapshotValid = districtSnapshotValid &&
                    districtVersionValid &&
                    raid.spatialLayout.districts.size() == expectedDistricts &&
                    raid.spatialLayout.landmarks.size() == expectedLandmarks &&
                    !raid.spatialLayout.terrainSpans.empty() &&
                    !raid.spatialLayout.props.empty() &&
                    matchesPoint(kRaidAnchorPlayerSpawn,
                                 RaidMapAnchorKind::PlayerSpawn,
                                 raid.playerSpawn, false) &&
                    matchesRect(kRaidAnchorNormalExtraction,
                                RaidMapAnchorKind::NormalExtraction,
                                raid.extractionPoint) &&
                    findRaidAnchorPlacement(
                        raid.spatialLayout,
                        kRaidAnchorEmergencyExtraction) != nullptr &&
                    findRaidAnchorPlacement(
                        raid.spatialLayout,
                        kRaidAnchorConditionalExtraction) != nullptr &&
                    findRaidAnchorPlacement(
                        raid.spatialLayout,
                        kRaidAnchorHighRiskControl) != nullptr &&
                    findRaidAnchorPlacement(
                        raid.spatialLayout,
                        kRaidAnchorAdvancedResource) != nullptr;
                std::set<std::string> resourcePointIds;
                std::size_t resourceCapacity{};
                if (resourceEcologyRules)
                {
                    districtSnapshotValid = districtSnapshotValid &&
                        !raid.spatialLayout.resourcePoints.empty();
                    for (const RaidResourcePointSnapshot &resourcePoint :
                         raid.spatialLayout.resourcePoints)
                    {
                        const auto definition = std::find_if(
                            raidMap->proceduralOutdoor
                                .resourcePointArchetypes.begin(),
                            raidMap->proceduralOutdoor
                                .resourcePointArchetypes.end(),
                            [&](const RaidResourcePointArchetypeDefinition &value)
                            { return value.id == resourcePoint.definitionId; });
                        const auto *anchor = findRaidAnchorPlacement(
                            raid.spatialLayout, resourcePoint.instanceId);
                        const auto district = std::find_if(
                            raid.spatialLayout.districts.begin(),
                            raid.spatialLayout.districts.end(),
                            [&](const RaidDistrictSnapshot &value)
                            {
                                return value.instanceId ==
                                    resourcePoint.districtInstanceId;
                            });
                        const auto landmark = std::find_if(
                            raid.spatialLayout.landmarks.begin(),
                            raid.spatialLayout.landmarks.end(),
                            [&](const RaidLandmarkPlacementSnapshot &value)
                            {
                                return value.definitionId ==
                                    resourcePoint.landmarkDefinitionId;
                            });
                        const bool districtAllowed =
                            definition != raidMap->proceduralOutdoor
                                .resourcePointArchetypes.end() &&
                            district != raid.spatialLayout.districts.end() &&
                            (definition->allowedDistrictKinds.empty() ||
                             std::find(
                                 definition->allowedDistrictKinds.begin(),
                                 definition->allowedDistrictKinds.end(),
                                 district->kind) !=
                                 definition->allowedDistrictKinds.end());
                        const bool landmarkBindingValid =
                            definition != raidMap->proceduralOutdoor
                                .resourcePointArchetypes.end() &&
                            (definition->landmarkDefinitionId.empty()
                                 ? landmark ==
                                       raid.spatialLayout.landmarks.end()
                                 : landmark !=
                                           raid.spatialLayout.landmarks.end() &&
                                       landmark->districtInstanceId ==
                                           resourcePoint.districtInstanceId);
                        const bool legacyOrdinaryLootTable =
                            (resourcePoint.definitionId ==
                                 "resource_point.frontier.maintenance_cache" ||
                             resourcePoint.definitionId ==
                                 "resource_point.frontier.roadside_salvage" ||
                             resourcePoint.definitionId ==
                                 "resource_point.frontier.service_supplies") &&
                            resourcePoint.lootTableId ==
                                LootTableDefinitionId{"loot.raid.alpha"};
                        const bool legacyHighValueLootTable =
                            (resourcePoint.definitionId ==
                                 "resource_point.frontier.secured_cargo" ||
                             resourcePoint.definitionId ==
                                 "resource_point.frontier.freight_manifest" ||
                             resourcePoint.definitionId ==
                                 "resource_point.frontier.fabrication_stock") &&
                            resourcePoint.lootTableId == LootTableDefinitionId{
                                "loot.raid.high_risk_v1"};
                        const bool lootTableValid =
                            definition != raidMap->proceduralOutdoor
                                .resourcePointArchetypes.end() &&
                            (resourcePoint.lootTableId ==
                                 definition->lootTableId ||
                             (!frontierLootIdentityRules &&
                              (legacyOrdinaryLootTable ||
                               legacyHighValueLootTable)));
                        districtSnapshotValid = districtSnapshotValid &&
                            !resourcePoint.instanceId.empty() &&
                            resourcePointIds.insert(
                                resourcePoint.instanceId).second &&
                            definition != raidMap->proceduralOutdoor
                                .resourcePointArchetypes.end() &&
                            resourcePoint.displayName == definition->displayName &&
                            resourcePoint.kind == definition->kind &&
                            lootTableValid &&
                            resourcePoint.riskTier == definition->riskTier &&
                            resourcePoint.capacity == raidResourcePointCapacity(
                                frozenVersion, *definition, resourcePoint.instanceId) &&
                            resourcePoint.capacity > 0U &&
                            anchor != nullptr &&
                            anchor->kind == RaidMapAnchorKind::ResourcePoint &&
                            resourcePoint.bounds == anchor->bounds &&
                            resourcePoint.districtInstanceId ==
                                anchor->districtInstanceId &&
                            districtAllowed &&
                            resourcePoint.landmarkDefinitionId ==
                                definition->landmarkDefinitionId &&
                            landmarkBindingValid &&
                            insideWalkable(resourcePoint.bounds);
                        resourceCapacity += resourcePoint.capacity;
                    }
                    for (const RaidResourcePointArchetypeDefinition &definition :
                         raidMap->proceduralOutdoor.resourcePointArchetypes)
                    {
                        const std::size_t count = std::count_if(
                            raid.spatialLayout.resourcePoints.begin(),
                            raid.spatialLayout.resourcePoints.end(),
                            [&](const RaidResourcePointSnapshot &value)
                            { return value.definitionId == definition.id; });
                        districtSnapshotValid = districtSnapshotValid &&
                            count >= definition.minimumInstances &&
                            count <= definition.maximumInstances;
                    }
                    districtSnapshotValid = districtSnapshotValid &&
                        resourceCapacity == outdoorRegularLootCount;
                }
                else
                {
                    districtSnapshotValid = districtSnapshotValid &&
                        raid.spatialLayout.resourcePoints.empty();
                }
                if (raid.rescue.has_value())
                {
                    districtSnapshotValid = districtSnapshotValid &&
                        matchesRect(kRaidAnchorRescue,
                                    RaidMapAnchorKind::Rescue,
                                    raid.rescue->transferPoint);
                    if (raid.rescue->definitionId == kHospitalMedicalRescueId)
                    {
                        const auto *anchor = findRaidAnchorPlacement(raid.spatialLayout, kRaidAnchorRescue);
                        districtSnapshotValid = districtSnapshotValid && anchor &&
                            std::any_of(raid.spatialLayout.districts.begin(), raid.spatialLayout.districts.end(),
                                [anchor](const auto &district) {
                                    return district.instanceId == anchor->districtInstanceId &&
                                        (isHospitalRescueDistrictInstance(district.definitionId, kHospitalRescueParkingDistrict) ||
                                         isHospitalRescueDistrictInstance(district.definitionId, kHospitalRescueCampusDistrict));
                                });
                    }
                }
                if (encounterEcologyRules)
                {
                    const auto *playerAnchor = findRaidAnchorPlacement(
                        raid.spatialLayout,
                        kRaidAnchorPlayerSpawn);
                    for (std::size_t index{};
                         index < raid.encounterGroups.size(); ++index)
                    {
                        const RaidEncounterGroupSnapshot &group =
                            raid.encounterGroups[index];
                        const auto *anchor = findRaidAnchorPlacement(
                            raid.spatialLayout,
                            raidIndexedAnchorId("encounter", index));
                        if (anchor == nullptr)
                        {
                            districtSnapshotValid = false;
                            continue;
                        }
                        const Vec2 anchorCenter{
                            anchor->bounds.position.x +
                                anchor->bounds.size.x * 0.5F,
                            anchor->bounds.position.y +
                                anchor->bounds.size.y * 0.5F};
                        const auto definition = std::find_if(
                            raidMap->proceduralOutdoor
                                .encounterArchetypes.begin(),
                            raidMap->proceduralOutdoor
                                .encounterArchetypes.end(),
                            [&](const RaidEncounterArchetypeDefinition &value)
                            { return value.id == group.definitionId; });
                        const auto district = std::find_if(
                            raid.spatialLayout.districts.begin(),
                            raid.spatialLayout.districts.end(),
                            [&](const RaidDistrictSnapshot &value)
                            {
                                return value.instanceId ==
                                    anchor->districtInstanceId;
                            });
                        const bool districtAllowed =
                            definition != raidMap->proceduralOutdoor
                                .encounterArchetypes.end() &&
                            district != raid.spatialLayout.districts.end() &&
                            std::find(
                                definition->allowedDistrictKinds.begin(),
                                definition->allowedDistrictKinds.end(),
                                district->kind) !=
                                definition->allowedDistrictKinds.end();
                        bool outsidePlayerSpawn =
                            !protectedEncounterSpawnRules;
                        if (protectedEncounterSpawnRules &&
                            playerAnchor != nullptr)
                        {
                            const Vec2 playerCenter{
                                playerAnchor->bounds.position.x +
                                    playerAnchor->bounds.size.x * 0.5F,
                                playerAnchor->bounds.position.y +
                                    playerAnchor->bounds.size.y * 0.5F};
                            const float radius = raidMap->proceduralOutdoor
                                .minimumEnemySpawnDistance;
                            const ContentRect exclusion{
                                {playerCenter.x - radius,
                                 playerCenter.y - radius},
                                {radius * 2.0F, radius * 2.0F}};
                            outsidePlayerSpawn =
                                !overlaps(exclusion, anchor->bounds);
                        }
                        districtSnapshotValid = districtSnapshotValid &&
                            anchor != nullptr &&
                            anchor->kind == RaidMapAnchorKind::Enemy &&
                            districtAllowed &&
                            outsidePlayerSpawn &&
                            group.homePosition.x == anchorCenter.x &&
                            group.homePosition.y == anchorCenter.y;
                        for (std::uint32_t memberIndex :
                             group.memberEnemyIndices)
                        {
                            if (memberIndex >= raid.enemies.size())
                            {
                                districtSnapshotValid = false;
                                continue;
                            }
                            const RaidEnemySnapshot &enemy =
                                raid.enemies[memberIndex];
                            districtSnapshotValid = districtSnapshotValid &&
                                enemy.position.x >= anchor->bounds.position.x &&
                                enemy.position.y >= anchor->bounds.position.y &&
                                enemy.position.x + enemy.size.x <=
                                    anchor->bounds.position.x +
                                        anchor->bounds.size.x &&
                                enemy.position.y + enemy.size.y <=
                                    anchor->bounds.position.y +
                                        anchor->bounds.size.y;
                        }
                    }
                }
                else
                {
                    for (std::size_t index{};
                         index < raid.enemies.size(); ++index)
                    {
                        const RaidEnemySnapshot &enemy = raid.enemies[index];
                        if (enemy.spaceId == outdoorRaidSpaceId())
                        {
                            districtSnapshotValid = districtSnapshotValid &&
                                matchesPoint(
                                    raidIndexedAnchorId("enemy", index),
                                    RaidMapAnchorKind::Enemy,
                                    enemy.position, false);
                        }
                    }
                }
                for (std::size_t index{}; index < raid.loot.size(); ++index)
                {
                    const RaidLootSnapshot &loot = raid.loot[index];
                    if (loot.spaceId == outdoorRaidSpaceId() &&
                        !selfRecoveryRootIds.contains(loot.assetId))
                    {
                        if (loot.requiresHighRisk)
                        {
                            const std::size_t ordinal = loot.slotIndex -
                                (resourceEcologyRules
                                     ? expectedResourceLootCount
                                     : raidMap->raidLootSlots.size());
                            const std::size_t count = raidMap->highRisk
                                .advancedLootSlots.size();
                            if (highRiskCrisisRules &&
                                raid.highRiskCrisis.has_value())
                            {
                                const ContentRect focus =
                                    raid.highRiskCrisis->focusArea;
                                const auto targetPoint = std::find_if(
                                    raid.spatialLayout.resourcePoints.begin(),
                                    raid.spatialLayout.resourcePoints.end(),
                                    [&](const RaidResourcePointSnapshot &value)
                                    {
                                        return value.instanceId ==
                                            raid.highRiskCrisis
                                                ->resourcePointInstanceId;
                                    });
                                districtSnapshotValid = districtSnapshotValid &&
                                    targetPoint !=
                                        raid.spatialLayout.resourcePoints.end() &&
                                    loot.resourcePointInstanceId ==
                                        raid.highRiskCrisis
                                            ->resourcePointInstanceId &&
                                    loot.resourcePointSlotIndex ==
                                        targetPoint->capacity + ordinal;
                                districtSnapshotValid = districtSnapshotValid &&
                                    loot.position.x ==
                                        focus.position.x + focus.size.x *
                                            static_cast<float>(ordinal + 1U) /
                                            static_cast<float>(count + 1U) &&
                                    loot.position.y ==
                                        focus.position.y +
                                            focus.size.y * 0.5F;
                            }
                            else
                            {
                                const auto *resource =
                                    findRaidAnchorPlacement(
                                        raid.spatialLayout,
                                        kRaidAnchorAdvancedResource);
                                districtSnapshotValid = districtSnapshotValid &&
                                    resource != nullptr &&
                                    loot.position.x ==
                                        resource->bounds.position.x +
                                            resource->bounds.size.x *
                                                static_cast<float>(
                                                    ordinal + 1U) /
                                                static_cast<float>(count + 1U) &&
                                    loot.position.y ==
                                        resource->bounds.position.y +
                                            resource->bounds.size.y * 0.5F;
                            }
                        }
                        else if (!resourceEcologyRules)
                            districtSnapshotValid = districtSnapshotValid &&
                                matchesPoint(
                                    raidIndexedAnchorId("loot", index),
                                    RaidMapAnchorKind::Loot,
                                    loot.position, true);
                        else
                        {
                            const auto point = std::find_if(
                                raid.spatialLayout.resourcePoints.begin(),
                                raid.spatialLayout.resourcePoints.end(),
                                [&](const RaidResourcePointSnapshot &value)
                                {
                                    return value.instanceId ==
                                        loot.resourcePointInstanceId;
                                });
                            const Vec2 expected = point ==
                                    raid.spatialLayout.resourcePoints.end()
                                ? Vec2{}
                                : raidResourcePointLootPosition(
                                      *point,
                                      loot.resourcePointSlotIndex);
                            districtSnapshotValid = districtSnapshotValid &&
                                point != raid.spatialLayout.resourcePoints.end() &&
                                loot.resourcePointSlotIndex < point->capacity &&
                                loot.position.x == expected.x &&
                                loot.position.y == expected.y;
                        }
                    }
                }
                for (std::size_t index{}; index < raid.interiors.size(); ++index)
                    districtSnapshotValid = districtSnapshotValid &&
                        matchesRect(raidIndexedAnchorId("interior", index),
                                    RaidMapAnchorKind::InteriorEntrance,
                                    raid.interiors[index].exteriorEntrance);
                const std::size_t expectedAnchorCount = 6U +
                    static_cast<std::size_t>(raid.credentialExtraction.has_value()) +
                    static_cast<std::size_t>(raid.rescue.has_value()) +
                    static_cast<std::size_t>(raid.selfRecovery.has_value()) +
                    (encounterEcologyRules
                         ? raid.encounterGroups.size()
                         : outdoorEnemyCount) +
                    (resourceEcologyRules
                         ? raid.spatialLayout.resourcePoints.size()
                         : outdoorRegularLootCount) +
                    raidMap->highRisk.pressureSpawns.size() +
                    raid.interiors.size();
                districtSnapshotValid = districtSnapshotValid &&
                    raid.spatialLayout.anchorPlacements.size() ==
                        expectedAnchorCount;
            }
            if (raid.spatialLayout.layoutHash == 0U ||
                raid.spatialLayout.layoutHash != expectedLayoutHash)
                return {false, "pending Raid spatial layout hash is invalid"};
            if (!layoutVersionValid)
                return {false, "pending Raid spatial layout version is invalid"};
            if (!fallbackStateValid)
                return {false, "pending Raid spatial fallback is invalid"};
            if (!generatedCountValid || !fixedLayoutValid)
                return {false, "pending Raid spatial blocker set is invalid"};
            if (!districtSnapshotValid)
                return {false, "pending Raid district snapshot is invalid"};
            if ((procedural.enabled &&
                 (raid.spatialLayout.generationAttempt == 0U ||
                  raid.spatialLayout.generationAttempt >
                      procedural.maximumAttempts)) ||
                (!procedural.enabled &&
                 (raid.spatialLayout.generationAttempt != 0U ||
                  raid.spatialLayout.usedFallback)))
                return {false, "pending Raid generation attempt is invalid"};
            if (std::any_of(
                    raid.spatialLayout.ballisticBlockers.begin(),
                    raid.spatialLayout.ballisticBlockers.end(),
                    [&insideWalkable](ContentRect blocker)
                    { return !insideWalkable(blocker); }))
                return {false, "pending Raid spatial blocker bounds are invalid"};
            if (procedural.enabled && !legacyPlayableOutdoorRules &&
                !raidMapLayoutConnectsAnchors(
                    *raidMap, raid.spatialLayout, anchors))
                return {false, "pending Raid spatial connectivity is invalid"};
        }
        if (highRiskCrisisRules != raid.highRiskCrisis.has_value())
        {
            return {false, "pending Raid high-risk crisis rules are invalid"};
        }
        if (raid.highRiskCrisis.has_value())
        {
            const RaidHighRiskCrisisSnapshot &crisis = *raid.highRiskCrisis;
            const bool legacyCrisisLootTable =
                raid.rulesVersion ==
                    "procedural-frontier-high-risk-crisis-28" &&
                ((crisis.definitionId ==
                      "crisis.frontier.road_convergence" &&
                  crisis.advancedLootTableId == LootTableDefinitionId{
                      "loot.frontier.service_supplies_v1"}) ||
                 (crisis.definitionId ==
                      "crisis.frontier.industrial_breach" &&
                  crisis.advancedLootTableId == LootTableDefinitionId{
                      "loot.frontier.fabrication_stock_v1"}) ||
                 (crisis.definitionId ==
                      "crisis.frontier.freight_lockdown" &&
                  crisis.advancedLootTableId == LootTableDefinitionId{
                      "loot.frontier.freight_manifest_v1"}));
            const auto definition = std::find_if(
                raidMap->highRisk.crises.begin(),
                raidMap->highRisk.crises.end(),
                [&](const HighRiskCrisisDefinition &candidate)
                { return candidate.id == crisis.definitionId; });
            const auto resourcePoint = std::find_if(
                raid.spatialLayout.resourcePoints.begin(),
                raid.spatialLayout.resourcePoints.end(),
                [&](const RaidResourcePointSnapshot &candidate)
                {
                    return candidate.instanceId ==
                        crisis.resourcePointInstanceId;
                });
            const auto district = std::find_if(
                raid.spatialLayout.districts.begin(),
                raid.spatialLayout.districts.end(),
                [&](const RaidDistrictSnapshot &candidate)
                { return candidate.instanceId == crisis.districtInstanceId; });
            if (definition == raidMap->highRisk.crises.end() ||
                resourcePoint == raid.spatialLayout.resourcePoints.end() ||
                district == raid.spatialLayout.districts.end() ||
                crisis.displayName != definition->displayName ||
                crisis.warning != definition->warning ||
                crisis.districtInstanceId !=
                    resourcePoint->districtInstanceId ||
                !(crisis.focusArea == resourcePoint->bounds) ||
                std::find(
                    definition->allowedDistrictKinds.begin(),
                    definition->allowedDistrictKinds.end(),
                    district->kind) ==
                    definition->allowedDistrictKinds.end() ||
                crisis.initialWaveDelaySeconds !=
                    definition->initialWaveDelaySeconds ||
                crisis.waveIntervalSeconds !=
                    definition->waveIntervalSeconds ||
                crisis.waveSize != definition->waveSize ||
                crisis.activeEnemyCap != definition->activeEnemyCap ||
                crisis.activeEnemyCap < outdoorEnemyCount ||
                (crisis.advancedLootTableId !=
                     definition->advancedLootTableId &&
                 !legacyCrisisLootTable) ||
                crisis.pressureSpawns.size() !=
                    definition->pressureSpawnCount)
            {
                return {false, "pending Raid high-risk crisis is invalid"};
            }
            if (const auto &blockade = crisis.roadBlockade)
            {
                const auto insideWalkable = [&](Vec2 point)
                {
                    const auto &walkable = raidMap->walkableBounds;
                    return point.x >= walkable.position.x && point.y >= walkable.position.y &&
                        point.x <= walkable.position.x + walkable.size.x &&
                        point.y <= walkable.position.y + walkable.size.y;
                };
                const auto &bounds = blockade->bounds;
                const Vec2 farCorner{bounds.position.x + bounds.size.x,
                                     bounds.position.y + bounds.size.y};
                if (!supportsFrontierHighRiskBlockadeContent(content.contentVersion()) ||
                    regionalMissionCount != 0U || raid.mapDefinitionId != kFreightCrateMapId ||
                    !(bounds.size.x > 0.0F && bounds.size.y > 0.0F) ||
                    !insideWalkable(bounds.position) || !insideWalkable(farCorner) ||
                    !insideWalkable(blockade->routeEntry) || !insideWalkable(blockade->routeExit) ||
                    !std::all_of(blockade->detourCorners.begin(), blockade->detourCorners.end(), insideWalkable) ||
                    !(blockade->detourExtraDistance >= kRaidRoadBlockadeMinimumDetour &&
                      blockade->detourExtraDistance <= kRaidRoadBlockadeMaximumDetour))
                    return {false, "pending Raid road blockade is invalid"};
            }
            std::set<std::string> pressureAnchorIds;
            for (const RaidHighRiskPressureSpawnSnapshot &spawn :
                 crisis.pressureSpawns)
            {
                const auto *anchor = findRaidAnchorPlacement(
                    raid.spatialLayout, spawn.anchorId);
                const auto source = std::find_if(
                    raidMap->highRisk.pressureSpawns.begin(),
                    raidMap->highRisk.pressureSpawns.end(),
                    [&](const EnemySpawnDefinition &candidate)
                    {
                        const std::size_t index = static_cast<std::size_t>(
                            &candidate -
                            raidMap->highRisk.pressureSpawns.data());
                        return spawn.anchorId ==
                            raidIndexedAnchorId("pressure", index);
                    });
                if (spawn.anchorId.empty() ||
                    !pressureAnchorIds.insert(spawn.anchorId).second ||
                    anchor == nullptr ||
                    anchor->kind != RaidMapAnchorKind::PressureSpawn ||
                    source == raidMap->highRisk.pressureSpawns.end() ||
                    spawn.position.x != anchor->bounds.position.x ||
                    spawn.position.y != anchor->bounds.position.y ||
                    spawn.size.x != anchor->bounds.size.x ||
                    spawn.size.y != anchor->bounds.size.y ||
                    spawn.maximumHealth != source->maximumHealth)
                {
                    return {false,
                            "pending Raid high-risk pressure source is invalid"};
                }
            }
        }
        if (interiorRules)
        {
            const auto validRectInSpace = [](ContentRect rect,
                                             Vec2 worldSize) noexcept
            {
                return std::isfinite(rect.position.x) &&
                    std::isfinite(rect.position.y) &&
                    std::isfinite(rect.size.x) &&
                    std::isfinite(rect.size.y) && rect.size.x > 0.0F &&
                    rect.size.y > 0.0F && rect.position.x >= 0.0F &&
                    rect.position.y >= 0.0F &&
                    rect.position.x + rect.size.x <= worldSize.x &&
                    rect.position.y + rect.size.y <= worldSize.y;
            };
            for (std::size_t index{}; index < raid.interiors.size(); ++index)
            {
                const RaidInteriorSnapshot &snapshot = raid.interiors[index];
                const RaidInteriorDefinition &definition =
                    raidMap->interiors[index];
                const bool blockersMatch =
                    snapshot.ballisticBlockers.size() ==
                        definition.ballisticBlockers.size() &&
                    std::equal(
                        snapshot.ballisticBlockers.begin(),
                        snapshot.ballisticBlockers.end(),
                        definition.ballisticBlockers.begin(),
                        [](ContentRect bounds,
                           const BallisticBlockerDefinition &blocker)
                        { return bounds == blocker.bounds; });
                const RaidAnchorPlacementSnapshot *districtPortal =
                    districtLayoutRules
                        ? findRaidAnchorPlacement(
                              raid.spatialLayout,
                              raidIndexedAnchorId("interior", index))
                        : nullptr;
                if (hospitalDepotRaid)
                {
                    const auto landmark = std::find_if(raid.spatialLayout.landmarks.begin(),
                        raid.spatialLayout.landmarks.end(), [&](const RaidLandmarkPlacementSnapshot &entry)
                        { return entry.definitionId == definition.landmarkDefinitionId; });
                    if (!districtPortal || landmark == raid.spatialLayout.landmarks.end() || landmark->roadSockets.empty())
                        return {false, "pending Raid hospital landmark entrance is missing"};
                    const auto &entrance = districtPortal->bounds;
                    const Vec2 center{entrance.position.x + entrance.size.x * 0.5F,
                                      entrance.position.y + entrance.size.y * 0.5F};
                    const auto returnPoint = raidExteriorReturnPoint(*raidMap, entrance);
                    if (center.x != landmark->roadSockets.front().x || center.y != landmark->roadSockets.front().y ||
                        snapshot.exteriorReturn.x != returnPoint.x || snapshot.exteriorReturn.y != returnPoint.y)
                        return {false, "pending Raid hospital entrance is bound to the wrong landmark"};
                }
                const bool portalMatches = districtLayoutRules
                    ? districtPortal != nullptr &&
                          districtPortal->bounds == snapshot.exteriorEntrance &&
                          std::isfinite(snapshot.exteriorReturn.x) &&
                          std::isfinite(snapshot.exteriorReturn.y) &&
                          snapshot.exteriorReturn.x >= 0.0F &&
                          snapshot.exteriorReturn.y >= 0.0F &&
                          snapshot.exteriorReturn.x <= raidMap->worldSize.x &&
                          snapshot.exteriorReturn.y <= raidMap->worldSize.y
                    : specialLocationRules
                    ? std::any_of(
                          definition.exteriorPlacements.begin(),
                          definition.exteriorPlacements.end(),
                          [&](const RaidExteriorPlacementDefinition &placement)
                          {
                              return placement.entrance ==
                                      snapshot.exteriorEntrance &&
                                  placement.returnPoint.x ==
                                      snapshot.exteriorReturn.x &&
                                  placement.returnPoint.y ==
                                      snapshot.exteriorReturn.y;
                          })
                    : snapshot.exteriorEntrance ==
                              definition.exteriorEntrance &&
                          snapshot.exteriorReturn.x ==
                              definition.exteriorReturn.x &&
                          snapshot.exteriorReturn.y ==
                              definition.exteriorReturn.y;
                if (snapshot.id != definition.id ||
                    snapshot.displayName != definition.displayName ||
                    (buildingIntelligenceRules &&
                     snapshot.layoutKnown !=
                         profile.raidInteriorIntelligence.knows(snapshot.id)) ||
                    (!buildingIntelligenceRules && snapshot.layoutKnown) ||
                    snapshot.worldSize.x != definition.worldSize.x ||
                    snapshot.worldSize.y != definition.worldSize.y ||
                    !portalMatches ||
                    snapshot.interiorSpawn.x != definition.interiorSpawn.x ||
                    snapshot.interiorSpawn.y != definition.interiorSpawn.y ||
                    snapshot.interiorExit != definition.interiorExit ||
                    !std::isfinite(snapshot.worldSize.x) ||
                    !std::isfinite(snapshot.worldSize.y) ||
                    snapshot.worldSize.x <= 0.0F ||
                    snapshot.worldSize.y <= 0.0F ||
                    !validRectInSpace(
                        snapshot.interiorExit, snapshot.worldSize) ||
                    !blockersMatch ||
                    std::any_of(
                        snapshot.ballisticBlockers.begin(),
                        snapshot.ballisticBlockers.end(),
                        [&](ContentRect blocker)
                        { return !validRectInSpace(blocker, snapshot.worldSize); }))
                {
                    return {false, "pending Raid interior snapshot is invalid"};
                }
            }
        }
        if (travelRules)
        {
            const BaseResourceBundle &startingPool =
                raid.travel.startingBaseResources.pool;
            const BaseResourceBundle &startingShortfall =
                raid.travel.startingBaseResources.lastShortfall;
            const std::uint64_t startingCompletedDays =
                projectWorldClock(
                    raid.travel.startingWorldClock).completedDays;
            const bool outboundWouldOverflow =
                raid.travel.startingWorldClock.elapsedWorldMinutes >
                    std::numeric_limits<std::uint64_t>::max() -
                        raid.travel.outboundMinutes;
            bool startingConstructionValid =
                raid.travel.startingBaseConstruction.materialUnits <=
                    content.maximumBaseConstructionMaterials() &&
                raid.travel.startingBedCapacity <= kMaximumBedCapacity &&
                raid.travel.startingInjuredResidents <=
                    profile.basePopulation.ordinaryResidents;
            for (const auto &[definitionId, placement] :
                 raid.travel.startingBaseConstruction.facilities)
            {
                try
                {
                    static_cast<void>(content.baseFacility(definitionId));
                }
                catch (...)
                {
                    startingConstructionValid = false;
                }
                startingConstructionValid = startingConstructionValid &&
                    (placement ==
                         BaseConstructionState::FacilityPlacement::Installed ||
                     placement ==
                         BaseConstructionState::FacilityPlacement::Reserve);
                const auto reserveStarted = raid.travel
                    .startingBaseConstruction
                    .facilityReserveStartedWorldMinutes.find(definitionId);
                startingConstructionValid = startingConstructionValid &&
                    ((placement ==
                          BaseConstructionState::FacilityPlacement::Reserve) ==
                     (reserveStarted != raid.travel.startingBaseConstruction
                         .facilityReserveStartedWorldMinutes.end())) &&
                    (reserveStarted == raid.travel.startingBaseConstruction
                         .facilityReserveStartedWorldMinutes.end() ||
                     reserveStarted->second <= raid.travel.startingWorldClock
                         .elapsedWorldMinutes);
            }
            for (const auto &[definitionId, reserveStarted] : raid.travel
                     .startingBaseConstruction
                     .facilityReserveStartedWorldMinutes)
            {
                static_cast<void>(reserveStarted);
                startingConstructionValid = startingConstructionValid &&
                    raid.travel.startingBaseConstruction.facilities.contains(
                        definitionId);
            }
            const auto startingOwnsFacility = [&](std::string_view value)
            {
                return raid.travel.startingBaseConstruction.facilities.contains(
                    BaseFacilityDefinitionId{std::string{value}});
            };
            startingConstructionValid = startingConstructionValid &&
                startingOwnsFacility("base_facility.warehouse") &&
                (raid.travel.startingBaseConstruction.dormitoryLevel > 0U) ==
                    startingOwnsFacility("base_facility.dormitory") &&
                (raid.travel.startingBaseConstruction.kitchenWaterLevel > 0U) ==
                    startingOwnsFacility("base_facility.kitchen_water") &&
                (raid.travel.startingBaseConstruction.workshopLevel > 0U) ==
                    startingOwnsFacility("base_facility.workshop") &&
                (raid.travel.startingBaseConstruction.medicalLevel > 0U) ==
                    startingOwnsFacility("base_facility.medical");
            startingConstructionValid = startingConstructionValid &&
                publishedBaseFacilityLevel(
                    raid.travel.startingBaseConstruction,
                    BaseFacilityUpgradeTarget::Dormitory,
                    content) &&
                publishedBaseFacilityLevel(
                    raid.travel.startingBaseConstruction,
                    BaseFacilityUpgradeTarget::KitchenWater,
                    content) &&
                publishedBaseFacilityLevel(
                    raid.travel.startingBaseConstruction,
                    BaseFacilityUpgradeTarget::Workshop,
                    content) &&
                publishedBaseFacilityLevel(
                    raid.travel.startingBaseConstruction,
                    BaseFacilityUpgradeTarget::Medical,
                    content);
            if (raid.travel.startingBaseConstruction.activeProject
                    .has_value())
            {
                const ActiveBaseConstructionProject &active =
                    *raid.travel.startingBaseConstruction.activeProject;
                try
                {
                    const BaseConstructionProjectDefinition &definition =
                        content.baseConstructionProject(active.definitionId);
                    const std::uint32_t maximum =
                        content.maximumBaseConstructionMaterials();
                    std::uint64_t projectProgressWorldMinute =
                        raid.travel.startingWorldClock.elapsedWorldMinutes;
                    const BaseFacilityDefinitionId facilityId =
                        baseFacilityDefinitionId(definition.target);
                    const auto reserveStarted = raid.travel
                        .startingBaseConstruction
                        .facilityReserveStartedWorldMinutes.find(facilityId);
                    if (reserveStarted != raid.travel.startingBaseConstruction
                            .facilityReserveStartedWorldMinutes.end())
                    {
                        projectProgressWorldMinute = reserveStarted->second;
                    }
                    startingConstructionValid = startingConstructionValid &&
                        baseFacilityLevel(
                            raid.travel.startingBaseConstruction,
                            definition.target) == definition.requiredLevel &&
                        active.lockedMaterialUnits == definition.materialCost &&
                        active.committedWorkers == definition.workerCount &&
                        active.committedWorkers <=
                            profile.basePopulation.ordinaryResidents -
                                raid.travel.startingInjuredResidents &&
                        active.startedWorldMinute <
                            active.completionWorldMinute &&
                        active.completionWorldMinute -
                                active.startedWorldMinute ==
                            definition.durationMinutes &&
                        active.completionWorldMinute >
                            projectProgressWorldMinute &&
                        active.lockedMaterialUnits <= maximum &&
                        raid.travel.startingBaseConstruction.materialUnits <=
                            maximum - active.lockedMaterialUnits;
                }
                catch (...)
                {
                    startingConstructionValid = false;
                }
            }
            ProfileState startingWorkforceProfile = profile;
            startingWorkforceProfile.baseConstruction =
                raid.travel.startingBaseConstruction;
            startingWorkforceProfile.baseWorkforce =
                raid.travel.startingBaseWorkforce;
            startingWorkforceProfile.basePopulation.injuredResidents =
                raid.travel.startingInjuredResidents;
            startingWorkforceProfile.basePopulation.injuredByProfession =
                raid.travel.startingInjuredByProfession;
            std::uint64_t startingInjuredProfessionTotal{};
            bool startingInjuredProfessionsValid = true;
            for (std::size_t index = 0;
                 index < kBaseResidentProfessionCount;
                 ++index)
            {
                startingInjuredProfessionTotal +=
                    raid.travel.startingInjuredByProfession[index];
                startingInjuredProfessionsValid =
                    startingInjuredProfessionsValid &&
                    raid.travel.startingInjuredByProfession[index] <=
                        profile.basePopulation.professionResidents[index];
            }
            const BaseWorkforceProjection startingWorkforce =
                projectBaseWorkforce(startingWorkforceProfile);
            const bool startingWorkforceValid =
                startingInjuredProfessionsValid &&
                startingInjuredProfessionTotal ==
                    raid.travel.startingInjuredResidents &&
                startingWorkforce.assignedResidents <=
                    startingWorkforce.healthyResidents &&
                (!raid.travel.startingBaseWorkforce.workshopWorker.has_value() ||
                 baseFacilityAcceptsProfession(
                     BaseFacilityStaffingKind::Workshop,
                     *raid.travel.startingBaseWorkforce.workshopWorker)) &&
                (!raid.travel.startingBaseWorkforce.medicalWorker.has_value() ||
                 baseFacilityAcceptsProfession(
                     BaseFacilityStaffingKind::Medical,
                     *raid.travel.startingBaseWorkforce.medicalWorker));
            bool startingResidentMedicalValid = true;
            if (raid.travel.startingResidentMedical.activeTreatment.has_value())
            {
                const ActiveResidentTreatment &treatment =
                    *raid.travel.startingResidentMedical.activeTreatment;
                const ResidentMedicalDefinition &definition =
                    content.residentMedical();
                const auto reserve = raid.travel.startingBaseConstruction.facilityReserveStartedWorldMinutes.find(
                    BaseFacilityDefinitionId{"base_facility.medical"});
                const auto treatmentMinute = (treatment.usesMedicalReserve || treatment.emergencyPowerBonusMinutes) &&
                    reserve != raid.travel.startingBaseConstruction.facilityReserveStartedWorldMinutes.end()
                    ? reserve->second : raid.travel.startingWorldClock.elapsedWorldMinutes;
                startingResidentMedicalValid =
                    treatment.jobId > 0U &&
                    treatment.jobId < profile.nextBaseServiceJobId &&
                    treatment.startedWorldMinute <
                        treatment.completionWorldMinute &&
                    treatment.startedWorldMinute <=
                        raid.travel.startingWorldClock.elapsedWorldMinutes &&
                    validPowerJobBonus(treatment.emergencyPowerBonusMinutes, treatment.startedWorldMinute,
                                      treatment.completionWorldMinute, treatmentMinute) &&
                    treatment.completionWorldMinute - treatment.emergencyPowerBonusMinutes > treatmentMinute &&
                    treatment.completionWorldMinute -
                            treatment.startedWorldMinute ==
                        applyBaseFacilityTaskDuration(
                            definition.durationMinutes,
                            BaseFacilityStaffingKind::Medical,
                            treatment.workerProfession,
                            raid.travel.startingBaseConstruction.medicalLevel,
                            content.baseWorkforce()) &&
                    validResidentTreatmentCost(treatment, content) &&
                    raid.travel.startingInjuredResidents > 0U;
            }
            const auto &startingPower = raid.travel.startingEmergencyPower;
            const auto &startingTreatment = raid.travel.startingResidentMedical.activeTreatment;
            const auto &currentOrder = profile.baseManufacturing.activeOrder;
            const auto startingMinute = raid.travel.startingWorldClock.elapsedWorldMinutes;
            const auto startingWorkshop = currentOrder && !currentOrder->outputReady &&
                currentOrder->recipeDefinitionId != kArmorRepairResearchId
                ? std::optional{currentOrder->jobId} : std::nullopt;
            if ((startingPower && !validEmergencyPower(*startingPower, raid.travel.startingBaseConstruction,
                    startingMinute, startingWorkshop,
                    startingTreatment ? std::optional{startingTreatment->jobId} : std::nullopt)) ||
                (raid.travel.startingManufacturingPowerBonusMinutes &&
                 (!currentOrder || raid.travel.startingManufacturingPowerBonusMinutes > currentOrder->emergencyPowerBonusMinutes ||
                  !validPowerJobBonus(raid.travel.startingManufacturingPowerBonusMinutes, currentOrder->startedWorldMinute,
                                      currentOrder->completionWorldMinute, startingMinute))))
                return {false, "pending Raid starting emergency power is invalid"};
            bool regionalTravelValid = true;
            if (raid.rulesVersion == "regional-route-network-17" ||
                raid.rulesVersion == "regional-outpost-restoration-18" ||
                raid.rulesVersion == "regional-base-site-clearance-19" ||
                raid.rulesVersion == "regional-base-perimeter-sweep-20" ||
                playableOutdoorRules)
            {
                ProfileState startingRouteProfile = profile;
                startingRouteProfile.regionalOperations =
                    raid.travel.startingRegionalOperations;
                const RegionalRoutePlan route = queryRegionalRoute(
                    startingRouteProfile, content, raid.mapDefinitionId);
                regionalTravelValid =
                    route.reachable &&
                    route.routeIds == raid.travel.routeIds &&
                    route.travelMinutes == raid.travel.outboundMinutes &&
                    route.travelMinutes == raid.travel.returnMinutes &&
                    route.travelMinutes <=
                        std::numeric_limits<std::uint32_t>::max() / 2U &&
                    route.travelMinutes * 2U ==
                        raid.travel.failureRegroupMinutes &&
                    raid.travel.startingRegionalOperations ==
                        profile.regionalOperations;
            }
            else
            {
                regionalTravelValid = raid.travel.routeIds.empty();
            }
            const BaseSiegeState &startingSiege =
                raid.travel.startingBaseSiege;
            const bool startingSiegeValid =
                startingSiege.raidThreatUnits <=
                    kBaseSiegeThreatThreshold &&
                startingSiege.populationThreatUnits <=
                    kBaseSiegeThreatThreshold &&
                startingSiege.siteThreatUnits <=
                    kBaseSiegeThreatThreshold &&
                static_cast<std::uint64_t>(
                    startingSiege.raidThreatUnits) +
                        startingSiege.populationThreatUnits +
                        startingSiege.siteThreatUnits <=
                    kBaseSiegeThreatThreshold &&
                startingSiege.resolvedDayCount <= startingCompletedDays &&
                !startingSiege.warningActive &&
                startingSiege.warningRemainingSeconds == 0U;
            if (!startingSiegeValid)
            {
                return {false,
                        "pending Raid starting Base siege snapshot is invalid"};
            }
            if (!regionalTravelValid)
            {
                return {false,
                        "pending Raid regional travel snapshot is invalid"};
            }
            if (raid.travel.outboundMinutes == 0U ||
                raid.travel.returnMinutes == 0U ||
                raid.travel.failureRegroupMinutes <
                    raid.travel.returnMinutes ||
                outboundWouldOverflow ||
                profile.worldClock.elapsedWorldMinutes <
                    raid.travel.startingWorldClock.elapsedWorldMinutes +
                        raid.travel.outboundMinutes ||
                startingPool.food > kMaximumBaseResource ||
                startingPool.hygiene > kMaximumBaseResource ||
                startingPool.morale > kMaximumBaseResource ||
                startingPool.security > kMaximumBaseResource ||
                startingShortfall.food > kMaximumBaseResource ||
                startingShortfall.hygiene > kMaximumBaseResource ||
                startingShortfall.morale > kMaximumBaseResource ||
                startingShortfall.security > kMaximumBaseResource ||
                raid.travel.startingBaseResources
                        .resolvedDemandCycleCount > startingCompletedDays ||
                !validBasePriorityState(
                    raid.travel.startingBasePriority,
                    raid.travel.startingWorldClock.elapsedWorldMinutes,
                    content) ||
                !validBaseMoraleSnapshot(
                    raid.travel.startingBaseMorale,
                    raid.travel.startingBaseCommunityEvent,
                    profile.profileId,
                    raid.travel.startingWorldClock,
                    content) ||
                 !startingConstructionValid || !startingWorkforceValid ||
                !startingResidentMedicalValid ||
                !validIntelligenceArchive(
                    raid.travel.startingRaidIntelligence))
            {
                return {false, "pending Raid travel snapshot is invalid"};
            }
        }
        std::set<AssetInstanceId> snapshotLoot;
        std::set<std::uint32_t> snapshotSlots;
        bool foundNightVisionSlot{};
        bool foundHospitalPharmacySlot{};
        bool foundHospitalSplintSlot{};
        bool foundDepotMaterial{};
        const auto isHospitalLungeSlot = [](const RaidEnemySnapshot &enemy)
        {
            return enemy.spaceId == kHospitalFloorplanSpaceId &&
                enemy.position.x == kHospitalLowLungeSpawnPosition.x &&
                enemy.position.y == kHospitalLowLungeSpawnPosition.y;
        };
        const bool hospitalFractureEncounter =
            raid.mapDefinitionId == kHospitalFloorplanMapId && regionalMissionCount == 0U &&
            supportsRaidFractureContent(content.contentVersion()) &&
            std::any_of(raid.enemies.begin(), raid.enemies.end(), [&](const auto &enemy) {
                return isHospitalLungeSlot(enemy) && isLowLungeEnemyVariant(enemy.variant);
            });
        bool foundSealedCrateLoot{};
        bool foundFuelLoot{};
        std::optional<std::uint32_t> firstSelectedFreightKeySlot;
        std::optional<std::uint32_t> firstSelectedBlueprintResourceSlot;
        std::optional<std::uint32_t> blueprintSlot;
        const bool blueprintRaid = armorReadinessContent &&
            raid.mapDefinitionId == kArmorRepairBlueprintMapId &&
            !resourceEcologyRules && regionalMissionCount == 0U;
        std::optional<std::uint32_t> firstTradeResourceSlot;
        std::optional<std::uint32_t> tradeDocumentSlot;
        if (raid.fieldIntelligenceTrade)
        {
            const auto &trade = *raid.fieldIntelligenceTrade;
            if (trade.hasBarteredOffer() && !supportsFieldBarterContent(content.contentVersion()))
                return {false, "field barter is unavailable in this content"};
            if (!supportsFieldIntelligenceTradeContent(content.contentVersion()) ||
                raid.mapDefinitionId != kFieldIntelligenceSourceMapId ||
                resourceEcologyRules || regionalMissionCount != 0U ||
                (trade.extraCategory != RaidIntelligenceCategory::Resource &&
                 trade.extraCategory != RaidIntelligenceCategory::Enemy) ||
                std::none_of(raidMap->fieldIntelligenceTradePositions.begin(),
                    raidMap->fieldIntelligenceTradePositions.end(), [&](Vec2 point) {
                        return point.x == trade.position.x && point.y == trade.position.y;
                    }))
                return {false, "pending Raid field intelligence trade is outside its ordinary Riverside activity"};

            const auto &target = content.map(kFieldIntelligenceTargetMapId);
            const auto transport = RaidIntelligenceCategory::Transport;
            const std::uint32_t spent =
                (trade.transportPurchased ? raidMap->operationBriefing.price(transport) : 0U) +
                (trade.extraPurchased ? raidMap->operationBriefing.price(trade.extraCategory) : 0U) +
                (trade.frontierTransportPurchased ? target.operationBriefing.price(transport) : 0U);
            const std::uint32_t proceeds = trade.fileSold ? kFieldIntelligenceSalePrice : 0U;
            if (spent > proceeds || trade.balance != proceeds - spent ||
                (trade.transportPurchased && !raid.intelligence.has(transport)) ||
                (trade.extraPurchased && !raid.intelligence.has(trade.extraCategory)) ||
                trade.balance > std::numeric_limits<std::uint32_t>::max() - profile.currency ||
                (trade.frontierTransportPurchased &&
                 profile.raidIntelligence.count(kFieldIntelligenceTargetMapId, transport) ==
                        kRaidIntelligenceArchiveLimit))
                return {false, "pending Raid field intelligence trade balance or entitlement is invalid"};
        }
        if ((raid.freightKeyLootSlotId &&
             (raid.mapDefinitionId != kFreightKeySourceMapId || resourceEcologyRules || regionalMissionCount != 0U)) ||
            (raid.sealedFreightCrate &&
             (raid.mapDefinitionId != kFreightCrateMapId || regionalMissionCount != 0U)))
            return {false, "pending Raid freight snapshot is outside ordinary activity"};
        if (raid.fuelExtractionLootAssetId &&
            (!supportsFuelExtractionContent(content.contentVersion()) ||
             raid.mapDefinitionId != kFreightCrateMapId || regionalMissionCount != 0U ||
             !raid.sealedFreightCrate))
            return {false, "pending Raid fuel extraction is outside ordinary Frontier activity"};
        for (std::size_t lootIndex{};
             lootIndex < raid.loot.size(); ++lootIndex)
        {
            const RaidLootSnapshot &loot = raid.loot[lootIndex];
            const AssetRecord *asset = profile.assets.find(loot.assetId);
            const std::size_t regularSlotCount = resourceEcologyRules
                ? expectedResourceLootCount
                : raidMap->raidLootSlots.size();
            const std::size_t advancedSlotCount =
                raidMap->highRisk.advancedLootSlots.size();
            bool validSlot{};
            bool validPosition{};
            bool nightVisionSlot{};
            bool hospitalFloorplanSlot{};
            bool hospitalPharmacySlot{};
            bool hospitalSplintSlot{};
            bool freightKeySlot{};
            bool sealedFreightSlot{};
            bool fuelSlot{};
            const RaidSelfRecoveryRootSnapshot *recoveryRoot{};
            if (raid.selfRecovery.has_value())
            {
                const auto found = std::find_if(
                    raid.selfRecovery->roots.begin(),
                    raid.selfRecovery->roots.end(),
                    [&](const RaidSelfRecoveryRootSnapshot &root)
                    { return root.assetId == loot.assetId; });
                if (found != raid.selfRecovery->roots.end())
                {
                    recoveryRoot = &*found;
                }
            }
            if (recoveryRoot != nullptr)
            {
                validSlot = loot.slotIndex == recoveryRoot->lootSlotIndex;
                validPosition = loot.position.x == recoveryRoot->position.x &&
                    loot.position.y == recoveryRoot->position.y &&
                    !loot.requiresHighRisk &&
                    loot.spaceId == outdoorRaidSpaceId();
            }
            else if (loot.spaceId == outdoorRaidSpaceId())
            {
                validSlot = loot.requiresHighRisk
                    ? loot.slotIndex >= regularSlotCount &&
                          loot.slotIndex < regularSlotCount + advancedSlotCount
                    : loot.slotIndex < regularSlotCount;
                if (validSlot)
                {
                    if (raid.fieldIntelligenceTrade && !loot.requiresHighRisk &&
                        raidMap->raidLootSlots[loot.slotIndex].route == "resource" &&
                        (!firstTradeResourceSlot || loot.slotIndex < *firstTradeResourceSlot))
                        firstTradeResourceSlot = loot.slotIndex;
                    if (blueprintRaid && !loot.requiresHighRisk &&
                        raidMap->raidLootSlots[loot.slotIndex].route == "resource" &&
                        (!firstSelectedBlueprintResourceSlot ||
                         loot.slotIndex < *firstSelectedBlueprintResourceSlot))
                    {
                        firstSelectedBlueprintResourceSlot = loot.slotIndex;
                    }
                    if (raid.freightKeyLootSlotId && !loot.requiresHighRisk)
                    {
                        const auto &slot = raidMap->raidLootSlots[loot.slotIndex];
                        if (slot.route == "central")
                        {
                            if (!firstSelectedFreightKeySlot || loot.slotIndex < *firstSelectedFreightKeySlot)
                                firstSelectedFreightKeySlot = loot.slotIndex;
                            freightKeySlot = slot.id == *raid.freightKeyLootSlotId;
                        }
                    }
                    const RaidAnchorPlacementSnapshot *anchor =
                        districtLayoutRules && !resourceEcologyRules
                            ? findRaidAnchorPlacement(
                                  raid.spatialLayout,
                                  raidIndexedAnchorId("loot", lootIndex))
                            : nullptr;
                    if (districtLayoutRules)
                    {
                        if (loot.requiresHighRisk)
                        {
                            const std::size_t ordinal = loot.slotIndex -
                                regularSlotCount;
                            if (highRiskCrisisRules &&
                                raid.highRiskCrisis.has_value())
                            {
                                const auto point = std::find_if(
                                    raid.spatialLayout.resourcePoints.begin(),
                                    raid.spatialLayout.resourcePoints.end(),
                                    [&](const RaidResourcePointSnapshot &value)
                                    {
                                        return value.instanceId ==
                                            raid.highRiskCrisis
                                                ->resourcePointInstanceId;
                                    });
                                if (point !=
                                    raid.spatialLayout.resourcePoints.end())
                                {
                                    validPosition =
                                        loot.resourcePointInstanceId ==
                                            point->instanceId &&
                                        loot.resourcePointSlotIndex ==
                                            point->capacity + ordinal &&
                                        loot.position.x ==
                                            point->bounds.position.x +
                                                point->bounds.size.x *
                                                    static_cast<float>(
                                                        ordinal + 1U) /
                                                    static_cast<float>(
                                                        advancedSlotCount +
                                                        1U) &&
                                        loot.position.y ==
                                            point->bounds.position.y +
                                                point->bounds.size.y * 0.5F;
                                }
                            }
                            else
                            {
                                const auto *resource =
                                    findRaidAnchorPlacement(
                                        raid.spatialLayout,
                                        kRaidAnchorAdvancedResource);
                                validPosition = resource != nullptr &&
                                    loot.position.x ==
                                        resource->bounds.position.x +
                                            resource->bounds.size.x *
                                                static_cast<float>(
                                                    ordinal + 1U) /
                                                static_cast<float>(
                                                    advancedSlotCount + 1U) &&
                                    loot.position.y ==
                                        resource->bounds.position.y +
                                            resource->bounds.size.y * 0.5F;
                            }
                        }
                        else if (!resourceEcologyRules)
                            validPosition = anchor != nullptr &&
                                anchor->kind == RaidMapAnchorKind::Loot &&
                                loot.position.x ==
                                    anchor->bounds.position.x +
                                        anchor->bounds.size.x * 0.5F &&
                                loot.position.y ==
                                    anchor->bounds.position.y +
                                        anchor->bounds.size.y * 0.5F;
                        else
                        {
                            const auto point = std::find_if(
                                raid.spatialLayout.resourcePoints.begin(),
                                raid.spatialLayout.resourcePoints.end(),
                                [&](const RaidResourcePointSnapshot &value)
                                {
                                    return value.instanceId ==
                                        loot.resourcePointInstanceId;
                                });
                            if (point != raid.spatialLayout.resourcePoints.end() &&
                                loot.resourcePointSlotIndex < point->capacity)
                            {
                                const Vec2 expected =
                                    raidResourcePointLootPosition(
                                        *point,
                                        loot.resourcePointSlotIndex);
                                std::size_t pointBase{};
                                for (const RaidResourcePointSnapshot &value :
                                     raid.spatialLayout.resourcePoints)
                                {
                                    if (value.instanceId == point->instanceId)
                                        break;
                                    pointBase += value.capacity;
                                }
                                validSlot = loot.slotIndex == pointBase +
                                    loot.resourcePointSlotIndex;
                                validPosition = loot.position.x == expected.x &&
                                    loot.position.y == expected.y;
                            }
                        }
                    }
                    else
                    {
                        const Vec2 expected = loot.requiresHighRisk
                            ? raidMap->highRisk.advancedLootSlots[
                                  loot.slotIndex - regularSlotCount].position
                            : raidMap->raidLootSlots[loot.slotIndex].position;
                        validPosition = loot.position.x == expected.x &&
                            loot.position.y == expected.y;
                    }
                }
            }
            else if (!loot.requiresHighRisk)
            {
                std::size_t firstInteriorSlot =
                    regularSlotCount + advancedSlotCount;
                for (const RaidInteriorDefinition &interior :
                     raidMap->interiors)
                {
                    const std::size_t end =
                        firstInteriorSlot + interior.lootSlots.size();
                    if (loot.spaceId == interior.id)
                    {
                        if (interior.id == kHospitalDepotSpaceId)
                        {
                            const auto &materials = content.lootTable(interior.lootTableId).snapshotEntries(raid.firstBatchItemSources);
                            const bool matchesRoll = std::any_of(materials.begin(), materials.end(),
                                [&](const LootContentEntry &entry) {
                                    return loot.definitionId == entry.itemDefinitionId &&
                                        loot.quantity >= entry.minimumQuantity && loot.quantity <= entry.maximumQuantity;
                                });
                            if (!hospitalDepotRaid || foundDepotMaterial || loot.sceneContainerAssetId || !matchesRoll)
                                return {false, "pending Raid depot material is invalid"};
                            foundDepotMaterial = true;
                        }
                        validSlot = loot.slotIndex >= firstInteriorSlot &&
                            loot.slotIndex < end;
                        if (validSlot)
                        {
                            const auto &slot = interior.lootSlots[loot.slotIndex - firstInteriorSlot];
                            const Vec2 expected = slot.position;
                            validPosition = loot.position.x == expected.x &&
                                loot.position.y == expected.y;
                            nightVisionSlot = isHospitalNightVisionLootSlot(raid.mapDefinitionId, interior.id, slot.id);
                            hospitalFloorplanSlot = isHospitalFloorplanLootSlot(raid.mapDefinitionId, interior.id, slot.id);
                            hospitalPharmacySlot = isHospitalPharmacyLootSlot(raid.mapDefinitionId, interior.id, slot.id);
                            hospitalSplintSlot = isHospitalFractureLootSlot(raid.mapDefinitionId, interior.id, slot.id);
                            sealedFreightSlot = raid.sealedFreightCrate && interior.id == kFreightCrateSpaceId &&
                                slot.id == kFreightCrateSlotId;
                            fuelSlot = raid.fuelExtractionLootAssetId && interior.id == kFreightCrateSpaceId &&
                                slot.id == kRaidFuelLootSlotId;
                        }
                        break;
                    }
                    firstInteriorSlot = end;
                }
            }
            if (loot.sceneContainerAssetId != 0U)
            {
                const auto *root = profile.assets.find(loot.sceneContainerAssetId);
                const auto *scene = root ? std::get_if<RaidSceneContainerAssetLocation>(&root->location) : nullptr;
                if (!scene || scene->spaceId != loot.spaceId || loot.requiresHighRisk ||
                    (!loot.collected && raidSceneContainerRoot(profile, loot.assetId) != loot.sceneContainerAssetId))
                    return {false, "Raid scene Loot frozen origin is invalid"};
            }
            if (loot.assetId == 0 || loot.definitionId.value().empty() ||
                loot.quantity == 0 ||
                !snapshotLoot.insert(loot.assetId).second ||
                !snapshotSlots.insert(loot.slotIndex).second || !validSlot ||
                !validPosition ||
                !std::isfinite(loot.position.x) ||
                !std::isfinite(loot.position.y) ||
                (!loot.collected && asset == nullptr) ||
                (asset != nullptr &&
                 !groundAssetIds.contains(loot.assetId) &&
                 !assetIsCarried(profile, loot.assetId) &&
                 !raidSceneContainerRoot(profile, loot.assetId) &&
                 !(loot.collected && raidDroppedBackpackRoot(profile, loot.assetId))) ||
                (asset != nullptr &&
                 asset->definitionId != loot.definitionId))
            {
                return {false, "pending Raid Loot ownership is invalid"};
            }
            bool fixedResourceOptic = false;
            if (highRiskCrisisRules && loot.requiresHighRisk &&
                raid.highRiskCrisis.has_value())
            {
                if (raid.highRiskCrisis->roadBlockade && loot.slotIndex == regularSlotCount)
                {
                    if (loot.definitionId != kBlockadeSalvageItemId || loot.quantity != 1U)
                        return {false, "pending Raid road blockade salvage is invalid"};
                }
                else
                {
                    const LootTableDefinition &table = content.lootTable(
                        raid.highRiskCrisis->advancedLootTableId);
                    const auto &entries = table.snapshotEntries(raid.firstBatchItemSources);
                    const auto entry = std::find_if(
                        entries.begin(), entries.end(),
                        [&](const LootContentEntry &value)
                        { return value.itemDefinitionId == loot.definitionId; });
                    if (entry == entries.end() ||
                        loot.quantity < entry->minimumQuantity ||
                        loot.quantity > entry->maximumQuantity)
                    {
                        return {false,
                                "pending Raid high-risk Loot table result is invalid"};
                    }
                }
            }
            else if (resourceEcologyRules &&
                loot.spaceId == outdoorRaidSpaceId() &&
                !loot.requiresHighRisk && recoveryRoot == nullptr)
            {
                const auto point = std::find_if(
                    raid.spatialLayout.resourcePoints.begin(),
                    raid.spatialLayout.resourcePoints.end(),
                    [&](const RaidResourcePointSnapshot &value)
                    {
                        return value.instanceId ==
                            loot.resourcePointInstanceId;
                    });
                if (point == raid.spatialLayout.resourcePoints.end())
                    return {false, "pending Raid Loot resource point is invalid"};
                fixedResourceOptic = loot.definitionId == fixedRaidOpticId(raid.firstBatchItemSources) &&
                    loot.quantity == 1U && hasFixedRaidResourceOptic(
                        content, raid, *point, loot.resourcePointSlotIndex);
                if (!fixedResourceOptic)
                {
                    const LootTableDefinition &table = content.lootTable(
                        point->lootTableId);
                    const auto &entries = table.snapshotEntries(raid.firstBatchItemSources);
                    const auto entry = std::find_if(
                        entries.begin(), entries.end(),
                        [&](const LootContentEntry &value)
                        { return value.itemDefinitionId == loot.definitionId; });
                    if (entry == entries.end() ||
                        loot.quantity < entry->minimumQuantity ||
                        loot.quantity > entry->maximumQuantity)
                        return {false, "pending Raid Loot table result is invalid"};
                }
            }
            else if (!loot.resourcePointInstanceId.empty() ||
                     loot.resourcePointSlotIndex != 0U)
            {
                return {false, "legacy Raid Loot has resource point metadata"};
            }
            if (loot.definitionId == kThrownIlluminationItemId && recoveryRoot == nullptr)
                return {false, "pending Raid field flare is outside its self-recovery source"};
            if (loot.definitionId == kFieldIntelligenceDocumentId && recoveryRoot == nullptr)
            {
                if (!raid.fieldIntelligenceTrade || tradeDocumentSlot || loot.quantity != 1U ||
                    loot.requiresHighRisk || loot.sceneContainerAssetId ||
                    loot.spaceId != outdoorRaidSpaceId())
                    return {false, "pending Raid raw intelligence document is outside its field source"};
                tradeDocumentSlot = loot.slotIndex;
            }
            if (loot.definitionId == kArmorRepairBlueprintId && recoveryRoot == nullptr)
            {
                if (!blueprintRaid || blueprintSlot || loot.quantity != 1U ||
                    loot.requiresHighRisk || loot.sceneContainerAssetId ||
                    loot.spaceId != outdoorRaidSpaceId())
                    return {false, "pending Raid armor repair blueprint is invalid"};
                blueprintSlot = loot.slotIndex;
            }
            if (loot.definitionId == fixedRaidOpticId(raid.firstBatchItemSources) &&
                !fixedResourceOptic && recoveryRoot == nullptr)
                return {false, "pending Raid optic is outside its fixed loot slot"};
            if (nightVisionSlot && raid.hospitalNightVisionLoot)
            {
                if (regionalMissionCount != 0U || loot.definitionId != kHospitalNightVisionId ||
                    loot.quantity != 1U || loot.requiresHighRisk || loot.sceneContainerAssetId)
                    return {false, "pending hospital night vision slot is invalid"};
                foundNightVisionSlot = true;
            }
            else if (loot.definitionId == kHospitalNightVisionId && recoveryRoot == nullptr)
                return {false, "pending Raid night vision is outside its fixed loot slot"};
            // Legacy Raid snapshots retain the original reception roll.
            if (loot.definitionId == kHospitalFloorplanItemId && recoveryRoot == nullptr &&
                (!hospitalFloorplanSlot || regionalMissionCount != 0U || loot.quantity != 1U ||
                 loot.requiresHighRisk || loot.sceneContainerAssetId ||
                 !supportsHospitalFloorplanRoutesContent(content.contentVersion())))
                return {false, "pending Raid hospital floor plan is outside its fixed loot slot"};
            if (hospitalPharmacySlot && raid.hospitalMedicalReserveEnabled)
            {
                if (loot.definitionId != kHospitalFirstAidStockId || loot.quantity != 1U ||
                    loot.requiresHighRisk || loot.sceneContainerAssetId)
                    return {false, "pending Raid hospital pharmacy slot is invalid"};
                foundHospitalPharmacySlot = true;
            }
            if (hospitalSplintSlot && hospitalFractureEncounter)
            {
                if (loot.definitionId != kRaidFieldSplintId || loot.quantity != 1U ||
                    loot.requiresHighRisk || loot.sceneContainerAssetId)
                    return {false, "pending Raid hospital splint slot is invalid"};
                foundHospitalSplintSlot = true;
            }
            else if (loot.definitionId == kRaidFieldSplintId && recoveryRoot == nullptr)
                return {false, "pending Raid field splint is outside its fixed hospital slot"};
            if (freightKeySlot)
            {
                if (loot.definitionId != kFreightCrateKeyId || loot.quantity != 1U || loot.sceneContainerAssetId)
                    return {false, "pending Raid freight key slot is invalid"};
            }
            else if (loot.definitionId == kFreightCrateKeyId && recoveryRoot == nullptr)
                return {false, "pending Raid freight key is outside its selected source"};
            if (sealedFreightSlot)
            {
                const auto &sealed = *raid.sealedFreightCrate;
                if (loot.definitionId != kFreightCrateSupplyId || loot.quantity != 1U ||
                    loot.sceneContainerAssetId != sealed.containerAssetId ||
                    (!sealed.unlocked && loot.collected))
                    return {false, "pending Raid sealed freight Loot is invalid"};
                foundSealedCrateLoot = true;
            }
            if (fuelSlot)
            {
                if (loot.assetId != *raid.fuelExtractionLootAssetId ||
                    loot.definitionId != kRaidFuelCanId || loot.quantity != 1U ||
                    loot.sceneContainerAssetId)
                    return {false, "pending Raid extraction fuel Loot is invalid"};
                foundFuelLoot = true;
            }
            else if (loot.definitionId == kRaidFuelCanId && recoveryRoot == nullptr)
                return {false, "pending Raid extraction fuel is outside its fixed loot slot"};
        }
        if (hospitalDepotRaid && !foundDepotMaterial)
            return {false, "pending Raid depot material is missing"};
        if (raid.hospitalNightVisionLoot && !foundNightVisionSlot)
            return {false, "pending hospital night vision slot is missing"};
        if (raid.hospitalMedicalReserveEnabled && !foundHospitalPharmacySlot)
            return {false, "pending Raid hospital pharmacy slot is missing"};
        if (hospitalFractureEncounter && !foundHospitalSplintSlot)
            return {false, "pending Raid hospital splint slot is missing"};
        if (raid.freightKeyLootSlotId && (!firstSelectedFreightKeySlot ||
            raidMap->raidLootSlots[*firstSelectedFreightKeySlot].id != *raid.freightKeyLootSlotId))
            return {false, "pending Raid freight key source is not its first selected central slot"};
        if (raid.sealedFreightCrate && !foundSealedCrateLoot)
            return {false, "pending Raid sealed freight Loot is missing"};
        if (raid.fuelExtractionLootAssetId && !foundFuelLoot)
            return {false, "pending Raid extraction fuel Loot is missing"};
        if (raid.fieldIntelligenceTrade &&
            (!tradeDocumentSlot || tradeDocumentSlot != firstTradeResourceSlot))
            return {false, "pending Raid raw intelligence document is outside its selected resource slot"};
        if (blueprintSlot && blueprintSlot != firstSelectedBlueprintResourceSlot)
            return {false, "pending Raid armor repair blueprint is outside its selected resource slot"};
        for (AssetInstanceId groundAssetId : groundAssetIds)
        {
            if (!snapshotLoot.contains(groundAssetId))
            {
                return {false, "Raid ground asset is absent from snapshot"};
            }
        }
        if (!std::isfinite(raid.playerSpawn.x) ||
            !std::isfinite(raid.playerSpawn.y) ||
            !std::isfinite(raid.extractionPoint.position.x) ||
            !std::isfinite(raid.extractionPoint.position.y) ||
            !std::isfinite(raid.extractionPoint.size.x) ||
            !std::isfinite(raid.extractionPoint.size.y) ||
            raid.extractionPoint.size.x <= 0.0F ||
            raid.extractionPoint.size.y <= 0.0F)
        {
            return {false, "pending Raid geometry is invalid"};
        }
        for (const RaidEnemySnapshot &enemy : raid.enemies)
        {
            if (isLowLungeEnemyVariant(enemy.variant))
            {
                if (!hospitalFractureEncounter || !isHospitalLungeSlot(enemy) ||
                    !validEnemyVariantVitals(*enemy.variant, enemy.maximumHealth, enemy.torsoArmor) ||
                    !enemy.encounterGroupInstanceId.empty() || !enemy.sourceEnemyId.empty())
                    return {false, "pending Raid low-lunge enemy is outside its fixed hospital slot"};
            }
            else if (!runnerEcologyRules && enemy.variant)
                return {false, "legacy Raid contains a versioned enemy variant"};
            if (enemy.torsoArmor && (!enemy.torsoArmor->valid() || enemy.torsoArmor->durability == 0))
                return {false, "invalid frozen enemy armor"};
            Vec2 spaceSize = raidMap->worldSize;
            if (enemy.spaceId != outdoorRaidSpaceId())
            {
                const auto interior = std::find_if(
                    raid.interiors.begin(), raid.interiors.end(),
                    [&](const RaidInteriorSnapshot &candidate)
                    { return candidate.id == enemy.spaceId; });
                if (interior == raid.interiors.end())
                {
                    return {false, "pending Raid enemy space is invalid"};
                }
                spaceSize = interior->worldSize;
            }
            if (!std::isfinite(enemy.position.x) ||
                !std::isfinite(enemy.position.y) ||
                !std::isfinite(enemy.size.x) ||
                !std::isfinite(enemy.size.y) ||
                enemy.size.x <= 0.0F || enemy.size.y <= 0.0F ||
                enemy.maximumHealth <= 0 || enemy.position.x < 0.0F ||
                enemy.position.y < 0.0F ||
                enemy.position.x + enemy.size.x > spaceSize.x ||
                enemy.position.y + enemy.size.y > spaceSize.y)
            {
                return {false, "pending Raid enemy is invalid"};
            }
        }
        if (encounterEcologyRules)
        {
            std::set<std::string> groupIds;
            std::set<std::uint32_t> memberIndices;
            std::size_t canonicalMemberIndex{}, canonicalGroupIndex{}, runnerGroups{};
            for (const RaidEncounterGroupSnapshot &group :
                 raid.encounterGroups)
            {
                const auto definition = std::find_if(
                    raidMap->proceduralOutdoor.encounterArchetypes.begin(),
                    raidMap->proceduralOutdoor.encounterArchetypes.end(),
                    [&](const RaidEncounterArchetypeDefinition &candidate)
                    { return candidate.id == group.definitionId; });
                const bool patrolPointsValid = std::all_of(
                    group.patrolPoints.begin(), group.patrolPoints.end(),
                    [&](Vec2 point)
                    {
                        return std::isfinite(point.x) &&
                            std::isfinite(point.y) && point.x >= 0.0F &&
                            point.y >= 0.0F && point.x <= raidMap->worldSize.x &&
                            point.y <= raidMap->worldSize.y;
                    });
                if (group.instanceId.empty() ||
                    !groupIds.insert(group.instanceId).second ||
                    group.spaceId != outdoorRaidSpaceId() ||
                    definition ==
                        raidMap->proceduralOutdoor.encounterArchetypes.end() ||
                    group.kind != definition->kind ||
                    group.activationDistance != definition->activationDistance ||
                    !std::isfinite(group.homePosition.x) ||
                    !std::isfinite(group.homePosition.y) ||
                    group.homePosition.x < 0.0F ||
                    group.homePosition.y < 0.0F ||
                    group.homePosition.x > raidMap->worldSize.x ||
                    group.homePosition.y > raidMap->worldSize.y ||
                    group.memberEnemyIndices.size() <
                        definition->minimumMembers ||
                    group.memberEnemyIndices.size() >
                        definition->maximumMembers ||
                    group.patrolPoints.empty() || !patrolPointsValid)
                {
                    return {false, "pending Raid encounter group is invalid"};
                }
                if (runnerEcologyRules &&
                    group.instanceId != group.definitionId + ":" + std::to_string(canonicalGroupIndex))
                    return {false, "runner Raid encounter identity is not canonical"};
                ++canonicalGroupIndex;
                for (std::uint32_t memberIndex : group.memberEnemyIndices)
                {
                    if (memberIndex >= raid.enemies.size() ||
                        !memberIndices.insert(memberIndex).second ||
                        raid.enemies[memberIndex].spaceId !=
                            outdoorRaidSpaceId() ||
                        raid.enemies[memberIndex].encounterGroupInstanceId !=
                            group.instanceId)
                    {
                        return {false,
                                "pending Raid encounter membership is invalid"};
                    }
                    if (runnerEcologyRules)
                    {
                        if (memberIndex != canonicalMemberIndex++)
                            return {false, "runner Raid encounter member order is invalid"};
                        if (memberIndex == group.memberEnemyIndices.front())
                        {
                            if (definition->runnerMemberDefinition)
                            {
                                expectedEnemyKinds[memberIndex] = EnemyVariantKind::Runner;
                                ++runnerGroups;
                            }
                            else if (definition->armoredMemberDefinition)
                                expectedEnemyKinds[memberIndex] = EnemyVariantKind::Armored;
                        }
                    }
                }
            }
            if (memberIndices.size() != outdoorEnemyCount)
            {
                return {false, "pending Raid encounter membership is incomplete"};
            }
            if (runnerEcologyRules && (runnerGroups < 2U || runnerGroups > 3U))
                return {false, "runner Raid must freeze two or three ambush replacements"};
            for (const RaidEncounterArchetypeDefinition &definition :
                 raidMap->proceduralOutdoor.encounterArchetypes)
            {
                const std::size_t count = std::count_if(
                    raid.encounterGroups.begin(), raid.encounterGroups.end(),
                    [&](const RaidEncounterGroupSnapshot &group)
                    { return group.definitionId == definition.id; });
                if (count < definition.minimumGroups ||
                    count > definition.maximumGroups)
                {
                    return {false, "pending Raid encounter count is invalid"};
                }
            }
        }
        else if (!raid.encounterGroups.empty() ||
                 std::any_of(
                     raid.enemies.begin(), raid.enemies.end(),
                     [](const RaidEnemySnapshot &enemy)
                     { return !enemy.encounterGroupInstanceId.empty(); }))
        {
            return {false, "legacy Raid unexpectedly has encounter metadata"};
        }
        if (runnerEcologyRules)
        {
            const auto &guardArmor = content.enemyCombatDefinition(
                EnemyCombatDefinitionId{"enemy.infected.armored"}).torsoArmor;
            for (std::size_t index{}; index < raid.enemies.size(); ++index)
            {
                const auto &enemy = raid.enemies[index];
                const auto expectedKind = hospitalFractureEncounter && isHospitalLungeSlot(enemy)
                    ? EnemyVariantKind::LowLunge : expectedEnemyKinds[index];
                if (!enemy.variant || !validEnemyVariantVitals(*enemy.variant, enemy.maximumHealth, enemy.torsoArmor) ||
                    enemy.variant->kind != expectedKind)
                    return {false, "runner Raid enemy variant is missing or does not match its frozen member"};
                if (enemy.variant->kind == EnemyVariantKind::Armored)
                {
                    if (!guardArmor || enemy.torsoArmor != guardArmor)
                        return {false, "runner Raid armored guard differs from its original protection"};
                }
                else if (enemy.torsoArmor || !enemy.sourceEnemyId.empty())
                    return {false, "runner Raid unarmored variant has guard-only state"};
                if (enemy.variant->kind == EnemyVariantKind::Runner && enemy.maximumHealth != 8)
                    return {false, "runner Raid enemy has invalid maximum health"};
            }
        }
        const auto enemyMatches = [](const RaidEnemySnapshot &snapshot,
                                     const EnemySpawnDefinition &definition)
        {
            return snapshot.position.x == definition.position.x &&
                snapshot.position.y == definition.position.y &&
                snapshot.size.x == definition.size.x &&
                snapshot.size.y == definition.size.y &&
                snapshot.maximumHealth == definition.maximumHealth;
        };
        const EnemyDeploymentDefinition &deployment =
            content.enemyDeployment(raid.enemyDeploymentId);
        std::vector<RaidEnemySnapshot> outdoorEnemies;
        std::copy_if(
            raid.enemies.begin(), raid.enemies.end(),
            std::back_inserter(outdoorEnemies),
            [](const RaidEnemySnapshot &enemy)
            { return enemy.spaceId == outdoorRaidSpaceId(); });
        const auto districtEnemyMatches = [](
            const RaidEnemySnapshot &snapshot,
            const EnemySpawnDefinition &definition)
        {
            return snapshot.size.x == definition.size.x &&
                snapshot.size.y == definition.size.y &&
                snapshot.maximumHealth == definition.maximumHealth;
        };
        bool outdoorEnemiesMatch{};
        if (expandedResourceEcologyRules && !deployment.enemies.empty())
        {
            outdoorEnemiesMatch = true;
            for (std::size_t index{}; index < outdoorEnemies.size(); ++index)
            {
                const auto &enemy = outdoorEnemies[index];
                const auto &source = deployment.enemies[index % deployment.enemies.size()];
                const bool matches = runnerEcologyRules && isRunnerEnemyVariant(enemy.variant)
                    ? enemy.size.x == source.size.x && enemy.size.y == source.size.y && enemy.maximumHealth == 8
                    : districtEnemyMatches(enemy, source);
                if (!matches)
                {
                    outdoorEnemiesMatch = false;
                    break;
                }
            }
        }
        else
        {
            outdoorEnemiesMatch =
                outdoorEnemies.size() == deployment.enemies.size() &&
                std::equal(
                    outdoorEnemies.begin(), outdoorEnemies.end(),
                    deployment.enemies.begin(), deployment.enemies.end(),
                    [&](const RaidEnemySnapshot &snapshot,
                        const EnemySpawnDefinition &definition)
                    {
                        // The armed encounter validator checks the specific post, identity and health.
                        if (!raid.armedScavengers.empty() && !snapshot.sourceEnemyId.empty())
                            return snapshot.size.x == definition.size.x && snapshot.size.y == definition.size.y;
                        return districtLayoutRules
                            ? districtEnemyMatches(snapshot, definition)
                            : enemyMatches(snapshot, definition);
                    });
        }
        if (!outdoorEnemiesMatch)
        {
            return {false, "pending Raid outdoor enemies do not match deployment"};
        }
        for (std::size_t index{}; index < expectedInteriorCount; ++index)
        {
            const RaidInteriorDefinition &interior = raidMap->interiors[index];
            std::vector<RaidEnemySnapshot> interiorEnemies;
            std::copy_if(
                raid.enemies.begin(), raid.enemies.end(),
                std::back_inserter(interiorEnemies),
                [&](const RaidEnemySnapshot &enemy)
                { return enemy.spaceId == interior.id; });
            if (interiorEnemies.size() != interior.enemies.size() ||
                !std::equal(
                    interiorEnemies.begin(), interiorEnemies.end(),
                    interior.enemies.begin(), interior.enemies.end(),
                    enemyMatches))
            {
                return {false,
                        "pending Raid interior enemies do not match content"};
            }
        }
        for (AssetInstanceId root : raid.carriedRootAssetIds)
        {
            const AssetRecord *asset = profile.assets.find(root);
            // The deployment snapshot records the roots that entered the
            // Raid, not permanent equipment-slot assignments. During a Raid
            // those roots may be moved between equipment and another carried
            // container, or temporarily follow a validated dropped backpack.
            if (asset == nullptr ||
                (!assetIsCarried(profile, root) && !raidDroppedBackpackRoot(profile, root)))
            {
                return {false, "pending Raid carried root is invalid"};
            }
        }
        if (raid.nightRendezvous)
        {
            const auto &rescue = *raid.nightRendezvous;
            if (rescue.escortStart)
                return {false, "night rendezvous cannot use a hospital escort"};
            const auto &definition = raidMap->nightRendezvous;
            WorldClockState arrival = raid.travel.startingWorldClock;
            const auto advance = advanceWorldClock(arrival, raid.travel.outboundMinutes);
            if (!profile.nightRendezvousUnlocked ||
                !supportsRaidNightRendezvousContent(content.contentVersion()) ||
                raid.mapDefinitionId != kRaidNightRendezvousMapId ||
                raid.selfRecovery || raid.outpostRestoration ||
                raid.baseSiteClearance || raid.basePerimeterSweep ||
                advance.saturated || !raidNightRendezvousWindowOpen(projectWorldClock(arrival)) ||
                !definition || rescue.definitionId != definition->id ||
                rescue.subjectKind != definition->subjectKind ||
                rescue.profession != definition->profession ||
                rescue.interactionDurationSeconds != definition->interactionDurationSeconds ||
                rescue.ordinaryResidentCount != definition->ordinaryResidentCount ||
                rescue.injuredResidentCount != definition->injuredResidentCount ||
                rescue.secured != profile.committedRescues.contains(rescue.definitionId) ||
                !raidNightRendezvousPlacementValid(*raidMap, raid, rescue.transferPoint))
                return {false, "pending Raid night rendezvous is invalid"};
        }
        if (const auto &source = raid.fireSupportReplacementSource)
        {
            const bool admitted = profile.committedTransactions.contains(
                raidFireSupportReplacementTransactionId(*source));
            if (!supportsRaidFireSupportContent(content.contentVersion()) ||
                !raid.rescue || raid.rescue->definitionId != kRaidFireSupportReplacementRescueId ||
                raid.mapDefinitionId != kRaidFireSupportReplacementMapId ||
                raid.selfRecovery || raid.outpostRestoration || raid.baseSiteClearance || raid.basePerimeterSweep ||
                (!profile.squadRoster.contains(RaidSquadRole::Fire) &&
                    !profile.committedRescues.contains(kRaidFireSupportReplacementRescueId)) ||
                !profile.committedSettlements.contains(*source) ||
                (!admitted && (!profile.fireSupportReplacement ||
                    profile.fireSupportReplacement->deathSettlementId != *source ||
                    profile.fireSupportReplacement->readyWorldMinute > raid.travel.startingWorldClock.elapsedWorldMinutes)))
                return {false, "pending fire-support replacement rescue is invalid"};
        }
        if (raid.rescue.has_value())
        {
            const RaidRescueSnapshot &rescue = *raid.rescue;
            if (rescue.escortStart &&
                (raid.mapDefinitionId != kHospitalFloorplanMapId || rescue.definitionId != kHospitalMedicalRescueId ||
                 !raid.hospitalMedicalReserveEnabled || regionalMissionCount != 0U ||
                 raid.spatialLayout.layoutVersion != kHospitalLandmarkInteriorLayoutVersion ||
                 !validHospitalEscortStart(*raidMap, raid.spatialLayout, rescue.transferPoint, *rescue.escortStart)))
                return {false, "hospital survivor escort has an invalid mission or street position"};
            const bool committed = raid.specialistRescue
                ? profile.committedTransactions.contains(raidSquadSourceId(raid.settlementId, *raid.specialistRescue) + ":admission")
                : raid.fireSupportReplacementSource
                ? profile.committedTransactions.contains(
                    raidFireSupportReplacementTransactionId(*raid.fireSupportReplacementSource))
                : profile.committedRescues.contains(rescue.definitionId);
            if (!raidMap->rescue.has_value() ||
                rescue.definitionId != raidMap->rescue->id ||
                rescue.subjectKind != RaidRescueSubjectKind::OrdinaryResidents ||
                rescue.profession != raidMap->rescue->profession ||
                rescue.ordinaryResidentCount == 0U ||
                rescue.ordinaryResidentCount > 16U ||
                rescue.injuredResidentCount >
                    rescue.ordinaryResidentCount ||
                !std::isfinite(rescue.interactionDurationSeconds) ||
                rescue.interactionDurationSeconds <= 0.0F ||
                rescue.interactionDurationSeconds > 30.0F ||
                !std::isfinite(rescue.transferPoint.position.x) ||
                !std::isfinite(rescue.transferPoint.position.y) ||
                !std::isfinite(rescue.transferPoint.size.x) ||
                !std::isfinite(rescue.transferPoint.size.y) ||
                rescue.transferPoint.size.x <= 0.0F ||
                rescue.transferPoint.size.y <= 0.0F ||
                rescue.secured != committed)
            {
                return {false, "pending Raid rescue is invalid"};
            }
        }
    }
    else if (!groundAssetIds.empty())
    {
        return {false, "Raid ground asset exists without pending Raid"};
    }

    std::set<AssetInstanceId> perimeterLootIds;
    for (const auto &[siteId, snapshot] : profile.homePerimeter.sites)
    {
        if (siteId != snapshot.baseSiteDefinitionId ||
            snapshot.seed == 0U || snapshot.enemies.size() > 32U ||
            snapshot.lootAssetIds.size() > 8U)
            return {false, "Home perimeter snapshot is invalid"};
        std::set<std::uint32_t> enemyIds;
        for (const HomePerimeterEnemySnapshot &enemy : snapshot.enemies)
        {
            if (enemy.localId == 0U ||
                !enemyIds.insert(enemy.localId).second ||
                !std::isfinite(enemy.spawnPosition.x) ||
                !std::isfinite(enemy.spawnPosition.y) ||
                !std::isfinite(enemy.position.x) ||
                !std::isfinite(enemy.position.y) ||
                !std::isfinite(enemy.size.x) ||
                !std::isfinite(enemy.size.y) ||
                enemy.size.x <= 0.0F || enemy.size.y <= 0.0F ||
                enemy.maximumHealth <= 0 || enemy.maximumHealth > 1000 ||
                enemy.health < 0 || enemy.health > enemy.maximumHealth)
                return {false, "Home perimeter enemy is invalid"};
        }
        for (const AssetInstanceId assetId : snapshot.lootAssetIds)
        {
            const AssetRecord *asset = profile.assets.find(assetId);
            const auto *ground = asset == nullptr
                ? nullptr
                : std::get_if<BaseGroundAssetLocation>(&asset->location);
            if (!perimeterLootIds.insert(assetId).second ||
                (ground != nullptr &&
                 ground->baseSiteDefinitionId != siteId))
                return {false, "Home perimeter Loot ownership is invalid"};
        }
    }
    for (const std::string &resultId :
         profile.homePerimeter.committedResults)
        if (resultId.empty())
            return {false, "Home perimeter result ID is invalid"};
    if (profile.homePerimeter.activeOuting.has_value())
    {
        const HomePerimeterOutingState &outing =
            *profile.homePerimeter.activeOuting;
        const auto site = profile.homePerimeter.sites.find(
            outing.baseSiteDefinitionId);
        if (outing.outingId.empty() || site == profile.homePerimeter.sites.end() ||
            site->second.cycleIndex != outing.cycleIndex ||
            profile.pendingRaid.has_value())
            return {false, "Home perimeter outing is invalid"};
    }

    if (profile.lastRaidResult.has_value() &&
        (profile.lastRaidResult->settlementId.empty() ||
         profile.lastRaidResult->baseThreatReducedUnits >
             kBaseSiegeThreatThreshold ||
         profile.lastRaidResult->rescuedOrdinaryResidents > 16U ||
         profile.lastRaidResult->rescuedInjuredResidents >
             profile.lastRaidResult->rescuedOrdinaryResidents ||
         (profile.lastRaidResult->lostRaidRecordId.has_value() &&
          (!profile.lostRaidRecords.contains(
               *profile.lastRaidResult->lostRaidRecordId) ||
           (profile.lastRaidResult->outcome != RaidResultOutcome::PlayerDead &&
            profile.lastRaidResult->outcome != RaidResultOutcome::ActiveQuit)))))
    {
        return {false, "last Raid result is invalid"};
    }
    if (profile.lastRaidResult)
    {
        if (const auto &support = profile.lastRaidResult->fireSupport)
        {
            if (!supportsRaidFireSupportContent(content.contentVersion()) ||
                !profile.committedSettlements.contains(profile.lastRaidResult->settlementId) ||
                profile.lastRaidResult->outcome == RaidResultOutcome::AbnormalQuit ||
                support->returnedLoanCount > 3U ||
                (support->died && support->returnedLoanCount != 0U) ||
                (!support->died && (support->returnedLoanCount == 0U || support->lostRecordId)))
                return {false, "last Raid fire-support result is invalid"};
            if (support->lostRecordId)
            {
                const auto loss = profile.lostRaidRecords.find(*support->lostRecordId);
                if (loss == profile.lostRaidRecords.end() || loss->second.kind != LostRaidRecordKind::FireSupport ||
                    loss->second.settlementId != profile.lastRaidResult->settlementId ||
                    loss->second.outcome != profile.lastRaidResult->outcome)
                    return {false, "last Raid fire-support loss is invalid"};
            }
        }
        if (profile.lastRaidResult->fuelExtractionPaid &&
            (profile.lastRaidResult->outcome != RaidResultOutcome::Extracted ||
             !profile.committedSettlements.contains(profile.lastRaidResult->settlementId)))
            return {false, "last Raid fuel extraction payment is invalid"};
        std::set<RaidExtractionPermissionDefinitionId> resultPermissions;
        for (const auto &id : profile.lastRaidResult->unlockedExtractionPermissions)
            if (profile.lastRaidResult->outcome != RaidResultOutcome::Extracted ||
                !knownExtractionPermission(id) || !profile.raidExtractionPermissions.contains(id) ||
                !resultPermissions.insert(id).second)
                return {false, "last Raid extraction permission summary is invalid"};
    }
    if (profile.pendingRaid && profile.pendingRaid->wishFocus.has_value() !=
            profile.pendingRaid->travel.startingBasePriority.focus.has_value())
        return {false, "Raid wish focus is missing its starting state"};
    if (profile.pendingRaid && profile.pendingRaid->wishFocus)
    {
        const auto &raid = *profile.pendingRaid;
        if (!validBaseWishSnapshot(*raid.wishFocus, content) ||
            raid.travel.startingBasePriority.focus !=
                std::optional<BaseWishInstanceId>{raid.wishFocus->wish})
            return {false, "Raid wish focus is invalid"};
    }
    if (profile.lastRaidResult && profile.lastRaidResult->wishReturn)
    {
        const auto &result = *profile.lastRaidResult;
        const auto &summary = *result.wishReturn;
        if (!validBaseWishSnapshot(summary.focus, content) ||
            summary.focus.wish.cycleIndex > profile.basePriority.cycleIndex ||
            summary.itemCount > 1000000000ULL || summary.contribution > 1000000000000ULL ||
            ((summary.itemCount == 0U) != (summary.contribution == 0U)) ||
            (result.outcome != RaidResultOutcome::Extracted &&
             (summary.itemCount != 0U || summary.contribution != 0U)))
            return {false, "Raid wish return summary is invalid"};
    }
    return {true, {}};
}

std::uint64_t profileStateFingerprint(const ProfileState &profile) noexcept
{
    std::uint64_t hash = 1469598103934665603ULL;
    hashInteger(hash, profile.stashLayoutVersion);
    hashInteger(hash, profile.chestRigLayoutVersion);
    hashInteger(hash, profile.homeFounding.established ? 1U : 0U);
    hashInteger(hash, profile.homeFounding.hintsDismissed ? 1U : 0U);
    hashInteger(hash, profile.homeFounding.layoutVersion);
    hashInteger(hash, profile.homeFounding.plots.size());
    for (const auto &[region, plot] : profile.homeFounding.plots)
    { hashBytes(hash, region.value()); hashBytes(hash, plot); }
    if (profile.homeFounding.layoutVersion==kFixedHomeTownLayout) {
        const auto &town=profile.homeFounding.town;
        hashBytes(hash,town.roomId); hashInteger(hash,town.hasPlayerPosition ? 1U : 0U);
        hashFloat(hash,town.playerPosition.x); hashFloat(hash,town.playerPosition.y);
        hashInteger(hash,town.openedDoors.size());
        for (const auto &door:town.openedDoors) hashBytes(hash,door);
        hashInteger(hash,town.roomEnemies.size());
        for (const auto &[room,enemies]:town.roomEnemies) {
            hashBytes(hash,room); hashInteger(hash,enemies.size());
            for (const auto &enemy:enemies) {
                hashInteger(hash,enemy.localId); hashFloat(hash,enemy.position.x);
                hashFloat(hash,enemy.position.y); hashInteger(hash,enemy.health);
            }
        }
        hashInteger(hash,town.depletedRooms.size());
        for (const auto &room:town.depletedRooms) hashBytes(hash,room);
        hashInteger(hash,town.returnedFood ? 1U : 0U); hashInteger(hash,town.freightRoomRestored ? 1U : 0U);
        hashInteger(hash,town.deviceRepaired ? 1U : 0U);
        hashFloat(hash,town.devicePosition.x); hashFloat(hash,town.devicePosition.y);
        hashFloat(hash,town.clearanceSeconds);
    }
    const auto hashFocus = [&hash](const std::optional<BaseWishInstanceId> &focus) {
        hashInteger(hash, focus.has_value() ? 1U : 0U);
        if (focus) { hashInteger(hash, focus->cycleIndex); hashBytes(hash, focus->definitionId.value()); }
    };
    const auto hashWishSnapshot = [&hash, &hashFocus](const BaseWishExpeditionSnapshot &focus) {
        hashFocus(focus.wish);
        hashInteger(hash, static_cast<unsigned>(focus.category));
        hashInteger(hash, focus.requiredContribution);
        hashBytes(hash, focus.assessmentVersion);
    };
    hashFocus(profile.basePriority.focus);
    if (profile.pendingRaid)
    {
        hashFocus(profile.pendingRaid->travel.startingBasePriority.focus);
        hashInteger(hash, profile.pendingRaid->wishFocus.has_value() ? 1U : 0U);
        if (profile.pendingRaid->wishFocus) hashWishSnapshot(*profile.pendingRaid->wishFocus);
    }
    if (profile.lastRaidResult)
    {
        hashInteger(hash, profile.lastRaidResult->wishReturn.has_value() ? 1U : 0U);
        if (profile.lastRaidResult->wishReturn)
        {
            const auto &summary = *profile.lastRaidResult->wishReturn;
            hashWishSnapshot(summary.focus);
            hashInteger(hash, summary.itemCount);
            hashInteger(hash, summary.contribution);
            hashInteger(hash, summary.expired ? 1U : 0U);
        }
    }
    hashBytes(hash, profile.profileId);
    hashInteger(hash, profile.revision);
    hashInteger(hash, profile.currency);
    for (const auto &[mapId, counts] : profile.raidIntelligence.counts)
    {
        hashBytes(hash, mapId.value());
        for (std::uint32_t count : counts)
        {
            hashInteger(hash, count);
        }
    }
    for (const RaidSpaceDefinitionId &interiorId :
         profile.raidInteriorIntelligence.knownLayouts)
    {
        hashBytes(hash, interiorId.value());
    }
    hashInteger(hash, static_cast<std::uint32_t>(profile.tutorial));
    hashInteger(hash, profile.currentHealth);
    hashInteger(hash, static_cast<std::uint32_t>(
        profile.medicalStatus.bleeding));
    hashInteger(hash, profile.medicalStatus.lightBleedingRemainingMs);
    hashInteger(hash, profile.medicalStatus.bleedingDamageRemainingMs);
    hashInteger(hash, profile.medicalStatus.painkillerRemainingMs);
    hashInteger(hash, profile.medicalStatus.painScreamRemainingMs);
    if (profile.medicalStatus.legFractured) hashBytes(hash, "leg-fracture-v1");
    hashInteger(hash, profile.worldClock.elapsedWorldMinutes);
    hashInteger(hash, profile.baseResources.pool.food);
    hashInteger(hash, profile.baseResources.pool.hygiene);
    hashInteger(hash, profile.baseResources.pool.morale);
    hashInteger(hash, profile.baseResources.pool.security);
    hashInteger(hash, profile.baseResources.lastShortfall.food);
    hashInteger(hash, profile.baseResources.lastShortfall.hygiene);
    hashInteger(hash, profile.baseResources.lastShortfall.morale);
    hashInteger(hash, profile.baseResources.lastShortfall.security);
    hashInteger(hash, profile.baseResources.resolvedDemandCycleCount);
    hashInteger(hash, static_cast<std::uint32_t>(profile.baseMorale.tier));
    hashInteger(hash, static_cast<std::uint32_t>(profile.baseMorale.trend));
    hashInteger(hash, profile.baseMorale.resolvedDayCount);
    hashInteger(hash, profile.baseMorale.consecutiveLowDays);
    hashInteger(hash, profile.baseMorale.supportedRecoveryDays);
    hashInteger(hash, profile.baseMorale.pendingFulfilledWishCount);
    hashInteger(hash, profile.baseMorale.pendingMissedWishCount);
    hashInteger(hash, profile.baseMorale.pendingPositiveEventCount);
    hashInteger(hash, profile.baseMorale.pendingNegativeEventCount);
    hashInteger(hash, profile.baseMorale.lastLedger.dayIndex);
    hashInteger(hash, profile.baseMorale.lastLedger.resourceShortfall.food);
    hashInteger(hash, profile.baseMorale.lastLedger.resourceShortfall.hygiene);
    hashInteger(hash, profile.baseMorale.lastLedger.resourceShortfall.morale);
    hashInteger(hash, profile.baseMorale.lastLedger.resourceShortfall.security);
    hashInteger(hash, profile.baseMorale.lastLedger.bedShortfall);
    hashInteger(hash, profile.baseMorale.lastLedger.fulfilledWishCount);
    hashInteger(hash, profile.baseMorale.lastLedger.missedWishCount);
    hashInteger(hash, profile.baseMorale.lastLedger.positiveEventCount);
    hashInteger(hash, profile.baseMorale.lastLedger.negativeEventCount);
    hashInteger(hash, profile.baseMorale.lastLedger.netScore);
    if (profile.rationPolicy == BaseRationPolicy::Conserve) hashBytes(hash, "ration-conserve");
    if (profile.baseMorale.lastLedger.rationPolicyLimited) hashBytes(hash, "ration-cap");
    hashBytes(hash, profile.baseCommunityEvent.definitionId.value());
    hashInteger(hash, profile.baseCommunityEvent.cycleIndex);
    for (const auto &[definitionId, category] :
         profile.baseSupplyPolicy.assignments)
    {
        hashBytes(hash, definitionId.value());
        hashInteger(hash, static_cast<std::uint32_t>(category));
    }
    hashInteger(hash, profile.basePopulation.ordinaryResidents);
    hashInteger(hash, profile.basePopulation.bedCapacity);
    hashInteger(hash, profile.basePopulation.injuredResidents);
    for (std::size_t index = 0; index < kBaseResidentProfessionCount; ++index)
    {
        hashInteger(hash, profile.basePopulation.professionResidents[index]);
        hashInteger(hash, profile.basePopulation.injuredByProfession[index]);
    }
    hashInteger(hash, profile.baseWorkforce.workshopWorker.has_value() ? 1U : 0U);
    if (profile.baseWorkforce.workshopWorker.has_value())
    {
        hashInteger(hash, static_cast<std::uint32_t>(
            *profile.baseWorkforce.workshopWorker));
    }
    hashInteger(hash, profile.baseWorkforce.medicalWorker.has_value() ? 1U : 0U);
    if (profile.baseWorkforce.medicalWorker.has_value())
    {
        hashInteger(hash, static_cast<std::uint32_t>(
            *profile.baseWorkforce.medicalWorker));
    }
    hashBytes(hash, profile.regionalOperations.activeBaseNodeId.value());
    hashBytes(hash, profile.regionalOperations.technologyCore.instanceId);
    hashBytes(
        hash,
        profile.regionalOperations.technologyCore.baseSiteDefinitionId.value());
    for (const auto &[siteId, state] :
         profile.regionalOperations.baseSites)
    {
        hashBytes(hash, siteId.value());
        hashInteger(hash, state.unlocked ? 1U : 0U);
        hashInteger(hash, state.uniqueFeatureRepaired ? 1U : 0U);
    }
    for (const auto &[outpostId, state] :
         profile.regionalOperations.outposts)
    {
        hashBytes(hash, outpostId.value());
        hashInteger(hash, state.unlocked ? 1U : 0U);
        hashInteger(hash, state.established ? 1U : 0U);
        hashInteger(hash, state.disrupted ? 1U : 0U);
        for (std::uint32_t count : state.assignedStaff)
        {
            hashInteger(hash, count);
        }
        hashInteger(hash, state.shortcutOperationsSinceRestoration);
    }
    // Empty migrated state must not perturb legacy fingerprint-seeded events.
    if (!profile.baseFortifications.instances.empty() || profile.baseFortifications.nextInstanceId != 1)
    {
        hashInteger(hash, 0x666f7274696679ULL);
        hashInteger(hash, baseFortificationFingerprint(profile.baseFortifications));
    }
    hashInteger(hash, profile.baseSiege.raidThreatUnits);
    hashInteger(hash, profile.baseSiege.populationThreatUnits);
    hashInteger(hash, profile.baseSiege.siteThreatUnits);
    hashInteger(hash, profile.baseSiege.resolvedDayCount);
    hashInteger(hash, profile.baseSiege.safeUntilWorldMinute);
    hashInteger(hash, profile.baseSiege.warningActive ? 1U : 0U);
    hashInteger(hash, profile.baseSiege.warningRemainingSeconds);
    hashInteger(hash, profile.baseSiege.siegeSequence);
    hashInteger(hash, profile.baseSiege.autoDefensePresetSaved ? 1U : 0U);
    hashInteger(hash, static_cast<std::uint32_t>(
        profile.baseSiege.lastOutcome));
    hashInteger(hash, profile.baseSiege.lastSecuritySpent);
    hashInteger(hash, profile.baseSiege.lastPopulationLost);
    hashInteger(hash, profile.baseSiege.lastResolvedSequence);
    hashInteger(hash, profile.activeBaseDefense.has_value()?1U:0U);
    if (profile.activeBaseDefense)
        hashInteger(hash,baseDefenseCheckpointHash(*profile.activeBaseDefense));
    if (profile.baseDefenseWarning)
    {
        hashInteger(hash, 0x7761726e696e6732ULL);
        hashBytes(hash, profile.baseDefenseWarning->eventId);
        hashInteger(hash, profile.baseDefenseWarning->layout.has_value() ? 1U : 0U);
        if (profile.baseDefenseWarning->layout)
            hashInteger(hash, baseDefenseCheckpointHash(*profile.baseDefenseWarning->layout));
    }
    for (const auto &[siteId, snapshot] : profile.homePerimeter.sites)
    {
        hashBytes(hash, siteId.value());
        hashInteger(hash, snapshot.cycleIndex);
        hashInteger(hash, snapshot.seed);
        for (const HomePerimeterEnemySnapshot &enemy : snapshot.enemies)
        {
            hashInteger(hash, enemy.localId);
            hashFloat(hash, enemy.spawnPosition.x);
            hashFloat(hash, enemy.spawnPosition.y);
            hashFloat(hash, enemy.position.x);
            hashFloat(hash, enemy.position.y);
            hashFloat(hash, enemy.size.x);
            hashFloat(hash, enemy.size.y);
            hashInteger(hash, enemy.maximumHealth);
            hashInteger(hash, enemy.health);
        }
        for (const AssetInstanceId assetId : snapshot.lootAssetIds)
            hashInteger(hash, assetId);
    }
    if (profile.homePerimeter.activeOuting.has_value())
    {
        hashBytes(hash, profile.homePerimeter.activeOuting->outingId);
        hashBytes(hash,
            profile.homePerimeter.activeOuting->baseSiteDefinitionId.value());
        hashInteger(hash, profile.homePerimeter.activeOuting->cycleIndex);
    }
    for (const std::string &resultId :
         profile.homePerimeter.committedResults)
        hashBytes(hash, resultId);
    hashInteger(hash, profile.baseConstruction.materialUnits);
    hashInteger(hash, profile.baseConstruction.dormitoryLevel);
    hashInteger(hash, profile.baseConstruction.kitchenWaterLevel);
    hashInteger(hash, profile.baseConstruction.workshopLevel);
    hashInteger(hash, profile.baseConstruction.medicalLevel);
    for (const auto &[definitionId, placement] :
         profile.baseConstruction.facilities)
    {
        hashBytes(hash, definitionId.value());
        hashInteger(hash, static_cast<std::uint32_t>(placement));
    }
    for (const auto &[definitionId, reserveStarted] :
         profile.baseConstruction.facilityReserveStartedWorldMinutes)
    {
        hashBytes(hash, definitionId.value());
        hashInteger(hash, reserveStarted);
    }
    for (const auto &[siteDefinitionId, placements] :
         profile.baseFacilityLayout.placements)
    {
        hashBytes(hash, siteDefinitionId.value());
        for (const auto &[definitionId, normalizedCenter] : placements)
        {
            hashBytes(hash, definitionId.value());
            hashFloat(hash, normalizedCenter.x);
            hashFloat(hash, normalizedCenter.y);
        }
    }
    if (profile.baseConstruction.activeProject.has_value())
    {
        const ActiveBaseConstructionProject &project =
            *profile.baseConstruction.activeProject;
        hashBytes(hash, project.definitionId.value());
        hashInteger(hash, project.lockedMaterialUnits);
        hashInteger(hash, project.committedWorkers);
        hashInteger(hash, project.startedWorldMinute);
        hashInteger(hash, project.completionWorldMinute);
    }
    if (profile.residentMedical.activeTreatment.has_value())
    {
        const ActiveResidentTreatment &treatment =
            *profile.residentMedical.activeTreatment;
        hashInteger(hash, treatment.jobId);
        hashInteger(hash, treatment.startedWorldMinute);
        hashInteger(hash, treatment.completionWorldMinute);
        hashInteger(hash, treatment.consumedContribution);
        if (treatment.usesMedicalReserve)
            hashBytes(hash, "resident-treatment-medical-reserve-v1");
        hashInteger(hash, static_cast<std::uint32_t>(
            treatment.patientProfession));
        hashInteger(hash, static_cast<std::uint32_t>(
            treatment.workerProfession));
        if (treatment.emergencyPowerBonusMinutes)
        {
            hashBytes(hash, "base-medical-power-bonus-v1");
            hashInteger(hash, treatment.emergencyPowerBonusMinutes);
        }
    }
    if (profile.residentMedicalReservePolicy != ResidentMedicalReservePolicy{})
    {
        hashBytes(hash, "resident-medical-reserve-policy-v1");
        hashInteger(hash, profile.residentMedicalReservePolicy.automaticAdmission ? 1U : 0U);
        for (const auto profession : profile.residentMedicalReservePolicy.professionPriority)
            hashInteger(hash, static_cast<std::uint32_t>(profession));
    }
    if (profile.emergencyPower)
        hashEmergencyPower(hash, *profile.emergencyPower);
    if (profile.baseManufacturing.armorRepairRecipeUnlocked)
    {
        hashBytes(hash, kArmorRepairRecipeId.value());
    }
    if (profile.baseManufacturing.activeOrder.has_value())
    {
        const BaseManufacturingOrder &order =
            *profile.baseManufacturing.activeOrder;
        hashInteger(hash, order.jobId);
        hashBytes(hash, order.recipeDefinitionId.value());
        hashInteger(hash, order.committedWorkers);
        hashInteger(hash, static_cast<std::uint32_t>(
            order.workerProfession));
        hashInteger(hash, order.startedWorldMinute);
        hashInteger(hash, order.completionWorldMinute);
        for (AssetInstanceId inputId : order.inputAssetIds)
        {
            hashInteger(hash, inputId);
        }
        hashInteger(hash, order.outputAssetId);
        hashInteger(hash, order.outputReady ? 1U : 0U);
        if (order.emergencyPowerBonusMinutes)
        {
            hashBytes(hash, "base-workshop-power-bonus-v1");
            hashInteger(hash, order.emergencyPowerBonusMinutes);
        }
        if (order.expediteMinutesSaved)
        {
            hashBytes(hash, "base-workshop-expedite-v1");
            hashInteger(hash, order.expediteMinutesSaved);
        }
    }
    if (profile.activeEngineeringTraining)
    {
        const auto &training = *profile.activeEngineeringTraining;
        hashBytes(hash, "base-engineering-training-v1");
        hashInteger(hash, training.jobId);
        hashInteger(hash, training.remainingMinutes);
        hashInteger(hash, training.updatedThroughWorldMinute);
        for (const AssetInstanceId id : training.inputAssetIds)
            hashInteger(hash, id);
    }
    hashInteger(hash, profile.basePriority.cycleIndex);
    hashInteger(hash, profile.basePriority.frozenPopulation);
    for (const BasePriorityWishState &wish : profile.basePriority.wishes)
    {
        hashBytes(hash, wish.definitionId.value());
        hashInteger(hash, wish.fulfilled ? 1U : 0U);
    }
    hashInteger(hash, profile.basePriority.missedCycleCount);
    hashInteger(hash, profile.basePriority.migratedLegacyCycle ? 1U : 0U);
    hashInteger(hash, profile.nextBaseServiceJobId);
    if (profile.gunsmithMaintenanceJob.has_value())
    {
        const GunsmithMaintenanceJob &job =
            *profile.gunsmithMaintenanceJob;
        hashInteger(hash, job.jobId);
        hashInteger(hash, job.weaponAssetId);
        hashInteger(hash, job.returnOrigin.x);
        hashInteger(hash, job.returnOrigin.y);
        hashInteger(hash, job.startedWorldMinute);
        hashInteger(hash, job.completionWorldMinute);
        hashInteger(hash, job.paidCurrency);
        hashInteger(hash, job.targetFactoryDurabilityCenti);
    }
    for (const auto &[recordId, record] : profile.lostRaidRecords)
    {
        hashBytes(hash, recordId);
        hashBytes(hash, record.raidId);
        hashBytes(hash, record.settlementId);
        hashBytes(hash, record.mapDefinitionId.value());
        hashBytes(hash, record.difficulty);
        hashInteger(hash, static_cast<std::uint32_t>(record.outcome));
        hashInteger(hash, record.createdWorldMinute);
        hashInteger(hash, record.subsequentRaidSettlementCount);
        if (record.kind == LostRaidRecordKind::FireSupport) hashBytes(hash, "fire-support-loss-v1");
        if (record.kind == LostRaidRecordKind::SpecialistSupport || record.kind == LostRaidRecordKind::SpecialistSniper)
            hashInteger(hash, static_cast<unsigned>(record.kind));
    }
    hashInteger(hash, profile.nextRecoveryTaskId);
    if (profile.recoveryTask.has_value())
    {
        const RecoveryTask &task = *profile.recoveryTask;
        hashInteger(hash, task.taskId);
        hashBytes(hash, task.sourceRecord.recordId);
        hashBytes(hash, task.sourceRecord.raidId);
        hashBytes(hash, task.sourceRecord.settlementId);
        hashBytes(hash, task.sourceRecord.mapDefinitionId.value());
        hashBytes(hash, task.sourceRecord.difficulty);
        hashInteger(hash, static_cast<std::uint32_t>(
            task.sourceRecord.outcome));
        hashInteger(hash, task.sourceRecord.createdWorldMinute);
        hashInteger(hash,
            task.sourceRecord.subsequentRaidSettlementCount);
        if (task.sourceRecord.kind == LostRaidRecordKind::FireSupport) hashBytes(hash, "fire-support-loss-v1");
        if (task.sourceRecord.kind == LostRaidRecordKind::SpecialistSupport || task.sourceRecord.kind == LostRaidRecordKind::SpecialistSniper)
            hashInteger(hash, static_cast<unsigned>(task.sourceRecord.kind));
        hashInteger(hash, task.paidCurrency);
        hashInteger(hash, task.startedWorldMinute);
        hashInteger(hash, task.completionWorldMinute);
        hashInteger(hash, task.readyForCollection ? 1U : 0U);
        for (AssetInstanceId assetId : task.recoveredAssetIds)
        {
            hashInteger(hash, assetId);
        }
    }
    hashInteger(hash, profile.assets.nextAssetId());
    for (const auto &[id, asset] : profile.assets.records())
    {
        hashInteger(hash, id);
        hashBytes(hash, asset.definitionId.value());
        hashInteger(hash, asset.quantity);
        hashInteger(hash, static_cast<std::uint32_t>(asset.orientation));
        hashInteger(hash, asset.remainingCharges);
        if (asset.deviceState)
        {
            // Do not add a marker to legacy assets: preserve historical fingerprints.
            hashBytes(hash, "device53");
            hashInteger(hash, asset.deviceState->switchOn ? 1U : 0U);
            hashInteger(hash, asset.deviceState->interrupted ? 1U : 0U);
            hashInteger(hash, asset.deviceState->lowOutputElapsedMs);
            hashInteger(hash, asset.deviceState->flickerRemainingMs);
            hashInteger(hash, std::bit_cast<std::uint64_t>(asset.deviceState->outputRemainderMs));
        }
        hashInteger(hash, asset.currentMaximumDurability);
        hashInteger(hash, asset.currentDurability);
        hashInteger(hash, static_cast<std::uint32_t>(asset.weaponMalfunction));
        if (asset.fireMode)
        {
            hashBytes(hash, "weapon-fire-mode-v1");
            hashInteger(hash, static_cast<std::uint32_t>(*asset.fireMode));
        }
        hashBytes(hash, asset.reliefBatchId.value_or(""));
        for (const MagazineRoundRecord &round : asset.magazineRounds)
        {
            hashBytes(hash, round.definitionId.value());
            hashBytes(hash, round.reliefBatchId.value_or(""));
        }
        hashBytes(hash, asset.chamberedRound.has_value()
            ? asset.chamberedRound->definitionId.value()
            : "");
        hashBytes(hash, asset.chamberedRound.has_value()
            ? asset.chamberedRound->reliefBatchId.value_or("")
            : "");
        if (const auto *stored =
                std::get_if<StoredAssetLocation>(&asset.location))
        {
            hashInteger(hash, 0U);
            hashInteger(hash, static_cast<std::uint32_t>(stored->container.kind));
            hashInteger(hash, stored->container.ownerAssetId);
            hashInteger(hash, stored->container.compartmentIndex);
            hashInteger(hash, stored->origin.x);
            hashInteger(hash, stored->origin.y);
        }
        else if (const auto *equipped =
                     std::get_if<EquippedAssetLocation>(&asset.location))
        {
            hashInteger(hash, 1U);
            hashInteger(hash, static_cast<std::uint32_t>(equipped->slot));
        }
        else if (const auto *installed =
                     std::get_if<InstalledMagazineLocation>(&asset.location))
        {
            hashInteger(hash, 2U);
            hashInteger(hash, installed->weaponAssetId);
        }
        else if(const auto *held=std::get_if<BaseReloadHeldMagazineLocation>(&asset.location))
        {
            hashInteger(hash,16U);hashInteger(hash,static_cast<std::uint32_t>(held->activity.activity));
            hashBytes(hash,held->activity.baseSiteDefinitionId.value());hashBytes(hash,held->activity.activityId);
            hashInteger(hash,held->weaponAssetId);hashBytes(hash,held->actionId);hashInteger(hash,static_cast<std::uint32_t>(held->role));
        }
        else if(const auto *held=std::get_if<TrainingHeldMagazineLocation>(&asset.location))
        {
            hashInteger(hash,17U);hashBytes(hash,held->sessionId);hashInteger(hash,held->weaponAssetId);
            hashBytes(hash,held->actionId);hashInteger(hash,static_cast<std::uint32_t>(held->role));
        }
        else if(const auto *drop=std::get_if<TrainingDroppedMagazineLocation>(&asset.location))
        {hashInteger(hash,18U);hashBytes(hash,drop->sessionId);hashFloat(hash,drop->position.x);hashFloat(hash,drop->position.y);}
        else if (const auto *held = std::get_if<RaidReloadHeldMagazineLocation>(&asset.location))
        {
            hashInteger(hash, 13U); hashBytes(hash, held->raidId); hashBytes(hash, held->spaceId.value());
            hashInteger(hash, held->weaponAssetId); hashBytes(hash, held->actionId);
            hashInteger(hash, static_cast<std::uint32_t>(held->role));
        }
        else if (const auto *drop = std::get_if<RaidDroppedMagazineLocation>(&asset.location))
        {
            hashInteger(hash, 14U); hashBytes(hash, drop->raidId); hashBytes(hash, drop->spaceId.value());
            hashFloat(hash, drop->position.x); hashFloat(hash, drop->position.y);
        }
        else if (const auto *retained = std::get_if<RetainedRaidMagazineLocation>(&asset.location))
        {
            hashInteger(hash, 15U); hashInteger(hash, retained->weaponAssetId);
            hashInteger(hash, static_cast<std::uint32_t>(retained->role));
        }
        else if (const auto *drop = std::get_if<RaidDroppedBackpackLocation>(&asset.location))
        {
            hashInteger(hash, 20U);
            hashBytes(hash, drop->raidId);
            hashBytes(hash, drop->spaceId.value());
            hashFloat(hash, drop->position.x);
            hashFloat(hash, drop->position.y);
        }
        else if (const auto *drop = std::get_if<RaidDroppedBatteryLocation>(&asset.location))
        {
            hashInteger(hash, 12U); hashBytes(hash, drop->raidId); hashBytes(hash, drop->spaceId.value());
            hashFloat(hash, drop->position.x); hashFloat(hash, drop->position.y);
        }
        else if (const auto *battery = std::get_if<InstalledDeviceBatteryLocation>(&asset.location))
        {
            hashInteger(hash, 11U);
            hashInteger(hash, battery->deviceAssetId);
        }
        else if (const auto *component = std::get_if<InstalledWeaponComponentLocation>(&asset.location))
        {
            hashInteger(hash, 8U);
            hashInteger(hash, component->weaponAssetId);
        }
        else if (const auto *mount = std::get_if<InstalledHelmetDeviceLocation>(&asset.location))
        {
            hashInteger(hash, 19U);
            hashInteger(hash, mount->helmetAssetId);
        }
        else if (const auto *ground =
                     std::get_if<RaidGroundAssetLocation>(&asset.location))
        {
            hashInteger(hash, 3U);
            hashBytes(hash, ground->raidId);
            hashInteger(hash, ground->lootSlotIndex);
        }
        else if (const auto *corpse = std::get_if<RaidCorpseContainerAssetLocation>(&asset.location))
        {
            hashInteger(hash, 10U);
            hashBytes(hash, corpse->raidId);
            hashBytes(hash, corpse->spaceId.value());
            hashBytes(hash, corpse->sourceEnemyId);
            if (corpse->sourceKind == RaidCorpseSourceKind::FireSupport) hashBytes(hash, "fire-support-corpse-v1");
            if (corpse->sourceKind == RaidCorpseSourceKind::ArmedScavenger) hashBytes(hash, "armed-scavenger-corpse-v1");
            hashInteger(hash, corpse->deathPosition ? 1U : 0U);
            if (corpse->deathPosition) { hashFloat(hash, corpse->deathPosition->x); hashFloat(hash, corpse->deathPosition->y); }
        }
        else if (const auto *scene = std::get_if<RaidSceneContainerAssetLocation>(&asset.location))
        {
            hashInteger(hash, 9U);
            hashBytes(hash, scene->raidId);
            hashBytes(hash, scene->spaceId.value());
            hashFloat(hash, scene->position.x);
            hashFloat(hash, scene->position.y);
        }
        else if (const auto *service =
                     std::get_if<BaseServiceAssetLocation>(&asset.location))
        {
            hashInteger(hash, 5U);
            hashInteger(hash, service->jobId);
        }
        else if (const auto *baseGround =
                     std::get_if<BaseGroundAssetLocation>(&asset.location))
        {
            hashInteger(hash, 4U);
            hashBytes(hash, baseGround->baseSiteDefinitionId.value());
            if (!baseGround->townRoomId.empty()) hashBytes(hash,baseGround->townRoomId);
            hashFloat(hash, baseGround->position.x);
            hashFloat(hash, baseGround->position.y);
        }
        else if (const auto *lost =
                     std::get_if<LostRaidAssetLocation>(&asset.location))
        {
            hashInteger(hash, 6U);
            hashBytes(hash, lost->recordId);
            hashInteger(hash, static_cast<std::uint32_t>(lost->sourceSlot));
        }
        else
        {
            const auto &task =
                std::get<RecoveryTaskAssetLocation>(asset.location);
            hashInteger(hash, 7U);
            hashInteger(hash, task.taskId);
            hashInteger(hash, static_cast<std::uint32_t>(task.sourceSlot));
        }
    }
    if(profile.basePlayerEffects)
    {hashBytes(hash,"base-player-effects-v1");hashInteger(hash,basePlayerEffectsFingerprint(*profile.basePlayerEffects));}
    if(profile.baseReloadRecovery)
    {
        const auto &r=*profile.baseReloadRecovery;
        hashBytes(hash,"base-reload-recovery-v1");hashInteger(hash,static_cast<std::uint32_t>(r.activity.activity));
        hashBytes(hash,r.activity.baseSiteDefinitionId.value());hashBytes(hash,r.activity.activityId);
        hashInteger(hash,r.weaponAssetId);hashInteger(hash,r.newMagazineAssetId);hashInteger(hash,r.oldMagazineAssetId.value_or(0));hashBytes(hash,r.actionId);
        const auto placement=[&](const StoredAssetLocation &p,ItemOrientation orientation){
            hashInteger(hash,static_cast<std::uint32_t>(p.container.kind));hashInteger(hash,p.container.ownerAssetId);
            hashInteger(hash,p.container.compartmentIndex);hashInteger(hash,p.origin.x);hashInteger(hash,p.origin.y);
            hashInteger(hash,static_cast<std::uint32_t>(orientation));};
        placement(r.newSource,r.newSourceOrientation);hashInteger(hash,r.oldReturn.has_value()?1U:0U);
        if(r.oldReturn)placement(*r.oldReturn,r.oldReturnOrientation);
        hashInteger(hash,static_cast<std::uint32_t>(r.kind));hashInteger(hash,static_cast<std::uint32_t>(r.source));
    }
    if(!profile.baseCorpses.empty())
    {
        hashBytes(hash,"base-empty-corpses-v1");
        for(const auto &c:profile.baseCorpses)
        {
            hashBytes(hash,c.corpseId);hashInteger(hash,static_cast<std::uint32_t>(c.activity.activity));
            hashBytes(hash,c.activity.baseSiteDefinitionId.value());hashBytes(hash,c.activity.activityId);
            hashInteger(hash,c.sourceEnemyId);hashInteger(hash,c.cycleIndex);
            hashFloat(hash,c.position.x);hashFloat(hash,c.position.y);hashFloat(hash,c.size.x);hashFloat(hash,c.size.y);
        }
    }
    for (const std::string &transaction : profile.committedTransactions)
    {
        hashBytes(hash, transaction);
    }
    for (const std::string &settlement : profile.committedSettlements)
    {
        hashBytes(hash, settlement);
    }
    for (const RescueDefinitionId &rescue : profile.committedRescues)
    {
        hashBytes(hash, rescue.value());
    }
    if (profile.nightRendezvousUnlocked)
        hashBytes(hash, "raid-night-rendezvous-unlocked-v1");
    if (const auto &replacement = profile.fireSupportReplacement)
    {
        hashBytes(hash, "fire-support-replacement-v1");
        hashBytes(hash, replacement->deathSettlementId);
        hashInteger(hash, replacement->readyWorldMinute);
    }
    // Empty migrated archives preserve historical fingerprint-seeded events.
    if (!profile.raidExtractionPermissions.empty())
    {
        hashBytes(hash, "raid-extraction-permissions-1");
        for (const auto &id : profile.raidExtractionPermissions) hashBytes(hash, id.value());
    }
    if (profile.pendingRaid.has_value())
    {
        const PendingRaidSnapshot &raid = *profile.pendingRaid;
        if (raid.credentialExtraction)
        {
            const auto &snapshot = *raid.credentialExtraction;
            const auto &definition = snapshot.definition;
            hashBytes(hash, snapshot.rulesVersion);
            hashBytes(hash, definition.permissionId.value());
            hashBytes(hash, definition.investigationPointId);
            hashBytes(hash, definition.investigationSpaceId.value());
            hashFloat(hash, definition.investigationPoint.x);
            hashFloat(hash, definition.investigationPoint.y);
            hashFloat(hash, definition.investigationRadius);
            hashFloat(hash, definition.investigationDurationSeconds);
            hashFloat(hash, definition.extractionPoint.position.x);
            hashFloat(hash, definition.extractionPoint.position.y);
            hashFloat(hash, definition.extractionPoint.size.x);
            hashFloat(hash, definition.extractionPoint.size.y);
            hashFloat(hash, definition.extractionDurationSeconds);
            hashInteger(hash, snapshot.unlockedAtDeploy ? 1U : 0U);
            hashInteger(hash, snapshot.investigationCompleted ? 1U : 0U);
        }
        if (raid.startingAssets)
        {
            ProfileState baseline;
            baseline.stashLayoutVersion = profile.stashLayoutVersion;
            baseline.chestRigLayoutVersion = profile.chestRigLayoutVersion;
            baseline.assets = *raid.startingAssets;
            hashInteger(hash, profileStateFingerprint(baseline));
        }
        hashBytes(hash, raid.raidId);
        hashBytes(hash, raid.settlementId);
        hashBytes(hash, raid.rulesVersion);
        if (raid.firstBatchItemSources) hashBytes(hash, "gunsmith-first-batch-v1");
        if (raid.backpackRecoveryEnabled) hashBytes(hash, "raid-backpack-recovery-v1");
        if (raid.freightBreachEnabled) hashBytes(hash, "raid-freight-breach-route-v1");
        if (raid.hospitalMedicalReserveEnabled) hashBytes(hash, "hospital-medical-reserve-v1");
        if (raid.hospitalNightVisionLoot) hashBytes(hash, "hospital-night-vision-loot-v1");
        if (raid.freightKeyLootSlotId)
        {
            hashBytes(hash, "freight-key-loot-v1");
            hashBytes(hash, *raid.freightKeyLootSlotId);
        }
        if (raid.sealedFreightCrate)
        {
            hashBytes(hash, "sealed-freight-crate-v1");
            hashInteger(hash, raid.sealedFreightCrate->containerAssetId);
            hashInteger(hash, raid.sealedFreightCrate->unlocked ? 1U : 0U);
        }
        if (raid.fuelExtractionLootAssetId)
        {
            hashBytes(hash, "fuel-extraction-loot-v1");
            hashInteger(hash, *raid.fuelExtractionLootAssetId);
        }
        hashBytes(hash, raid.mapDefinitionId.value());
        hashInteger(hash, raid.seed);
        hashBytes(hash, raid.spawnExtractionPairId);
        hashBytes(hash, raid.enemyDeploymentId.value());
        hashFloat(hash, raid.playerSpawn.x);
        hashFloat(hash, raid.playerSpawn.y);
        hashFloat(hash, raid.extractionPoint.position.x);
        hashFloat(hash, raid.extractionPoint.position.y);
        hashFloat(hash, raid.extractionPoint.size.x);
        hashFloat(hash, raid.extractionPoint.size.y);
        hashInteger(hash, raid.spatialLayout.layoutVersion);
        hashInteger(hash, raid.spatialLayout.generationAttempt);
        hashInteger(hash, raid.spatialLayout.layoutHash);
        hashInteger(hash, raid.spatialLayout.usedFallback ? 1U : 0U);
        hashInteger(hash, static_cast<std::uint32_t>(
            raid.spatialLayout.fallbackReason));
        for (const RaidDistrictSnapshot &district :
             raid.spatialLayout.districts)
        {
            hashInteger(hash, district.instanceId);
            hashBytes(hash, district.definitionId);
            hashBytes(hash, district.displayName);
            hashInteger(hash, static_cast<std::uint32_t>(district.kind));
            hashFloat(hash, district.labelPosition.x);
            hashFloat(hash, district.labelPosition.y);
            for (const RaidGridSpan &span : district.cells)
            {
                hashInteger(hash, span.row);
                hashInteger(hash, span.firstColumn);
                hashInteger(hash, span.length);
            }
        }
        for (const RaidTerrainSpan &span : raid.spatialLayout.terrainSpans)
        {
            hashInteger(hash, span.row);
            hashInteger(hash, span.firstColumn);
            hashInteger(hash, span.length);
            hashInteger(hash, static_cast<std::uint32_t>(span.kind));
        }
        for (const RaidOutdoorRoadCell &road : raid.spatialLayout.roadCells)
        {
            hashInteger(hash, road.column);
            hashInteger(hash, road.row);
            hashInteger(hash, static_cast<std::uint32_t>(road.kind));
        }
        for (const ContentRect &blocker :
             raid.spatialLayout.ballisticBlockers)
        {
            hashFloat(hash, blocker.position.x);
            hashFloat(hash, blocker.position.y);
            hashFloat(hash, blocker.size.x);
            hashFloat(hash, blocker.size.y);
        }
        for (const RaidOutdoorPropSnapshot &prop : raid.spatialLayout.props)
        {
            hashInteger(hash, prop.instanceId);
            hashInteger(hash, static_cast<std::uint32_t>(prop.kind));
            hashInteger(hash, static_cast<std::uint32_t>(prop.state));
            hashFloat(hash, prop.bounds.position.x);
            hashFloat(hash, prop.bounds.position.y);
            hashFloat(hash, prop.bounds.size.x);
            hashFloat(hash, prop.bounds.size.y);
            hashInteger(hash, prop.quarterTurns);
            hashInteger(hash, prop.collidable ? 1U : 0U);
        }
        for (const RaidAnchorPlacementSnapshot &placement :
             raid.spatialLayout.anchorPlacements)
        {
            hashBytes(hash, placement.id);
            hashInteger(hash, static_cast<std::uint32_t>(placement.kind));
            hashFloat(hash, placement.bounds.position.x);
            hashFloat(hash, placement.bounds.position.y);
            hashFloat(hash, placement.bounds.size.x);
            hashFloat(hash, placement.bounds.size.y);
            hashInteger(hash, placement.districtInstanceId);
        }
        for (const RaidLandmarkPlacementSnapshot &landmark :
             raid.spatialLayout.landmarks)
        {
            hashBytes(hash, landmark.definitionId);
            hashBytes(hash, landmark.displayName);
            hashFloat(hash, landmark.bounds.position.x);
            hashFloat(hash, landmark.bounds.position.y);
            hashFloat(hash, landmark.bounds.size.x);
            hashFloat(hash, landmark.bounds.size.y);
            hashInteger(hash, landmark.districtInstanceId);
            for (const ContentRect &structure : landmark.structures)
            {
                hashFloat(hash, structure.position.x);
                hashFloat(hash, structure.position.y);
                hashFloat(hash, structure.size.x);
                hashFloat(hash, structure.size.y);
            }
            for (Vec2 socket : landmark.roadSockets)
            {
                hashFloat(hash, socket.x);
                hashFloat(hash, socket.y);
            }
        }
        if (raid.fieldClueCache)
        {
            hashBytes(hash, "field-clue-cache");
            hashInteger(hash, raid.fieldClueCache->rewardAssetId);
            if (raid.fieldClueCache->decodedDocumentId) hashInteger(hash, *raid.fieldClueCache->decodedDocumentId);
        }
        for (const auto &barrel : raid.volatileBarrels)
        {
            hashInteger(hash, barrel.id);
            hashFloat(hash, barrel.center.x);
            hashFloat(hash, barrel.center.y);
        }
        for (const auto &scavenger : raid.armedScavengers)
        {
            hashBytes(hash, scavenger.sourceEnemyId);
            hashInteger(hash, scavenger.corpseAssetId);
            hashInteger(hash, scavenger.pistolAssetId);
            hashInteger(hash, scavenger.firstMagazineId);
            hashInteger(hash, scavenger.secondMagazineId);
            if (scavenger.retreatPoint)
            {
                hashBytes(hash, "scavenger-retreat");
                hashFloat(hash, scavenger.retreatPoint->x);
                hashFloat(hash, scavenger.retreatPoint->y);
                hashInteger(hash, scavenger.escaped ? 1U : 0U);
            }
        }
        for (const RaidEnemySnapshot &enemy : raid.enemies)
        {
            hashFloat(hash, enemy.position.x);
            hashFloat(hash, enemy.position.y);
            hashFloat(hash, enemy.size.x);
            hashFloat(hash, enemy.size.y);
            hashInteger(hash, enemy.maximumHealth);
            hashBytes(hash, enemy.spaceId.value());
            hashBytes(hash, enemy.encounterGroupInstanceId);
            hashBytes(hash, enemy.sourceEnemyId);
            if (enemy.torsoArmor) {
                hashBytes(hash, "torso-armor");
                hashInteger(hash, enemy.torsoArmor->protectionRequirement);
                hashInteger(hash, enemy.torsoArmor->durability);
                hashInteger(hash, enemy.torsoArmor->durabilityLossBasisPoints);
            }
            if (enemy.variant)
            {
                hashBytes(hash, "frozen-enemy-variant-v1");
                hashBytes(hash, enemyVariantDefinitionId(enemy.variant->kind));
                hashFloat(hash, enemy.variant->movement.normalMoveSpeed);
                hashInteger(hash, static_cast<std::uint32_t>(enemy.variant->movement.visiblePursuitMoveSpeed.has_value()));
                if (enemy.variant->movement.visiblePursuitMoveSpeed)
                    hashFloat(hash, *enemy.variant->movement.visiblePursuitMoveSpeed);
                hashInteger(hash, enemy.variant->movement.attackProfileVersion);
            }
        }
        for (const RaidEncounterGroupSnapshot &group : raid.encounterGroups)
        {
            hashBytes(hash, group.instanceId);
            hashBytes(hash, group.definitionId);
            hashInteger(hash, static_cast<std::uint32_t>(group.kind));
            hashBytes(hash, group.spaceId.value());
            hashFloat(hash, group.homePosition.x);
            hashFloat(hash, group.homePosition.y);
            for (Vec2 point : group.patrolPoints)
            {
                hashFloat(hash, point.x);
                hashFloat(hash, point.y);
            }
            for (std::uint32_t memberIndex : group.memberEnemyIndices)
                hashInteger(hash, memberIndex);
            hashFloat(hash, group.activationDistance);
        }
        if (raid.highRiskCrisis.has_value())
        {
            const RaidHighRiskCrisisSnapshot &crisis =
                *raid.highRiskCrisis;
            hashBytes(hash, crisis.definitionId);
            hashBytes(hash, crisis.displayName);
            hashBytes(hash, crisis.warning);
            hashInteger(hash, crisis.districtInstanceId);
            hashBytes(hash, crisis.resourcePointInstanceId);
            hashFloat(hash, crisis.focusArea.position.x);
            hashFloat(hash, crisis.focusArea.position.y);
            hashFloat(hash, crisis.focusArea.size.x);
            hashFloat(hash, crisis.focusArea.size.y);
            hashFloat(hash, crisis.initialWaveDelaySeconds);
            hashFloat(hash, crisis.waveIntervalSeconds);
            hashInteger(hash, crisis.waveSize);
            hashInteger(hash, crisis.activeEnemyCap);
            hashBytes(hash, crisis.advancedLootTableId.value());
            for (const RaidHighRiskPressureSpawnSnapshot &spawn :
                 crisis.pressureSpawns)
            {
                hashBytes(hash, spawn.anchorId);
                hashFloat(hash, spawn.position.x);
                hashFloat(hash, spawn.position.y);
                hashFloat(hash, spawn.size.x);
                hashFloat(hash, spawn.size.y);
                hashInteger(hash, spawn.maximumHealth);
            }
            if (const auto &blockade = crisis.roadBlockade)
            {
                hashBytes(hash, "road_blockade");
                hashFloat(hash, blockade->bounds.position.x);
                hashFloat(hash, blockade->bounds.position.y);
                hashFloat(hash, blockade->bounds.size.x);
                hashFloat(hash, blockade->bounds.size.y);
                hashFloat(hash, blockade->routeEntry.x);
                hashFloat(hash, blockade->routeEntry.y);
                hashFloat(hash, blockade->routeExit.x);
                hashFloat(hash, blockade->routeExit.y);
                hashFloat(hash, blockade->detourExtraDistance);
                for (const auto point : blockade->detourCorners)
                {
                    hashFloat(hash, point.x);
                    hashFloat(hash, point.y);
                }
            }
        }
        for (const RaidLootSnapshot &loot : raid.loot)
        {
            hashInteger(hash, loot.assetId);
            hashBytes(hash, loot.definitionId.value());
            hashInteger(hash, loot.quantity);
            hashInteger(hash, loot.slotIndex);
            hashFloat(hash, loot.position.x);
            hashFloat(hash, loot.position.y);
            hashInteger(hash, loot.requiresHighRisk ? 1U : 0U);
            hashInteger(hash, loot.collected ? 1U : 0U);
            hashBytes(hash, loot.spaceId.value());
            hashBytes(hash, loot.resourcePointInstanceId);
            hashInteger(hash, loot.resourcePointSlotIndex);
            hashInteger(hash, loot.sceneContainerAssetId);
            hashInteger(hash, loot.corpseContainerAssetId);
        }
        for (const RaidInteriorSnapshot &interior : raid.interiors)
        {
            hashBytes(hash, interior.id.value());
            hashBytes(hash, interior.displayName);
            hashInteger(hash, interior.layoutKnown ? 1U : 0U);
            hashFloat(hash, interior.worldSize.x);
            hashFloat(hash, interior.worldSize.y);
            hashFloat(hash, interior.exteriorEntrance.position.x);
            hashFloat(hash, interior.exteriorEntrance.position.y);
            hashFloat(hash, interior.exteriorEntrance.size.x);
            hashFloat(hash, interior.exteriorEntrance.size.y);
            hashFloat(hash, interior.exteriorReturn.x);
            hashFloat(hash, interior.exteriorReturn.y);
            hashFloat(hash, interior.interiorSpawn.x);
            hashFloat(hash, interior.interiorSpawn.y);
            hashFloat(hash, interior.interiorExit.position.x);
            hashFloat(hash, interior.interiorExit.position.y);
            hashFloat(hash, interior.interiorExit.size.x);
            hashFloat(hash, interior.interiorExit.size.y);
            for (const ContentRect &blocker : interior.ballisticBlockers)
            {
                hashFloat(hash, blocker.position.x);
                hashFloat(hash, blocker.position.y);
                hashFloat(hash, blocker.size.x);
                hashFloat(hash, blocker.size.y);
            }
        }
        for (AssetInstanceId root : raid.carriedRootAssetIds)
        {
            hashInteger(hash, root);
        }
        const auto hashRescue = [&](const RaidRescueSnapshot &rescue)
        {
            hashBytes(hash, rescue.definitionId.value());
            hashInteger(hash, static_cast<std::uint32_t>(rescue.subjectKind));
            hashFloat(hash, rescue.transferPoint.position.x);
            hashFloat(hash, rescue.transferPoint.position.y);
            hashFloat(hash, rescue.transferPoint.size.x);
            hashFloat(hash, rescue.transferPoint.size.y);
            hashFloat(hash, rescue.interactionDurationSeconds);
            hashInteger(hash, rescue.ordinaryResidentCount);
            hashInteger(hash, rescue.injuredResidentCount);
            hashInteger(hash, static_cast<std::uint32_t>(rescue.profession));
            hashInteger(hash, rescue.secured ? 1U : 0U);
            if (rescue.escortStart)
            {
                hashBytes(hash, "hospital-survivor-escort");
                hashFloat(hash, rescue.escortStart->x);
                hashFloat(hash, rescue.escortStart->y);
            }
        };
        if (raid.rescue)
            hashRescue(*raid.rescue);
        if (raid.fireSupportReplacementSource)
        {
            hashBytes(hash, "fire-support-replacement-rescue-v1");
            hashBytes(hash, *raid.fireSupportReplacementSource);
        }
        if (const auto &support = raid.fireSupport)
        {
            hashBytes(hash, "fire-support-loans-v1");
            hashInteger(hash, support->containerAssetId);
            const auto hashLoan = [&](const RaidFireSupportLoan &loan) {
                hashInteger(hash, loan.assetId);
                hashInteger(hash, loan.returnOrigin.x);
                hashInteger(hash, loan.returnOrigin.y);
                hashInteger(hash, static_cast<std::uint32_t>(loan.originalOrientation));
            };
            hashLoan(support->rifle);
            hashInteger(hash, support->spareMagazine ? 1U : 0U);
            if (support->spareMagazine) hashLoan(*support->spareMagazine);
        }
        if (raid.nightRendezvous)
        {
            hashBytes(hash, "raid-night-rendezvous-v1");
            hashRescue(*raid.nightRendezvous);
        }
        if (raid.selfRecovery.has_value())
        {
            const RaidSelfRecoverySnapshot &recovery = *raid.selfRecovery;
            hashBytes(hash, recovery.sourceRecord.recordId);
            hashBytes(hash, recovery.sourceRecord.raidId);
            hashBytes(hash, recovery.sourceRecord.settlementId);
            hashBytes(hash, recovery.sourceRecord.mapDefinitionId.value());
            hashBytes(hash, recovery.sourceRecord.difficulty);
            hashInteger(hash, static_cast<std::uint32_t>(
                recovery.sourceRecord.outcome));
            hashInteger(hash, recovery.sourceRecord.createdWorldMinute);
            hashInteger(hash,
                recovery.sourceRecord.subsequentRaidSettlementCount);
            if (recovery.sourceRecord.kind == LostRaidRecordKind::FireSupport) hashBytes(hash, "fire-support-loss-v1");
            if (recovery.sourceRecord.kind == LostRaidRecordKind::SpecialistSupport || recovery.sourceRecord.kind == LostRaidRecordKind::SpecialistSniper)
                hashInteger(hash, static_cast<unsigned>(recovery.sourceRecord.kind));
            hashFloat(hash, recovery.cachePosition.x);
            hashFloat(hash, recovery.cachePosition.y);
            hashFloat(hash, recovery.interactionDurationSeconds);
            hashInteger(hash, recovery.opened ? 1U : 0U);
            for (const RaidSelfRecoveryRootSnapshot &root : recovery.roots)
            {
                hashInteger(hash, root.assetId);
                hashInteger(hash, static_cast<std::uint32_t>(root.sourceSlot));
                hashInteger(hash, root.lootSlotIndex);
                hashFloat(hash, root.position.x);
                hashFloat(hash, root.position.y);
            }
            if (recovery.pursuit)
            {
                const auto &pursuit = *recovery.pursuit;
                hashBytes(hash, "lost_weapon_pursuit");
                const auto hashPoint = [&](Vec2 point)
                {
                    hashFloat(hash, point.x);
                    hashFloat(hash, point.y);
                };
                hashPoint(pursuit.carrierSpawn);
                for (const Vec2 point : pursuit.patrolPoints)
                    hashPoint(point);
                hashPoint(pursuit.searchArea.position);
                hashPoint(pursuit.searchArea.size);
                hashPoint(pursuit.fallbackSearchPosition);
                hashInteger(hash, pursuit.corpseAssetId);
                hashInteger(hash, pursuit.deathPosition ? 1U : 0U);
                if (pursuit.deathPosition)
                    hashPoint(*pursuit.deathPosition);
                hashInteger(hash, pursuit.claimed ? 1U : 0U);
            }
        }
        if (raid.outpostRestoration.has_value())
        {
            hashBytes(
                hash,
                raid.outpostRestoration->outpostDefinitionId.value());
            hashInteger(
                hash,
                raid.outpostRestoration->objectiveSecured ? 1U : 0U);
        }
        if (raid.baseSiteClearance.has_value())
        {
            hashBytes(
                hash,
                raid.baseSiteClearance->baseSiteDefinitionId.value());
            hashInteger(
                hash,
                raid.baseSiteClearance->objectiveSecured ? 1U : 0U);
        }
        hashInteger(hash, raid.startingHealth);
        hashInteger(hash, static_cast<std::uint32_t>(
            raid.startingMedicalStatus.bleeding));
        hashInteger(hash, raid.startingMedicalStatus.lightBleedingRemainingMs);
        hashInteger(hash, raid.startingMedicalStatus.bleedingDamageRemainingMs);
        hashInteger(hash, raid.startingMedicalStatus.painkillerRemainingMs);
        hashInteger(hash, raid.startingMedicalStatus.painScreamRemainingMs);
        if (raid.startingMedicalStatus.legFractured) hashBytes(hash, "leg-fracture-v1");
        for (bool selected : raid.intelligence.selected)
        {
            hashInteger(hash, static_cast<std::uint32_t>(selected));
        }
        if (raid.fieldIntelligenceTrade)
        {
            const auto &trade = *raid.fieldIntelligenceTrade;
            hashBytes(hash, "field-intelligence-trade");
            hashFloat(hash, trade.position.x);
            hashFloat(hash, trade.position.y);
            hashInteger(hash, static_cast<std::uint32_t>(trade.extraCategory));
            hashInteger(hash, trade.balance);
            hashInteger(hash, trade.fileSold ? 1U : 0U);
            hashInteger(hash, trade.frontierTransportPurchased ? 1U : 0U);
            hashInteger(hash, trade.transportPurchased ? 1U : 0U);
            hashInteger(hash, trade.extraPurchased ? 1U : 0U);
            if (trade.hasBarteredOffer())
            {
                hashBytes(hash, "riverside-barter");
                for (const bool exchanged : trade.bartered)
                    hashInteger(hash, exchanged ? 1U : 0U);
            }
        }
        hashInteger(hash, raid.travel.outboundMinutes);
        hashInteger(hash, raid.travel.returnMinutes);
        hashInteger(hash, raid.travel.failureRegroupMinutes);
        hashInteger(hash,
                    raid.travel.startingWorldClock.elapsedWorldMinutes);
        for (const auto &[mapId, counts] :
             raid.travel.startingRaidIntelligence.counts)
        {
            hashBytes(hash, mapId.value());
            for (std::uint32_t count : counts)
            {
                hashInteger(hash, count);
            }
        }
        for (const RegionRouteDefinitionId &routeId :
             raid.travel.routeIds)
        {
            hashBytes(hash, routeId.value());
        }
        hashBytes(
            hash,
            raid.travel.startingRegionalOperations.activeBaseNodeId.value());
        hashBytes(
            hash,
            raid.travel.startingRegionalOperations.technologyCore.instanceId);
        hashBytes(
            hash,
            raid.travel.startingRegionalOperations.technologyCore
                .baseSiteDefinitionId.value());
        for (const auto &[siteId, state] :
             raid.travel.startingRegionalOperations.baseSites)
        {
            hashBytes(hash, siteId.value());
            hashInteger(hash, state.unlocked ? 1U : 0U);
            hashInteger(hash, state.uniqueFeatureRepaired ? 1U : 0U);
        }
        for (const auto &[outpostId, state] :
             raid.travel.startingRegionalOperations.outposts)
        {
            hashBytes(hash, outpostId.value());
            hashInteger(hash, state.unlocked ? 1U : 0U);
            hashInteger(hash, state.established ? 1U : 0U);
            hashInteger(hash, state.disrupted ? 1U : 0U);
            for (std::uint32_t count : state.assignedStaff)
            {
                hashInteger(hash, count);
            }
            hashInteger(hash, state.shortcutOperationsSinceRestoration);
        }
        if (raid.basePerimeterSweep.has_value())
        {
            hashBytes(
                hash,
                raid.basePerimeterSweep->baseSiteDefinitionId.value());
            hashInteger(
                hash,
                raid.basePerimeterSweep->threatReductionUnits);
            hashInteger(
                hash,
                raid.basePerimeterSweep->objectiveSecured ? 1U : 0U);
        }
        hashInteger(hash, raid.travel.startingBaseSiege.raidThreatUnits);
        hashInteger(
            hash, raid.travel.startingBaseSiege.populationThreatUnits);
        hashInteger(hash, raid.travel.startingBaseSiege.siteThreatUnits);
        hashInteger(hash, raid.travel.startingBaseSiege.resolvedDayCount);
        hashInteger(hash, raid.travel.startingBaseSiege.safeUntilWorldMinute);
        hashInteger(
            hash, raid.travel.startingBaseSiege.warningActive ? 1U : 0U);
        hashInteger(
            hash, raid.travel.startingBaseSiege.warningRemainingSeconds);
        hashInteger(hash, raid.travel.startingBaseSiege.siegeSequence);
        hashInteger(
            hash,
            raid.travel.startingBaseSiege.autoDefensePresetSaved ? 1U : 0U);
        hashInteger(hash, static_cast<std::uint32_t>(
            raid.travel.startingBaseSiege.lastOutcome));
        hashInteger(hash, raid.travel.startingBaseSiege.lastSecuritySpent);
        hashInteger(hash, raid.travel.startingBaseSiege.lastPopulationLost);
        hashInteger(hash, raid.travel.startingBaseSiege.lastResolvedSequence);
        hashInteger(hash, raid.travel.startingBaseResources.pool.food);
        hashInteger(hash, raid.travel.startingBaseResources.pool.hygiene);
        hashInteger(hash, raid.travel.startingBaseResources.pool.morale);
        hashInteger(hash, raid.travel.startingBaseResources.pool.security);
        hashInteger(hash,
                    raid.travel.startingBaseResources.lastShortfall.food);
        hashInteger(hash,
                    raid.travel.startingBaseResources.lastShortfall.hygiene);
        hashInteger(hash,
                    raid.travel.startingBaseResources.lastShortfall.morale);
        hashInteger(hash,
                    raid.travel.startingBaseResources.lastShortfall.security);
        hashInteger(hash,
                    raid.travel.startingBaseResources
                        .resolvedDemandCycleCount);
        hashInteger(hash, raid.travel.startingBasePriority.cycleIndex);
        hashInteger(hash,
                    raid.travel.startingBasePriority.frozenPopulation);
        for (const BasePriorityWishState &wish :
             raid.travel.startingBasePriority.wishes)
        {
            hashBytes(hash, wish.definitionId.value());
            hashInteger(hash, wish.fulfilled ? 1U : 0U);
        }
        hashInteger(hash,
                    raid.travel.startingBasePriority.missedCycleCount);
        hashInteger(hash,
                    raid.travel.startingBasePriority.migratedLegacyCycle
                        ? 1U : 0U);
        hashInteger(hash, static_cast<std::uint32_t>(
            raid.travel.startingBaseMorale.tier));
        hashInteger(hash, static_cast<std::uint32_t>(
            raid.travel.startingBaseMorale.trend));
        hashInteger(hash, raid.travel.startingBaseMorale.resolvedDayCount);
        hashInteger(hash, raid.travel.startingBaseMorale.consecutiveLowDays);
        hashInteger(hash, raid.travel.startingBaseMorale.supportedRecoveryDays);
        hashInteger(hash,
                    raid.travel.startingBaseMorale.pendingFulfilledWishCount);
        hashInteger(hash,
                    raid.travel.startingBaseMorale.pendingMissedWishCount);
        hashInteger(hash,
                    raid.travel.startingBaseMorale.pendingPositiveEventCount);
        hashInteger(hash,
                    raid.travel.startingBaseMorale.pendingNegativeEventCount);
        hashInteger(hash,
                    raid.travel.startingBaseMorale.lastLedger.dayIndex);
        hashInteger(hash,
                    raid.travel.startingBaseMorale.lastLedger
                        .resourceShortfall.food);
        hashInteger(hash,
                    raid.travel.startingBaseMorale.lastLedger
                        .resourceShortfall.hygiene);
        hashInteger(hash,
                    raid.travel.startingBaseMorale.lastLedger
                        .resourceShortfall.morale);
        hashInteger(hash,
                    raid.travel.startingBaseMorale.lastLedger
                        .resourceShortfall.security);
        hashInteger(hash,
                    raid.travel.startingBaseMorale.lastLedger.bedShortfall);
        hashInteger(hash,
                    raid.travel.startingBaseMorale.lastLedger
                        .fulfilledWishCount);
        hashInteger(hash,
                    raid.travel.startingBaseMorale.lastLedger
                        .missedWishCount);
        hashInteger(hash,
                    raid.travel.startingBaseMorale.lastLedger
                        .positiveEventCount);
        hashInteger(hash,
                    raid.travel.startingBaseMorale.lastLedger
                        .negativeEventCount);
        hashInteger(hash,
                    raid.travel.startingBaseMorale.lastLedger.netScore);
        if (raid.travel.startingBaseMorale.lastLedger.rationPolicyLimited)
            hashBytes(hash, "starting-ration-cap");
        hashBytes(hash,
                  raid.travel.startingBaseCommunityEvent.definitionId.value());
        hashInteger(hash, raid.travel.startingBaseCommunityEvent.cycleIndex);
        hashInteger(hash,
                    raid.travel.startingBaseConstruction.materialUnits);
        hashInteger(hash,
                    raid.travel.startingBaseConstruction.dormitoryLevel);
        hashInteger(hash,
                    raid.travel.startingBaseConstruction.kitchenWaterLevel);
        hashInteger(hash,
                    raid.travel.startingBaseConstruction.workshopLevel);
        hashInteger(hash,
                    raid.travel.startingBaseConstruction.medicalLevel);
        for (const auto &[definitionId, placement] :
             raid.travel.startingBaseConstruction.facilities)
        {
            hashBytes(hash, definitionId.value());
            hashInteger(hash, static_cast<std::uint32_t>(placement));
        }
        for (const auto &[definitionId, reserveStarted] : raid.travel
                 .startingBaseConstruction
                 .facilityReserveStartedWorldMinutes)
        {
            hashBytes(hash, definitionId.value());
            hashInteger(hash, reserveStarted);
        }
        hashInteger(hash,
                    raid.travel.startingBaseWorkforce.workshopWorker.has_value()
                        ? 1U
                        : 0U);
        if (raid.travel.startingBaseWorkforce.workshopWorker.has_value())
        {
            hashInteger(hash, static_cast<std::uint32_t>(
                *raid.travel.startingBaseWorkforce.workshopWorker));
        }
        hashInteger(hash,
                    raid.travel.startingBaseWorkforce.medicalWorker.has_value()
                        ? 1U
                        : 0U);
        if (raid.travel.startingBaseWorkforce.medicalWorker.has_value())
        {
            hashInteger(hash, static_cast<std::uint32_t>(
                *raid.travel.startingBaseWorkforce.medicalWorker));
        }
        if (raid.travel.startingBaseConstruction.activeProject.has_value())
        {
            const ActiveBaseConstructionProject &project =
                *raid.travel.startingBaseConstruction.activeProject;
            hashBytes(hash, project.definitionId.value());
            hashInteger(hash, project.lockedMaterialUnits);
            hashInteger(hash, project.committedWorkers);
            hashInteger(hash, project.startedWorldMinute);
            hashInteger(hash, project.completionWorldMinute);
        }
        hashInteger(hash, raid.travel.startingBedCapacity);
        hashInteger(hash, raid.travel.startingInjuredResidents);
        for (std::uint32_t count :
             raid.travel.startingInjuredByProfession)
        {
            hashInteger(hash, count);
        }
        if (raid.travel.startingResidentMedical.activeTreatment.has_value())
        {
            const ActiveResidentTreatment &treatment =
                *raid.travel.startingResidentMedical.activeTreatment;
            hashInteger(hash, treatment.jobId);
            hashInteger(hash, treatment.startedWorldMinute);
            hashInteger(hash, treatment.completionWorldMinute);
            hashInteger(hash, treatment.consumedContribution);
            if (treatment.usesMedicalReserve)
                hashBytes(hash, "resident-treatment-medical-reserve-v1");
            hashInteger(hash, static_cast<std::uint32_t>(
                treatment.patientProfession));
            hashInteger(hash, static_cast<std::uint32_t>(
                treatment.workerProfession));
            if (treatment.emergencyPowerBonusMinutes)
            {
                hashBytes(hash, "base-medical-power-bonus-v1");
                hashInteger(hash, treatment.emergencyPowerBonusMinutes);
            }
        }
        if (raid.travel.startingEmergencyPower)
            hashEmergencyPower(hash, *raid.travel.startingEmergencyPower);
        if (raid.travel.startingManufacturingPowerBonusMinutes)
        {
            hashBytes(hash, "base-workshop-power-bonus-v1");
            hashInteger(hash, raid.travel.startingManufacturingPowerBonusMinutes);
        }
    }
    if (profile.lastRaidResult.has_value())
    {
        if (const auto &support = profile.lastRaidResult->fireSupport)
        {
            hashBytes(hash, "fire-support-result-v1");
            hashInteger(hash, support->died ? 1U : 0U);
            hashInteger(hash, support->returnedLoanCount);
            hashBytes(hash, support->lostRecordId.value_or(""));
        }
        if (profile.lastRaidResult->fuelExtractionPaid)
            hashBytes(hash, "fuel-extraction-paid-v1");
        for (const auto &id : profile.lastRaidResult->unlockedExtractionPermissions)
            hashBytes(hash, id.value());
        hashBytes(hash, profile.lastRaidResult->settlementId);
        hashInteger(hash, static_cast<std::uint32_t>(
            profile.lastRaidResult->outcome));
        for (const ItemDefinitionId &id :
             profile.lastRaidResult->returnedItemDefinitionIds)
        {
            hashBytes(hash, id.value());
        }
        hashInteger(hash, profile.lastRaidResult->currencyDelta);
        hashInteger(hash, profile.lastRaidResult->travelMinutesApplied);
        hashInteger(hash, profile.lastRaidResult->rescuedOrdinaryResidents);
        hashInteger(hash, profile.lastRaidResult->rescuedInjuredResidents);
        hashBytes(hash,
                  profile.lastRaidResult->lostRaidRecordId.value_or(""));
        hashInteger(
            hash,
            profile.lastRaidResult->baseThreatReducedUnits);
    }
    for (const auto &[role, member] : profile.squadRoster) {
        hashBytes(hash, "squad-resident-v1");
        hashInteger(hash, static_cast<unsigned>(role));
        hashInteger(hash, static_cast<unsigned>(member.status));
        hashInteger(hash, member.replacementReadyMinute);
        hashInteger(hash, member.generation);
    }
    const auto hashPatient = [&](const BaseResidentMedicalState &medical) {
        if (medical.activeTreatment && medical.activeTreatment->squadPatient) {
            hashBytes(hash, "squad-patient-v1");
            hashInteger(hash, static_cast<unsigned>(*medical.activeTreatment->squadPatient));
        }
    };
    hashPatient(profile.residentMedical);
    if (const auto &raid = profile.pendingRaid) {
        hashPatient(raid->travel.startingResidentMedical);
        if (raid->specialistRescue) {
            hashBytes(hash, "specialist-rescue-v1");
            hashInteger(hash, static_cast<unsigned>(*raid->specialistRescue));
        }
        for (auto role : raid->squadOrder) {
            hashBytes(hash, "squad-slot-v1");
            hashInteger(hash, static_cast<unsigned>(role));
        }
        const auto hashLoan = [&](const RaidFireSupportLoan &loan) {
            hashInteger(hash, loan.assetId);
            hashInteger(hash, loan.returnOrigin.x);
            hashInteger(hash, loan.returnOrigin.y);
            hashInteger(hash, static_cast<unsigned>(loan.originalOrientation));
        };
        if (raid->fireSupportHealth != 100 || !raid->fireSupportCargo.empty()) {
            hashBytes(hash, "fire-support-field-state-v1");
            hashInteger(hash, raid->fireSupportHealth);
            hashInteger(hash, raid->fireSupportCargo.size());
            for (const auto &loan : raid->fireSupportCargo) hashLoan(loan);
        }
        for (const auto &member : raid->squadMembers) {
            hashBytes(hash, "squad-member-v1");
            hashInteger(hash, static_cast<unsigned>(member.role));
            hashInteger(hash, member.health);
            hashInteger(hash, member.containerAssetId);
            hashLoan(member.weapon);
            hashInteger(hash, member.cargo.size());
            for (const auto &loan : member.cargo) hashLoan(loan);
        }
    }
    if (profile.lastRaidResult) {
        for (const auto &[role, result] : profile.lastRaidResult->squadResults) {
            hashBytes(hash, "squad-result-v1");
            hashInteger(hash, static_cast<unsigned>(role));
            hashInteger(hash, result.died ? 1U : 0U);
            hashInteger(hash, result.returnedLoanCount);
            if (result.lostRecordId) hashBytes(hash, *result.lostRecordId);
        }
    }
    return hash;
}

WeaponReliabilityTier weaponReliabilityTier(
    const AssetRecord &weapon,
    const ItemDefinition &definition) noexcept
{
    if ((!definition.weaponCondition && !definition.meleeUse) ||
        weapon.currentDurability == 0)
    {
        return WeaponReliabilityTier::Broken;
    }
    const std::uint32_t points = weapon.currentDurability / 100U;
    if (points >= 61U)
        return WeaponReliabilityTier::Reliable;
    if (points >= 31U)
        return WeaponReliabilityTier::Worn;
    if (points >= 11U)
        return WeaponReliabilityTier::HighRisk;
    return WeaponReliabilityTier::Critical;
}
