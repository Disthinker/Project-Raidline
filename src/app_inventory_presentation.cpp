#include "app.h"
#include "app_view_support.h"
#include "app_inventory_layout.h"
#include "ui_field_canvas.h"
#include "ui_pixel_font.h"
#include "content_registry.h"
#include "developer_range_panel.h"
#include "profile_container_presentation.h"
#include "raid_tactical_map_presentation.h"
#include <fmt/core.h>
#include <algorithm>
#include <cmath>
#include <iterator>
#include <optional>
#include <variant>
#include <string>

using namespace raidline::view;

namespace
{
SDL_FRect personalInventoryTabRect(int tab)
{
    return {42.0F + tab * 192.0F, 94, 184, 32};
}
SDL_FRect inventoryCompartmentRect(const UiFieldCanvas *canvas) {
    return canvas ? canvas->bounds("tab-returns") : SDL_FRect{1004, 64, 136, 24};
}
SDL_FRect inventoryPageStatusRect(const UiFieldCanvas *canvas) {
    return canvas ? canvas->bounds("page-status") : SDL_FRect{880,94,188,26};
}
SDL_FRect inventoryPreviousPageRect(const UiFieldCanvas *canvas = nullptr) {
    return canvas ? canvas->bounds("page-prev") : SDL_FRect{808, 94, 64, 26};
}
SDL_FRect inventoryNextPageRect(const UiFieldCanvas *canvas = nullptr) {
    return canvas ? canvas->bounds("page-next") : SDL_FRect{1192, 94, 64, 26};
}
SDL_FRect inventoryReturnsRect(const UiFieldCanvas *canvas = nullptr) {
    return canvas ? canvas->bounds("tab-returns") : SDL_FRect{1004, 64, 120, 24};
}
SDL_FRect inventoryLegacyOverflowRect(const UiFieldCanvas *canvas = nullptr) {
    return canvas ? canvas->bounds("tab-legacy") : SDL_FRect{1132, 64, 124, 24};
}
SDL_FRect inventoryLocateRect(const UiFieldCanvas *canvas = nullptr) {
    return canvas ? canvas->bounds("locate") : SDL_FRect{808, 602, 448, 26};
}
SDL_FRect inventoryReturnViewRect(const UiFieldCanvas *canvas = nullptr) {
    return canvas ? canvas->bounds("return-view") : SDL_FRect{1080, 94, 104, 26};
}
} // namespace

void App::locateProfileInventoryAsset(AssetInstanceId id, bool includeStash,
                                      std::optional<AssetInstanceId> external)
{
    const auto &profile = gameSession_.profileForInventoryPresentation();
    const auto *asset = profile.assets.find(id);
    if (!asset)
        return;
    const auto *stored = std::get_if<StoredAssetLocation>(&asset->location);
    if (!stored)
        return;
    const auto metrics = carriedMetrics(activeProfileCanvas());
    for(const auto &grid:layoutProfileCarriedGrids(profile,publishedContentRegistry(),0,metrics))
        if(grid.container==stored->container) {
            const auto f=inventoryFootprint(publishedContentRegistry().item(asset->definitionId),asset->orientation);
            const float top=grid.bounds.y+stored->origin.y*grid.cellSize;
            const float bottom=top+f.height*grid.cellSize;
            const float clipBottom=metrics.clip.y+metrics.clip.height;
            if(top-profilePresentation_.chestScroll<metrics.clip.y)profilePresentation_.chestScroll=static_cast<int>(std::floor(top-metrics.clip.y));
            else if(bottom-profilePresentation_.chestScroll>clipBottom)profilePresentation_.chestScroll=static_cast<int>(std::ceil(bottom-clipBottom));
            profilePresentation_.chestScroll=std::clamp(profilePresentation_.chestScroll,0,maximumProfileCarriedScroll(profile,publishedContentRegistry(),metrics));
            clearProfileItemContext();return;
        }
    for (const auto &view : profileGridViews(profile, includeStash, external,
                                             &profilePresentation_, activeProfileCanvas()))
    {
        if (view.container != stored->container || !view.viewport)
            continue;
        auto viewport = *view.viewport;
        const auto footprint = inventoryFootprint(
            publishedContentRegistry().item(asset->definitionId),
            asset->orientation);
        const auto bounds = viewport.bounds(stored->origin, footprint);
        const auto clip = viewport.clip();
        if (bounds.x >= clip.x && bounds.y >= clip.y &&
            bounds.x + bounds.width <= clip.x + clip.width &&
            bounds.y + bounds.height <= clip.y + clip.height)
            return;
        if (viewport.isolatedPages)
            profilePresentation_.returnContainer.reset();
        else
        {
            profilePresentation_.returnContainer = view.container;
            profilePresentation_.returnOrigin = viewport.origin;
        }
        viewport.reveal(stored->origin, footprint);
        profilePresentation_.remember(view.container, viewport.origin);
        clearProfileItemContext();
        return;
    }
}

void App::describeProfileInventoryDestination(AssetInstanceId id,
                                              StoredAssetLocation location)
{
    const auto &profile = gameSession_.profileForInventoryPresentation();
    const auto *asset = profile.assets.find(id);
    if (asset)
    {
        if (const auto *stored =
                std::get_if<StoredAssetLocation>(&asset->location))
            location = *stored;
    }
    else if (const auto target =
                 profileAssetAtCell(profile, publishedContentRegistry(),
                                    location.container, location.origin))
        id = *target;
    else
        return;
    profilePresentation_.locateAsset = id;
    const auto size = profileContainerSize(profile, publishedContentRegistry(),
                                           location.container);
    const bool personal =
        location.container.kind == ProfileContainerKind::AssetCompartment &&
        (equippedAsset(profile, EquipmentSlotKind::ChestRig) ==
             location.container.ownerAssetId ||
         equippedAsset(profile, EquipmentSlotKind::Backpack) ==
             location.container.ownerAssetId);
    const auto window=personal?size:wholeItemWindow(profile,publishedContentRegistry(),location.container);
    const int page=location.origin.y/window.height*((size.width+window.width-1)/window.width)+
        location.origin.x/window.width+1;
    const char *container =
        location.container.kind == ProfileContainerKind::Stash ? "STASH"
        : location.container.kind == ProfileContainerKind::LegacyOverflow
            ? "LEGACY ITEMS"
        : location.container.kind == ProfileContainerKind::BaseIntake
            ? "UNASSIGNED RETURNS"
        : equippedAsset(profile, EquipmentSlotKind::Backpack) ==
                location.container.ownerAssetId
            ? "BACKPACK"
        : equippedAsset(profile, EquipmentSlotKind::ChestRig) ==
                location.container.ownerAssetId
            ? "CHEST RIG"
            : "COMPARTMENT";
    uiMessage_ = fmt::format("{} | PAGE {} | LOCATE", container, page);
}

bool App::handleProfilePresentationEvent(
    const InventoryUiEvent &event, bool includeStash,
    std::optional<AssetInstanceId> external)
{
    const auto &profile = gameSession_.profileForInventoryPresentation();
    const auto *canvas = activeProfileCanvas();
    const auto *pointer = std::get_if<InventoryPointerEvent>(&event);
    const auto *navigation = std::get_if<InventoryNavigationEvent>(&event);
    if (pointer)
        profilePresentationPointer_ = pointer->position;
    if (navigation)
        profilePresentationPointer_ = navigation->position;
    const bool press =
        pointer && pointer->type == InventoryPointerEventType::LeftButtonDown;
    const auto point = profilePresentationPointer_;
    const auto refresh = [&]
    {
        clearProfileItemContext();
        const auto visual = profileInventoryInteraction_.activeDragVisual();
        const GridPosition offset =
            visual ? GridPosition{static_cast<int>(visual->grabOffsetInCells.x),
                                  static_cast<int>(visual->grabOffsetInCells.y)}
                   : GridPosition{};
        const auto source = profileInventoryInteraction_.source();
        const bool raid = gameFlow_.state() == GameFlowState::Raid;
        profileInventoryInteraction_.updatePointerPosition(
            point,
            profileDropTargetAt(
                profile, point, includeStash, !raid && !external, offset,
                source ? std::optional<AssetInstanceId>{source->instanceId}
                       : std::nullopt,
                external, &profilePresentation_, activeProfileCanvas(),
                raid && external ? &gameSession_ : nullptr,
                visual ? std::optional{visual->footprint} : std::nullopt));
    };
    if (press && !profileInventoryInteraction_.pointerGestureActive())
    {
        if (includeStash && contains(inventoryReturnsRect(canvas), point) &&
            !assetsInContainer(profile, ProfileContainerId::baseIntake())
                 .empty())
        {
            profilePresentation_.legacyOverflow = false;
            profilePresentation_.returns = !profilePresentation_.returns;
            refresh();
            return true;
        }
        if (includeStash && contains(inventoryLegacyOverflowRect(canvas), point) &&
            !assetsInContainer(profile, ProfileContainerId::legacyOverflow())
                 .empty())
        {
            profilePresentation_.returns = false;
            profilePresentation_.legacyOverflow =
                !profilePresentation_.legacyOverflow;
            refresh();
            return true;
        }
        if (external && contains(inventoryCompartmentRect(canvas), point))
            if (const auto *owner = profile.assets.find(*external))
            {
                const auto count = publishedContentRegistry()
                                       .item(owner->definitionId)
                                       .containerCompartments.size();
                if (count > 1)
                {
                    profilePresentation_.externalCompartment =
                        (profilePresentation_.externalCompartment + 1) % count;
                    refresh();
                    return true;
                }
            }
        if ((includeStash || external) && profilePresentation_.returnContainer &&
            contains(inventoryReturnViewRect(canvas), point))
        {
            profilePresentation_.remember(*profilePresentation_.returnContainer,
                                          profilePresentation_.returnOrigin);
            profilePresentation_.returnContainer.reset();
            refresh();
            return true;
        }
        if ((includeStash || external) && profilePresentation_.locateAsset &&
            contains(inventoryLocateRect(canvas), point))
        {
            const auto id = *profilePresentation_.locateAsset;
            if (const auto *asset = profile.assets.find(id))
                if (const auto *stored =
                        std::get_if<StoredAssetLocation>(&asset->location))
                {
                    const auto container = stored->container;
                    if (container.kind == ProfileContainerKind::Stash ||
                        container.kind == ProfileContainerKind::BaseIntake ||
                        container.kind == ProfileContainerKind::LegacyOverflow)
                    {
                        if (!includeStash)
                            return true;
                        profilePresentation_.returns =
                            container.kind == ProfileContainerKind::BaseIntake;
                        profilePresentation_.legacyOverflow =
                            container.kind == ProfileContainerKind::LegacyOverflow;
                    }
                    else if (external == container.ownerAssetId)
                        profilePresentation_.externalCompartment = container.compartmentIndex;
                    else if(equippedAsset(profile,EquipmentSlotKind::Backpack)!=container.ownerAssetId &&
                            equippedAsset(profile,EquipmentSlotKind::ChestRig)!=container.ownerAssetId)
                        return true;
                    locateProfileInventoryAsset(id, includeStash, external);
                    refresh();
                    return true;
                }
            profilePresentation_.locateAsset.reset();
            return true;
        }
    }
    const auto views = profileGridViews(profile, includeStash, external,
                                        &profilePresentation_, activeProfileCanvas());
    for (const auto &view : views)
        if (view.clip && contains(*view.clip, point))
        {
            profilePresentation_.lastTarget = view.container;
            break;
        }
    int pageDelta = navigation ? navigation->pageDelta : 0;
    const bool restorePage = press && (includeStash || external) &&
                             contains(inventoryPageStatusRect(canvas), point);
    if (press && (includeStash || external))
    {
        if (contains(inventoryPreviousPageRect(canvas), point))
            pageDelta = -1;
        if (contains(inventoryNextPageRect(canvas), point))
            pageDelta = 1;
        // Explicit page buttons select the external/right side.
        if (pageDelta || restorePage)
            for (const auto &v : views)
                if (v.rightPanel)
                    profilePresentation_.lastTarget = v.container;
    }
    if (canvas && !includeStash && !external && pageDelta) return true;
    if (canvas && pageDelta)
        for (const auto &view : views)
            if (view.rightPanel) profilePresentation_.lastTarget = view.container;
    if (!navigation && !pageDelta && !restorePage)
        return false;
    const auto metrics=carriedMetrics(canvas);
    if (navigation && !navigation->pageDelta && metrics.clip.contains(point))
    {
        profilePresentation_.chestScroll = std::clamp(
            profilePresentation_.chestScroll + navigation->rows * static_cast<int>(metrics.bagCell),
            0,maximumProfileCarriedScroll(profile,publishedContentRegistry(),metrics));
        refresh();
        return true;
    }
    const ProfileGridView *selected = nullptr;
    for (const auto &view : views)
        if (profilePresentation_.lastTarget == view.container)
            selected = &view;
    if (!selected)
        for (const auto &view : views)
            if (view.rightPanel)
            {
                selected = &view;
                break;
            }
    if (selected && selected->viewport)
    {
        auto viewport = *selected->viewport;
        if (pageDelta || restorePage)
            viewport.selectPage(viewport.page() + pageDelta);
        else if (viewport.isolatedPages && selected->container.kind!=ProfileContainerKind::Stash) {
            const auto step=navigation->columns!=0?navigation->columns:navigation->rows;
            viewport.selectPage(viewport.page()+(step>0?1:step<0?-1:0));
        } else
            viewport.pan(navigation->columns, navigation->rows);
        profilePresentation_.remember(selected->container, viewport.origin);
        profilePresentation_.returnContainer.reset();
        refresh();
    }
    return true;
}

void App::updateProfilePresentationHover(float deltaTime)
{
    const bool warehouse = profileStashInteractive();
    if ((!inventoryOverlayState_.isOpen() && !warehouse) || inventoryWeaponComponentsOpen_ ||
        profileDetailsAsset_ ||
        !profileInventoryInteraction_.activeDragVisual())
    {
        profileHoverTab_ = -1;
        profileHoverSeconds_ = 0;
        return;
    }
    int tab = -1;
    const auto *canvas = activeProfileCanvas();
    const bool raid = gameFlow_.state() == GameFlowState::Raid;
    const auto external =
        raid ? openedRaidSceneContainerId_ : openedBaseGroundContainerId_;
    if (warehouse &&
        contains(inventoryReturnsRect(canvas), profilePresentationPointer_) &&
        !assetsInContainer(gameSession_.profileForInventoryPresentation(), ProfileContainerId::baseIntake()).empty())
        tab = 3;
    if (warehouse &&
        contains(inventoryLegacyOverflowRect(canvas), profilePresentationPointer_) &&
        !assetsInContainer(gameSession_.profileForInventoryPresentation(), ProfileContainerId::legacyOverflow()).empty())
        tab = 5;
    if (external &&
        contains(inventoryCompartmentRect(canvas), profilePresentationPointer_))
        if (const auto *owner = gameSession_.profileForInventoryPresentation().assets.find(*external);
            owner && publishedContentRegistry()
                             .item(owner->definitionId)
                             .containerCompartments.size() > 1)
            tab = 4;
    if (tab < 0 ||
        (tab < 3 && tab == static_cast<int>(profilePresentation_.tab)))
    {
        profileHoverTab_ = -1;
        profileHoverSeconds_ = 0;
        return;
    }
    if (profileHoverTab_ != tab)
    {
        profileHoverTab_ = tab;
        profileHoverSeconds_ = 0;
    }
    if (profileHoverSeconds_ < 0)
        return;
    profileHoverSeconds_ += std::max(0.0F, deltaTime);
    if (profileHoverSeconds_ >= 0.35F)
    {
        if (tab < 3)
            profilePresentation_.tab = static_cast<ProfileInventoryTab>(tab);
        else if (tab == 3)
        {
            profilePresentation_.legacyOverflow = false;
            profilePresentation_.returns = !profilePresentation_.returns;
        }
        else if (tab == 5)
        {
            profilePresentation_.returns = false;
            profilePresentation_.legacyOverflow =
                !profilePresentation_.legacyOverflow;
        }
        else if (external)
        {
            const auto *owner = gameSession_.profileForInventoryPresentation().assets.find(*external);
            const auto count = publishedContentRegistry()
                                   .item(owner->definitionId)
                                   .containerCompartments.size();
            profilePresentation_.externalCompartment =
                (profilePresentation_.externalCompartment + 1) % count;
        }
        profileHoverSeconds_ = -1; // One switch per hover; leaving re-arms it.
        clearProfileItemContext();
        handleProfileInventoryUiEvent(
            InventoryPointerEvent{InventoryPointerEventType::Motion,
                                  profilePresentationPointer_},
            raid);
    }
}

void App::renderFieldKitToolbar(const ProfileInventoryViewport &view, bool hasReturns, bool hasLegacy)
{
    const auto *canvas = fieldKit_.get();
    const bool english = uiTextRenderer_.language() == UiLanguage::English;
    const auto button = [&](SDL_FRect rect, std::string_view label, bool enabled = true,
                            bool active = false, bool outline = true) {
        const bool hover = enabled && (profileStashInteractive() || raidFieldKitOpen()) && windowHasInputFocus_ &&
                           pointerWorldPosition_ && uiPointerInside_ && uiContains(rect,*pointerWorldPosition_);
        if (outline) {
            SDL_SetRenderDrawColor(renderer_,hover || active ? 98 : 56,hover || active ? 73 : 51,hover || active ? 56 : 45,255);
            SDL_RenderFillRect(renderer_,&rect);
            SDL_SetRenderDrawColor(renderer_,active ? 230 : 139,active ? 196 : 120,active ? 149 : 95,255);
            SDL_RenderRect(renderer_,&rect);
        }
        SDL_SetRenderDrawColor(renderer_,enabled ? 237 : 155,enabled ? 231 : 159,enabled ? 220 : 161,255);
        const int size=rect.w < 40 ? 17 : 13;
        uiTextRenderer_.renderBox(renderer_,{rect.x+2,rect.y+1,rect.w-4,rect.h-1},
                                  label,{size,UiTextAlign::Center,1});
    };
    const auto &page = fieldKitProjection_;
    if (page.external && page.compartmentCount > 1)
        button(inventoryCompartmentRect(canvas),
               fmt::format(fmt::runtime(english ? "Comp. {} / {}" : "分区 {} / {}"),
                           page.view.externalCompartment + 1, page.compartmentCount), true, true);
    if (hasReturns)
        button(inventoryReturnsRect(canvas), profilePresentation_.returns
            ? (english ? "Back to stash" : "返回仓储") : (english ? "Unassigned returns" : "待领取返还"),
            true,profilePresentation_.returns);
    if (hasLegacy)
        button(inventoryLegacyOverflowRect(canvas),profilePresentation_.legacyOverflow
            ? (english ? "Back to stash" : "返回仓储") : (english ? "Legacy · withdraw only" : "旧档待整理 · 只能取出"),
            true,profilePresentation_.legacyOverflow);
    button(inventoryPreviousPageRect(canvas),"<",view.page()>0);
    button(inventoryNextPageRect(canvas),">",view.page()+1<view.pageCount());
    const bool locating = !view.isolatedPages &&
        (view.origin.x % view.window.width != 0 || view.origin.y % view.window.height != 0);
    auto pageLabel = fmt::format("{} / {}",view.page()+1,view.pageCount());
    if (locating) pageLabel += english ? " · Restore page" : " · 回到整页";
    const auto status = inventoryPageStatusRect(canvas);
    button(status,pageLabel,true,locating,locating);
    if (!locating && !profilePresentation_.locateAsset && !profilePresentation_.returnContainer &&
        view.pageCount() > 1 && view.pageCount() <= 16) {
        const float start = status.x + (status.w - view.pageCount() * 14.f + 4.f) * .5f;
        for (int i = 0; i < view.pageCount(); ++i) {
            const bool active = i == view.page();
            SDL_SetRenderDrawColor(renderer_,active ? 198 : 101,active ? 96 : 88,active ? 77 : 72,255);
            const SDL_FRect mark{start + i*14.f, status.y+status.h+2.f, 10, 3};
            SDL_RenderFillRect(renderer_,&mark);
        }
    }
    if (!view.isolatedPages && profilePresentation_.returnContainer)
        button(inventoryReturnViewRect(canvas),english ? "Previous view" : "返回原视图");
    if (profilePresentation_.locateAsset)
        button(inventoryLocateRect(canvas),english ? "Locate item" : "定位物品");
}

void App::renderProfileInventoryToolbar(bool includeStash, bool inRaid,
                                        std::optional<AssetInstanceId> external)
{
    const auto &profile = gameSession_.profileForInventoryPresentation();
    if (includeStash && !inRaid &&
        !assetsInContainer(profile, ProfileContainerId::baseIntake()).empty())
        renderFoundationButton(
            3110, inventoryReturnsRect(),
            profilePresentation_.returns ? "STASH" : "UNASSIGNED RETURNS", true,
            false, profilePresentation_.returns);
    if (includeStash && !inRaid &&
        !assetsInContainer(profile, ProfileContainerId::legacyOverflow()).empty())
        renderFoundationButton(
            3112, inventoryLegacyOverflowRect(),
            profilePresentation_.legacyOverflow ? "RETURN TO STASH"
                                               : "LEGACY ITEMS",
            true, false, profilePresentation_.legacyOverflow,
            "LEGACY ITEMS (WITHDRAW ONLY)");
    if (external)
        if (const auto *owner = profile.assets.find(*external))
        {
            const auto count = publishedContentRegistry()
                                   .item(owner->definitionId)
                                   .containerCompartments.size();
            renderFoundationButton(
                3111, inventoryCompartmentRect(nullptr),
                fmt::format(fmt::runtime(uiTextRenderer_.language()==UiLanguage::English ? "COMP. {}/{}" : "COMPARTMENT {}/{}"),
                            profilePresentation_.externalCompartment + 1,
                            count),
                count > 1);
        }
    for (const auto &view : profileGridViews(profile, includeStash, external,
                                             &profilePresentation_))
    {
        if (!view.viewport || !view.clip || view.clip->x < 808)
            continue;
        const auto &v = *view.viewport;
        renderFoundationButton(3120, inventoryPreviousPageRect(), "‹",
                               v.page() > 0);
        renderFoundationButton(3121, inventoryNextPageRect(), "›",
                               v.page() + 1 < v.pageCount());
        const bool locating = !v.isolatedPages &&
                              (v.origin.x % v.window.width != 0 ||
                               v.origin.y % v.window.height != 0);
        const auto text =
            fmt::format("{} / {}{}", v.page() + 1, v.pageCount(),
                        locating ? " | LOCATING" : "");
        if (!v.isolatedPages)
            renderFoundationButton(3123, {880, 94, 188, 26}, "", true, false,
                                   locating, "RESTORE REGULAR PAGE");
        SDL_SetRenderDrawColor(renderer_, 235, 242, 240, 255);
        uiTextRenderer_.renderBox(renderer_, {886, 97, 176, 22}, text,
                                  {14, UiTextAlign::Center, 1});
        if (!v.isolatedPages &&
            profilePresentation_.returnContainer == view.container)
            renderFoundationButton(3122, inventoryReturnViewRect(),
                                   "RETURN TO PAGE");
    }
    if (profilePresentation_.locateAsset)
        renderFoundationButton(3130, inventoryLocateRect(),
                               uiMessage_.empty() ? "LOCATE ITEM" : uiMessage_);
    if (includeStash || external)
    {
        const bool warehouse = includeStash &&
            !(profilePresentation_.returns &&
              !assetsInContainer(profile, ProfileContainerId::baseIntake()).empty()) &&
            !(profilePresentation_.legacyOverflow &&
              !assetsInContainer(profile, ProfileContainerId::legacyOverflow()).empty());
        uiTextRenderer_.renderBox(
            renderer_, {808, 642, 448, 19},
            warehouse ? "PGUP / PGDN" : "WHEEL / PGUP / PGDN",
            {13, UiTextAlign::Left, 1});
    }
}

namespace {
struct ItemContextRenderState {
    SDL_Renderer *renderer;
    SDL_BlendMode blend{};
    Uint8 r{}, g{}, b{}, a{};
    float x{1}, y{1};
    bool clipped{};
    SDL_Rect clip{};
    explicit ItemContextRenderState(SDL_Renderer *value) : renderer(value) {
        SDL_GetRenderDrawBlendMode(renderer, &blend);
        SDL_GetRenderDrawColor(renderer, &r, &g, &b, &a);
        SDL_GetRenderScale(renderer, &x, &y);
        clipped = SDL_RenderClipEnabled(renderer);
        SDL_GetRenderClipRect(renderer, &clip);
    }
    ~ItemContextRenderState() {
        SDL_SetRenderScale(renderer, x, y);
        SDL_SetRenderClipRect(renderer, clipped ? &clip : nullptr);
        SDL_SetRenderDrawBlendMode(renderer, blend);
        SDL_SetRenderDrawColor(renderer, r, g, b, a);
    }
};
}

void App::clearProfileItemHover() noexcept {
    profileItemHover_ = {};
    profileItemHoverSource_.reset();
    profileItemLastPointer_.reset();
    profileItemView_.reset();
    profileItemProfile_.clear();
    profileItemCardValid_ = false;
}
void App::clearProfileItemContext() noexcept {
    fieldKitSelection_.reset();
    if (profileContextMenu_ && profileContextMenu_->press.held) {
        profileMenuReleaseGuard_ = true;
        input_.suppressPrimaryPointerUntilRelease();
    }
    profileContextMenu_.reset();
    clearProfileItemHover();
}
bool App::profileContextMenuValid(bool inRaid) const {
    if (!profileContextMenu_) return false;
    const auto &menu = *profileContextMenu_;
    const auto *asset = gameSession_.profileForInventoryPresentation().assets.find(menu.instanceId);
    return menu.inRaid == inRaid &&
        asset && asset->orientation == menu.source.orientation &&
        (!inRaid || gameSession_.raidSearchKnown(menu.instanceId)) &&
        menu.profileId == gameSession_.profileForInventoryPresentation().profileId &&
        menu.language == uiTextRenderer_.language() &&
        profileDragSourceMatches(gameSession_.profileForInventoryPresentation(), menu.source) &&
        windowHasInputFocus_ && uiPointerInside_;
}
void App::handleProfileContextMenuPointer(const InventoryPointerEvent &event,
                                         bool inRaid) {
    if (!profileContextMenuValid(inRaid)) {
        if (event.type == InventoryPointerEventType::LeftButtonDown)
            profileMenuReleaseGuard_ = true;
        if (event.type == InventoryPointerEventType::LeftButtonUp && profileContextMenu_)
            profileContextMenu_->press = {};
        clearProfileItemContext();
        if (event.type == InventoryPointerEventType::LeftButtonUp)
            profileMenuReleaseGuard_ = false;
        return;
    }
    const auto row = profileContextMenu_->layout.rowAt({event.position.x, event.position.y});
    const auto action = row ? std::optional{profileContextMenu_->actions[*row].id} : std::nullopt;
    if (event.type == InventoryPointerEventType::LeftButtonDown) {
        profileContextMenu_->press.down(action);
        input_.suppressPrimaryPointerUntilRelease();
        if (!action && !contains(profileContextMenu_->layout.panel, event.position))
            clearProfileItemContext();
    } else if (event.type == InventoryPointerEventType::LeftButtonUp) {
        handleProfileContextMenuClick(event.position, inRaid);
    }
}
void App::handleProfileContextMenuClick(MousePosition position, bool inRaid) {
    if (!profileContextMenuValid(inRaid)) {
        if (profileContextMenu_) profileContextMenu_->press = {};
        clearProfileItemContext(); profileMenuReleaseGuard_ = false; return;
    }
    const auto row = profileContextMenu_->layout.rowAt({position.x, position.y});
    const auto released = row ? std::optional{profileContextMenu_->actions[*row].id} : std::nullopt;
    const auto chosen = profileContextMenu_->press.up(released);
    if (!chosen) return;
    const AssetInstanceId id = profileContextMenu_->instanceId;
    const auto previewRevision = profileContextMenu_->source.expectedRevision;
    const auto sourcePoint = profileContextMenu_->position;
    const auto external = inRaid ? openedRaidSceneContainerId_ : openedBaseGroundContainerId_;
    const bool stash = !inRaid && profileStashInteractive();
    const auto hit = profileAssetHitAt(gameSession_.profileForInventoryPresentation(), sourcePoint, stash,
                                     external, &profilePresentation_, activeProfileCanvas(),
                                     inRaid && external ? &gameSession_ : nullptr);
    const auto actions = availableProfileItemActions(id, inRaid);
    const bool stillAvailable = hit && hit->asset && hit->asset->instanceId == id &&
        std::any_of(actions.begin(), actions.end(),
            [&](const auto &entry) { return entry.id == *chosen; });
    clearProfileItemContext();
    input_.suppressPrimaryPointerUntilRelease();
    if (!stillAvailable) { uiMessage_ = "ITEM ACTION NO LONGER AVAILABLE"; return; }
    profileInventoryInteraction_.reset();
    uiMessage_.clear();
    switch (*chosen) {
    case UiItemAction::WeaponDetails:
    case UiItemAction::MeleeDetails:
    case UiItemAction::DecoyDetails:
    case UiItemAction::HelmetDetails:
    case UiItemAction::NightVisionDetails:
    case UiItemAction::FreightKeyDetails:
        itemDetailsInteraction_ = {}; deviceBatteryDrag_.reset();
        profileDetailsAsset_ = id;
        return;
    case UiItemAction::ModifyWeapon: {
        const auto &profile = gameSession_.profileForInventoryPresentation();
        if (profile.activeBaseDefense) {
            uiMessage_ = "MODIFICATION REQUIRES BASE"; return;
        }
        if(deferInventoryBarrier([this,id]{
            if(openWeaponComponentsUi(id))inventoryWeaponComponentsOpen_=true;
            else uiMessage_="UNSUPPORTED WEAPON PLATFORM";
        }))return;
        if (!openWeaponComponentsUi(id)) { uiMessage_ = "UNSUPPORTED WEAPON PLATFORM"; return; }
        inventoryWeaponComponentsOpen_ = true;
        return;
    }
    case UiItemAction::UnloadMagazine:
    case UiItemAction::ConsumeProvision:
    case UiItemAction::UseMedical:
    case UiItemAction::ChamberRound:
        executeProfileContextAction(id, inRaid);
        return;
    case UiItemAction::CycleFireMode:
        cycleProfileFireMode(id);
        return;
    case UiItemAction::DropBackpack: {
        const auto result = gameSession_.dropRaidBackpack(id,
            {gameSession_.profile().revision, nextProfileTransactionId("drop-backpack")});
        uiMessage_ = result.succeeded ? "BACKPACK DROPPED" : result.message;
        return;
    }
    case UiItemAction::ReadCacheClue:
        static_cast<void>(gameSession_.readFieldCacheClue(id, previewRevision));
        uiMessage_ = gameSession_.persistenceMessage();
        return;
    }
}

void App::cycleProfileFireMode(AssetInstanceId id) {
        if(deferInventoryBarrier([this,id]{cycleProfileFireMode(id);}))return;
        const auto mode=gameSession_.weaponFireMode(id);
        const auto *asset=gameSession_.profile().assets.find(id);
        if(!mode || !asset)return;
        const auto &definition=publishedContentRegistry().item(asset->definitionId);
        if(!definition.weaponUse || definition.weaponUse->supportedFireModes.size()<2)return;
        const auto &modes=definition.weaponUse->supportedFireModes;
        const auto at=std::find(modes.begin(),modes.end(),*mode);
        if(at==modes.end())return;
        const auto next=std::next(at)==modes.end()?modes.front():*std::next(at);
        submitWeaponAmmoUi(SetWeaponFireModeCommand{id,next},nextProfileTransactionId("fire-mode"),[this,next](const auto &receipt) {
            uiMessage_=receipt.succeeded?
                std::string(uiTextRenderer_.language()==UiLanguage::SimplifiedChinese?"射击模式：":"FIRE MODE: ")+
                    std::string(uiWeaponFireModeName(next,uiTextRenderer_.language())):receipt.message;
        });
}

void App::updateProfileItemContext(float seconds) {
    if (fieldKitWasOpen_ && !fieldKitActive()) {
        fieldKitWasOpen_ = false;
        fieldKitSelection_.reset();
        fieldKitDetailId_ = 0;
        fieldKitDetailProgress_ = 0;
    }
    const bool raid = gameFlow_.state() == GameFlowState::Raid;
    const bool active = inventoryOverlayState_.isOpen() ||
        (gameFlow_.state() == GameFlowState::Base &&
         gameFlow_.activeBaseFacility() == BaseFacilityKind::Storage);
    if (!active || !windowHasInputFocus_ || !uiPointerInside_ || pauseMenu_.isOpen() ||
        inventoryWeaponComponentsOpen_ || profileDetailsAsset_ ||
        developerRangePanelOpen_ || developerWeaponPanelOpen_ || tacticalMapOpen_) {
        clearProfileItemContext();
        if ((!active && !uiPointerPressed_) || !windowHasInputFocus_ || !uiPointerInside_)
            profileMenuReleaseGuard_ = false;
        return;
    }
    if (profileContextMenu_) {
        if (!profileContextMenuValid(raid)) clearProfileItemContext();
        clearProfileItemHover();
        return;
    }
    if (profileInventoryInteraction_.pointerGestureActive() || profileMenuReleaseGuard_ ||
        !pointerWorldPosition_) { clearProfileItemHover(); return; }
    const auto &profile = gameSession_.profileForInventoryPresentation();
    const auto external = raid ? openedRaidSceneContainerId_ : openedBaseGroundContainerId_;
    const bool stash = !raid && profileStashInteractive();
    const bool contextChanged = !profileItemView_ ||
        !sameItemContextView(*profileItemView_, profilePresentation_) ||
        profileItemProfile_ != profile.profileId ||
        profileItemLanguage_ != uiTextRenderer_.language() ||
        profileItemExternal_ != external || profileItemIncludesStash_ != stash ||
        profileItemInRaid_ != raid;
    if (contextChanged) {
        clearProfileItemHover();
        profileItemView_ = profilePresentation_;
        profileItemProfile_ = profile.profileId;
        profileItemLanguage_ = uiTextRenderer_.language();
        profileItemExternal_ = external;
        profileItemIncludesStash_ = stash; profileItemInRaid_ = raid;
    }
    const auto point = *pointerWorldPosition_;
    const bool changed = !profileItemLastPointer_ ||
        profileItemLastPointer_->x != point.x || profileItemLastPointer_->y != point.y ||
        profileItemHitRevision_ != profile.revision;
    if (changed) {
        // Hit-test only on actual pointer/content/view changes. A stationary
        // hover does not rescan the warehouse or rebuild its information.
        const auto hit = profileAssetHitAt(profile, {point.x, point.y}, stash,
                                          external, &profilePresentation_, activeProfileCanvas(),
                                          raid && external ? &gameSession_ : nullptr);
        const auto id = hit && hit->asset ? hit->asset->instanceId : 0;
        if (id != profileItemHover_.instanceId ||
            (profileItemHoverSource_ && !profileDragSourceMatches(profile, *profileItemHoverSource_))) {
            profileItemHover_ = {};
            profileItemCardValid_ = false;
        }
        profileItemHover_.update(id, hit ? hit->bounds : SDL_FRect{}, 0);
        profileItemHoverSource_ = id ? std::optional{ProfileDragSource{
            id, profile.revision, hit->asset->location, 0, hit->asset->orientation}} : std::nullopt;
        profileItemLastPointer_ = point;
        profileItemHitRevision_ = profile.revision;
    }
    profileItemHover_.update(profileItemHover_.instanceId, profileItemHover_.anchor, seconds);
}

void App::renderProfileItemCard(bool includeStash, bool inRaid) {
    if (!renderer_ || !profileItemHover_.visible() || profileContextMenu_ ||
        !profileItemHoverSource_ ||
        !profileDragSourceMatches(gameSession_.profileForInventoryPresentation(), *profileItemHoverSource_)) return;
    const auto &profile = gameSession_.profileForInventoryPresentation();
    const auto *asset = profile.assets.find(profileItemHover_.instanceId);
    if (!asset || (inRaid && !gameSession_.raidSearchKnown(asset->instanceId))) return;
    if (!profileItemCardValid_ || profileItemCardRevision_ != profile.revision ||
        profileItemCardWeaponSlot_ != gameSession_.activeAlphaWeaponSlot()) {
        const auto &content = publishedContentRegistry();
        const auto &definition = content.item(asset->definitionId);
        const auto language = uiTextRenderer_.language();
        const auto summary = projectUiItemSummary(*asset, definition);
        auto supply = projectUiAmmoInspectionLines(profile, content, *asset, language);
        if (definition.weaponUse) {
            auto readiness = weaponSupplyTooltipLines(asset->instanceId, includeStash, inRaid);
            supply.insert(supply.end(), std::make_move_iterator(readiness.begin()),
                std::make_move_iterator(readiness.end()));
        }
        profileItemCard_ = layoutUiItemCard(profileItemHover_.anchor,
            definition.displayName, summary, supply, language,
            [&](auto text, int size) { return uiTextRenderer_.measure(text, size); });
        profileItemCardRevision_ = profile.revision;
        profileItemCardWeaponSlot_ = gameSession_.activeAlphaWeaponSlot();
        profileItemCardValid_ = true;
    }
    const ItemContextRenderState saved(renderer_);
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
    // Fade the surface only: text colour stays stable and its cached textures
    // do not get regenerated once per animation frame.
    SDL_SetRenderDrawColor(renderer_, 18, 24, 33,
        static_cast<Uint8>(210 + 40 * profileItemHover_.fade()));
    SDL_RenderFillRect(renderer_, &profileItemCard_.panel);
    SDL_SetRenderDrawColor(renderer_, 113, 191, 179, 255);
    SDL_RenderRect(renderer_, &profileItemCard_.panel);
    renderProfileAsset(*asset, profileItemCard_.image, 64, 255, false);
    for (std::size_t i = 0; i < profileItemCard_.text.size(); ++i) {
        const auto &block = profileItemCard_.text[i];
        SDL_SetRenderDrawColor(renderer_, i == 0 ? 232 : 200,
            i == 0 ? 237 : 211, i == 0 ? 242 : 220, 255);
        uiTextRenderer_.renderBox(renderer_, block.bounds, block.text,
                                  {block.size, UiTextAlign::Left, 0});
    }
}

void App::renderProfileContextMenu(bool inRaid) {
    if (!renderer_ || !profileContextMenu_) return;
    if (!profileContextMenuValid(inRaid)) { clearProfileItemContext(); return; }
    const ItemContextRenderState saved(renderer_);
    auto &menu = *profileContextMenu_;
    const auto row = menu.layout.rowAt({profilePresentationPointer_.x, profilePresentationPointer_.y});
    if (row != menu.hoveredRow) { menu.hoveredRow = row; menu.hoverStarted = uiClockSeconds_; }
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer_, 18, 24, 33, 250);
    SDL_RenderFillRect(renderer_, &menu.layout.panel);
    SDL_SetRenderDrawColor(renderer_, 62, 77, 94, 255);
    SDL_RenderRect(renderer_, &menu.layout.panel);
    SDL_SetRenderDrawColor(renderer_, 232, 237, 242, 255);
    uiTextRenderer_.renderBox(renderer_, menu.layout.title.bounds, menu.layout.title.text,
                              {18, UiTextAlign::Left, 0});
    for (std::size_t i = 0; i < menu.layout.rows.size(); ++i) {
        const auto &block = menu.layout.rows[i];
        const bool hovered = row == i;
        const bool pressed = menu.press.held && menu.press.action == menu.actions[i].id;
        const float amount = hovered ? uiHoverAmount(uiClockSeconds_ - menu.hoverStarted) : 0;
        SDL_SetRenderDrawColor(renderer_, pressed ? 25 : static_cast<Uint8>(37 + 12 * amount),
            pressed ? 36 : static_cast<Uint8>(50 + 15 * amount),
            pressed ? 46 : static_cast<Uint8>(65 + 17 * amount), 255);
        SDL_RenderFillRect(renderer_, &block.bounds);
        if (hovered) {
            SDL_SetRenderDrawColor(renderer_, 113, 191, 179, 255);
            SDL_RenderRect(renderer_, &block.bounds);
        }
        SDL_SetRenderDrawColor(renderer_, 232, 237, 242, 255);
        const float zoom = 1 + .025F * amount;
        SDL_SetRenderScale(renderer_, saved.x * zoom, saved.y * zoom);
        uiTextRenderer_.renderBox(renderer_,
            {(block.bounds.x + 12) / zoom, (block.bounds.y + 8) / zoom,
             (block.bounds.w - 24) / zoom, (block.bounds.h - 16) / zoom},
            block.text, {18, UiTextAlign::Left, 0});
        SDL_SetRenderScale(renderer_, saved.x, saved.y);
    }
}

void App::handleProfileDetailsNavigation(const InventoryNavigationEvent &event)
{
    itemDetailsInteraction_.pressed.reset();
    itemDetailsInteraction_.held = false;
    deviceBatteryDrag_.reset();
    if (!profileDetailsAsset_) return;
    const auto model = projectUiItemDetails(gameSession_.profileForInventoryPresentation(), publishedContentRegistry(),
        *profileDetailsAsset_, uiTextRenderer_.language());
    if (!model) return;
    const auto area = model->kind == UiItemDetailsKind::Weapon && weaponDiagramAvailable()
        ? fieldKit_->bounds("w-feedback") : uiItemDetailsFeedback(model->kind);
    if (!uiContains(area, {event.position.x, event.position.y})) return;
    itemDetailsInteraction_.feedbackScroll = std::clamp(itemDetailsInteraction_.feedbackScroll + event.pageDelta * 3,
        0, itemDetailsInteraction_.feedbackMaximum);
}
