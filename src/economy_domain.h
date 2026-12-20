#pragma once

#include <variant>

#include "inventory_domain.h"

struct PurchaseCommand
{
    ItemDefinitionId definitionId;
    std::uint32_t quantity{1};
};

// These rounds belong to the host record, not to a separate child asset.
[[nodiscard]] inline bool hasStoredAmmunition(const AssetRecord &asset) noexcept
{
    return asset.chamberedRound.has_value() || !asset.magazineRounds.empty();
}

struct RecycleCommand
{
    AssetInstanceId instanceId{};
};

inline const ItemDefinitionId kWeaponSalvageMaterialId{"item.loot.scrap_parts"};
inline constexpr std::uint32_t kWeaponSalvageMaterialQuantity = 1U;

struct SalvageWeaponCommand
{
    AssetInstanceId instanceId{};
};

struct WeaponSalvagePlan
{
    bool canCommit{};
    DomainErrorCode error{DomainErrorCode::None};
    std::string message;
    std::optional<GridPosition> outputPosition;
    ItemOrientation outputOrientation{ItemOrientation::Degrees0};
};

[[nodiscard]] WeaponSalvagePlan queryWeaponSalvage(
    const ProfileState &, const ContentRegistry &, AssetInstanceId);

struct ClaimReliefCommand
{
    std::string batchId;
};

// A zero instance buys the definition. A sale identifies a particular owned stack.
// The quoted unit price is checked again on the authoritative profile before commit.
struct MerchantTradeCommand
{
    ItemDefinitionId definitionId;
    AssetInstanceId instanceId{};
    ProfileContainerId container;
    std::uint32_t quantity{1};
    std::uint64_t unitPrice{};
};

struct MerchantLimit
{
    std::uint32_t maximum{};
    DomainErrorCode error{DomainErrorCode::None};
    std::string message;
};

[[nodiscard]] MerchantLimit queryMerchantLimit(
    const ProfileState &, const ContentRegistry &, const MerchantTradeCommand &);

struct SetSupplyTargetCommand {
    ItemDefinitionId item;
    std::uint32_t quantity{}; // zero removes the preference
};

using EconomyCommand = std::variant<
    PurchaseCommand,
    SetSupplyTargetCommand,
    RecycleCommand,
    SalvageWeaponCommand,
    ClaimReliefCommand,
    MerchantTradeCommand>;

struct EconomyReceipt
{
    bool succeeded{};
    bool alreadyCommitted{};
    DomainErrorCode error{DomainErrorCode::None};
    std::string message;
    ProfileRevision revision{};
    std::int64_t currencyDelta{};
};

[[nodiscard]] EconomyReceipt queryUnitResale(
    const ProfileState &, const ContentRegistry &, AssetInstanceId);

[[nodiscard]] bool hasMinimumRaidCapability(
    const ProfileState &profile,
    const ContentRegistry &content) noexcept;

[[nodiscard]] bool isReliefEligible(
    const ProfileState &profile,
    const ContentRegistry &content) noexcept;

[[nodiscard]] EconomyReceipt executeEconomy(
    ProfileState &profile,
    const ContentRegistry &content,
    const EconomyCommand &command,
    const CommandContext &context);
