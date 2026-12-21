#include "app.h"
#include "equipment_access.h"
#include "app_view_support.h"
#include "app_inventory_layout.h"
#include "home_town_supply.h"
#include "ui_field_canvas.h"
#include "ui_pixel_font.h"
#include "content_registry.h"
#include "developer_range_panel.h"
#include "profile_container_presentation.h"
#include "raid_tactical_map_presentation.h"
#include <fmt/core.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <utility>
#include <type_traits>
#include <variant>
#include <string>

using namespace raidline::view;

void App::openRaidSceneContainer(AssetInstanceId id)
{
    profileInventoryInteraction_.reset();
    clearProfileItemContext();
    openedRaidSceneContainerId_ = id;
    gameSession_.beginRaidSearch(id);
    inventoryOverlayState_.openContainerInventory();
    input_.suppressPrimaryPointerUntilRelease();
    const auto *root = gameSession_.profile().assets.find(id);
    const auto *pursuit = lostWeaponPursuit(gameSession_.profile());
    const auto *corpse = root ? std::get_if<RaidCorpseContainerAssetLocation>(&root->location) : nullptr;
    if (gameSession_.isRaidFreightCrate(id))
        uiMessage_ = "FREIGHT CRATE OPENED | WORLD CONTINUES";
    else if (corpse && corpse->sourceKind == RaidCorpseSourceKind::ArmedScavenger)
        uiMessage_ = "SCAVENGER CORPSE OPENED | WORLD CONTINUES";
    else if (corpse && corpse->sourceKind == RaidCorpseSourceKind::FireSupport)
        uiMessage_ = "TEAMMATE CORPSE OPENED | WORLD CONTINUES";
    else
        uiMessage_ = corpse || (pursuit && pursuit->corpseAssetId == id)
            ? "CORPSE OPENED | WORLD CONTINUES" : "SCENE CONTAINER OPENED | WORLD CONTINUES";
}

void App::closeInventory()
{
    if(browsingTown_>=0) {
        gameAudio_.townSupply().setAction(-1);
        gameFlow_.cancelTownSupply();
        browsingTown_=-1;
    }
    townSupplyPress_.reset();
    // A close request immediately discards old pointer targets and selections.
    // The visible page still waits for its durable confirmation below.
    inventoryWeaponComponentsOpen_ = false;
    resetWeaponComponentsUi();
    profileDetailsAsset_.reset(); itemDetailsInteraction_ = {}; deviceBatteryDrag_.reset();
    inventoryInteraction_.reset();
    profileInventoryInteraction_.reset();
    const int carriedScroll = fieldKitActive() ? profilePresentation_.chestScroll : 0;
    profilePresentation_ = {};
    clearProfileItemContext();
    profileAssetSelection_.reset();
    input_.suppressPrimaryPointerUntilRelease();

    const auto status=gameSession_.baseDefenseActive()?gameSession_.baseDefenseCheckpointStatus():gameSession_.baseDailyCheckpointStatus();
    const bool failedBrowsingExit=gameFlow_.state()==GameFlowState::Base && !gameSession_.inventoryPersistencePending() &&
        (status.failed || gameSession_.baseDailySaveBlocked() || gameSession_.baseDefenseSaveBlocked());
    if(!failedBrowsingExit && inventoryOverlayState_.isOpen() && deferInventoryBarrier([this]{closeInventory();})) {
        profilePresentation_.chestScroll = carriedScroll;
        return;
    }
    if (fieldKitActive() && fieldKitPageOpen()) fieldKitCarriedScroll_ = carriedScroll;
    // These IDs retain the external page's rendering identity while waiting;
    // clearing them early would switch a ground-container view to the Stash.
    openedBaseGroundContainerId_.reset();
    if (openedRaidSceneContainerId_) gameSession_.endRaidSearch();
    openedRaidSceneContainerId_.reset();

    inventoryOverlayState_.close();
}

void App::handleInventoryCancel()
{
    if (inventoryWeaponComponentsOpen_ || profileDetailsAsset_)
    {
        resetWeaponComponentsUi();
        inventoryWeaponComponentsOpen_ = false;
        profileDetailsAsset_.reset(); itemDetailsInteraction_ = {}; deviceBatteryDrag_.reset();
        input_.suppressPrimaryPointerUntilRelease();
        return;
    }
    if (profileContextMenu_.has_value())
    {
        clearProfileItemContext();
        return;
    }
    if (profileInventoryInteraction_.pointerGestureActive())
    {
        profileInventoryInteraction_.cancelPointerGesture();
        uiMessage_.clear();
        return;
    }
    if (inventoryInteraction_.pointerGestureActive())
    {
        inventoryInteraction_.cancelPointerGesture();
        return;
    }

    closeInventory();
}

const UiFieldCanvas *App::activeProfileCanvas() const
{
    return fieldKitActive() ? fieldKit_.get() : nullptr;
}

SDL_FRect App::townSupplyGrid(int index) const
{
    const auto shape=townSupplySize(index);
    const auto box=fieldKit_->bounds("stash-grid");
    const float unit=std::floor(std::min({52.f,box.w/shape.width,box.h/shape.height}));
    return {box.x,box.y,unit*shape.width,unit*shape.height};
}

std::optional<App::TownSupplyCell> App::townSupplyCell(std::optional<MousePosition> at) const
{
    if (!fieldKitActive() || gameFlow_.state()!=GameFlowState::Base ||
        !inventoryOverlayState_.isOpen() || gameFlow_.activeBaseFacility() ||
        profileStashInteractive() || !gameFlow_.townSupplyContext() ||
        gameSession_.playerActionState().active() || gameSession_.baseDailySaveBlocked() ||
        gameSession_.baseDefenseSaveBlocked()) return std::nullopt;
    // Re-evaluate the selected fixture, range, room and wall visibility on each
    // read. The door and unsearched fixtures never expose an item definition.
    const int index=gameFlow_.townSupplyTarget();
    const auto &supply=gameSession_.profile().homeFounding.town.supply;
    if (index<0 || index==6 || index>kTownPoliceGun ||
        (index>=kTownPoliceNote && browsingTown_!=index) ||
        !supply.opened[index] || !supply.known[index]) return std::nullopt;
    const auto grid=townSupplyGrid(index);
    const float unit=grid.w/townSupplySize(index).width;
    const bool inside=at && contains(grid,*at);
    const auto rev=gameSession_.profile().revision;
    for(const auto &p:townSupplyStacks(supply,index)) {
        const auto &def=publishedContentRegistry().item(ItemDefinitionId{p.item});
        const auto size=inventoryFootprint(def,ItemOrientation::Degrees0);
        SDL_FRect bounds{grid.x+p.x*unit,grid.y+p.y*unit,size.width*unit,size.height*unit};
        if(!inside || contains(bounds,*at))
            return TownSupplyCell{index,&def,bounds,true,{p.x,p.y},p.quantity,rev};
    }
    const GridPosition origin=inside?GridPosition{int((at->x-grid.x)/unit),int((at->y-grid.y)/unit)}:GridPosition{};
    return TownSupplyCell{index,nullptr,{grid.x+origin.x*unit,grid.y+origin.y*unit,unit,unit},false,origin,0,rev};
}

bool App::handleTownSupplyInventory(const InventoryUiEvent &event)
{
    auto &gesture=profileInventoryInteraction_;
    const auto source=gesture.source();
    const bool taking=source && !source->instanceId;
    const auto *pointer=std::get_if<InventoryPointerEvent>(&event);
    const auto *partial=std::get_if<InventoryPartialTransferEvent>(&event);
    if (!pointer && !partial) return taking && !std::holds_alternative<InventoryNavigationEvent>(event);
    const auto pos=pointer ? pointer->position : partial->pointerPosition;
    const auto &profile=gameSession_.profileForInventoryPresentation();
    if (partial || pointer->type==InventoryPointerEventType::LeftButtonDown) {
        if (gesture.pointerGestureActive()) return taking;
        townSupplyPress_=townSupplyCell(pos);
        if (!townSupplyPress_ || !contains(townSupplyPress_->bounds,pos)) return false;
        clearProfileItemHover();
        fieldKitSelection_.reset();
        if (profileUiBusy() || !townSupplyPress_->stocked) return true;
        const auto &cell=*townSupplyPress_;
        const auto shape=inventoryFootprint(*cell.item,ItemOrientation::Degrees0);
        const MousePosition grab{(pos.x-cell.bounds.x)*shape.width/cell.bounds.w,
                                 (pos.y-cell.bounds.y)*shape.height/cell.bounds.h};
        // Zero denotes a UI-only gesture. No carried instance exists before
        // successful transfer. Its release must never enter executeProfileDrop.
        static_cast<void>(gesture.beginPointerPress(
            {0,profile.revision,StoredAssetLocation{},cell.quantity,ItemOrientation::Degrees0},
            {},{static_cast<int>(grab.x),static_cast<int>(grab.y)},pos,
            {ItemOrientation::Degrees0,shape,false,grab}));
        return true;
    }
    if (!source) return false;
    if (taking) {
        gesture.updatePointerPosition(pos,std::nullopt);
        if (const auto drag=gesture.activeDragVisual()) {
            const GridPosition grab{static_cast<int>(drag->grabOffsetInCells.x),
                                    static_cast<int>(drag->grabOffsetInCells.y)};
            gesture.updatePointerPosition(pos,profileDropTargetAt(profile,pos,false,false,grab,
                std::nullopt,std::nullopt,&profilePresentation_,activeProfileCanvas()));
        }
    }
    if (pointer->type!=InventoryPointerEventType::LeftButtonUp) return taking;
    const auto start=std::exchange(townSupplyPress_,std::nullopt);
    const auto cell=townSupplyCell(pos);
    const bool inside=cell && contains(townSupplyGrid(cell->index),pos);
    if (!taking && !inside && !(start && contains(start->bounds,pos))) return false;
    const auto target=gesture.hoveredTarget();
    const auto *stored=target ? std::get_if<StoredCellTarget>(&*target) : nullptr;
    const bool click=gesture.pointerPhase()==InventoryPointerPhase::Pressed && inside && start && contains(start->bounds,pos);
    gesture.cancelPointerGesture();
    fieldKitSelection_.reset();
    if (!cell || !start || start->index!=cell->index || start->revision!=profile.revision ||
        profileUiBusy() || (taking ? !click && !stored : !inside || !profileDragSourceMatches(profile,*source)))
        return true;
    const auto &world=gameFlow_.baseWorld();
    const auto p=world.playerPosition(), size=world.playerSize();
    const auto receipt=gameSession_.operateTownSupply(cell->index,taking?"take":"put",
        {p.x+size.x*.5F,p.y+size.y*.5F},0,source->instanceId,
        taking && stored ? std::optional{stored->location} : std::nullopt, taking?start->origin:cell->origin);
    uiMessage_=receipt.message;
    if (!receipt.succeeded) gameAudio_.play(SoundEventId::UiDeny);
    else if (taking) gameAudio_.townSupply().play("pickup",++supplySoundSerial_);
    else gameAudio_.play(SoundEventId::InventoryMoveOrPlace);
    return true;
}

void App::handleProfileInventoryUiEvent(
    const InventoryUiEvent &event,
    bool inRaid)
{
    if (const auto *pointer = std::get_if<InventoryPointerEvent>(&event)) {
        profilePresentationPointer_ = pointer->position;
        if (profileMenuReleaseGuard_) {
            if (pointer->type == InventoryPointerEventType::LeftButtonUp)
                profileMenuReleaseGuard_ = false;
            return;
        }
    } else if (profileMenuReleaseGuard_ &&
               !std::holds_alternative<InventoryNavigationEvent>(event)) return;
    if (profileContextMenu_) {
        if (const auto *pointer = std::get_if<InventoryPointerEvent>(&event)) {
            handleProfileContextMenuPointer(*pointer, inRaid);
            return;
        }
        if (const auto *partial = std::get_if<InventoryPartialTransferEvent>(&event)) {
            handleProfileContextMenuPointer(
                {InventoryPointerEventType::LeftButtonDown, partial->pointerPosition}, inRaid);
            return;
        }
        if (std::holds_alternative<InventoryNavigationEvent>(event))
            clearProfileItemContext();
        else return; // F / rotate cannot operate through a menu.
    }
    if (inventoryWeaponComponentsOpen_)
    {
        if (const auto *pointer = std::get_if<InventoryPointerEvent>(&event)) {
            const auto kind = pointer->type == InventoryPointerEventType::LeftButtonDown ? UiComponentEventKind::Down :
                pointer->type == InventoryPointerEventType::LeftButtonUp ? UiComponentEventKind::Up : UiComponentEventKind::Move;
            handleWeaponComponentsEvent(kind, {pointer->position.x, pointer->position.y});
            if (kind != UiComponentEventKind::Move) input_.suppressPrimaryPointerUntilRelease();
        } else if (const auto *nav = std::get_if<InventoryNavigationEvent>(&event))
            handleWeaponComponentsEvent(UiComponentEventKind::Wheel, {nav->position.x, nav->position.y}, nav->pageDelta);
        return;
    }
    if (profileDetailsAsset_)
    {
        if (const auto *pointer = std::get_if<InventoryPointerEvent>(&event)) {
            handleProfileDetailsPointer(*pointer, inRaid);
            if (pointer->type != InventoryPointerEventType::Motion) input_.suppressPrimaryPointerUntilRelease();
        } else if (const auto *navigation = std::get_if<InventoryNavigationEvent>(&event)) {
            handleProfileDetailsNavigation(*navigation);
        }
        return;
    }

    const std::optional<AssetInstanceId> externalContainerId = inRaid
        ? openedRaidSceneContainerId_
        : openedBaseGroundContainerId_;
    const bool includeStash = !inRaid && profileStashInteractive();
    const auto *raidSearch = inRaid && externalContainerId ? &gameSession_ : nullptr;
    const ProfileState &profile = gameSession_.profileForInventoryPresentation();
    if (!inRaid && handleTownSupplyInventory(event)) return;
    if (handleProfilePresentationEvent(event, includeStash,
                                       externalContainerId))
        return;

    if (std::holds_alternative<InventoryRotateEvent>(event))
    {
        if (profileInventoryInteraction_.rotatePointerItemClockwise())
        {
            uiMessage_ = "ROTATED";
        }
        return;
    }
    if (std::holds_alternative<InventoryQuickTransferEvent>(event))
    {
        if (inRaid && !externalContainerId)
        {
            return;
        }
        const auto &quick = std::get<InventoryQuickTransferEvent>(event);
        if (!quick.pointerPosition.has_value())
        {
            return;
        }
        const auto hit =
            profileAssetHitAt(profile, *quick.pointerPosition, includeStash,
                              externalContainerId, &profilePresentation_, activeProfileCanvas(), raidSearch);
        if (!hit.has_value() || hit->asset == nullptr)
        {
            return;
        }
        const AssetRecord &asset = *hit->asset;
        const ItemDefinition &definition =
            publishedContentRegistry().item(asset.definitionId);
        if (const auto equipmentTarget = queryProfileQuickEquipTarget(
                profile,
                publishedContentRegistry(),
                asset.instanceId); equipmentTarget && !(inRaid && externalContainerId))
        {
            executeProfileDrop(
                ProfileDropRequest{
                    ProfileDragSource{
                        asset.instanceId,
                        profile.revision,
                        asset.location,
                        0,
                        asset.orientation},
                    *equipmentTarget},
                inRaid);
            return;
        }
        if (!includeStash && !externalContainerId.has_value())
        {
            uiMessage_ = "NO QUICK-TRANSFER DESTINATION";
            gameAudio_.play(SoundEventId::UiDeny);
            return;
        }
        std::vector<ProfileContainerId> destinations;
        if (externalContainerId.has_value())
        {
            const auto *stored = std::get_if<StoredAssetLocation>(
                &asset.location);
            const bool sourceIsExternal = (stored &&
                stored->container.kind == ProfileContainerKind::AssetCompartment &&
                stored->container.ownerAssetId == *externalContainerId) ||
                raidPursuitCorpseWeapon(profile, *externalContainerId) == &asset;
            const auto *canvas = activeProfileCanvas();
            if (canvas && inRaid && sourceIsExternal) {
                // Quick transfer can fill a pocket even when it is scrolled out of view.
                for (const auto &grid : layoutProfileCarriedGrids(profile,publishedContentRegistry(),0))
                    destinations.push_back(grid.container);
            } else {
                // The field page returns items to its displayed compartment.
                // Ground containers and legacy pages retain their existing destinations.
                const auto target = sourceIsExternal ? std::nullopt : externalContainerId;
                for (const auto &view : profileGridViews(profile,false,target,
                                                         canvas && inRaid ? &profilePresentation_ : nullptr,canvas))
                    if (view.rightPanel != sourceIsExternal) destinations.push_back(view.container);
            }
        }
        else if (const auto *stored = std::get_if<StoredAssetLocation>(&asset.location);
                 stored != nullptr &&
                 stored->container.kind == ProfileContainerKind::Stash)
        {
            for (const auto &grid : layoutProfileCarriedGrids(profile,publishedContentRegistry(),0))
            {
                destinations.push_back(grid.container);
            }
        }
        else
        {
            destinations.push_back(ProfileContainerId::stash());
        }
        for (ProfileContainerId container : destinations)
        {
            if (inRaid && externalContainerId && definition.maxStackSize > 1U)
                for (const auto *stack : assetsInContainer(profile, container))
                {
                    if (raidSearch && !raidSearch->raidSearchKnown(stack->instanceId)) continue;
                    if (stack->instanceId == asset.instanceId || stack->definitionId != asset.definitionId) continue;
                    const auto location = std::get<StoredAssetLocation>(stack->location);
                    const InventoryCommand merge = InventoryMoveCommand{asset.instanceId, 0, location, asset.orientation};
                    if (gameSession_.queryRaidSceneContainerInventory(*externalContainerId, merge).canCommit)
                    {
                        const auto id = asset.instanceId;
                        const auto revision = profile.revision;
                        executeProfileDrop({{id, revision, asset.location, 0,
                                             asset.orientation},
                                            StoredCellTarget{location}},
                                           true);
                        if (gameSession_.profileForInventoryPresentation().revision != revision)
                            describeProfileInventoryDestination(id, location);
                        return;
                    }
                }
            const auto fit = findFirstProfileFit(
                profile,
                publishedContentRegistry(),
                container,
                definition,
                asset.orientation,
                asset.instanceId);
            if (!fit.has_value())
            {
                continue;
            }
            ProfileDropRequest request{
                ProfileDragSource{
                    asset.instanceId,
                    profile.revision,
                    asset.location,
                    0,
                    asset.orientation},
                StoredCellTarget{StoredAssetLocation{container, *fit}}};
            bool allowed{};
            if (std::holds_alternative<InstalledMagazineLocation>(asset.location))
            {
                if (!externalContainerId.has_value())
                {
                    const auto installed =
                        std::get<InstalledMagazineLocation>(asset.location);
                    allowed = queryWeaponAmmo(
                        profile,
                        publishedContentRegistry(),
                        UninstallMagazineCommand{
                            installed.weaponAssetId,
                            std::get<StoredCellTarget>(request.target).location,
                            asset.orientation}).canCommit;
                }
            }
            else
            {
                const InventoryCommand command = InventoryMoveCommand{
                    asset.instanceId,
                    0,
                    std::get<StoredCellTarget>(request.target).location,
                    asset.orientation};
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
            if (allowed)
            {
                const auto revisionBefore = gameSession_.profileForInventoryPresentation().revision;
                const auto targetLocation =
                    std::get<StoredCellTarget>(request.target).location;
                const auto movedId = request.source.instanceId;
                executeProfileDrop(request, inRaid);
                if (gameSession_.profileForInventoryPresentation().revision != revisionBefore)
                    describeProfileInventoryDestination(movedId,
                                                        targetLocation);
                return;
            }
        }
        uiMessage_ = "NO QUICK-TRANSFER SPACE";
        gameAudio_.play(SoundEventId::UiDeny);
        return;
    }

    auto beginPress = [&](MousePosition position, bool control, bool shift)
    {
        if (control && shift)
        {
            return;
        }
        if (fieldKitActive()) clearProfileItemHover();
        else clearProfileItemContext();
        const auto hit =
            profileAssetHitAt(profile, position, includeStash,
                              externalContainerId, &profilePresentation_, activeProfileCanvas(), raidSearch);
        if (!hit.has_value() || hit->asset == nullptr)
        {
            if (fieldKitActive()) fieldKitSelection_.reset();
            return;
        }
        const ItemDefinition &definition =
            publishedContentRegistry().item(hit->asset->definitionId);
        const InventoryFootprint footprint = inventoryFootprint(
            definition, hit->asset->orientation);
        std::uint32_t quantity{};
        if (control != shift)
        {
            quantity = control
                ? 1U
                : (hit->asset->quantity + 1U) / 2U;
        }
        const MousePosition grabOffset{
            std::clamp(
                (position.x - hit->bounds.x) / hit->cellSize,
                0.0F,
                static_cast<float>(footprint.width) - 0.001F),
            std::clamp(
                (position.y - hit->bounds.y) / hit->cellSize,
                0.0F,
                static_cast<float>(footprint.height) - 0.001F)};
        static_cast<void>(profileInventoryInteraction_.beginPointerPress(
            ProfileDragSource{
                hit->asset->instanceId,
                profile.revision,
                hit->asset->location,
                quantity,
                hit->asset->orientation},
            hit->itemOrigin,
            hit->clickedCell,
            position,
            InventoryPointerItemGeometry{
                hit->asset->orientation,
                footprint,
                definition.canRotate,
                grabOffset}));
        if (quantity > 0)
        {
            uiMessage_ = fmt::format("LOCKED QUANTITY {}", quantity);
        }
    };

    if (const auto *partial = std::get_if<InventoryPartialTransferEvent>(&event))
    {
        beginPress(
            partial->pointerPosition,
            partial->controlPressed,
            partial->shiftPressed);
        return;
    }

    const auto &pointer = std::get<InventoryPointerEvent>(event);
    if (!inRaid && externalContainerId.has_value() &&
        pointer.type == InventoryPointerEventType::LeftButtonDown &&
        contains(profileGroundContainerPickupRect(), pointer.position))
    {
        trackProfileUiResult<BaseGroundReceipt>(gameFlow_.requestBaseWorldUiCommand(BaseUiPickupAsset{*externalContainerId,false},
            nextProfileTransactionId("base-ground-container-pickup")),[this](const auto &receipt){
                uiMessage_=receipt.succeeded?"BASE GROUND CONTAINER PICKED UP":receipt.message;
                gameAudio_.play(receipt.succeeded?SoundEventId::InventoryPickup:SoundEventId::UiDeny);
                if(receipt.succeeded)closeInventory();
            });
        return;
    }
    const auto drag=profileInventoryInteraction_.activeDragVisual();
    const GridPosition grabOffset = drag
        ? GridPosition{static_cast<int>(std::floor(drag->grabOffsetInCells.x)),
                       static_cast<int>(std::floor(drag->grabOffsetInCells.y))}
        : GridPosition{};
    const auto target = profileDropTargetAt(
        profile, pointer.position, includeStash,
        !inRaid && !externalContainerId.has_value(), grabOffset,
        profileInventoryInteraction_.source().has_value()
            ? std::optional<AssetInstanceId>{profileInventoryInteraction_
                                                 .source()
                                                 ->instanceId}
            : std::nullopt,
        externalContainerId, &profilePresentation_, activeProfileCanvas(), raidSearch,
        drag ? std::optional{drag->footprint} : std::nullopt);

    switch (pointer.type)
    {
    case InventoryPointerEventType::Motion:
        profileInventoryInteraction_.updatePointerPosition(
            pointer.position, target);
        if (fieldKitActive() && profileInventoryInteraction_.pointerPhase() == InventoryPointerPhase::Dragging)
            fieldKitSelection_.reset();
        break;
    case InventoryPointerEventType::LeftButtonDown:
        beginPress(pointer.position, false, false);
        break;
    case InventoryPointerEventType::LeftButtonUp:
        profileInventoryInteraction_.updatePointerPosition(pointer.position,
                                                           target);
        if (profileInventoryInteraction_.pointerPhase() ==
            InventoryPointerPhase::Pressed)
        {
            const auto source = profileInventoryInteraction_.source();
            const auto *canvas = activeProfileCanvas();
            std::optional<AssetInstanceId> selected;
            if (canvas) {
                const auto hit=profileAssetHitAt(profile,pointer.position,includeStash,
                                                  externalContainerId,&profilePresentation_,canvas,raidSearch);
                if (source && source->quantity == 0 && hit && hit->asset && hit->asset->instanceId == source->instanceId &&
                    profileDragSourceMatches(profile,*source))
                    selected=source->instanceId;
            }
            if (source)
                locateProfileInventoryAsset(source->instanceId, includeStash, externalContainerId);
            if (canvas) fieldKitSelection_=selected;
        }
        else if (fieldKitActive() && profileInventoryInteraction_.pointerPhase() == InventoryPointerPhase::Dragging)
            fieldKitSelection_.reset();
        if (const auto request = profileInventoryInteraction_.releasePointer(
                pointer.position, target))
        {
            executeProfileDrop(*request, inRaid);
        }
        break;
    }
}

namespace {
bool canUnloadStashMagazine(const ProfileState &profile, const AssetRecord &asset,
                            const PlayerGameplayContext &context, bool warehouseOpen)
{
    const auto *slot = std::get_if<StoredAssetLocation>(&asset.location);
    return warehouseOpen && slot && slot->container == ProfileContainerId::stash() &&
        context.available && context.activity.activity == WeaponActionActivity::BaseDaily &&
        context.stashAccessible && !context.dead && !context.controlled &&
        !profile.pendingRaid && !profile.activeBaseDefense;
}
}

std::vector<UiItemActionEntry> App::availableProfileItemActions(AssetInstanceId id, bool inRaid) const
{
    const auto &profile = gameSession_.profileForInventoryPresentation();
    if (inRaid && !gameSession_.raidSearchKnown(id)) return {};
    const auto context = gameSession_.playerGameplayContext();
    auto actions = projectUiItemActions(profile, publishedContentRegistry(), id, inRaid,
        context.available ? MedicalAccess::CarriedOnly : MedicalAccess::AnyOwned);
    const auto *asset = profile.assets.find(id);
    if (!inRaid && asset && context.available) {
        const auto unload = std::find_if(actions.begin(), actions.end(),
            [](const auto &entry) { return entry.id == UiItemAction::UnloadMagazine; });
        if (unload != actions.end()) {
            if (assetIsCarried(profile, id))
                unload->label = publishedContentRegistry().item(asset->definitionId).weaponUse
                    ? "UNLOAD FIXED FEED (3 SEC)" : "UNLOAD MAGAZINE (3 SEC)";
            else if (!canUnloadStashMagazine(profile, *asset, context,
                         profileStashInteractive() && !openedBaseGroundContainerId_))
                actions.erase(unload);
        }
    }
    if (inRaid && asset && asset->definitionId == kFieldIntelligenceDocumentId &&
        gameSession_.queryFieldCacheClue(id).canCommit)
        actions.push_back({UiItemAction::ReadCacheClue, "DECODE CACHE CLUE"});
    return actions;
}

void App::handleProfileRightClick(MousePosition position, bool inRaid)
{
    if (inventoryWeaponComponentsOpen_ || profileDetailsAsset_ || profileMenuReleaseGuard_) return;
    if (profileInventoryInteraction_.pointerGestureActive())
    {
        return;
    }
    const std::optional<AssetInstanceId> externalContainerId = inRaid
        ? openedRaidSceneContainerId_
        : openedBaseGroundContainerId_;
    const bool includeStash = !inRaid && profileStashInteractive();
    const auto *raidSearch = inRaid && externalContainerId ? &gameSession_ : nullptr;
    const auto hit =
        profileAssetHitAt(gameSession_.profileForInventoryPresentation(), position, includeStash,
                          externalContainerId, &profilePresentation_, activeProfileCanvas(), raidSearch);
    if (!hit.has_value() || hit->asset == nullptr)
    {
        clearProfileItemContext();
        return;
    }
    if (externalContainerId.has_value())
    {
        const auto *stored = std::get_if<StoredAssetLocation>(
            &hit->asset->location);
        if ((stored != nullptr &&
            stored->container.kind ==
                ProfileContainerKind::AssetCompartment &&
            stored->container.ownerAssetId == *externalContainerId) ||
            raidPursuitCorpseWeapon(gameSession_.profileForInventoryPresentation(),
                *externalContainerId) == hit->asset)
        {
            clearProfileItemContext();
            uiMessage_ = "MOVE ITEM TO CARRIED INVENTORY FIRST";
            return;
        }
    }
    const auto actions = availableProfileItemActions(hit->asset->instanceId, inRaid);
    if (actions.empty())
    {
        if(gameSession_.playerGameplayContext().available &&
           publishedContentRegistry().item(hit->asset->definitionId).category==ItemCategory::Medical &&
           !assetIsCarried(gameSession_.profileForInventoryPresentation(),hit->asset->instanceId))
            uiMessage_="MOVE MEDICAL TO CARRIED INVENTORY FIRST";
        clearProfileItemContext();
        return;
    }
    clearProfileItemContext();
    profilePresentationPointer_ = position;
    ProfileContextMenu menu;
    menu.instanceId = hit->asset->instanceId;
    menu.position = position;
    menu.source = {hit->asset->instanceId, gameSession_.profileForInventoryPresentation().revision,
                   hit->asset->location, 0, hit->asset->orientation};
    menu.profileId = gameSession_.profileForInventoryPresentation().profileId;
    menu.inRaid = inRaid;
    menu.language = uiTextRenderer_.language();
    menu.actions = actions;
    menu.layout = layoutUiItemContext({position.x, position.y},
        publishedContentRegistry().item(hit->asset->definitionId).displayName,
        actions, menu.language,
        [&](auto value, int size) { return uiTextRenderer_.measure(value, size); });
    profileContextMenu_ = std::move(menu);
}

bool App::moveDeploymentKit(const InventoryMoveCommand &command)
{
    if (!deploymentInputAllowed() || !deploymentBoardReady_ ||
        deploymentBoard_.page() != UiDeploymentBoard::Page::Kit || deploymentUi_.squadOpen ||
        openedBaseGroundContainerId_) return false;

    const auto reject = [this](std::string message) {
        setDeploymentFeedback(std::move(message));
        gameAudio_.play(SoundEventId::UiDeny);
        refreshBaseDeploymentUi(true);
        return false;
    };

    const auto &profile = gameSession_.profileForInventoryPresentation();
    const auto &content = publishedContentRegistry();
    const auto current = projectUiDeploymentKit(profile, content, uiTextRenderer_.language());
    if (current.contextKey != deploymentKit_.contextKey)
        return reject("INVENTORY CHANGED - TRY AGAIN");

    // Inventory permits swaps and merges. The deployment board only moves
    // unchanged stacks between vacant cells in the two equipped containers.
    const auto inKit = [&](ProfileContainerId container) {
        return std::any_of(current.grids.begin(), current.grids.end(), [&](const auto &grid) {
            return grid.id && container == ProfileContainerId::compartment(grid.id, 0);
        });
    };
    const auto *item = profile.assets.find(command.instanceId);
    const auto *source = item ? std::get_if<StoredAssetLocation>(&item->location) : nullptr;
    const auto &to = command.destination;
    if (!source || !inKit(source->container) || !inKit(to.container) || *source == to ||
        command.quantity != 0 || command.destinationOrientation != item->orientation ||
        !profilePlacementFits(profile, content, to.container, to.origin,
                              content.item(item->definitionId), item->orientation, item->instanceId))
        return reject("MOVE | BLOCKED");

    const auto plan = queryInventory(profile, content, command);
    if (!plan.canCommit) return reject(plan.message);
    const bool accepted = submitInventoryUi(command, nextProfileTransactionId("deployment-move"),
        false, "CARRIED INVENTORY UPDATED", SoundEventId::InventoryMoveOrPlace);
    setDeploymentFeedback(uiMessage_);
    refreshBaseDeploymentUi(true);
    return accepted;
}

bool App::submitInventoryUi(const InventoryCommand &command, std::string transactionId,
    bool inRaid, std::string successMessage, SoundEventId sound)
{
    InventoryUiSubmission submission;
    if(inRaid) {
        submission.receipt=openedRaidSceneContainerId_
            ? gameSession_.executeRaidSceneContainerInventory(*openedRaidSceneContainerId_,command,std::move(transactionId))
            : gameSession_.executeProfileInventory(command,std::move(transactionId));
        submission.accepted=submission.receipt.succeeded;
    } else submission=openedBaseGroundContainerId_
        ? gameFlow_.requestBaseGroundContainerInventory(*openedBaseGroundContainerId_,command,std::move(transactionId))
        : gameSession_.requestProfileInventory(command,std::move(transactionId));
    const AssetInstanceId item = std::visit([](const auto &op){ return op.instanceId; }, command);
    if(!submission.accepted) {
        if (fieldKitActive()) { fieldKitReceiptId_ = item; fieldKitReceiptSucceeded_ = false; fieldKitReceiptTick_ = SDL_GetTicks(); }
        uiMessage_=submission.receipt.message;gameAudio_.play(SoundEventId::UiDeny);return false;
    }
    if(submission.pending) {
        const bool deployment = !inRaid && deploymentBoardReady_ && !inventoryOverlayState_.isOpen() &&
            gameFlow_.activeBaseFacility() == BaseFacilityKind::RaidGate &&
            deploymentBoard_.page() == UiDeploymentBoard::Page::Kit;
        pendingInventoryUiFeedback_.insert_or_assign(submission.requestId,
            PendingInventoryUiFeedback{std::move(successMessage),sound,item,deployment});
        uiMessage_="SAVING INVENTORY";
    } else {
        if (fieldKitActive()) { fieldKitReceiptId_ = item; fieldKitReceiptSucceeded_ = true; fieldKitReceiptTick_ = SDL_GetTicks(); }
        uiMessage_=std::move(successMessage);gameAudio_.play(sound);
    }
    return true;
}

bool App::deferInventoryBarrier(std::function<void()> action)
{
    if(gameFlow_.state()!=GameFlowState::Base)return false;
    if(gameSession_.inventoryPersistenceBarrierReady())return false;
    const auto status=gameSession_.baseDefenseActive()?gameSession_.baseDefenseCheckpointStatus():gameSession_.baseDailyCheckpointStatus();
    if(status.failed || gameSession_.baseDailySaveBlocked() || gameSession_.baseDefenseSaveBlocked()) {
        uiMessage_=gameSession_.persistenceMessage().empty()?"Save protection is waiting for retry":gameSession_.persistenceMessage();
        return true;
    }
    if(!pendingInventoryBarrierAction_) {
        gameSession_.requestInventoryPersistenceBarrier();
        if(gameSession_.inventoryPersistenceBarrierReady())return false;
        pendingInventoryBarrierAction_=std::move(action);
    }
    gameSession_.cancelPlayerControlIntent();
    uiMessage_="SAVING INVENTORY";
    return true;
}

void App::updateInventoryUiPersistence(float deltaTime)
{
    gameSession_.updateInventoryPersistence(deltaTime);
    consumeProfileUiCompletions();
    std::optional<std::string> deploymentReceipt;
    for(const auto &completion:gameSession_.takeInventoryUiCompletions()) {
        const auto found=pendingInventoryUiFeedback_.find(completion.requestId);
        if (found != pendingInventoryUiFeedback_.end() && fieldKitActive()) {
            fieldKitReceiptId_ = found->second.item;
            fieldKitReceiptSucceeded_ = completion.succeeded;
            fieldKitReceiptTick_ = SDL_GetTicks();
        }
        if(!completion.succeeded) {
            uiMessage_=completion.message;gameAudio_.play(SoundEventId::UiDeny);
            pendingInventoryBarrierAction_={};
            deploymentUi_.confirmAfterInventorySave = false;
            profileInventoryInteraction_.reset();clearProfileItemContext();
            profileAssetSelection_.reset();profilePresentation_.locateAsset.reset();
        } else if(found!=pendingInventoryUiFeedback_.end()) {
            uiMessage_=found->second.message;gameAudio_.play(found->second.sound);
        }
        if (found != pendingInventoryUiFeedback_.end()) {
            if (found->second.deployment) deploymentReceipt = uiMessage_;
            pendingInventoryUiFeedback_.erase(found);
        }
    }
    if (deploymentReceipt && deploymentBoardReady_ &&
        gameFlow_.activeBaseFacility() == BaseFacilityKind::RaidGate) {
        if (!gameSession_.inventoryPersistencePending() && deploymentBoard_.page() == UiDeploymentBoard::Page::Kit)
            setDeploymentFeedback(std::move(*deploymentReceipt));
        // A failed save discards the queued preview without a new durable revision.
        refreshBaseDeploymentUi(true);
    }
    if(pendingInventoryBarrierAction_) {
        const auto status=gameSession_.baseDefenseActive()?gameSession_.baseDefenseCheckpointStatus():gameSession_.baseDailyCheckpointStatus();
        if(status.failed || gameSession_.baseDailySaveBlocked() || gameSession_.baseDefenseSaveBlocked()) {
            pendingInventoryBarrierAction_={};
            deploymentUi_.confirmAfterInventorySave = false;
            uiMessage_=gameSession_.persistenceMessage().empty()?"Save protection is waiting for retry":gameSession_.persistenceMessage();
        }
    }
    if(pendingInventoryBarrierAction_ && gameSession_.inventoryPersistenceBarrierReady()) {
        auto action=std::move(pendingInventoryBarrierAction_);pendingInventoryBarrierAction_={};action();
    }
}

bool App::trackProfileUiSubmission(const ProfileUiSubmission &submission,ProfileUiContinuation continuation)
{
    failedHomeHintsProfileId_.clear();
    if(!submission.accepted) {
        ProfileUiCompletion rejected;rejected.message=submission.message;
        continuation(rejected);return false;
    }
    profileUiContinuations_.insert_or_assign(submission.requestId,std::move(continuation));
    uiMessage_="SAVING CHANGES";
    gameSession_.cancelPlayerControlIntent();
    return true;
}

void App::consumeProfileUiCompletions()
{
    for(const auto &completion:gameSession_.takeProfileUiCompletions()) {
        const auto found=profileUiContinuations_.find(completion.requestId);
        if(found==profileUiContinuations_.end()) {
            // Runtime-owned settlement/rescue operations have no UI callback.
            // Their failures still need the same visible recovery route.
            if(!completion.succeeded)uiMessage_=completion.message;
            continue;
        }
        auto continuation=std::move(found->second);profileUiContinuations_.erase(found);
        if(completion.succeeded && completion.kind==ProfileUiCompletionKind::Command &&
           !gameFlow_.completeProfileUiCommand(completion)) {
            uiMessage_="CHANGES SAVED | REOPEN THE PAGE";continue;
        }
        if(!completion.succeeded)failedProfileUiContinuation_=continuation;
        else failedProfileUiContinuation_={};
        continuation(completion);
        if(!completion.succeeded)quitAfterProfileUi_=false;
    }
    if(quitAfterProfileUi_ && !profileUiBusy()){quitAfterProfileUi_=false;requestQuitAfterInventory();}
}

bool App::retryPendingProfileUi()
{
    if(gameSession_.baseDefenseNeedsCheckpointReload()) {
        // Invalid simulation is recovered from the last durable checkpoint;
        // it must never become the candidate of an ordinary writer retry.
        const bool restored=gameSession_.retryBaseDefenseSave();
        uiMessage_=gameSession_.persistenceMessage();
        if(restored)failedProfileUiContinuation_={};
        return true;
    }
    const auto submission=gameSession_.retryProfileUiCommit();
    if(submission.accepted) {
        auto continuation=std::move(failedProfileUiContinuation_);failedProfileUiContinuation_={};
        if(!continuation)continuation=[this](const ProfileUiCompletion &completion) {
            uiMessage_=completion.succeeded?"PROFILE SAVE CONFIRMED":completion.message;
        };
        return trackProfileUiSubmission(submission,std::move(continuation));
    }
    uiMessage_=submission.message;return true;
}

void App::requestQuitAfterInventory()
{
    if(profileUiBusy()){quitAfterProfileUi_=true;return;}
    if(pendingInventoryBarrierAction_) {
        pendingInventoryBarrierAction_=[this]{requestQuitAfterInventory();};return;
    }
    if (gameSession_.developerLightingPreset()) {
        if (gameFlow_.leaveDeveloperRange()) running_ = false;
        return;
    }
    if(gameFlow_.state()==GameFlowState::MainMenu){running_=false;return;}
    if(gameSession_.developerRangeActive())static_cast<void>(gameFlow_.leaveDeveloperRange());
    trackProfileUiSubmission(gameFlow_.requestWorldDurabilityBarrier(),[this](const ProfileUiCompletion &completion) {
        if(completion.succeeded)running_=false;else uiMessage_=completion.message;
    });
}


void App::executeProfileDrop(const ProfileDropRequest &request, bool inRaid)
{
    if (inRaid && !gameSession_.raidSearchKnown(request.source.instanceId)) return;
    const bool inventoryMove=std::holds_alternative<EquipmentSlotTarget>(request.target) ||
        (std::holds_alternative<StoredCellTarget>(request.target) &&
         !std::holds_alternative<InstalledMagazineLocation>(request.source.location));
    if(!inventoryMove && deferInventoryBarrier([this,request,inRaid] {
        auto current=request;
        if (!std::holds_alternative<WeaponComponentDropTarget>(current.target))
            current.source.expectedRevision = gameSession_.profileForInventoryPresentation().revision;
        executeProfileDrop(current,inRaid);
    }))return;
    const ProfileState &profile = gameSession_.profileForInventoryPresentation();
    if (inRaid && raidSceneContainerRoot(profile, request.source.instanceId) &&
        !std::holds_alternative<StoredCellTarget>(request.target) && !std::holds_alternative<EquipmentSlotTarget>(request.target))
    {
        uiMessage_ = "MOVE ITEM TO CARRIED INVENTORY FIRST";
        gameAudio_.play(SoundEventId::UiDeny);
        return;
    }
    if (!profileDragSourceMatches(profile, request.source))
    {
        uiMessage_ = "INVENTORY CHANGED - TRY AGAIN";
        gameAudio_.play(SoundEventId::UiDeny);
        return;
    }

    if (const auto *mount = std::get_if<WeaponComponentDropTarget>(&request.target))
    {
        const auto command = dragMountCommand(profile, mount->weaponAssetId, request.source.instanceId, carriedGearOnly(&gameFlow_.baseWorld(), gameSession_.alphaRaidActive()));
        if (!command) {
            uiMessage_ = "配件与枪械不兼容";
            gameAudio_.play(SoundEventId::UiDeny);
            return;
        }
        const auto plan = queryWeaponComponentChange(profile, publishedContentRegistry(), *command);
        if (!plan.canCommit) {
            uiMessage_ = plan.message;
            gameAudio_.play(SoundEventId::UiDeny);
            return;
        }
        submitProfileUi<InventoryReceipt>(*command, nextProfileTransactionId("drag-mount"),
            [this](const auto &receipt) {
                dragComponentPlan_.reset();
                uiMessage_ = receipt.succeeded ? "配件已安装" : receipt.message;
                gameAudio_.play(receipt.succeeded ? SoundEventId::UiConfirm : SoundEventId::UiDeny);
            });
        return;
    }

    std::visit(
        [&](const auto &target)
        {
            using Target = std::decay_t<decltype(target)>;
            if constexpr (std::is_same_v<Target, StoredCellTarget>)
            {
                if (inRaid &&
                    target.location.container.kind == ProfileContainerKind::Stash)
                {
                    uiMessage_ = "BLOCKED";
                    gameAudio_.play(SoundEventId::UiDeny);
                    return;
                }
                if (std::holds_alternative<InstalledMagazineLocation>(
                        request.source.location))
                {
                    if (!inRaid && openedBaseGroundContainerId_.has_value())
                    {
                        uiMessage_ =
                            "UNINSTALL MAGAZINE TO CARRIED INVENTORY FIRST";
                        gameAudio_.play(SoundEventId::UiDeny);
                        return;
                    }
                    const auto installed = std::get<InstalledMagazineLocation>(
                        request.source.location);
                    submitWeaponAmmoUi(UninstallMagazineCommand{installed.weaponAssetId,target.location,request.source.orientation},
                        nextProfileTransactionId(inRaid?"raid-uninstall":"base-uninstall"),[this](const auto &receipt) {
                            uiMessage_=receipt.succeeded?"MAGAZINE UNINSTALLED":receipt.message;
                        });
                    return;
                }
                const InventoryCommand command = InventoryMoveCommand{
                    request.source.instanceId,
                    request.source.quantity,
                    target.location,
                    request.source.orientation};
                const std::string transactionId = nextProfileTransactionId(
                    inRaid ? "raid-move" : "base-move");
                submitInventoryUi(command, transactionId, inRaid,
                    "INVENTORY UPDATED", SoundEventId::InventoryMoveOrPlace);
            }
            else if constexpr (std::is_same_v<Target, EquipmentSlotTarget>)
            {
                const InventoryCommand command = InventoryEquipCommand{
                    request.source.instanceId,
                    target.slot};
                const std::string transactionId = nextProfileTransactionId(
                    inRaid ? "raid-equip" : "base-equip");
                submitInventoryUi(command, transactionId, inRaid,
                    "EQUIPMENT UPDATED", SoundEventId::InventoryEquip);
            }
            else if constexpr (std::is_same_v<Target, MagazineLoadTarget>)
            {
                if (gameSession_.playerGameplayContext().available)
                {
                    if (gameSession_.startAlphaLoadMagazine(
                            request.source.instanceId,
                            target.magazineAssetId,
                            request.source.quantity))
                    {
                        uiMessage_ = "MAGAZINE PACKING STARTED";
                        closeInventory();
                    }
                    else
                    {
                        uiMessage_ = "AMMUNITION CANNOT BE LOADED";
                        gameAudio_.play(SoundEventId::UiDeny);
                    }
                    return;
                }
                submitWeaponAmmoUi(LoadMagazineCommand{target.magazineAssetId,request.source.instanceId,request.source.quantity},
                    nextProfileTransactionId("base-load"),[this](const auto &receipt){uiMessage_=receipt.succeeded?"MAGAZINE LOADED":receipt.message;});
            }
            else if constexpr (std::is_same_v<Target, WeaponInstallTarget>)
            {
                if (gameSession_.playerGameplayContext().available)
                {
                    if (gameSession_.startAlphaReload(
                            target.weaponAssetId,
                            request.source.instanceId))
                    {
                        uiMessage_ = "RELOAD STARTED (2 SEC)";
                        closeInventory();
                    }
                    else
                    {
                        uiMessage_ = "MAGAZINE CANNOT BE INSTALLED";
                        gameAudio_.play(SoundEventId::UiDeny);
                    }
                    return;
                }
                submitWeaponAmmoUi(InstallMagazineCommand{target.weaponAssetId,request.source.instanceId},
                    nextProfileTransactionId("base-install"),[this](const auto &receipt){uiMessage_=receipt.succeeded?"MAGAZINE INSTALLED":receipt.message;});
            }
            else if constexpr (
                std::is_same_v<Target, WeaponMaintenanceTarget>)
            {
                if (gameSession_.playerGameplayContext().available)
                {
                    if (gameSession_.startAlphaWeaponMaintenance(
                            request.source.instanceId,
                            target.weaponAssetId))
                    {
                        uiMessage_ = "WEAPON MAINTENANCE STARTED (8 SEC)";
                        closeInventory();
                    }
                    else
                    {
                        uiMessage_ = "WEAPON CANNOT BE MAINTAINED";
                    }
                    return;
                }
                submitProfileUi<WeaponMaintenanceReceipt>(WeaponMaintenanceCommand{request.source.instanceId,target.weaponAssetId},
                    nextProfileTransactionId("base-weapon-maintenance"),[this](const auto &receipt) {
                        uiMessage_=receipt.succeeded?fmt::format("WEAPON RESTORED {:.2f}",receipt.restoredDurabilityCenti/100.0F):receipt.message;
                    });
            }
            else if constexpr (
                std::is_same_v<Target, ArmorMaintenanceTarget>)
            {
                if (gameSession_.playerGameplayContext().available)
                {
                    if (gameSession_.startAlphaArmorMaintenance(
                            request.source.instanceId,
                            target.armorAssetId))
                    {
                        uiMessage_ = "ARMOR REPAIR STARTED (6 SEC)";
                        closeInventory();
                    }
                    else
                    {
                        uiMessage_ = "ARMOR CANNOT BE REPAIRED";
                    }
                    return;
                }
                submitProfileUi<ArmorMaintenanceReceipt>(ArmorMaintenanceCommand{request.source.instanceId,target.armorAssetId},
                    nextProfileTransactionId("base-armor-maintenance"),[this](const auto &receipt) {
                        uiMessage_=receipt.succeeded?fmt::format("ARMOR RESTORED {} | MAX {}",receipt.restoredDurability,receipt.currentMaximumAfter):receipt.message;
                    });
            }
            else
            {
                if (inRaid)
                {
                    uiMessage_ = "BASE GROUND IS NOT AVAILABLE IN RAID";
                    gameAudio_.play(SoundEventId::UiDeny);
                    return;
                }
                const AssetRecord *sourceAsset = profile.assets.find(
                    request.source.instanceId);
                if (sourceAsset == nullptr)
                {
                    uiMessage_ = "ASSET NO LONGER EXISTS";
                    return;
                }
                const ItemDefinition &definition =
                    publishedContentRegistry().item(
                        sourceAsset->definitionId);
                if (definition.basePlacement.has_value())
                {
                    startBasePlacement(
                        request.source.instanceId,
                        BasePlacementState::Mode::PlaceOwned,
                        false);
                    return;
                }
                trackProfileUiResult<BaseGroundReceipt>(gameFlow_.requestBaseWorldUiCommand(
                    BaseUiDropAsset{request.source.instanceId,request.source.quantity,request.source.orientation,std::nullopt},
                    nextProfileTransactionId("base-ground-drop")),[this](const auto &receipt){
                        uiMessage_=receipt.succeeded?"ITEM PLACED ON BASE GROUND":receipt.message;
                        gameAudio_.play(receipt.succeeded?SoundEventId::InventoryMoveOrPlace:SoundEventId::UiDeny);
                    });
            }
        },
        request.target);
}

void App::executeProfileContextAction(AssetInstanceId id, bool inRaid)
{
    if(deferInventoryBarrier([this,id,inRaid]{executeProfileContextAction(id,inRaid);}))return;
    const AssetRecord *asset = gameSession_.profile().assets.find(id);
    if (asset == nullptr)
    {
        uiMessage_ = "ASSET NO LONGER EXISTS";
        return;
    }
    if (!inRaid && townNutrition(asset->definitionId.value()).usable())
    {
        submitProfileUi<InventoryReceipt>(ProfileUiTownProvisionCommand{id},
            nextProfileTransactionId("town-provision"),
            [this,def=asset->definitionId](const auto &receipt) {
                uiMessage_=receipt.message;
                if (!receipt.succeeded || receipt.alreadyCommitted) return;
                if (def.value()=="item.loot.canned_meal") gameAudio_.survival().play("eat_can");
                else if (def.value()=="item.loot.sealed_water") gameAudio_.survival().play("drink_water");
                else if (def.value()=="item.loot.cola_basic") gameAudio_.survival().play("drink_cola");
            });
        return;
    }
    const ItemCategory category = publishedContentRegistry()
        .item(asset->definitionId).category;
    const bool unload = category == ItemCategory::Magazine ||
        (category == ItemCategory::Weapon &&
         queryProfileContextAction(gameSession_.profile(), publishedContentRegistry(), id, inRaid) ==
            ProfileContextActionKind::UnloadMagazine);
    const auto context = gameSession_.playerGameplayContext();
    // The existing Base transaction is for a magazine stored in the accessible
    // warehouse. Carried magazines keep their interruption and timing rules.
    const bool unloadToStash = !inRaid && unload &&
        !openedBaseGroundContainerId_ && !gameSession_.playerActionState().active() &&
        canUnloadStashMagazine(gameSession_.profile(), *asset, context, profileStashInteractive());
    if (context.available && !unloadToStash)
    {
        if (unload)
        {
            if (gameSession_.startAlphaUnloadMagazine(id))
            {
                uiMessage_ = "MAGAZINE UNLOAD STARTED (3 SEC)";
                closeInventory();
            }
            else
            {
                uiMessage_ = "MAGAZINE EMPTY OR NO CARRIED SPACE";
            }
        }
        else if (category == ItemCategory::Weapon)
        {
            if (gameSession_.startAlphaChamber(id))
            {
                uiMessage_ = "CHAMBERING";
                closeInventory();
            }
            else
            {
                uiMessage_ = "WEAPON CANNOT BE CHAMBERED";
            }
        }
        else if (category == ItemCategory::Medical && gameSession_.startAlphaMedical(id))
        {
            uiMessage_ = "MEDICAL ACTION STARTED";
            closeInventory();
        }
        else
        {
            uiMessage_ = "MEDICAL ITEM CANNOT BE USED";
        }
        return;
    }
    if(unload)
        submitWeaponAmmoUi(UnloadMagazineCommand{id,ProfileContainerId::stash()},nextProfileTransactionId("base-unload"),
            [this](const auto &receipt){uiMessage_=receipt.succeeded?"MAGAZINE UNLOADED":receipt.message;});
    else if(category==ItemCategory::Medical)
        submitProfileUi<MedicalUseReceipt>(ProfileUiBaseMedicalCommand{id},nextProfileTransactionId("base-medical"),
            [this](const auto &receipt){uiMessage_=receipt.succeeded?(receipt.healedAmount>0?fmt::format("HEALED {} HP",receipt.healedAmount):"MEDICAL EFFECT APPLIED"):receipt.message;});
    else if(category==ItemCategory::Weapon)
        submitWeaponAmmoUi(ChamberWeaponCommand{id},nextProfileTransactionId("base-chamber"),
            [this](const auto &receipt){uiMessage_=receipt.succeeded?"WEAPON CHAMBERED":receipt.message;});
}
