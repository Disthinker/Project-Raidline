#include "developer_test_range.h"
#include "game_flow.h"
#include "alpha_content_ids.h"
#include "raid_noise_decoy_runtime.h"
#include <algorithm>
#include <cmath>
#include <type_traits>

namespace {
template<class Predicate> std::vector<ItemDefinitionId> choices(Predicate predicate)
{
    std::vector<ItemDefinitionId> result;
    for (const auto &item : publishedContentRegistry().items())
        if (!item.compatibilityOnly && (item.visualAssetsPublished || item.meleeUse || item.ammunitionUse || item.magazineUse) && predicate(item)) result.push_back(item.definitionId);
    return result;
}
bool addSupply(ProfileState &profile, const ItemDefinition &item)
{
    const auto &content = publishedContentRegistry();
    for (auto slot : {EquipmentSlotKind::Backpack, EquipmentSlotKind::ChestRig})
    {
        const auto owner = equippedAsset(profile, slot);
        if (!owner) continue;
        const auto &container = content.item(profile.assets.find(*owner)->definitionId);
        for (std::uint32_t index = 0; index < container.containerCompartments.size(); ++index)
        {
            const auto id = ProfileContainerId::compartment(*owner, index);
            const auto fit = findFirstProfileFit(profile, content, id, item, ItemOrientation::Degrees0);
            if (!fit) continue;
            static_cast<void>(profile.assets.create(item, StoredAssetLocation{id, *fit},
                item.ammunitionUse ? item.maxStackSize : 1));
            return true;
        }
    }
    return false;
}

// Use the same compatible light, powered cell and low optic as the calibrated field kit.
bool equipLightingKit(ProfileState &profile, DeveloperLightingPreset preset)
{
    const auto &content = publishedContentRegistry();
    auto &assets = profile.assets;
    const auto equip = [&](const ItemDefinitionId &id, EquipmentSlotKind slot) {
        return assets.create(content.item(id), EquippedAssetLocation{slot});
    };
    const auto rig = equip(alpha_content::chestRig, EquipmentSlotKind::ChestRig);
    static_cast<void>(equip(alpha_content::backpack, EquipmentSlotKind::Backpack));
    const auto &rifle = content.item(ItemDefinitionId{"item.weapon.rifle_5_45_service"});
    const auto weapon = equip(rifle.definitionId, EquipmentSlotKind::PrimaryWeapon);
    const auto &magazine = content.item(rifle.compatibleMagazineDefinitionIds.front());
    const auto magazineId = assets.create(magazine, InstalledMagazineLocation{weapon});
    const MagazineRoundRecord round{ItemDefinitionId{"item.ammunition.5_45x39_standard"}, std::nullopt};
    assets.findMutable(magazineId)->magazineRounds.assign(magazine.magazineCapacity, round);
    assets.findMutable(weapon)->chamberedRound = round;

    const auto install = [&](std::string_view id) {
        return assets.create(content.item(ItemDefinitionId{std::string{id}}), InstalledWeaponComponentLocation{weapon});
    };
    static_cast<void>(install("item.component.rail_handguard"));
    static_cast<void>(install("item.component.optic_1_5x_5_45"));
    const auto lamp = install("item.component.weapon_flashlight_basic");
    static_cast<void>(assets.create(content.item(ItemDefinitionId{"item.battery.universal"}), InstalledDeviceBatteryLocation{lamp}));

    if (isDeveloperImpactPreset(preset) || preset == DeveloperLightingPreset::FourEffects) {
        const auto &mp5 = content.item(ItemDefinitionId{"item.weapon.mp5"});
        const auto submachineGun = equip(mp5.definitionId,EquipmentSlotKind::SecondaryWeapon);
        const auto &mag = content.item(mp5.compatibleMagazineDefinitionIds.front());
        const auto installed = assets.create(mag,InstalledMagazineLocation{submachineGun});
        const MagazineRoundRecord ammunition{ItemDefinitionId{"item.ammunition.9mm_basic"},std::nullopt};
        assets.findMutable(installed)->magazineRounds.assign(mag.magazineCapacity,ammunition);
        auto *gun = assets.findMutable(submachineGun);
        gun->chamberedRound = ammunition;
        gun->fireMode = WeaponFireMode::SemiAutomatic;
    }
    if (preset == DeveloperLightingPreset::HybridFireMelee)
        static_cast<void>(equip(alpha_content::utilityKnife,EquipmentSlotKind::QuickMelee));

    const auto &flare = content.item(kThrownIlluminationItemId);
    const auto pocket = ProfileContainerId::compartment(rig, 0);
    const auto fit = findFirstProfileFit(profile, content, pocket, flare, ItemOrientation::Degrees0);
    if (!fit) return false;
    static_cast<void>(assets.create(flare, StoredAssetLocation{pocket, *fit}, 2));
    return validateProfileState(profile, content).valid;
}

void configureLightingGeometry(RaidWorldConfig &config, DeveloperLightingPreset preset)
{
    if (isDeveloperIgnitionPreset(preset)) {
        config.playerSpawn = kDeveloperLightingSpawn;
        config.ballisticBlockers.clear();
        if (preset == DeveloperLightingPreset::IgnitionBarrel)
            config.volatileBarrels.push_back({1, kDeveloperIgnitionTarget});
        if (preset == DeveloperLightingPreset::BottleCorner)
            config.ballisticBlockers = {{101, {{865, 590}, {12, 210}}}, {102, {{715, 578}, {162, 12}}}};
        if (preset == DeveloperLightingPreset::BottleDoor)
            config.ballisticBlockers = {{101, {{865, 460}, {10, 161}}}, {102, {{865, 661}, {10, 159}}}};
        return;
    }
    if (preset == DeveloperLightingPreset::HybridFireMelee) {
        config.playerSpawn={646,559};
        config.ballisticBlockers={{101,{{922,387},{12,48}}}};
        for (std::size_t i=0; i<kDeveloperFireCenters.size(); ++i)
            config.volatileBarrels.push_back({static_cast<std::uint32_t>(i+1),kDeveloperFireCenters[i]});
        return;
    }
    if (preset == DeveloperLightingPreset::FourEffects) {
        config.playerSpawn={548,593};
        config.developerImpactTarget=true;
        config.ballisticBlockers={
            {101,{{856,427},{45,96}},SceneImpactMaterial::MetalRack},
            {102,{{856,693},{48,105}},SceneImpactMaterial::WoodPallet},
            {104,{{807,390},{8,45}}},
            {105,{{807,750},{8,92}}}
        };
        config.initialEnemies={EnemySpawn{{844,573},{50,56},24},
                               EnemySpawn{{978,624},{51,60},24}};
        return;
    }
    if (isDeveloperImpactPreset(preset)) {
        config.playerSpawn = kDeveloperImpactSpawn;
        config.developerImpactTarget = true;
        const Vec2 size = preset == DeveloperLightingPreset::ImpactLarge ? kDeveloperImpactLargeSize : kDeveloperImpactSmallSize;
        const Vec2 center = kDeveloperImpactTargetCenter;
        config.initialEnemies = {EnemySpawn{{center.x-size.x*.5F,center.y-size.y*.5F},size,28}};
        return;
    }
    const bool smokeRoom = preset == DeveloperLightingPreset::SmokeRoom;
    const bool lightRoom = isDeveloperLightEffectPreset(preset);
    if (preset == DeveloperLightingPreset::LightBarrel)
        config.volatileBarrels.push_back({1, kDeveloperIgnitionTarget});
    config.playerSpawn = smokeRoom ? kDeveloperSmokeSpawn : kDeveloperLightingSpawn;
    std::vector<BallisticBlocker> walls;
    if (smokeRoom || lightRoom) {
        walls = {{101, {{865, 299}, {10, 322}}}, {102, {{865, 661}, {10, 324}}}};
        if (smokeRoom) walls.push_back({kDeveloperLightingDoorId, kDeveloperSmokeDoor});
    } else {
        walls = {{101, {{865, 400}, {24, 180}}}, {102, {{865, 700}, {24, 180}}}};
    }
    if (preset != DeveloperLightingPreset::DarkRoom && !smokeRoom && !lightRoom) {
        config.ballisticBlockers = std::move(walls);
        return;
    }
    // A real indoor space exercises the same observation and lighting paths as a raid.
    walls.insert(walls.end(), {
        {111, {{370, 275}, {1110, 24}}}, {112, {{370, 985}, {1110, 24}}},
        {113, {{370, 299}, {24, 686}}}, {114, {{1456, 299}, {24, 686}}}
    });
    const ContentRect exit = smokeRoom ? ContentRect{{645, 610}, {52, 64}} : ContentRect{{0, 0}, {1, 1}};
    config.interiors.push_back({RaidSpaceDefinitionId{lightRoom ? kDeveloperLightEffectRoomId : "space.debug.lighting_room"}, "暗室", true,
        config.worldSize, {config.playerSpawn, {90, 90}}, config.playerSpawn, config.playerSpawn,
        exit, {}, std::move(walls), RaidLightEnvironment::WeakIndoor});
}
}

std::vector<ItemDefinitionId> developerRangeWeapons()
{ return choices([](const auto &i) { return i.weaponUse.has_value(); }); }
std::vector<ItemDefinitionId> developerRangeAmmunition(const ItemDefinitionId &weapon)
{ return choices([&](const auto &i) { return i.ammunitionUse && publishedContentRegistry().ammunitionFitsWeapon(i.definitionId, weapon); }); }
std::vector<ItemDefinitionId> developerRangeArmor()
{ return choices([](const auto &i) { return i.armorProtection && i.equipmentSlot == EquipmentSlotKind::BodyArmor; }); }
std::vector<ItemDefinitionId> developerRangeSupplies()
{ return choices([](const auto &i) { return i.meleeUse || i.medicalUse || i.armorProtection || i.weaponComponent || i.weaponMaintenance || i.armorMaintenance || i.magazineUse || i.grenadeUse || i.noiseDecoyUse || i.weaponLight || i.battery; }); }

bool GameSession::startDeveloperRange(std::optional<DeveloperLightingPreset> lighting)
{
#ifdef NDEBUG
    if (isDeveloperIgnitionPreset(lighting) || isDeveloperLightEffectPreset(lighting)) return false;
#endif
    if (profileUiCommitPending() || saveRepository_ || developerRange_ || profile_.pendingRaid) return false;
    RaidWorldConfig config;
    config.developerRange = true;
    config.lightConeObservationEnabled=true;config.noiseDecoyEnabled=true;config.grenadeEnabled=true;
    config.worldSize = kDeveloperRangeSize;
    config.playerSpawn = kDeveloperRangeConsole;
    config.extractionPoint = {{40, 1050}, {140, 160}};
    config.deferPlayerDamageResolution = true;
    // Side cover leaves the firing lanes and all target pads unobstructed.
    config.ballisticBlockers = {{1, {{440, 750}, {160, 35}}}, {2, {{1300, 780}, {180, 35}}}};
    if (lighting) configureLightingGeometry(config, *lighting);
    auto candidateWorld = std::make_unique<GameplayWorld>(std::move(config));
    auto candidate = makeNewAlphaProfile("developer-combat-range", publishedContentRegistry());
    candidate.assets = AssetRegistry{};
    candidate.tutorial = TutorialProgress::Complete;
    candidate.homeFounding.hintsDismissed = true;
    if (lighting) {
        if (!equipLightingKit(candidate,*lighting)) return false;
        const bool impact = isDeveloperImpactPreset(lighting);
        const bool day = *lighting == DeveloperLightingPreset::Day || *lighting == DeveloperLightingPreset::FourEffects ||
                         *lighting == DeveloperLightingPreset::HybridFireMelee || impact || isDeveloperIgnitionPreset(lighting);
        candidate.worldClock.elapsedWorldMinutes = (day ? 12 : 22) * kWorldMinutesPerHour;
        candidateWorld->setRaidDaylight(day);
        GameplayInput initial;
        initial.aimWorldPosition = impact ? kDeveloperImpactTargetCenter :
            (isDeveloperIgnitionPreset(lighting) || isDeveloperLightEffectPreset(lighting)) ? kDeveloperIgnitionTarget :
            *lighting == DeveloperLightingPreset::HybridFireMelee ? kDeveloperFireCenters.front() : Vec2{985,640};
        initial.interactJustPressed = *lighting == DeveloperLightingPreset::DarkRoom ||
                                      *lighting == DeveloperLightingPreset::SmokeRoom || isDeveloperLightEffectPreset(lighting);
        candidateWorld->update(initial, 0.001F);
        if (initial.interactJustPressed && candidateWorld->inOutdoorRaidSpace()) return false;
    }
    profile_ = std::move(candidate);
    world_ = std::move(candidateWorld);
    developerRange_ = true;
    alphaRaidActive_ = true;
    state_ = GameSessionState::InRaid;
    developerLightingPreset_ = lighting;
    if (isDeveloperIgnitionPreset(lighting) || isDeveloperLightEffectPreset(lighting)) {
        const bool barrel = lighting == DeveloperLightingPreset::IgnitionBarrel || lighting == DeveloperLightingPreset::LightBarrel;
        developerIgnitionDelay_ = barrel ? 0.6F : 0.3F;
        developerIgnitionThrowsLeft_ = lighting == DeveloperLightingPreset::BottleOverlap ? 2U : 1U;
    }
    if (isDeveloperImpactPreset(lighting) || lighting == DeveloperLightingPreset::FourEffects)
        activeWeaponSlot_ = EquipmentSlotKind::SecondaryWeapon;
    if (lighting) synchronizeActiveAlphaWeapon();
    return true;
}

bool GameSession::developerLightingDoorOpen() const noexcept
{
    if (!developerLightingPreset_) return false;
    const auto &walls = world_->ballisticBlockers();
    return std::none_of(walls.begin(), walls.end(),
        [](const BallisticBlocker &wall) { return wall.id == kDeveloperLightingDoorId; });
}

bool GameSession::toggleDeveloperLightingDoor()
{
    if (!developerLightingPreset_) return false;
    const Rect door = developerLightingPreset_ == DeveloperLightingPreset::SmokeRoom ||
                      developerLightingPreset_ == DeveloperLightingPreset::BottleDoor || isDeveloperLightEffectPreset(developerLightingPreset_)
        ? kDeveloperSmokeDoor : kDeveloperLightingDoor;
    return world_->toggleDeveloperLightingDoor(door);
}

bool GameSession::triggerDeveloperExplosionSmoke()
{
#ifdef NDEBUG
    return false;
#else
    if (!developerRange_ || !developerLightingPreset_ || isDeveloperImpactPreset(developerLightingPreset_) ||
        saveRepository_ || !canSelectThrowable()) return false;
    const auto& grenade=publishedContentRegistry().item(ItemDefinitionId{"item.throwable.frag_grenade_basic"});
    const auto landing=world_->previewGrenade(kDeveloperIgnitionTarget,*grenade.grenadeUse);
    if (!landing || std::hypot(landing->point.x-landing->origin.x,landing->point.y-landing->origin.y)
                    <= grenade.grenadeUse->radius) return false;
    auto runtime=world_->grenade();
    if (!runtime.start(*landing)) return false;
    world_->commitGrenade(std::move(runtime));
    return true;
#endif
}

void GameSession::advanceDeveloperIgnition(float seconds)
{
#ifndef NDEBUG
    if (!developerIgnitionThrowsLeft_ || !developerRange_ || saveRepository_ ||
        (!isDeveloperIgnitionPreset(developerLightingPreset_) && !isDeveloperLightEffectPreset(developerLightingPreset_)) ||
        state_ != GameSessionState::InRaid ||
        !world_->raidSession().isActive() || !std::isfinite(seconds) || seconds <= 0.0F) return;
    developerIgnitionDelay_ -= seconds;
    if (developerIgnitionDelay_ > 0.0F) return;
    if (developerLightingPreset_ == DeveloperLightingPreset::IgnitionBarrel ||
        developerLightingPreset_ == DeveloperLightingPreset::LightBarrel) {
        // A player may already have hit the barrel during the lead-in.
        developerIgnitionThrowsLeft_ = 0;
        static_cast<void>(world_->queueDeveloperBarrelExplosion());
        return;
    }
    if (!canSelectThrowable()) return;
    if (developerLightingPreset_ == DeveloperLightingPreset::IgnitionGrenade ||
        developerLightingPreset_ == DeveloperLightingPreset::LightGrenade) {
        if (triggerDeveloperExplosionSmoke()) developerIgnitionThrowsLeft_ = 0;
        return;
    }

    if (developerLightingPreset_ == DeveloperLightingPreset::LightFlare) {
        // Use the isolated kit's real flare. An early manual throw also counts
        // as this take and must not schedule another one after burnout.
        developerIgnitionThrowsLeft_ = 0;
        if (world_->thrownIllumination().active() || raidActionState_.active()) return;
        AssetInstanceId flare{};
        for (const auto &[id, asset] : profile_.assets.records()) {
            if (asset.definitionId == kThrownIlluminationItemId) {
                flare = id;
                break;
            }
        }
        if (flare) static_cast<void>(throwThrowable(flare, kDeveloperIgnitionTarget, {profile_.revision, "debug-light-flare"}));
        return;
    }

    // Production fire bottle inventory throws stay disabled in disposable ranges. Use the
    // same landing query, active geometry, flight and timed area as a live raid.
    auto fields = world_->fireZones();
    if (!fields.canStart()) return;
    const auto &use = *publishedContentRegistry().item(kRaidFireBottleItemId).fireZoneUse;
    const auto &player = world_->player();
    const float half = player.size() * 0.5F;
    const Vec2 origin{player.position().x + half, player.position().y + half};
    const bool second = developerLightingPreset_ == DeveloperLightingPreset::BottleOverlap &&
                        developerIgnitionThrowsLeft_ == 1;
    NoiseDecoyUseDefinition ray;
    ray.range = use.maximumRange;
    ray.flightSeconds = use.flightSeconds;
    const auto hit = queryNoiseDecoyLanding(origin, second ? kDeveloperIgnitionOverlapTarget : kDeveloperIgnitionTarget,
        world_->activeRaidSpaceId(), ray, world_->raidPresentationBlockers());
    if (!hit || !fields.start({hit->origin, hit->point, hit->space, use})) return;
    world_->commitFireZone(std::move(fields));
    --developerIgnitionThrowsLeft_;
    developerIgnitionDelay_ = 0.7F;
#else
    static_cast<void>(seconds);
#endif
}

bool GameSession::developerRangeAtConsole() const noexcept
{
    if (!developerRange_ || !world_->raidSession().isActive()) return false;
    const auto position = world_->player().position();
    return std::hypot(position.x - kDeveloperRangeConsole.x,
                      position.y - kDeveloperRangeConsole.y) <= 180.0F;
}

const std::vector<ItemDefinitionId>& muzzleCalibrationWeapons()
{
    static const auto weapons=[] {
        std::vector<ItemDefinitionId> ids;
        for (const auto &item : publishedContentRegistry().items())
            if (item.weaponUse && !item.compatibleEquipmentSlots.empty() && (item.weaponUse->fixedCapacity || !item.compatibleMagazineDefinitionIds.empty()))
                ids.push_back(item.definitionId);
        return ids;
    }();
    return weapons;
}

bool GameSession::equipMuzzleCalibrationWeapon(const ItemDefinitionId &id)
{
    if (!developerRange_ || !developerLightingPreset_ || saveRepository_ || profileUiCommitPending()) return false;
    const auto &content=publishedContentRegistry();
    if (const auto& primary=content.item(id).compatibleAmmunitionDefinitionId; primary)
        return replaceRangeLoadout(id,*primary,std::nullopt,true);
    for (const auto &item : content.items())
        if (item.ammunitionUse && content.ammunitionFitsWeapon(item.definitionId,id))
            return replaceRangeLoadout(id,item.definitionId,std::nullopt,true);
    return false;
}

bool GameSession::grantDeveloperRangeLoadout(const ItemDefinitionId &weaponId,
    const ItemDefinitionId &ammoId, const std::optional<ItemDefinitionId> &armorId)
{
    if (profileUiCommitPending() || !developerRangeAtConsole()) return false;
    return replaceRangeLoadout(weaponId,ammoId,armorId,false);
}

bool GameSession::replaceRangeLoadout(const ItemDefinitionId &weaponId, const ItemDefinitionId &ammoId,
    const std::optional<ItemDefinitionId> &armorId, bool calibration)
{
    const auto &content = publishedContentRegistry();
    try {
        const auto &weapon = content.item(weaponId);
        const auto &ammo = content.item(ammoId);
        if (!weapon.weaponUse || weapon.compatibleEquipmentSlots.empty() || (!weapon.weaponUse->fixedCapacity && weapon.compatibleMagazineDefinitionIds.empty()) ||
            (!calibration && (weapon.compatibilityOnly || !weapon.visualAssetsPublished)) ||
            !ammo.ammunitionUse || !content.ammunitionFitsWeapon(ammoId, weaponId)) return false;
        ProfileState candidate = profile_;
        // Replace the disposable loadout atomically; preserve the session's ID high-water mark.
        const auto nextId = candidate.assets.nextAssetId();
        candidate.assets = AssetRegistry{};
        candidate.assets.setNextAssetIdForLoad(nextId);
        const auto equip = [&](const ItemDefinitionId &id, EquipmentSlotKind slot) {
            return candidate.assets.create(content.item(id), EquippedAssetLocation{slot});
        };
        static_cast<void>(equip(alpha_content::backpack, EquipmentSlotKind::Backpack));
        static_cast<void>(equip(alpha_content::chestRig, EquipmentSlotKind::ChestRig));
        const auto weaponAsset = equip(weaponId, weapon.compatibleEquipmentSlots.front());
        if (weapon.weaponUse->fixedCapacity) {
            candidate.assets.findMutable(weaponAsset)->magazineRounds.assign(
                weapon.weaponUse->fixedCapacity - 1, {ammoId, std::nullopt});
        } else {
            const auto &ids = weapon.compatibleMagazineDefinitionIds;
            const auto match = std::find_if(ids.begin(), ids.end(), [&](const auto &id) {
                return content.ammunitionFitsMagazine(ammoId, id);
            });
            if (match == ids.end()) return false;
            const auto &mag = content.item(*match);
            const auto magazineAsset = candidate.assets.create(mag, InstalledMagazineLocation{weaponAsset});
            candidate.assets.findMutable(magazineAsset)->magazineRounds.assign(mag.magazineCapacity, {ammoId, std::nullopt});
        }
        candidate.assets.findMutable(weaponAsset)->chamberedRound = MagazineRoundRecord{ammoId, std::nullopt};
        if (armorId) {
            const auto &armor = content.item(*armorId);
            if (!armor.armorProtection || armor.equipmentSlot != EquipmentSlotKind::BodyArmor) return false;
            static_cast<void>(equip(*armorId, EquipmentSlotKind::BodyArmor));
        }
        if (!addSupply(candidate, ammo) || !addSupply(candidate, content.item(alpha_content::medkit))) return false;
        if (calibration) {
            // Give loose parts; installation always goes through the ordinary gunsmith.
            for (const auto &part : content.items())
                if (weaponComponentSlotFor(part,weaponId)) addSupply(candidate,part);
        }
        ++candidate.revision;
        if (!validateProfileState(candidate, content).valid) return false;
        raidActionState_.cancel();
        developerWeaponOverrides_.clear();
        configuredWeaponAssetId_.reset();
        profile_ = std::move(candidate);
        activeWeaponSlot_ = weapon.compatibleEquipmentSlots.front();
        synchronizeActiveAlphaWeapon();
        return true;
    } catch (...) { return false; }
}

bool GameSession::grantDeveloperRangeItem(const ItemDefinitionId &itemId)
{
    if (profileUiCommitPending() || !developerRangeAtConsole()) return false;
    try {
        const auto &item = publishedContentRegistry().item(itemId);
        if (item.compatibilityOnly || (!item.visualAssetsPublished && !item.meleeUse && !item.ammunitionUse && !item.magazineUse)) return false;
        ProfileState candidate = profile_;
        if (!addSupply(candidate, item)) return false;
        ++candidate.revision;
        if (!validateProfileState(candidate, publishedContentRegistry()).valid) return false;
        profile_ = std::move(candidate);
        return true;
    } catch (...) { return false; }
}

bool GameSession::resetDeveloperRangeEnemies(const EnemyCombatDefinitionId &enemy,
    std::size_t pad, std::size_t count)
{
    if (profileUiCommitPending() || !developerRangeAtConsole()) return false;
    try { profile_.baseCorpses.clear();return world_->resetDeveloperRangeEnemies(publishedContentRegistry().enemyCombatDefinition(enemy), pad, count); }
    catch (...) { return false; }
}

bool GameFlow::enterDeveloperRange()
{
    if (state_ != GameFlowState::Base || suspendedRangeSession_ || gameSession_.baseDefenseActive() ||
        gameSession_.profile().pendingRaid || !gameSession_.preparePlayerActivityBoundary() || !gameSession_.checkpointWorldClock()) return false;
    auto range = std::make_unique<GameSession>();
    if (!range->startDeveloperRange()) return false;
    static_assert(std::is_move_assignable_v<GameSession>);
    suspendedRangeSession_ = std::make_unique<GameSession>(std::move(gameSession_));
    gameSession_ = std::move(*range);
    activeBaseFacility_.reset();
    state_ = GameFlowState::Raid;
    return true;
}

bool GameFlow::enterLightingRange(DeveloperLightingPreset preset)
{
#ifdef NDEBUG
    return false;
#else
    if (!lightingRangeProfile_) return false;
    if (state_ != GameFlowState::MainMenu &&
        !(state_ == GameFlowState::Raid && suspendedRangeSession_ && gameSession_.developerLightingPreset())) return false;
    // Keep only the door choice when replaying or comparing darkroom sources.
    // Set it before the first simulation step, even for a single-frame flash.
    const bool closed = isDeveloperLightEffectPreset(preset) &&
        isDeveloperLightEffectPreset(gameSession_.developerLightingPreset()) && !gameSession_.developerLightingDoorOpen();
    auto scene = std::make_unique<GameSession>();
    if (!scene->startDeveloperRange(preset) || (closed && !scene->toggleDeveloperLightingDoor())) return false;
    if (!suspendedRangeSession_)
        suspendedRangeSession_ = std::make_unique<GameSession>(std::move(gameSession_));
    gameSession_ = std::move(*scene);
    state_ = GameFlowState::Raid;
    return true;
#endif
}

bool GameFlow::leaveDeveloperRange() noexcept
{
    if (!suspendedRangeSession_) return false;
    const bool lighting = gameSession_.developerLightingPreset().has_value();
    gameSession_ = std::move(*suspendedRangeSession_);
    suspendedRangeSession_.reset();
    gameSession_.bindBasePlayerWorld(lighting ? nullptr : &baseWorld_);
    state_ = lighting ? GameFlowState::MainMenu : GameFlowState::Base;
    return true;
}

bool GameFlow::completeEnterDeveloperRange(std::uint64_t requestId)
{
    if(state_!=GameFlowState::Base || suspendedRangeSession_ || gameSession_.baseDefenseActive() ||
        gameSession_.profile().pendingRaid || !gameSession_.profileUiCompletionReady(requestId,ProfileUiCompletionKind::WorldBarrier))return false;
    auto range=std::make_unique<GameSession>();if(!range->startDeveloperRange())return false;
    suspendedRangeSession_=std::make_unique<GameSession>(std::move(gameSession_));
    gameSession_=std::move(*range);activeBaseFacility_.reset();state_=GameFlowState::Raid;return true;
}
