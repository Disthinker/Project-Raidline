#pragma once

#include "profile_state.h"

namespace profile_validation
{
bool placementFits(
    const ProfileState &profile,const ContentRegistry &content,ProfileContainerId container,
    GridPosition origin,const ItemDefinition &definition,ItemOrientation orientation,
    std::optional<AssetInstanceId> ignoredAsset);

bool publishedBaseFacilityLevel(
    const BaseConstructionState &state,
    BaseFacilityUpgradeTarget target,
    const ContentRegistry &content) noexcept;
bool validBasePriorityState(
    const BasePriorityState &state,
    std::uint64_t elapsedWorldMinutes,
    const ContentRegistry &content) noexcept;
bool validPowerJobBonus(std::uint32_t bonus, std::uint64_t start, std::uint64_t finish,
                        std::uint64_t current) noexcept;
bool validResidentTreatmentCost(
    const ActiveResidentTreatment &treatment, const ContentRegistry &content);
bool validEmergencyPower(
    const BaseEmergencyPowerState &power, const BaseConstructionState &construction,
    std::uint64_t minute, std::optional<BaseServiceJobId> workshop,
    std::optional<BaseServiceJobId> medical);
bool validBaseMoraleSnapshot(
    const BaseMoraleState &morale,
    const BaseCommunityEventState &event,
    std::string_view profileId,
    const WorldClockState &worldClock,
    const ContentRegistry &content) noexcept;

bool validIntelligenceArchive(const ContentRegistry &content,
                              const RaidIntelligenceArchiveState &archive) noexcept;

bool validLostRecordMetadata(const ProfileState &profile, const ContentRegistry &content,
                             const LostRaidRecord &record);

bool overlaps(ContentRect left, ContentRect right) noexcept;

ProfileValidationResult validateAssets(
    const ProfileState &profile, const ContentRegistry &content,
    std::set<AssetInstanceId> &groundAssetIds);

// One transient context per frozen raid. Subsequent checks consume only facts
// collected by earlier, successful checks. No state survives a validation.
class PendingRaidChecks
{
public:
    PendingRaidChecks(const ProfileState &owner, const ContentRegistry &catalog,
                      const std::set<AssetInstanceId> &ground)
        : profile(owner), content(catalog), groundAssetIds(ground),
          raid(*owner.pendingRaid),
          pursuit(raid.selfRecovery && raid.selfRecovery->pursuit
                    ? &*raid.selfRecovery->pursuit : nullptr) {}

    ProfileValidationResult validate();

private:
    const ProfileState &profile;
    const ContentRegistry &content;
    const std::set<AssetInstanceId> &groundAssetIds;
    const PendingRaidSnapshot &raid;
    const RaidLostWeaponPursuitSnapshot *pursuit;
    const MapDefinition *raidMap{};

    void resolveRuleVersion();
    bool legacyPlayableOutdoorRules{};
    bool legacyDistrictLayoutRules{};
    bool legacyResourceEcologyRules{};
    bool highRiskCrisisRules{};
    bool frontierLootIdentityRules{};
    bool expandedResourceEcologyRules{};
    bool encounterEcologyRules{};
    bool protectedEncounterSpawnRules{};
    bool resourceEcologyRules{};
    bool districtLayoutRules{};
    bool playableOutdoorRules{};
    bool advancedLootRules{};
    bool travelRules{};
    bool spatialLayoutRules{};
    bool interiorRules{};
    bool specialLocationRules{};
    bool buildingIntelligenceRules{};
    bool multipleInteriorRules{};
    bool selfRecoveryRules{};
    bool outpostRestorationRules{};
    bool baseSiteClearanceRules{};
    bool basePerimeterSweepRules{};
    bool runnerEcologyRules{};

    std::set<AssetInstanceId> selfRecoveryRootIds;
    std::vector<EnemyVariantKind> expectedEnemyKinds;
    std::size_t outdoorEnemyCount{}, outdoorRegularLootCount{};
    std::size_t expectedResourceLootCount{}, expectedInteriorCount{}, regionalMissionCount{};
    bool hospitalDepotRaid{}, hospitalFractureEncounter{};

    ProfileValidationResult validateActivity();
    ProfileValidationResult validateCredential() const;
    ProfileValidationResult validateStartingAssets() const;
    ProfileValidationResult validatePopulation();
    ProfileValidationResult validateRegionalMissions();
    ProfileValidationResult validateRecovery() const;
    ProfileValidationResult validateSpatialLayout() const;
    ProfileValidationResult validateHighRiskCrisis() const;
    ProfileValidationResult validateInteriors() const;
    ProfileValidationResult validateTravel() const;
    ProfileValidationResult validateLoot();
    ProfileValidationResult validateEncounters();
    ProfileValidationResult validateDeployments() const;
    ProfileValidationResult validateCarriedAssetsAndRescue() const;
};
} // namespace profile_validation
