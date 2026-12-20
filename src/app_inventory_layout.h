#pragma once

#include "inventory_interaction.h"
#include "profile_container_presentation.h"
#include "profile_inventory_interaction.h"
#include "ui_field_canvas.h"
#include "weapon_component_domain.h"
#include <SDL3/SDL_render.h>
#include <array>

class GameSession;

namespace raidline::view {
inline constexpr float kInventoryCellSize{64.0f};
inline constexpr float kInventoryPanelPadding{16.0f};
inline constexpr float kInventoryHeaderHeight{32.0f};
inline constexpr float kStashPanelX{410.0F};
inline constexpr float kStashPanelY{90.0F};
inline constexpr float kBasePocketCellSize{28.0F};
inline constexpr std::array<EquipmentSlotKind, 3> kWeaponEquipmentSlots{
    EquipmentSlotKind::PrimaryWeapon,
    EquipmentSlotKind::SecondaryWeapon,
    EquipmentSlotKind::Sidearm};
inline constexpr std::array<EquipmentSlotKind, 8> kProfileEquipmentSlots{
    EquipmentSlotKind::PrimaryWeapon,
    EquipmentSlotKind::SecondaryWeapon,
    EquipmentSlotKind::Sidearm,
    EquipmentSlotKind::Helmet,
    EquipmentSlotKind::BodyArmor,
    EquipmentSlotKind::ChestRig,
    EquipmentSlotKind::Backpack,EquipmentSlotKind::QuickMelee};
std::string_view fieldSlotId(EquipmentSlotKind slot) noexcept;
SDL_FRect equipmentSlotRect(EquipmentSlotKind slot, const UiFieldCanvas *canvas = nullptr) noexcept;
SDL_FRect installedMagazineRect(EquipmentSlotKind slot, const UiFieldCanvas *canvas = nullptr) noexcept;
ProfileCarriedMetrics carriedMetrics(const UiFieldCanvas *canvas);
bool contains(const SDL_FRect &rect, MousePosition point) noexcept;

struct ProfileGridView
{
    ProfileContainerId container;
    float x{};
    float y{};
    float cellSize{};
    std::string label;
    std::optional<SDL_FRect> clip;
    std::optional<ProfileInventoryViewport> viewport;
    bool rightPanel{};
};

std::vector<ProfileGridView> profileGridViews(
    const ProfileState &profile, bool includeStash,
    std::optional<AssetInstanceId> externalContainerId = std::nullopt,
    const ProfileInventoryPresentation *presentation = nullptr, const UiFieldCanvas *canvas = nullptr);

struct ProfileAssetHit
{
    const AssetRecord *asset{};
    SDL_FRect bounds{};
    float cellSize{};
    GridPosition itemOrigin{};
    GridPosition clickedCell{};
};

std::optional<ProfileAssetHit> profileAssetHitAt(
    const ProfileState &profile, MousePosition position, bool includeStash,
    std::optional<AssetInstanceId> externalContainerId = std::nullopt,
    const ProfileInventoryPresentation *presentation = nullptr, const UiFieldCanvas *canvas = nullptr,
    const GameSession *raidSearch = nullptr);
std::optional<ProfileDropTarget> profileDropTargetAt(
    const ProfileState &profile, MousePosition position, bool includeStash,
    bool allowBaseGround, GridPosition grabOffset,
    std::optional<AssetInstanceId> draggedAssetId,
    std::optional<AssetInstanceId> externalContainerId = std::nullopt,
    const ProfileInventoryPresentation *presentation = nullptr, const UiFieldCanvas *canvas = nullptr,
    const GameSession *raidSearch = nullptr, std::optional<InventoryFootprint> dragShape = std::nullopt);
SDL_FRect profileBaseGroundDropRect(const UiFieldCanvas *canvas = nullptr) noexcept;
SDL_FRect profileGroundContainerPickupRect() noexcept;
double orientationAngle(
    ItemOrientation orientation) noexcept;
void renderOrientedTexture(
    SDL_Renderer *renderer,
    SDL_Texture *texture,
    const SDL_FRect &orientedBounds,
    float baseWidth,
    float baseHeight,
    ItemOrientation orientation);
void renderItemQuantityBadge(
    SDL_Renderer *renderer,
    const SDL_FRect &itemBounds,
    std::uint32_t quantity,
    bool showSingle = false);
std::optional<WeaponComponentCommand> dragMountCommand(const ProfileState &profile,
                                                       AssetInstanceId gun, AssetInstanceId part, bool carriedOnly);
bool sameItemContextView(const ProfileInventoryPresentation &a,
                         const ProfileInventoryPresentation &b);
} // namespace raidline::view
