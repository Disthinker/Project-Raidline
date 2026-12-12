#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <SDL3/SDL_rect.h>

#include "inventory_domain.h"
#include "ui_localization.h"
#include "vec2.h"

struct UiDeploymentKitSlot {
    EquipmentSlotKind slot{};
    SDL_FRect rect{};
    AssetInstanceId id{};
    std::string label;
};

struct UiDeploymentKitItem {
    SDL_FRect rect{};
    AssetInstanceId id{};
    std::string label;
    std::uint32_t quantity{};
    ItemOrientation orientation{};
    GridPosition origin{};
    InventoryFootprint footprint{};
};

struct UiDeploymentKitGrid {
    SDL_FRect rect{};
    AssetInstanceId id{}; // Equipped container owner. Zero leaves the section empty.
    std::string label;
    int cols{}, rows{}, used{};
    float cellSize{};
    std::vector<UiDeploymentKitItem> items;
};

struct UiDeploymentKit {
    std::uint64_t weightGrams{};
    std::string contentsKey; // Stable across purchases that change only the wallet/archive.
    std::array<UiDeploymentKitSlot, 8> slots{};
    std::array<UiDeploymentKitGrid, 2> grids{}; // Chest rig, backpack.
    std::string contextKey;
};

struct UiDeploymentKitDrag {
    AssetInstanceId id{};
    Vec2 offset{}; // Pointer offset from the item's top left, in logical pixels.
    SDL_FRect rect{};
    GridPosition grabbedCell{}; // Preserve the grabbed cell even between unequal grids.
    std::string contextKey;
};

[[nodiscard]] UiDeploymentKit projectUiDeploymentKit(const ProfileState &, const ContentRegistry &,
                                                     UiLanguage);
[[nodiscard]] std::optional<UiDeploymentKitDrag> beginUiDeploymentKitDrag(const UiDeploymentKit &,
                                                                          Vec2 position);

// Use a fresh projection on release. The returned whole-stack intent still
// requires the ordinary inventory query and revision-checked command.
[[nodiscard]] std::optional<InventoryMoveCommand>
dropUiDeploymentKitDrag(const UiDeploymentKit &, const UiDeploymentKitDrag &, Vec2 position);
