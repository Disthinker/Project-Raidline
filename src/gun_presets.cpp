#include "gun_presets.h"
#include "gun_catalog.h"

#include <algorithm>
#include <limits>

void learnGunComponents(ProfileState &p, const ContentRegistry &content)
{
    std::set<ItemDefinitionId> acquired;
    for (const auto &[id, asset] : p.assets.records()) {
        const auto &definition = content.item(asset.definitionId);
        if (!definition.weaponComponent || definition.magazineUse ||
            p.knownGunComponents.contains(asset.definitionId)) continue;
        if (p.pendingRaid ? assetIsCarried(p,id) : assetIsBaseAccessible(p,id))
            acquired.insert(asset.definitionId);
    }
    p.knownGunComponents.merge(acquired);
}

GunPreset currentGunPreset(const ProfileState &p, AssetInstanceId gun)
{
    const auto *weapon = p.assets.find(gun);
    if (!weapon || !weapon->fireMode) return {};
    GunPreset result{weapon->definitionId,*weapon->fireMode,{}};
    for (const auto &[id, asset] : p.assets.records()) {
        const auto *parent = std::get_if<InstalledWeaponComponentLocation>(&asset.location);
        if (parent && parent->weaponAssetId == gun) result.parts.insert(asset.definitionId);
    }
    return result;
}

namespace {
using Kind = GunPresetIssueKind;

void examine(const ProfileState &p, const ContentRegistry &content, const GunPreset &draft,
             GunPresetPlan &plan)
{
    const auto &use = content.item(draft.weapon).weaponUse;
    if (!use) { plan.issues.push_back({Kind::WrongModel}); return; }
    if (std::ranges::find(use->supportedFireModes, draft.mode)==use->supportedFireModes.end())
        plan.issues.push_back({Kind::InvalidMode});
    std::map<WeaponComponentSlot,ItemDefinitionId> occupied;
    std::set<std::pair<ItemDefinitionId,ItemDefinitionId>> conflicts;
    std::vector<std::string> ids;
    bool rail=false, light=false;
    for (const auto &part : draft.parts) {
        if (!p.knownGunComponents.contains(part)) {
            plan.issues.push_back({Kind::Unknown,part});
            continue;
        }
        const auto &def=content.item(part);
        const auto slot=weaponComponentSlotFor(def,draft.weapon);
        if (!slot || !def.weaponComponent || def.magazineUse) {
            plan.issues.push_back({Kind::Incompatible,part});
            continue;
        }
        const auto [it, vacant]=occupied.emplace(*slot,part);
        if (!vacant) conflicts.emplace(std::minmax(it->second,part));
        const auto &cap=*def.weaponComponent;
        rail |= cap.providesUnderbarrel;
        light |= cap.providesLightMount;
        if (const auto *rule=cap.mountFor(draft.weapon)) {
            for (const auto &required : rule->requiresAll)
                if (!draft.parts.contains(required)) plan.issues.push_back({Kind::MissingMount,part,required});
            for (const auto &excluded : rule->excludes)
                if (draft.parts.contains(excluded)) conflicts.emplace(std::minmax(part,excluded));
        }
        if (cap.mounts.empty() && *slot == WeaponComponentSlot::Optic && !use->providesOpticMount)
            plan.issues.push_back({Kind::MissingMount,part});
        ids.emplace_back(part.value());
    }
    for (const auto &[slot,part] : occupied) {
        const auto &cap=*content.item(part).weaponComponent;
        if ((cap.requiresUnderbarrel && !rail) ||
            (cap.requiresLightMount && !light && !gun39::isExpansion(part.value())) ||
            gun39::missingMount(draft.weapon.value(),part.value(),ids)) {
            if (std::ranges::none_of(plan.issues,[&](const auto &issue) {
                return issue.kind==Kind::MissingMount && issue.part==part;
            })) plan.issues.push_back({Kind::MissingMount,part});
        }
    }
    for (const auto &[a,b] : gun39::conflicts(draft.weapon.value(),ids)) {
        const ItemDefinitionId first{a}, second{b};
        conflicts.emplace(std::minmax(first,second));
    }
    for (const auto &[part,other] : conflicts) plan.issues.push_back({Kind::Conflict,part,other});
    plan.canSave=plan.issues.empty();
}

// Transform the entire assembly on one private copy. There is no transient
// dependency order and all incoming inventory cells are free before returns.
GunPresetPlan prepare(ProfileState &candidate,const ContentRegistry &content,
                      AssetInstanceId gun,const GunPreset &draft)
{
    GunPresetPlan plan;
    const auto *weapon=candidate.assets.find(gun);
    if (candidate.pendingRaid || candidate.activeBaseDefense || !weapon ||
        !weaponComponentAccessible(candidate,gun) || !weapon->fireMode) {
        plan.issues.push_back({Kind::Unavailable});
        return plan;
    }
    if (weapon->definitionId!=draft.weapon) {
        plan.issues.push_back({Kind::WrongModel});
        return plan;
    }
    learnGunComponents(candidate,content);
    plan.before=plan.after=effectiveWeaponUse(candidate,content,gun);
    examine(candidate,content,draft,plan);
    std::vector<AssetRecord> outgoing;
    std::map<ItemDefinitionId,AssetInstanceId> loose;
    auto needed=draft.parts;
    for (const auto &[id,asset] : candidate.assets.records()) {
        const auto *owner=std::get_if<InstalledWeaponComponentLocation>(&asset.location);
        if (owner && owner->weaponAssetId==gun) {
            if (!needed.erase(asset.definitionId)) outgoing.push_back(asset);
        } else if (draft.parts.contains(asset.definitionId) && weaponComponentAccessible(candidate,id) &&
                   std::holds_alternative<StoredAssetLocation>(asset.location)) {
            loose.try_emplace(asset.definitionId,id);
        }
    }
    for (const auto &asset : outgoing) static_cast<void>(candidate.assets.erase(asset.instanceId));
    for (const auto &part : needed) {
        if (!candidate.knownGunComponents.contains(part)) continue;
        if (const auto it=loose.find(part); it!=loose.end())
            candidate.assets.findMutable(it->second)->location=InstalledWeaponComponentLocation{gun};
        else {
            plan.issues.push_back({Kind::MissingPart,part});
            // Scratch-only instances allow a comparison even with incomplete stock.
            // A plan with any missing part can never publish this copy.
            if (plan.canSave)
                static_cast<void>(candidate.assets.create(content.item(part),InstalledWeaponComponentLocation{gun}));
        }
    }
    candidate.assets.findMutable(gun)->fireMode=draft.mode;
    if (plan.canSave) {
        if (validateWeaponComponents(candidate,content).valid)
            plan.after=effectiveWeaponUse(candidate,content,gun);
        else {
            plan.canSave=false;
            plan.issues.push_back({Kind::Incompatible});
        }
    }
    const auto area=[&](const AssetRecord &asset) {
        const auto &def=content.item(asset.definitionId);
        return def.inventoryWidthCells*def.inventoryHeightCells;
    };
    std::stable_sort(outgoing.begin(),outgoing.end(),[&](const auto &a,const auto &b){ return area(a)>area(b); });
    for (auto &asset : outgoing) {
        const auto &def=content.item(asset.definitionId);
        const auto stash=ProfileContainerId::stash();
        auto origin=findFirstProfileFit(candidate,content,stash,def,asset.orientation);
        if (!origin && def.canRotate) {
            asset.orientation=rotatedClockwise(asset.orientation);
            origin=findFirstProfileFit(candidate,content,stash,def,asset.orientation);
        }
        if (!origin) { plan.issues.push_back({Kind::NoSpace,asset.definitionId}); continue; }
        const StoredAssetLocation destination{stash,*origin};
        asset.location=destination;
        plan.returned.push_back({asset.instanceId,destination});
        if (!candidate.assets.insertLoaded(std::move(asset))) plan.issues.push_back({Kind::InvalidState});
    }
    if (plan.issues.empty() && !validateProfileState(candidate,content).valid)
        plan.issues.push_back({Kind::InvalidState});
    plan.canApply=plan.issues.empty();
    return plan;
}
}

ProfileValidationResult validateGunPresets(const ProfileState &profile,const ContentRegistry &content)
{
    try {
        for (const auto &part : profile.knownGunComponents) {
            const auto &def=content.item(part);
            if (!def.weaponComponent || def.magazineUse) return {false,"invalid known gun component"};
        }
        for (const auto &[key,draft] : profile.gunPresets) {
            if (key.first!=draft.weapon || std::ranges::find(kGunPresetNames,key.second)==kGunPresetNames.end())
                return {false,"invalid gun preset binding"};
            GunPresetPlan plan;
            examine(profile,content,draft,plan);
            if (!plan.canSave) return {false,"invalid gun preset assembly"};
        }
    } catch (const std::exception &) { return {false,"unknown gun preset definition"}; }
    return {true,{}};
}

GunPresetPlan queryGunPreset(const ProfileState &profile,const ContentRegistry &content,
                            AssetInstanceId gun,const GunPreset &draft)
{
    auto scratch=profile;
    return prepare(scratch,content,gun,draft);
}

InventoryReceipt executeGunPreset(ProfileState &profile,const ContentRegistry &content,
                                  const GunPresetCommand &command,const CommandContext &context)
{
    const auto reject=[&](DomainErrorCode code,const char *reason) {
        return InventoryReceipt{false,false,code,reason,profile.revision};
    };
    if (context.transactionId.empty()) return reject(DomainErrorCode::InvalidTransaction,"missing transaction");
    if (profile.committedTransactions.contains(context.transactionId))
        return {true,true,DomainErrorCode::None,{},profile.revision};
    if (context.expectedRevision!=profile.revision) return reject(DomainErrorCode::StaleRevision,"inventory changed");
    if (profile.revision==std::numeric_limits<ProfileRevision>::max())
        return reject(DomainErrorCode::RevisionOverflow,"revision overflow");
    auto candidate=profile;
    const auto plan=prepare(candidate,content,command.gun,command.draft);
    if (command.destination.empty()) {
        if (!plan.canApply) {
            const auto first=plan.issues.front().kind;
            const auto code=first==Kind::MissingPart ? DomainErrorCode::MissingAsset :
                first==Kind::NoSpace ? DomainErrorCode::Capacity : DomainErrorCode::IncompatibleEquipment;
            return reject(code,"preset cannot be applied");
        }
    } else {
        if (!plan.canSave || std::ranges::find(kGunPresetNames,command.destination)==kGunPresetNames.end())
            return reject(DomainErrorCode::IncompatibleEquipment,"invalid preset");
        candidate=profile;
        learnGunComponents(candidate,content);
        candidate.gunPresets.insert_or_assign(std::pair{command.draft.weapon,command.destination},command.draft);
    }
    ++candidate.revision;
    candidate.committedTransactions.emplace(context.transactionId);
    if (!validateProfileState(candidate,content).valid)
        return reject(DomainErrorCode::InvalidProfile,"invalid gunsmith state");
    profile=std::move(candidate);
    return {true,false,DomainErrorCode::None,{},profile.revision};
}
