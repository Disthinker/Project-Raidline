#include "app_inventory_layout.h"
#include "game_session.h"
#include "app_view_support.h"
#include "ui_field_canvas.h"
#include "ui_pixel_font.h"
#include "content_registry.h"
#include "profile_container_presentation.h"
#include <algorithm>
#include <cstdint>
#include <cmath>
#include <optional>
#include <utility>
#include <variant>
#include <string>

namespace raidline::view {
std::string_view fieldSlotId(EquipmentSlotKind slot) noexcept
{
    switch (slot) {
    case EquipmentSlotKind::Helmet: return "slot-helmet";
    case EquipmentSlotKind::BodyArmor: return "slot-armor";
    case EquipmentSlotKind::ChestRig: return "slot-rig";
    case EquipmentSlotKind::Backpack: return "slot-bag";
    case EquipmentSlotKind::PrimaryWeapon: return "slot-primary";
    case EquipmentSlotKind::SecondaryWeapon: return "slot-secondary";
    case EquipmentSlotKind::Sidearm: return "slot-sidearm";
    case EquipmentSlotKind::QuickMelee: return "slot-melee";
    }
    return {};
}

SDL_FRect equipmentSlotRect(EquipmentSlotKind slot, const UiFieldCanvas *canvas) noexcept
{
    if (canvas) return canvas->bounds(fieldSlotId(slot));
    const auto r=profileEquipmentBounds(slot);
    return {r.x,r.y,r.width,r.height};
}

SDL_FRect installedMagazineRect(EquipmentSlotKind slot, const UiFieldCanvas *canvas) noexcept
{
    const auto r=equipmentSlotRect(slot,canvas);
    if (canvas) return {r.x+r.w-23,r.y+3,20,r.h-6};
    return {r.x+r.w-28,r.y+r.h-34,24,30};
}

ProfileCarriedMetrics carriedMetrics(const UiFieldCanvas *canvas)
{
    if (!canvas) return {};
    const auto clip=canvas->bounds("carried-clip");
    const auto rig=canvas->bounds("rig-grid");
    const auto bag=canvas->bounds("bag-grid");
    return {{clip.x,clip.y,clip.w,clip.h},rig.x,rig.y,rig.w/5,bag.w/9,
        rig.y-clip.y,bag.y-rig.y-rig.h};
}

bool contains(const SDL_FRect &rect, MousePosition point) noexcept
{
    return point.x >= rect.x && point.y >= rect.y &&
           point.x < rect.x + rect.w && point.y < rect.y + rect.h;
}

std::vector<ProfileGridView> profileGridViews(
    const ProfileState &profile, bool includeStash,
    std::optional<AssetInstanceId> externalContainerId,
    const ProfileInventoryPresentation *presentation, const UiFieldCanvas *canvas)
{
    const ProfileInventoryPresentation fallback;
    const auto &state=presentation?*presentation:fallback;
    const auto &content=publishedContentRegistry();
    std::vector<ProfileGridView> result;
    const auto append=[&](ProfileContainerId container,float x,float y,float cell,
                          InventoryGridSize window,std::string label,
                          std::optional<SDL_FRect> panelClip=std::nullopt) {
        if (!panelClip) {
            window=wholeItemWindow(profile,content,container);
            cell=std::min(cell,std::floor(8.F*cell/std::max(window.width,window.height)));
        }
        ProfileInventoryViewport v{profileContainerSize(profile,content,container),window,
            state.originFor(container),x,y,cell,!panelClip};
        // Personal grids are continuous and scroll as one module.
        if(panelClip) v.origin={}; else v.clamp();
        const auto c=v.clip();SDL_FRect clip{c.x,c.y,c.width,c.height};
        if (!panelClip) {
            // Render and hit-test the same physical cells on partial pages.
            clip.w=std::min(clip.w,(v.size.width-v.origin.x)*cell);
            clip.h=std::min(clip.h,(v.size.height-v.origin.y)*cell);
        }
        if(panelClip) {
            SDL_FRect intersection{};
            if(!SDL_GetRectIntersectionFloat(&clip,&*panelClip,&intersection))return;
            clip=intersection;
        }
        result.push_back({container,x-v.origin.x*cell,
            y-v.origin.y*cell,cell,std::move(label),clip,v,!panelClip});
    };
    const SDL_FRect right = canvas ? canvas->bounds("stash-grid") : SDL_FRect{808,128,448,448};
    if(externalContainerId) {
        if(const auto *owner=profile.assets.find(*externalContainerId)) {
            const auto &d=content.item(owner->definitionId);
            if(!d.containerCompartments.empty()) {
                const auto index=std::min(state.externalCompartment,
                    static_cast<std::uint32_t>(d.containerCompartments.size()-1));
                append(ProfileContainerId::compartment(*externalContainerId,index),right.x,right.y,right.w/8,{8,8},"");
            }
        }
    } else if(includeStash) {
        const bool overflow=state.legacyOverflow && !assetsInContainer(profile,ProfileContainerId::legacyOverflow()).empty();
        const bool returns=!overflow && state.returns && !assetsInContainer(profile,ProfileContainerId::baseIntake()).empty();
        append(overflow?ProfileContainerId::legacyOverflow():returns?ProfileContainerId::baseIntake():ProfileContainerId::stash(),
               right.x,right.y,right.w/8,{8,8},"");
    }
    const auto metrics=carriedMetrics(canvas);
    const SDL_FRect clip{metrics.clip.x,metrics.clip.y,metrics.clip.width,metrics.clip.height};
    for(const auto &grid:layoutProfileCarriedGrids(profile,content,state.chestScroll,metrics))
        append(grid.container,grid.bounds.x,grid.bounds.y,grid.cellSize,{9,32},grid.label,clip);
    return result;
}

std::optional<ProfileAssetHit> profileAssetHitAt(
    const ProfileState &profile, MousePosition position, bool includeStash,
    std::optional<AssetInstanceId> externalContainerId,
    const ProfileInventoryPresentation *presentation, const UiFieldCanvas *canvas,
    const GameSession *raidSearch)
{
        for (const EquipmentSlotKind slot : kWeaponEquipmentSlots)
        {
            const auto weapon = equippedAsset(profile, slot);
            if (!weapon.has_value())
            {
                continue;
            }
            if (const auto magazine = installedMagazine(profile, *weapon);
                magazine.has_value() &&
                contains(installedMagazineRect(slot, canvas), position))
            {
                return ProfileAssetHit{profile.assets.find(*magazine),
                                       installedMagazineRect(slot, canvas),
                                       kBasePocketCellSize, GridPosition{},
                                       GridPosition{}};
            }
        }
        for (EquipmentSlotKind slot : kProfileEquipmentSlots)
        {
            const SDL_FRect bounds = equipmentSlotRect(slot, canvas);
            if (contains(bounds, position))
            {
                if (const auto id = equippedAsset(profile, slot))
                {
                    return ProfileAssetHit{profile.assets.find(*id), bounds,
                                           kBasePocketCellSize,
                                           GridPosition{}, GridPosition{}};
                }
                return std::nullopt;
            }
        }

    for (const ProfileGridView &view : profileGridViews(
             profile, includeStash, externalContainerId, presentation, canvas))
    {
        if (view.clip && !contains(*view.clip, position))
            continue;
        InventoryGridSize size{};
        try
        {
            size = profileContainerSize(
                profile, publishedContentRegistry(), view.container);
        }
        catch (...)
        {
            continue;
        }
        const SDL_FRect bounds{
            view.x, view.y,
            static_cast<float>(size.width) * view.cellSize,
            static_cast<float>(size.height) * view.cellSize};
        if (!contains(bounds, position))
        {
            continue;
        }
        const GridPosition cell{
            static_cast<int>((position.x - view.x) / view.cellSize),
            static_cast<int>((position.y - view.y) / view.cellSize)};
        const auto id = profileAssetAtCell(
            profile, publishedContentRegistry(), view.container, cell);
        const auto *asset = id ? profile.assets.find(*id) :
            view.container.kind == ProfileContainerKind::AssetCompartment &&
            view.container.compartmentIndex == 0
                ? raidPursuitCorpseWeapon(profile, view.container.ownerAssetId) : nullptr;
        if (!asset || (raidSearch && view.rightPanel && !raidSearch->raidSearchKnown(asset->instanceId)))
            return std::nullopt;
        const auto *stored = std::get_if<StoredAssetLocation>(&asset->location);
        const GridPosition origin = stored ? stored->origin : GridPosition{};
        const InventoryFootprint footprint = inventoryFootprint(
            publishedContentRegistry().item(asset->definitionId),
            asset->orientation);
        if (cell.x < origin.x || cell.y < origin.y ||
            cell.x >= origin.x + footprint.width || cell.y >= origin.y + footprint.height)
            return std::nullopt;
        return ProfileAssetHit{
            asset,
            SDL_FRect{
                view.x + static_cast<float>(origin.x) * view.cellSize,
                view.y + static_cast<float>(origin.y) * view.cellSize,
                static_cast<float>(footprint.width) * view.cellSize,
                static_cast<float>(footprint.height) * view.cellSize},
            view.cellSize,
            origin,
            cell};
    }
    return std::nullopt;
}

std::optional<ProfileDropTarget> profileDropTargetAt(
    const ProfileState &profile, MousePosition position, bool includeStash,
    bool allowBaseGround, GridPosition grabOffset,
    std::optional<AssetInstanceId> draggedAssetId,
    std::optional<AssetInstanceId> externalContainerId,
    const ProfileInventoryPresentation *presentation, const UiFieldCanvas *canvas,
    const GameSession *raidSearch, std::optional<InventoryFootprint> dragShape)
{
    // Legacy migration storage is a source only, including special item
    // actions such as loading a magazine displayed in that area.
    for (const auto &view : profileGridViews(
             profile, includeStash, externalContainerId, presentation, canvas))
        if (view.container.kind == ProfileContainerKind::LegacyOverflow &&
            view.clip && contains(*view.clip, position))
            return std::nullopt;
    const AssetRecord *dragged = draggedAssetId.has_value()
        ? profile.assets.find(*draggedAssetId)
        : nullptr;
    const ItemDefinition *draggedDefinition = dragged != nullptr
        ? &publishedContentRegistry().item(dragged->definitionId)
        : nullptr;
    const ItemCategory draggedCategory = draggedDefinition != nullptr
        ? draggedDefinition->category
        : ItemCategory::Loot;
    if (draggedDefinition && draggedDefinition->weaponComponent)
    {
        // Equipment remains visible alongside an opened container.
        for (const auto slot : kWeaponEquipmentSlots) {
            if (!contains(equipmentSlotRect(slot, canvas), position)) continue;
            if (const auto gun = equippedAsset(profile, slot))
                return WeaponComponentDropTarget{*gun};
        }
        if (const auto hit = profileAssetHitAt(profile, position, includeStash,
                                              externalContainerId, presentation, canvas, raidSearch);
            hit && publishedContentRegistry().item(hit->asset->definitionId).weaponUse)
            return WeaponComponentDropTarget{hit->asset->instanceId};
    }
    if (allowBaseGround && contains(profileBaseGroundDropRect(canvas), position))
    {
        return BaseGroundTarget{};
    }
    if (!externalContainerId.has_value())
    {
            for (const EquipmentSlotKind slot : kWeaponEquipmentSlots)
            {
                if (!contains(equipmentSlotRect(slot, canvas), position))
                {
                    continue;
                }
                if (const auto weapon = equippedAsset(profile, slot))
                {
                    if (draggedCategory == ItemCategory::Magazine)
                    {
                        return WeaponInstallTarget{*weapon};
                    }
                    if (draggedDefinition != nullptr &&
                        draggedDefinition->weaponMaintenance.has_value())
                    {
                        return WeaponMaintenanceTarget{*weapon};
                    }
                }
            }
        if (const auto hit =
                profileAssetHitAt(profile, position, includeStash,
                                  externalContainerId, presentation, canvas, raidSearch);
            dragged != nullptr && hit.has_value())
        {
            const auto &targetDefinition = publishedContentRegistry().item(hit->asset->definitionId);
            const ItemCategory category = targetDefinition.category;
            if (draggedCategory == ItemCategory::Ammunition &&
                (category == ItemCategory::Magazine ||
                 (targetDefinition.weaponUse && targetDefinition.weaponUse->fixedCapacity)))
            {
                return MagazineLoadTarget{hit->asset->instanceId};
            }
            if (draggedCategory == ItemCategory::Magazine &&
                category == ItemCategory::Weapon)
            {
                return WeaponInstallTarget{hit->asset->instanceId};
            }
            if (draggedDefinition != nullptr &&
                draggedDefinition->weaponMaintenance.has_value() &&
                category == ItemCategory::Weapon)
            {
                return WeaponMaintenanceTarget{hit->asset->instanceId};
            }
            if (draggedDefinition != nullptr &&
                draggedDefinition->armorMaintenance.has_value() &&
                category == ItemCategory::ProtectiveGear)
            {
                return ArmorMaintenanceTarget{hit->asset->instanceId};
            }
        }
    }
        for (EquipmentSlotKind slot : kProfileEquipmentSlots)
        {
            if (contains(equipmentSlotRect(slot, canvas), position))
            {
                return EquipmentSlotTarget{slot};
            }
        }

    for (const ProfileGridView &view : profileGridViews(
             profile, includeStash, externalContainerId, presentation, canvas))
    {
        if (view.clip && !contains(*view.clip, position))
            continue;
        InventoryGridSize size{};
        try
        {
            size = profileContainerSize(
                profile, publishedContentRegistry(), view.container);
        }
        catch (...)
        {
            continue;
        }
        InventoryGridLayout layout(view.x, view.y, view.cellSize, size);
        if (const auto cell = layout.screenToGrid(position))
        {
            // An unknown item is occupied space, never a mount, swap or merge target.
            if (raidSearch && view.rightPanel) {
                const auto occupant = profileAssetAtCell(profile, publishedContentRegistry(), view.container, *cell);
                if (occupant && !raidSearch->raidSearchKnown(*occupant)) return std::nullopt;
            }
            const GridPosition origin{cell->x-grabOffset.x,cell->y-grabOffset.y};
            if (view.rightPanel && view.viewport && draggedDefinition) {
                const auto &v=*view.viewport;
                const auto shape=dragShape.value_or(inventoryFootprint(*draggedDefinition,dragged->orientation));
                if (origin.x<v.origin.x || origin.y<v.origin.y ||
                    origin.x+shape.width>std::min(v.size.width,v.origin.x+v.window.width) ||
                    origin.y+shape.height>std::min(v.size.height,v.origin.y+v.window.height))
                    return std::nullopt;
            }
            return StoredCellTarget{StoredAssetLocation{view.container,origin}};
        }
    }
    return std::nullopt;
}

SDL_FRect profileBaseGroundDropRect(const UiFieldCanvas *canvas) noexcept
{ return canvas ? canvas->bounds("ground-drop") : SDL_FRect{32,642,232,26}; }

SDL_FRect profileGroundContainerPickupRect() noexcept
{ return {1148,64,108,26}; }

double orientationAngle(
    ItemOrientation orientation) noexcept
{
    switch (orientation)
    {
    case ItemOrientation::Degrees0:
        return 0.0;
    case ItemOrientation::Degrees90:
        return 90.0;
    case ItemOrientation::Degrees180:
        return 180.0;
    case ItemOrientation::Degrees270:
        return 270.0;
    }

    return 0.0;
}

void renderOrientedTexture(
    SDL_Renderer *renderer,
    SDL_Texture *texture,
    const SDL_FRect &orientedBounds,
    float baseWidth,
    float baseHeight,
    ItemOrientation orientation)
{
    if (orientation == ItemOrientation::Degrees0)
    {
        static_cast<void>(
            SDL_RenderTexture(
                renderer,
                texture,
                nullptr,
                &orientedBounds));
        return;
    }

    const float centerX =
        orientedBounds.x + orientedBounds.w / 2.0F;
    const float centerY =
        orientedBounds.y + orientedBounds.h / 2.0F;
    const SDL_FRect unrotatedDestination{
        centerX - baseWidth / 2.0F,
        centerY - baseHeight / 2.0F,
        baseWidth,
        baseHeight};

    static_cast<void>(
        SDL_RenderTextureRotated(
            renderer,
            texture,
            nullptr,
            &unrotatedDestination,
            orientationAngle(orientation),
            nullptr,
            SDL_FLIP_NONE));
}

void renderItemQuantityBadge(
    SDL_Renderer *renderer,
    const SDL_FRect &itemBounds,
    std::uint32_t quantity,
    bool showSingle)
{
    if (quantity == 0 ||
        (quantity == 1 && !showSingle))
    {
        return;
    }

    const std::string text =
        std::to_string(quantity);
    const float textWidth =
        static_cast<float>(text.size()) * 8.0F;
    const float badgeWidth =
        std::max(18.0F, textWidth + 6.0F);
    const SDL_FRect badge{
        itemBounds.x + itemBounds.w - badgeWidth - 3.0F,
        itemBounds.y + itemBounds.h - 15.0F,
        badgeWidth,
        13.0F};

    SDL_SetRenderDrawBlendMode(
        renderer,
        SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer, 8, 10, 12, 220);
    SDL_RenderFillRect(renderer, &badge);
    SDL_SetRenderDrawColor(renderer, 235, 238, 240, 255);
    SDL_RenderRect(renderer, &badge);
    SDL_RenderDebugText(
        renderer,
        badge.x + 3.0F,
        badge.y + 3.0F,
        text.c_str());
}

std::optional<WeaponComponentCommand> dragMountCommand(const ProfileState &profile,
                                                       AssetInstanceId gun, AssetInstanceId part, bool carriedOnly)
{
    const auto *weapon = profile.assets.find(gun);
    const auto *component = profile.assets.find(part);
    if (!weapon || !component) return std::nullopt;
    const auto &definition = publishedContentRegistry().item(component->definitionId);
    const auto slot = weaponComponentSlotFor(definition, weapon->definitionId);
    if (!slot) return std::nullopt;
    return WeaponComponentCommand{gun, *slot, part, carriedOnly};
}

bool sameItemContextView(const ProfileInventoryPresentation &a,
                         const ProfileInventoryPresentation &b) {
    return a.tab == b.tab && a.returns == b.returns &&
        a.legacyOverflow == b.legacyOverflow &&
        a.externalCompartment == b.externalCompartment &&
        a.chestScroll == b.chestScroll && a.positions.size() == b.positions.size() &&
        std::equal(a.positions.begin(), a.positions.end(), b.positions.begin(),
            [](const auto &x, const auto &y) {
                return x.container == y.container && x.origin == y.origin;
            });
}
} // namespace raidline::view
