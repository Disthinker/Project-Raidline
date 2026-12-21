#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "combat_damage_domain.h"
#include "definition_id.h"
#include "vec2.h"

// 标识“物品定义的种类”。
// Count 不是物品，仅用于得到静态定义表的大小。
enum class ItemId
{
    Cola,
    Medkit,
    Pistol,
    Rifle,
    Ammo9mm,
    Count
};

enum class ItemCategory
{
    Consumable,
    Medical,
    Weapon,
    Ammunition,
    Magazine,
    Container,
    ProtectiveGear,
    Maintenance,
    Loot,
    WeaponComponent,
    Battery,
    MeleeWeapon,
    Throwable
};

enum class WeaponMalfunctionType
{
    None,
    Stovepipe
};

struct WeaponMalfunctionWeight
{
    WeaponMalfunctionType type{WeaponMalfunctionType::Stovepipe};
    std::uint32_t weight{};

    friend bool operator==(
        const WeaponMalfunctionWeight &,
        const WeaponMalfunctionWeight &) = default;
};

struct WeaponConditionDefinition
{
    // Weapon condition uses fixed-point centi-durability units. 10000 is
    // displayed as 100.00 durability and avoids cross-platform float drift.
    std::uint32_t maximumDurabilityCenti{};
    std::uint32_t wearPerSuccessfulShotCenti{};
    std::uint32_t reliabilityMultiplierBasisPoints{10000};
    std::vector<WeaponMalfunctionWeight> malfunctionWeights;

    friend bool operator==(
        const WeaponConditionDefinition &,
        const WeaponConditionDefinition &) = default;
};

struct WeaponMaintenanceDefinition
{
    std::uint32_t capacityCenti{};
    std::uint32_t raidActionDurationMs{};
    std::uint32_t raidMaximumLossBasisPoints{};

    friend bool operator==(
        const WeaponMaintenanceDefinition &,
        const WeaponMaintenanceDefinition &) = default;
};

enum class ArmorMaterial
{
    Soft,
    Composite,
    Metal
};

struct ArmorMaintenanceDefinition
{
    // Repair-point capacity is stored in centi-points so material costs can
    // express 1.00/1.50/2.00 without floating-point drift.
    std::uint32_t capacityCenti{};
    std::uint32_t raidActionDurationMs{};
    std::uint32_t baseMaximumLossBasisPoints{};
    std::uint32_t raidMaximumLossBasisPoints{};
    std::uint32_t softCostPerDurabilityCenti{};
    std::uint32_t compositeCostPerDurabilityCenti{};
    std::uint32_t metalCostPerDurabilityCenti{};

    friend bool operator==(
        const ArmorMaintenanceDefinition &,
        const ArmorMaintenanceDefinition &) = default;
};

enum class MedicalItemEffect
{
    RestoreHealth,
    StopLightBleeding,
    StopAnyBleeding,
    SuppressPain,
    StabilizeFracture
};

struct MedicalUseDefinition
{
    MedicalItemEffect effect{MedicalItemEffect::RestoreHealth};
    std::uint32_t actionDurationMs{};
    std::uint32_t effectMagnitude{};
    bool slowMovement{};

    friend bool operator==(
        const MedicalUseDefinition &,
        const MedicalUseDefinition &) = default;
};

enum class EquipmentSlotKind
{
    PrimaryWeapon,
    SecondaryWeapon,
    Sidearm,
    ChestRig,
    Backpack,
    Helmet,
    BodyArmor,
    QuickMelee
};

[[nodiscard]] bool isWeaponEquipmentSlot(
    EquipmentSlotKind slot) noexcept;

struct ArmorProtectionDefinition
{
    HitRegion coverage{HitRegion::Torso};
    int protectionRequirement{};
    std::uint32_t maximumDurability{};
    std::uint32_t durabilityLossBasisPoints{10000};
    ArmorMaterial material{ArmorMaterial::Composite};

    friend bool operator==(
        const ArmorProtectionDefinition &,
        const ArmorProtectionDefinition &) = default;
};

// Static weapon capability; simulation freezes it for the successful shot.
// AI hearing and client playback deliberately consume separate multipliers.
struct WeaponAcousticsDefinition
{
    float noiseRadiusMultiplier{1.0F};
    float fireGain{1.0F};
    float outdoorTailGain{1.0F};

    friend bool operator==(
        const WeaponAcousticsDefinition &,
        const WeaponAcousticsDefinition &) = default;
};

// Rendering family is independent of the selected trigger mode.
enum class WeaponRecoilFamily { Pistol, Compact, Rifle, Support, Precision, Sniper, Shotgun };
enum class WeaponFireMode { SemiAutomatic, ThreeRoundBurst, Automatic };
enum class WeaponOpticMode { None, Low, High };

struct WeaponUseDefinition
{
    bool automaticFire{};
    float shotIntervalSeconds{};
    std::uint32_t recoilControl{};
    std::uint32_t stability{};
    std::uint32_t handlingSpeed{};
    std::uint32_t ergonomics{};
    std::uint32_t accuracy{};
    int baseDamage{};
    float effectiveRange{};
    float maximumRange{};
    float logicalBallisticSpeed{};
    WeaponAcousticsDefinition acoustics;
    // automaticFire is a legacy immutable sound-family hint only. Trigger
    // behavior uses the selected mode on the actual weapon instance.
    std::vector<WeaponFireMode> supportedFireModes;
    WeaponFireMode defaultFireMode{WeaponFireMode::SemiAutomatic};
    std::uint32_t burstShotCount{};
    bool providesOpticMount{};
    WeaponOpticMode optic{WeaponOpticMode::None};

    std::uint32_t fixedCapacity{};
    bool manualCycle{};
    std::uint32_t pelletCount{1};
    float pelletSpreadDegrees{};

    friend bool operator==(
        const WeaponUseDefinition &,
        const WeaponUseDefinition &) = default;
};

enum class AmmunitionTier
{
    Standard,
    Enhanced
};

struct AmmunitionUseDefinition
{
    CaliberDefinitionId caliberDefinitionId;
    AmmunitionTier tier{AmmunitionTier::Standard};
    int penetration{};
    int unarmoredDamageBonus{};

    friend bool operator==(
        const AmmunitionUseDefinition &,
        const AmmunitionUseDefinition &) = default;
};

struct MagazineUseDefinition
{
    CaliberDefinitionId caliberDefinitionId;

    friend bool operator==(
        const MagazineUseDefinition &,
        const MagazineUseDefinition &) = default;
};

// One deterministic interpretation of the five player-facing weapon
// attributes. Content stores the stable semantic values above; simulation and
// services consume these derived units instead of reinterpreting attributes.
struct WeaponHandlingParameters
{
    float switchDurationSeconds{};
    float sprintReadyDurationSeconds{};
    float maximumReticleSpeed{};
    float reticleControlAcceleration{};
    float recoilInitialSpeed{};
    float recoilDeceleration{};
    float recoilLateralRatio{};
    float recoilBendDurationSeconds{};
    float minimumSpreadDegrees{};
    float maximumSpreadDegrees{};
    float spreadPerShotDegrees{};
    float recoveryDelaySeconds{};
    float spreadRecoveryDegreesPerSecond{};
    float aimDownSightsDurationSeconds{};
    float aimDownSightsMovementMultiplier{};
    float aimDownSightsAccuracyMultiplier{};
    float aimDownSightsStabilityMultiplier{};
    float movingSpreadFraction{};
    float sprintingSpreadFraction{};
    float reticleMotionSpreadDegreesPerSecond{};
    float nearDistanceSpreadScale{};
    float distanceBloomAtEffectiveRange{};
    float weakTracerLength{};
    float weakTracerOpacity{};
    float weakTracerLifetimeSeconds{};
};

[[nodiscard]] WeaponHandlingParameters deriveWeaponHandling(
    const WeaponUseDefinition &definition) noexcept;

enum class ContainerPocketKind
{
    General,
    MagazineOnly
};

struct ContainerCompartmentDefinition
{
    int width{};
    int height{};
    ContainerPocketKind pocketKind{ContainerPocketKind::General};

    friend bool operator==(
        const ContainerCompartmentDefinition &,
        const ContainerCompartmentDefinition &) = default;
};

struct BasePlacementDefinition
{
    Vec2 footprint;
    bool parcelOnly{};
    bool blocksMovement{};

    friend bool operator==(
        const BasePlacementDefinition &,
        const BasePlacementDefinition &) = default;
};

enum class ItemOrientation
{
    Degrees0,
    Degrees90,
    Degrees180,
    Degrees270
};

struct InventoryFootprint
{
    int width{};
    int height{};

    friend bool operator==(
        const InventoryFootprint &,
        const InventoryFootprint &) = default;
};

struct BaseResourceBundle
{
    std::uint32_t food{};
    std::uint32_t hygiene{};
    std::uint32_t morale{};
    std::uint32_t security{};

    [[nodiscard]] bool empty() const noexcept
    {
        return food == 0 && hygiene == 0 && morale == 0 && security == 0;
    }

    friend bool operator==(
        const BaseResourceBundle &,
        const BaseResourceBundle &) = default;
};

// Shared semantic categories used by Base supply policy and Base wishes.
// The content layer and domain layer both consume this value; display names
// never decide contribution eligibility.
enum class BaseSupplyCategory
{
    Food,
    Medical,
    Recreation,
    Security
};

// 一种物品的共享静态数据。
// 它不代表世界中某一个具体物品，也不拥有 Texture。
enum class WeaponComponentSlot { Barrel, Handguard, Grip, Light, Muzzle, Optic, Stock, Magazine, RearGrip, Special, Tactical, AuxiliaryLight, Laser, Count };
[[nodiscard]] std::string_view weaponComponentSlotKey(WeaponComponentSlot) noexcept;

struct MeleeUseDefinition
{
    int damage{4}, penetration{}, armorDamage{1};
    float range{72.0F}, angleDegrees{90.0F}, recoverySeconds{0.65F};
    std::uint32_t maximumDurabilityCenti{10000}, wearPerHitCenti{50};
};

struct WeaponLightDefinition
{
    float angleDegrees{120}, maximumDistance{900}, backgroundRadius{120};
    std::uint32_t lowBatteryPercent{20}, lowOutputIntervalMs{25000}, flickerDurationMs{150};
};

struct NightVisionOutputDefinition
{
    static constexpr std::uint32_t lowBatteryPercent = 20;
    float outdoorAngleDegrees{}, outdoorDistance{}, indoorAngleDegrees{}, indoorDistance{};
    std::uint32_t fullOutputSeconds{};
};

struct NightVisionDefinition
{
    ItemDefinitionId helmetDefinitionId;
    NightVisionOutputDefinition output;
};

struct WeaponMountRule
{
    ItemDefinitionId weapon;
    WeaponComponentSlot slot{};
    std::vector<ItemDefinitionId> requiresAll, excludes;
};

struct WeaponComponentDefinition
{
    ItemDefinitionId weaponDefinitionId;
    WeaponComponentSlot slot{WeaponComponentSlot::Barrel};
    bool providesUnderbarrel{};
    bool requiresUnderbarrel{};
    int recoilControl{};
    int stability{};
    int handlingSpeed{};
    int ergonomics{};
    int accuracy{};
    float effectiveRange{};
    bool providesLightMount{}, requiresLightMount{};
    WeaponAcousticsDefinition acoustics;
    WeaponOpticMode optic{WeaponOpticMode::None};
    std::vector<WeaponMountRule> mounts;
    bool unassigned{};
    [[nodiscard]] const WeaponMountRule *mountFor(const ItemDefinitionId &weapon) const noexcept;
};

[[nodiscard]] std::optional<WeaponComponentSlot> weaponComponentSlotFor(
    const WeaponComponentDefinition &, const ItemDefinitionId &weapon) noexcept;

struct NoiseDecoyUseDefinition
{
    float range{450.0F};
    float flightSeconds{0.5F};
    float radius{500.0F};
    float durationSeconds{6.0F};
    float pulseIntervalSeconds{1.0F};
};

struct ThrownIlluminationUseDefinition
{
    float maximumRange{450.0F};
    float flightSeconds{0.35F};
    float radius{300.0F};
    float durationSeconds{20.0F};

    [[nodiscard]] bool valid() const noexcept
    {
        return std::isfinite(maximumRange) && maximumRange > 0.0F && maximumRange <= 450.0F &&
            std::isfinite(flightSeconds) && flightSeconds > 0.0F && flightSeconds <= 5.0F &&
            std::isfinite(radius) && radius > 0.0F && radius <= 300.0F &&
            std::isfinite(durationSeconds) && durationSeconds > 0.0F && durationSeconds <= 20.0F;
    }

    friend bool operator==(const ThrownIlluminationUseDefinition &,
                           const ThrownIlluminationUseDefinition &) = default;
};

struct ProximityAlarmUseDefinition
{
    float maximumRange{80.0F};
    float triggerRadius{100.0F};
    float minimumSpacing{24.0F};

    [[nodiscard]] bool valid() const noexcept
    {
        return std::isfinite(maximumRange) && maximumRange > 0 && maximumRange <= 80 &&
            std::isfinite(triggerRadius) && triggerRadius > 0 && triggerRadius <= 100 &&
            std::isfinite(minimumSpacing) && minimumSpacing >= 24 && minimumSpacing <= maximumRange;
    }

    friend bool operator==(const ProximityAlarmUseDefinition &, const ProximityAlarmUseDefinition &) = default;
};

struct FireZoneUseDefinition
{
    float maximumRange{400.0F};
    float flightSeconds{0.45F};
    float radius{90.0F};
    float durationSeconds{6.0F};
    int damagePerSecond{6};

    [[nodiscard]] bool valid() const noexcept
    {
        return std::isfinite(maximumRange) && maximumRange > 0 && maximumRange <= 450 &&
            std::isfinite(flightSeconds) && flightSeconds > 0 && flightSeconds <= 2 &&
            std::isfinite(radius) && radius > 0 && radius <= 100 &&
            std::isfinite(durationSeconds) && durationSeconds >= 1 && durationSeconds <= 6 &&
            damagePerSecond > 0 && damagePerSecond <= 6;
    }

    friend bool operator==(const FireZoneUseDefinition &, const FireZoneUseDefinition &) = default;
};

struct SmokeUseDefinition
{
    float maximumRange{450.0F};
    float flightSeconds{0.5F};
    float radius{120.0F};
    float durationSeconds{8.0F};

    [[nodiscard]] bool valid() const noexcept
    {
        return std::isfinite(maximumRange) && maximumRange > 0 && maximumRange <= 450.0F &&
            std::isfinite(flightSeconds) && flightSeconds > 0 && flightSeconds <= 5.0F &&
            std::isfinite(radius) && radius > 0 && radius <= 240.0F &&
            std::isfinite(durationSeconds) && durationSeconds > 0 && durationSeconds <= 30.0F;
    }
};

struct GrenadeUseDefinition
{
    float range{450.0F};
    float flightSeconds{0.5F};
    float fuseSeconds{1.5F};
    float radius{160.0F};
    float coreRadius{60.0F};
    int coreDamage{24};
    int edgeDamage{4};
    int penetration{3};
    int armorDamage{6};
    float noiseRadius{1200.0F};

    [[nodiscard]] bool valid() const noexcept
    {
        return std::isfinite(range) && range > 0.0F && range <= 1000.0F &&
            std::isfinite(flightSeconds) && flightSeconds > 0.0F && flightSeconds <= 5.0F &&
            std::isfinite(fuseSeconds) && fuseSeconds > 0.0F && fuseSeconds <= 30.0F &&
            std::isfinite(radius) && radius > 0.0F && radius <= 1000.0F &&
            std::isfinite(coreRadius) && coreRadius > 0.0F && coreRadius < radius &&
            coreDamage > 0 && coreDamage <= 1000 && edgeDamage > 0 && edgeDamage <= coreDamage &&
            penetration >= 0 && penetration <= 100 && armorDamage >= 0 && armorDamage <= 1000 &&
            std::isfinite(noiseRadius) && noiseRadius > 0.0F && noiseRadius <= 3000.0F;
    }
    friend bool operator==(const GrenadeUseDefinition &, const GrenadeUseDefinition &) = default;
};

struct ItemDefinition;
[[nodiscard]] std::optional<WeaponComponentSlot> weaponComponentSlotFor(const ItemDefinition &, const ItemDefinitionId &) noexcept;

struct ItemDefinition
{
    ItemDefinitionId definitionId;

    // Transitional V0 adapter. New content and future persistence use
    // definitionId; ItemId is removed after instance consumers migrate.
    ItemId id{};
    std::string displayName;
    ItemCategory category{};

    int inventoryWidthCells{};
    int inventoryHeightCells{};
    bool canRotate{};
    std::uint32_t maxStackSize{1};

    // A logical definition may land before its approved art package. Such
    // entries must not be spawned by production content or loaded as textures.
    bool visualAssetsPublished{true};

    Vec2 worldRenderSize{};
    Vec2 pickupSize{};

    // 相对于运行时 assets/ 目录的路径。
    std::string inventoryTexturePath;
    std::string worldTexturePath;

    // Optional Alpha capabilities. Legacy V0 definitions omit fields they do
    // not consume; Profile/Inventory code branches on these typed values,
    // never on display names.
    std::optional<EquipmentSlotKind> equipmentSlot;
    std::vector<EquipmentSlotKind> compatibleEquipmentSlots;
    std::vector<ContainerCompartmentDefinition>
        containerCompartments;
    std::optional<BasePlacementDefinition> basePlacement;
    std::uint32_t marketBuyPrice{};
    std::uint32_t marketRecyclePrice{};
    std::uint32_t maximumCharges{};
    std::uint32_t magazineCapacity{};
    std::optional<ItemDefinitionId>
        compatibleAmmunitionDefinitionId;
    std::optional<ItemDefinitionId>
        compatibleMagazineDefinitionId;
    std::vector<ItemDefinitionId> compatibleMagazineDefinitionIds;
    std::optional<AmmunitionUseDefinition> ammunitionUse;
    std::optional<MagazineUseDefinition> magazineUse;
    std::optional<ArmorProtectionDefinition> armorProtection;
    std::optional<MedicalUseDefinition> medicalUse;
    std::optional<WeaponConditionDefinition> weaponCondition;
    std::optional<WeaponMaintenanceDefinition> weaponMaintenance;
    std::optional<ArmorMaintenanceDefinition> armorMaintenance;
    std::optional<WeaponUseDefinition> weaponUse;
    std::optional<WeaponComponentDefinition> weaponComponent;
    std::optional<WeaponLightDefinition> weaponLight;
    std::optional<NightVisionDefinition> nightVision;
    bool battery{};

    // Versioned content fact used by extraction and future encumbrance
    // consumers. Quantities and loose/magazine rounds multiply this value.
    std::uint32_t unitWeightGrams{1000};

    // Optional irreversible contribution gained when the player allocates a
    // returned Raid item to the Base instead of keeping the item instance.
    std::optional<BaseResourceBundle> baseContribution;

    // Independent construction-material value produced by deliberately
    // processing a returned salvage item. It is not one of the four daily
    // Base operating resources and never happens automatically.
    std::uint32_t baseConstructionMaterialValue{};
    std::optional<MeleeUseDefinition> meleeUse;
    std::optional<NoiseDecoyUseDefinition> noiseDecoyUse;
    std::optional<GrenadeUseDefinition> grenadeUse;
    std::optional<ThrownIlluminationUseDefinition> thrownIlluminationUse;
    std::optional<SmokeUseDefinition> smokeUse;
    std::optional<FireZoneUseDefinition> fireZoneUse;
    std::optional<ProximityAlarmUseDefinition> alarmUse;
    bool compatibilityOnly{};
    WeaponRecoilFamily visualRecoilFamily{WeaponRecoilFamily::Rifle};
};

[[nodiscard]] bool itemCanEquipInSlot(
    const ItemDefinition &definition,
    EquipmentSlotKind slot) noexcept;

[[nodiscard]] std::vector<EquipmentSlotKind> itemEquipmentSlots(
    const ItemDefinition &definition);

constexpr std::size_t itemCount() noexcept
{
    return static_cast<std::size_t>(
        ItemId::Count);
}

using ItemDefinitionCatalog =
    std::array<ItemDefinition, itemCount()>;

// 返回完整静态目录，不复制数据。
[[nodiscard]]
const ItemDefinitionCatalog &
itemDefinitions();

// 根据稳定 ItemId 查询定义。
// ItemId::Count 或其他非法枚举值会抛出 std::out_of_range。
[[nodiscard]]
const ItemDefinition &
itemDefinition(ItemId id);

// Explicit one-cycle adapter between the original enum and stable content ID.
[[nodiscard]]
const ItemDefinitionId &
legacyItemDefinitionId(ItemId id);

[[nodiscard]]
std::optional<ItemId>
legacyItemId(
    const ItemDefinitionId &id) noexcept;

[[nodiscard]]
std::optional<ItemId>
legacyItemId(
    std::string_view legacyName) noexcept;

[[nodiscard]]
std::string_view legacyItemName(ItemId id);

[[nodiscard]]
bool isValidItemOrientation(
    ItemOrientation orientation) noexcept;

[[nodiscard]]
ItemOrientation rotatedClockwise(
    ItemOrientation orientation) noexcept;

[[nodiscard]]
bool canUseItemOrientation(
    const ItemDefinition &definition,
    ItemOrientation orientation) noexcept;

[[nodiscard]]
InventoryFootprint inventoryFootprint(
    const ItemDefinition &definition,
    ItemOrientation orientation) noexcept;

[[nodiscard]]
Vec2 orientedSize(
    Vec2 baseSize,
    ItemOrientation orientation) noexcept;
