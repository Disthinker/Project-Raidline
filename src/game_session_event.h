#pragma once

// One-shot presentation facts. Only producers and consumers need the list.
// This queue is transient and never forms part of the persisted profile.
enum class GameSessionPresentationEvent
{
    WeaponDryFire,
    WeaponChambered,
    ReloadStarted,
    ReloadCompleted,
    MagazineLoaded,
    MagazineUnloaded,
    MedicalStarted,
    MedicalCompleted,
    MedicalInterrupted,
    WeaponEquipped,
    MalfunctionCleared,
    LootPickedUp,
    RescueSecured,
    BaseDormitoryUpgradeCompleted,
    BaseKitchenWaterUpgradeCompleted,
    BaseWorkshopUpgradeCompleted,
    BaseMedicalUpgradeCompleted,
    BaseManufacturingCompleted,
    BaseResidentTreatmentCompleted,
    PlayerHurtLight,
    PlayerHurtHeavy,
    WeaponMagazineRemoved,
    WeaponMagazineInserted,
    BaseArmorRepairResearchCompleted,
    DefenseDecoyPulse,
    DefenseGrenadeExplosion,
};
