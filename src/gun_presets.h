#pragma once
#include "weapon_component_domain.h"

inline constexpr std::array<std::string_view, 3> kGunPresetNames{"preset.a","preset.b","preset.c"};

struct GunPresetCommand {
    AssetInstanceId gun{};
    GunPreset draft;
    std::string destination; // empty = apply to this instance
};

enum class GunPresetIssueKind { Unavailable, WrongModel, InvalidMode, Unknown, Incompatible,
    Conflict, MissingMount, MissingPart, NoSpace, InvalidState };
struct GunPresetIssue {
    GunPresetIssueKind kind;
    ItemDefinitionId part{}, other{};
    friend bool operator==(const GunPresetIssue &,const GunPresetIssue &) = default;
};
struct GunPresetPlan {
    bool canSave{}, canApply{};
    WeaponUseDefinition before{}, after{};
    std::vector<GunPresetIssue> issues;
    std::vector<WeaponComponentReturn> returned;
};

// Learns owned components only. Neither shop availability nor a scene container counts.
void learnGunComponents(ProfileState &, const ContentRegistry &);
[[nodiscard]] ProfileValidationResult validateGunPresets(const ProfileState &, const ContentRegistry &);
[[nodiscard]] GunPreset currentGunPreset(const ProfileState &, AssetInstanceId);
[[nodiscard]] GunPresetPlan queryGunPreset(const ProfileState &, const ContentRegistry &,
                                           AssetInstanceId, const GunPreset &);
[[nodiscard]] InventoryReceipt executeGunPreset(ProfileState &, const ContentRegistry &,
                                                const GunPresetCommand &, const CommandContext &);
