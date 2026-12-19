#pragma once
#include "profile_state.h"
#include "inventory_domain.h"

[[nodiscard]] bool townProvisionAvailable(const ProfileState &, AssetInstanceId);
[[nodiscard]] InventoryReceipt consumeTownProvision(ProfileState &, AssetInstanceId, const CommandContext &);

inline constexpr float kHomeTownClearStageSeconds = 4.F;
inline constexpr float kHomeTownClearTotalSeconds = 3.F * kHomeTownClearStageSeconds;
[[nodiscard]] bool homeTownRoomKnown(std::string_view roomId);
[[nodiscard]] bool validHomeTownArrival(std::string_view roomId, Vec2 center,
                                        Vec2 playerSize, Vec2 outdoorSize);
[[nodiscard]] bool homeTownExpeditionReady(const ProfileState &profile);
[[nodiscard]] bool validHomeTownProgress(const HomeFoundingState &founding);
[[nodiscard]] bool storeTownLoot(ProfileState &profile, const ContentRegistry &content,
                                 const ItemDefinition &item, unsigned count, bool allowEquip=true);
[[nodiscard]] HomeTownActionResult homeTownSearch(
    ProfileState &profile, const ContentRegistry &content, std::string_view roomId);
[[nodiscard]] bool needsTownEmergencyMeal(const ProfileState &);
[[nodiscard]] HomeTownActionResult homeTownDeliverFood(ProfileState &profile, const ContentRegistry &content);
