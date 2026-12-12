#include "ui_deployment_kit.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <string_view>

#include <fmt/format.h>

#include "profile_container_presentation.h"

namespace {
using Slot = EquipmentSlotKind;

struct SlotLayout {
    Slot slot;
    SDL_FRect rect;
    std::string_view emptyLabel;
};

constexpr std::array<SlotLayout, 8> slots{{
    {Slot::Helmet, {80, 176, 126, 74}, "HELMET"},
    {Slot::BodyArmor, {218, 176, 126, 74}, "BODY ARMOR"},
    {Slot::ChestRig, {80, 262, 126, 74}, "CHEST RIG"},
    {Slot::Backpack, {218, 262, 126, 74}, "BACKPACK"},
    {Slot::PrimaryWeapon, {80, 412, 264, 72}, "LONG GUN"},
    {Slot::SecondaryWeapon, {80, 496, 264, 72}, "LONG GUN"},
    {Slot::Sidearm, {80, 580, 126, 72}, "SIDEARM"},
    {Slot::QuickMelee, {218, 580, 126, 72}, "V QUICK MELEE"},
}};

// A press is bound to what was shown, including unsaved moves within one
// revision. Length-prefix stable IDs so separators inside them cannot alias.
void appendAsset(std::string &key, const AssetRecord &asset) {
    const auto &id = asset.definitionId.value();
    fmt::format_to(std::back_inserter(key), ":{}:{}:{}:{}:{}", asset.instanceId, id.size(), id,
                   asset.quantity, static_cast<int>(asset.orientation));
}

ProfileInventoryViewport viewport(const UiDeploymentKitGrid &grid) {
    const InventoryGridSize size{grid.cols, grid.rows};
    return {size, size, {}, grid.rect.x, grid.rect.y, grid.cellSize, false};
}

void projectGrid(UiDeploymentKit &kit, std::size_t index, const UiDeploymentKitSlot &slot,
                 const ProfileState &profile, const ContentRegistry &content, UiLanguage language) {
    auto &grid = kit.grids[index];
    grid.rect = {400, index == 0 ? 176.0F : 412.0F, 0, 0};
    if (!slot.id)
        return;

    // The save reader migrates historical pockets into the unified rig.
    // Never present an old pocket as the entire container.
    if (slot.slot == Slot::ChestRig && profile.chestRigLayoutVersion != 1)
        return;
    const auto &owner = content.item(profile.assets.find(slot.id)->definitionId);
    if (owner.containerCompartments.size() != 1)
        return;
    const auto container = ProfileContainerId::compartment(slot.id, 0);
    const auto size = profileContainerSize(profile, content, container);
    if (size.width <= 0 || size.height <= 0)
        return;

    grid.id = slot.id;
    grid.label = slot.label;
    grid.cols = size.width;
    grid.rows = size.height;
    const float height = index == 0 ? 160.0F : 240.0F;
    grid.cellSize = std::min({40.0F, 360.0F / grid.cols, height / grid.rows});
    const auto view = viewport(grid);
    const auto clip = view.clip();
    grid.rect.w = clip.width;
    grid.rect.h = clip.height;
    fmt::format_to(std::back_inserter(kit.contextKey), "|g{}:{}:{}:{}", index, grid.id, grid.cols, grid.rows);

    for (const auto *asset : assetsInContainer(profile, container)) {
        const auto origin = std::get<StoredAssetLocation>(asset->location).origin;
        const auto &definition = content.item(asset->definitionId);
        const auto shape = inventoryFootprint(definition, asset->orientation);
        const auto b = view.bounds(origin, shape);
        grid.items.push_back({{b.x, b.y, b.width, b.height},
                              asset->instanceId,
                              localizeUiText(language, definition.displayName),
                              asset->quantity,
                              asset->orientation,
                              origin,
                              shape});
        grid.used += shape.width * shape.height;
        appendAsset(kit.contextKey, *asset);
        fmt::format_to(std::back_inserter(kit.contextKey), ":{}:{}:{}:{}", origin.x, origin.y, shape.width,
                       shape.height);
    }
}

bool covers(const UiDeploymentKitItem &item, GridPosition cell) {
    return cell.x >= item.origin.x && cell.y >= item.origin.y &&
           cell.x < item.origin.x + item.footprint.width && cell.y < item.origin.y + item.footprint.height;
}
} // namespace

UiDeploymentKit projectUiDeploymentKit(const ProfileState &profile, const ContentRegistry &content,
                                       UiLanguage language) {
    UiDeploymentKit kit;
    kit.weightGrams = carriedWeightGrams(profile, content);
    kit.contextKey = fmt::format("{}:{}:{}:{}:{}", profile.profileId.size(), profile.profileId,
                                 profile.chestRigLayoutVersion, static_cast<int>(language), kit.weightGrams);

    for (std::size_t i = 0; i < slots.size(); ++i) {
        const auto &[kind, rect, empty] = slots[i];
        auto &slot = kit.slots[i];
        slot.slot = kind;
        slot.rect = rect;
        const auto equipped = equippedAsset(profile, kind);
        if (!equipped) {
            slot.label = localizeUiText(language, empty);
            continue;
        }

        const auto &asset = *profile.assets.find(*equipped);
        slot.id = *equipped;
        slot.label = localizeUiText(language, content.item(asset.definitionId).displayName);
        fmt::format_to(std::back_inserter(kit.contextKey), "|s{}", static_cast<int>(kind));
        appendAsset(kit.contextKey, asset);
    }
    projectGrid(kit, 0, kit.slots[2], profile, content, language);
    projectGrid(kit, 1, kit.slots[3], profile, content, language);
    kit.contentsKey = kit.contextKey;
    kit.contextKey += fmt::format("|r{}", profile.revision);
    return kit;
}

std::optional<UiDeploymentKitDrag> beginUiDeploymentKitDrag(const UiDeploymentKit &kit, Vec2 position) {
    for (const auto &grid : kit.grids) {
        if (!grid.id)
            continue;
        const auto cell = viewport(grid).cellAt({position.x, position.y});
        if (!cell)
            continue;
        for (const auto &item : grid.items) {
            if (covers(item, *cell))
                return UiDeploymentKitDrag{item.id,
                                           {position.x - item.rect.x, position.y - item.rect.y},
                                           item.rect,
                                           {cell->x - item.origin.x, cell->y - item.origin.y},
                                           kit.contextKey};
        }
    }
    return std::nullopt;
}

std::optional<InventoryMoveCommand> dropUiDeploymentKitDrag(const UiDeploymentKit &kit,
                                                            const UiDeploymentKitDrag &drag, Vec2 position) {
    if (!drag.id || drag.contextKey.empty() || drag.contextKey != kit.contextKey)
        return std::nullopt;

    const UiDeploymentKitItem *source = nullptr;
    AssetInstanceId sourceContainer{};
    for (const auto &grid : kit.grids) {
        for (const auto &item : grid.items) {
            if (item.id == drag.id) {
                source = &item;
                sourceContainer = grid.id;
            }
        }
    }
    if (!source || !sourceContainer)
        return std::nullopt;
    const auto shape = source->footprint;
    const auto offset = drag.grabbedCell;
    if (offset.x < 0 || offset.y < 0 || offset.x >= shape.width || offset.y >= shape.height)
        return std::nullopt;

    for (const auto &grid : kit.grids) {
        if (!grid.id)
            continue;
        const auto cell = viewport(grid).cellAt({position.x, position.y});
        if (!cell)
            continue;
        const GridPosition origin{cell->x - offset.x, cell->y - offset.y};
        if ((grid.id == sourceContainer && origin == source->origin) || origin.x < 0 || origin.y < 0 ||
            origin.x > grid.cols - shape.width || origin.y > grid.rows - shape.height)
            return std::nullopt;

        // The approved board only offers moves to vacant space. An implicit
        // stack or swap would change what the player just reviewed.
        for (const auto &other : grid.items) {
            if (other.id != source->id && origin.x < other.origin.x + other.footprint.width &&
                origin.y < other.origin.y + other.footprint.height &&
                origin.x + shape.width > other.origin.x && origin.y + shape.height > other.origin.y)
                return std::nullopt;
        }
        return InventoryMoveCommand{
            source->id, 0, {ProfileContainerId::compartment(grid.id, 0), origin}, source->orientation};
    }
    return std::nullopt;
}
