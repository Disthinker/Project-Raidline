#pragma once

#include "profile_state.h"

// Structural ownership follows stored and installed items, including a
// retained magazine. A magazine held mid-reload is temporary, not installed.
[[nodiscard]] std::optional<AssetInstanceId> inventoryParentAsset(const AssetRecord &) noexcept;
[[nodiscard]] const AssetRecord *inventoryOwnershipRoot(const AssetRegistry &, AssetInstanceId) noexcept;
// Both lost kits and paid recovery orders own their entire item tree.
// This query also works with inventory previews containing only the asset graph.
[[nodiscard]] bool assetAwaitingRecovery(const ProfileState &, AssetInstanceId) noexcept;
