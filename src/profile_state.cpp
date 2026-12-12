#include "profile_state.h"
#include "profile_validation.h"
#include "alpha_content_ids.h"
#include "base_construction_domain.h"
#include "base_facility_layout_domain.h"
#include "base_morale_domain.h"
#include "base_resource_domain.h"
#include "chest_rig_layout_migration.h"
#include "inventory_domain.h"
#include "raid_fire_support_domain.h"
#include "regional_operations_domain.h"
#include <algorithm>
#include <limits>
#include <stdexcept>
#include <utility>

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

bool pointInside(
    GridPosition point,
    GridPosition origin,
    InventoryFootprint footprint) noexcept
{
    return point.x >= origin.x && point.y >= origin.y &&
           point.x < origin.x + footprint.width &&
           point.y < origin.y + footprint.height;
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
}

bool profile_validation::placementFits(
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
        if (::overlaps(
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

namespace
{
using profile_validation::placementFits;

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
            definition.definitionId == kRaidLockpickId ||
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

bool profile_validation::publishedBaseFacilityLevel(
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
