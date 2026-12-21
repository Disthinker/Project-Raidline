#pragma once

#include <algorithm>
#include <array>
#include <compare>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <variant>
#include <vector>

#include "content_registry.h"
#include "enemy_variant.h"
#include "grid_inventory.h"
#include "medical_types.h"
#include "raid_intelligence_types.h"
#include "raid_volatile_barrel.h"
#include "raid_map_generation.h"
#include "world_clock.h"
#include "base_wish_types.h"
#include "home_founding_types.h"
#include "base_defense_state.h"
#include "weapon_action_types.h"
#include "player_effects_checkpoint.h"

using AssetInstanceId = std::uint64_t;
using ProfileRevision = std::uint64_t;
using BaseServiceJobId = std::uint64_t;
using RecoveryTaskId = std::uint64_t;

enum class ProfileContainerKind
{
    Stash,
    BaseIntake,
    AssetCompartment,
    LegacyOverflow,
    MedicalReserve
};

inline constexpr InventoryGridSize kMedicalReserveGridSize{4U, 4U};

inline const std::string kFirstBatchDeveloperWarehouseCatalogTransaction{"developer.warehouse_catalog.content_95"};

struct ProfileContainerId
{
    ProfileContainerKind kind{ProfileContainerKind::Stash};
    AssetInstanceId ownerAssetId{};
    std::uint32_t compartmentIndex{};

    [[nodiscard]] static ProfileContainerId stash() noexcept;
    [[nodiscard]] static ProfileContainerId baseIntake() noexcept;
    [[nodiscard]] static ProfileContainerId legacyOverflow() noexcept;
    [[nodiscard]] static ProfileContainerId medicalReserve() noexcept;
    [[nodiscard]] static ProfileContainerId compartment(
        AssetInstanceId ownerAssetId,
        std::uint32_t compartmentIndex) noexcept;

    friend auto operator<=>(
        const ProfileContainerId &,
        const ProfileContainerId &) = default;
};

struct StoredAssetLocation
{
    ProfileContainerId container;
    GridPosition origin;

    friend bool operator==(
        const StoredAssetLocation &,
        const StoredAssetLocation &) = default;
};

struct EquippedAssetLocation
{
    EquipmentSlotKind slot{EquipmentSlotKind::PrimaryWeapon};

    friend bool operator==(
        const EquippedAssetLocation &,
        const EquippedAssetLocation &) = default;
};

struct InstalledMagazineLocation
{
    AssetInstanceId weaponAssetId{};

    friend bool operator==(
        const InstalledMagazineLocation &,
        const InstalledMagazineLocation &) = default;
};

struct RaidGroundAssetLocation
{
    std::string raidId;
    std::uint32_t lootSlotIndex{};

    friend bool operator==(
        const RaidGroundAssetLocation &,
        const RaidGroundAssetLocation &) = default;
};

// A persistent ownership root placed in one Home Region Base site. Children
// stored in the root's compartments continue to follow the root without
// acquiring independent world positions.
struct RaidSceneContainerAssetLocation
{
    std::string raidId;
    RaidSpaceDefinitionId spaceId;
    Vec2 position{};
    friend bool operator==(const RaidSceneContainerAssetLocation &a, const RaidSceneContainerAssetLocation &b)
    { return a.raidId == b.raidId && a.spaceId == b.spaceId && a.position.x == b.position.x && a.position.y == b.position.y; }
};

// One deploy-frozen, non-carryable root. No position means the source enemy
// is still alive; the first accepted death exposes the same asset tree.
enum class RaidCorpseSourceKind { Enemy, FireSupport, ArmedScavenger };

struct RaidCorpseContainerAssetLocation
{
    std::string raidId;
    RaidSpaceDefinitionId spaceId;
    std::string sourceEnemyId;
    std::optional<Vec2> deathPosition;
    RaidCorpseSourceKind sourceKind{RaidCorpseSourceKind::Enemy};
    friend bool operator==(const RaidCorpseContainerAssetLocation &a, const RaidCorpseContainerAssetLocation &b)
    {
        return a.raidId == b.raidId && a.spaceId == b.spaceId && a.sourceEnemyId == b.sourceEnemyId &&
            a.sourceKind == b.sourceKind &&
            a.deathPosition.has_value() == b.deathPosition.has_value() &&
            (!a.deathPosition || (a.deathPosition->x == b.deathPosition->x && a.deathPosition->y == b.deathPosition->y));
    }
};

struct BaseGroundAssetLocation
{
    RegionalBaseSiteDefinitionId baseSiteDefinitionId;
    Vec2 position;
    std::string townRoomId{};

    friend bool operator==(
        const BaseGroundAssetLocation &left,
        const BaseGroundAssetLocation &right) noexcept
    {
        return left.baseSiteDefinitionId == right.baseSiteDefinitionId && left.townRoomId == right.townRoomId &&
            left.position.x == right.position.x &&
            left.position.y == right.position.y;
    }
};

struct BaseServiceAssetLocation
{
    BaseServiceJobId jobId{};

    friend bool operator==(
        const BaseServiceAssetLocation &,
        const BaseServiceAssetLocation &) = default;
};

// A failed Raid transfers only the carried ownership roots into this location.
// Installed magazines and container contents keep their existing parent
// relationship so an entire lost loadout remains one coherent asset tree.
struct LostRaidAssetLocation
{
    std::string recordId;
    EquipmentSlotKind sourceSlot{EquipmentSlotKind::PrimaryWeapon};

    friend bool operator==(
        const LostRaidAssetLocation &,
        const LostRaidAssetLocation &) = default;
};

// An NPC recovery task exclusively owns the complete lost loadout while it is
// in progress or waiting for collection. Children retain their parent
// locations; only the equipment roots move here.
struct RecoveryTaskAssetLocation
{
    RecoveryTaskId taskId{};
    EquipmentSlotKind sourceSlot{EquipmentSlotKind::PrimaryWeapon};

    friend bool operator==(
        const RecoveryTaskAssetLocation &,
        const RecoveryTaskAssetLocation &) = default;
};

struct InstalledWeaponComponentLocation
{
    AssetInstanceId weaponAssetId{};
    friend bool operator==(const InstalledWeaponComponentLocation &, const InstalledWeaponComponentLocation &) = default;
};

struct InstalledDeviceBatteryLocation
{
    AssetInstanceId deviceAssetId{};
    friend bool operator==(const InstalledDeviceBatteryLocation &, const InstalledDeviceBatteryLocation &) = default;
};

struct InstalledHelmetDeviceLocation
{
    AssetInstanceId helmetAssetId{};
    friend bool operator==(const InstalledHelmetDeviceLocation &, const InstalledHelmetDeviceLocation &) = default;
};

// Only replacement-cell overflow uses this root. It is not generated Loot
// and cannot change frozen slot budgets or be loaded outside its active Raid.
struct RaidDroppedBatteryLocation
{
    std::string raidId;
    RaidSpaceDefinitionId spaceId;
    Vec2 position{};
    friend bool operator==(const RaidDroppedBatteryLocation &a, const RaidDroppedBatteryLocation &b)
    { return a.raidId == b.raidId && a.spaceId == b.spaceId && a.position.x == b.position.x && a.position.y == b.position.y; }
};

struct TacticalDeviceState
{
    bool switchOn{}, interrupted{};
    std::uint32_t lowOutputElapsedMs{}, flickerRemainingMs{};
    double outputRemainderMs{};
    friend bool operator==(const TacticalDeviceState &, const TacticalDeviceState &) = default;
};

enum class RaidReloadMagazineRole { NewMagazine, OldMagazine };
enum class RaidReloadKind { Normal, Emergency };
enum class RaidReloadSource { AutomaticChestRig, SelectedChestRig, ExplicitStored };
enum class RaidReloadStage { TakeNew, RemoveOld, InsertNew, StowOld, Chamber };

struct BaseReloadHeldMagazineLocation
{
    WeaponActionScope activity;
    AssetInstanceId weaponAssetId{};
    std::string actionId;
    RaidReloadMagazineRole role{RaidReloadMagazineRole::NewMagazine};
    friend bool operator==(const BaseReloadHeldMagazineLocation &, const BaseReloadHeldMagazineLocation &) = default;
};
struct TrainingHeldMagazineLocation
{
    std::string sessionId;
    AssetInstanceId weaponAssetId{};
    std::string actionId;
    RaidReloadMagazineRole role{RaidReloadMagazineRole::NewMagazine};
    friend bool operator==(const TrainingHeldMagazineLocation &, const TrainingHeldMagazineLocation &) = default;
};
struct TrainingDroppedMagazineLocation
{
    std::string sessionId;
    Vec2 position{};
    friend bool operator==(const TrainingDroppedMagazineLocation &a, const TrainingDroppedMagazineLocation &b)
    { return a.sessionId == b.sessionId && a.position.x == b.position.x && a.position.y == b.position.y; }
};

// A durable recovery description, never a second owner of either magazine.
// On recovery the caller resolves held participants as an interruption; elapsed
// animation time is deliberately not a promise to resume an unfinished action.
struct BaseReloadRecoveryState
{
    WeaponActionScope activity;
    AssetInstanceId weaponAssetId{}, newMagazineAssetId{};
    std::optional<AssetInstanceId> oldMagazineAssetId;
    std::string actionId;
    StoredAssetLocation newSource;
    ItemOrientation newSourceOrientation{ItemOrientation::Degrees0};
    std::optional<StoredAssetLocation> oldReturn;
    ItemOrientation oldReturnOrientation{ItemOrientation::Degrees0};
    RaidReloadKind kind{RaidReloadKind::Normal};
    RaidReloadSource source{RaidReloadSource::AutomaticChestRig};
};

struct BaseCorpseRecord
{
    std::string corpseId;
    WeaponActionScope activity;
    std::uint64_t sourceEnemyId{}, cycleIndex{};
    Vec2 position{}; // frozen death center, not a live actor pointer
    Vec2 size{50, 50};
};

struct RaidReloadHeldMagazineLocation
{
    std::string raidId;
    RaidSpaceDefinitionId spaceId;
    AssetInstanceId weaponAssetId{};
    std::string actionId;
    RaidReloadMagazineRole role{RaidReloadMagazineRole::NewMagazine};
    friend bool operator==(const RaidReloadHeldMagazineLocation &,
                           const RaidReloadHeldMagazineLocation &) = default;
};

struct RaidDroppedMagazineLocation
{
    std::string raidId;
    RaidSpaceDefinitionId spaceId;
    Vec2 position{};
    friend bool operator==(const RaidDroppedMagazineLocation &a,
                           const RaidDroppedMagazineLocation &b)
    { return a.raidId == b.raidId && a.spaceId == b.spaceId &&
        a.position.x == b.position.x && a.position.y == b.position.y; }
};

// Detached magazines retained only by a failed-Raid weapon tree. This does
// not mean installed, does not feed the weapon, and supplies no hidden slots.
struct RetainedRaidMagazineLocation
{
    AssetInstanceId weaponAssetId{};
    RaidReloadMagazineRole role{RaidReloadMagazineRole::NewMagazine};
    friend bool operator==(const RetainedRaidMagazineLocation &,
                           const RetainedRaidMagazineLocation &) = default;
};

struct RaidDroppedBackpackLocation
{
    std::string raidId;
    RaidSpaceDefinitionId spaceId;
    Vec2 position{};

    friend bool operator==(const RaidDroppedBackpackLocation &left,
                           const RaidDroppedBackpackLocation &right) noexcept
    {
        return left.raidId == right.raidId && left.spaceId == right.spaceId &&
            left.position.x == right.position.x && left.position.y == right.position.y;
    }
};

using AssetLocation = std::variant<
    StoredAssetLocation,
    EquippedAssetLocation,
    InstalledMagazineLocation,
    RaidGroundAssetLocation,
    RaidSceneContainerAssetLocation,
    BaseGroundAssetLocation,
    BaseServiceAssetLocation,
    LostRaidAssetLocation,
    RecoveryTaskAssetLocation,
    InstalledWeaponComponentLocation,
    RaidCorpseContainerAssetLocation,
    InstalledDeviceBatteryLocation,
    RaidDroppedBatteryLocation,
    RaidReloadHeldMagazineLocation,
    RaidDroppedMagazineLocation,
    RetainedRaidMagazineLocation,
    BaseReloadHeldMagazineLocation,
    TrainingHeldMagazineLocation,
    TrainingDroppedMagazineLocation,
    InstalledHelmetDeviceLocation,
    RaidDroppedBackpackLocation>;

struct MagazineRoundRecord
{
    ItemDefinitionId definitionId;
    std::optional<std::string> reliefBatchId;

    friend bool operator==(
        const MagazineRoundRecord &,
        const MagazineRoundRecord &) = default;
};

struct AssetRecord
{
    AssetInstanceId instanceId{};
    ItemDefinitionId definitionId;
    std::uint32_t quantity{1};
    ItemOrientation orientation{ItemOrientation::Degrees0};
    std::uint32_t remainingCharges{};
    std::uint32_t currentMaximumDurability{};
    std::uint32_t currentDurability{};
    std::optional<std::string> reliefBatchId;
    std::vector<MagazineRoundRecord> magazineRounds;
    std::optional<MagazineRoundRecord> chamberedRound;
    WeaponMalfunctionType weaponMalfunction{WeaponMalfunctionType::None};
    AssetLocation location{StoredAssetLocation{
        ProfileContainerId::stash(),
        GridPosition{}}};
    std::optional<TacticalDeviceState> deviceState;
    std::optional<WeaponFireMode> fireMode;
};

enum class WeaponReliabilityTier
{
    Reliable,
    Worn,
    HighRisk,
    Critical,
    Broken
};

[[nodiscard]] WeaponReliabilityTier weaponReliabilityTier(
    const AssetRecord &weapon,
    const ItemDefinition &definition) noexcept;

class AssetRegistry
{
public:
    AssetRegistry() = default;
    AssetRegistry(const AssetRegistry &) = default;
    AssetRegistry(AssetRegistry &&) noexcept = default;
    AssetRegistry &operator=(AssetRegistry &&) noexcept = default;
    // Deep-copy assignment reuses matching stable-ID nodes. Like std::map
    // assignment, allocation failure provides only the basic guarantee for
    // this destination; callers needing atomicity must assign private scratch.
    AssetRegistry &operator=(const AssetRegistry &source);

    [[nodiscard]] AssetInstanceId nextAssetId() const noexcept;
    void setNextAssetIdForLoad(AssetInstanceId nextAssetId);

    [[nodiscard]] AssetInstanceId create(
        const ItemDefinition &definition,
        AssetLocation location,
        std::uint32_t quantity = 1,
        std::optional<std::string> reliefBatchId = std::nullopt);

    [[nodiscard]] bool insertLoaded(AssetRecord record);
    [[nodiscard]] bool erase(AssetInstanceId instanceId) noexcept;

    [[nodiscard]] const AssetRecord *find(
        AssetInstanceId instanceId) const noexcept;
    [[nodiscard]] AssetRecord *findMutable(
        AssetInstanceId instanceId) noexcept;

    [[nodiscard]] const std::map<AssetInstanceId, AssetRecord> &
    records() const noexcept;

private:
    AssetInstanceId nextAssetId_{1};
    std::map<AssetInstanceId, AssetRecord> records_;
};

enum class TutorialProgress
{
    FindStorage,
    PrepareLoadout,
    FindRaidGate,
    Complete
};

enum class RaidResultOutcome
{
    Extracted,
    PlayerDead,
    ActiveQuit,
    AbnormalQuit
};

inline constexpr std::uint32_t kLostRaidRecordRetainedSettlementCount = 3U;

enum class RaidSquadRole { Fire, Support, Sniper };
enum class RaidSquadResidentStatus { Ready, Wounded, Missing };

struct RaidSquadResident
{
    RaidSquadResidentStatus status{RaidSquadResidentStatus::Ready};
    std::uint64_t replacementReadyMinute{};
    std::uint32_t generation{1};
    friend bool operator==(const RaidSquadResident &, const RaidSquadResident &) = default;
};

enum class LostRaidRecordKind { Player, FireSupport, SpecialistSupport, SpecialistSniper };

struct LostRaidRecord
{
    std::string recordId;
    std::string raidId;
    std::string settlementId;
    MapDefinitionId mapDefinitionId;
    std::string difficulty;
    RaidResultOutcome outcome{RaidResultOutcome::PlayerDead};
    std::uint64_t createdWorldMinute{};
    std::uint32_t subsequentRaidSettlementCount{};
    LostRaidRecordKind kind{LostRaidRecordKind::Player};

    friend bool operator==(
        const LostRaidRecord &,
        const LostRaidRecord &) = default;
};

struct RecoveryTask
{
    RecoveryTaskId taskId{};
    LostRaidRecord sourceRecord;
    std::uint32_t paidCurrency{};
    std::uint64_t startedWorldMinute{};
    std::uint64_t completionWorldMinute{};
    bool readyForCollection{};
    std::set<AssetInstanceId> recoveredAssetIds;

    friend bool operator==(
        const RecoveryTask &,
        const RecoveryTask &) = default;
};

struct RaidEnemySnapshot
{
    Vec2 position{};
    Vec2 size{50.0F, 50.0F};
    int maximumHealth{};
    RaidSpaceDefinitionId spaceId{outdoorRaidSpaceId()};
    std::string encounterGroupInstanceId;
    std::optional<EnemyArmorState> torsoArmor;
    std::string sourceEnemyId;
    std::optional<EnemyVariantSnapshot> variant;

    friend bool operator==(
        const RaidEnemySnapshot &left,
        const RaidEnemySnapshot &right)
    {
        return left.position.x == right.position.x &&
            left.position.y == right.position.y &&
            left.size.x == right.size.x && left.size.y == right.size.y &&
            left.maximumHealth == right.maximumHealth &&
            left.spaceId == right.spaceId &&
            left.encounterGroupInstanceId ==
                right.encounterGroupInstanceId && left.torsoArmor == right.torsoArmor &&
            left.sourceEnemyId == right.sourceEnemyId && left.variant == right.variant;
    }
};

struct RaidArmedScavengerSnapshot
{
    std::string sourceEnemyId;
    AssetInstanceId corpseAssetId{};
    AssetInstanceId pistolAssetId{};
    AssetInstanceId firstMagazineId{};
    AssetInstanceId secondMagazineId{};

    std::optional<Vec2> retreatPoint;
    bool escaped{};
    friend bool operator==(const RaidArmedScavengerSnapshot &a, const RaidArmedScavengerSnapshot &b)
    {
        return a.sourceEnemyId == b.sourceEnemyId && a.corpseAssetId == b.corpseAssetId &&
            a.pistolAssetId == b.pistolAssetId && a.firstMagazineId == b.firstMagazineId &&
            a.secondMagazineId == b.secondMagazineId && a.escaped == b.escaped &&
            a.retreatPoint.has_value() == b.retreatPoint.has_value() &&
            (!a.retreatPoint || (a.retreatPoint->x == b.retreatPoint->x && a.retreatPoint->y == b.retreatPoint->y));
    }
};

struct RaidEncounterGroupSnapshot
{
    std::string instanceId;
    std::string definitionId;
    RaidEncounterKind kind{RaidEncounterKind::Guard};
    RaidSpaceDefinitionId spaceId{outdoorRaidSpaceId()};
    Vec2 homePosition{};
    std::vector<Vec2> patrolPoints;
    std::vector<std::uint32_t> memberEnemyIndices;
    float activationDistance{240.0F};

    friend bool operator==(
        const RaidEncounterGroupSnapshot &left,
        const RaidEncounterGroupSnapshot &right)
    {
        return left.instanceId == right.instanceId &&
            left.definitionId == right.definitionId &&
            left.kind == right.kind && left.spaceId == right.spaceId &&
            left.homePosition.x == right.homePosition.x &&
            left.homePosition.y == right.homePosition.y &&
            left.memberEnemyIndices == right.memberEnemyIndices &&
            left.activationDistance == right.activationDistance &&
            left.patrolPoints.size() == right.patrolPoints.size() &&
            std::equal(
                left.patrolPoints.begin(), left.patrolPoints.end(),
                right.patrolPoints.begin(),
                [](Vec2 first, Vec2 second)
                { return first.x == second.x && first.y == second.y; });
    }
};

struct RaidLootSnapshot
{
    AssetInstanceId assetId{};
    ItemDefinitionId definitionId;
    std::uint32_t quantity{};
    std::uint32_t slotIndex{};
    Vec2 position{};
    bool requiresHighRisk{};
    bool collected{};
    RaidSpaceDefinitionId spaceId{outdoorRaidSpaceId()};
    std::string resourcePointInstanceId;
    std::uint32_t resourcePointSlotIndex{};
    AssetInstanceId sceneContainerAssetId{};
    AssetInstanceId corpseContainerAssetId{};

    friend bool operator==(
        const RaidLootSnapshot &left,
        const RaidLootSnapshot &right)
    {
        return left.assetId == right.assetId &&
            left.definitionId == right.definitionId &&
            left.quantity == right.quantity &&
            left.slotIndex == right.slotIndex &&
            left.position.x == right.position.x &&
            left.position.y == right.position.y &&
            left.requiresHighRisk == right.requiresHighRisk &&
            left.collected == right.collected &&
            left.spaceId == right.spaceId &&
            left.resourcePointInstanceId ==
                right.resourcePointInstanceId &&
            left.resourcePointSlotIndex ==
                right.resourcePointSlotIndex &&
            left.sceneContainerAssetId == right.sceneContainerAssetId &&
            left.corpseContainerAssetId == right.corpseContainerAssetId;
    }
};

// A pending self-recovery snapshot is a non-owning reference until the cache
// is opened. Asset ownership remains with LostRaidRecord before that atomic
// transition, then moves to RaidGround/one carried tree.
struct RaidSelfRecoveryRootSnapshot
{
    AssetInstanceId assetId{};
    EquipmentSlotKind sourceSlot{EquipmentSlotKind::PrimaryWeapon};
    std::uint32_t lootSlotIndex{};
    Vec2 position{};

    friend bool operator==(
        const RaidSelfRecoveryRootSnapshot &,
        const RaidSelfRecoveryRootSnapshot &) = default;
};

struct RaidLostWeaponPursuitSnapshot
{
    Vec2 carrierSpawn{};
    std::array<Vec2, 2> patrolPoints{};
    ContentRect searchArea;
    Vec2 fallbackSearchPosition{};
    AssetInstanceId corpseAssetId{};
    std::optional<Vec2> deathPosition;
    bool claimed{};

    friend bool operator==(const RaidLostWeaponPursuitSnapshot &left,
                           const RaidLostWeaponPursuitSnapshot &right) noexcept
    {
        const auto same = [](Vec2 a, Vec2 b) { return a.x == b.x && a.y == b.y; };
        return same(left.carrierSpawn, right.carrierSpawn) &&
            same(left.patrolPoints[0], right.patrolPoints[0]) &&
            same(left.patrolPoints[1], right.patrolPoints[1]) &&
            left.searchArea == right.searchArea &&
            same(left.fallbackSearchPosition, right.fallbackSearchPosition) &&
            left.corpseAssetId == right.corpseAssetId &&
            left.deathPosition.has_value() == right.deathPosition.has_value() &&
            (!left.deathPosition || same(*left.deathPosition, *right.deathPosition)) &&
            left.claimed == right.claimed;
    }
};

struct RaidSelfRecoverySnapshot
{
    LostRaidRecord sourceRecord;
    Vec2 cachePosition{};
    float interactionDurationSeconds{2.0F};
    bool opened{};
    std::vector<RaidSelfRecoveryRootSnapshot> roots;
    std::optional<RaidLostWeaponPursuitSnapshot> pursuit;

    friend bool operator==(
        const RaidSelfRecoverySnapshot &,
        const RaidSelfRecoverySnapshot &) = default;
};

struct RaidInteriorSnapshot
{
    RaidSpaceDefinitionId id;
    std::string displayName;
    bool layoutKnown{};
    Vec2 worldSize{};
    ContentRect exteriorEntrance;
    Vec2 exteriorReturn{};
    Vec2 interiorSpawn{};
    ContentRect interiorExit;
    std::vector<ContentRect> ballisticBlockers;

    friend bool operator==(
        const RaidInteriorSnapshot &left,
        const RaidInteriorSnapshot &right)
    {
        return left.id == right.id &&
            left.displayName == right.displayName &&
            left.layoutKnown == right.layoutKnown &&
            left.worldSize.x == right.worldSize.x &&
            left.worldSize.y == right.worldSize.y &&
            left.exteriorEntrance == right.exteriorEntrance &&
            left.exteriorReturn.x == right.exteriorReturn.x &&
            left.exteriorReturn.y == right.exteriorReturn.y &&
            left.interiorSpawn.x == right.interiorSpawn.x &&
            left.interiorSpawn.y == right.interiorSpawn.y &&
            left.interiorExit == right.interiorExit &&
            left.ballisticBlockers == right.ballisticBlockers;
    }
};

struct BaseResourceState
{
    BaseResourceBundle pool{40, 40, 40, 40};
    BaseResourceBundle lastShortfall;
    std::uint64_t resolvedDemandCycleCount{};

    friend bool operator==(
        const BaseResourceState &,
        const BaseResourceState &) = default;
};

// A supply assignment authorizes the Base to consume a matching owned item
// definition for one specific need. The item stays in its real inventory
// location until a world-time demand boundary actually consumes it.
struct BaseSupplyPolicyState
{
    std::map<ItemDefinitionId, BaseSupplyCategory> assignments;

    friend bool operator==(
        const BaseSupplyPolicyState &,
        const BaseSupplyPolicyState &) = default;
};

inline constexpr std::size_t kBaseResidentProfessionCount = 4U;

using BaseProfessionCounts =
    std::array<std::uint32_t, kBaseResidentProfessionCount>;

struct ResidentMedicalReservePolicy
{
    bool automaticAdmission{};
    std::array<BaseResidentProfession, kBaseResidentProfessionCount> professionPriority{
        BaseResidentProfession::Medical, BaseResidentProfession::Engineering,
        BaseResidentProfession::Combat, BaseResidentProfession::General};

    friend bool operator==(const ResidentMedicalReservePolicy &, const ResidentMedicalReservePolicy &) = default;
};

struct RaidRescueSnapshot
{
    RescueDefinitionId definitionId;
    RaidRescueSubjectKind subjectKind{RaidRescueSubjectKind::OrdinaryResidents};
    ContentRect transferPoint;
    float interactionDurationSeconds{};
    std::uint32_t ordinaryResidentCount{};
    std::uint32_t injuredResidentCount{};
    BaseResidentProfession profession{BaseResidentProfession::General};
    bool secured{};
    std::optional<Vec2> escortStart;

    friend bool operator==(const RaidRescueSnapshot &a, const RaidRescueSnapshot &b)
    {
        return a.definitionId == b.definitionId && a.subjectKind == b.subjectKind &&
            a.transferPoint == b.transferPoint && a.interactionDurationSeconds == b.interactionDurationSeconds &&
            a.ordinaryResidentCount == b.ordinaryResidentCount && a.injuredResidentCount == b.injuredResidentCount &&
            a.profession == b.profession && a.secured == b.secured &&
            a.escortStart.has_value() == b.escortStart.has_value() &&
            (!a.escortStart || (a.escortStart->x == b.escortStart->x && a.escortStart->y == b.escortStart->y));
    }
};

// Ordinary residents are deliberately aggregated. The player and future
// named NPCs have separate ownership and are not counted here.
enum class BaseRationPolicy { Standard, Conserve };

struct BasePopulationState
{
    std::uint32_t ordinaryResidents{8};
    std::uint32_t bedCapacity{10};
    std::uint32_t injuredResidents{};
    BaseProfessionCounts professionResidents{6U, 1U, 1U, 0U};
    BaseProfessionCounts injuredByProfession{};

    BasePopulationState() = default;

    BasePopulationState(
        std::uint32_t ordinary,
        std::uint32_t beds,
        std::uint32_t injured = 0U) noexcept
        : ordinaryResidents{ordinary},
          bedCapacity{beds},
          injuredResidents{injured}
    {
        const std::uint32_t specialists = std::min(ordinary, 2U);
        professionResidents = {
            ordinary - specialists,
            specialists >= 1U ? 1U : 0U,
            specialists >= 2U ? 1U : 0U,
            0U};
        injuredByProfession[static_cast<std::size_t>(
            BaseResidentProfession::General)] = injured;
    }

    friend bool operator==(
        const BasePopulationState &,
        const BasePopulationState &) = default;
};

struct BaseWorkforceState
{
    std::optional<BaseResidentProfession> workshopWorker{
        BaseResidentProfession::Engineering};
    std::optional<BaseResidentProfession> medicalWorker{
        BaseResidentProfession::Medical};

    friend bool operator==(
        const BaseWorkforceState &,
        const BaseWorkforceState &) = default;
};

struct RegionalOutpostState
{
    bool unlocked{};
    bool established{};
    bool disrupted{};
    BaseProfessionCounts assignedStaff{};
    std::uint32_t shortcutOperationsSinceRestoration{};

    friend bool operator==(
        const RegionalOutpostState &,
        const RegionalOutpostState &) = default;
};

struct RegionalBaseSiteState
{
    bool unlocked{};
    bool uniqueFeatureRepaired{};

    friend bool operator==(
        const RegionalBaseSiteState &,
        const RegionalBaseSiteState &) = default;
};

struct TechnologyCoreState
{
    std::string instanceId;
    RegionalBaseSiteDefinitionId baseSiteDefinitionId;

    friend bool operator==(
        const TechnologyCoreState &,
        const TechnologyCoreState &) = default;
};

struct RegionalOperationsState
{
    RegionNodeDefinitionId activeBaseNodeId;
    TechnologyCoreState technologyCore;
    std::map<RegionalBaseSiteDefinitionId, RegionalBaseSiteState> baseSites;
    std::map<RegionalOutpostDefinitionId, RegionalOutpostState> outposts;

    friend bool operator==(
        const RegionalOperationsState &,
        const RegionalOperationsState &) = default;
};

enum class BaseSiegeOutcome
{
    None,
    Defended,
    SoftFailure
};

struct BaseSiegeState
{
    std::uint32_t raidThreatUnits{};
    std::uint32_t populationThreatUnits{};
    std::uint32_t siteThreatUnits{};
    std::uint64_t resolvedDayCount{};
    std::uint64_t safeUntilWorldMinute{
        kInitialWorldMinute + 3U * kWorldMinutesPerDay};
    bool warningActive{};
    std::uint32_t warningRemainingSeconds{};
    std::uint64_t siegeSequence{};
    bool autoDefensePresetSaved{};
    BaseSiegeOutcome lastOutcome{BaseSiegeOutcome::None};
    std::uint32_t lastSecuritySpent{};
    std::uint32_t lastPopulationLost{};
    // Zero preserves pre-v46 historical state without inventing event IDs.
    std::uint64_t lastResolvedSequence{};

    friend bool operator==(
        const BaseSiegeState &,
        const BaseSiegeState &) = default;
};

enum class BaseMoraleTier
{
    Low,
    Stable,
    High
};

enum class BaseMoraleTrend
{
    Falling,
    Steady,
    Rising
};

struct BaseMoraleDailyLedger
{
    std::uint64_t dayIndex{};
    BaseResourceBundle resourceShortfall;
    std::uint32_t bedShortfall{};
    std::uint64_t fulfilledWishCount{};
    std::uint64_t missedWishCount{};
    std::uint64_t positiveEventCount{};
    std::uint64_t negativeEventCount{};
    std::int32_t netScore{};
    bool rationPolicyLimited{};

    friend bool operator==(
        const BaseMoraleDailyLedger &,
        const BaseMoraleDailyLedger &) = default;
};

struct BaseMoraleState
{
    BaseMoraleTier tier{BaseMoraleTier::Stable};
    BaseMoraleTrend trend{BaseMoraleTrend::Steady};
    std::uint64_t resolvedDayCount{};
    std::uint64_t consecutiveLowDays{};
    std::uint32_t supportedRecoveryDays{};
    std::uint64_t pendingFulfilledWishCount{};
    std::uint64_t pendingMissedWishCount{};
    std::uint64_t pendingPositiveEventCount{};
    std::uint64_t pendingNegativeEventCount{};
    BaseMoraleDailyLedger lastLedger;

    friend bool operator==(
        const BaseMoraleState &,
        const BaseMoraleState &) = default;
};

struct BaseCommunityEventState
{
    BaseCommunityEventDefinitionId definitionId;
    std::uint64_t cycleIndex{};

    friend bool operator==(
        const BaseCommunityEventState &,
        const BaseCommunityEventState &) = default;
};

enum class BaseEmergencyPowerTarget { Workshop, ResidentMedical };

struct BaseEmergencyPowerState
{
    BaseEmergencyPowerTarget target{BaseEmergencyPowerTarget::Workshop};
    std::uint32_t remainingMinutes{};
    std::optional<BaseServiceJobId> activeJobId;
    std::uint64_t advancedThroughWorldMinute{};

    friend bool operator==(const BaseEmergencyPowerState &, const BaseEmergencyPowerState &) = default;
};

struct ActiveResidentTreatment
{
    BaseServiceJobId jobId{};
    std::uint64_t startedWorldMinute{};
    std::uint64_t completionWorldMinute{};
    std::uint32_t consumedContribution{};
    BaseResidentProfession patientProfession{BaseResidentProfession::General};
    BaseResidentProfession workerProfession{BaseResidentProfession::General};
    std::uint32_t emergencyPowerBonusMinutes{};
    bool usesMedicalReserve{};
    std::optional<RaidSquadRole> squadPatient;

    friend bool operator==(
        const ActiveResidentTreatment &,
        const ActiveResidentTreatment &) = default;
};

struct BaseResidentMedicalState
{
    std::optional<ActiveResidentTreatment> activeTreatment;

    friend bool operator==(
        const BaseResidentMedicalState &,
        const BaseResidentMedicalState &) = default;
};

struct BaseManufacturingOrder
{
    BaseServiceJobId jobId{};
    BaseManufacturingRecipeDefinitionId recipeDefinitionId;
    std::uint32_t committedWorkers{};
    BaseResidentProfession workerProfession{BaseResidentProfession::General};
    std::uint64_t startedWorldMinute{};
    std::uint64_t completionWorldMinute{};
    std::vector<AssetInstanceId> inputAssetIds;
    AssetInstanceId outputAssetId{};
    bool outputReady{};
    std::uint32_t emergencyPowerBonusMinutes{};
    std::uint32_t expediteMinutesSaved{};

    friend bool operator==(
        const BaseManufacturingOrder &,
        const BaseManufacturingOrder &) = default;
};

struct BaseEngineeringTrainingOrder
{
    BaseServiceJobId jobId{};
    std::uint32_t remainingMinutes{};
    std::uint64_t updatedThroughWorldMinute{};
    std::vector<AssetInstanceId> inputAssetIds;

    friend bool operator==(
        const BaseEngineeringTrainingOrder &,
        const BaseEngineeringTrainingOrder &) = default;
};

struct BaseManufacturingState
{
    std::optional<BaseManufacturingOrder> activeOrder;
    bool armorRepairRecipeUnlocked{};

    friend bool operator==(
        const BaseManufacturingState &,
        const BaseManufacturingState &) = default;
};

struct ActiveBaseConstructionProject
{
    BaseConstructionProjectDefinitionId definitionId;
    std::uint32_t lockedMaterialUnits{};
    std::uint32_t committedWorkers{};
    std::uint64_t startedWorldMinute{};
    std::uint64_t completionWorldMinute{};

    friend bool operator==(
        const ActiveBaseConstructionProject &,
        const ActiveBaseConstructionProject &) = default;
};

struct BaseConstructionState
{
    enum class FacilityPlacement
    {
        Installed,
        Reserve
    };

    std::uint32_t materialUnits{};
    std::uint32_t dormitoryLevel{1};
    std::uint32_t kitchenWaterLevel{};
    std::uint32_t workshopLevel{1};
    std::uint32_t medicalLevel{1};
    std::map<BaseFacilityDefinitionId, FacilityPlacement> facilities;
    std::map<BaseFacilityDefinitionId, std::uint64_t>
        facilityReserveStartedWorldMinutes;
    std::optional<ActiveBaseConstructionProject> activeProject;

    friend bool operator==(
        const BaseConstructionState &,
        const BaseConstructionState &) = default;
};

// Home Region perimeter outings share the Base scene, but not the Raid
// lifecycle. Their sparse, finite world facts are persisted so reopening the
// game or crossing the safe boundary cannot reroll the current cycle.
struct HomePerimeterEnemySnapshot
{
    std::uint32_t localId{};
    Vec2 spawnPosition{};
    Vec2 position{};
    Vec2 size{50.0F, 50.0F};
    int maximumHealth{3};
    int health{3};

    friend bool operator==(
        const HomePerimeterEnemySnapshot &left,
        const HomePerimeterEnemySnapshot &right) noexcept
    {
        return left.localId == right.localId &&
            left.spawnPosition.x == right.spawnPosition.x &&
            left.spawnPosition.y == right.spawnPosition.y &&
            left.position.x == right.position.x &&
            left.position.y == right.position.y &&
            left.size.x == right.size.x && left.size.y == right.size.y &&
            left.maximumHealth == right.maximumHealth &&
            left.health == right.health;
    }
};

struct HomePerimeterSiteSnapshot
{
    RegionalBaseSiteDefinitionId baseSiteDefinitionId;
    std::uint64_t cycleIndex{};
    std::uint64_t seed{};
    std::vector<HomePerimeterEnemySnapshot> enemies;
    std::vector<AssetInstanceId> lootAssetIds;

    friend bool operator==(
        const HomePerimeterSiteSnapshot &,
        const HomePerimeterSiteSnapshot &) = default;
};

struct HomePerimeterOutingState
{
    std::string outingId;
    RegionalBaseSiteDefinitionId baseSiteDefinitionId;
    std::uint64_t cycleIndex{};

    friend bool operator==(
        const HomePerimeterOutingState &,
        const HomePerimeterOutingState &) = default;
};

struct HomePerimeterState
{
    std::map<RegionalBaseSiteDefinitionId, HomePerimeterSiteSnapshot> sites;
    std::optional<HomePerimeterOutingState> activeOuting;
    std::set<std::string> committedResults;

    friend bool operator==(
        const HomePerimeterState &,
        const HomePerimeterState &) = default;
};

struct BaseFacilityLayoutState
{
    // Centers are normalized within each site's Base parcel so the layout
    // remains stable while site-specific world placement stays data-driven.
    std::map<
        RegionalBaseSiteDefinitionId,
        std::map<BaseFacilityDefinitionId, Vec2>> placements;

    friend bool operator==(
        const BaseFacilityLayoutState &left,
        const BaseFacilityLayoutState &right)
    {
        if (left.placements.size() != right.placements.size())
            return false;
        for (const auto &[siteDefinitionId, leftFacilities] :
             left.placements)
        {
            const auto rightSite = right.placements.find(siteDefinitionId);
            if (rightSite == right.placements.end() ||
                leftFacilities.size() != rightSite->second.size())
                return false;
            for (const auto &[facilityDefinitionId, leftCenter] :
                 leftFacilities)
            {
                const auto rightFacility = rightSite->second.find(
                    facilityDefinitionId);
                if (rightFacility == rightSite->second.end() ||
                    leftCenter.x != rightFacility->second.x ||
                    leftCenter.y != rightFacility->second.y)
                    return false;
            }
        }
        return true;
    }
};

struct BasePriorityWishState
{
    BasePriorityDefinitionId definitionId;
    bool fulfilled{};

    friend bool operator==(
        const BasePriorityWishState &,
        const BasePriorityWishState &) = default;
};

struct BasePriorityState
{
    std::uint64_t cycleIndex{};
    std::uint32_t frozenPopulation{};
    std::vector<BasePriorityWishState> wishes;
    std::uint64_t missedCycleCount{};
    bool migratedLegacyCycle{};
    std::optional<BaseWishInstanceId> focus;

    friend bool operator==(
        const BasePriorityState &,
        const BasePriorityState &) = default;
};

struct GunsmithMaintenanceJob
{
    BaseServiceJobId jobId{};
    AssetInstanceId weaponAssetId{};
    GridPosition returnOrigin;
    std::uint64_t startedWorldMinute{};
    std::uint64_t completionWorldMinute{};
    std::uint32_t paidCurrency{};
    std::uint32_t targetFactoryDurabilityCenti{};

    friend bool operator==(
        const GunsmithMaintenanceJob &,
        const GunsmithMaintenanceJob &) = default;
};

struct RaidTravelSnapshot
{
    std::uint32_t outboundMinutes{};
    std::uint32_t returnMinutes{};
    std::uint32_t failureRegroupMinutes{};
    WorldClockState startingWorldClock;
    BaseResourceState startingBaseResources;
    BasePriorityState startingBasePriority;
    BaseMoraleState startingBaseMorale;
    BaseCommunityEventState startingBaseCommunityEvent;
    BaseConstructionState startingBaseConstruction;
    BaseWorkforceState startingBaseWorkforce;
    std::uint32_t startingBedCapacity{10};
    std::uint32_t startingInjuredResidents{};
    BaseProfessionCounts startingInjuredByProfession{};
    BaseResidentMedicalState startingResidentMedical;
    RaidIntelligenceArchiveState startingRaidIntelligence;
    std::vector<RegionRouteDefinitionId> routeIds;
    RegionalOperationsState startingRegionalOperations;
    BaseSiegeState startingBaseSiege;
    std::optional<BaseEmergencyPowerState> startingEmergencyPower;
    std::uint32_t startingManufacturingPowerBonusMinutes{};

    friend bool operator==(
        const RaidTravelSnapshot &,
        const RaidTravelSnapshot &) = default;
};

struct RegionalOutpostRestorationSnapshot
{
    RegionalOutpostDefinitionId outpostDefinitionId;
    bool objectiveSecured{};

    friend bool operator==(
        const RegionalOutpostRestorationSnapshot &,
        const RegionalOutpostRestorationSnapshot &) = default;
};

struct RegionalBaseSiteClearanceSnapshot
{
    RegionalBaseSiteDefinitionId baseSiteDefinitionId;
    bool objectiveSecured{};

    friend bool operator==(
        const RegionalBaseSiteClearanceSnapshot &,
        const RegionalBaseSiteClearanceSnapshot &) = default;
};

struct BasePerimeterSweepSnapshot
{
    RegionalBaseSiteDefinitionId baseSiteDefinitionId;
    std::uint32_t threatReductionUnits{};
    bool objectiveSecured{};

    friend bool operator==(
        const BasePerimeterSweepSnapshot &,
        const BasePerimeterSweepSnapshot &) = default;
};

struct RaidHighRiskPressureSpawnSnapshot
{
    std::string anchorId;
    Vec2 position{};
    Vec2 size{};
    int maximumHealth{};

    friend bool operator==(
        const RaidHighRiskPressureSpawnSnapshot &left,
        const RaidHighRiskPressureSpawnSnapshot &right)
    {
        return left.anchorId == right.anchorId &&
            left.position.x == right.position.x &&
            left.position.y == right.position.y &&
            left.size.x == right.size.x &&
            left.size.y == right.size.y &&
            left.maximumHealth == right.maximumHealth;
    }
};

struct RaidHighRiskCrisisSnapshot
{
    std::string definitionId;
    std::string displayName;
    std::string warning;
    std::uint16_t districtInstanceId{};
    std::string resourcePointInstanceId;
    ContentRect focusArea;
    float initialWaveDelaySeconds{};
    float waveIntervalSeconds{};
    std::uint32_t waveSize{};
    std::uint32_t activeEnemyCap{};
    LootTableDefinitionId advancedLootTableId;
    std::vector<RaidHighRiskPressureSpawnSnapshot> pressureSpawns;
    std::optional<RaidRoadBlockadeSnapshot> roadBlockade;

    friend bool operator==(
        const RaidHighRiskCrisisSnapshot &left,
        const RaidHighRiskCrisisSnapshot &right)
    {
        return left.definitionId == right.definitionId &&
            left.displayName == right.displayName &&
            left.warning == right.warning &&
            left.districtInstanceId == right.districtInstanceId &&
            left.resourcePointInstanceId ==
                right.resourcePointInstanceId &&
            left.focusArea == right.focusArea &&
            left.initialWaveDelaySeconds ==
                right.initialWaveDelaySeconds &&
            left.waveIntervalSeconds == right.waveIntervalSeconds &&
            left.waveSize == right.waveSize &&
            left.activeEnemyCap == right.activeEnemyCap &&
            left.advancedLootTableId == right.advancedLootTableId &&
            left.pressureSpawns == right.pressureSpawns &&
            left.roadBlockade == right.roadBlockade;
    }
};

struct RaidCredentialExtractionSnapshot
{
    RaidCredentialExtractionDefinition definition;
    bool unlockedAtDeploy{};
    bool investigationCompleted{};
    std::string rulesVersion{"credential-extraction-1"};
};

struct RaidPickBoxSnapshot
{
    AssetInstanceId containerAssetId{};
    bool unlocked{};
    std::uint32_t attempts{};
};

inline const RaidSpaceDefinitionId kRaidPickBoxOffice{"raid_space.frontier_exchange.office"};
// North of the desk. Its 72-unit interaction reach must stay disjoint
// from the credential documents at (540,190), also with a 72-unit reach.
inline constexpr Vec2 kRaidPickBoxPosition{410, 102};

struct RaidSealedFreightCrateSnapshot
{
    AssetInstanceId containerAssetId{};
    bool unlocked{};
};

struct RaidFieldCacheSnapshot
{
    AssetInstanceId rewardAssetId{};
    std::optional<AssetInstanceId> decodedDocumentId;
    friend bool operator==(const RaidFieldCacheSnapshot &, const RaidFieldCacheSnapshot &) = default;
};

struct RaidFieldIntelligenceTrade
{
    Vec2 position{};
    RaidIntelligenceCategory extraCategory{RaidIntelligenceCategory::Resource};
    std::uint32_t balance{};
    bool fileSold{};
    bool frontierTransportPurchased{};
    bool transportPurchased{};
    bool extraPurchased{};
    std::array<bool, 2> bartered{};
    [[nodiscard]] bool hasBarteredOffer() const noexcept { return bartered[0] || bartered[1]; }
};

struct RaidFireSupportLoadout
{
    AssetInstanceId rifleAssetId{};
    std::optional<AssetInstanceId> spareMagazineAssetId;

    friend bool operator==(const RaidFireSupportLoadout &, const RaidFireSupportLoadout &) = default;
};

struct RaidFireSupportLoan
{
    AssetInstanceId assetId{};
    GridPosition returnOrigin;
    ItemOrientation originalOrientation{ItemOrientation::Degrees0};

    friend bool operator==(const RaidFireSupportLoan &, const RaidFireSupportLoan &) = default;
};

struct RaidSquadLoadout
{
    RaidSquadRole role{};
    AssetInstanceId weaponAssetId{};
    std::vector<AssetInstanceId> cargoAssetIds;
    friend bool operator==(const RaidSquadLoadout &, const RaidSquadLoadout &) = default;
};

struct RaidSquadMember
{
    RaidSquadRole role{};
    AssetInstanceId containerAssetId{};
    RaidFireSupportLoan weapon;
    std::vector<RaidFireSupportLoan> cargo;
    int health{100};
    friend bool operator==(const RaidSquadMember &, const RaidSquadMember &) = default;
};

struct RaidFireSupportSnapshot
{
    AssetInstanceId containerAssetId{};
    RaidFireSupportLoan rifle;
    std::optional<RaidFireSupportLoan> spareMagazine;

    friend bool operator==(const RaidFireSupportSnapshot &, const RaidFireSupportSnapshot &) = default;
};

struct RaidFireSupportReplacement
{
    std::string deathSettlementId;
    std::uint64_t readyWorldMinute{};

    friend bool operator==(const RaidFireSupportReplacement &, const RaidFireSupportReplacement &) = default;
};

struct RaidFireSupportResult
{
    bool died{};
    std::uint32_t returnedLoanCount{};
    std::optional<std::string> lostRecordId;

    friend bool operator==(const RaidFireSupportResult &, const RaidFireSupportResult &) = default;
};

struct PendingRaidSnapshot
{
    std::string raidId;
    std::string settlementId;
    std::string rulesVersion;
    MapDefinitionId mapDefinitionId;
    std::uint64_t seed{};
    std::string spawnExtractionPairId;
    EnemyDeploymentDefinitionId enemyDeploymentId;
    Vec2 playerSpawn{};
    ContentRect extractionPoint;
    std::vector<RaidEnemySnapshot> enemies;
    std::vector<RaidArmedScavengerSnapshot> armedScavengers;
    std::vector<RaidVolatileBarrelSpawn> volatileBarrels;
    std::vector<RaidEncounterGroupSnapshot> encounterGroups;
    std::vector<RaidLootSnapshot> loot;
    std::optional<AssetRegistry> startingAssets; // Exact pre-deploy assets for Raid rollback.
    std::optional<RaidRescueSnapshot> rescue;
    std::optional<RaidRescueSnapshot> nightRendezvous;
    std::optional<RaidCredentialExtractionSnapshot> credentialExtraction;
    std::optional<RaidSelfRecoverySnapshot> selfRecovery;
    std::optional<RegionalOutpostRestorationSnapshot> outpostRestoration;
    std::optional<RegionalBaseSiteClearanceSnapshot> baseSiteClearance;
    std::optional<BasePerimeterSweepSnapshot> basePerimeterSweep;
    std::optional<RaidHighRiskCrisisSnapshot> highRiskCrisis;
    RaidGeneratedMapLayout spatialLayout;
    std::vector<RaidInteriorSnapshot> interiors;
    std::vector<AssetInstanceId> carriedRootAssetIds;
    int startingHealth{100};
    MedicalStatusState startingMedicalStatus;
    RaidIntelligenceLoadout intelligence;
    RaidTravelSnapshot travel;
    std::optional<BaseWishExpeditionSnapshot> wishFocus;
    bool hospitalNightVisionLoot{};
    bool outdoorSurfacesV1{};
    std::optional<std::string> freightKeyLootSlotId;
    std::optional<RaidSealedFreightCrateSnapshot> sealedFreightCrate;
    std::optional<RaidPickBoxSnapshot> pickBox;
    std::optional<AssetInstanceId> fuelExtractionLootAssetId;
    bool backpackRecoveryEnabled{};
    bool freightBreachEnabled{};
    bool hospitalMedicalReserveEnabled{};
    std::optional<RaidFieldIntelligenceTrade> fieldIntelligenceTrade;
    std::optional<RaidFieldCacheSnapshot> fieldClueCache;
    std::optional<RaidFireSupportSnapshot> fireSupport;
    std::optional<std::string> fireSupportReplacementSource;
    std::optional<RaidSquadRole> specialistRescue;
    std::vector<RaidSquadMember> squadMembers;
    std::vector<RaidSquadRole> squadOrder;
    std::vector<RaidFireSupportLoan> fireSupportCargo;
    int fireSupportHealth{100};
    // A running expedition retains the exact item sources used at deployment.
    bool firstBatchItemSources{};
};

struct LastRaidResult
{
    std::string settlementId;
    RaidResultOutcome outcome{RaidResultOutcome::PlayerDead};
    std::vector<ItemDefinitionId> returnedItemDefinitionIds;
    std::int64_t currencyDelta{};
    std::uint32_t travelMinutesApplied{};
    std::uint32_t rescuedOrdinaryResidents{};
    std::uint32_t rescuedInjuredResidents{};
    std::optional<std::string> lostRaidRecordId;
    std::uint32_t baseThreatReducedUnits{};
    std::optional<BaseWishReturnSummary> wishReturn;
    std::vector<RaidExtractionPermissionDefinitionId> unlockedExtractionPermissions;
    bool fuelExtractionPaid{};
    std::optional<RaidFireSupportResult> fireSupport;
    std::map<RaidSquadRole, RaidFireSupportResult> squadResults;
};

// Definition identities only. Slot assignment is derived from the specific platform.
struct GunPreset
{
    ItemDefinitionId weapon;
    WeaponFireMode mode{};
    std::set<ItemDefinitionId> parts;
    friend bool operator==(const GunPreset &, const GunPreset &) = default;
};

struct ProfileState
{
    // 0 is the continuous warehouse used by schema <= 54; 1 has six 8x8 pages.
    std::uint32_t stashLayoutVersion{1};
    // 0: historical magazine/tool pockets; 1: continuous general chest grid.
    std::uint32_t chestRigLayoutVersion{1};
    HomeFoundingState homeFounding;
    std::string profileId;
    ProfileRevision revision{1};
    std::uint32_t currency{};
    // A preference, never a claim on or reservation of a particular asset.
    std::map<ItemDefinitionId, std::uint32_t> supplyTargets;
    std::set<ItemDefinitionId> knownGunComponents;
    std::map<std::pair<ItemDefinitionId,std::string>,GunPreset> gunPresets;
    TutorialProgress tutorial{TutorialProgress::FindStorage};
    int currentHealth{100};
    MedicalStatusState medicalStatus;
    WorldClockState worldClock;
    BaseResourceState baseResources;
    BaseSupplyPolicyState baseSupplyPolicy;
    BasePopulationState basePopulation;
    BaseRationPolicy rationPolicy{BaseRationPolicy::Standard};
    BaseWorkforceState baseWorkforce;
    RegionalOperationsState regionalOperations;
    BaseFortificationState baseFortifications;
    BaseSiegeState baseSiege;
    std::optional<BaseDefenseSnapshot> activeBaseDefense;
    std::optional<BaseDefenseWarningSnapshot> baseDefenseWarning;
    HomePerimeterState homePerimeter;
    std::optional<BaseReloadRecoveryState> baseReloadRecovery;
    std::vector<BaseCorpseRecord> baseCorpses;
    std::optional<BasePlayerEffectsRecovery> basePlayerEffects;
    BaseMoraleState baseMorale;
    BaseCommunityEventState baseCommunityEvent;
    BaseResidentMedicalState residentMedical;
    ResidentMedicalReservePolicy residentMedicalReservePolicy;
    BaseManufacturingState baseManufacturing;
    std::optional<BaseEngineeringTrainingOrder> activeEngineeringTraining;
    std::optional<BaseEmergencyPowerState> emergencyPower;
    BaseConstructionState baseConstruction;
    BaseFacilityLayoutState baseFacilityLayout;
    BasePriorityState basePriority;
    RaidIntelligenceArchiveState raidIntelligence;
    RaidInteriorIntelligenceArchiveState raidInteriorIntelligence;
    std::set<RaidExtractionPermissionDefinitionId> raidExtractionPermissions;
    BaseServiceJobId nextBaseServiceJobId{1};
    std::optional<GunsmithMaintenanceJob> gunsmithMaintenanceJob;
    AssetRegistry assets;
    std::map<std::string, LostRaidRecord> lostRaidRecords;
    RecoveryTaskId nextRecoveryTaskId{1};
    std::optional<RecoveryTask> recoveryTask;
    std::set<std::string> committedTransactions;
    std::set<std::string> committedSettlements;
    std::set<RescueDefinitionId> committedRescues;
    bool nightRendezvousUnlocked{};
    std::optional<RaidFireSupportReplacement> fireSupportReplacement;
    std::map<RaidSquadRole, RaidSquadResident> squadRoster;
    std::optional<PendingRaidSnapshot> pendingRaid;
    std::optional<LastRaidResult> lastRaidResult;
};

struct ProfileValidationResult
{
    bool valid{};
    std::string message;
};

[[nodiscard]] bool stashFootprintFitsPage(
    GridPosition origin, InventoryFootprint footprint) noexcept;

[[nodiscard]] ProfileValidationResult migrateLegacyStashPages(
    ProfileState &profile, const ContentRegistry &content);

[[nodiscard]] bool assetIsLegacyOverflowAsset(
    const ProfileState &profile, AssetInstanceId instanceId) noexcept;

struct WarehouseCatalogGrantReceipt
{
    bool succeeded{};
    bool alreadyGranted{};
    bool capacityBlocked{};
    std::size_t addedDefinitionCount{};
    ProfileRevision revision{};
    std::string message;
};

[[nodiscard]] ProfileState makeNewAlphaProfile(
    std::string profileId,
    const ContentRegistry &content);

[[nodiscard]] ProfileState makeNewPublishedProfile(
    std::string profileId,
    const ContentRegistry &content);

[[nodiscard]] WarehouseCatalogGrantReceipt
grantPublishedWarehouseCatalog(
    ProfileState &profile,
    const ContentRegistry &content);

[[nodiscard]] WarehouseCatalogGrantReceipt
grantDeveloperWarehouseCatalog(
    ProfileState &profile,
    const ContentRegistry &content);

[[nodiscard]] ProfileValidationResult validateProfileState(
    const ProfileState &profile,
    const ContentRegistry &content);

[[nodiscard]] std::uint64_t profileStateFingerprint(
    const ProfileState &profile) noexcept;

[[nodiscard]] InventoryGridSize profileContainerSize(
    const ProfileState &profile,
    const ContentRegistry &content,
    ProfileContainerId container);

[[nodiscard]] std::vector<const AssetRecord *> assetsInContainer(
    const ProfileState &profile,
    ProfileContainerId container);

[[nodiscard]] std::optional<AssetInstanceId> equippedAsset(
    const ProfileState &profile,
    EquipmentSlotKind slot) noexcept;

[[nodiscard]] std::optional<AssetInstanceId> installedMagazine(
    const ProfileState &profile,
    AssetInstanceId weaponAssetId) noexcept;

[[nodiscard]] bool assetIsCarried(
    const ProfileState &profile,
    AssetInstanceId instanceId) noexcept;

[[nodiscard]] bool assetIsInStashOrEquipped(const ProfileState &, AssetInstanceId) noexcept;

// Base allocation commands may explicitly consume an asset from the personal
// Stash or the equipped ownership tree without moving it into a transit
// container first. Service-held and Raid-ground assets are not accessible.
[[nodiscard]] bool assetIsBaseAccessible(
    const ProfileState &profile,
    AssetInstanceId instanceId) noexcept;

[[nodiscard]] bool isMedicalReserveItem(const ItemDefinitionId &definitionId) noexcept;
[[nodiscard]] bool isMedicalReserveAsset(const AssetRecord &asset) noexcept;

[[nodiscard]] std::vector<AssetInstanceId> carriedAssetIds(
    const ProfileState &profile);

// Gross carried mass includes equipped roots, nested carried contents,
// installed magazines, magazine rounds, and chambered rounds exactly once.
[[nodiscard]] std::optional<AssetInstanceId> raidDroppedBackpackRoot(
    const ProfileState &profile, AssetInstanceId assetId) noexcept;
[[nodiscard]] bool raidBackpackHasDeploymentOrigin(
    const PendingRaidSnapshot &raid, const AssetRecord &asset) noexcept;
[[nodiscard]] std::uint64_t carriedWeightGrams(
    const ProfileState &profile,
    const ContentRegistry &content) noexcept;

[[nodiscard]] std::optional<AssetInstanceId> profileAssetAtCell(
    const ProfileState &profile,
    const ContentRegistry &content,
    ProfileContainerId container,
    GridPosition cell) noexcept;

[[nodiscard]] std::optional<GridPosition> findFirstProfileFit(
    const ProfileState &profile,
    const ContentRegistry &content,
    ProfileContainerId container,
    const ItemDefinition &definition,
    ItemOrientation orientation,
    std::optional<AssetInstanceId> ignoredAsset = std::nullopt) noexcept;

// Checks container identity, pocket, bounds, orientation and stash page only.
// Whole-graph validators supply their own single-pass occupancy index.
[[nodiscard]] bool profilePlacementWithinContainer(
    const ProfileState &, const ContentRegistry &, ProfileContainerId,
    GridPosition, const ItemDefinition &, ItemOrientation) noexcept;

[[nodiscard]] bool profilePlacementFits(
    const ProfileState &profile,
    const ContentRegistry &content,
    ProfileContainerId container,
    GridPosition origin,
    const ItemDefinition &definition,
    ItemOrientation orientation,
    std::optional<AssetInstanceId> ignoredAsset = std::nullopt) noexcept;
