#include "weapon_component_domain.h"
#include "gun_catalog.h"
#include "recovery_task_domain.h"
#include <algorithm>
#include <limits>
#include <set>
#include <stdexcept>

bool weaponComponentAccessible(const ProfileState &profile, AssetInstanceId id) noexcept
{
    return !profile.activeBaseDefense && (profile.pendingRaid ? assetIsCarried(profile, id) : assetIsBaseAccessible(profile, id));
}

namespace
{
std::set<ItemDefinitionId> installedParts(const ProfileState &profile, AssetInstanceId weapon)
{
    std::set<ItemDefinitionId> parts;
    for (const auto &[id, record] : profile.assets.records()) {
        const auto *owner = std::get_if<InstalledWeaponComponentLocation>(&record.location);
        if (owner && owner->weaponAssetId == weapon) parts.insert(record.definitionId);
    }
    return parts;
}
bool prerequisitesMet(const WeaponMountRule &rule, const std::set<ItemDefinitionId> &installed)
{
    return std::all_of(rule.requiresAll.begin(), rule.requiresAll.end(),
        [&](const auto &part) { return installed.contains(part); });
}
}

ProfileValidationResult validateWeaponComponents(const ProfileState &profile, const ContentRegistry &content)
{
    std::set<std::pair<AssetInstanceId, WeaponComponentSlot>> slots;
    std::set<AssetInstanceId> checked;
    try
    {
        for (const auto &[id, asset] : profile.assets.records())
        {
            const auto *location = std::get_if<InstalledWeaponComponentLocation>(&asset.location);
            if (!location) continue;
            const auto &definition = content.item(asset.definitionId);
            const auto *weapon = profile.assets.find(location->weaponAssetId);
            if (!definition.weaponComponent || !weapon || id == weapon->instanceId || asset.quantity != 1 ||
                !content.item(weapon->definitionId).weaponUse ||
                !weaponComponentSlotFor(definition, weapon->definitionId))
                return {false, "invalid installed weapon component"};
            const auto slot = *weaponComponentSlotFor(definition, weapon->definitionId);
            if (!slots.emplace(weapon->instanceId, slot).second)
                return {false, "invalid installed weapon component"};
            if (checked.insert(weapon->instanceId).second) {
                std::vector<std::string> ids;
                for (const auto &pid : installedParts(profile,weapon->instanceId)) ids.emplace_back(pid.value());
                for (const auto &pid : ids)
                    if (gun39::missingMount(weapon->definitionId.value(),pid,ids))
                        return {false,"MOUNT PREREQUISITE REQUIRED"};
                if (!gun39::conflicts(weapon->definitionId.value(),ids).empty())
                    return {false,"CONFLICTING COMPONENT INSTALLED"};
            }
            if (const auto *rule = definition.weaponComponent->mountFor(weapon->definitionId);
                rule && (!rule->requiresAll.empty() || !rule->excludes.empty())) {
                const auto parts = installedParts(profile, weapon->instanceId);
                if (!prerequisitesMet(*rule, parts)) return {false, "MOUNT PREREQUISITE REQUIRED"};
                for (const auto &conflict : rule->excludes)
                    if (parts.contains(conflict)) return {false, "CONFLICTING COMPONENT INSTALLED"};
            }
            if (definition.weaponComponent->mounts.empty() && slot == WeaponComponentSlot::Optic &&
                !content.item(weapon->definitionId).weaponUse->providesOpticMount)
                return {false, "OPTIC MOUNT REQUIRED"};
            if (profile.recoveryTask && recoveryTaskForAsset(profile, id) &&
                profile.recoveryTask->recoveredAssetIds.contains(id) !=
                    profile.recoveryTask->recoveredAssetIds.contains(weapon->instanceId))
                return {false, "component recovery outcome differs from weapon"};
            if (definition.weaponComponent->requiresUnderbarrel || (definition.weaponComponent->requiresLightMount && !gun39::isExpansion(asset.definitionId.value())))
            {
                bool supported = false;
                for (const auto &[otherId, other] : profile.assets.records())
                {
                    const auto *parent = std::get_if<InstalledWeaponComponentLocation>(&other.location);
                    if (!parent || parent->weaponAssetId != weapon->instanceId) continue;
                    const auto &capability = content.item(other.definitionId).weaponComponent;
                    supported |= capability && (definition.weaponComponent->requiresLightMount ? capability->providesLightMount : capability->providesUnderbarrel);
                }
                if (!supported) return {false, definition.weaponComponent->requiresLightMount ? "LIGHT MOUNT REQUIRED" : "UNDERBARREL RAIL REQUIRED"};
            }
        }
    }
    catch (...) { return {false, "unknown weapon component definition"}; }
    return {true, {}};
}

WeaponUseDefinition effectiveWeaponUse(const ProfileState &profile, const ContentRegistry &content, AssetInstanceId weaponId)
{
    const auto *weapon = profile.assets.find(weaponId);
    if (!weapon) throw std::invalid_argument("missing weapon");
    auto result = content.item(weapon->definitionId).weaponUse.value();
    int recoil{}, stability{}, handling{}, ergonomics{}, accuracy{};
    float range{};
    for (const auto &[id, asset] : profile.assets.records())
    {
        const auto *parent = std::get_if<InstalledWeaponComponentLocation>(&asset.location);
        if (!parent || parent->weaponAssetId != weaponId) continue;
        const auto &component = content.item(asset.definitionId).weaponComponent.value();
        recoil += component.recoilControl;
        stability += component.stability;
        handling += component.handlingSpeed;
        ergonomics += component.ergonomics;
        accuracy += component.accuracy;
        range += component.effectiveRange;
        if (weaponComponentSlotFor(component, weapon->definitionId) == WeaponComponentSlot::Optic)
            result.optic = component.optic;
        result.acoustics.noiseRadiusMultiplier *= component.acoustics.noiseRadiusMultiplier;
        result.acoustics.fireGain *= component.acoustics.fireGain;
        result.acoustics.outdoorTailGain *= component.acoustics.outdoorTailGain;
    }
    const auto adjusted = [](std::uint32_t base, int delta) { return static_cast<std::uint32_t>(std::clamp(static_cast<int>(base) + delta, 0, 100)); };
    result.recoilControl = adjusted(result.recoilControl, recoil);
    result.stability = adjusted(result.stability, stability);
    result.handlingSpeed = adjusted(result.handlingSpeed, handling);
    result.ergonomics = adjusted(result.ergonomics, ergonomics);
    result.accuracy = adjusted(result.accuracy, accuracy);
    result.effectiveRange = std::clamp(result.effectiveRange + range, 1.0F, result.maximumRange);
    return result;
}

namespace
{
WeaponComponentPlan prepare(ProfileState &candidate, const ContentRegistry &content, const WeaponComponentCommand &command)
{
    WeaponComponentPlan plan;
    plan.revision = candidate.revision;
    const auto reject = [&plan](DomainErrorCode error, const char *message) { plan.error = error; plan.message = message; return plan; };
    if (const auto validation = validateProfileState(candidate, content); !validation.valid)
    { plan.error = DomainErrorCode::InvalidProfile; plan.message = validation.message; return plan; }
    if (candidate.activeBaseDefense)
        return reject(DomainErrorCode::IllegalDestination, "MODIFICATION REQUIRES BASE");
    const bool carriedOnly = candidate.pendingRaid.has_value() || command.carriedOnly;
    const auto accessible = [&](AssetInstanceId id) {
        return carriedOnly ? assetIsCarried(candidate, id) : weaponComponentAccessible(candidate, id);
    };
    const auto *weapon = candidate.assets.find(command.weaponAssetId);
    if (!weapon || !accessible(command.weaponAssetId) || !content.item(weapon->definitionId).weaponUse)
        return reject(DomainErrorCode::MissingAsset, "SELECT AN ACCESSIBLE WEAPON");
    // Supported platform is derived from published capabilities, not a display label.
    bool platform = false;
    for (const auto &definition : content.items())
        platform |= weaponComponentSlotFor(definition, weapon->definitionId).has_value();
    if (!platform) return reject(DomainErrorCode::IncompatibleEquipment, "UNSUPPORTED WEAPON PLATFORM");
    if (weaponComponentSlotKey(command.slot).empty())
        return reject(DomainErrorCode::IncompatibleEquipment, "UNSUPPORTED SLOT");
    std::optional<StoredAssetLocation> freed;
    if (command.componentAssetId)
    {
        const auto *component = candidate.assets.find(command.componentAssetId);
        if (!component || !accessible(component->instanceId) ||
            !std::holds_alternative<StoredAssetLocation>(component->location))
            return reject(DomainErrorCode::MissingAsset, "SELECT A LOOSE COMPONENT");
        const auto &definition = content.item(component->definitionId).weaponComponent;
        freed = std::get<StoredAssetLocation>(component->location);
        if (!definition || weaponComponentSlotFor(*definition, weapon->definitionId) != command.slot)
            return reject(DomainErrorCode::IncompatibleEquipment, "INCOMPATIBLE COMPONENT");
    }
    plan.before = effectiveWeaponUse(candidate, content, command.weaponAssetId);
    const auto noteConflict = [&](const WeaponComponentDefinition &cap, WeaponMountConflictReason reason) {
        if (const auto slot = weaponComponentSlotFor(cap, weapon->definitionId)) {
            const WeaponMountConflict conflict{*slot, reason};
            if (std::find(plan.mountConflicts.begin(), plan.mountConflicts.end(), conflict) == plan.mountConflicts.end())
                plan.mountConflicts.push_back(conflict);
        }
    };
    std::vector<AssetInstanceId> removed;
    for (const auto &[id, asset] : candidate.assets.records())
    {
        const auto *parent = std::get_if<InstalledWeaponComponentLocation>(&asset.location);
        if (parent && parent->weaponAssetId == command.weaponAssetId && weaponComponentSlotFor(content.item(asset.definitionId), weapon->definitionId) == command.slot)
            removed.push_back(id);
    }
    if (!command.componentAssetId && removed.empty())
        return reject(DomainErrorCode::MissingAsset, "NO COMPONENT IN SLOT");
    // Remove all outgoing parts from the candidate before allocating any return space.
    std::vector<AssetRecord> outgoing;
    for (auto id : removed) { outgoing.push_back(*candidate.assets.find(id)); static_cast<void>(candidate.assets.erase(id)); }
    if (command.componentAssetId)
        candidate.assets.findMutable(command.componentAssetId)->location = InstalledWeaponComponentLocation{command.weaponAssetId};
    // Resolve the full dependency chain before finding space for outgoing parts.
    for (;;) {
        bool rail = false, lightMount = false;
        const auto parts = installedParts(candidate, command.weaponAssetId);
        std::vector<std::string> ids;
        for (const auto &pid : parts) ids.emplace_back(pid.value());
        for (const auto &part : parts) {
            const auto &cap = *content.item(part).weaponComponent;
            rail |= cap.providesUnderbarrel;
            lightMount |= cap.providesLightMount;
        }
        removed.clear();
        for (const auto &[id, asset] : candidate.assets.records()) {
            const auto *owner = std::get_if<InstalledWeaponComponentLocation>(&asset.location);
            if (!owner || owner->weaponAssetId != command.weaponAssetId) continue;
            const auto &cap = *content.item(asset.definitionId).weaponComponent;
            const auto *rule = cap.mountFor(weapon->definitionId);
            if ((rule && !prerequisitesMet(*rule, parts)) || (!rail && cap.requiresUnderbarrel) ||
                (!lightMount && cap.requiresLightMount && !gun39::isExpansion(asset.definitionId.value())) ||
                gun39::missingMount(weapon->definitionId.value(),asset.definitionId.value(),ids)) {
                noteConflict(cap, WeaponMountConflictReason::MissingMount);
                if (id == command.componentAssetId)
                    return reject(DomainErrorCode::IncompatibleEquipment, cap.requiresLightMount
                        ? "LIGHT MOUNT REQUIRED" : cap.requiresUnderbarrel ? "UNDERBARREL RAIL REQUIRED" : "MOUNT PREREQUISITE REQUIRED");
                removed.push_back(id);
            }
        }
        if (removed.empty()) {
            for (const auto &[a,b] : gun39::conflicts(weapon->definitionId.value(),ids)) {
                noteConflict(*content.item(ItemDefinitionId{a}).weaponComponent, WeaponMountConflictReason::IncompatiblePart);
                noteConflict(*content.item(ItemDefinitionId{b}).weaponComponent, WeaponMountConflictReason::IncompatiblePart);
            }
            for (const auto &part : parts) {
                const auto *rule = content.item(part).weaponComponent->mountFor(weapon->definitionId);
                if (!rule) continue;
                for (const auto &conflict : rule->excludes) {
                    if (!parts.contains(conflict)) continue;
                    noteConflict(*content.item(part).weaponComponent, WeaponMountConflictReason::IncompatiblePart);
                    noteConflict(*content.item(conflict).weaponComponent, WeaponMountConflictReason::IncompatiblePart);
                }
            }
            if (std::any_of(plan.mountConflicts.begin(), plan.mountConflicts.end(), [](const auto &entry) {
                return entry.reason == WeaponMountConflictReason::IncompatiblePart;
            })) return reject(DomainErrorCode::IncompatibleEquipment, "CONFLICTING COMPONENT INSTALLED");
            break;
        }
        for (auto id : removed) {
            outgoing.push_back(*candidate.assets.find(id));
            static_cast<void>(candidate.assets.erase(id));
        }
    }
    std::vector<ProfileContainerId> containers;
    if (freed) containers.push_back(freed->container);
    if (!carriedOnly) containers.push_back(ProfileContainerId::stash());
    for (const auto equipment : {EquipmentSlotKind::Backpack, EquipmentSlotKind::ChestRig}) {
        const auto owner = equippedAsset(candidate, equipment);
        if (!owner) continue;
        const auto &storage = content.item(candidate.assets.find(*owner)->definitionId);
        for (std::size_t i=0; i<storage.containerCompartments.size(); ++i)
            containers.push_back(ProfileContainerId::compartment(*owner,static_cast<std::uint32_t>(i)));
    }
    for (auto &asset : outgoing)
    {
        const auto &definition = content.item(asset.definitionId);
        std::optional<StoredAssetLocation> placement;
        auto fit = [&](ProfileContainerId container, const std::optional<GridPosition> &preferred) {
            for (int turn=0; turn<(definition.canRotate?2:1); ++turn) {
                const auto orientation = turn == 0 ? asset.orientation : rotatedClockwise(asset.orientation);
                const auto origin = preferred ? preferred : findFirstProfileFit(candidate, content, container, definition, orientation);
                if (origin && profilePlacementFits(candidate,content,container,*origin,definition,orientation)) {
                    asset.orientation = orientation;
                    placement = StoredAssetLocation{container,*origin};
                    return;
                }
            }
        };
        if (freed) fit(freed->container,freed->origin);
        for (const auto &container : containers) {
            if (placement) break;
            fit(container,std::nullopt);
        }
        if (!placement) return reject(DomainErrorCode::Capacity, carriedOnly
            ? "CARRIED SPACE REQUIRED FOR REMOVED COMPONENTS" : "STASH SPACE REQUIRED FOR ALL REMOVED COMPONENTS");
        const auto destination = *placement;
        asset.location = destination;
        plan.returned.push_back({asset.instanceId, destination});
        if (!candidate.assets.insertLoaded(std::move(asset)))
            return reject(DomainErrorCode::InvalidProfile, "COMPONENT ID CONFLICT");
    }
    const auto validation = validateProfileState(candidate, content);
    if (!validation.valid) { plan.error = DomainErrorCode::InvalidProfile; plan.message = validation.message; return plan; }
    plan.after = effectiveWeaponUse(candidate, content, command.weaponAssetId);
    plan.canCommit = true;
    return plan;
}
}

WeaponComponentPlan queryWeaponComponentChange(const ProfileState &profile, const ContentRegistry &content, const WeaponComponentCommand &command)
{
    auto candidate = profile;
    return prepare(candidate, content, command);
}

InventoryReceipt executeWeaponComponentChange(ProfileState &profile, const ContentRegistry &content, const WeaponComponentCommand &command, const CommandContext &context)
{
    if (context.transactionId.empty()) return {false, false, DomainErrorCode::InvalidTransaction, "transaction ID must not be empty", profile.revision};
    if (profile.committedTransactions.contains(context.transactionId)) return {true, true, DomainErrorCode::None, {}, profile.revision};
    if (context.expectedRevision != profile.revision) return {false, false, DomainErrorCode::StaleRevision, "profile revision is stale", profile.revision};
    if (profile.revision == std::numeric_limits<ProfileRevision>::max()) return {false, false, DomainErrorCode::RevisionOverflow, "profile revision cannot advance", profile.revision};
    auto candidate = profile;
    auto plan = prepare(candidate, content, command);
    if (!plan.canCommit) return {false, false, plan.error, plan.message, profile.revision};
    ++candidate.revision;
    candidate.committedTransactions.insert(context.transactionId);
    profile = std::move(candidate);
    return {true, false, DomainErrorCode::None, {}, profile.revision};
}

std::uint64_t installedWeaponComponentRecycleValue(const ProfileState &profile, const ContentRegistry &content, AssetInstanceId weapon)
{
    std::uint64_t value{};
    for (const auto &[id, asset] : profile.assets.records())
        if (const auto *parent = std::get_if<InstalledWeaponComponentLocation>(&asset.location);
            parent && parent->weaponAssetId == weapon)
            value += content.item(asset.definitionId).marketRecyclePrice;
    return value;
}
