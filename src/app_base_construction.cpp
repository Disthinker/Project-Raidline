#include "app.h"
#include "app_view_support.h"
#include "app_inventory_layout.h"
#include "ui_field_canvas.h"
#include "ui_pixel_font.h"
#include "content_registry.h"
#include "developer_range_panel.h"
#include "base_build_catalog_presentation.h"
#include "base_facility_management.h"
#include "profile_container_presentation.h"
#include "raid_tactical_map_presentation.h"
#include <fmt/core.h>
#include <algorithm>
#include <cmath>
#include <optional>
#include <array>
#include <variant>
#include <string>

using namespace raidline::view;

namespace {
SDL_FRect baseBuildPurchaseTab() noexcept
{
    return SDL_FRect{88.0F, 608.0F, 126.0F, 34.0F};
}

SDL_FRect baseBuildOwnedTab() noexcept
{
    return SDL_FRect{224.0F, 608.0F, 126.0F, 34.0F};
}

SDL_FRect baseBuildCard(std::size_t index) noexcept
{
    return SDL_FRect{
        370.0F + static_cast<float>(index) * 168.0F,
        588.0F,
        158.0F,
        82.0F};
}

SDL_FRect baseBuildZoomResetButton() noexcept
{
    return SDL_FRect{1050.0F, 608.0F, 136.0F, 34.0F};
}

SDL_FRect baseBuildPreviousPageButton() noexcept
{
    return SDL_FRect{928.0F, 568.0F, 40.0F, 18.0F};
}

SDL_FRect baseBuildNextPageButton() noexcept
{
    return SDL_FRect{978.0F, 568.0F, 40.0F, 18.0F};
}

SDL_FRect baseOperationsOverviewRow(std::size_t index) noexcept
{
    const SDL_FRect panel = baseOperationsOverviewBounds();
    return SDL_FRect{
        panel.x + 12.0F,
        panel.y + 68.0F + static_cast<float>(index) * 34.0F,
        panel.w - 24.0F,
        28.0F};
}

SDL_FRect baseOperationsOverviewFilterButton(
    std::size_t index) noexcept
{
    const SDL_FRect panel = baseOperationsOverviewBounds();
    return SDL_FRect{
        panel.x + 12.0F + static_cast<float>(index) * 92.0F,
        panel.y + 34.0F,
        88.0F,
        24.0F};
}

SDL_FRect baseOperationsOverviewPreviousPageButton() noexcept
{
    const SDL_FRect panel = baseOperationsOverviewBounds();
    return SDL_FRect{panel.x + 12.0F, panel.y + 212.0F, 34.0F, 22.0F};
}

SDL_FRect baseOperationsOverviewNextPageButton() noexcept
{
    const SDL_FRect panel = baseOperationsOverviewBounds();
    return SDL_FRect{
        panel.x + panel.w - 46.0F,
        panel.y + 212.0F,
        34.0F,
        22.0F};
}

SDL_FRect basePlacedFacilityInspectorButton(
    std::size_t index,
    std::size_t count) noexcept
{
    const SDL_FRect panel = baseFacilityInspectorBounds();
    constexpr float gap{8.0F};
    const float width =
        (panel.w - 32.0F - gap * static_cast<float>(count - 1U)) /
        static_cast<float>(count);
    return SDL_FRect{
        panel.x + 16.0F + static_cast<float>(index) * (width + gap),
        panel.y + panel.h - 48.0F,
        width,
        34.0F};
}

SDL_FRect baseFacilityQuickActionButton(std::size_t index) noexcept
{
    const SDL_FRect panel = baseFacilityInspectorBounds();
    constexpr float gap{8.0F};
    constexpr float width{240.0F};
    constexpr float height{34.0F};
    return SDL_FRect{
        panel.x + 16.0F + static_cast<float>(index % 2U) *
            (width + gap),
        panel.y + 138.0F + static_cast<float>(index / 2U) *
            (height + gap),
        width,
        height};
}

const char *baseFacilityTaskName(BaseFacilityTaskKind task) noexcept
{
    switch (task)
    {
    case BaseFacilityTaskKind::Idle:
        return "IDLE";
    case BaseFacilityTaskKind::Construction:
        return "FACILITY UPGRADE";
    case BaseFacilityTaskKind::Manufacturing:
        return "MANUFACTURING";
    case BaseFacilityTaskKind::OutputReady:
        return "OUTPUT READY";
    case BaseFacilityTaskKind::ResidentTreatment:
        return "RESIDENT TREATMENT";
    }
    return "UNKNOWN";
}

const char *baseResidentWorldStatusName(
    BaseResidentWorldStatus status) noexcept
{
    switch (status)
    {
    case BaseResidentWorldStatus::Empty:
        return "EMPTY";
    case BaseResidentWorldStatus::Stable:
        return "STABLE";
    case BaseResidentWorldStatus::Injured:
        return "INJURED";
    case BaseResidentWorldStatus::Overcrowded:
        return "OVERCROWDED";
    }
    return "EMPTY";
}

std::string baseResidentWorldPrimaryLabel(
    const BaseResidentWorldProjection &projection)
{
    return fmt::format(
        "RESIDENTS {} | HEALTHY {} | INJURED {} | {}",
        projection.residents,
        projection.healthyResidents,
        projection.injuredResidents,
        baseResidentWorldStatusName(projection.status));
}

std::string baseResidentWorldWorkforceLabel(
    const BaseResidentWorldProjection &projection)
{
    return fmt::format(
        "BEDS {}/{} | AVAILABLE {} | ASSIGNED {} | BUILDING {}",
        projection.residents,
        projection.bedCapacity,
        projection.availableResidents,
        projection.assignedResidents,
        projection.constructionResidents);
}

const char *baseResourceFlowWorldStatusName(
    BaseResourceFlowWorldStatus status) noexcept
{
    switch (status)
    {
    case BaseResourceFlowWorldStatus::Empty:
        return "EMPTY";
    case BaseResourceFlowWorldStatus::Available:
        return "AVAILABLE";
    case BaseResourceFlowWorldStatus::Prepared:
        return "PREPARED";
    case BaseResourceFlowWorldStatus::Shortage:
        return "SHORTAGE";
    }
    return "EMPTY";
}

std::string baseResourceFlowWorldPrimaryLabel(
    const BaseResourceFlowWorldProjection &projection)
{
    if (projection.facility == BaseFacilityKind::Storage)
    {
        return fmt::format(
            "STORAGE | STACKS {} | UNITS {} | {}",
            projection.readiness.baseAccessibleStacks,
            projection.readiness.baseAccessibleUnits,
            baseResourceFlowWorldStatusName(projection.status));
    }
    const BaseResourceBundle &demand = projection.readiness.dailyDemand;
    return fmt::format(
        "DAILY NEED | FOOD {} HYGIENE {} MORALE {} SECURITY {} | {}",
        demand.food, demand.hygiene, demand.morale, demand.security,
        baseResourceFlowWorldStatusName(projection.status));
}

std::string baseResourceFlowWorldSecondaryLabel(
    const BaseResourceFlowWorldProjection &projection)
{
    if (projection.facility == BaseFacilityKind::Storage)
    {
        return fmt::format(
            "SUPPLY RULES {} | OWNED READY {}",
            projection.readiness.assignedDefinitionCount,
            projection.readiness.ownedAssignedDefinitionCount);
    }
    const BaseResourceBundle &pool = projection.readiness.pool;
    const BaseResourceBundle &gap =
        projection.readiness.projectedShortfall;
    return fmt::format(
        "POOL | FOOD {} HYGIENE {} MORALE {} SECURITY {} | "
        "GAP | FOOD {} HYGIENE {} MORALE {} SECURITY {}",
        pool.food, pool.hygiene, pool.morale, pool.security,
        gap.food, gap.hygiene, gap.morale, gap.security);
}

SDL_FRect baseFacilityContextMenuBounds(
    MousePosition origin,
    std::size_t rowCount) noexcept
{
    constexpr float width{220.0F};
    const float height = 16.0F + static_cast<float>(rowCount) * 37.0F;
    return SDL_FRect{
        std::clamp(origin.x, 8.0F,
                   static_cast<float>(kWindowWidth) - width - 8.0F),
        std::clamp(origin.y, 8.0F,
                   static_cast<float>(kWindowHeight) - height - 8.0F),
        width,
        height};
}

SDL_FRect baseFacilityContextMenuRow(
    MousePosition origin,
    std::size_t index,
    std::size_t rowCount) noexcept
{
    const SDL_FRect menu = baseFacilityContextMenuBounds(origin, rowCount);
    return SDL_FRect{
        menu.x + 8.0F,
        menu.y + 8.0F + static_cast<float>(index) * 37.0F,
        menu.w - 16.0F,
        32.0F};
}

bool movableCoreFacility(BaseFacilityKind facility) noexcept
{
    return facility == BaseFacilityKind::Storage ||
        facility == BaseFacilityKind::Medical ||
        facility == BaseFacilityKind::Dormitory ||
        facility == BaseFacilityKind::KitchenWater ||
        facility == BaseFacilityKind::Workshop ||
        facility == BaseFacilityKind::Generator;
}

} // namespace

void App::startBasePlacement(
    AssetInstanceId assetId,
    BasePlacementState::Mode mode,
    bool returnToBuildPanel)
{
    const AssetRecord *asset = gameSession_.profile().assets.find(assetId);
    if (asset == nullptr)
    {
        uiMessage_ = "ASSET NO LONGER EXISTS";
        gameAudio_.play(SoundEventId::UiDeny);
        return;
    }
    const ItemDefinition &definition =
        publishedContentRegistry().item(asset->definitionId);
    if (!definition.basePlacement.has_value())
    {
        uiMessage_ = "ASSET IS NOT A PLACEABLE BASE FACILITY";
        gameAudio_.play(SoundEventId::UiDeny);
        return;
    }
    closeInventory();
    gameFlow_.closeBaseFacility();
    tacticalMapOpen_ = false;
    baseConstructionPanelOpen_ = false; resetBaseFinalDetailsUi();
    baseFacilityContextMenu_.reset();
    selectedBasePlacedAssetId_.reset();
    selectedBaseFixedFacility_.reset();
    baseFixedFacilityPlacementState_.reset();
    basePlacementState_ = BasePlacementState{
        assetId,
        0U,
        asset->orientation,
        mode,
        returnToBuildPanel};
    activateBaseBuildCamera();
    uiMessage_ = mode == BasePlacementState::Mode::Reposition
        ? "MOVE BASE FACILITY | LMB PLACE | R ROTATE | ESC CANCEL"
        : "PLACE BASE FACILITY | LMB PLACE | R ROTATE | ESC CANCEL";
    input_.suppressPrimaryPointerUntilRelease();
}

std::size_t App::baseBuildCatalogEntryCount() const
{
    const ProfileState &profile = gameSession_.profile();
    if (baseConstructionPage_ == BaseConstructionPage::Purchase)
    {
        std::size_t count = publishedContentRegistry()
            .baseConstructionProjects().size();
        for (const ItemDefinition &definition :
             publishedContentRegistry().items())
        {
            if (definition.basePlacement.has_value() &&
                definition.marketBuyPrice > 0U)
            {
                ++count;
            }
        }
        return count;
    }

    std::size_t count{};
    constexpr std::array<BaseFacilityKind, 6U> coreFacilities{
        BaseFacilityKind::Storage,
        BaseFacilityKind::Medical,
        BaseFacilityKind::Dormitory,
        BaseFacilityKind::KitchenWater,
        BaseFacilityKind::Workshop,
        BaseFacilityKind::Generator};
    for (BaseFacilityKind facility : coreFacilities)
    {
        const auto definitionId = baseFacilityPlacementId(facility);
        if (definitionId.has_value() &&
            baseFacilityOwned(profile, *definitionId) &&
            !baseFacilityInstalled(profile, *definitionId))
        {
            ++count;
        }
    }
    const auto stashAssets = assetsInContainer(
        profile, ProfileContainerId::stash());
    for (const ItemDefinition &definition :
         publishedContentRegistry().items())
    {
        if (!definition.basePlacement.has_value())
            continue;
        if (std::any_of(
                stashAssets.begin(), stashAssets.end(),
                [&](const AssetRecord *asset)
                { return asset->definitionId == definition.definitionId; }))
        {
            ++count;
        }
    }
    return count;
}

void App::handleBaseConstructionPanelClick(MousePosition position)
{
    if (handleBaseFinalDetailsClick(position)) return;
    if (handleBaseFortificationClick(position)) return;
    if (handleBaseOperationsOverviewClick(position))
        return;
    if (handleBaseFacilityInspectorClick(position))
        return;
    if (contains(baseBuildPurchaseTab(), position))
    {
        baseConstructionPage_ = BaseConstructionPage::Purchase;
        baseConstructionCatalogPage_ = 0U;
        baseFacilityContextMenu_.reset();
        uiMessage_ = "BASE BUILD PURCHASE PAGE";
        return;
    }
    if (contains(baseBuildOwnedTab(), position))
    {
        baseConstructionPage_ = BaseConstructionPage::Owned;
        baseConstructionCatalogPage_ = 0U;
        baseFacilityContextMenu_.reset();
        uiMessage_ = "BASE BUILD OWNED PAGE";
        return;
    }
    if (contains(baseBuildZoomResetButton(), position))
    {
        baseConstructionZoomIndex_ = 2U;
        uiMessage_ = "BUILD VIEW ZOOM RESET";
        return;
    }
    const std::size_t entryCount = baseBuildCatalogEntryCount();
    const BaseBuildCatalogPage catalogPage = projectBaseBuildCatalogPage(
        entryCount,
        baseConstructionCatalogPage_,
        kBaseBuildCardsPerPage);
    baseConstructionCatalogPage_ = catalogPage.pageIndex;
    if (contains(baseBuildPreviousPageButton(), position))
    {
        if (baseConstructionCatalogPage_ > 0U)
            --baseConstructionCatalogPage_;
        uiMessage_ = "BASE BUILD PREVIOUS PAGE";
        return;
    }
    if (contains(baseBuildNextPageButton(), position))
    {
        if (baseConstructionCatalogPage_ + 1U < catalogPage.pageCount)
            ++baseConstructionCatalogPage_;
        uiMessage_ = "BASE BUILD NEXT PAGE";
        return;
    }

    if (contains(baseBuildBarBounds(), position))
    {
        const std::size_t firstEntry = catalogPage.firstEntry;
        std::size_t entryIndex{};
        const auto clickedCard = [&]()
        {
            const std::size_t current = entryIndex++;
            return current >= firstEntry &&
                current < firstEntry + kBaseBuildCardsPerPage &&
                contains(baseBuildCard(current - firstEntry), position);
        };
        if (baseConstructionPage_ == BaseConstructionPage::Purchase)
        {
            const auto projects = projectBaseConstructionCatalog(
                gameSession_.profile(), publishedContentRegistry());
            for (const BaseConstructionCatalogEntry &project : projects)
            {
                if (!clickedCard())
                    continue;
                if (!project.canCommit)
                {
                    uiMessage_ = project.action ==
                        BaseConstructionCatalogAction::Complete
                        ? "CONSTRUCTION PROJECT COMPLETE"
                        : project.message;
                    gameAudio_.play(SoundEventId::UiDeny);
                    return;
                }
                const bool cancelling = project.action ==
                    BaseConstructionCatalogAction::Cancel;
                const ProfileUiCommand command=cancelling
                    ?ProfileUiCommand{CancelBaseConstructionCommand{project.definitionId}}
                    :ProfileUiCommand{StartBaseConstructionCommand{project.definitionId}};
                submitProfileUi<BaseConstructionReceipt>(command,nextProfileTransactionId("base-build-project"),
                    [this,cancelling](const auto &receipt) {
                        uiMessage_=receipt.succeeded?(cancelling?"CONSTRUCTION PROJECT CANCELLED | MATERIAL REFUNDED":"CONSTRUCTION PROJECT STARTED"):receipt.message;
                        gameAudio_.play(receipt.succeeded?SoundEventId::UiConfirm:SoundEventId::UiDeny);
                    });
                return;
            }
        }
        if (baseConstructionPage_ == BaseConstructionPage::Owned)
        {
            constexpr std::array<BaseFacilityKind, 6U> coreFacilities{
                BaseFacilityKind::Storage,
                BaseFacilityKind::Medical,
                BaseFacilityKind::Dormitory,
                BaseFacilityKind::KitchenWater,
                BaseFacilityKind::Workshop,
                BaseFacilityKind::Generator};
            for (BaseFacilityKind facility : coreFacilities)
            {
                const auto definitionId =
                    baseFacilityPlacementId(facility);
                if (!definitionId.has_value() ||
                    !baseFacilityOwned(
                        gameSession_.profile(), *definitionId) ||
                    baseFacilityInstalled(
                        gameSession_.profile(), *definitionId))
                {
                    continue;
                }
                if (clickedCard())
                {
                    startBaseFixedFacilityPlacement(
                        facility,
                        BaseFixedFacilityPlacementState::Mode::Install);
                    return;
                }
            }
        }
        const auto stashAssets = assetsInContainer(
            gameSession_.profile(), ProfileContainerId::stash());
        for (const ItemDefinition &definition :
             publishedContentRegistry().items())
        {
            if (!definition.basePlacement.has_value())
                continue;
            AssetInstanceId ownedAssetId{};
            std::size_t ownedCount{};
            for (const AssetRecord *asset : stashAssets)
            {
                if (asset->definitionId == definition.definitionId)
                {
                    if (ownedCount == 0U)
                        ownedAssetId = asset->instanceId;
                    ++ownedCount;
                }
            }
            const bool visible = baseConstructionPage_ ==
                BaseConstructionPage::Purchase
                ? definition.marketBuyPrice > 0U
                : ownedCount > 0U;
            if (!visible)
                continue;
            if (clickedCard())
            {
                if (baseConstructionPage_ ==
                    BaseConstructionPage::Purchase)
                {
                    submitProfileUi<ProfileUiPlaceablePurchaseReceipt>(
                        ProfileUiPlaceablePurchaseCommand{definition.definitionId},nextProfileTransactionId("base-build-purchase"),
                        [this](const auto &receipt) {
                            if(!receipt.succeeded){uiMessage_=receipt.message;gameAudio_.play(SoundEventId::UiDeny);return;}
                            gameAudio_.play(SoundEventId::UiConfirm);
                            startBasePlacement(receipt.assetId,BasePlacementState::Mode::PlaceOwned,true);
                        });
                    return;
                }
                startBasePlacement(
                    ownedAssetId,
                    BasePlacementState::Mode::PlaceOwned,
                    true);
                return;
            }
        }
        return;
    }

    baseFacilityContextMenu_.reset();
    const std::optional<BaseFacilityKind> residentFacility =
        baseResidentFacilityAt(position);
    const std::optional<BaseFacilityKind> workerFacility =
        residentFacility.has_value()
        ? std::optional<BaseFacilityKind>{}
        : baseWorkerFacilityAt(position);
    const std::optional<BaseFacilityKind> resourceFacility =
        residentFacility.has_value() || workerFacility.has_value()
        ? std::optional<BaseFacilityKind>{}
        : baseResourceFlowFacilityAt(position);
    const std::optional<BaseFacilityKind> worldActionFacility =
        residentFacility.has_value()
        ? residentFacility
        : workerFacility.has_value() ? workerFacility : resourceFacility;
    selectedBasePlacedAssetId_ = worldActionFacility.has_value()
        ? std::optional<AssetInstanceId>{}
        : basePlacedFacilityAt(position);
    selectedBaseFixedFacility_ = worldActionFacility.has_value()
        ? worldActionFacility
        : selectedBasePlacedAssetId_.has_value()
            ? std::optional<BaseFacilityKind>{}
            : baseFixedFacilityAt(position);
    uiMessage_ = selectedBasePlacedAssetId_.has_value() ||
            selectedBaseFixedFacility_.has_value()
        ? residentFacility.has_value()
            ? "RESIDENT AREA SELECTED | LMB PANEL / RMB QUICK ACTIONS"
            : workerFacility.has_value()
                ? "WORKFORCE STATION SELECTED | LMB PANEL / RMB QUICK ACTIONS"
                : resourceFacility.has_value()
                    ? "RESOURCE FLOW AREA SELECTED | LMB PANEL / RMB OPEN"
                : "BASE FACILITY SELECTED | RMB FOR ACTIONS"
        : "BASE FACILITY SELECTION CLEARED";
}

bool App::handleBaseOperationsOverviewClick(MousePosition position)
{
    if (!contains(baseOperationsOverviewBounds(), position))
        return false;

    constexpr std::array<BaseOperationsOverviewFilter, 4U> filters{
        BaseOperationsOverviewFilter::All,
        BaseOperationsOverviewFilter::Attention,
        BaseOperationsOverviewFilter::InProgress,
        BaseOperationsOverviewFilter::Ready};
    for (std::size_t index{}; index < filters.size(); ++index)
    {
        if (!contains(baseOperationsOverviewFilterButton(index), position))
            continue;
        baseOperationsOverviewFilter_ = filters[index];
        baseOperationsOverviewPage_ = 0U;
        baseFacilityContextMenu_.reset();
        uiMessage_ = "BASE OPERATIONS FILTER CHANGED";
        return true;
    }

    const BaseOperationsOverviewProjection projection =
        projectBaseOperationsOverview(
            gameSession_.profile(), publishedContentRegistry());
    BaseOperationsOverviewPage page = projectBaseOperationsOverviewPage(
        projection,
        baseOperationsOverviewFilter_,
        baseOperationsOverviewPage_);
    baseOperationsOverviewPage_ = page.pageIndex;
    if (contains(baseOperationsOverviewPreviousPageButton(), position))
    {
        if (baseOperationsOverviewPage_ > 0U)
            --baseOperationsOverviewPage_;
        uiMessage_ = "BASE OPERATIONS PREVIOUS PAGE";
        return true;
    }
    if (contains(baseOperationsOverviewNextPageButton(), position))
    {
        if (baseOperationsOverviewPage_ + 1U < page.pageCount)
            ++baseOperationsOverviewPage_;
        uiMessage_ = "BASE OPERATIONS NEXT PAGE";
        return true;
    }
    for (std::size_t index{}; index < page.visibleEntryCount; ++index)
    {
        if (!contains(baseOperationsOverviewRow(index), position))
            continue;
        const BaseFacilityKind facility =
            projection.entries[page.entryIndices[index]].facility;
        selectedBasePlacedAssetId_.reset();
        selectedBaseFixedFacility_ = facility;
        baseFacilityContextMenu_.reset();
        focusBaseFixedFacility(facility);
        uiMessage_ = "BASE OPERATION LOCATED";
        gameAudio_.play(SoundEventId::UiConfirm);
        return true;
    }
    return true;
}

bool App::handleBaseFacilityInspectorClick(MousePosition position)
{
    if (!contains(baseFacilityInspectorBounds(), position) ||
        (!selectedBasePlacedAssetId_.has_value() &&
         !selectedBaseFixedFacility_.has_value()))
    {
        return false;
    }

    if (selectedBaseFixedFacility_.has_value())
    {
        const BaseFacilityManagementProjection projection =
            projectBaseFacilityManagement(
                gameSession_.profile(),
                publishedContentRegistry(),
                *selectedBaseFixedFacility_);
        for (std::size_t index{};
             index < projection.quickActions.size(); ++index)
        {
            if (!contains(baseFacilityQuickActionButton(index), position))
                continue;
            const BaseFacilityQuickActionProjection &action =
                projection.quickActions[index];
            if (action.kind == BaseFacilityQuickActionKind::StartResidentTreatment)
            {
                openBaseFixedFacility(BaseFacilityKind::Medical);
                if (gameFlow_.activeBaseFacility() == BaseFacilityKind::Medical)
                {
                    medicalUi_.tab = UiBaseMedicalTab::Residents;
                    medicalUi_.details[static_cast<std::size_t>(UiBaseMedicalTab::Residents)] = true;
                }
                return true;
            }
            if (!action.canCommit)
            {
                uiMessage_ = action.message;
                gameAudio_.play(SoundEventId::UiDeny);
                return true;
            }

            const auto finish=[this,kind=action.kind](const auto &receipt) {
                const char *success="BASE FACILITY UPDATED";
                switch(kind) {
                case BaseFacilityQuickActionKind::AssignBestWorker:success="BASE FACILITY WORKER ASSIGNED";break;
                case BaseFacilityQuickActionKind::ClearWorker:success="BASE FACILITY WORKER CLEARED";break;
                case BaseFacilityQuickActionKind::StartUpgrade:success="BASE FACILITY UPGRADE STARTED";break;
                case BaseFacilityQuickActionKind::CancelUpgrade:success="BASE FACILITY UPGRADE CANCELLED";break;
                case BaseFacilityQuickActionKind::CollectManufacturing:success="MANUFACTURED ITEM COLLECTED";break;
                case BaseFacilityQuickActionKind::CancelManufacturing:success="MANUFACTURING CANCELLED | INPUTS RETURNED";break;
                case BaseFacilityQuickActionKind::AutoFillWorkers:success="BASE FACILITY WORKERS AUTO-FILLED";break;
                default:break;
                }
                uiMessage_=receipt.succeeded?success:receipt.message;
                gameAudio_.play(receipt.succeeded?SoundEventId::UiConfirm:SoundEventId::UiDeny);
            };
            const auto tx=nextProfileTransactionId("base-inspector-action");
            switch(action.kind) {
            case BaseFacilityQuickActionKind::OpenFunction:openBaseFixedFacility(projection.kind);return true;
            case BaseFacilityQuickActionKind::AssignBestWorker:
            case BaseFacilityQuickActionKind::ClearWorker: {
                const auto facility=projection.kind==BaseFacilityKind::Workshop?BaseFacilityStaffingKind::Workshop:BaseFacilityStaffingKind::Medical;
                const ProfileUiCommand command=action.kind==BaseFacilityQuickActionKind::AssignBestWorker
                    ?ProfileUiCommand{ProfileUiAssignWorkerCommand{facility}}:ProfileUiCommand{ProfileUiClearWorkerCommand{facility}};
                submitProfileUi<BaseWorkforceReceipt>(command,tx,finish);break;
            }
            case BaseFacilityQuickActionKind::StartUpgrade:
            case BaseFacilityQuickActionKind::CancelUpgrade:
                if(!action.constructionProjectId){uiMessage_="BASE FACILITY UPGRADE IS NOT AVAILABLE";break;}
                submitProfileUi<BaseConstructionReceipt>(action.kind==BaseFacilityQuickActionKind::StartUpgrade
                    ?ProfileUiCommand{StartBaseConstructionCommand{*action.constructionProjectId}}
                    :ProfileUiCommand{CancelBaseConstructionCommand{*action.constructionProjectId}},tx,finish);break;
            case BaseFacilityQuickActionKind::CollectManufacturing:submitProfileUi<BaseManufacturingReceipt>(ProfileUiCollectManufacturingCommand{},tx,finish);break;
            case BaseFacilityQuickActionKind::CancelManufacturing:submitProfileUi<BaseManufacturingReceipt>(ProfileUiCancelManufacturingCommand{},tx,finish);break;
            case BaseFacilityQuickActionKind::StartResidentTreatment: return true;
            case BaseFacilityQuickActionKind::AutoFillWorkers:submitProfileUi<BaseWorkforceReceipt>(ProfileUiAutoFillWorkersCommand{},tx,finish);break;
            }
            return true;
        }
        if (movableCoreFacility(projection.kind) &&
            contains(
                baseFacilityQuickActionButton(
                    projection.quickActions.size()),
                position))
        {
            startBaseFixedFacilityPlacement(
                projection.kind,
                projection.status == BaseFacilityOperationalStatus::Reserve
                    ? BaseFixedFacilityPlacementState::Mode::Install
                    : BaseFixedFacilityPlacementState::Mode::Move);
            return true;
        }
        return true;
    }

    const AssetInstanceId assetId = *selectedBasePlacedAssetId_;
    if (contains(basePlacedFacilityInspectorButton(0U, 3U), position))
    {
        openBasePlacedFacility(assetId);
        return true;
    }
    if (contains(basePlacedFacilityInspectorButton(1U, 3U), position))
    {
        startBasePlacement(
            assetId,
            BasePlacementState::Mode::Reposition,
            true);
        return true;
    }
    if (contains(basePlacedFacilityInspectorButton(2U, 3U), position))
    {
        const auto submission=gameFlow_.requestBaseWorldUiCommand(
            BaseUiPickupAsset{assetId,true},nextProfileTransactionId("base-build-inspector-pickup"));
        trackProfileUiResult<BaseGroundReceipt>(submission,[this](const auto &receipt) {
            uiMessage_=receipt.succeeded?"BASE FACILITY RETURNED TO STASH":receipt.message;
            gameAudio_.play(receipt.succeeded?SoundEventId::InventoryPickup:SoundEventId::UiDeny);
            if(receipt.succeeded) {selectedBasePlacedAssetId_.reset();}
        });
        return true;
    }
    return true;
}

void App::handleBaseConstructionRightClick(MousePosition position)
{
    if (handleBaseFortificationRightClick(position)) return;
    if (contains(baseBuildBarBounds(), position) ||
        contains(baseFacilityInspectorBounds(), position) ||
        contains(baseOperationsOverviewBounds(), position))
    {
        baseFacilityContextMenu_.reset();
        return;
    }
    const auto residentFacility = baseResidentFacilityAt(position);
    const auto workerFacility = residentFacility.has_value()
        ? std::optional<BaseFacilityKind>{}
        : baseWorkerFacilityAt(position);
    const auto resourceFacility =
        residentFacility.has_value() || workerFacility.has_value()
        ? std::optional<BaseFacilityKind>{}
        : baseResourceFlowFacilityAt(position);
    const auto worldActionFacility = residentFacility.has_value()
        ? residentFacility
        : workerFacility.has_value() ? workerFacility : resourceFacility;
    const auto assetId = worldActionFacility.has_value()
        ? std::optional<AssetInstanceId>{}
        : basePlacedFacilityAt(position);
    const auto fixedFacility = worldActionFacility.has_value()
        ? worldActionFacility
        : assetId.has_value()
            ? std::optional<BaseFacilityKind>{}
            : baseFixedFacilityAt(position);
    if (!assetId.has_value() && !fixedFacility.has_value())
    {
        selectedBasePlacedAssetId_.reset();
        selectedBaseFixedFacility_.reset();
        baseFacilityContextMenu_.reset();
        return;
    }
    selectedBasePlacedAssetId_ = assetId;
    selectedBaseFixedFacility_ = fixedFacility;
    baseFacilityContextMenu_ = BaseFacilityContextMenu{
        assetId,
        fixedFacility,
        position,
        residentFacility.has_value()
            ? BaseFacilityContextMenuMode::ResidentArea
            : workerFacility.has_value()
                ? BaseFacilityContextMenuMode::WorkforceStation
                : resourceFacility.has_value()
                    ? BaseFacilityContextMenuMode::ResourceFlowArea
                : BaseFacilityContextMenuMode::Facility};
    uiMessage_ = residentFacility.has_value()
        ? "RESIDENT AREA ACTIONS"
        : workerFacility.has_value()
            ? "WORKFORCE ACTIONS"
            : resourceFacility.has_value()
                ? "RESOURCE FLOW ACTIONS"
            : "BASE FACILITY ACTIONS";
}

void App::handleBaseFacilityContextMenuClick(MousePosition position)
{
    if (!baseFacilityContextMenu_.has_value())
        return;
    const BaseFacilityContextMenu menu = *baseFacilityContextMenu_;
    if (menu.mode == BaseFacilityContextMenuMode::ResourceFlowArea &&
        menu.fixedFacility.has_value())
    {
        const BaseFacilityManagementProjection projection =
            projectBaseFacilityManagement(
                gameSession_.profile(), publishedContentRegistry(),
                *menu.fixedFacility);
        const auto action = std::find_if(
            projection.quickActions.begin(), projection.quickActions.end(),
            [](const BaseFacilityQuickActionProjection &candidate)
            {
                return candidate.kind ==
                    BaseFacilityQuickActionKind::OpenFunction;
            });
        if (action != projection.quickActions.end() &&
            contains(
                baseFacilityContextMenuRow(menu.position, 0U, 1U),
                position))
        {
            if (!action->canCommit)
            {
                uiMessage_ = action->message;
                gameAudio_.play(SoundEventId::UiDeny);
                baseFacilityContextMenu_.reset();
                return;
            }
            openBaseFixedFacility(*menu.fixedFacility);
            return;
        }
        baseFacilityContextMenu_.reset();
        return;
    }
    if (menu.mode == BaseFacilityContextMenuMode::WorkforceStation &&
        menu.fixedFacility.has_value())
    {
        const BaseFacilityManagementProjection projection =
            projectBaseFacilityManagement(
                gameSession_.profile(), publishedContentRegistry(),
                *menu.fixedFacility);
        std::vector<const BaseFacilityQuickActionProjection *> actions;
        for (const BaseFacilityQuickActionProjection &action :
             projection.quickActions)
        {
            if (action.kind ==
                    BaseFacilityQuickActionKind::AssignBestWorker ||
                action.kind == BaseFacilityQuickActionKind::ClearWorker ||
                action.kind == BaseFacilityQuickActionKind::AutoFillWorkers)
            {
                actions.push_back(&action);
            }
        }
        for (std::size_t index{}; index < actions.size(); ++index)
        {
            if (!contains(
                    baseFacilityContextMenuRow(
                        menu.position, index, actions.size()),
                    position))
            {
                continue;
            }
            const BaseFacilityQuickActionProjection &action =
                *actions[index];
            if (!action.canCommit)
            {
                uiMessage_ = action.message;
                gameAudio_.play(SoundEventId::UiDeny);
                baseFacilityContextMenu_.reset();
                return;
            }

            const auto facility=*menu.fixedFacility==BaseFacilityKind::Workshop?BaseFacilityStaffingKind::Workshop:BaseFacilityStaffingKind::Medical;
            const ProfileUiCommand command=action.kind==BaseFacilityQuickActionKind::AutoFillWorkers
                ?ProfileUiCommand{ProfileUiAutoFillWorkersCommand{}}:action.kind==BaseFacilityQuickActionKind::AssignBestWorker
                ?ProfileUiCommand{ProfileUiAssignWorkerCommand{facility}}:ProfileUiCommand{ProfileUiClearWorkerCommand{facility}};
            submitProfileUi<BaseWorkforceReceipt>(command,nextProfileTransactionId("base-workforce-station"),
                [this,kind=action.kind](const auto &receipt) {
                    uiMessage_=receipt.succeeded?(kind==BaseFacilityQuickActionKind::AutoFillWorkers?"BASE FACILITY WORKERS AUTO-FILLED":
                        kind==BaseFacilityQuickActionKind::AssignBestWorker?"BASE FACILITY WORKER ASSIGNED":"BASE FACILITY WORKER CLEARED"):receipt.message;
                    gameAudio_.play(receipt.succeeded?SoundEventId::UiConfirm:SoundEventId::UiDeny);
                });
            baseFacilityContextMenu_.reset();
            return;
        }
        baseFacilityContextMenu_.reset();
        return;
    }
    if (menu.mode == BaseFacilityContextMenuMode::ResidentArea &&
        menu.fixedFacility == BaseFacilityKind::Dormitory)
    {
        const BaseFacilityManagementProjection projection =
            projectBaseFacilityManagement(
                gameSession_.profile(), publishedContentRegistry(),
                BaseFacilityKind::Dormitory);
        std::vector<const BaseFacilityQuickActionProjection *> actions;
        for (const BaseFacilityQuickActionProjection &action :
             projection.quickActions)
        {
            if (action.kind == BaseFacilityQuickActionKind::OpenFunction ||
                action.kind == BaseFacilityQuickActionKind::AutoFillWorkers)
            {
                actions.push_back(&action);
            }
        }
        for (std::size_t index{}; index < actions.size(); ++index)
        {
            if (!contains(
                    baseFacilityContextMenuRow(
                        menu.position, index, actions.size()),
                    position))
            {
                continue;
            }
            const BaseFacilityQuickActionProjection &action =
                *actions[index];
            if (!action.canCommit)
            {
                uiMessage_ = action.message;
                gameAudio_.play(SoundEventId::UiDeny);
                baseFacilityContextMenu_.reset();
                return;
            }
            if (action.kind == BaseFacilityQuickActionKind::OpenFunction)
            {
                openBaseFixedFacility(BaseFacilityKind::Dormitory);
                return;
            }
            submitProfileUi<BaseWorkforceReceipt>(ProfileUiAutoFillWorkersCommand{},nextProfileTransactionId("base-resident-area-auto-fill"),
                [this](const auto &receipt) {
                    uiMessage_=receipt.succeeded?"BASE FACILITY WORKERS AUTO-FILLED":receipt.message;
                    gameAudio_.play(receipt.succeeded?SoundEventId::UiConfirm:SoundEventId::UiDeny);
                });
            baseFacilityContextMenu_.reset();
            return;
        }
        baseFacilityContextMenu_.reset();
        return;
    }
    const std::size_t rowCount = menu.assetId.has_value()
        ? 3U
        : menu.fixedFacility.has_value() &&
                movableCoreFacility(*menu.fixedFacility)
            ? 2U
            : 1U;
    if (contains(
            baseFacilityContextMenuRow(menu.position, 0U, rowCount),
            position))
    {
        if (menu.assetId.has_value())
            openBasePlacedFacility(*menu.assetId);
        else if (menu.fixedFacility.has_value())
            openBaseFixedFacility(*menu.fixedFacility);
        return;
    }
    if (!menu.assetId.has_value())
    {
        if (menu.fixedFacility.has_value() && rowCount > 1U &&
            contains(
                baseFacilityContextMenuRow(menu.position, 1U, rowCount),
                position))
        {
            startBaseFixedFacilityPlacement(*menu.fixedFacility);
        }
        baseFacilityContextMenu_.reset();
        return;
    }
    if (contains(
            baseFacilityContextMenuRow(menu.position, 1U, rowCount),
            position))
    {
        startBasePlacement(
            *menu.assetId,
            BasePlacementState::Mode::Reposition,
            true);
        baseFacilityContextMenu_.reset();
        return;
    }
    if (contains(
            baseFacilityContextMenuRow(menu.position, 2U, rowCount),
            position))
    {
        const auto submission=gameFlow_.requestBaseWorldUiCommand(
            BaseUiPickupAsset{*menu.assetId,true},nextProfileTransactionId("base-build-pickup"));
        trackProfileUiResult<BaseGroundReceipt>(submission,[this](const auto &receipt) {
            uiMessage_=receipt.succeeded?"BASE FACILITY RETURNED TO STASH":receipt.message;
            gameAudio_.play(receipt.succeeded?SoundEventId::InventoryPickup:SoundEventId::UiDeny);
            if(receipt.succeeded) {selectedBasePlacedAssetId_.reset();selectedBaseFixedFacility_.reset();}
        });
        baseFacilityContextMenu_.reset();
        return;
    }
    baseFacilityContextMenu_.reset();
}

void App::adjustBaseConstructionZoom(int direction)
{
    if (direction > 0 && baseConstructionZoomIndex_ < 4U)
        ++baseConstructionZoomIndex_;
    else if (direction < 0 && baseConstructionZoomIndex_ > 0U)
        --baseConstructionZoomIndex_;
    if (baseBuildCamera_.active())
    {
        baseBuildCamera_.constrain(
            gameFlow_.baseWorld().worldSize(),
            baseBuildViewportWorldSize());
    }
    uiMessage_ = "BUILD VIEW ZOOM UPDATED";
}

std::optional<AssetInstanceId>
App::basePlacedFacilityAt(MousePosition position) const
{
    const Vec2 worldPosition = baseScreenToWorld({position.x, position.y});
    const std::vector<BaseGroundAssetProjection> placed =
        gameFlow_.baseGroundAssets();
    for (auto it = placed.rbegin(); it != placed.rend(); ++it)
    {
        const ItemDefinition &definition =
            publishedContentRegistry().item(it->definitionId);
        if (!definition.basePlacement.has_value())
            continue;
        const Vec2 size = orientedSize(
            definition.basePlacement->footprint, it->orientation);
        const ContentRect bounds{
            {it->position.x - size.x * 0.5F,
             it->position.y - size.y * 0.5F},
            size};
        if (worldPosition.x >= bounds.position.x &&
            worldPosition.y >= bounds.position.y &&
            worldPosition.x <= bounds.position.x + bounds.size.x &&
            worldPosition.y <= bounds.position.y + bounds.size.y)
        {
            return it->assetId;
        }
    }
    return std::nullopt;
}

std::optional<BaseFacilityKind>
App::baseFixedFacilityAt(MousePosition position) const
{
    const Vec2 worldPosition = baseScreenToWorld({position.x, position.y});
    const auto &facilities = gameFlow_.baseWorld().facilities();
    for (auto it = facilities.rbegin(); it != facilities.rend(); ++it)
    {
        if (!it->active)
            continue;
        if (worldPosition.x >= it->bounds.position.x &&
            worldPosition.y >= it->bounds.position.y &&
            worldPosition.x <= it->bounds.position.x + it->bounds.size.x &&
            worldPosition.y <= it->bounds.position.y + it->bounds.size.y)
        {
            return it->kind;
        }
    }
    return std::nullopt;
}

std::optional<BaseFacilityKind>
App::baseWorkerFacilityAt(MousePosition position) const
{
    const Vec2 worldPosition = baseScreenToWorld({position.x, position.y});
    const auto &facilities = gameFlow_.baseWorld().facilities();
    for (auto it = facilities.rbegin(); it != facilities.rend(); ++it)
    {
        if (!it->active)
            continue;
        const auto worker = projectBaseFacilityWorkerWorldStatus(
            gameSession_.profile(), publishedContentRegistry(), it->kind);
        const auto socket = baseFacilityWorkSocket(*it);
        if (!worker.has_value() || !socket.has_value() ||
            worker->workSocket != socket->kind)
        {
            continue;
        }
        const ContentRect &bounds = socket->bounds;
        if (worldPosition.x >= bounds.position.x &&
            worldPosition.y >= bounds.position.y &&
            worldPosition.x <= bounds.position.x + bounds.size.x &&
            worldPosition.y <= bounds.position.y + bounds.size.y)
        {
            return it->kind;
        }
    }
    return std::nullopt;
}

std::optional<BaseFacilityKind>
App::baseResidentFacilityAt(MousePosition position) const
{
    const Vec2 worldPosition = baseScreenToWorld({position.x, position.y});
    const auto &facilities = gameFlow_.baseWorld().facilities();
    for (auto it = facilities.rbegin(); it != facilities.rend(); ++it)
    {
        if (!it->active)
            continue;
        const auto residents = projectBaseResidentWorldStatus(
            gameSession_.profile(), it->kind);
        const auto socket = baseFacilityWorkSocket(*it);
        if (!residents.has_value() || !socket.has_value() ||
            residents->workSocket != socket->kind)
        {
            continue;
        }
        const ContentRect &bounds = socket->bounds;
        if (worldPosition.x >= bounds.position.x &&
            worldPosition.y >= bounds.position.y &&
            worldPosition.x <= bounds.position.x + bounds.size.x &&
            worldPosition.y <= bounds.position.y + bounds.size.y)
        {
            return it->kind;
        }
    }
    return std::nullopt;
}

std::optional<BaseFacilityKind>
App::baseResourceFlowFacilityAt(MousePosition position) const
{
    const Vec2 worldPosition = baseScreenToWorld({position.x, position.y});
    const auto &facilities = gameFlow_.baseWorld().facilities();
    for (auto it = facilities.rbegin(); it != facilities.rend(); ++it)
    {
        if (!it->active)
            continue;
        const auto resourceFlow = projectBaseResourceFlowWorldStatus(
            gameSession_.profile(), publishedContentRegistry(), it->kind);
        const auto socket = baseFacilityWorkSocket(*it);
        if (!resourceFlow.has_value() || !socket.has_value() ||
            resourceFlow->workSocket != socket->kind)
        {
            continue;
        }
        const ContentRect &bounds = socket->bounds;
        if (worldPosition.x >= bounds.position.x &&
            worldPosition.y >= bounds.position.y &&
            worldPosition.x <= bounds.position.x + bounds.size.x &&
            worldPosition.y <= bounds.position.y + bounds.size.y)
        {
            return it->kind;
        }
    }
    return std::nullopt;
}

void App::openBasePlacedFacility(AssetInstanceId assetId)
{
    const AssetRecord *asset = gameSession_.profile().assets.find(assetId);
    if (asset == nullptr)
    {
        uiMessage_ = "ASSET NO LONGER EXISTS";
        baseFacilityContextMenu_.reset();
        gameAudio_.play(SoundEventId::UiDeny);
        return;
    }
    const ItemDefinition &definition =
        publishedContentRegistry().item(asset->definitionId);
    if (definition.containerCompartments.empty())
    {
        uiMessage_ = "FACILITY HAS NO FUNCTION PAGE";
        baseFacilityContextMenu_.reset();
        gameAudio_.play(SoundEventId::UiDeny);
        return;
    }
    const BaseGroundPlan plan =
        gameFlow_.queryBaseGroundContainerAccess(assetId);
    if (!plan.canCommit)
    {
        uiMessage_ = plan.message;
        baseFacilityContextMenu_.reset();
        gameAudio_.play(SoundEventId::UiDeny);
        return;
    }
    openedBaseGroundContainerId_ = assetId;
    inventoryOverlayState_.openContainerInventory();
    baseConstructionPanelOpen_ = false; resetBaseFinalDetailsUi();
    deactivateBaseBuildCamera();
    baseFacilityContextMenu_.reset();
    selectedBasePlacedAssetId_.reset();
    selectedBaseFixedFacility_.reset();
    uiMessage_ = "BASE GROUND CONTAINER OPENED";
    gameAudio_.play(SoundEventId::UiConfirm);
    input_.suppressPrimaryPointerUntilRelease();
}

void App::startBaseFixedFacilityPlacement(
    BaseFacilityKind facility,
    BaseFixedFacilityPlacementState::Mode mode)
{
    if (!movableCoreFacility(facility))
    {
        uiMessage_ = "BASE FACILITY CANNOT BE MOVED";
        gameAudio_.play(SoundEventId::UiDeny);
        return;
    }
    const BaseFacilityManagementProjection projection =
        projectBaseFacilityManagement(
            gameSession_.profile(),
            publishedContentRegistry(),
            facility);
    const bool validStatus = mode ==
        BaseFixedFacilityPlacementState::Mode::Install
        ? projection.status == BaseFacilityOperationalStatus::Reserve
        : projection.status == BaseFacilityOperationalStatus::Operational;
    if (!validStatus)
    {
        uiMessage_ = "BASE FACILITY IS NOT AVAILABLE";
        gameAudio_.play(SoundEventId::UiDeny);
        return;
    }
    closeInventory();
    gameFlow_.closeBaseFacility();
    tacticalMapOpen_ = false;
    baseConstructionPanelOpen_ = false; resetBaseFinalDetailsUi();
    baseFacilityContextMenu_.reset();
    selectedBasePlacedAssetId_.reset();
    selectedBaseFixedFacility_ = facility;
    basePlacementState_.reset();
    baseFixedFacilityPlacementState_ =
        BaseFixedFacilityPlacementState{facility, mode, true};
    if (!baseBuildCamera_.active())
        activateBaseBuildCamera();
    uiMessage_ = mode == BaseFixedFacilityPlacementState::Mode::Install
        ? "INSTALL BASE FACILITY | LMB PLACE | ESC CANCEL"
        : "MOVE BASE FACILITY | LMB PLACE | ESC CANCEL";
    input_.suppressPrimaryPointerUntilRelease();
}

void App::openBaseFixedFacility(BaseFacilityKind facility)
{
    if (!gameFlow_.openBaseFacilityForManagement(facility))
    {
        uiMessage_ = "BASE FACILITY IS NOT AVAILABLE";
        baseFacilityContextMenu_.reset();
        gameAudio_.play(SoundEventId::UiDeny);
        return;
    }

    baseConstructionPanelOpen_ = false; resetBaseFinalDetailsUi();
    deactivateBaseBuildCamera();
    baseFacilityContextMenu_.reset();
    selectedBasePlacedAssetId_.reset();
    selectedBaseFixedFacility_.reset();
    if (facility == BaseFacilityKind::Storage)
    {
        gameFlow_.closeBaseFacility();
        openedBaseGroundContainerId_.reset();
        inventoryOverlayState_.openContainerInventory();
    }
    uiMessage_ = "BASE FACILITY FUNCTION OPENED";
    gameAudio_.play(SoundEventId::UiConfirm);
    input_.suppressPrimaryPointerUntilRelease();
}

void App::renderBasePlacementPreview()
{
    if (!pointerWorldPosition_) return;
    const auto language=uiTextRenderer_.language();
    const auto tr=[&](auto en,auto zh){return uiBaseManagementText(language,en,zh);};
    const Vec2 at=baseScreenToWorld(*pointerWorldPosition_);
    SDL_FRect bounds{}; bool allowed{}; std::string label;
    std::optional<SDL_FRect> accessZone;
    if(baseFixedFacilityPlacementState_) {
        const auto kind=baseFixedFacilityPlacementState_->facility;
        const auto &facilities=gameFlow_.baseWorld().facilities();
        const auto facility=std::find_if(facilities.begin(),facilities.end(),[&](const auto &candidate){return candidate.kind==kind;});
        if(facility==facilities.end())return;
        const bool install=baseFixedFacilityPlacementState_->mode==BaseFixedFacilityPlacementState::Mode::Install;
        const auto plan=install?gameFlow_.queryInstallBaseFacilityAt(kind,at):gameFlow_.queryBaseFacilityRepositionAt(kind,at);
        allowed=plan.canCommit;
        bounds={at.x-facility->bounds.size.x/2,at.y-facility->bounds.size.y/2,facility->bounds.size.x,facility->bounds.size.y};
        const auto access=projectBaseFacilityAccessGeometry(at,facility->bounds.size);
        accessZone=SDL_FRect{access.workZone.position.x,access.workZone.position.y,access.workZone.size.x,access.workZone.size.y};
        label=allowed?(install?tr("Install · LMB","可安装 · 左键确认"):tr("Move · LMB","可移动 · 左键确认")):tr("Blocked · choose another spot","位置受阻 · 请选择其他位置");
    } else if(basePlacementState_) {
        const auto *asset=gameSession_.profile().assets.find(basePlacementState_->assetId);
        if(!asset)return;
        const auto &definition=publishedContentRegistry().item(asset->definitionId);
        if(!definition.basePlacement)return;
        const auto size=orientedSize(definition.basePlacement->footprint,basePlacementState_->orientation);
        const auto plan=basePlacementState_->mode==BasePlacementState::Mode::Reposition?
            gameFlow_.queryBaseGroundRepositionAt(asset->instanceId,basePlacementState_->orientation,at):
            gameFlow_.queryBaseGroundDropAt(asset->instanceId,basePlacementState_->quantity,basePlacementState_->orientation,at);
        allowed=plan.canCommit; bounds={at.x-size.x/2,at.y-size.y/2,size.x,size.y};
        label=allowed?tr("Place · LMB / R rotate","可放置 · 左键确认 / R旋转"):tr("Blocked · choose another spot","位置受阻 · 请选择其他位置");
    } else return;
    SDL_SetRenderDrawBlendMode(renderer_,SDL_BLENDMODE_BLEND);
    const auto draw=[&](SDL_FRect area,Uint8 alpha){
        SDL_SetRenderDrawColor(renderer_,allowed?72:220,allowed?180:90,allowed?142:76,alpha);
        SDL_RenderFillRect(renderer_,&area);
        SDL_SetRenderDrawColor(renderer_,allowed?123:240,allowed?213:139,allowed?181:110,255);SDL_RenderRect(renderer_,&area);
    };
    if(accessZone)draw(*accessZone,38);
    draw(bounds,95);
    // Both status words and color distinguish rejection. World geometry and
    // camera scale remain the original authoritative preview projection.
    const SDL_FRect caption{bounds.x,bounds.y-32,std::max(280.0F,bounds.w),28};
    uiFinalPanel(renderer_,caption,!allowed);
    uiFinalText(renderer_,uiTextRenderer_,{caption.x+8,caption.y+4,caption.w-16,21},label,13);
    SDL_SetRenderDrawBlendMode(renderer_,SDL_BLENDMODE_NONE);
}

void App::renderBaseConstructionPanel()
{
    if(!baseConstructionPanelOpen_ || gameFlow_.state()!=GameFlowState::Base)return;
    if(fortificationBuildUi_.category){renderBaseFortificationPanel();return;}
    const auto language=uiTextRenderer_.language();
    const auto tr=[&](auto en,auto zh){return uiBaseManagementText(language,en,zh);};
    uiFinalPanel(renderer_,baseBuildBarBounds());
    uiFinalTextAt(renderer_,uiTextRenderer_,88,574,tr("BASE BUILD","基地建造"),250,15);
    const auto button=[&](int id,SDL_FRect bounds,std::string_view label,bool enabled=true,bool selected=false,int size=14){
        renderFoundationButton(id,bounds,label,enabled,false,selected,{},size);
    };
    button(20000,baseBuildPurchaseTab(),tr("Purchase","购买"),true,baseConstructionPage_==BaseConstructionPage::Purchase);
    button(20001,baseBuildOwnedTab(),tr("Owned","已有"),true,baseConstructionPage_==BaseConstructionPage::Owned);
    button(20002,baseBuildZoomResetButton(),fmt::format(fmt::runtime(tr("View {}%","视图 {}%")),std::lround(baseConstructionZoom()*100)));
    const auto cards=projectUiBaseConstructionCards(gameSession_.profile(),publishedContentRegistry(),
        baseConstructionPage_==BaseConstructionPage::Purchase,language);
    const auto page=projectBaseBuildCatalogPage(cards.size(),baseConstructionCatalogPage_,kBaseBuildCardsPerPage);
    baseConstructionCatalogPage_=page.pageIndex;
    uiFinalTextAt(renderer_,uiTextRenderer_,1050,574,fmt::format("{}/{}",page.pageIndex+1,page.pageCount),136,12);
    const std::array pagingBounds{baseBuildPreviousPageButton(),baseBuildNextPageButton()};
    const std::array pagingEnabled{page.pageIndex>0,page.pageIndex+1<page.pageCount};
    constexpr std::array pagingLabels{"<",">"};
    for(std::size_t index=0;index<2;++index) {
        const int id=20003+static_cast<int>(index);const auto bounds=pagingBounds[index];const auto label=pagingLabels[index];const auto enabled=pagingEnabled[index];
        button(id,bounds,"",enabled);uiFinalText(renderer_,uiTextRenderer_,{bounds.x+15,bounds.y+1,15,16},label,10);
    }
    std::string explanation;
    for(std::size_t i=0;i<page.visibleEntryCount;++i) {
        const auto &row=cards[page.firstEntry+i];const auto box=baseBuildCard(i);
        button(20010+static_cast<int>(i),box,"",row.enabled,row.active);
        uiFinalText(renderer_,uiTextRenderer_,{box.x+8,box.y+4,box.w-16,19},row.title,13);
        uiFinalText(renderer_,uiTextRenderer_,{box.x+8,box.y+25,box.w-16,16},row.facts,11);
        uiFinalText(renderer_,uiTextRenderer_,{box.x+8,box.y+42,box.w-16,16},row.timing,11);
        uiFinalText(renderer_,uiTextRenderer_,{box.x+8,box.y+60,box.w-16,18},row.action,12,1,
            row.enabled?SDL_Color{144,208,185,255}:SDL_Color{192,165,140,255});
        if(pointerWorldPosition_ && uiContains(box,*pointerWorldPosition_))
            explanation=row.title+"\n"+row.facts+"\n"+row.timing+"\n"+row.action+"\n"+row.explanation;
    }
    if(cards.empty())uiFinalTextAt(renderer_,uiTextRenderer_,386,618,tr("No facilities in this list","此页暂无设施"),620,14);
    const auto resources=projectBaseConstruction(gameSession_.profile(),publishedContentRegistry());
    uiFinalTextAt(renderer_,uiTextRenderer_,370,570,
        fmt::format(fmt::runtime(tr("Material {}/{} · Workers {}/{}","材料 {}/{} · 可用人员 {}/{}")),resources.materialUnits,
            resources.maximumMaterialUnits,resources.availableWorkers,resources.totalWorkers),540,11);
    renderBaseFortificationCategoryButton();
    renderFoundationButton(20005,uiBaseManagementDetailsButtonRect(),tr("Details / feedback","详情 / 反馈"),true,false,baseFinalDetailsOpen_,{},12);
    renderBaseOperationsOverview();renderBaseFacilityInspector();
    if(selectedBaseFixedFacility_ && pointerWorldPosition_) {
        const auto projection=projectBaseFacilityManagement(gameSession_.profile(),publishedContentRegistry(),*selectedBaseFixedFacility_);
        for(std::size_t i=0;i<projection.quickActions.size();++i)if(uiContains(baseFacilityQuickActionButton(i),*pointerWorldPosition_)) {
            const auto &action=projection.quickActions[i];
            explanation=uiBaseQuickActionTitle(action.kind,language)+"\n"+localizeUiText(language,action.message);
            if(action.constructionProjectId)for(const auto &project:projectBaseConstructionCatalog(gameSession_.profile(),publishedContentRegistry()))
                if(project.definitionId==*action.constructionProjectId)explanation+=fmt::format(fmt::runtime(tr("\nMaterial {} · Workers {} · {} min","\n材料 {} · 人员 {} · {} 分钟")),project.materialCost,project.workerCount,project.durationMinutes);
        }
    }
    if(!uiMessage_.empty())explanation+=(explanation.empty()?"":"\n\n")+tr("Last action: ","操作反馈：")+localizeUiText(language,uiMessage_);
    if(baseFinalDetailsOpen_) {
        if(explanation.empty())explanation=tr("Hover a project or action to inspect its conditions.","悬停建设项或操作，查看条件和最近反馈。");
        const auto box=uiBaseManagementExplanationRect();uiFinalPanel(renderer_,box);
        uiFinalTextAt(renderer_,uiTextRenderer_,box.x+16,box.y+12,tr("Details · wheel to read","说明 · 滚轮查看"),box.w-32,14);
        if(baseFinalFeedbackKey_!=explanation){baseFinalFeedbackKey_=explanation;baseFinalFeedbackScroll_=0;}
        renderUiBaseManagementFeedback(renderer_,uiTextRenderer_,{box.x+16,box.y+42,box.w-32,box.h-54},explanation,baseFinalFeedbackScroll_);
    }
    uiFinalText(renderer_,uiTextRenderer_,uiBaseManagementFeedbackRect(),
        uiMessage_.empty()?tr("B / Esc close · WASD / RMB drag pan · Wheel zoom · LMB select · RMB actions","B / Esc关闭 · WASD / 右键拖动平移 · 滚轮缩放 · 左键选择 · 右键操作"):tr("Feedback · ","反馈 · ")+localizeUiText(language,uiMessage_),11);
    // Menus are topmost, including when a failed command has a long message.
    renderBaseFacilityContextMenu();
    SDL_SetRenderDrawBlendMode(renderer_,SDL_BLENDMODE_NONE);
}

void App::renderBaseOperationsOverview()
{
    const auto language=uiTextRenderer_.language();const auto tr=[&](auto en,auto zh){return uiBaseManagementText(language,en,zh);};
    const auto projection=projectBaseOperationsOverview(gameSession_.profile(),publishedContentRegistry());
    const auto page=projectBaseOperationsOverviewPage(projection,baseOperationsOverviewFilter_,baseOperationsOverviewPage_);
    baseOperationsOverviewPage_=page.pageIndex;const auto box=baseOperationsOverviewBounds();uiFinalPanel(renderer_,box);
    uiFinalTextAt(renderer_,uiTextRenderer_,box.x+12,box.y+8,tr("BASE OPERATIONS · select to locate","基地运转 · 点击定位"),box.w-24,14);
    constexpr std::array filters{BaseOperationsOverviewFilter::All,BaseOperationsOverviewFilter::Attention,BaseOperationsOverviewFilter::InProgress,BaseOperationsOverviewFilter::Ready};
    const std::array labels{tr("All","全部"),tr("Action","需处理"),tr("Active","进行中"),tr("Ready","已就绪")};
    for(std::size_t i=0;i<filters.size();++i) {
        const auto filtered=projectBaseOperationsOverviewPage(projection,filters[i],0);
        renderFoundationButton(20100+static_cast<int>(i),baseOperationsOverviewFilterButton(i),fmt::format("{} {}",labels[i],filtered.matchingEntryCount),
            true,false,filters[i]==baseOperationsOverviewFilter_,{},11);
    }
    if(!page.visibleEntryCount)uiFinalTextAt(renderer_,uiTextRenderer_,box.x+12,box.y+83,
        projection.entries.empty()?tr("No active operations","暂无运转事项"):tr("No matches in this filter","此筛选下暂无事项"),box.w-24,14);
    for(std::size_t i=0;i<page.visibleEntryCount;++i) {
        const auto &entry=projection.entries[page.entryIndices[i]];const auto row=baseOperationsOverviewRow(i);
        std::string label=uiBaseFacilityTitle(entry.facility,language)+" · "+uiBaseOperationTitle(entry.kind,language);
        if(entry.remainingMinutes)label+=" · "+uiBaseRemainingTime(entry.remainingMinutes,language);
        if(entry.paused)label+=tr(" · Paused"," · 暂停");
        renderFoundationButton(20110+static_cast<int>(i),row,label,true,false,selectedBaseFixedFacility_==entry.facility,{},12);
    }
    renderFoundationButton(20120,baseOperationsOverviewPreviousPageButton(),"<",page.pageIndex>0,false,false,{},11);
    renderFoundationButton(20121,baseOperationsOverviewNextPageButton(),">",page.pageIndex+1<page.pageCount,false,false,{},11);
    uiFinalTextAt(renderer_,uiTextRenderer_,box.x+150,box.y+212,fmt::format("{}/{}",page.pageIndex+1,page.pageCount),100,12);
}

void App::renderBaseFacilityInspector()
{
    if(!selectedBasePlacedAssetId_ && !selectedBaseFixedFacility_)return;
    const auto language=uiTextRenderer_.language();const auto tr=[&](auto en,auto zh){return uiBaseManagementText(language,en,zh);};
    const auto box=baseFacilityInspectorBounds();uiFinalPanel(renderer_,box);
    if(selectedBaseFixedFacility_) {
        const auto p=projectBaseFacilityManagement(gameSession_.profile(),publishedContentRegistry(),*selectedBaseFixedFacility_);
        uiFinalTextAt(renderer_,uiTextRenderer_,box.x+16,box.y+12,uiBaseFacilityTitle(p.kind,language),box.w-32,18);
        uiFinalTextAt(renderer_,uiTextRenderer_,box.x+16,box.y+44,uiBaseFacilityStatus(p.status,language)+" · "+
            (p.level?fmt::format(fmt::runtime(tr("Level {}","等级 {}")),*p.level):tr("Fixed service","固定服务")),box.w-32,14);
        std::string primary,secondary;
        if(p.kind==BaseFacilityKind::Dormitory) {
            if(const auto residents=projectBaseResidentWorldStatus(gameSession_.profile(),p.kind)) {
                primary=baseResidentWorldPrimaryLabel(*residents);secondary=baseResidentWorldWorkforceLabel(*residents);
            }
        } else if(const auto resources=projectBaseResourceFlowWorldStatus(gameSession_.profile(),publishedContentRegistry(),p.kind)) {
            primary=baseResourceFlowWorldPrimaryLabel(*resources);secondary=baseResourceFlowWorldSecondaryLabel(*resources);
        } else {
            primary=p.staffingApplicable?tr("Worker: ","工作人员：")+(p.assignedWorker?localizeUiText(language,baseResidentProfessionName(*p.assignedWorker)):tr("Unassigned","未安排")):
                tr("No worker required","无需工作人员");
            secondary=tr("Task: ","当前任务：")+localizeUiText(language,baseFacilityTaskName(p.task));
            if(p.remainingMinutes)secondary+=fmt::format(fmt::runtime(tr(" · {} min left"," · 剩余 {} 分钟")),p.remainingMinutes);
        }
        uiFinalTextAt(renderer_,uiTextRenderer_,box.x+16,box.y+75,primary,box.w-32,13);
        uiFinalTextAt(renderer_,uiTextRenderer_,box.x+16,box.y+101,secondary,box.w-32,13);
        for(std::size_t i=0;i<p.quickActions.size();++i) {
            const auto &action=p.quickActions[i];auto label=uiBaseQuickActionTitle(action.kind,language);
            const bool canActivate = action.kind == BaseFacilityQuickActionKind::StartResidentTreatment || action.canCommit;
            if(!canActivate)label+=tr(" · unavailable"," · 不可用");
            renderFoundationButton(20200+static_cast<int>(i),baseFacilityQuickActionButton(i),label,canActivate,
                action.kind==BaseFacilityQuickActionKind::CancelUpgrade || action.kind==BaseFacilityQuickActionKind::CancelManufacturing,
                false,localizeUiText(language,action.message),13);
        }
        if(movableCoreFacility(p.kind))renderFoundationButton(20210,baseFacilityQuickActionButton(p.quickActions.size()),
            p.status==BaseFacilityOperationalStatus::Reserve?tr("Install","安装设施"):tr("Move","移动设施"),
            p.status!=BaseFacilityOperationalStatus::Unavailable,false,false,{},13);
    } else {
        const auto *asset=gameSession_.profile().assets.find(*selectedBasePlacedAssetId_);
        if(!asset){selectedBasePlacedAssetId_.reset();return;}
        const auto &definition=publishedContentRegistry().item(asset->definitionId);
        std::size_t contents{};
        for(const auto &[id,item]:gameSession_.profile().assets.records()) {
            static_cast<void>(id);const auto *stored=std::get_if<StoredAssetLocation>(&item.location);
            if(stored && stored->container.kind==ProfileContainerKind::AssetCompartment && stored->container.ownerAssetId==asset->instanceId)++contents;
        }
        uiFinalTextAt(renderer_,uiTextRenderer_,box.x+16,box.y+12,definition.displayName,box.w-32,18);
        uiFinalTextAt(renderer_,uiTextRenderer_,box.x+16,box.y+47,tr("Installed · No worker required","已放置 · 无需工作人员"),box.w-32,14);
        uiFinalTextAt(renderer_,uiTextRenderer_,box.x+16,box.y+80,fmt::format(fmt::runtime(tr("Stored stacks {}","内部物品堆 {}")),contents),box.w-32,14);
        uiFinalTextAt(renderer_,uiTextRenderer_,box.x+16,box.y+112,tr("Empty the container before recovering it.","收回前需清空容器；物品归属由原命令检查。"),box.w-32,13);
        const std::array labels{tr("Open","打开功能"),tr("Move","移动设施"),tr("Recover empty","收回空容器")};
        for(std::size_t i=0;i<labels.size();++i)renderFoundationButton(20220+static_cast<int>(i),basePlacedFacilityInspectorButton(i,3),labels[i],
            i!=2 || contents==0,false,false,{},13);
    }
}

void App::renderBaseFacilityContextMenu()
{
    if(!baseConstructionPanelOpen_ || !baseFacilityContextMenu_)return;
    const auto &menu=*baseFacilityContextMenu_;const auto language=uiTextRenderer_.language();
    const auto tr=[&](auto en,auto zh){return uiBaseManagementText(language,en,zh);};
    std::vector<BaseFacilityQuickActionProjection> actions;
    if(menu.fixedFacility && menu.mode!=BaseFacilityContextMenuMode::Facility) {
        const auto p=projectBaseFacilityManagement(gameSession_.profile(),publishedContentRegistry(),*menu.fixedFacility);
        for(const auto &action:p.quickActions) {
            const auto k=action.kind;
            if((menu.mode==BaseFacilityContextMenuMode::ResourceFlowArea && k==BaseFacilityQuickActionKind::OpenFunction) ||
                (menu.mode==BaseFacilityContextMenuMode::WorkforceStation && (k==BaseFacilityQuickActionKind::AssignBestWorker || k==BaseFacilityQuickActionKind::ClearWorker || k==BaseFacilityQuickActionKind::AutoFillWorkers)) ||
                (menu.mode==BaseFacilityContextMenuMode::ResidentArea && (k==BaseFacilityQuickActionKind::OpenFunction || k==BaseFacilityQuickActionKind::AutoFillWorkers)))actions.push_back(action);
        }
        if(actions.empty())return;
        uiFinalPanel(renderer_,baseFacilityContextMenuBounds(menu.position,actions.size()));
        for(std::size_t i=0;i<actions.size();++i) {
            const auto &action=actions[i];auto label=uiBaseQuickActionTitle(action.kind,language);
            if(!action.canCommit)label+=tr(" · unavailable"," · 不可用");
            renderFoundationButton(20300+static_cast<int>(i),baseFacilityContextMenuRow(menu.position,i,actions.size()),label,
                action.canCommit,false,false,localizeUiText(language,action.message),13);
        }
        return;
    }
    const std::size_t count=menu.assetId?3:menu.fixedFacility && movableCoreFacility(*menu.fixedFacility)?2:1;
    uiFinalPanel(renderer_,baseFacilityContextMenuBounds(menu.position,count));
    const std::array labels{tr("Open","打开功能"),tr("Move","移动设施"),tr("Recover empty","收回空容器")};
    for(std::size_t i=0;i<count;++i)renderFoundationButton(20300+static_cast<int>(i),baseFacilityContextMenuRow(menu.position,i,count),labels[i],true,false,false,{},14);
}

int App::baseManagementActionAt(MousePosition position) const
{
    if(!baseConstructionPanelOpen_ || gameFlow_.state()!=GameFlowState::Base)return 0;
    const auto hit=[&](SDL_FRect r){return contains(r,position);};
    if(fortificationBuildUi_.category) {
        namespace layout=fortification_ui;
        const auto &s=fortificationBuildUi_;
        if(hit(layout::category))return 20500;
        if(s.menu) {
            for(unsigned i=0;i<3;++i)if(hit(layout::menuRow(s.menuAt,i)))return 20520+static_cast<int>(i);
            return 0;
        }
        if(hit(uiBaseManagementDetailsButtonRect()))return 20005;
        if(hit(layout::purchase))return 20501;if(hit(layout::owned))return 20502;
        if(hit(layout::zoom))return 20503;if(hit(layout::previous))return 20504;if(hit(layout::next))return 20505;
        std::size_t count=baseConstructionPage_==BaseConstructionPage::Purchase?1:0;
        if(baseConstructionPage_==BaseConstructionPage::Owned)for(const auto &[id,record]:gameSession_.profile().baseFortifications.instances) {
            static_cast<void>(id);if(!record.slot)++count;
        }
        const auto page=projectBaseBuildCatalogPage(count,baseConstructionCatalogPage_,layout::pageSize);
        for(std::size_t i=0;i<page.visibleEntryCount;++i)if(hit(layout::card(i)))return 20510+static_cast<int>(i);
        return 0;
    }
    if(baseFacilityContextMenu_) {
        const auto &menu=*baseFacilityContextMenu_;std::size_t count{};
        if(menu.fixedFacility && menu.mode!=BaseFacilityContextMenuMode::Facility) {
            const auto p=projectBaseFacilityManagement(gameSession_.profile(),publishedContentRegistry(),*menu.fixedFacility);
            for(const auto &action:p.quickActions) {
                const auto k=action.kind;
                if((menu.mode==BaseFacilityContextMenuMode::ResourceFlowArea && k==BaseFacilityQuickActionKind::OpenFunction) ||
                    (menu.mode==BaseFacilityContextMenuMode::WorkforceStation && (k==BaseFacilityQuickActionKind::AssignBestWorker || k==BaseFacilityQuickActionKind::ClearWorker || k==BaseFacilityQuickActionKind::AutoFillWorkers)) ||
                    (menu.mode==BaseFacilityContextMenuMode::ResidentArea && (k==BaseFacilityQuickActionKind::OpenFunction || k==BaseFacilityQuickActionKind::AutoFillWorkers)))++count;
            }
        } else count=menu.assetId?3:menu.fixedFacility && movableCoreFacility(*menu.fixedFacility)?2:1;
        for(std::size_t i=0;i<count;++i)if(hit(baseFacilityContextMenuRow(menu.position,i,count)))return 20300+static_cast<int>(i);
        return 0;
    }
    if(hit(uiBaseManagementDetailsButtonRect()))return 20005;
    if(hit(fortification_ui::category))return 20500;
    if(hit(baseBuildPurchaseTab()))return 20000;if(hit(baseBuildOwnedTab()))return 20001;
    if(hit(baseBuildZoomResetButton()))return 20002;if(hit(baseBuildPreviousPageButton()))return 20003;if(hit(baseBuildNextPageButton()))return 20004;
    const auto catalog=projectBaseBuildCatalogPage(baseBuildCatalogEntryCount(),baseConstructionCatalogPage_,kBaseBuildCardsPerPage);
    for(std::size_t i=0;i<catalog.visibleEntryCount;++i)if(hit(baseBuildCard(i)))return 20010+static_cast<int>(i);
    for(std::size_t i=0;i<4;++i)if(hit(baseOperationsOverviewFilterButton(i)))return 20100+static_cast<int>(i);
    if(hit(baseOperationsOverviewPreviousPageButton()))return 20120;if(hit(baseOperationsOverviewNextPageButton()))return 20121;
    const auto overview=projectBaseOperationsOverview(gameSession_.profile(),publishedContentRegistry());
    const auto page=projectBaseOperationsOverviewPage(overview,baseOperationsOverviewFilter_,baseOperationsOverviewPage_);
    for(std::size_t i=0;i<page.visibleEntryCount;++i)if(hit(baseOperationsOverviewRow(i)))return 20110+static_cast<int>(i);
    if(selectedBaseFixedFacility_) {
        const auto p=projectBaseFacilityManagement(gameSession_.profile(),publishedContentRegistry(),*selectedBaseFixedFacility_);
        for(std::size_t i=0;i<p.quickActions.size();++i)if(hit(baseFacilityQuickActionButton(i)))return 20200+static_cast<int>(i);
        if(movableCoreFacility(p.kind) && hit(baseFacilityQuickActionButton(p.quickActions.size())))return 20210;
    } else if(selectedBasePlacedAssetId_ && gameSession_.profile().assets.find(*selectedBasePlacedAssetId_)) {
        for(std::size_t i=0;i<3;++i)if(hit(basePlacedFacilityInspectorButton(i,3)))return 20220+static_cast<int>(i);
    }
    return 0;
}

bool App::handleBaseFinalDetailsClick(MousePosition position)
{
    if(!baseConstructionPanelOpen_ || baseFacilityContextMenu_ || fortificationBuildUi_.menu)return false;
    const Vec2 point{position.x,position.y};
    if(uiContains(uiBaseManagementDetailsButtonRect(),point)) {
        baseFinalDetailsOpen_=!baseFinalDetailsOpen_;
        baseFinalFeedbackKey_.clear();baseFinalFeedbackScroll_=0;
        input_.suppressPrimaryPointerUntilRelease();
        return true;
    }
    return baseFinalDetailsOpen_ && uiContains(uiBaseManagementExplanationRect(),point);
}
