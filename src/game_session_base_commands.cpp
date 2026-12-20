#include "game_session.h"
#include "equipment_access.h"
#include "game_session_event.h"

#include "base_construction_domain.h"
#include "base_manufacturing_domain.h"
#include "base_resident_medical_domain.h"
#include "base_wish_expedition.h"

#include <utility>
#include <variant>

namespace
{
// These receipts retain their domain-specific fields even when persistence
// fails. Commands that clear those fields or emit events handle that locally.
template<class Receipt, class Commit>
Receipt finishBaseCommand(const GameSession &session, Receipt receipt, Commit commit)
{
    if (receipt.succeeded && !commit())
    {
        receipt.succeeded = false;
        receipt.error = DomainErrorCode::InvalidProfile;
        receipt.message = session.persistenceMessage();
        receipt.revision = session.profile().revision;
    }
    return receipt;
}
}

InventoryReceipt GameSession::executeProfileInventory(
    const InventoryCommand &command,
    std::string transactionId)
{
    if (alphaRaidActive_)
    {
        return executeInventory(
            profile_,
            publishedContentRegistry(),
            command,
            CommandContext{profile_.revision, std::move(transactionId)});
    }

    ProfileState candidate = profile_;
    std::string saveMessage;
    InventoryReceipt receipt = executeInventory(
        candidate,
        publishedContentRegistry(),
        command,
        CommandContext{profile_.revision, std::move(transactionId)});
    if (!receipt.succeeded)
    {
        return receipt;
    }
    if (!commitProfileCandidate(std::move(candidate)))
        return InventoryReceipt{false, false, DomainErrorCode::InvalidProfile,
            persistenceMessage_, profile_.revision};
    if (!alphaRaidActive_)
    {
        refreshLoadoutTutorial();
    }
    return receipt;
}

BaseGroundReceipt GameSession::executeBaseGroundAsset(
    const BaseGroundCommand &command,
    std::string transactionId)
{
    if (alphaRaidActive_ || profile_.pendingRaid.has_value())
    {
        return BaseGroundReceipt{
            false, false, DomainErrorCode::IllegalDestination,
            "Base ground assets cannot be changed during a Raid",
            profile_.revision, 0};
    }
    ProfileState candidate = profile_;
    BaseGroundReceipt receipt = ::executeBaseGround(
        candidate,
        publishedContentRegistry(),
        command,
        CommandContext{profile_.revision, std::move(transactionId)});
    if (!receipt.succeeded)
        return receipt;
    if (!commitProfileCandidate(std::move(candidate)))
    {
        return BaseGroundReceipt{
            false, false, DomainErrorCode::InvalidProfile,
            persistenceMessage_, profile_.revision, 0};
    }
    return receipt;
}

BaseFacilityLayoutReceipt GameSession::executeBaseFacilityLayout(
    const RepositionBaseFacilityCommand &command,
    std::string transactionId)
{
    if (alphaRaidActive_ || profile_.pendingRaid.has_value())
    {
        return BaseFacilityLayoutReceipt{
            false, false, DomainErrorCode::IllegalDestination,
            "Base facilities cannot be moved during a Raid",
            profile_.revision, command.facilityDefinitionId};
    }
    ProfileState candidate = profile_;
    BaseFacilityLayoutReceipt receipt = ::executeBaseFacilityLayout(
        candidate,
        publishedContentRegistry(),
        command,
        CommandContext{profile_.revision, std::move(transactionId)});
    if (!receipt.succeeded)
        return receipt;
    if (!commitProfileCandidate(std::move(candidate)))
    {
        return BaseFacilityLayoutReceipt{
            false, false, DomainErrorCode::InvalidProfile,
            persistenceMessage_, profile_.revision,
            command.facilityDefinitionId};
    }
    return receipt;
}

BaseFacilityLayoutReceipt GameSession::executeInstallBaseFacilityAt(
    const InstallBaseFacilityAtCommand &command,
    std::string transactionId)
{
    if (alphaRaidActive_ || profile_.pendingRaid.has_value())
    {
        return BaseFacilityLayoutReceipt{
            false, false, DomainErrorCode::IllegalDestination,
            "Base facilities cannot be installed during a Raid",
            profile_.revision, command.facilityDefinitionId};
    }
    ProfileState candidate = profile_;
    BaseFacilityLayoutReceipt receipt = ::executeInstallBaseFacilityAt(
        candidate,
        publishedContentRegistry(),
        command,
        CommandContext{profile_.revision, std::move(transactionId)});
    if (!receipt.succeeded)
        return receipt;
    if (!commitProfileCandidate(std::move(candidate)))
    {
        return BaseFacilityLayoutReceipt{
            false, false, DomainErrorCode::InvalidProfile,
            persistenceMessage_, profile_.revision,
            command.facilityDefinitionId};
    }
    return receipt;
}

InventoryReceipt GameSession::executeBaseGroundContainerInventory(
    AssetInstanceId containerAssetId,
    const BaseGroundAccess &access,
    const InventoryCommand &command,
    std::string transactionId)
{
    if (alphaRaidActive_ || profile_.pendingRaid.has_value())
    {
        return InventoryReceipt{
            false, false, DomainErrorCode::IllegalDestination,
            "Base ground containers cannot be changed during a Raid",
            profile_.revision};
    }
    ProfileState candidate = profile_;
    InventoryReceipt receipt = ::executeBaseGroundContainerInventory(
        candidate,
        publishedContentRegistry(),
        containerAssetId,
        access,
        command,
        CommandContext{profile_.revision, std::move(transactionId)});
    if (!receipt.succeeded)
        return receipt;
    if (!commitProfileCandidate(std::move(candidate)))
    {
        return InventoryReceipt{
            false, false, DomainErrorCode::InvalidProfile,
            persistenceMessage_, profile_.revision};
    }
    refreshLoadoutTutorial();
    return receipt;
}

EconomyReceipt GameSession::executeProfileEconomy(
    const EconomyCommand &command,
    std::string transactionId)
{
    ProfileState candidate = profile_;
    std::string saveMessage;
    EconomyReceipt receipt = executeEconomy(
        candidate,
        publishedContentRegistry(),
        command,
        CommandContext{profile_.revision, std::move(transactionId)});
    if (!receipt.succeeded)
    {
        return receipt;
    }
    if (!commitProfileCandidate(std::move(candidate)))
        return EconomyReceipt{false, false, DomainErrorCode::InvalidProfile,
            persistenceMessage_, profile_.revision, 0};
    return receipt;
}

GameSession::BasePlaceablePurchaseReceipt
GameSession::purchaseBasePlaceable(
    ItemDefinitionId definitionId,
    std::string transactionId)
{
    const ItemDefinition &definition =
        publishedContentRegistry().item(definitionId);
    if (!definition.basePlacement.has_value() ||
        definition.marketBuyPrice == 0U || definition.maxStackSize != 1U)
    {
        return BasePlaceablePurchaseReceipt{
            false,
            DomainErrorCode::IllegalDestination,
            "definition is not available in the Base build catalog",
            profile_.revision,
            0,
            0};
    }

    const AssetInstanceId createdId = profile_.assets.nextAssetId();
    const EconomyReceipt economy = executeProfileEconomy(
        PurchaseCommand{definitionId, 1U}, std::move(transactionId));
    if (!economy.succeeded)
    {
        return BasePlaceablePurchaseReceipt{
            false,
            economy.error,
            economy.message,
            economy.revision,
            0,
            economy.currencyDelta};
    }
    const AssetRecord *created = profile_.assets.find(createdId);
    if (created == nullptr || created->definitionId != definitionId)
    {
        // executeProfileEconomy is synchronous and a quantity-one placeable
        // must create exactly this stable ID. Treat any contract violation as
        // a hard service error instead of making the App infer another asset.
        return BasePlaceablePurchaseReceipt{
            false,
            DomainErrorCode::InvalidProfile,
            "Base placeable purchase did not create the expected asset",
            profile_.revision,
            0,
            economy.currencyDelta};
    }
    return BasePlaceablePurchaseReceipt{
        true,
        DomainErrorCode::None,
        {},
        profile_.revision,
        createdId,
        economy.currencyDelta};
}

BaseResourceReceipt GameSession::executeBaseResourceContribution(
    AssetInstanceId assetId,
    std::string transactionId)
{
    ProfileState candidate = profile_;
    BaseResourceReceipt receipt = ::executeBaseResourceContribution(
        candidate,
        publishedContentRegistry(),
        ContributeBaseAssetCommand{assetId},
        CommandContext{profile_.revision, std::move(transactionId)});
    if (!receipt.succeeded)
    {
        return receipt;
    }
    if (!commitProfileCandidate(std::move(candidate)))
    {
        return BaseResourceReceipt{
            false,
            false,
            DomainErrorCode::InvalidProfile,
            persistenceMessage_,
            profile_.revision,
            {}};
    }
    return receipt;
}

BaseSupplyAssignmentReceipt GameSession::executeBaseSupplyAssignment(
    ItemDefinitionId definitionId,
    std::optional<BaseSupplyCategory> category,
    std::string transactionId)
{
    ProfileState candidate = profile_;
    BaseSupplyAssignmentReceipt receipt = ::executeBaseSupplyAssignment(
        candidate,
        publishedContentRegistry(),
        SetBaseSupplyAssignmentCommand{
            std::move(definitionId), category},
        CommandContext{profile_.revision, std::move(transactionId)});
    if (!receipt.succeeded)
    {
        return receipt;
    }
    if (!commitProfileCandidate(std::move(candidate)))
    {
        return {false, false, DomainErrorCode::InvalidProfile,
                persistenceMessage_, profile_.revision};
    }
    return receipt;
}

ConstructionMaterialReceipt
GameSession::executeConstructionMaterialContribution(
    AssetInstanceId assetId,
    std::string transactionId)
{
    ProfileState candidate = profile_;
    ConstructionMaterialReceipt receipt =
        ::executeConstructionMaterialContribution(
            candidate,
            publishedContentRegistry(),
            ContributeConstructionMaterialCommand{assetId},
            CommandContext{profile_.revision, std::move(transactionId)});
    if (!receipt.succeeded)
    {
        return receipt;
    }
    if (!commitProfileCandidate(std::move(candidate)))
    {
        return {false, false, DomainErrorCode::InvalidProfile,
                persistenceMessage_, profile_.revision};
    }
    return receipt;
}

BaseConstructionReceipt GameSession::executeStartBaseConstruction(
    BaseConstructionProjectDefinitionId definitionId,
    std::string transactionId)
{
    ProfileState candidate = profile_;
    BaseConstructionReceipt receipt = ::executeStartBaseConstruction(
        candidate,
        publishedContentRegistry(),
        StartBaseConstructionCommand{std::move(definitionId)},
        CommandContext{profile_.revision, std::move(transactionId)});
    return finishBaseCommand(*this, std::move(receipt), [&] {
        return commitProfileCandidate(std::move(candidate));
    });
}

BaseConstructionReceipt GameSession::executeCancelBaseConstruction(
    BaseConstructionProjectDefinitionId definitionId,
    std::string transactionId)
{
    ProfileState candidate = profile_;
    BaseConstructionReceipt receipt = ::executeCancelBaseConstruction(
        candidate,
        publishedContentRegistry(),
        CancelBaseConstructionCommand{std::move(definitionId)},
        CommandContext{profile_.revision, std::move(transactionId)});
    return finishBaseCommand(*this, std::move(receipt), [&] {
        return commitProfileCandidate(std::move(candidate));
    });
}

BaseMigrationReceipt GameSession::executeBaseMigration(
    RegionalBaseSiteDefinitionId targetSiteDefinitionId,
    std::string transactionId)
{
    if(!preparePlayerActivityBoundary())return {false,false,DomainErrorCode::IllegalDestination,persistenceMessage_,profile_.revision};
    ProfileState candidate = profile_;
    candidate.basePlayerEffects.reset();
    BaseMigrationReceipt receipt = ::executeBaseMigration(
        candidate,
        publishedContentRegistry(),
        BaseMigrationCommand{std::move(targetSiteDefinitionId)},
        CommandContext{profile_.revision, std::move(transactionId)});
    if (!receipt.succeeded)
    {
        return receipt;
    }
    if (!commitProfileCandidate(std::move(candidate)))
    {
        receipt.succeeded = false;
        receipt.error = DomainErrorCode::InvalidProfile;
        receipt.message = persistenceMessage_;
        receipt.revision = profile_.revision;
        return receipt;
    }
    worldClockDirty_ = false;
    worldClockCheckpointElapsedSeconds_ = 0.0F;
    return receipt;
}

BaseSiteFeatureRepairReceipt GameSession::executeBaseSiteFeatureRepair(
    RegionalBaseSiteDefinitionId siteDefinitionId,
    std::string transactionId)
{
    ProfileState candidate = profile_;
    BaseSiteFeatureRepairReceipt receipt = ::executeBaseSiteFeatureRepair(
        candidate,
        publishedContentRegistry(),
        BaseSiteFeatureRepairCommand{std::move(siteDefinitionId)},
        CommandContext{profile_.revision, std::move(transactionId)});
    if (!receipt.succeeded)
    {
        return receipt;
    }
    if (!commitProfileCandidate(std::move(candidate)))
    {
        receipt.succeeded = false;
        receipt.error = DomainErrorCode::InvalidProfile;
        receipt.message = persistenceMessage_;
        receipt.revision = profile_.revision;
        return receipt;
    }
    worldClockDirty_ = false;
    worldClockCheckpointElapsedSeconds_ = 0.0F;
    return receipt;
}

InstallBaseFacilityReceipt GameSession::executeInstallBaseFacility(
    BaseFacilityDefinitionId definitionId,
    std::string transactionId)
{
    ProfileState candidate = profile_;
    InstallBaseFacilityReceipt receipt = ::executeInstallBaseFacility(
        candidate,
        publishedContentRegistry(),
        InstallBaseFacilityCommand{std::move(definitionId)},
        CommandContext{profile_.revision, std::move(transactionId)});
    return finishBaseCommand(*this, std::move(receipt), [&] {
        return commitProfileCandidate(std::move(candidate));
    });
}

RegionalOutpostReceipt GameSession::executeEstablishRegionalOutpost(
    RegionalOutpostDefinitionId definitionId,
    std::string transactionId)
{
    ProfileState candidate = profile_;
    RegionalOutpostReceipt receipt = ::executeEstablishRegionalOutpost(
        candidate,
        publishedContentRegistry(),
        EstablishRegionalOutpostCommand{std::move(definitionId)},
        CommandContext{profile_.revision, std::move(transactionId)});
    return finishBaseCommand(*this, std::move(receipt), [&] {
        return commitProfileCandidate(std::move(candidate));
    });
}

RegionalOutpostStaffingReceipt
GameSession::executeRegionalOutpostStaffing(
    RegionalOutpostDefinitionId definitionId,
    bool assign,
    std::string transactionId)
{
    ProfileState candidate = profile_;
    RegionalOutpostStaffingReceipt receipt =
        ::executeRegionalOutpostStaffing(
            candidate,
            publishedContentRegistry(),
            RegionalOutpostStaffingCommand{
                std::move(definitionId), assign},
            CommandContext{profile_.revision, std::move(transactionId)});
    return finishBaseCommand(*this, std::move(receipt), [&] {
        return commitProfileCandidate(std::move(candidate));
    });
}

BaseWorkforceReceipt GameSession::executeAssignBestBaseWorker(
    BaseFacilityStaffingKind facility,
    std::string transactionId)
{
    ProfileState candidate = profile_;
    BaseWorkforceReceipt receipt = ::executeAssignBestBaseWorker(
        candidate,
        publishedContentRegistry(),
        BaseFacilityStaffingCommand{facility},
        CommandContext{profile_.revision, std::move(transactionId)});
    return finishBaseCommand(*this, std::move(receipt), [&] {
        return commitProfileCandidate(std::move(candidate));
    });
}

BaseWorkforceReceipt GameSession::executeClearBaseWorker(
    BaseFacilityStaffingKind facility,
    std::string transactionId)
{
    ProfileState candidate = profile_;
    BaseWorkforceReceipt receipt = ::executeClearBaseWorker(
        candidate,
        publishedContentRegistry(),
        BaseFacilityStaffingCommand{facility},
        CommandContext{profile_.revision, std::move(transactionId)});
    return finishBaseCommand(*this, std::move(receipt), [&] {
        return commitProfileCandidate(std::move(candidate));
    });
}

BaseWorkforceReceipt GameSession::executeAutoFillBaseWorkers(
    std::string transactionId)
{
    ProfileState candidate = profile_;
    BaseWorkforceReceipt receipt = ::executeAutoFillBaseWorkers(
        candidate,
        publishedContentRegistry(),
        CommandContext{profile_.revision, std::move(transactionId)});
    return finishBaseCommand(*this, std::move(receipt), [&] {
        return commitProfileCandidate(std::move(candidate));
    });
}

BasePriorityReceipt GameSession::executeBaseWishFocus(
    std::optional<BaseWishInstanceId> focus, std::string transactionId)
{
    ProfileState candidate = profile_;
    auto receipt = ::executeBaseWishFocus(candidate, publishedContentRegistry(),
        focus, CommandContext{profile_.revision, std::move(transactionId)});
    if (receipt.succeeded && !receipt.alreadyCommitted &&
        !commitProfileCandidate(std::move(candidate)))
    {
        receipt.succeeded = false;
        receipt.error = DomainErrorCode::InvalidProfile;
        receipt.message = persistenceMessage_;
        receipt.revision = profile_.revision;
    }
    return receipt;
}

BasePriorityReceipt GameSession::executeBasePrioritySubmission(
    BasePriorityDefinitionId priorityDefinitionId,
    std::vector<AssetInstanceId> assetIds,
    std::string transactionId)
{
    ProfileState candidate = profile_;
    BasePriorityReceipt receipt = ::executeBasePrioritySubmission(
        candidate,
        publishedContentRegistry(),
        SubmitBasePriorityCommand{
            std::move(priorityDefinitionId), std::move(assetIds)},
        CommandContext{profile_.revision, std::move(transactionId)});
    return finishBaseCommand(*this, std::move(receipt), [&] {
        return commitProfileCandidate(std::move(candidate));
    });
}

WeaponAmmoReceipt GameSession::executeProfileWeaponAmmo(
    const WeaponAmmoCommand &command,
    std::string transactionId)
{
    if (alphaRaidActive_ && playerThrowFlightActive())
    {
        const bool otherThrowable = world_->thrownIllumination().flight() || world_->smoke().flight() ||
            world_->fireZones().flight();
        return {false, false, DomainErrorCode::IllegalDestination,
            otherThrowable ? "THROWABLE UNAVAILABLE HERE" : "DECOY UNAVAILABLE HERE",
            profile_.revision, WeaponAmmoResult::Dry, std::nullopt};
    }
    const auto weaponId = std::visit([](const auto &typed) -> std::optional<AssetInstanceId> {
        if constexpr (requires { typed.weaponAssetId; }) return typed.weaponAssetId;
        else return std::nullopt;
    }, command);
    const auto oldMagazine = weaponId ? installedMagazine(profile_, *weaponId) : std::nullopt;
    const auto *oldWeapon = weaponId ? profile_.assets.find(*weaponId) : nullptr;
    const bool oldChambered = oldWeapon && oldWeapon->chamberedRound.has_value();
    const auto oldMode = oldWeapon ? oldWeapon->fireMode : std::nullopt;
    ProfileState candidate = profile_;
    WeaponAmmoReceipt receipt = executeWeaponAmmo(
        candidate,
        publishedContentRegistry(),
        command,
        CommandContext{profile_.revision, std::move(transactionId)});
    if (!receipt.succeeded)
    {
        return receipt;
    }
    if (!commitProfileCandidate(
            std::move(candidate),
            !playerGameplayContext().available))
    {
        return WeaponAmmoReceipt{
            false,
            false,
            DomainErrorCode::InvalidProfile,
            persistenceMessage_,
            profile_.revision,
            WeaponAmmoResult::Dry,
            std::nullopt};
    }
    if(playerGameplayContext().available && !alphaRaidActive_)worldClockDirty_=true;
    if (receipt.alreadyCommitted) return receipt;
    if (weaponId)
    {
        const auto newMagazine = installedMagazine(profile_, *weaponId);
        if (oldMagazine != newMagazine)
        {
            if (oldMagazine) presentationEvents_.push_back(GameSessionPresentationEvent::WeaponMagazineRemoved);
            if (newMagazine) presentationEvents_.push_back(GameSessionPresentationEvent::WeaponMagazineInserted);
        }
        const auto *now = profile_.assets.find(*weaponId);
        if (!oldChambered && now && now->chamberedRound)
            presentationEvents_.push_back(GameSessionPresentationEvent::WeaponChambered);
    }
    switch (receipt.result)
    {
    case WeaponAmmoResult::Loaded:
        presentationEvents_.push_back(
            GameSessionPresentationEvent::MagazineLoaded);
        break;
    case WeaponAmmoResult::Unloaded:
        presentationEvents_.push_back(
            GameSessionPresentationEvent::MagazineUnloaded);
        break;
    case WeaponAmmoResult::Uninstalled:
        break;
    case WeaponAmmoResult::Installed:
    case WeaponAmmoResult::InstalledAndChambered:
        presentationEvents_.push_back(
            GameSessionPresentationEvent::ReloadCompleted);
        break;
    case WeaponAmmoResult::Chambered:
        break;
    case WeaponAmmoResult::FireModeChanged:
        if (weaponId == activeAlphaWeapon() && oldMode != weaponFireMode(*weaponId))
            weaponTriggerGate_.cancelUntilRelease();
        break;
    case WeaponAmmoResult::MalfunctionCleared:
        presentationEvents_.push_back(
            GameSessionPresentationEvent::MalfunctionCleared);
        break;
    case WeaponAmmoResult::Dry:
        presentationEvents_.push_back(
            GameSessionPresentationEvent::WeaponDryFire);
        break;
    case WeaponAmmoResult::Fired:
    case WeaponAmmoResult::FiredAndMalfunctioned:
    case WeaponAmmoResult::BlockedByMalfunction:
    case WeaponAmmoResult::Broken:
        break;
    }
    return receipt;
}

HealReceipt GameSession::executeBaseHeal(
    AssetInstanceId medkitAssetId,
    std::string transactionId)
{
    ProfileState candidate = profile_;
    HealReceipt receipt = executeHeal(
        candidate,
        publishedContentRegistry(),
        medkitAssetId,
        HealAccess::AnyOwned,
        CommandContext{profile_.revision, std::move(transactionId)});
    if (!receipt.succeeded)
    {
        return receipt;
    }
    if (!commitProfileCandidate(std::move(candidate)))
    {
        return HealReceipt{
            false,
            false,
            DomainErrorCode::InvalidProfile,
            persistenceMessage_,
            profile_.revision,
            0};
    }
    presentationEvents_.push_back(
        GameSessionPresentationEvent::MedicalCompleted);
    return receipt;
}

MedicalUseReceipt GameSession::executeBaseMedical(
    AssetInstanceId medicalAssetId,
    std::string transactionId)
{
    ProfileState candidate = profile_;
    MedicalUseReceipt receipt = executeMedicalUse(
        candidate,
        publishedContentRegistry(),
        medicalAssetId,
        MedicalAccess::AnyOwned,
        CommandContext{profile_.revision, std::move(transactionId)});
    if (!receipt.succeeded)
    {
        return receipt;
    }
    if (!commitProfileCandidate(std::move(candidate)))
    {
        return MedicalUseReceipt{
            false,
            false,
            DomainErrorCode::InvalidProfile,
            persistenceMessage_,
            profile_.revision};
    }
    presentationEvents_.push_back(
        GameSessionPresentationEvent::MedicalCompleted);
    return receipt;
}

BaseRestReceipt GameSession::executeBaseRest(
    std::uint32_t hours,
    std::string transactionId)
{
    ProfileState candidate = profile_;
    BaseRestReceipt receipt = ::executeBaseRest(
        candidate,
        publishedContentRegistry(),
        BaseRestCommand{hours},
        CommandContext{profile_.revision, std::move(transactionId)});
    if (!receipt.succeeded)
    {
        return receipt;
    }
    if (!commitProfileCandidate(std::move(candidate)))
    {
        return BaseRestReceipt{
            false,
            false,
            DomainErrorCode::InvalidProfile,
            persistenceMessage_,
            profile_.revision};
    }
    recordBaseCompletionEvents(
        receipt.construction,
        receipt.manufacturing,
        receipt.residentTreatment,
        false);
    worldClockDirty_ = false;
    worldClockCheckpointElapsedSeconds_ = 0.0F;
    return receipt;
}

BaseManufacturingReceipt GameSession::executeStartBaseManufacturing(
    BaseManufacturingRecipeDefinitionId definitionId,
    std::string transactionId)
{
    ProfileState candidate = profile_;
    BaseManufacturingReceipt receipt = ::executeStartBaseManufacturing(
        candidate,
        publishedContentRegistry(),
        StartBaseManufacturingCommand{std::move(definitionId)},
        CommandContext{profile_.revision, std::move(transactionId)});
    return finishBaseCommand(*this, std::move(receipt), [&] {
        return commitProfileCandidate(std::move(candidate));
    });
}

BaseManufacturingReceipt GameSession::executeExpediteBaseManufacturing(
    BaseServiceJobId jobId, AssetInstanceId materialId, ProfileRevision expectedRevision, std::string transactionId)
{
    ProfileState candidate = profile_;
    auto receipt = ::executeExpediteBaseManufacturing(candidate, publishedContentRegistry(),
        {jobId, materialId}, {expectedRevision, std::move(transactionId)});
    if (!receipt.succeeded || receipt.alreadyCommitted)
        return receipt;
    if (!commitProfileCandidate(std::move(candidate)))
        return {false, false, DomainErrorCode::InvalidProfile, persistenceMessage_, profile_.revision};
    return receipt;
}

BaseManufacturingReceipt GameSession::executeCancelBaseManufacturing(
    std::string transactionId)
{
    ProfileState candidate = profile_;
    BaseManufacturingReceipt receipt = ::executeCancelBaseManufacturing(
        candidate,
        publishedContentRegistry(),
        CommandContext{profile_.revision, std::move(transactionId)});
    return finishBaseCommand(*this, std::move(receipt), [&] {
        return commitProfileCandidate(std::move(candidate));
    });
}

BaseManufacturingReceipt GameSession::executeCollectBaseManufacturing(
    std::string transactionId)
{
    ProfileState candidate = profile_;
    BaseManufacturingReceipt receipt = ::executeCollectBaseManufacturing(
        candidate,
        publishedContentRegistry(),
        CommandContext{profile_.revision, std::move(transactionId)});
    return finishBaseCommand(*this, std::move(receipt), [&] {
        return commitProfileCandidate(std::move(candidate));
    });
}

BaseMedicalServiceReceipt GameSession::executeBasePaidMedicalService(
    std::string transactionId)
{
    ProfileState candidate = profile_;
    BaseMedicalServiceReceipt receipt = executeBaseMedicalService(
        candidate,
        publishedContentRegistry(),
        BaseMedicalServiceCommand{},
        CommandContext{profile_.revision, std::move(transactionId)});
    if (!receipt.succeeded)
    {
        return receipt;
    }
    if (!commitProfileCandidate(std::move(candidate)))
    {
        receipt.succeeded = false;
        receipt.error = DomainErrorCode::InvalidProfile;
        receipt.message = persistenceMessage_;
        receipt.revision = profile_.revision;
        return receipt;
    }
    presentationEvents_.push_back(
        GameSessionPresentationEvent::MedicalCompleted);
    return receipt;
}

ResidentTreatmentReceipt GameSession::executeStartResidentTreatment(
    std::string transactionId)
{
    ProfileState candidate = profile_;
    ResidentTreatmentReceipt receipt = ::executeStartResidentTreatment(
        candidate,
        publishedContentRegistry(),
        StartResidentTreatmentCommand{},
        CommandContext{profile_.revision, std::move(transactionId)});
    return finishBaseCommand(*this, std::move(receipt), [&] {
        return commitProfileCandidate(std::move(candidate));
    });
}

WeaponMaintenanceReceipt GameSession::executeBaseWeaponMaintenance(
    AssetInstanceId kitAssetId,
    AssetInstanceId weaponAssetId,
    std::string transactionId)
{
    ProfileState candidate = profile_;
    WeaponMaintenanceReceipt receipt = executeWeaponMaintenance(
        candidate,
        publishedContentRegistry(),
        WeaponMaintenanceCommand{
            kitAssetId,
            weaponAssetId,
            MaintenanceAccess::AnyOwned,
            MaintenanceLocation::Base},
        CommandContext{profile_.revision, std::move(transactionId)});
    return finishBaseCommand(*this, std::move(receipt), [&] {
        return commitProfileCandidate(std::move(candidate));
    });
}

ArmorMaintenanceReceipt GameSession::executeBaseArmorMaintenance(
    AssetInstanceId kitAssetId,
    AssetInstanceId armorAssetId,
    std::string transactionId)
{
    ProfileState candidate = profile_;
    ArmorMaintenanceReceipt receipt = executeArmorMaintenance(
        candidate,
        publishedContentRegistry(),
        ArmorMaintenanceCommand{
            kitAssetId,
            armorAssetId,
            MaintenanceAccess::AnyOwned,
            MaintenanceLocation::Base},
        CommandContext{profile_.revision, std::move(transactionId)});
    if (!receipt.succeeded)
    {
        persistenceMessage_ = receipt.message;
        return receipt;
    }
    if (!commitProfileCandidate(std::move(candidate)))
    {
        return ArmorMaintenanceReceipt{
            false,
            false,
            DomainErrorCode::InvalidProfile,
            persistenceMessage_,
            profile_.revision};
    }
    return receipt;
}

InventoryReceipt GameSession::executeBaseWeaponComponentChange(const WeaponComponentCommand &command, std::string transactionId)
{
    if (alphaRaidActive_ || profile_.pendingRaid)
        return {false, false, DomainErrorCode::IllegalDestination, "BASE COMMAND UNAVAILABLE DURING RAID", profile_.revision};
    ProfileState candidate = profile_;
    auto scoped = command;
    scoped.carriedOnly |= carriedGearOnly(basePlayerWorld_);
    auto receipt = executeWeaponComponentChange(candidate, publishedContentRegistry(), scoped,
        CommandContext{profile_.revision, std::move(transactionId)});
    if (!receipt.succeeded) return receipt;
    if (!commitProfileCandidate(std::move(candidate)))
    {
        receipt.succeeded = false;
        receipt.error = DomainErrorCode::InvalidProfile;
        receipt.message = persistenceMessage_;
        receipt.revision = profile_.revision;
    }
    else
    {
        configuredWeaponAssetId_.reset();
        configuredBaseWeaponAssetId_.reset();
        // Developer tuning must not mask a newly committed player modification.
        developerWeaponOverrides_.clear();
    }
    return receipt;
}

GunsmithMaintenanceReceipt GameSession::executeBaseGunsmithMaintenance(
    AssetInstanceId weaponAssetId,
    std::string transactionId)
{
    ProfileState candidate = profile_;
    GunsmithMaintenanceReceipt receipt = executeGunsmithMaintenance(
        candidate,
        publishedContentRegistry(),
        StartGunsmithMaintenanceCommand{weaponAssetId},
        CommandContext{profile_.revision, std::move(transactionId)});
    return finishBaseCommand(*this, std::move(receipt), [&] {
        return commitProfileCandidate(std::move(candidate));
    });
}

GunsmithCollectionReceipt GameSession::collectBaseGunsmithMaintenance(
    std::string transactionId)
{
    ProfileState candidate = profile_;
    GunsmithCollectionReceipt receipt = executeGunsmithCollection(
        candidate,
        publishedContentRegistry(),
        CommandContext{profile_.revision, std::move(transactionId)});
    return finishBaseCommand(*this, std::move(receipt), [&] {
        return commitProfileCandidate(std::move(candidate));
    });
}
