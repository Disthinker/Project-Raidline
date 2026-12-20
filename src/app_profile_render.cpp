#include "app.h"
#include "equipment_access.h"
#include "ui_field_item_info.h"
#include "home_town_supply.h"
#include "ui_raid_search.h"
#include "ui_town_survival.h"
#include "app_view_support.h"
#include "app_inventory_layout.h"
#include "ui_field_canvas.h"
#include "ui_pixel_font.h"
#include "authored_player_sprite.h"
#include "base_wish_expedition.h"
#include "first_raid_guidance.h"
#include "content_registry.h"
#include "developer_runtime_panel.h"
#include "developer_range_panel.h"
#include "base_facility_management.h"
#include "loadout_progression.h"
#include "profile_container_presentation.h"
#include "raid_camera.h"
#include "raid_tactical_map_presentation.h"
#include <fmt/core.h>
#include <algorithm>
#include <optional>
#include <utility>
#include <type_traits>
#include <variant>
#include <string>

using namespace raidline::view;

namespace {
const char *equipmentSlotLabel(EquipmentSlotKind slot) noexcept
{
    switch (slot)
    {
    case EquipmentSlotKind::PrimaryWeapon:
        return "1 LONG GUN";
    case EquipmentSlotKind::SecondaryWeapon:
        return "2 LONG GUN";
    case EquipmentSlotKind::Sidearm:
        return "3 SIDEARM";
    case EquipmentSlotKind::Helmet:
        return "HELMET";
    case EquipmentSlotKind::BodyArmor:
        return "BODY ARMOR";
    case EquipmentSlotKind::ChestRig:
        return "CHEST RIG";
    case EquipmentSlotKind::Backpack:
        return "BACKPACK";
    case EquipmentSlotKind::QuickMelee:
        return "V QUICK MELEE";
    }
    return "UNKNOWN";
}

std::optional<EquipmentSlotKind> equippedWeaponSlot(
    const ProfileState &profile,
    AssetInstanceId weaponAssetId) noexcept
{
    for (const EquipmentSlotKind slot : kWeaponEquipmentSlots)
    {
        if (equippedAsset(profile, slot) == weaponAssetId)
        {
            return slot;
        }
    }
    return std::nullopt;
}

std::optional<SDL_FRect> profileAssetBounds(
    const ProfileState &profile, const AssetRecord &asset,
    const std::vector<ProfileGridView> &views,const UiFieldCanvas *canvas)
{
    if (const auto *stored = std::get_if<StoredAssetLocation>(&asset.location))
    {
        for (const ProfileGridView &view : views)
        {
            if (view.container != stored->container)
            {
                continue;
            }
            const InventoryFootprint footprint = inventoryFootprint(
                publishedContentRegistry().item(asset.definitionId),
                asset.orientation);
            return SDL_FRect{
                view.x + static_cast<float>(stored->origin.x) * view.cellSize,
                view.y + static_cast<float>(stored->origin.y) * view.cellSize,
                static_cast<float>(footprint.width) * view.cellSize,
                static_cast<float>(footprint.height) * view.cellSize};
        }
    }
    if (const auto *equipped = std::get_if<EquippedAssetLocation>(&asset.location))
    {
        return equipmentSlotRect(equipped->slot, canvas);
    }
    if (std::holds_alternative<InstalledMagazineLocation>(asset.location))
    {
        const auto &installed = std::get<InstalledMagazineLocation>(
            asset.location);
        if (const auto slot = equippedWeaponSlot(
                profile, installed.weaponAssetId))
        {
            return installedMagazineRect(*slot, canvas);
        }
    }
    return std::nullopt;
}

enum class ProfileDropFeedbackKind
{
    Invalid,
    Ordinary,
    Special
};

struct ProfileDropFeedback
{
    ProfileDropFeedbackKind kind{ProfileDropFeedbackKind::Invalid};
    const char *label{"BLOCKED"};
};
} // namespace

const Texture *App::inventoryIconFor(const ItemDefinitionId &id) const
{
    if (const auto icon = catalogWeaponIcons_.find(id); icon != catalogWeaponIcons_.end())
        return &icon->second;
    // Retired paths apply only to legacy fallback, not an approved ID-specific replacement.
    const auto &definition = publishedContentRegistry().item(id);
    if (ui_field_item_info::retiredInventoryArt(definition)) return nullptr;
    if (const auto legacy = legacyItemId(id))
        return &inventoryItemTextures_[static_cast<std::size_t>(*legacy)];
    return nullptr;
}

void App::renderProfileAsset(const AssetRecord &asset, const SDL_FRect &bounds,
                             float cellSize, Uint8 alpha,
                             bool showWeaponCondition, bool fitImage, bool showQuantity)
{
    const ItemDefinition &definition =
        publishedContentRegistry().item(asset.definitionId);
    const auto* assembled = definition.weaponUse ?
        gunsmithArt_.sprite(renderer_, gameSession_.profileForInventoryPresentation(), publishedContentRegistry(), asset.instanceId) : nullptr;
    const Texture *texture = assembled ? &assembled->texture : inventoryIconFor(asset.definitionId);

    if (!texture && (definition.smokeUse || definition.fireZoneUse || definition.alarmUse))
    {
        renderAreaThrowableIcon(definition,bounds,alpha);
    }
    else if (texture != nullptr && texture->valid())
    {
        SDL_SetTextureAlphaMod(texture->get(), alpha);
        if (assembled && assembled->premultiplied) SDL_SetTextureColorMod(texture->get(), alpha, alpha, alpha);
        const bool onGrid=ui_field_item_info::drawGridIcon(renderer_,texture->get(),definition,bounds,
                                                          static_cast<int>(asset.orientation));
        if (!onGrid && (assembled || fitImage))
        {
            const auto source = assembled ? assembled->content : texture->contentBounds();
            const auto fit = fitInventoryTexture(
                source.w, source.h, {bounds.x, bounds.y, bounds.w, bounds.h},
                asset.orientation, 1.0F);
            const SDL_FRect destination{fit.x, fit.y, fit.width, fit.height};
            SDL_RenderTextureRotated(
                renderer_, texture->get(), &source, &destination,
                orientationAngle(asset.orientation), nullptr, SDL_FLIP_NONE);
        }
        else if (!onGrid)
            renderOrientedTexture(renderer_, texture->get(), bounds,
                                  definition.inventoryWidthCells * cellSize,
                                  definition.inventoryHeightCells * cellSize,
                                  asset.orientation);
        SDL_SetTextureAlphaMod(texture->get(), 255);
        if (assembled && assembled->premultiplied) SDL_SetTextureColorMod(texture->get(), 255, 255, 255);
    }
    else if (merchantReady_)
    {
        merchant_.drawFallback(definition,asset.orientation,bounds);
    }
    else
    {
        SDL_SetRenderDrawColor(renderer_,37,47,48,static_cast<Uint8>(alpha*0.6F));
        SDL_RenderFillRect(renderer_, &bounds);
    }

    SDL_SetRenderDrawColor(renderer_, 214, 220, 214, alpha);
    SDL_RenderRect(renderer_, &bounds);
    if(showQuantity)renderItemQuantityBadge(renderer_, bounds, asset.quantity);
    if(showWeaponCondition && asset.currentMaximumDurability>0) {
        const float ratio=std::clamp(static_cast<float>(asset.currentDurability)/asset.currentMaximumDurability,0.0F,1.0F);
        SDL_FRect bar{bounds.x+3,bounds.y+bounds.h-4,(bounds.w-6)*ratio,2};
        SDL_SetRenderDrawColor(renderer_,ratio<.25F?196:112,ratio<.25F?103:170,128,alpha);
        SDL_RenderFillRect(renderer_,&bar);
    }
}

void App::renderProfileGrid(
    ProfileContainerId container,
    float x,
    float y,
    float cellSize,
    const char *label)
{
    const ProfileState &profile = gameSession_.profileForInventoryPresentation();
    InventoryGridSize size{};
    try
    {
        size = profileContainerSize(
            profile,
            publishedContentRegistry(),
            container);
    }
    catch (...)
    {
        return;
    }
    const SDL_FRect grid{
        x,
        y,
        static_cast<float>(size.width) * cellSize,
        static_cast<float>(size.height) * cellSize};
    const bool pendingReturns =
        container == ProfileContainerId::baseIntake() ||
        container == ProfileContainerId::legacyOverflow();
    SDL_SetRenderDrawColor(
        renderer_,
        pendingReturns ? 34 : 20,
        pendingReturns ? 31 : 27,
        pendingReturns ? 20 : 30,
        255);
    SDL_RenderFillRect(renderer_, &grid);
    SDL_SetRenderDrawColor(
        renderer_,
        pendingReturns ? 102 : 48,
        pendingReturns ? 88 : 65,
        pendingReturns ? 50 : 68,
        255);
    for (int column = 0; column <= size.width; ++column)
    {
        SDL_RenderLine(
            renderer_,
            x + static_cast<float>(column) * cellSize,
            y,
            x + static_cast<float>(column) * cellSize,
            y + grid.h);
    }
    for (int row = 0; row <= size.height; ++row)
    {
        SDL_RenderLine(
            renderer_,
            x,
            y + static_cast<float>(row) * cellSize,
            x + grid.w,
            y + static_cast<float>(row) * cellSize);
    }
    SDL_SetRenderDrawColor(renderer_, 230, 230, 210, 255);
    uiTextRenderer_.render(renderer_, x, y - 20.0F, label);

    const bool searching = openedRaidSceneContainerId_ &&
        container.kind == ProfileContainerKind::AssetCompartment &&
        container.ownerAssetId == *openedRaidSceneContainerId_;
    SDL_FRect clip = grid;
    const bool clipped = SDL_RenderClipEnabled(renderer_);
    if (clipped) {
        SDL_Rect c{};
        SDL_GetRenderClipRect(renderer_, &c);
        clip = {static_cast<float>(c.x), static_cast<float>(c.y),
                static_cast<float>(c.w), static_cast<float>(c.h)};
    }
    const auto drawItem = [&](const AssetRecord &asset, SDL_FRect full) {
        if (searching && !gameSession_.raidSearchKnown(asset.instanceId)) {
            ui_raid_search::drawUnknown(renderer_, full, clip, asset.instanceId == gameSession_.raidSearchCurrent(),
                                        gameSession_.raidSearchElapsed(), fieldKitReducedMotion_);
            return false;
        }
        renderProfileAsset(asset, full, cellSize);
        return true;
    };
    for (const AssetRecord *asset : assetsInContainer(profile, container))
    {
        const auto &stored = std::get<StoredAssetLocation>(asset->location);
        const InventoryFootprint footprint = inventoryFootprint(
            publishedContentRegistry().item(asset->definitionId),
            asset->orientation);
        const SDL_FRect full{
            x + stored.origin.x * cellSize, y + stored.origin.y * cellSize,
            footprint.width * cellSize, footprint.height * cellSize};
        if (!drawItem(*asset, full)) continue;
        if (container.kind != ProfileContainerKind::Stash && clipped)
        {
            SDL_FRect visible{};
            if (SDL_GetRectIntersectionFloat(&full, &clip, &visible) &&
                (visible.w < full.w || visible.h < full.h))
            {
                SDL_SetRenderDrawColor(renderer_, 26, 58, 68, 240);
                const SDL_FRect marker{visible.x + 2, visible.y + 2,
                                       std::min(60.0F, visible.w - 4), 20};
                SDL_RenderFillRect(renderer_, &marker);
                SDL_SetRenderDrawColor(renderer_, 235, 223, 170, 255);
                uiTextRenderer_.renderBox(renderer_, marker, "CONT.",
                                          {14, UiTextAlign::Center, 1});
            }
        }
    }
    if (container.kind == ProfileContainerKind::AssetCompartment && container.compartmentIndex == 0)
        if (const auto *weapon = raidPursuitCorpseWeapon(profile, container.ownerAssetId))
        {
            const auto footprint = inventoryFootprint(
                publishedContentRegistry().item(weapon->definitionId), weapon->orientation);
            drawItem(*weapon, {x, y, footprint.width * cellSize, footprint.height * cellSize});
        }
    if(container.kind==ProfileContainerKind::Stash) {
        constexpr int rowsPerPage=8;
        for(int row=0;row<size.height;row+=rowsPerPage)
            uiFinalInventoryFrame(renderer_,{x,y+row*cellSize,grid.w,std::min(rowsPerPage,size.height-row)*cellSize},pendingReturns);
    } else uiFinalInventoryFrame(renderer_,grid,pendingReturns);

}

void App::renderTownSupplyCell(const TownSupplyCell &cell)
{
    // Indices mirror kTownSupplyKeys. Entry 6 is the stockroom door, never loot.
    constexpr std::array<std::string_view,kTownPoliceGun+1> zh{
        "左侧货架","右侧货架","冷柜","收银台","纸箱","仓储架",{},
        "厨房柜","床头柜","五金架","衣架","员工柜","文件柜","枪柜"};
    constexpr std::array<std::string_view,kTownPoliceGun+1> en{
        "Left shelf","Right shelf","Cooler","Counter","Carton","Stock shelf",{},
        "Kitchen cabinet","Nightstand","Hardware rack","Clothes rack","Staff locker","Filing cabinet","Gun safe"};
    if (cell.index<0 || static_cast<std::size_t>(cell.index)>=zh.size() || zh[cell.index].empty())
        return;
    // Only townSupplyCell() resolves an in-range, opened and identified target.
    // A stale projection must not disclose an item or preserve an old drop zone.
    const auto live=townSupplyCell();
    const auto &supply=gameSession_.profile().homeFounding.town.supply;
    const int next=townSupplyNextUnknown(supply,cell.index);
    const bool searching=browsingTown_==cell.index && cell.index==gameFlow_.townSupplyTarget() &&
        supply.opened[cell.index] && next>=0;
    if (cell.item || !searching) {
        if (!live || live->index!=cell.index || live->item!=cell.item || live->stocked!=cell.stocked) return;
    }
    const bool chinese=uiTextRenderer_.language()==UiLanguage::SimplifiedChinese;
    const auto b=townSupplyGrid(cell.index);
    const auto title=(chinese?zh:en)[cell.index];
    const float width=std::max(b.w,std::ceil(uiTextRenderer_.measure(title,18))+2.f);
    const bool record=cell.index==kTownPoliceNote && supply.known[cell.index];
    const SDL_FRect paper{b.x-16,b.y-53,width+32,b.h+69+(record?112.f:0.f)};
    SDL_SetRenderDrawColor(renderer_,43,39,35,250);
    SDL_RenderFillRect(renderer_,&paper);
    SDL_SetRenderDrawColor(renderer_,119,102,80,255);
    SDL_RenderRect(renderer_,&paper);
    SDL_RenderLine(renderer_,b.x,b.y-11,paper.x+paper.w-16,b.y-11);
    SDL_SetRenderDrawColor(renderer_,235,222,196,255);
    uiTextRenderer_.renderBox(renderer_,{b.x,b.y-45,width,30},title,{18,UiTextAlign::Left,1});
    if (cell.index>=kTownPoliceNote) {
        const bool empty=next<0 && supply.empty(cell.index);
        std::string state=searching ? (chinese?"搜索中":"Searching") :
            empty ? (chinese?"空":"Empty") : (chinese?"点击取出":"Click to take");
        if (windowHasInputFocus_ && uiPointerInside_ && !profileInventoryInteraction_.pointerGestureActive() &&
            !profileContextMenu_ && !profileDetailsAsset_ && contains(b,profilePresentationPointer_)) {
            const auto hover=townSupplyCell(profilePresentationPointer_);
            if (hover && hover->item) {
                if (hover->item->magazineCapacity) {
                    state=chinese?"9mm 手枪弹匣":"9mm magazine";
                    state+="   0 / "+std::to_string(hover->item->magazineCapacity);
                } else if (cell.index==kTownPoliceNote) {
                    state=chinese?"值班交接记录":"Duty handover";
                } else {
                    state=localizeUiText(uiTextRenderer_.language(),hover->item->displayName);
                    if (hover->quantity>1) state+="   × "+std::to_string(hover->quantity);
                }
            }
        }
        uiTextRenderer_.renderBox(renderer_,{b.x,b.y-45,width,30},state,{14,UiTextAlign::Right,1});
    }
    if (record) ui_town_survival::drawDutyMemo(renderer_,uiTextRenderer_,{b.x,b.y+b.h+8,b.w,104});
    SDL_SetRenderDrawColor(renderer_,54,52,48,255);
    SDL_RenderFillRect(renderer_,&b);
    SDL_SetRenderDrawColor(renderer_,93,87,77,255);
    SDL_RenderRect(renderer_,&b);
    const auto shape=townSupplySize(cell.index);
    const float unit=b.w/shape.width;
    for(int x=1;x<shape.width;++x)
        SDL_RenderLine(renderer_,b.x+x*unit,b.y,b.x+x*unit,b.y+b.h);
    for(int y=1;y<shape.height;++y)
        SDL_RenderLine(renderer_,b.x,b.y+y*unit,b.x+b.w,b.y+y*unit);
    if (searching) {
        // Queue entries show only their covered cells, never captions, art or amounts.
        const int last=cell.index==kTownPoliceGun ? kTownPoliceAmmo : cell.index;
        for (int i=next;i<=last;++i) {
            if (supply.known[i]) continue;
            const auto at=townSupplyOrigin(i);
            const auto &def=publishedContentRegistry().item(ItemDefinitionId{std::string{townSupplyItemId(i)}});
            const auto size=inventoryFootprint(def,ItemOrientation::Degrees0);
            const SDL_FRect slot{b.x+at.x*unit,b.y+at.y*unit,size.width*unit,size.height*unit};
            ui_raid_search::drawUnknown(renderer_,slot,b,i==next,gameFlow_.townSupplyElapsed(),fieldKitReducedMotion_);
        }
    }
    for(const auto &p:townSupplyStacks(supply,cell.index)){
        AssetRecord display{};
        display.definitionId=ItemDefinitionId{p.item};
        display.quantity=p.quantity;
        const auto size=inventoryFootprint(publishedContentRegistry().item(display.definitionId),ItemOrientation::Degrees0);
        renderFieldKitItem(display,{b.x+p.x*unit,b.y+p.y*unit,unit*size.width,unit*size.height},true,true);
    }
}

bool App::renderTownSupplyDrag(const ProfileState &profile,const ProfileDragSource &source,
                               const InventoryDragVisual &drag)
{
    const bool taking=!source.instanceId;
    if (!townSupplyPress_) return taking;
    const auto &start=*townSupplyPress_;
    if (!taking && !contains(townSupplyGrid(start.index),drag.pointerPosition)) return false;
    const auto cell=townSupplyCell(drag.pointerPosition);
    if (!cell || cell->index!=start.index || start.revision!=profile.revision) return true;
    const auto *asset=profile.assets.find(source.instanceId);
    if(taking?!start.item:!asset) return true;
    const auto &def=taking?*start.item:publishedContentRegistry().item(asset->definitionId);
    bool allowed=false;
    auto targetBounds=cell->bounds;
    AssetRecord display{};
    display.definitionId=def.definitionId;
    if (taking) {
        display.quantity=start.quantity;
        const auto target=profileInventoryInteraction_.hoveredTarget();
        const auto *stored=target ? std::get_if<StoredCellTarget>(&*target) : nullptr;
        if (!stored) {
            const float unit=carriedMetrics(activeProfileCanvas()).bagCell;
            const SDL_FRect ghost{drag.pointerPosition.x-drag.grabOffsetInCells.x*unit,
                                  drag.pointerPosition.y-drag.grabOffsetInCells.y*unit,
                                  drag.footprint.width*unit,drag.footprint.height*unit};
            SDL_SetRenderDrawColor(renderer_,45,39,32,190);
            SDL_RenderFillRect(renderer_,&ghost);
            renderFieldKitItem(display,ghost,false,false);
            return true;
        }
        const auto &at=stored->location;
        const auto &content=publishedContentRegistry();
        const auto id=profileAssetAtCell(profile,content,at.container,at.origin);
        const auto *stack=id ? profile.assets.find(*id) : nullptr;
        allowed=stack ? stack->definitionId==def.definitionId && !stack->reliefBatchId &&
                            start.quantity<=def.maxStackSize && stack->quantity<=def.maxStackSize-start.quantity :
            profilePlacementFits(profile,content,at.container,at.origin,def,ItemOrientation::Degrees0);
        for (const auto &grid : fieldKitProjection_.grids) {
            if (!grid.carried || grid.container!=at.container) continue;
            const auto b=grid.viewport.bounds(at.origin,drag.footprint);
            const SDL_FRect bounds{b.x,b.y,b.width,b.height};
            if (!SDL_GetRectIntersectionFloat(&bounds,&grid.clip,&targetBounds)) return true;
            break;
        }
    } else {
        const float unit=townSupplyGrid(cell->index).w/townSupplySize(cell->index).width;
        targetBounds.w=def.inventoryWidthCells*unit;
        targetBounds.h=def.inventoryHeightCells*unit;
        allowed=townCanDeposit(profile.homeFounding.town.supply,cell->index,cell->origin,*asset,publishedContentRegistry()) &&
            assetIsCarried(profile,source.instanceId) && profileDragSourceMatches(profile,source);
    }
    if (allowed && !profileUiBusy()) SDL_SetRenderDrawColor(renderer_,157,207,181,255);
    else SDL_SetRenderDrawColor(renderer_,255,151,134,255);
    SDL_RenderRect(renderer_,&targetBounds);
    if (allowed && !profileUiBusy()) renderFieldKitItem(display,targetBounds,false,false);
    return true;
}

void App::renderProfileDragFeedback(
    bool includeStash,
    bool inRaid,
    std::optional<AssetInstanceId> externalContainerId)
{
    const auto source = profileInventoryInteraction_.source();
    const auto visual = profileInventoryInteraction_.activeDragVisual();
    if (!source.has_value() || !visual.has_value())
    {
        return;
    }
    const ProfileState &profile = gameSession_.profileForInventoryPresentation();
    if (!inRaid && renderTownSupplyDrag(profile,*source,*visual)) return;
    const AssetRecord *asset = profile.assets.find(source->instanceId);
    if (asset == nullptr || (inRaid && !gameSession_.raidSearchKnown(source->instanceId)))
    {
        return;
    }

    ProfileDropFeedback feedback;
    const auto target = profileInventoryInteraction_.hoveredTarget();
    const auto *canvas = activeProfileCanvas();
    const bool currentProjection = canvas && fieldKitProjection_.includeStash == includeStash &&
        fieldKitProjection_.inRaid == inRaid && fieldKitProjection_.external == externalContainerId &&
        fieldKitProjection_.source == &profile &&
        fieldKitProjection_.profileId == profile.profileId && fieldKitProjection_.revision == profile.revision;
    const bool cacheable = currentProjection && target &&
        (std::holds_alternative<StoredCellTarget>(*target) || std::holds_alternative<EquipmentSlotTarget>(*target));
    auto &hint = fieldKitProjection_.ordinaryDrop;
    if (cacheable && hint && hint->request.source == *source && hint->request.target == *target) {
        feedback.kind = hint->allowed ? ProfileDropFeedbackKind::Ordinary : ProfileDropFeedbackKind::Invalid;
        feedback.label = hint->label;
    }
    else if (target.has_value())
    {
        const ProfileDropRequest request{*source, *target};
        std::visit(
            [&](const auto &typedTarget)
            {
                using Target = std::decay_t<decltype(typedTarget)>;
                if constexpr (std::is_same_v<Target, StoredCellTarget>)
                {
                    bool allowed{};
                    if (std::holds_alternative<InstalledMagazineLocation>(
                            source->location))
                    {
                        if (!externalContainerId.has_value())
                        {
                            const auto installed =
                                std::get<InstalledMagazineLocation>(
                                    source->location);
                            allowed = queryWeaponAmmo(
                                profile,
                                publishedContentRegistry(),
                                UninstallMagazineCommand{
                                    installed.weaponAssetId,
                                    typedTarget.location,
                                    source->orientation}).canCommit;
                        }
                    }
                    else
                    {
                        const InventoryCommand command = InventoryMoveCommand{
                            source->instanceId,
                            source->quantity,
                            typedTarget.location,
                            source->orientation};
                        allowed = inRaid && externalContainerId
                            ? gameSession_.queryRaidSceneContainerInventory(*externalContainerId, command).canCommit
                            : externalContainerId.has_value()
                            ? gameFlow_.queryBaseGroundContainerInventory(
                                  *externalContainerId,
                                  command).canCommit
                            : queryInventory(
                                  profile,
                                  publishedContentRegistry(),
                                  command).canCommit;
                    }
                    if (inRaid &&
                        typedTarget.location.container.kind == ProfileContainerKind::Stash)
                    {
                        allowed = false;
                    }
                    feedback.kind = allowed
                        ? ProfileDropFeedbackKind::Ordinary
                        : ProfileDropFeedbackKind::Invalid;
                    if (allowed)
                    {
                        const auto occupant = profileAssetAtCell(
                            profile,
                            publishedContentRegistry(),
                            typedTarget.location.container,
                            typedTarget.location.origin);
                        if (!occupant.has_value() || *occupant == source->instanceId)
                        {
                            feedback.label = "MOVE";
                        }
                        else
                        {
                            const AssetRecord *other = profile.assets.find(*occupant);
                            feedback.label = other != nullptr &&
                                    other->definitionId == asset->definitionId
                                ? "MERGE"
                                : "SWAP";
                        }
                    }
                }
                else if constexpr (std::is_same_v<Target, EquipmentSlotTarget>)
                {
                    const InventoryCommand command = InventoryEquipCommand{
                        source->instanceId,
                        typedTarget.slot};
                    const bool allowed = inRaid && externalContainerId
                        ? gameSession_.queryRaidSceneContainerInventory(*externalContainerId, command).canCommit
                        : externalContainerId.has_value()
                        ? gameFlow_.queryBaseGroundContainerInventory(
                              *externalContainerId,
                              command).canCommit
                        : queryInventory(
                              profile,
                              publishedContentRegistry(),
                              command).canCommit;
                    feedback.kind = allowed
                        ? ProfileDropFeedbackKind::Ordinary
                        : ProfileDropFeedbackKind::Invalid;
                    feedback.label = allowed && equippedAsset(profile, typedTarget.slot).has_value()
                        ? "SWAP"
                        : allowed ? "MOVE" : "BLOCKED";
                }
                else if constexpr (std::is_same_v<Target, MagazineLoadTarget>)
                {
                    const bool allowed = queryWeaponAmmo(
                        profile,
                        publishedContentRegistry(),
                        LoadMagazineCommand{
                            typedTarget.magazineAssetId,
                            source->instanceId,
                            source->quantity}).canCommit;
                    feedback.kind = allowed
                        ? ProfileDropFeedbackKind::Special
                        : ProfileDropFeedbackKind::Invalid;
                    feedback.label = allowed ? "LOAD" : "BLOCKED";
                }
                else if constexpr (std::is_same_v<Target, WeaponComponentDropTarget>)
                {
                    const auto command = dragMountCommand(profile, typedTarget.weaponAssetId, source->instanceId, carriedGearOnly(&gameFlow_.baseWorld(), gameSession_.alphaRaidActive()));
                    if (command && (!dragComponentPlan_ || dragComponentPlan_->revision != profile.revision ||
                        dragComponentCommand_ != *command || dragComponentProfile_ != profile.profileId))
                    {
                        dragComponentPlan_ = queryWeaponComponentChange(profile, publishedContentRegistry(), *command);
                        dragComponentCommand_ = *command;
                        dragComponentProfile_ = profile.profileId;
                    }
                    const bool busy = gameSession_.playerActionState().active().has_value();
                    const bool allowed = command && !busy && dragComponentPlan_->canCommit;
                    feedback.kind = allowed ? ProfileDropFeedbackKind::Ordinary : ProfileDropFeedbackKind::Invalid;
                    feedback.label = allowed ? "松开安装" : busy ? "操作进行中" :
                        command ? dragComponentPlan_->message.c_str() : "配件与枪械不兼容";
                }
                else if constexpr (std::is_same_v<Target, WeaponInstallTarget>)
                {
                    const bool allowed = queryWeaponAmmo(
                        profile,
                        publishedContentRegistry(),
                        InstallMagazineAndChamberCommand{
                            typedTarget.weaponAssetId,
                            source->instanceId}).canCommit;
                    feedback.kind = allowed
                        ? ProfileDropFeedbackKind::Special
                        : ProfileDropFeedbackKind::Invalid;
                    feedback.label = allowed ? "INSTALL" : "BLOCKED";
                }
                else if constexpr (
                    std::is_same_v<Target, WeaponMaintenanceTarget>)
                {
                    const WeaponMaintenancePlan plan =
                        queryWeaponMaintenance(
                            profile,
                            publishedContentRegistry(),
                            WeaponMaintenanceCommand{
                                source->instanceId,
                                typedTarget.weaponAssetId,
                                inRaid
                                    ? MaintenanceAccess::CarriedOnly
                                    : MaintenanceAccess::AnyOwned,
                                inRaid
                                    ? MaintenanceLocation::Raid
                                    : MaintenanceLocation::Base});
                    feedback.kind = plan.canCommit
                        ? ProfileDropFeedbackKind::Special
                        : ProfileDropFeedbackKind::Invalid;
                    feedback.label = plan.canCommit ? "REPAIR" : "BLOCKED";
                }
                else if constexpr (
                    std::is_same_v<Target, ArmorMaintenanceTarget>)
                {
                    const ArmorMaintenancePlan plan = queryArmorMaintenance(
                        profile,
                        publishedContentRegistry(),
                        ArmorMaintenanceCommand{
                            source->instanceId,
                            typedTarget.armorAssetId,
                            inRaid
                                ? MaintenanceAccess::CarriedOnly
                                : MaintenanceAccess::AnyOwned,
                            inRaid
                                ? MaintenanceLocation::Raid
                                : MaintenanceLocation::Base});
                    feedback.kind = plan.canCommit
                        ? ProfileDropFeedbackKind::Special
                        : ProfileDropFeedbackKind::Invalid;
                    feedback.label = plan.canCommit ? "REPAIR" : "BLOCKED";
                }
                else
                {
                    const BaseGroundPlan plan = inRaid
                        ? BaseGroundPlan{
                              false,
                              DomainErrorCode::IllegalDestination,
                              "Base ground is unavailable in Raid",
                              profile.revision,
                              0}
                        : gameFlow_.queryBaseGroundDrop(
                              source->instanceId,
                              source->quantity,
                              visual->orientation);
                    feedback.kind = plan.canCommit
                        ? ProfileDropFeedbackKind::Special
                        : ProfileDropFeedbackKind::Invalid;
                    feedback.label = plan.canCommit ? "DROP" : "BLOCKED";
                }
            },
            *target);
        if (cacheable) hint = FieldKitProjection::DropHint{request,feedback.kind == ProfileDropFeedbackKind::Ordinary,feedback.label};
    }

    if (inRaid && raidSceneContainerRoot(profile, source->instanceId) && target &&
        !std::holds_alternative<StoredCellTarget>(*target) && !std::holds_alternative<EquipmentSlotTarget>(*target))
    {
        feedback.kind = ProfileDropFeedbackKind::Invalid;
        feedback.label = "MOVE ITEM TO CARRIED INVENTORY FIRST";
    }
    SDL_Color color{212, 72, 72, 255};
    if (feedback.kind == ProfileDropFeedbackKind::Ordinary)
    {
        color = SDL_Color{74, 206, 122, 255};
    }
    else if (feedback.kind == ProfileDropFeedbackKind::Special)
    {
        color = SDL_Color{74, 158, 232, 255};
    }

    std::vector<ProfileGridView> views;
    if (currentProjection && sameItemContextView(fieldKitProjection_.view,profilePresentation_)) {
        views.reserve(fieldKitProjection_.grids.size());
        for (const auto &grid : fieldKitProjection_.grids) {
            const auto &v=grid.viewport;
            views.push_back({grid.container,v.x-v.origin.x*v.cellSize,v.y-v.origin.y*v.cellSize,
                             v.cellSize,{},grid.clip,v,!grid.carried});
        }
    } else {
        views=profileGridViews(profile, includeStash, externalContainerId, &profilePresentation_, canvas);
    }
    if (target.has_value())
    {
        std::optional<SDL_FRect> targetBounds;
        std::visit(
            [&](const auto &typedTarget)
            {
                using Target = std::decay_t<decltype(typedTarget)>;
                if constexpr (std::is_same_v<Target, StoredCellTarget>)
                {
                    for (const ProfileGridView &view : views)
                    {
                        if (view.container == typedTarget.location.container)
                        {
                            targetBounds = SDL_FRect{
                                view.x + typedTarget.location.origin.x * view.cellSize,
                                view.y + typedTarget.location.origin.y * view.cellSize,
                                visual->footprint.width * view.cellSize,
                                visual->footprint.height * view.cellSize};
                            break;
                        }
                    }
                }
                else if constexpr (std::is_same_v<Target, EquipmentSlotTarget>)
                {
                    targetBounds = equipmentSlotRect(typedTarget.slot, canvas);
                }
                else if constexpr (
                    std::is_same_v<Target, BaseGroundTarget>)
                {
                    targetBounds = profileBaseGroundDropRect(canvas);
                }
                else
                {
                    AssetInstanceId id{};
                    if constexpr (std::is_same_v<Target, MagazineLoadTarget>)
                    {
                        id = typedTarget.magazineAssetId;
                    }
                    else if constexpr (std::is_same_v<Target, WeaponInstallTarget> ||
                                       std::is_same_v<Target, WeaponComponentDropTarget>)
                    {
                        id = typedTarget.weaponAssetId;
                    }
                    else if constexpr (
                        std::is_same_v<Target, WeaponMaintenanceTarget>)
                    {
                        id = typedTarget.weaponAssetId;
                    }
                    else
                    {
                        id = typedTarget.armorAssetId;
                    }
                    if (const AssetRecord *targetAsset = profile.assets.find(id))
                    {
                        targetBounds = profileAssetBounds(profile,*targetAsset,views,canvas);
                    }
                }
            },
            *target);
        std::optional<ProfileContainerId> targetGrid;
        if (const auto *cell = std::get_if<StoredCellTarget>(&*target))
            targetGrid = cell->location.container;
        if (const auto *mount = std::get_if<WeaponComponentDropTarget>(&*target))
            if (const auto *gun = profile.assets.find(mount->weaponAssetId))
                if (const auto *stored = std::get_if<StoredAssetLocation>(&gun->location))
                    targetGrid = stored->container;
        if (targetBounds && targetGrid)
            for (const auto &view : views)
                if (view.container == *targetGrid &&
                    view.clip)
                {
                    SDL_FRect visible{};
                    if (SDL_GetRectIntersectionFloat(&*targetBounds,
                                                     &*view.clip, &visible))
                        targetBounds = visible;
                    else
                        targetBounds.reset();
                    break;
                }
        if (targetBounds.has_value())
        {
            if (std::holds_alternative<WeaponComponentDropTarget>(*target))
            {
                SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
                for (int spread = 5; spread > 0; --spread)
                {
                    const float radius = static_cast<float>(spread);
                    const SDL_FRect halo{targetBounds->x-radius, targetBounds->y-radius,
                        targetBounds->w+2*radius, targetBounds->h+2*radius};
                    SDL_SetRenderDrawColor(renderer_, color.r, color.g, color.b,
                        static_cast<Uint8>(150/(spread+1)));
                    SDL_RenderRect(renderer_, &halo);
                }
            }
            SDL_SetRenderDrawColor(renderer_, color.r, color.g, color.b, 110);
            SDL_RenderFillRect(renderer_, &*targetBounds);
            SDL_SetRenderDrawColor(renderer_, color.r, color.g, color.b, 255);
            SDL_RenderRect(renderer_, &*targetBounds);
        }
    }

    AssetRecord ghost = *asset;
    ghost.orientation = visual->orientation;
    if (visual->selectedQuantity.has_value())
    {
        ghost.quantity = *visual->selectedQuantity;
    }
    float ghostCell = kProfileItemCell;
    if (canvas) {
        ghostCell = carriedMetrics(canvas).bagCell;
        for (const auto &view : views) {
            if (view.clip && contains(*view.clip,visual->pointerPosition)) {
                ghostCell = view.cellSize;
                break;
            }
        }
    }
    const SDL_FRect ghostBounds{
        visual->pointerPosition.x - visual->grabOffsetInCells.x * ghostCell,
        visual->pointerPosition.y - visual->grabOffsetInCells.y * ghostCell,
        static_cast<float>(visual->footprint.width) * ghostCell,
        static_cast<float>(visual->footprint.height) * ghostCell};
    // Keep the carried copy and pointer image consistent for town supplies,
    // including the cola whose retired legacy texture is still in old packs.
    if (canvas && ghost.definitionId.value()=="item.loot.cola_basic")
        renderFieldKitItem(ghost,ghostBounds,false,true);
    else renderProfileAsset(ghost, ghostBounds, ghostCell, 150);
    SDL_SetRenderDrawColor(renderer_, color.r, color.g, color.b, 255);
    SDL_RenderRect(renderer_, &ghostBounds);
    uiTextRenderer_.render(
        renderer_,
        visual->pointerPosition.x + 16.0F,
        visual->pointerPosition.y + 16.0F,
        feedback.label);
}

void App::rebuildFieldKitProjection(const ProfileState &profile, bool includeStash)
{
    auto &page = fieldKitProjection_;
    const auto &content = publishedContentRegistry();
    page = {};
    page.includeStash = includeStash;
    page.inRaid = raidFieldKitOpen();
    if (page.inRaid) page.external = openedRaidSceneContainerId_;
    page.source = &profile;
    page.profileId = profile.profileId;
    page.revision = profile.revision;
    page.maxScroll = maximumProfileCarriedScroll(profile, content, carriedMetrics(fieldKit_.get()));
    profilePresentation_.chestScroll = std::clamp(profilePresentation_.chestScroll, 0, page.maxScroll);
    page.view = profilePresentation_;
    page.weightGrams = gameSession_.currentRaidCarriedWeightGrams();
    const auto views = profileGridViews(profile, includeStash, page.external, &page.view, fieldKit_.get());
    for (const auto &view : views) {
        if (!view.viewport || !view.clip) continue;
        FieldKitGrid grid{view.container, *view.viewport, *view.clip, view.label, 0, {}, !view.rightPanel};
        if (grid.carried) {
            if (const auto *owner = profile.assets.find(view.container.ownerAssetId)) {
                const auto &definition = content.item(owner->definitionId);
                grid.heading = definition.displayName;
                if (definition.containerCompartments.size() > 1)
                    grid.heading += fmt::format("  {}/{}", view.container.compartmentIndex + 1,
                                               definition.containerCompartments.size());
            }
        } else if (page.external) {
            const auto *owner = profile.assets.find(*page.external);
            page.compartmentCount = content.item(owner->definitionId).containerCompartments.size();
            const auto *corpse = std::get_if<RaidCorpseContainerAssetLocation>(&owner->location);
            const auto *pursuit = lostWeaponPursuit(profile);
            if (gameSession_.isRaidFreightCrate(*page.external)) {
                page.lootKind = FieldLootKind::Freight;
                grid.heading = "SEALED FREIGHT CRATE";
            } else if (corpse || (pursuit && pursuit->corpseAssetId == *page.external)) {
                page.lootKind = FieldLootKind::PersonalEffects;
                if (corpse && corpse->sourceKind == RaidCorpseSourceKind::ArmedScavenger)
                    grid.heading = "SCAVENGER CORPSE";
                else if (corpse && corpse->sourceKind == RaidCorpseSourceKind::FireSupport)
                    grid.heading = "TEAMMATE CORPSE";
                else grid.heading = "CORPSE";
                // Recovery items have their own location but still occupy the first cell.
                if (view.container.compartmentIndex == 0)
                    if (const auto *item = raidPursuitCorpseWeapon(profile,*page.external)) {
                        const auto shape = inventoryFootprint(content.item(item->definitionId),item->orientation);
                        const auto b = view.viewport->bounds({0,0},shape);
                        grid.occupied += shape.width * shape.height;
                        const SDL_FRect cell{b.x,b.y,b.width,b.height};
                        if (SDL_HasRectIntersectionFloat(&cell, &*view.clip))
                            grid.items.push_back({item->instanceId,cell});
                    }
            } else grid.heading = "SCENE STORAGE";
        } else {
            grid.heading = view.container == ProfileContainerId::legacyOverflow() ? "LEGACY ITEMS"
                : view.container == ProfileContainerId::baseIntake() ? "UNASSIGNED RETURNS" : "WAREHOUSE";
        }
        for (const auto *asset : assetsInContainer(profile, view.container)) {
            const auto &stored = std::get<StoredAssetLocation>(asset->location);
            const auto shape = inventoryFootprint(content.item(asset->definitionId), asset->orientation);
            grid.occupied += shape.width * shape.height;
            const auto b = view.viewport->bounds(stored.origin, shape);
            const SDL_FRect cell{b.x, b.y, b.width, b.height};
            // SDL counts zero-area contact as intersection. Touching the
            // adjacent divider must not add a second hit/selection entry.
            if (view.rightPanel ? (stored.origin.x>=view.viewport->origin.x &&
                    stored.origin.y>=view.viewport->origin.y &&
                    stored.origin.x+shape.width<=view.viewport->origin.x+view.viewport->window.width &&
                    stored.origin.y+shape.height<=view.viewport->origin.y+view.viewport->window.height)
                : SDL_HasRectIntersectionFloat(&cell,&*view.clip))
                grid.items.push_back({asset->instanceId,cell});
        }
        std::sort(grid.items.begin(),grid.items.end(),[](const auto &a,const auto &b) {
            return a.bounds.y==b.bounds.y ? a.bounds.x<b.bounds.x : a.bounds.y<b.bounds.y;
        });
        page.grids.push_back(std::move(grid));
    }
    for (auto slot : kProfileEquipmentSlots)
        page.slots.push_back({slot, equipmentSlotRect(slot,fieldKit_.get()), installedMagazineRect(slot,fieldKit_.get()), equipmentSlotLabel(slot)});
    for (const auto &[id, asset] : profile.assets.records()) {
        if (const auto *gear = std::get_if<EquippedAssetLocation>(&asset.location))
            page.equipped.emplace(gear->slot, id);
        else if (const auto *mag = std::get_if<InstalledMagazineLocation>(&asset.location))
            page.magazines.emplace(mag->weaponAssetId, id);
        else if (const auto *stored = std::get_if<StoredAssetLocation>(&asset.location)) {
            if (page.inRaid) continue;
            page.hasLegacy |= stored->container.kind == ProfileContainerKind::LegacyOverflow;
            page.hasReturns |= stored->container == ProfileContainerId::baseIntake();
        }
    }
    if (fieldKitSelection_) {
        const auto selected=*fieldKitSelection_;
        const auto worn=[&](const auto &entry){ return entry.second==selected; };
        const bool onPage=std::any_of(page.equipped.begin(),page.equipped.end(),worn) ||
            std::any_of(page.magazines.begin(),page.magazines.end(),worn) ||
            std::any_of(page.grids.begin(),page.grids.end(),[&](const auto &grid) {
                return std::any_of(grid.items.begin(),grid.items.end(),[&](const auto &item){return item.id==selected;});
            });
        if (!onPage) { fieldKitSelection_.reset(); fieldKitDetailId_=0; fieldKitDetailProgress_=0; }
    }
}

bool App::renderFieldKitSheet(bool includeStash)
{
    const auto &page = fieldKitProjection_;
    const auto &profile = gameSession_.profileForInventoryPresentation();
    const bool chinese = uiTextRenderer_.language() == UiLanguage::SimplifiedChinese;
    return fieldKit_->drawSheet(chinese, includeStash, fieldKitOpenProgress_, [&] {
        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
        uiTextRenderer_.setPixelStyle(true);
        if (page.external) fieldKit_->drawLoot(page.lootKind);
        renderFieldKitContents(profile, includeStash);
        if (!includeStash && !page.inRaid) {
            if (const auto cell=townSupplyCell()) renderTownSupplyCell(*cell);
            else if(browsingTown_>=0 && browsingTown_==gameFlow_.townSupplyTarget() &&
                !gameSession_.profile().homeFounding.town.supply.known[browsingTown_]) {
                const auto grid=fieldKit_->bounds("stash-grid");
                const SDL_FRect slot{grid.x,grid.y,52,52};
                renderTownSupplyCell({browsingTown_,nullptr,slot,false});
            }
        }
        if (includeStash || page.external) {
            for (const auto &grid : page.grids)
                if (!grid.carried) renderFieldKitToolbar(grid.viewport, page.hasReturns, page.hasLegacy);
        }
        if (gameSession_.baseDefenseActive()) renderFieldKitDefenseStatus();
        uiTextRenderer_.setPixelStyle(false);
        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
    }, page.inRaid);
}

bool App::renderFieldKit(bool includeStash)
{
    const auto &profile = gameSession_.profileForInventoryPresentation();
    if (!fieldKitWasOpen_ || fieldKitProjection_.includeStash != includeStash ||
        fieldKitProjection_.inRaid != raidFieldKitOpen() ||
        fieldKitProjection_.external != openedRaidSceneContainerId_ ||
        fieldKitProjection_.source != &profile ||
        fieldKitProjection_.profileId != profile.profileId || fieldKitProjection_.revision != profile.revision ||
        !sameItemContextView(fieldKitProjection_.view, profilePresentation_))
        rebuildFieldKitProjection(profile, includeStash);
    if (!renderFieldKitSheet(includeStash)) {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Field kit unavailable. Restoring storage layout.");
        fieldKitLegacy_ = true;
        profileInventoryInteraction_.reset();
        clearProfileItemContext();
        return false;
    }
    const Uint64 now = SDL_GetTicks();
    const float dt = fieldKitWasOpen_ ? std::min(0.25F, static_cast<float>(now-fieldKitLastTick_)/1000.0F) : 0;
    fieldKitWasOpen_ = true;
    fieldKitLastTick_ = now;
    updateProfileItemContext(0);
    if (fieldKitOpenProgress_ < 1.f) return true;
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
    uiTextRenderer_.setPixelStyle(true);
    if (!inventoryWeaponComponentsOpen_ && !profileContextMenu_) {
        renderFieldKitDetail(profile, dt);
        if (SDL_GetModState() & SDL_KMOD_SHIFT) renderProfileItemCard(includeStash, fieldKitProjection_.inRaid);
    }
    renderProfileDragFeedback(includeStash, fieldKitProjection_.inRaid, fieldKitProjection_.external);
    if (inventoryWeaponComponentsOpen_) renderWeaponComponents();
    else renderProfileContextMenu(fieldKitProjection_.inRaid);
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
    uiTextRenderer_.setPixelStyle(false);
    return true;
}

void App::renderProfileInventory(
    bool includeStash,
    bool inRaid,
    std::optional<AssetInstanceId> externalContainerId)
{
    const bool freightCrate = inRaid && externalContainerId &&
        gameSession_.isRaidFreightCrate(*externalContainerId);
    if (freightCrate && !gameSession_.raidSceneContainerAvailable(*externalContainerId))
        return;
    if(profileDetailsAsset_) {renderProfileWeaponDetails();return;}
    if ((inRaid || !externalContainerId) && fieldKitActive() &&
        renderFieldKit(includeStash && profileStashInteractive())) return;
    const auto &profile=gameSession_.profileForInventoryPresentation();
    const bool right=includeStash || externalContainerId.has_value();
    SDL_SetRenderDrawBlendMode(renderer_,SDL_BLENDMODE_BLEND);
    const SDL_FRect panel{20,54,right?1240.0F:780.0F,646};
    SDL_SetRenderDrawColor(renderer_,16,23,26,245);SDL_RenderFillRect(renderer_,&panel);
    SDL_SetRenderDrawColor(renderer_,62,84,87,255);SDL_RenderRect(renderer_,&panel);
    const auto text=[&](SDL_FRect r,const std::string &t,int size=14){
        SDL_SetRenderDrawColor(renderer_,216,228,224,255);
        uiTextRenderer_.renderBox(renderer_,r,t,{size,UiTextAlign::Left,1});
    };
    text({32,68,232,28},"CHARACTER & LOADOUT",16);
    const SDL_FRect preview{92,120,108,226};renderPlayerPreview(preview);
    for(auto slot:kProfileEquipmentSlots) {
        const auto bounds=equipmentSlotRect(slot);
        SDL_SetRenderDrawColor(renderer_,25,36,39,220);SDL_RenderFillRect(renderer_,&bounds);
        const bool active=inRaid && isWeaponEquipmentSlot(slot) && gameSession_.activeAlphaWeaponSlot()==slot;
        SDL_SetRenderDrawColor(renderer_,active?99:58,active?184:78,active?151:81,255);SDL_RenderRect(renderer_,&bounds);
        if(const auto id=equippedAsset(profile,slot)) {
            if(const auto *asset=profile.assets.find(*id)) {
                renderProfileAsset(*asset,bounds,kProfileItemCell,255,false,true);
                if(isWeaponEquipmentSlot(slot)) if(const auto magazine=installedMagazine(profile,*id))
                    if(const auto *m=profile.assets.find(*magazine))
                        renderProfileAsset(*m,installedMagazineRect(slot),kProfileItemCell,235,false,true);
            }
        } else {
            SDL_SetRenderDrawColor(renderer_,130,151,150,210);
            uiTextRenderer_.renderBox(renderer_,{bounds.x+3,bounds.y+3,bounds.w-6,bounds.h-6},
                equipmentSlotLabel(slot),{12,UiTextAlign::Center,2});
        }
    }
    text({32,594,232,22},fmt::format("HP {}   {:.1f} KG",profile.currentHealth,
        gameSession_.currentRaidCarriedWeightGrams()/1000.0));
    const bool bleeding = profile.medicalStatus.bleeding != BleedingSeverity::None;
    if (bleeding)
        text({32,618,232,20},profile.medicalStatus.bleeding==BleedingSeverity::Heavy?"HEAVY BLEEDING":"LIGHT BLEEDING",12);
    if (profile.medicalStatus.legFractured)
        text({32,bleeding ? 638.0F : 618.0F,232,20},"LEG FRACTURE",12);
    if(right) {
        const char *title="WAREHOUSE";
        if(profilePresentation_.legacyOverflow && !assetsInContainer(profile,ProfileContainerId::legacyOverflow()).empty())title="LEGACY ITEMS";
        else if(profilePresentation_.returns && !assetsInContainer(profile,ProfileContainerId::baseIntake()).empty())title="UNASSIGNED RETURNS";
        if(externalContainerId) {
            const auto *owner=profile.assets.find(*externalContainerId);
            const auto *pursuit=lostWeaponPursuit(profile);
            const auto *corpse = owner ? std::get_if<RaidCorpseContainerAssetLocation>(&owner->location) : nullptr;
            if (freightCrate) title = "SEALED FREIGHT CRATE";
            else if (corpse && corpse->sourceKind == RaidCorpseSourceKind::ArmedScavenger) title = "SCAVENGER CORPSE";
            else if (corpse && corpse->sourceKind == RaidCorpseSourceKind::FireSupport) title = "TEAMMATE CORPSE";
            else if (corpse || (pursuit && pursuit->corpseAssetId == *externalContainerId)) title = "CORPSE";
            else title = inRaid ? "SCENE STORAGE" : "BASE GROUND CONTAINER";
        }
        const int titleSize = externalContainerId && (!inRaid || freightCrate) &&
            uiTextRenderer_.language()==UiLanguage::English ? 13 : 16;
        text({808,64,190,24},title,titleSize);
        if(externalContainerId && !inRaid)
            renderFoundationButton(3142,profileGroundContainerPickupRect(),
                uiTextRenderer_.language()==UiLanguage::English ? "TAKE BOX" : "PICK UP CONTAINER",true);
    }
    renderProfileInventoryToolbar(includeStash,inRaid,externalContainerId);
    SDL_Rect originalClip{};const bool clipped=SDL_RenderClipEnabled(renderer_);SDL_GetRenderClipRect(renderer_,&originalClip);
    for(const auto &view:profileGridViews(profile,includeStash,externalContainerId,&profilePresentation_)) {
        if(view.clip) {
            SDL_Rect c{static_cast<int>(view.clip->x),static_cast<int>(view.clip->y),static_cast<int>(view.clip->w),static_cast<int>(view.clip->h)};
            SDL_SetRenderClipRect(renderer_,&c);
        }
        renderProfileGrid(view.container,view.x,view.y,view.cellSize,"");
        SDL_SetRenderClipRect(renderer_,clipped?&originalClip:nullptr);
    }
    const SDL_Rect personalClip{282,128,504,504};SDL_SetRenderClipRect(renderer_,&personalClip);
    for(const auto &g:layoutProfileCarriedGrids(profile,publishedContentRegistry(),profilePresentation_.chestScroll))
        text({g.bounds.x,g.bounds.y-22,500,20},g.label,14);
    SDL_SetRenderClipRect(renderer_,clipped?&originalClip:nullptr);
    if(!equippedAsset(profile,EquipmentSlotKind::ChestRig) && !equippedAsset(profile,EquipmentSlotKind::Backpack))
        text({282,146,504,26},"NO CARRIED CONTAINER",14);
    const int maxScroll=maximumProfileCarriedScroll(profile,publishedContentRegistry());
    profilePresentation_.chestScroll=std::clamp(profilePresentation_.chestScroll,0,maxScroll);
    if(maxScroll>0) {
        SDL_FRect rail{790,128,4,504};SDL_SetRenderDrawColor(renderer_,42,59,62,220);SDL_RenderFillRect(renderer_,&rail);
        const float height=std::max(40.0F,504.0F*504.0F/(504+maxScroll));
        SDL_FRect thumb{790,128+(504-height)*profilePresentation_.chestScroll/maxScroll,4,height};
        SDL_SetRenderDrawColor(renderer_,109,160,147,230);SDL_RenderFillRect(renderer_,&thumb);
    }
    if(!inRaid && !externalContainerId)renderFoundationButton(3140,profileBaseGroundDropRect(),"DROP TO BASE GROUND",true);
    text({282,646,504,22},"DRAG / R ROTATE / RMB DETAILS",12);
    if(!uiMessage_.empty() && !profilePresentation_.locateAsset)text({282,674,right?974.0F:504.0F,20},uiMessage_,12);
    renderProfileDragFeedback(includeStash,inRaid,externalContainerId);
    if (inventoryWeaponComponentsOpen_) renderWeaponComponents();
    else { updateProfileItemContext(0); renderProfileItemCard(includeStash,inRaid); renderProfileContextMenu(inRaid); }
    SDL_SetRenderDrawBlendMode(renderer_,SDL_BLENDMODE_NONE);
}

void App::renderBaseStorage()
{
    renderProfileInventory(true, false);
}
