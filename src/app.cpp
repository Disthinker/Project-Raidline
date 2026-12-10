// Implementation of the App class
#include "app.h"
#include "home_town_rooms.h"
#include "ui_field_canvas.h"
#include "ui_pixel_font.h"
#include "ui_raid_world_viewport.h"
#include "authored_player_sprite.h"
#include "ui_raid_illumination.h"
#include "ui_weapon_optic_view.h"
#include "base_siege_warning_layout.h"
#include "base_wish_expedition.h"
#include "first_raid_guidance.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>

#include <SDL3_image/SDL_image.h>
#include <fmt/core.h>

#include "content_registry.h"
#include "developer_runtime_panel.h"
#include "developer_range_panel.h"
#include "developer_test_range.h"
#include "frame_timing.h"
#include "alpha_content_ids.h"
#include "base_build_catalog_presentation.h"
#include "base_facility_management.h"
#include "base_morale_domain.h"
#include "inventory_transfer.h"
#include "loadout_progression.h"
#include "profile_container_presentation.h"
#include "raid_camera.h"
#include "raid_space_signage.h"
#include "raid_tactical_map_presentation.h"

namespace
{
    bool sameItemContextView(const ProfileInventoryPresentation &, const ProfileInventoryPresentation &);
    SoundEventId weaponShotSound(const std::optional<DeveloperWeaponTuningSnapshot> &tuning) {
        // Immutable original model timbre, independent of the instance selector.
        return tuning && tuning->weaponUse.automaticFire ? SoundEventId::WeaponRifleFire : SoundEventId::WeaponPistolFire;
    }
    const char *lightStateLabel(const WeaponLightProjection &light);
    constexpr int kWindowWidth{1280};
    constexpr int kWindowHeight{720};

    constexpr SDL_FRect kRaidChart{
        kRaidTacticalChart.position.x, kRaidTacticalChart.position.y,
        kRaidTacticalChart.size.x, kRaidTacticalChart.size.y};
    constexpr SDL_FRect kRaidChalkUndo{904.0F, 668.0F, 112.0F, 28.0F};
    constexpr SDL_FRect kRaidChalkClear{1024.0F, 668.0F, 112.0F, 28.0F};
    constexpr int kRaidChalkUndoAction = 23101;
    constexpr int kRaidChalkClearAction = 23102;

    constexpr float kBaseBuildCameraPanSpeed{720.0F};
    constexpr float kBaseOperationNoticeLifetimeSeconds{9.0F};
    constexpr std::size_t kBaseBuildCardsPerPage{4U};

    constexpr int kScavengerSpriteWidth{64};
    constexpr int kScavengerSpriteHeight{80};

    constexpr float kScavengerMoveSourceFrameWidth{256.0f};
    constexpr float kScavengerMoveSourceFrameHeight{320.0f};

    constexpr float kScavengerMoveLeftRowY{0.0f};
    constexpr float kScavengerMoveRightRowY{320.0f};

    constexpr std::size_t kScavengerMoveFrameCount{6};

    constexpr float kEnemySpriteWidth{64.0f};
    constexpr float kEnemySpriteHeight{80.0f};

    constexpr float kEnemyMoveSourceFrameWidth{256.0f};
    constexpr float kEnemyMoveSourceFrameHeight{320.0f};

    constexpr float kEnemyMoveLeftRowY{0.0f};
    constexpr float kEnemyMoveRightRowY{320.0f};

    constexpr std::size_t kEnemyMoveFrameCount{6};
    constexpr float kInventoryCellSize{64.0f};
    constexpr float kInventoryPanelPadding{16.0f};
    constexpr float kInventoryHeaderHeight{32.0f};
    constexpr float kInventoryPanelsGap{24.0f};
    constexpr float kInventoryPanelY{72.0f};
    constexpr float kInventoryDropWidth{96.0f};
    constexpr float kStashCellSize{20.0F};
    constexpr float kStashPanelX{410.0F};
    constexpr float kStashPanelY{90.0F};
    constexpr float kStashPanelWidth{460.0F};
    constexpr float kStashPanelHeight{380.0F};
    constexpr float kStashGridX{440.0F};
    constexpr float kStashGridY{200.0F};
    constexpr float kFlowPanelX{340.0F};
    constexpr float kFlowPanelY{140.0F};
    constexpr float kFlowPanelWidth{600.0F};
    constexpr float kFlowPanelHeight{440.0F};
    constexpr float kFlowButtonX{500.0F};
    constexpr float kFlowButtonY{500.0F};
    constexpr float kFlowButtonWidth{280.0F};
    constexpr float kFlowButtonHeight{60.0F};
    constexpr float kBaseStashX{668.0F};
    constexpr float kBaseStashY{132.0F};
    constexpr float kBaseStashCellSize{24.0F};
    constexpr float kBaseStashWithRecoveryY{118.0F};
    constexpr float kBaseStashWithRecoveryCellSize{16.0F};
    constexpr float kBaseIntakeX{668.0F};
    constexpr float kBaseIntakeY{398.0F};
    constexpr float kBaseIntakeCellSize{20.0F};
    constexpr float kBasePocketCellSize{28.0F};
    constexpr std::array<EquipmentSlotKind, 3> kWeaponEquipmentSlots{
        EquipmentSlotKind::PrimaryWeapon,
        EquipmentSlotKind::SecondaryWeapon,
        EquipmentSlotKind::Sidearm};
    constexpr std::array<EquipmentSlotKind, 8> kProfileEquipmentSlots{
        EquipmentSlotKind::PrimaryWeapon,
        EquipmentSlotKind::SecondaryWeapon,
        EquipmentSlotKind::Sidearm,
        EquipmentSlotKind::Helmet,
        EquipmentSlotKind::BodyArmor,
        EquipmentSlotKind::ChestRig,
        EquipmentSlotKind::Backpack,EquipmentSlotKind::QuickMelee};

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

    const char *baseOperationalTierName(BaseOperationalTier tier) noexcept
    {
        switch (tier)
        {
        case BaseOperationalTier::Critical:
            return "CRITICAL";
        case BaseOperationalTier::Strained:
            return "STRAINED";
        case BaseOperationalTier::Stable:
            return "STABLE";
        case BaseOperationalTier::Supported:
            return "SUPPORTED";
        }
        return "UNKNOWN";
    }

    const char *baseResourceKindName(BaseResourceKind kind) noexcept
    {
        switch (kind)
        {
        case BaseResourceKind::Food:
            return "FOOD";
        case BaseResourceKind::Hygiene:
            return "HYGIENE";
        case BaseResourceKind::Morale:
            return "OPERATIONS SUPPORT";
        case BaseResourceKind::Security:
            return "SECURITY";
        }
        return "UNKNOWN";
    }

    std::string formatWorldMinutesRemaining(
        std::uint64_t totalMinutes)
    {
        const std::uint64_t days = totalMinutes / kWorldMinutesPerDay;
        const std::uint64_t remainder = totalMinutes % kWorldMinutesPerDay;
        const std::uint64_t hours = remainder / 60U;
        const std::uint64_t minutes = remainder % 60U;
        return fmt::format("{}D {:02}H {:02}M", days, hours, minutes);
    }

    // Legacy click-page geometry remains only for the supply/deployment
    // adapters while Profile inventory uses drag-and-drop.
    SDL_FRect baseActionButton(std::size_t index) noexcept
    {
        return SDL_FRect{
            570.0F + static_cast<float>(index) * 130.0F,
            548.0F,
            120.0F,
            42.0F};
    }







    SDL_FRect baseBuildBarBounds() noexcept
    {
        return SDL_FRect{70.0F, 566.0F, 1140.0F, 134.0F};
    }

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

    SDL_FRect baseFacilityInspectorBounds() noexcept
    {
        return uiBaseManagementInspectorRect();
    }

    SDL_FRect baseOperationsOverviewBounds() noexcept
    {
        return SDL_FRect{812.0F, 64.0F, 398.0F, 244.0F};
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

    const char *baseFacilityStatusName(
        BaseFacilityOperationalStatus status) noexcept
    {
        switch (status)
        {
        case BaseFacilityOperationalStatus::Operational:
            return "OPERATIONAL";
        case BaseFacilityOperationalStatus::Reserve:
            return "IN RESERVE";
        case BaseFacilityOperationalStatus::Unavailable:
            return "UNAVAILABLE";
        }
        return "UNKNOWN";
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

    const char *baseFacilityWorldServiceStatusName(
        BaseFacilityWorldServiceStatus status) noexcept
    {
        switch (status)
        {
        case BaseFacilityWorldServiceStatus::Ready:
            return "READY";
        case BaseFacilityWorldServiceStatus::Working:
            return "WORKING";
        case BaseFacilityWorldServiceStatus::OutputReady:
            return "OUTPUT READY";
        case BaseFacilityWorldServiceStatus::NeedsStaff:
            return "NEEDS STAFF";
        case BaseFacilityWorldServiceStatus::Blocked:
            return "BLOCKED";
        }
        return "UNKNOWN";
    }

    SDL_Color baseFacilityWorldServiceColor(
        BaseFacilityWorldServiceStatus status) noexcept
    {
        switch (status)
        {
        case BaseFacilityWorldServiceStatus::Ready:
            return SDL_Color{126, 224, 174, 255};
        case BaseFacilityWorldServiceStatus::Working:
            return SDL_Color{232, 180, 84, 255};
        case BaseFacilityWorldServiceStatus::OutputReady:
            return SDL_Color{108, 210, 240, 255};
        case BaseFacilityWorldServiceStatus::NeedsStaff:
            return SDL_Color{238, 130, 72, 255};
        case BaseFacilityWorldServiceStatus::Blocked:
            return SDL_Color{226, 84, 78, 255};
        }
        return SDL_Color{174, 188, 180, 255};
    }

    const char *baseFacilityWorkSocketName(
        BaseFacilityWorkSocketKind kind) noexcept
    {
        switch (kind)
        {
        case BaseFacilityWorkSocketKind::StorageHandling:
            return "STORAGE HANDLING";
        case BaseFacilityWorkSocketKind::MedicalBed:
            return "MEDICAL BED";
        case BaseFacilityWorkSocketKind::DormitoryBunk:
            return "DORMITORY BUNK";
        case BaseFacilityWorkSocketKind::KitchenProcessing:
            return "KITCHEN STATION";
        case BaseFacilityWorkSocketKind::WorkshopBench:
            return "WORKBENCH";
        }
        return "WORK POINT";
    }

    const char *baseFacilityWorkerWorldStatusName(
        BaseFacilityWorkerWorldStatus status) noexcept
    {
        switch (status)
        {
        case BaseFacilityWorkerWorldStatus::Missing:
            return "MISSING";
        case BaseFacilityWorkerWorldStatus::Idle:
            return "IDLE";
        case BaseFacilityWorkerWorldStatus::Working:
            return "WORKING";
        case BaseFacilityWorkerWorldStatus::Paused:
            return "PAUSED";
        }
        return "MISSING";
    }

    const char *baseFacilityWorkerProfessionName(
        BaseResidentProfession profession) noexcept
    {
        switch (profession)
        {
        case BaseResidentProfession::General:
            return "GENERAL";
        case BaseResidentProfession::Medical:
            return "MEDICAL";
        case BaseResidentProfession::Engineering:
            return "ENGINEERING";
        case BaseResidentProfession::Combat:
            return "COMBAT";
        }
        return "UNKNOWN";
    }

    SDL_Color baseFacilityWorkerWorldColor(
        BaseFacilityWorkerWorldStatus status) noexcept
    {
        switch (status)
        {
        case BaseFacilityWorkerWorldStatus::Missing:
            return SDL_Color{230, 102, 78, 255};
        case BaseFacilityWorkerWorldStatus::Idle:
            return SDL_Color{154, 190, 170, 255};
        case BaseFacilityWorkerWorldStatus::Working:
            return SDL_Color{240, 190, 84, 255};
        case BaseFacilityWorkerWorldStatus::Paused:
            return SDL_Color{214, 132, 76, 255};
        }
        return SDL_Color{174, 188, 180, 255};
    }

    std::string baseFacilityWorkerWorldLabel(
        const BaseFacilityWorkerWorldProjection &projection)
    {
        if (!projection.profession.has_value())
            return "WORKER | MISSING";
        std::string label = fmt::format(
            "WORKER | {} | {}",
            baseFacilityWorkerProfessionName(*projection.profession),
            baseFacilityWorkerWorldStatusName(projection.status));
        if (projection.status == BaseFacilityWorkerWorldStatus::Working &&
            projection.remainingMinutes > 0U)
        {
            label += fmt::format(" | {} MIN", projection.remainingMinutes);
        }
        return label;
    }

    SDL_Color baseResidentWorldColor(
        BaseResidentWorldStatus status) noexcept
    {
        switch (status)
        {
        case BaseResidentWorldStatus::Empty:
            return SDL_Color{126, 138, 134, 255};
        case BaseResidentWorldStatus::Stable:
            return SDL_Color{122, 202, 166, 255};
        case BaseResidentWorldStatus::Injured:
            return SDL_Color{232, 176, 82, 255};
        case BaseResidentWorldStatus::Overcrowded:
            return SDL_Color{226, 98, 76, 255};
        }
        return SDL_Color{174, 188, 180, 255};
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

    SDL_Color baseResourceFlowWorldColor(
        BaseResourceFlowWorldStatus status) noexcept
    {
        switch (status)
        {
        case BaseResourceFlowWorldStatus::Empty:
            return SDL_Color{126, 138, 134, 255};
        case BaseResourceFlowWorldStatus::Available:
            return SDL_Color{126, 174, 218, 255};
        case BaseResourceFlowWorldStatus::Prepared:
            return SDL_Color{122, 202, 166, 255};
        case BaseResourceFlowWorldStatus::Shortage:
            return SDL_Color{226, 112, 76, 255};
        }
        return SDL_Color{174, 188, 180, 255};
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

    std::string baseFacilityWorldServiceLabel(
        const BaseFacilityWorldServiceProjection &projection)
    {
        std::string label = baseFacilityWorldServiceStatusName(
            projection.status);
        if (projection.status == BaseFacilityWorldServiceStatus::Working &&
            projection.remainingMinutes > 0U)
        {
            label += fmt::format(" | {} MIN", projection.remainingMinutes);
        }
        return label;
    }

    const char *baseFacilityQuickActionName(
        BaseFacilityQuickActionKind action) noexcept
    {
        switch (action)
        {
        case BaseFacilityQuickActionKind::OpenFunction:
            return "OPEN DETAILS";
        case BaseFacilityQuickActionKind::AssignBestWorker:
            return "ASSIGN WORKER";
        case BaseFacilityQuickActionKind::ClearWorker:
            return "CLEAR WORKER";
        case BaseFacilityQuickActionKind::StartUpgrade:
            return "START UPGRADE";
        case BaseFacilityQuickActionKind::CancelUpgrade:
            return "CANCEL UPGRADE";
        case BaseFacilityQuickActionKind::CollectManufacturing:
            return "COLLECT OUTPUT";
        case BaseFacilityQuickActionKind::CancelManufacturing:
            return "CANCEL PRODUCTION";
        case BaseFacilityQuickActionKind::StartResidentTreatment:
            return "START TREATMENT";
        case BaseFacilityQuickActionKind::AutoFillWorkers:
            return "AUTO-FILL STAFF";
        }
        return "UNKNOWN ACTION";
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

    SDL_FRect baseFacilityStaffingButton() noexcept
    {
        return SDL_FRect{170.0F, 530.0F, 240.0F, 42.0F};
    }

    SDL_FRect baseFacilityUpgradeButton() noexcept
    {
        return SDL_FRect{430.0F, 530.0F, 240.0F, 42.0F};
    }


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
    SDL_FRect equipmentSlotRect(EquipmentSlotKind slot, const UiFieldCanvas *canvas = nullptr) noexcept
    {
        if (canvas) return canvas->bounds(fieldSlotId(slot));
        const auto r=profileEquipmentBounds(slot);
        return {r.x,r.y,r.width,r.height};
    }

    SDL_FRect installedMagazineRect(EquipmentSlotKind slot, const UiFieldCanvas *canvas = nullptr) noexcept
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

    std::optional<std::pair<EquipmentSlotKind, AssetInstanceId>>
    firstEquippedWeapon(const ProfileState &profile) noexcept
    {
        for (const EquipmentSlotKind slot : kWeaponEquipmentSlots)
        {
            if (const auto weapon = equippedAsset(profile, slot))
            {
                return std::pair{slot, *weapon};
            }
        }
        return std::nullopt;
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

    bool contains(const SDL_FRect &rect, MousePosition point) noexcept
    {
        return point.x >= rect.x && point.y >= rect.y &&
               point.x < rect.x + rect.w && point.y < rect.y + rect.h;
    }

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
        const ProfileInventoryPresentation *presentation = nullptr, const UiFieldCanvas *canvas = nullptr)
    {
        const ProfileInventoryPresentation fallback;
        const auto &state=presentation?*presentation:fallback;
        const auto &content=publishedContentRegistry();
        std::vector<ProfileGridView> result;
        const auto append=[&](ProfileContainerId container,float x,float y,float cell,
                              InventoryGridSize window,std::string label,
                              std::optional<SDL_FRect> panelClip=std::nullopt) {
            ProfileInventoryViewport v{profileContainerSize(profile,content,container),window,
                state.originFor(container),x,y,cell,
                container.kind==ProfileContainerKind::Stash};
            // Personal grids are continuous and scroll as one module.
            if(panelClip) v.origin={}; else v.clamp();
            const auto c=v.clip();SDL_FRect clip{c.x,c.y,c.width,c.height};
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

    const char *baseSupplyCategoryName(BaseSupplyCategory category) noexcept
    {
        switch (category)
        {
        case BaseSupplyCategory::Food:
            return "FOOD";
        case BaseSupplyCategory::Medical:
            return "MEDICAL";
        case BaseSupplyCategory::Recreation:
            return "RECREATION";
        case BaseSupplyCategory::Security:
            return "SECURITY";
        }
        return "UNKNOWN";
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

    std::optional<BaseFacilityDefinitionId> spatialFacilityDefinitionId(
        BaseFacilityKind facility)
    {
        switch (facility)
        {
        case BaseFacilityKind::Storage:
            return BaseFacilityDefinitionId{"base_facility.warehouse"};
        case BaseFacilityKind::Medical:
            return BaseFacilityDefinitionId{"base_facility.medical"};
        case BaseFacilityKind::Dormitory:
            return BaseFacilityDefinitionId{"base_facility.dormitory"};
        case BaseFacilityKind::KitchenWater:
            return BaseFacilityDefinitionId{"base_facility.kitchen_water"};
        case BaseFacilityKind::Workshop:
            return BaseFacilityDefinitionId{"base_facility.workshop"};
        case BaseFacilityKind::Generator:
            return kBaseGeneratorFacilityId;
        case BaseFacilityKind::Supply:
        case BaseFacilityKind::Allocation:
        case BaseFacilityKind::RaidGate:
            return std::nullopt;
        }
        return std::nullopt;
    }

    const char *baseOperationOverviewKindName(
        BaseOperationOverviewKind kind) noexcept
    {
        switch (kind)
        {
        case BaseOperationOverviewKind::OutputReady:
            return "OUTPUT READY";
        case BaseOperationOverviewKind::Construction:
            return "UPGRADE";
        case BaseOperationOverviewKind::ResidentTreatment:
            return "RESIDENT TREATMENT";
        case BaseOperationOverviewKind::Manufacturing:
            return "PRODUCTION";
        case BaseOperationOverviewKind::StaffingGap:
            return "NO WORKER";
        case BaseOperationOverviewKind::ResourceShortage:
            return "RESOURCE SHORTAGE";
        case BaseOperationOverviewKind::ResidentPressure:
            return "RESIDENT PRESSURE";
        case BaseOperationOverviewKind::BaseWish:
            return "BASE WISH";
        }
        return "UNKNOWN";
    }

    const char *baseOperationsOverviewFilterName(
        BaseOperationsOverviewFilter filter) noexcept
    {
        switch (filter)
        {
        case BaseOperationsOverviewFilter::All:
            return "VIEW ALL";
        case BaseOperationsOverviewFilter::Attention:
            return "NEEDS ACTION";
        case BaseOperationsOverviewFilter::InProgress:
            return "IN PROGRESS";
        case BaseOperationsOverviewFilter::Ready:
            return "OUTPUT READY";
        }
        return "VIEW ALL";
    }

    const char *baseOperationsFacilityName(BaseFacilityKind kind) noexcept
    {
        switch (kind)
        {
        case BaseFacilityKind::Dormitory:
            return "DORMITORY";
        case BaseFacilityKind::KitchenWater:
            return "KITCHEN / WATER";
        case BaseFacilityKind::Medical:
            return "MEDICAL";
        case BaseFacilityKind::Workshop:
            return "WORKSHOP";
        case BaseFacilityKind::Generator:
            return "GENERATOR ROOM";
        case BaseFacilityKind::Storage:
            return "STORAGE";
        case BaseFacilityKind::Supply:
            return "SUPPLY";
        case BaseFacilityKind::Allocation:
            return "ALLOCATION";
        case BaseFacilityKind::RaidGate:
            return "RAID GATE";
        }
        return "UNKNOWN";
    }

    const char *baseConstructionTargetName(
        BaseFacilityUpgradeTarget target) noexcept
    {
        switch (target)
        {
        case BaseFacilityUpgradeTarget::Dormitory:
            return "DORMITORY";
        case BaseFacilityUpgradeTarget::KitchenWater:
            return "KITCHEN / WATER";
        case BaseFacilityUpgradeTarget::Workshop:
            return "WORKSHOP";
        case BaseFacilityUpgradeTarget::Generator:
            return "GENERATOR ROOM";
        case BaseFacilityUpgradeTarget::Medical:
            return "MEDICAL";
        }
        return "UNKNOWN";
    }

    const char *raidOutdoorPropLabel(RaidOutdoorPropKind kind) noexcept
    {
        switch (kind)
        {
        case RaidOutdoorPropKind::Factory:
            return "PROP: FACTORY";
        case RaidOutdoorPropKind::Warehouse:
            return "PROP: WAREHOUSE";
        case RaidOutdoorPropKind::Container:
            return "PROP: CONTAINER";
        case RaidOutdoorPropKind::EngineeringEquipment:
            return "PROP: ENGINEERING EQUIPMENT";
        case RaidOutdoorPropKind::Car:
            return "PROP: CAR";
        case RaidOutdoorPropKind::Truck:
            return "PROP: TRUCK";
        case RaidOutdoorPropKind::RoadBarrier:
            return "PROP: ROAD BARRIER";
        case RaidOutdoorPropKind::Debris:
            return "PROP: DEBRIS";
        }
        return "PROP: UNKNOWN";
    }

    struct BaseSupplyDefinitionProjection
    {
        const ItemDefinition *definition{};
        std::uint32_t ownedQuantity{};
        std::optional<AssetInstanceId> firstAssetId;
        std::vector<AssetInstanceId> assetIds;
        bool assignedToSelectedCategory{};
        bool assignedElsewhere{};
    };

    std::vector<BaseSupplyDefinitionProjection> baseSupplyDefinitions(
        const ProfileState &profile,
        BaseSupplyCategory selectedCategory,
        bool focusOnly = false)
    {
        std::vector<BaseSupplyDefinitionProjection> result;
        if (focusOnly && profile.basePriority.focus)
            selectedCategory = publishedContentRegistry().basePriority(
                profile.basePriority.focus->definitionId).category;
        for (const ItemDefinition &definition :
             publishedContentRegistry().items())
        {
            if (baseSupplyContribution(definition, selectedCategory) == 0U)
            {
                continue;
            }
            BaseSupplyDefinitionProjection projection;
            projection.definition = &definition;
            const auto assignment = profile.baseSupplyPolicy.assignments.find(
                definition.definitionId);
            projection.assignedToSelectedCategory =
                assignment != profile.baseSupplyPolicy.assignments.end() &&
                assignment->second == selectedCategory;
            projection.assignedElsewhere =
                assignment != profile.baseSupplyPolicy.assignments.end() &&
                assignment->second != selectedCategory;
            for (const auto &[id, asset] : profile.assets.records())
            {
                if (asset.definitionId != definition.definitionId ||
                    !assetIsBaseAccessible(profile, id))
                {
                    continue;
                }
                projection.ownedQuantity += asset.quantity;
                projection.assetIds.push_back(id);
                if (!projection.firstAssetId.has_value())
                {
                    projection.firstAssetId = id;
                }
            }
            if (projection.ownedQuantity > 0U ||
                (!focusOnly && projection.assignedToSelectedCategory))
            {
                result.push_back(std::move(projection));
            }
        }
        return result;
    }

    struct ProfileAssetHit
    {
        const AssetRecord *asset{};
        SDL_FRect bounds{};
        float cellSize{};
        GridPosition itemOrigin{};
        GridPosition clickedCell{};
    };

    const RaidLostWeaponPursuitSnapshot *lostWeaponPursuit(const ProfileState &profile) noexcept
    {
        if (!profile.pendingRaid || !profile.pendingRaid->selfRecovery)
            return nullptr;
        const auto &pursuit = profile.pendingRaid->selfRecovery->pursuit;
        return pursuit ? &*pursuit : nullptr;
    }

    std::optional<ProfileAssetHit> profileAssetHitAt(
        const ProfileState &profile, MousePosition position, bool includeStash,
        std::optional<AssetInstanceId> externalContainerId = std::nullopt,
        const ProfileInventoryPresentation *presentation = nullptr, const UiFieldCanvas *canvas = nullptr)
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
            if (!asset)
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

    SDL_FRect profileBaseGroundDropRect(const UiFieldCanvas *canvas = nullptr) noexcept;
    SDL_FRect profileGroundContainerPickupRect() noexcept;

    std::optional<ProfileDropTarget> profileDropTargetAt(
        const ProfileState &profile, MousePosition position, bool includeStash,
        bool allowBaseGround, GridPosition grabOffset,
        std::optional<AssetInstanceId> draggedAssetId,
        std::optional<AssetInstanceId> externalContainerId = std::nullopt,
        const ProfileInventoryPresentation *presentation = nullptr, const UiFieldCanvas *canvas = nullptr)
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
                                                  externalContainerId, presentation, canvas);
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
                                      externalContainerId, presentation, canvas);
                dragged != nullptr && hit.has_value())
            {
                const ItemCategory category = publishedContentRegistry()
                    .item(hit->asset->definitionId).category;
                if (draggedCategory == ItemCategory::Ammunition &&
                    category == ItemCategory::Magazine)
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
                return StoredCellTarget{StoredAssetLocation{
                    view.container,
                    GridPosition{cell->x - grabOffset.x, cell->y - grabOffset.y}}};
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
        bool showSingle = false)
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

    bool loadTexture(
        SDL_Renderer *renderer,
        const std::string &path,
        bool useNearestScaling,
        Texture &destination)
    {
        Texture loaded{
            IMG_LoadTexture(
                renderer,
                path.c_str())};

        if (!loaded.valid())
        {
            fmt::print(
                "IMG_LoadTexture failed for '{}': {}\n",
                path,
                SDL_GetError());

            return false;
        }

        if (
            useNearestScaling &&
            !SDL_SetTextureScaleMode(
                loaded.get(),
                SDL_SCALEMODE_NEAREST))
        {
            fmt::print(
                "SDL_SetTextureScaleMode failed "
                "for '{}': {}\n",
                path,
                SDL_GetError());

            return false;
        }

        destination =
            std::move(loaded);

        return true;
    }

    std::optional<InventoryPointerEvent>
    toInventoryPointerEvent(
        const SDL_Event &event) noexcept
    {
        if (event.type == SDL_EVENT_MOUSE_MOTION)
        {
            return InventoryPointerEvent{
                InventoryPointerEventType::Motion,
                MousePosition{
                    event.motion.x,
                    event.motion.y}};
        }

        if (event.type != SDL_EVENT_MOUSE_BUTTON_DOWN &&
            event.type != SDL_EVENT_MOUSE_BUTTON_UP)
        {
            return std::nullopt;
        }

        if (event.button.button != SDL_BUTTON_LEFT)
        {
            return std::nullopt;
        }

        return InventoryPointerEvent{
            event.type == SDL_EVENT_MOUSE_BUTTON_DOWN
                ? InventoryPointerEventType::LeftButtonDown
                : InventoryPointerEventType::LeftButtonUp,
            MousePosition{
                event.button.x,
                event.button.y}};
    }

    std::optional<InventoryUiEvent>
    toInventoryUiEvent(
        const SDL_Event &event,
        bool controlPressed,
        bool shiftPressed,
        UiViewport viewport) noexcept
    {
        if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat &&
            (event.key.scancode == SDL_SCANCODE_PAGEUP ||
             event.key.scancode == SDL_SCANCODE_PAGEDOWN))
        {
            float x{}, y{};
            SDL_GetMouseState(&x, &y);
            const auto p = viewport.toLogical({x, y});
            return InventoryNavigationEvent{
                {p.x, p.y},
                event.key.scancode == SDL_SCANCODE_PAGEUP ? -1 : 1,
                0,
                0};
        }
        if (event.type == SDL_EVENT_MOUSE_WHEEL)
        {
            const auto p =
                viewport.toLogical({event.wheel.mouse_x, event.wheel.mouse_y});
            const float direction =
                event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1.0F : 1.0F;
            const int rows =
                static_cast<int>(std::round(-event.wheel.y * direction));
            return InventoryNavigationEvent{
                {p.x, p.y},
                0,
                shiftPressed
                    ? rows
                    : static_cast<int>(std::round(-event.wheel.x * direction)),
                shiftPressed ? 0 : rows};
        }
        if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
            event.button.button == SDL_BUTTON_LEFT &&
            (controlPressed || shiftPressed))
        {
            return InventoryUiEvent{
                InventoryPartialTransferEvent{
                    MousePosition{
                        event.button.x,
                        event.button.y},
                    controlPressed,
                    shiftPressed}};
        }

        const std::optional<InventoryPointerEvent> pointerEvent =
            toInventoryPointerEvent(event);

        if (pointerEvent.has_value())
        {
            return InventoryUiEvent{*pointerEvent};
        }

        if (event.type == SDL_EVENT_KEY_DOWN &&
            event.key.scancode == SDL_SCANCODE_R &&
            !event.key.repeat)
        {
            return InventoryUiEvent{
                InventoryRotateEvent{}};
        }

        if (event.type == SDL_EVENT_KEY_DOWN &&
            event.key.scancode == SDL_SCANCODE_F &&
            !event.key.repeat)
        {
            float pointerX{};
            float pointerY{};
            static_cast<void>(
                SDL_GetMouseState(
                    &pointerX,
                    &pointerY));
            const auto logical=viewport.toLogical({pointerX,pointerY});
            pointerX=logical.x; pointerY=logical.y;

            return InventoryUiEvent{
                InventoryQuickTransferEvent{
                    MousePosition{
                        pointerX,
                        pointerY}}};
        }

        if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
            event.button.button == SDL_BUTTON_RIGHT &&
            controlPressed)
        {
            return InventoryUiEvent{
                InventoryQuickTransferEvent{
                    MousePosition{
                        event.button.x,
                        event.button.y}}};
        }

        return std::nullopt;
    }
}

App::App()
    : gameSession_{gameFlow_.gameSession()}
{
}

bool App::loadTextures()
{
    const char *basePath =
        SDL_GetBasePath();

    if (basePath == nullptr)
    {
        fmt::print(
            "SDL_GetBasePath failed: {}\n",
            SDL_GetError());

        return false;
    }

    fmt::print(
        "basePath: {}\n",
        basePath);

    const std::string assetRoot =
        std::string{basePath} +
        "assets/";

    frontierSurfaceArt_.load(renderer_, assetRoot); // Optional pack for new Frontier sorties.
    if (!frontierRoadArt_.load(renderer_, assetRoot))
        return false;
    const std::string backgroundPath =
        assetRoot +
        defaultV0MapDefinition()
            .backgroundTexturePath;

    const std::string scavengerIdlePath =
        assetRoot +
        "characters/"
        "protagonist_left_minimal_256x320.png";

    const std::string scavengerMovePath =
        assetRoot +
        "characters/player/default/"
        "player_default_move_horizontal_6f_1536x640.png";

    const std::string enemyMoveHorizontalPath =
        assetRoot +
        "characters/enemy/default/"
        "enemy_default_move_horizontal_6f_1536x640.png";

    // 所有资源先加载到局部 RAII 对象。
    // 任意一步失败时，不会留下半完成的 App 状态。
    Texture backgroundTexture;
    Texture scavengerIdleTexture;
    Texture scavengerMoveTexture;
    Texture enemyMoveHorizontalTexture;

    std::array<Texture, itemCount()>
        worldItemTextures{};

    std::array<Texture, itemCount()>
        inventoryItemTextures{};

    if (!loadTexture(
            renderer_,
            backgroundPath,
            false,
            backgroundTexture))
    {
        return false;
    }

    Texture playerAtlas = loadPlayerAtlas(renderer_, std::filesystem::u8path(assetRoot));
    if (!playerAtlas.valid())
    {
        fmt::print("Could not load the 512x768 player atlas '{}{}': {}\n",
                   assetRoot, kPlayerAtlasPath, SDL_GetError());
        return false;
    }
    if (!gunsmithArt_.load(renderer_, std::filesystem::u8path(assetRoot) / "gunsmith/v1"))
        return false;
    gunsmithArt_.loadHeldScalePilot(renderer_, std::filesystem::u8path(assetRoot) / "gunsmith/held_scale_pilot_v1");
    if (!muzzleVfx_.load(renderer_, std::filesystem::u8path(assetRoot) / "vfx/player_muzzle_v43")) return false;
    if (!explosionSmoke_.load(std::filesystem::u8path(assetRoot) / "vfx/explosion_smoke_c_v1"))
        SDL_Log("Explosion smoke C artwork unavailable");
    if (!hybridGroundFire_.load(renderer_,std::filesystem::u8path(assetRoot)/"vfx/hybrid_fire_v1"))
        return false;
    const auto fieldArt=std::filesystem::u8path(assetRoot)/"vfx/four_effects_v1";
    if (!fieldPixelEffects_.load(fieldArt/"casings.png",renderer_) ||
        !raidBloodVfx_.loadHeadPools(fieldArt/"head-pools.bin") ||
        !raidBloodVfx_.loadSettledInfected(renderer_,fieldArt/"settled-infected.png")) return false;
    AuthoredWeaponLayer playerWeaponLayer;
    if (!playerWeaponLayer.load(renderer_, std::filesystem::u8path(assetRoot)))
    {
        fmt::print("Could not load authored player weapon art: {}\n", SDL_GetError());
        return false;
    }
    if (!loadTexture(renderer_, scavengerIdlePath, false, scavengerIdleTexture))
        return false;

    if (!loadTexture(
            renderer_,
            scavengerMovePath,
            true,
            scavengerMoveTexture))
    {
        return false;
    }

    if (!loadTexture(
            renderer_,
            enemyMoveHorizontalPath,
            true,
            enemyMoveHorizontalTexture))
    {
        return false;
    }

    const ItemDefinitionCatalog &definitions =
        itemDefinitions();

    for (
        std::size_t index = 0;
        index < definitions.size();
        ++index)
    {
        const ItemDefinition &definition =
            definitions[index];

        if (!definition.visualAssetsPublished)
        {
            continue;
        }

        const std::string worldPath =
            assetRoot +
            std::string{
                definition.worldTexturePath};

        const std::string inventoryPath =
            assetRoot +
            std::string{
                definition.inventoryTexturePath};

        if (!loadTexture(
                renderer_,
                worldPath,
                true,
                worldItemTextures[index]))
        {
            return false;
        }

        inventoryItemTextures[index]=loadInventoryTexture(renderer_,std::filesystem::u8path(inventoryPath));
        if (!inventoryItemTextures[index].valid())
        {
            return false;
        }
    }

    std::map<ItemDefinitionId, Texture> catalogIcons, worldIcons;
    for (const auto &item : publishedContentRegistry().items())
    {
        if (!item.visualAssetsPublished || legacyItemId(item.definitionId) ||
            (!item.weaponUse && !item.weaponComponent))
            continue;
        auto icon = loadInventoryTexture(renderer_,
            std::filesystem::u8path(assetRoot + item.inventoryTexturePath));
        auto world = loadInventoryTexture(renderer_,
            std::filesystem::u8path(assetRoot + item.worldTexturePath));
        if (!icon.valid() || !world.valid()) return false;
        catalogIcons.emplace(item.definitionId, std::move(icon));
        worldIcons.emplace(item.definitionId, std::move(world));
    }
    catalogWeaponIcons_ = std::move(catalogIcons);
    catalogWorldIcons_ = std::move(worldIcons);

    // 所有资源全部成功后，统一提交到 App 成员。
    backgroundTexture_ =
        std::move(backgroundTexture);

    playerAtlas_ = std::move(playerAtlas);
    playerWeaponLayer_ = std::move(playerWeaponLayer);
    assetRoot_ = std::filesystem::u8path(assetRoot);
    fieldKit_ = UiFieldCanvas::create(renderer_, assetRoot_);
    if (fieldKit_ && !uiTextRenderer_.loadPixelFont(assetRoot_ / UiPixelFont::asset))
        fieldKit_.reset();
    fieldKitLegacy_ = SDL_getenv("RAIDLINE_LEGACY_STORAGE") &&
        std::string_view{SDL_getenv("RAIDLINE_LEGACY_STORAGE")} == "1";
    fieldKitReducedMotion_ = SDL_getenv("RAIDLINE_REDUCED_MOTION") &&
        std::string_view{SDL_getenv("RAIDLINE_REDUCED_MOTION")} == "1";
    urbanWildlifeArtLoadAttempted_ = false;
    scavengerIdleTexture_ =
        std::move(scavengerIdleTexture);

    scavengerMoveTexture_ =
        std::move(
            scavengerMoveTexture);

    enemyMoveHorizontalTexture_ =
        std::move(
            enemyMoveHorizontalTexture);

    worldItemTextures_ =
        std::move(worldItemTextures);

    inventoryItemTextures_ =
        std::move(inventoryItemTextures);

    return true;
}

// Called only after both slots failed the production reader.
static std::string describeTrialSlotFailure(const std::filesystem::path &path)
{
    std::error_code error;
    const auto status = std::filesystem::symlink_status(path, error);
    if (error == std::errc::no_such_file_or_directory || (!error && !std::filesystem::exists(status)))
        return "缺少文件";
    if (error || !std::filesystem::is_regular_file(status))
        return "无法安全读取此文件";
    std::ifstream input(path, std::ios::binary);
    if (!input) return "无法打开文件";
    const std::string bytes{std::istreambuf_iterator<char>{input}, {}};
    if (input.bad()) return "读取文件失败";
    if (bytes.empty()) return "文件为空";
    const auto result = deserializeProfileEnvelope(bytes, publishedContentRegistry());
    if (result.profile) return "文件在检查期间发生变化，请重新启动";
    const auto &reason = result.message;
    fmt::print(stderr, "{}: {}\n", path.filename().string(), reason);
    if (reason == "save checksum mismatch") return "完整性校验失败，文件内容与保存时不符";
    if (reason.starts_with("unsupported") || reason.find("requires schema") != std::string::npos)
        return "存档版本或内容格式与当前程序不兼容";
    if (reason.starts_with("[json.exception.parse_error")) return "文件格式损坏，无法解析";
    if (reason.starts_with("[json.exception.")) return "存档字段缺失或格式错误";
    return "存档内容未通过一致性检查";
}

// Init SDL video subsystem and create window
bool App::initialize(std::string_view testProfile)
{
    if (!SDL_Init(SDL_INIT_VIDEO))
    {
        fmt::print("SDL_Init failed: {}\n", SDL_GetError());
        return false;
    }

    if (!SDL_InitSubSystem(SDL_INIT_AUDIO))
    {
        fmt::print("SDL audio unavailable: {}\n", SDL_GetError());
    }
    else
    {
        const char *basePath = SDL_GetBasePath();
        if (basePath == nullptr ||
            !gameAudio_.initialize(std::filesystem::path{basePath} / "assets"))
        {
            fmt::print(
                "Game audio output unavailable: {}\n",
                gameAudio_.lastError());
        }
    }

#if defined(RAIDLINE_LIGHTING_DEBUG_CONSOLE)
    lightingConsoleEnabled_ = testProfile == "lighting-console-v6";
#endif
    std::filesystem::path persistenceDirectory;
    if (testProfile.empty())
    {
        char *preferencePath = SDL_GetPrefPath("Disthinker", "Project Raidline");
        if (preferencePath == nullptr)
        {
            fmt::print("SDL_GetPrefPath failed: {}\n", SDL_GetError());
            SDL_Quit();
            return false;
        }
        persistenceDirectory = preferencePath;
        SDL_free(preferencePath);
    }
    else
    {
        const char *basePath = SDL_GetBasePath();
        std::error_code error;
        const auto base = basePath ? std::filesystem::canonical(basePath, error) : std::filesystem::path{};
        std::string failure;
        if (error || base.empty())
            failure = "无法定位游戏程序目录。";
        else
        {
            persistenceDirectory = base / "test-profiles" / testProfile;
            const auto resolved = std::filesystem::canonical(persistenceDirectory, error);
            if (error == std::errc::no_such_file_or_directory)
                failure = "试玩存档目录不存在。";
            else if (error || !std::filesystem::is_directory(resolved, error))
                failure = "无法访问试玩存档目录。";
            else if (resolved != persistenceDirectory)
                failure = "试玩存档目录指向其他位置。";
            else
            {
                for (const auto *slot : {"profile.json", "profile.backup.json"})
                {
                    const auto status = std::filesystem::symlink_status(resolved / slot, error);
                    if (error == std::errc::no_such_file_or_directory ||
                        (!error && !std::filesystem::exists(status)))
                        continue;
                    if (error || !std::filesystem::is_regular_file(status))
                    {
                        const char *label = std::string_view{slot} == "profile.json" ? "主档" : "备份";
                        failure = fmt::format("{}{}", label, error ? "的文件状态无法读取。" : "路径指向链接或其他非普通文件。");
                        break;
                    }
                }
            }
        }
        // The lighting scene creates its own in-memory equipment on entry.
        // A fresh dedicated directory needs no borrowed player save.
        std::error_code primaryError, backupError;
        const bool freshLightingTrial = lightingConsoleEnabled_ && failure.empty() &&
            !std::filesystem::exists(persistenceDirectory / "profile.json", primaryError) &&
            !std::filesystem::exists(persistenceDirectory / "profile.backup.json", backupError) &&
            !primaryError && !backupError;
        if (failure.empty() && !freshLightingTrial &&
            !SaveRepository{persistenceDirectory}.load(publishedContentRegistry()).profile)
        {
            failure = fmt::format("主档：{}\n备份：{}",
                describeTrialSlotFailure(persistenceDirectory / "profile.json"),
                describeTrialSlotFailure(persistenceDirectory / "profile.backup.json"));
        }
        if (!failure.empty())
        {
            fmt::print(stderr, "Test profile '{}': {}\n", testProfile, failure);
            failure += "\n原存档已保留。";
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "试玩存档无法载入", failure.c_str(), nullptr);
            SDL_Quit();
            return false;
        }
    }
    gameFlow_.configurePersistence(persistenceDirectory);
    settingsPath_ = persistenceDirectory / "settings.json";
    const auto clientSettings=loadUiClientSettings(settingsPath_);
    uiTextRenderer_.setLanguage(clientSettings.language);
    const auto area=availableUiWindowArea();
    uiWindowSize_=safeUiWindowSize(clientSettings.window,area.width,area.height);

    const char *title = testProfile.empty() ? "Project Raidline" : "Project Raidline - Test Profile";
    window_ = SDL_CreateWindow(title, uiWindowSize_.width, uiWindowSize_.height, SDL_WINDOW_HIGH_PIXEL_DENSITY);
    if (!window_ && (uiWindowSize_.width != 1280 || uiWindowSize_.height != 720))
    {
        uiWindowSize_=safeUiWindowSize({1280,720},area.width,area.height);
        window_=SDL_CreateWindow(title,uiWindowSize_.width,uiWindowSize_.height,SDL_WINDOW_HIGH_PIXEL_DENSITY);
    }
    if (!window_)
    {
        fmt::print("SDL_CreateWindow failed: {}\n", SDL_GetError());
        SDL_Quit();
        return false;
    }

    renderer_ = SDL_CreateRenderer(window_, nullptr);
    if (!renderer_)
    {
        fmt::print("SDL_CreateRenderer failed: {}\n", SDL_GetError());
        SDL_DestroyWindow(window_);
        SDL_Quit();
        return false;
    }

    if (!SDL_SetRenderLogicalPresentation(renderer_,kWindowWidth,kWindowHeight,SDL_LOGICAL_PRESENTATION_LETTERBOX))
    {
        shutdown();
        return false;
    }
    if (!ensureIndoorObservationTargets())
    {
        fmt::print("Indoor observation target creation failed: {}\n", SDL_GetError());
        shutdown();
        return false;
    }

    float displayRefreshHz{};
    const SDL_DisplayID displayId = SDL_GetDisplayForWindow(window_);
    if (displayId != 0U)
    {
        if (const SDL_DisplayMode *displayMode =
                SDL_GetCurrentDisplayMode(displayId))
        {
            displayRefreshHz = displayMode->refresh_rate;
        }
    }
    int actualVSync{};
    const bool vsyncEnabled = SDL_SetRenderVSync(renderer_, 1) &&
        SDL_GetRenderVSync(renderer_, &actualVSync) &&
        actualVSync != 0;
    framePacingConfiguration_ = configureFramePacing(
        vsyncEnabled, displayRefreshHz);
    softwareFramePacer_.setTargetInterval(
        framePacingConfiguration_.targetIntervalNanoseconds);

    if (!uiTextRenderer_.initialize(renderer_))
    {
        fmt::print("UI font initialization failed: {}\n", SDL_GetError());
        shutdown();
        return false;
    }

    if (!loadTextures())
    {
        fmt::print("loadTextures failed: {}\n", SDL_GetError());
        shutdown();
        return false;
    }

    return true;
}

// 把输入状态翻译成 gameplay 输入
GameplayInput App::makeGameplayControls() const
{
    GameplayInput input{};
    input.moveUp=input_.isActionPressed(GameAction::MoveUp);
    input.moveDown=input_.isActionPressed(GameAction::MoveDown);
    input.moveLeft=input_.isActionPressed(GameAction::MoveLeft);
    input.moveRight=input_.isActionPressed(GameAction::MoveRight);
    input.sprint = input_.isShiftPressed();
    input.fireJustPressed=input_.wasActionJustPressed(GameAction::Fire) || input_.wasPrimaryPointerJustPressed();
    input.firePressed=input_.isActionPressed(GameAction::Fire) || input_.isPrimaryPointerPressed();
    input.firePhysicallyPressed=input_.isActionPressed(GameAction::Fire) || input_.isPrimaryPointerPhysicallyPressed();
    input.aimDownSights = input_.isSecondaryPointerPressed() && !raidChalkAimBlockedUntilRelease_;
    input.allowWeaponOptics = !opticAimBlockedUntilRelease_;
    input.developerInfiniteAmmo = developerInfiniteAmmoEnabled_;
    input.interactJustPressed =
        input_.wasActionJustPressed(
            GameAction::Interact);

    input.interactPressed = input_.isActionPressed(GameAction::Interact);

    input.reloadJustPressed =
        input_.wasActionJustPressed(GameAction::Reload);
    input.reloadGestureJustPressed=std::any_of(input_.reloadTransitions().begin(),
        input_.reloadTransitions().end(),[](const auto &edge){return edge.pressed;});
    input.cycleFireModeJustPressed=input_.wasActionJustPressed(GameAction::CycleFireMode);
    input.healJustPressed =
        input_.wasActionJustPressed(GameAction::Heal);
    input.lightJustPressed = input_.wasActionJustPressed(GameAction::WeaponLight);
    input.lightJustReleased = input_.wasActionJustReleased(GameAction::WeaponLight);
    input.lightPressed = input_.isActionPressed(GameAction::WeaponLight);
    input.meleeHeavyJustPressed = input_.heavyMeleeJustPressed();
    input.meleeHeavyHeld = input_.heavyMeleeHeld();
    input.meleeJustPressed = input_.wasActionJustPressed(GameAction::QuickMelee) && !input.meleeHeavyJustPressed;
    input.meleePressed = input_.isActionPressed(GameAction::QuickMelee);
    if (input_.wasActionJustPressed(GameAction::SelectWeapon1))
    {
        input.weaponSlotJustPressed = EquipmentSlotKind::PrimaryWeapon;
    }
    else if (input_.wasActionJustPressed(GameAction::SelectWeapon2))
    {
        input.weaponSlotJustPressed = EquipmentSlotKind::SecondaryWeapon;
    }
    else if (input_.wasActionJustPressed(GameAction::SelectWeapon3))
    {
        input.weaponSlotJustPressed = EquipmentSlotKind::Sidearm;
    }
    return input;
}

GameplayInput App::makeGameplayInput() const
{
    GameplayInput input=makeGameplayControls();
    const Vec2 aimCamera=raidWorldCameraOffset();
    const auto &aimPointer=worldAimPointerAnchor_.has_value()?worldAimPointerAnchor_:pointerWorldPosition_;
    if(aimPointer)input.aimWorldPosition=raidScreenToWorld(*aimPointer,aimCamera);
    input.aimViewport=Rect{aimCamera,{static_cast<float>(kWindowWidth),static_cast<float>(kWindowHeight)}};
    input.aimWorldBounds=raidReticleWorldBounds(aimCamera,input.aimViewport->size);
    if(relativeMouseModeActive_ && shouldCaptureWorldPointer())input.aimMotionDelta=pendingRelativeAimMotion_;
    else if(gameFlow_.isRaidScreen())input.aimMotionDelta=Vec2{};
    return input;
}

GameplayInput App::makeBaseGameplayInput() const
{
    GameplayInput input=makeGameplayControls();

    const Vec2 aimCamera = baseWorldCameraOffset();
    const auto &aimPointer = worldAimPointerAnchor_.has_value()
        ? worldAimPointerAnchor_ : pointerWorldPosition_;
    if (aimPointer.has_value())
    {
        input.aimWorldPosition = raidScreenToWorld(
            *aimPointer, aimCamera);
    }
    input.aimWorldBounds = raidReticleWorldBounds(
        aimCamera,
        {static_cast<float>(kWindowWidth),
         static_cast<float>(kWindowHeight)});
    if (!baseBuildCamera_.active())
    {
        input.aimViewport = Rect{
            aimCamera,
            {static_cast<float>(kWindowWidth), static_cast<float>(kWindowHeight)}};
    }
    input.aimMotionDelta = relativeMouseModeActive_ && shouldCaptureWorldPointer()
        ? pendingRelativeAimMotion_ : Vec2{};
    return input;
}

bool App::handleScreenConfirm()
{
    bool transitioned{false};

    switch (gameFlow_.state())
    {
    case GameFlowState::MainMenu:
        handleMainMenuCommand(
            gameSession_.hasSavedProfile()
                ? MainMenuCommand::Continue
                : MainMenuCommand::NewGame);
        transitioned = gameFlow_.state() == GameFlowState::Base;
        break;
    case GameFlowState::Base:
        transitioned =
            gameFlow_.activeBaseFacility() == BaseFacilityKind::RaidGate &&
            !lostRaidRecordsOpen_ &&
            !regionalOperationsOpen_ &&
            handleBaseDeploymentConfirm();
        break;
    case GameFlowState::Raid:
        break;
    case GameFlowState::RaidResult:
        if (failedProfileUiContinuation_)
        {
            static_cast<void>(retryPendingProfileUi());
            break;
        }
        trackProfileUiSubmission(gameSession_.requestProfileUiCommand(ProfileUiHintsCommand{true},nextProfileTransactionId("finish-first-raid")),
            [this](const ProfileUiCompletion &completion) {
                if(!completion.succeeded){uiMessage_=completion.message;return;}
                if(gameFlow_.completeReturnToBase(completion.requestId)) {
                    closeInventory();pendingInventoryUiEvents_.clear();
                    uiMessage_="TAB: CHECK YOUR ITEMS | PREPARE YOUR NEXT RAID";
                } else uiMessage_="CHANGES SAVED | REOPEN THE PAGE";
            });
        break;
    }

    if (transitioned)
    {
        closeInventory();
        pendingInventoryUiEvents_.clear();
    }

    return transitioned;
}

bool App::tryDeployFromBase(
    std::optional<RegionalOutpostDefinitionId> outpostRestorationId,
    std::optional<RegionalBaseSiteDefinitionId> baseSiteClearanceId,
    std::optional<RegionalBaseSiteDefinitionId> basePerimeterSweepId,
    std::optional<RaidFireSupportLoadout> fireSupport,
    std::vector<RaidSquadLoadout> squad, std::optional<RaidSquadRole> specialistRescue)
{
    if (gameSession_.inventoryPersistencePending() &&
        deferInventoryBarrier([this, outpostRestorationId, baseSiteClearanceId, basePerimeterSweepId, fireSupport, squad, specialistRescue] {
            static_cast<void>(tryDeployFromBase(outpostRestorationId, baseSiteClearanceId, basePerimeterSweepId, fireSupport, squad, specialistRescue));
    }))return false;
    const ContentRegistry &content = publishedContentRegistry();
    const ProfileState &profile = gameSession_.profile();
    const bool unsafe = !weaponSupply(false).anyWeaponCanFire;
    const LostRaidAgingPreview aging = gameSession_.lostRaidAgingPreview();
    const bool expiring = aging.recordsExpiringOnNextSettlement > 0U;
    if ((unsafe || expiring) && !deploymentWarningArmed_)
    {
        deploymentWarningArmed_ = true;
        if (unsafe && expiring)
        {
            uiMessage_ =
                "UNSAFE LOADOUT AND LOST RECORD EXPIRY - CONFIRM AGAIN";
        }
        else if (expiring)
        {
            uiMessage_ =
                "LOST RECORD EXPIRES AFTER THIS RAID - CONFIRM AGAIN";
        }
        else
        {
            uiMessage_ = "UNSAFE LOADOUT - CONFIRM DEPLOY AGAIN";
        }
        return false;
    }
    const bool regionalMission = outpostRestorationId.has_value() ||
        baseSiteClearanceId.has_value() ||
        basePerimeterSweepId.has_value();
    const MapDefinition &targetMap = outpostRestorationId.has_value()
        ? content.map(content.regionalOutpost(
              *outpostRestorationId).restorationMapDefinitionId)
        : baseSiteClearanceId.has_value()
            ? content.map(*content.regionalBaseSite(
                  *baseSiteClearanceId).clearanceMapDefinitionId)
            : basePerimeterSweepId.has_value()
                ? content.map(content.regionalBaseSite(
                      *basePerimeterSweepId)
                          .perimeterSweepMapDefinitionId)
                : selectedRaidMap();
    if (targetMap.proceduralOutdoor.enabled &&
        targetMap.proceduralOutdoor.layoutVersion >= 3U)
    {
        renderRaidLoadingScreen(
            targetMap,
            {0.02F, RaidDeploymentProgressStage::Validating});
    }
    const auto submission=gameFlow_.requestDeploy(
            targetMap.id,
            regionalMission
                ? RaidIntelligenceLoadout{}
                : selectedRaidIntelligence_,
            regionalMission
                ? std::optional<std::string>{}
                : selectedRaidSelfRecoveryRecordId_,
            outpostRestorationId,
            baseSiteClearanceId,
            basePerimeterSweepId,
            targetMap.proceduralOutdoor.enabled
                ? RaidDeploymentProgressCallback{
                      [this, &targetMap](
                          const RaidDeploymentProgress &progress)
                      {
                          renderRaidLoadingScreen(targetMap, progress);
                      }}
                : RaidDeploymentProgressCallback{},
            std::move(fireSupport), std::move(squad), specialistRescue);
    trackProfileUiSubmission(submission,[this, regionalMission](const ProfileUiCompletion &completion) {
        if (!completion.succeeded) {
            uiMessage_ = completion.message;
            if (!regionalMission && gameFlow_.activeBaseFacility() == BaseFacilityKind::RaidGate &&
                !lostRaidRecordsOpen_ && !regionalOperationsOpen_) {
                deploymentFeedback_ = completion.message;
                deploymentUi_.feedbackScroll = 0;
            }
            return;
        }
        if(!gameFlow_.completeDeploy(completion.requestId)){uiMessage_="CHANGES SAVED | REOPEN THE PAGE";return;}
        resetBaseDeploymentUi();
        deploymentWarningArmed_=false;lostRaidRecordsOpen_=false;regionalOperationsOpen_=false;
        resetRegionalOperationsUi();resetLostRecoveryUi();selectedRaidSelfRecoveryRecordId_.reset();selectedRaidIntelligence_={};
        developerMapFogEnabled_=true;developerInfiniteAmmoEnabled_=false;developerCrisisRevealEnabled_=false;
        closeInventory();pendingInventoryUiEvents_.clear();uiMessage_.clear();
    });
    return false;
}

void App::openRegionalConstruction(bool reserve)
{
    if (reserve)
    {
        baseConstructionPage_ = BaseConstructionPage::Owned;
        baseConstructionCatalogPage_ = 0U;
    }
    else
    {
        const auto &projects = publishedContentRegistry().baseConstructionProjects();
        const auto project = std::find_if(projects.begin(), projects.end(),
            [](const BaseConstructionProjectDefinition &entry)
            { return entry.target == BaseFacilityUpgradeTarget::KitchenWater; });
        baseConstructionPage_ = BaseConstructionPage::Purchase;
        baseConstructionCatalogPage_ = project == projects.end() ? 0U :
            static_cast<std::size_t>(std::distance(projects.begin(), project)) / kBaseBuildCardsPerPage;
    }
    regionalOperationsOpen_ = false;
    gameFlow_.closeBaseFacility();
    baseConstructionPanelOpen_ = true; resetBaseFinalDetailsUi();
    activateBaseBuildCamera();
    uiMessage_ = reserve ? "SELECT RESERVE FACILITY IN BASE BUILD OWNED PAGE" :
        "OPENED BASE BUILD | KITCHEN & WATER REQUIRED";
}

void App::renderRaidLoadingScreen(
    const MapDefinition &map,
    const RaidDeploymentProgress &progress)
{
    static_cast<void>(SDL_SetRenderViewport(renderer_, nullptr));
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(renderer_, 10, 13, 11, 255);
    SDL_RenderClear(renderer_);

    const SDL_FRect panel{170.0F, 188.0F, 940.0F, 344.0F};
    uiFinalPanel(renderer_,panel);

    uiFinalTextAt(renderer_,uiTextRenderer_,panel.x + 34.0F,panel.y + 34.0F,"PREPARING RAID",panel.w-68.0F,24,1);
    uiFinalTextAt(renderer_,uiTextRenderer_,panel.x + 34.0F,panel.y + 82.0F,map.displayName.c_str(),panel.w-68.0F,20,1);
    const char *stage = "VALIDATING RAID REQUEST";
    switch (progress.stage)
    {
    case RaidDeploymentProgressStage::Validating:
        stage = "VALIDATING RAID REQUEST";
        break;
    case RaidDeploymentProgressStage::PreparingSnapshot:
        stage = "PREPARING FROZEN RAID SNAPSHOT";
        break;
    case RaidDeploymentProgressStage::GeneratingLayout:
        stage = "GENERATING DISTRICTS, ROADS AND LANDMARKS";
        break;
    case RaidDeploymentProgressStage::FreezingLoot:
        stage = "FREEZING RESOURCE POINTS, LOOT AND ENEMIES";
        break;
    case RaidDeploymentProgressStage::ValidatingSnapshot:
        stage = "VALIDATING ROUTES AND EXTRACTION POINTS";
        break;
    case RaidDeploymentProgressStage::BuildingWorld:
        stage = "BUILDING RAID WORLD";
        break;
    case RaidDeploymentProgressStage::SavingProfile:
        stage = "SAVING DEPLOYMENT STATE";
        break;
    case RaidDeploymentProgressStage::Complete:
        stage = "RAID READY";
        break;
    }
    uiFinalTextAt(renderer_,uiTextRenderer_,panel.x + 34.0F,panel.y + 146.0F,stage,panel.w-68.0F,14,1);

    const float completion = std::clamp(progress.completion, 0.0F, 1.0F);
    const SDL_FRect track{
        panel.x + 34.0F, panel.y + 218.0F, panel.w - 68.0F, 28.0F};
    SDL_SetRenderDrawColor(renderer_, 8, 12, 11, 255);
    SDL_RenderFillRect(renderer_, &track);
    SDL_SetRenderDrawColor(renderer_, 76, 82, 67, 255);
    SDL_RenderRect(renderer_, &track);
    const SDL_FRect fill{
        track.x + 3.0F,
        track.y + 3.0F,
        std::max(0.0F, (track.w - 6.0F) * completion),
        track.h - 6.0F};
    SDL_SetRenderDrawColor(renderer_, 113, 191, 179, 255);
    SDL_RenderFillRect(renderer_, &fill);
    if (fill.w > 18.0F)
    {
        const float pulseOffset = std::fmod(
            static_cast<float>(SDL_GetTicks()) * 0.18F,
            std::max(1.0F, fill.w));
        const SDL_FRect pulse{
            fill.x + std::min(pulseOffset, fill.w - 12.0F),
            fill.y,
            std::min(12.0F, fill.w),
            fill.h};
        SDL_SetRenderDrawColor(renderer_, 168, 228, 206, 210);
        SDL_RenderFillRect(renderer_, &pulse);
    }
    const std::string percentage = fmt::format(
        "{}%", static_cast<int>(std::round(completion * 100.0F)));
    uiFinalTextAt(renderer_,uiTextRenderer_,track.x + track.w - 52.0F,track.y + 5.0F,percentage.c_str(),50,14,1);
    uiFinalTextAt(renderer_,uiTextRenderer_,panel.x + 34.0F,panel.y + 278.0F,"PLEASE WAIT - PROGRESS FOLLOWS ACTUAL DEPLOYMENT STAGES",panel.w-68.0F,14,1);
    SDL_RenderPresent(renderer_);
    SDL_PumpEvents();
}

const MapDefinition &App::selectedRaidMap() const
{
    const auto &maps = publishedContentRegistry().maps();
    if (maps.empty())
    {
        throw std::logic_error("published content has no Raid maps");
    }
    return maps[selectedRaidMapIndex_ % maps.size()];
}

void App::cycleSelectedRaidMap(int direction) noexcept
{
    const std::size_t count = publishedContentRegistry().maps().size();
    if (count < 2U || direction == 0)
    {
        return;
    }
    selectedRaidMapIndex_ = direction < 0
        ? (selectedRaidMapIndex_ + count - 1U) % count
        : (selectedRaidMapIndex_ + 1U) % count;
    deploymentWarningArmed_ = false;
    selectedRaidIntelligence_ = {};
    selectedRaidSelfRecoveryRecordId_.reset();
    uiMessage_.clear();
}

void App::handleRaidIntelligenceSelection(
    RaidIntelligenceCategory category)
{
    const MapDefinition &map = selectedRaidMap();
    const std::uint32_t owned = gameSession_.profile().raidIntelligence.count(
        map.id, category);
    if (owned == 0U)
    {
        submitProfileUi<RaidIntelligencePurchaseReceipt>(
            RaidIntelligencePurchaseCommand{map.id,category},nextProfileTransactionId("raid-intelligence"),
            [this,category](const auto &receipt) {
                if(!receipt.succeeded){uiMessage_=receipt.message.empty()?"INTELLIGENCE PURCHASE BLOCKED":receipt.message;return;}
                selectedRaidIntelligence_.set(category,true);uiMessage_="INTELLIGENCE PURCHASED AND SELECTED";
            });
        return;
    }
    const bool selected = selectedRaidIntelligence_.has(category);
    selectedRaidIntelligence_.set(category, !selected);
    uiMessage_ = selected
        ? "INTELLIGENCE REMOVED FROM BRIEFING"
        : "INTELLIGENCE SELECTED FOR DEPLOYMENT";
}

void App::handleRaidInteriorIntelligencePurchase(
    const RaidSpaceDefinitionId &interiorId)
{
    if (gameSession_.profile().raidInteriorIntelligence.knows(interiorId))
    {
        uiMessage_ = "INTERIOR LAYOUT PERMANENTLY KNOWN";
        return;
    }
    submitProfileUi<RaidInteriorIntelligencePurchaseReceipt>(
        RaidInteriorIntelligencePurchaseCommand{interiorId},nextProfileTransactionId("raid-interior-intelligence"),
        [this](const auto &receipt) {
            uiMessage_=receipt.succeeded?"INTERIOR LAYOUT INTELLIGENCE PURCHASED":
                receipt.message.empty()?"INTERIOR INTELLIGENCE PURCHASE BLOCKED":receipt.message;
        });
}

SDL_FRect App::mainMenuButton(std::size_t index) const noexcept
{
    return SDL_FRect{500.0F, 340.0F + static_cast<float>(index) * 58.0F, 280.0F, 46.0F};
}

std::optional<MainMenuCommand> App::mainMenuCommandAt(
    float x,
    float y) const noexcept
{
    const MousePosition point{x, y};
    if (settingsOpen_)
    {
        if (contains(uiSettingsLanguageButton(), point))
        {
            return MainMenuCommand::ToggleLanguage;
        }
        return contains(uiSettingsBackButton(), point)
            ? std::optional<MainMenuCommand>{MainMenuCommand::Settings}
            : std::nullopt;
    }
    for (std::size_t index = 0; index < 4; ++index)
    {
        if (contains(mainMenuButton(index), point))
        {
            return static_cast<MainMenuCommand>(index);
        }
    }
    return std::nullopt;
}

SDL_FRect App::pauseMenuButton(std::size_t index) const noexcept
{
    return SDL_FRect{
        500.0F,
        280.0F + static_cast<float>(index) * 58.0F,
        280.0F,
        46.0F};
}

std::optional<PauseMenuCommand> App::pauseMenuCommandAt(
    float x,
    float y) const noexcept
{
    const MousePosition point{x, y};
    if (pauseMenu_.settingsOpen())
    {
        if (contains(uiSettingsLanguageButton(), point))
        {
            return PauseMenuCommand::ToggleLanguage;
        }
        return contains(uiSettingsBackButton(), point)
            ? std::optional<PauseMenuCommand>{PauseMenuCommand::Settings}
            : std::nullopt;
    }
    if (gameSession_.baseDefenseActive() && contains(pauseMenuButton(4), point))
        return PauseMenuCommand::AbandonBaseDefense;
    for (std::size_t index = 0; index < 4; ++index)
    {
        if (contains(pauseMenuButton(index), point))
        {
            return static_cast<PauseMenuCommand>(index);
        }
    }
    return std::nullopt;
}

void App::handlePauseMenuCommand(PauseMenuCommand command)
{
    if (!pauseMenu_.isOpen())
    {
        return;
    }
    if (pauseMenu_.settingsOpen())
    {
        if (command == PauseMenuCommand::ToggleLanguage)
        {
            toggleLanguage();
        }
        else if (command == PauseMenuCommand::Settings)
        {
            static_cast<void>(pauseMenu_.handleEscape());
        }
        return;
    }

    if(command==PauseMenuCommand::AbandonBaseDefense &&
       deferInventoryBarrier([this,command]{handlePauseMenuCommand(command);}))return;
    switch (command)
    {
    case PauseMenuCommand::Continue:
        pauseMenu_.close();
        baseDefenseAbandonArmed_ = false;
        uiMessage_.clear();
        break;
    case PauseMenuCommand::Settings:
        pauseMenu_.showSettings();
        break;
    case PauseMenuCommand::MainMenu:
        if (gameSession_.developerLightingPreset() && gameFlow_.leaveDeveloperRange()) {
            closeInventory();
            pauseMenu_.close();
            developerRangePanelOpen_ = false;
            uiMessage_.clear();
            break;
        }
        if(gameSession_.developerRangeActive())static_cast<void>(gameFlow_.leaveDeveloperRange());
        trackProfileUiSubmission(gameFlow_.requestWorldDurabilityBarrier(),[this](const ProfileUiCompletion &completion) {
            if(!completion.succeeded){uiMessage_=completion.message;return;}
            if(!gameFlow_.completeReturnToMainMenu(completion.requestId)){uiMessage_="CHANGES SAVED | REOPEN THE PAGE";return;}
            closeInventory();medicalWheelOpen_=false;medicalWheelOptions_.clear();cancelMagazineWheel();cancelThrowableUi();
            developerWeaponPanelOpen_=false;baseConstructionPanelOpen_=false;resetBaseFinalDetailsUi();
            basePlacementState_.reset();baseFixedFacilityPlacementState_.reset();deactivateBaseBuildCamera();
            selectedBasePlacedAssetId_.reset();selectedBaseFixedFacility_.reset();clearProfileItemContext();pauseMenu_.close();
            uiMessage_=gameSession_.hasSavedProfile()?"RETURNED TO MAIN MENU":"RETURNED TO MAIN MENU - NO PERSISTENT PROFILE";
        });
        break;
    case PauseMenuCommand::ExitDesktop:
        requestQuitAfterInventory();
        break;
    case PauseMenuCommand::ToggleLanguage:
        break;
    case PauseMenuCommand::AbandonBaseDefense:
        if (!baseDefenseAbandonArmed_) baseDefenseAbandonArmed_ = true;
        else
        {
            if(gameSession_.abandonBaseRealtimeDefense()) {
                baseDefenseAbandonArmed_ = false;
                pauseMenu_.close();
            } else if(gameSession_.baseDefenseActive() &&
                      !gameSession_.baseDefenseCheckpointStatus().failed &&
                      !gameSession_.baseDefenseSaveBlocked()) {
                static_cast<void>(deferInventoryBarrier([this] {
                    baseDefenseAbandonArmed_=false;pauseMenu_.close();
                }));
            }
        }
        uiMessage_ = gameSession_.persistenceMessage();
        break;
    }
}

void App::handleMainMenuCommand(MainMenuCommand command)
{
    if(command==MainMenuCommand::Continue || command==MainMenuCommand::NewGame) {
        failedHomeHintsProfileId_.clear();failedProfileUiContinuation_={};
    }
    if (settingsOpen_)
    {
        if (command == MainMenuCommand::ToggleLanguage)
        {
            toggleLanguage();
        }
        else if (command == MainMenuCommand::Settings)
        {
            settingsOpen_ = false;
        }
        return;
    }

    if (command == MainMenuCommand::Continue)
    {
        weaponSupplyCacheProfileId_.clear();
        firstRaidHintsHiddenForRun_ = false;
        if (!gameSession_.hasSavedProfile())
        {
            uiMessage_ = "NO VALID PRIMARY SAVE";
            return;
        }
        if (!gameFlow_.continueGame())
        {
            uiMessage_ = gameSession_.persistenceMessage();
            return;
        }
        uiMessage_ = gameSession_.recoveredAbandonedRaid()
            ? "UNFINISHED RAID RESTORED TO BASE"
            : gameSession_.lastSaveLoadStatus() ==
                    SaveLoadStatus::RecoveredBackup
                ? "RECOVERED SAFE BACKUP"
                : "PROFILE LOADED";
        return;
    }

    if (command == MainMenuCommand::NewGame)
    {
        if (gameSession_.hasSavedProfile() && !newGameOverwriteArmed_)
        {
            newGameOverwriteArmed_ = true;
            uiMessage_ = "PRESS NEW GAME AGAIN TO OVERWRITE";
            return;
        }
        const auto ticks = std::chrono::system_clock::now()
            .time_since_epoch().count();
        if (!gameFlow_.startNewGame(
                "profile-" + std::to_string(ticks), true, kFixedHomeTownLayout))
        {
            uiMessage_ = gameSession_.persistenceMessage();
            return;
        }
        newGameOverwriteArmed_ = false;
        weaponSupplyCacheProfileId_.clear();
        firstRaidHintsHiddenForRun_ = false;
        uiMessage_ = "NEW PROFILE CREATED";
        return;
    }

    if (command == MainMenuCommand::Settings)
    {
        settingsOpen_ = true;
        uiMessage_.clear();
        return;
    }
    running_ = false;
}

void App::toggleLanguage()
{
    finalDiscretePress_.cancel();
    itemDetailsInteraction_ = {}; deviceBatteryDrag_.reset();
    const UiLanguage language = toggledUiLanguage(uiTextRenderer_.language());
    uiTextRenderer_.setLanguage(language);
    clearProfileItemContext();
    if (!saveUiLanguage(settingsPath_, language))
    {
        uiMessage_ = "LANGUAGE CHANGED - SETTINGS SAVE FAILED";
        return;
    }
    uiMessage_ = "LANGUAGE UPDATED";
}

std::string App::nextProfileTransactionId(const char *prefix)
{
    ++profileTransactionSequence_;
    return fmt::format(
        "ui.{}.rev{}.{}",
        prefix,
        gameSession_.profile().revision,
        profileTransactionSequence_);
}

SDL_FRect App::screenPrimaryButton() const noexcept
{
    return SDL_FRect{
        kFlowButtonX,
        kFlowButtonY,
        kFlowButtonWidth,
        kFlowButtonHeight};
}

bool App::screenPrimaryButtonContains(
    float x,
    float y) const noexcept
{
    const SDL_FRect button =
        screenPrimaryButton();

    return x >= button.x &&
           y >= button.y &&
           x < button.x + button.w &&
           y < button.y + button.h;
}

SDL_FRect App::raidMapPreviousButton() const noexcept
{
    return SDL_FRect{422.0F, 226.0F, 54.0F, 42.0F};
}

SDL_FRect App::raidMapNextButton() const noexcept
{
    return SDL_FRect{804.0F, 226.0F, 54.0F, 42.0F};
}

SDL_FRect App::raidLostRecordsButton() const noexcept
{
    return SDL_FRect{920.0F, 184.0F, 200.0F, 34.0F};
}

SDL_FRect App::baseAutoDefenseButton() const noexcept
{
    return base_siege_warning_layout::automatic;
}

SDL_FRect App::raidIntelligenceButton(std::size_t index) const noexcept
{
    return SDL_FRect{
        382.0F,
        326.0F + static_cast<float>(index) * 42.0F,
        260.0F,
        34.0F};
}

SDL_FRect App::loadoutArchetypeButton(std::size_t index) const noexcept
{
    return SDL_FRect{
        666.0F,
        326.0F + static_cast<float>(index) * 40.0F,
        454.0F,
        34.0F};
}

void App::openRaidSceneContainer(AssetInstanceId id)
{
    profileInventoryInteraction_.reset();
    clearProfileItemContext();
    openedRaidSceneContainerId_ = id;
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
    // A close request immediately discards old pointer targets and selections.
    // The visible page still waits for its durable confirmation below.
    inventoryWeaponComponentsOpen_ = false;
    resetWeaponComponentsUi();
    profileDetailsAsset_.reset(); itemDetailsInteraction_ = {}; deviceBatteryDrag_.reset();
    inventoryInteraction_.reset();
    profileInventoryInteraction_.reset();
    profilePresentation_ = {};
    clearProfileItemContext();
    profileAssetSelection_.reset();
    input_.suppressPrimaryPointerUntilRelease();

    const auto status=gameSession_.baseDefenseActive()?gameSession_.baseDefenseCheckpointStatus():gameSession_.baseDailyCheckpointStatus();
    const bool failedBrowsingExit=gameFlow_.state()==GameFlowState::Base && !gameSession_.inventoryPersistencePending() &&
        (status.failed || gameSession_.baseDailySaveBlocked() || gameSession_.baseDefenseSaveBlocked());
    if(!failedBrowsingExit && inventoryOverlayState_.isOpen() && deferInventoryBarrier([this]{closeInventory();}))return;
    // These IDs retain the external page's rendering identity while waiting;
    // clearing them early would switch a ground-container view to the Stash.
    openedBaseGroundContainerId_.reset();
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

void App::updateBase(float deltaTime)
{
    updateBaseOperationNotices(deltaTime);
    if (developerWeaponPanelBlocksGameplayThisFrame_)
    {
        pendingBaseClicks_.clear();
        pendingBaseRightClicks_.clear();
        pendingInventoryUiEvents_.clear();
        pendingProfileRightClicks_.clear();
        input_.suppressPrimaryPointerUntilRelease();
        return;
    }

    if (handleBaseDefenseControls()) return;
    if (updateBaseSiegeWarning(deltaTime)) return;

    if (baseConstructionPanelOpen_)
    {
        if (input_.wasActionJustPressed(GameAction::InventoryCancel))
        {
            if (cancelBaseFortificationUi())
            {
                pendingBaseClicks_.clear(); pendingBaseRightClicks_.clear();
                uiMessage_.clear(); input_.suppressPrimaryPointerUntilRelease(); return;
            }
            if (baseFacilityContextMenu_.has_value())
            {
                baseFacilityContextMenu_.reset();
                pendingBaseClicks_.clear();
                pendingBaseRightClicks_.clear();
                uiMessage_.clear();
                input_.suppressPrimaryPointerUntilRelease();
                return;
            }
            baseConstructionPanelOpen_ = false; resetBaseFinalDetailsUi();
            deactivateBaseBuildCamera();
            selectedBasePlacedAssetId_.reset();
            selectedBaseFixedFacility_.reset();
            pendingBaseClicks_.clear();
            pendingBaseRightClicks_.clear();
            uiMessage_ = "BASE BUILD PANEL CLOSED";
            input_.suppressPrimaryPointerUntilRelease();
            return;
        }
        if (updateBaseBuildCameraKeyboard(deltaTime))
        {
            baseFacilityContextMenu_.reset();
            fortificationBuildUi_.menu.reset();
        }
        updateBaseFortificationUi();
        if (!baseConstructionPanelOpen_)
        {
            pendingBaseClicks_.clear(); pendingBaseRightClicks_.clear(); return;
        }
        for (const BasePointerClick &click : pendingBaseClicks_)
        {
            if (baseFacilityContextMenu_.has_value())
                handleBaseFacilityContextMenuClick(click.position);
            else
                handleBaseConstructionPanelClick(click.position);
        }
        for (MousePosition position : pendingBaseRightClicks_)
            handleBaseConstructionRightClick(position);
        pendingBaseClicks_.clear();
        pendingBaseRightClicks_.clear();
        pendingInventoryUiEvents_.clear();
        pendingProfileRightClicks_.clear();
        input_.suppressPrimaryPointerUntilRelease();
        return;
    }

    if (baseFixedFacilityPlacementState_.has_value())
    {
        if (input_.wasActionJustPressed(GameAction::InventoryCancel))
        {
            const bool reopenPanel =
                baseFixedFacilityPlacementState_->returnToBuildPanel;
            baseFixedFacilityPlacementState_.reset();
            baseConstructionPanelOpen_ = reopenPanel;
            if (!reopenPanel)
                deactivateBaseBuildCamera();
            pendingBaseClicks_.clear();
            uiMessage_ = "BASE FACILITY PLACEMENT CANCELLED";
            input_.suppressPrimaryPointerUntilRelease();
            return;
        }
        static_cast<void>(updateBaseBuildCameraKeyboard(deltaTime));
        for (const BasePointerClick &click : pendingBaseClicks_)
        {
            const Vec2 worldPosition = baseScreenToWorld(
                {click.position.x, click.position.y});
            const BaseFacilityKind facility =
                baseFixedFacilityPlacementState_->facility;
            const bool installing =
                baseFixedFacilityPlacementState_->mode ==
                BaseFixedFacilityPlacementState::Mode::Install;
            const bool reopenPanel=baseFixedFacilityPlacementState_->returnToBuildPanel;
            const BaseWorldUiCommand command=installing?BaseWorldUiCommand{BaseUiInstallFacility{facility,worldPosition}}:
                BaseWorldUiCommand{BaseUiRepositionFacility{facility,worldPosition}};
            trackProfileUiResult<BaseFacilityLayoutReceipt>(gameFlow_.requestBaseWorldUiCommand(command,nextProfileTransactionId("base-core-facility-placement")),
                [this,installing,reopenPanel](const auto &receipt){
                    uiMessage_=receipt.succeeded?(installing?"BASE FACILITY INSTALLED":"BASE FACILITY REPOSITIONED"):receipt.message;
                    gameAudio_.play(receipt.succeeded?SoundEventId::InventoryMoveOrPlace:SoundEventId::UiDeny);
                    if(receipt.succeeded){baseFixedFacilityPlacementState_.reset();baseConstructionPanelOpen_=reopenPanel;
                        if(!reopenPanel)deactivateBaseBuildCamera();}
                });
            break;
        }
        pendingBaseClicks_.clear();
        input_.suppressPrimaryPointerUntilRelease();
        return;
    }

    if (basePlacementState_.has_value())
    {
        if (input_.wasActionJustPressed(GameAction::InventoryCancel))
        {
            const bool reopenPanel =
                basePlacementState_->returnToBuildPanel;
            basePlacementState_.reset();
            baseFixedFacilityPlacementState_.reset();
            baseConstructionPanelOpen_ = reopenPanel;
            if (!reopenPanel)
                deactivateBaseBuildCamera();
            pendingBaseClicks_.clear();
            pendingBaseRotate_ = false;
            uiMessage_ = "BASE FACILITY PLACEMENT CANCELLED";
            input_.suppressPrimaryPointerUntilRelease();
            return;
        }
        const AssetRecord *asset = gameSession_.profile().assets.find(
            basePlacementState_->assetId);
        if (asset == nullptr)
        {
            basePlacementState_.reset();
            deactivateBaseBuildCamera();
            pendingBaseClicks_.clear();
            pendingBaseRotate_ = false;
            uiMessage_ = "ASSET NO LONGER EXISTS";
            return;
        }
        static_cast<void>(updateBaseBuildCameraKeyboard(deltaTime));
        const ItemDefinition &definition = publishedContentRegistry().item(
            asset->definitionId);
        if (pendingBaseRotate_ && definition.canRotate)
        {
            basePlacementState_->orientation = rotatedClockwise(
                basePlacementState_->orientation);
        }
        pendingBaseRotate_ = false;
        for (const BasePointerClick &click : pendingBaseClicks_)
        {
            const Vec2 worldPosition = baseScreenToWorld(
                {click.position.x, click.position.y});
            const bool reposition = basePlacementState_->mode ==
                BasePlacementState::Mode::Reposition;
            const auto placement=*basePlacementState_;
            const BaseWorldUiCommand command=reposition?BaseWorldUiCommand{BaseUiRepositionAsset{placement.assetId,placement.orientation,worldPosition}}:
                BaseWorldUiCommand{BaseUiDropAsset{placement.assetId,placement.quantity,placement.orientation,worldPosition}};
            trackProfileUiResult<BaseGroundReceipt>(gameFlow_.requestBaseWorldUiCommand(command,nextProfileTransactionId("base-facility-placement")),
                [this,reposition,reopenPanel=placement.returnToBuildPanel](const auto &receipt){
                    uiMessage_=receipt.succeeded?(reposition?"BASE FACILITY REPOSITIONED":"BASE FACILITY PLACED"):receipt.message;
                    gameAudio_.play(receipt.succeeded?SoundEventId::InventoryMoveOrPlace:SoundEventId::UiDeny);
                    if(receipt.succeeded){basePlacementState_.reset();baseConstructionPanelOpen_=reopenPanel;
                        if(!reopenPanel)deactivateBaseBuildCamera();}
                });
            break;
        }
        pendingBaseClicks_.clear();
        input_.suppressPrimaryPointerUntilRelease();
        return;
    }

    const bool tacticalToggle = input_.wasActionJustPressed(
        GameAction::ToggleTacticalMap);
    const bool escapePressed = input_.wasActionJustPressed(
        GameAction::InventoryCancel);
    if (tacticalMapOpen_ && (tacticalToggle || escapePressed))
    {
        tacticalMapOpen_ = false;
        uiMessage_ = "HOME REGION MAP CLOSED";
    }
    else if (tacticalToggle &&
             !inventoryOverlayState_.isOpen() &&
             !gameFlow_.activeBaseFacility().has_value() &&
             !developerWeaponPanelOpen_)
    {
        tacticalMapOpen_ = true;
        uiMessage_ = "HOME REGION MAP OPEN - WORLD CONTINUES";
        input_.suppressPrimaryPointerUntilRelease();
    }

    const InventoryFrameInputDecision inventoryDecision =
        decideInventoryFrameInput(
            inventoryOverlayState_.isOpen(),
            !tacticalMapOpen_ &&
                input_.wasActionJustPressed(GameAction::ToggleInventory),
            escapePressed);

    if (inventoryDecision.controlAction == InventoryFrameControlAction::OpenInventory)
    {
        openedBaseGroundContainerId_.reset();
        gameFlow_.closeBaseFacility();
        resetBaseSupplyUi();
        resetBaseMedicalUi();
        resetBaseDormitoryUi();
        resetBaseAllocationUi();
        resetBaseDeploymentUi();
        lostRaidRecordsOpen_ = false;
        regionalOperationsOpen_ = false;
        resetRegionalOperationsUi();
        resetLostRecoveryUi();
        if (gameFlow_.baseWorld().canAccessStash())
        {
            inventoryOverlayState_.openContainerInventory();
            uiMessage_.clear();
        }
        else
        {
            inventoryOverlayState_.openPlayerInventory();
            uiMessage_ = "WAREHOUSE DISCONNECTED - RETURN TO BASE PARCEL";
        }
    }
    else if (inventoryDecision.controlAction == InventoryFrameControlAction::CloseInventory)
    {
        closeInventory();
    }
    else if (inventoryDecision.controlAction == InventoryFrameControlAction::CancelInteraction)
    {
        handleInventoryCancel();
    }

    if (inventoryOverlayState_.isOpen())
    {
        if (inventoryDecision.processUiEvents)
        {
            for (const InventoryUiEvent &event : pendingInventoryUiEvents_)
            {
                handleProfileInventoryUiEvent(event, false);
            }
            for (MousePosition position : pendingProfileRightClicks_)
            {
                handleProfileRightClick(position, false);
            }
        }
        pendingInventoryUiEvents_.clear();
        pendingProfileRightClicks_.clear();
        if (gameSession_.baseDefenseActive())
        {
            BaseInput inventoryInput = makeBaseGameplayInput();
            inventoryInput.inventoryOpen = true;
            inventoryInput.fireJustPressed = inventoryInput.firePressed = false;
            inventoryInput.interactJustPressed = inventoryInput.interactPressed = false;
            if(profileUiBusy())return;
            gameFlow_.updateBase(inventoryInput, deltaTime);
            samplePlayerWeaponPose(inventoryInput, deltaTime);
            consumePresentationAudioEvents();
        }
        return;
    }

    if (gameFlow_.activeBaseFacility().has_value())
    {
        if (gameSession_.baseDefenseActive())
        {
            BaseInput modalInput;
            modalInput.inventoryOpen = true;
            if(profileUiBusy())return;
            gameFlow_.updateBase(modalInput, deltaTime);
            samplePlayerWeaponPose(modalInput, deltaTime);
            consumePresentationAudioEvents();
        }
        if (input_.wasActionJustPressed(GameAction::InventoryCancel))
        {
            if (gameFlow_.activeBaseFacility() == BaseFacilityKind::Medical && medicalUi_.doses.open) {
                medicalUi_.doses = {};
                medicalUi_.press.reset();
                pendingMedicalEvents_.clear();
                medicalFeedback_.clear();
                uiMessage_.clear();
                refreshBaseMedicalUi(true);
                return;
            }
            if (gameFlow_.activeBaseFacility() == BaseFacilityKind::Workshop && workshopUi_.expediteOpen) {
                if (workshopUi_.selectedMaterial) workshopUi_.selectedMaterial.reset();
                else workshopUi_.expediteOpen = false;
                workshopUi_.press.reset();
                pendingWorkshopEvents_.clear();
                workshopFeedback_.clear();
                uiMessage_.clear();
                refreshBaseWorkshopUi(true);
                return;
            }
            if (gameFlow_.activeBaseFacility() == BaseFacilityKind::Workshop && workshopUi_.salvageOpen) {
                if (workshopUi_.salvageConfirmation) workshopUi_.salvageConfirmation.reset();
                else {
                    workshopUi_.salvageOpen = false;
                    workshopUi_.selectedGun.reset();
                }
                workshopUi_.press.reset();
                pendingWorkshopEvents_.clear();
                workshopFeedback_.clear();
                refreshBaseWorkshopUi(true);
                return;
            }
            if (gameFlow_.activeBaseFacility() == BaseFacilityKind::RaidGate &&
                regionalOperationsOpen_)
            {
                regionalOperationsOpen_ = false;
                resetRegionalOperationsUi();
                resetBaseDeploymentUi();
                deploymentWarningArmed_ = false;
                input_.suppressPrimaryPointerUntilRelease();
                pendingBaseClicks_.clear();
                uiMessage_.clear();
                return;
            }
            if (gameFlow_.activeBaseFacility() == BaseFacilityKind::RaidGate &&
                lostRaidRecordsOpen_)
            {
                lostRaidRecordsOpen_ = false;
                resetLostRecoveryUi();
                resetBaseDeploymentUi();
                input_.suppressPrimaryPointerUntilRelease();
                pendingBaseClicks_.clear();
                uiMessage_.clear();
                return;
            }
            gameFlow_.closeBaseFacility();
            resetBaseSupplyUi();
            resetBaseMedicalUi();
            resetBaseWorkshopUi();
            resetBaseGeneratorUi();
            resetBaseDormitoryUi();
        resetBaseAllocationUi();
        resetBaseDeploymentUi();
            profileAssetSelection_.reset();
            pendingBaseClicks_.clear();
            deploymentWarningArmed_ = false;
            lostRaidRecordsOpen_ = false;
            regionalOperationsOpen_ = false;
            resetRegionalOperationsUi();
            resetLostRecoveryUi();
            uiMessage_.clear();
            return;
        }

        if (pendingBaseRotate_ && profileAssetSelection_.has_value())
        {
            profileAssetSelection_->orientation = rotatedClockwise(
                profileAssetSelection_->orientation);
        }
        updateRegionalOperationsUi();
        auto lostRecoveryEvents = std::move(pendingLostRecoveryEvents_);
        pendingLostRecoveryEvents_.clear();
        for (const auto &event : lostRecoveryEvents) handleLostRecoveryEvent(event);
        auto deploymentEvents = std::move(pendingDeploymentEvents_);
        pendingDeploymentEvents_.clear();
        for (const auto &event : deploymentEvents) handleBaseDeploymentEvent(event);
        auto allocationEvents = std::move(pendingAllocationEvents_);
        pendingAllocationEvents_.clear();
        for (const auto &event : allocationEvents) handleBaseAllocationEvent(event);
        // Move the queue: closing the panel may clear its member queue.
        auto supplyEvents = std::move(pendingSupplyEvents_);
        pendingSupplyEvents_.clear();
        for (const auto &event : supplyEvents) handleBaseSupplyEvent(event);
        auto workshopEvents = std::move(pendingWorkshopEvents_);
        pendingWorkshopEvents_.clear();
        for (const auto &event : workshopEvents) handleBaseWorkshopEvent(event);
        auto generatorEvents = std::move(pendingGeneratorEvents_);
        pendingGeneratorEvents_.clear();
        for (const auto &event : generatorEvents) handleBaseGeneratorEvent(event);
        auto dormitoryEvents = std::move(pendingDormitoryEvents_);
        pendingDormitoryEvents_.clear();
        for (const auto &event : dormitoryEvents) handleBaseDormitoryEvent(event);
        auto medicalEvents = std::move(pendingMedicalEvents_);
        pendingMedicalEvents_.clear(); pendingWorkshopEvents_.clear();
        for (const auto &event : medicalEvents) handleBaseMedicalEvent(event);
        for (const BasePointerClick &click : pendingBaseClicks_)
        {
            handleBasePointerClick(click);
        }
        pendingBaseClicks_.clear();
        return;
    }

    BaseInput input = makeBaseGameplayInput();
    input.freezeObservationDirection=tacticalMapOpen_ || !windowHasInputFocus_;
    if (tacticalMapOpen_)
    {
        input.movementSpeedMultiplier = 0.45F;
        input.sprint = false;
        input.fireJustPressed = false;
        input.firePressed = false;
        input.aimDownSights = false;
        input.weaponSlotJustPressed.reset();
        input.interactJustPressed = false;
        input.interactPressed = false;
    }
    if (input.interactJustPressed && !gameSession_.blocksInteractionForOptics(input, deltaTime))
    {
        if (const auto nearest = gameFlow_.nearestBaseGroundAsset())
        {
            const AssetRecord *asset = gameSession_.profile().assets.find(
                nearest->assetId);
            const bool isContainer = asset != nullptr &&
                !publishedContentRegistry().item(asset->definitionId)
                    .containerCompartments.empty();
            if (isContainer)
            {
                const BaseGroundPlan plan =
                    gameFlow_.queryBaseGroundContainerAccess(
                        nearest->assetId);
                if (plan.canCommit)
                {
                    openedBaseGroundContainerId_ = nearest->assetId;
                    inventoryOverlayState_.openContainerInventory();
                    uiMessage_ = "BASE GROUND CONTAINER OPENED";
                    input_.suppressPrimaryPointerUntilRelease();
                }
                else
                {
                    uiMessage_ = plan.message;
                    gameAudio_.play(SoundEventId::UiDeny);
                }
            }
            else
            {
                trackProfileUiResult<BaseGroundReceipt>(gameFlow_.requestBaseWorldUiCommand(BaseUiPickupAsset{nearest->assetId,false},
                    nextProfileTransactionId("base-ground-pickup")),[this](const auto &receipt){
                        uiMessage_=receipt.succeeded?"BASE GROUND ITEM PICKED UP":receipt.message;
                        gameAudio_.play(receipt.succeeded?SoundEventId::InventoryPickup:SoundEventId::UiDeny);
                    });
            }
            input.interactJustPressed = false;
            input.interactPressed = false;
        }
        else if(const auto corpse=gameSession_.nearbyBaseCorpse())
        {
            const auto inspection=gameSession_.queryBaseCorpseInspection(corpse->corpseId);
            uiMessage_=inspection.canCommit?"CORPSE EMPTY":inspection.message;
            input.interactJustPressed=input.interactPressed=false;
        }
    }
    updatePlayerActionInput(input);
    input.freezeObservationDirection=input.freezeObservationDirection || medicalWheelOpen_ ||
        throwableWheelOpen_ || magazineWheelOpen_ || inventoryOverlayState_.isOpen();
    const auto actionMessageBefore=gameSession_.persistenceMessage();
    if(profileUiBusy())return;
    gameFlow_.updateBase(input, deltaTime);
    if (auto notice = gameFlow_.takeTownNotice(); !notice.empty())
        uiMessage_ = std::move(notice);
    samplePlayerWeaponPose(input, deltaTime);
    if((input.cycleFireModeJustPressed || !input.raidReloadIntents.empty() ||
        input.lightJustPressed || input.lightJustReleased || input.weaponSlotJustPressed) &&
       gameSession_.persistenceMessage()!=actionMessageBefore && !gameSession_.persistenceMessage().empty())
        uiMessage_=gameSession_.persistenceMessage();
    consumePresentationAudioEvents();
    const BaseWorld &baseWorld = gameFlow_.baseWorld();
    if (baseWorld.thrownIllumination().expiredLastAdvance() &&
        (uiMessage_.empty() || uiMessage_ == "ILLUMINATION THROWN"))
        uiMessage_ = "ILLUMINATION EXPIRED";
    for(unsigned pulse=0;pulse<baseWorld.noiseDecoy().pulsesLastUpdate();++pulse)
        gameAudio_.play(SoundEventId::NoiseDecoyPulse);
    if(baseWorld.grenadeExplodedLastUpdate())gameAudio_.play(SoundEventId::ImpactObstacle);
    if (baseWorld.shotFiredLastUpdate())
    {
        const auto tuning = gameSession_.developerWeaponTuning();
        const auto &acoustics = baseWorld.shotAcousticsLastUpdate();
        gameAudio_.play(
            weaponShotSound(tuning), acoustics.fireGain);
        gameAudio_.play(SoundEventId::WeaponFireTailOutdoor,
                        acoustics.outdoorTailGain);
    }
    for (const HitResult &hit : baseWorld.hitResultsLastUpdate())
    {
        if (hit.targetKind == HitTargetKind::Enemy)
        {
            gameAudio_.play(SoundEventId::ImpactEnemy);
            gameAudio_.play(hit.targetKilled ? SoundEventId::InfectedDeath : SoundEventId::InfectedHit);
        }
        else gameAudio_.play(hit.targetKind == HitTargetKind::Obstacle
            ? SoundEventId::ImpactObstacle : SoundEventId::ImpactGround);
    }
    if (gameFlow_.activeBaseFacility() == BaseFacilityKind::Storage)
    {
        gameFlow_.closeBaseFacility();
        openedBaseGroundContainerId_.reset();
        inventoryOverlayState_.openContainerInventory();
        uiMessage_.clear();
    }
}

void App::handleBasePointerClick(const BasePointerClick &click)
{
    const auto facility = gameFlow_.activeBaseFacility();
    if (!facility.has_value())
    {
        return;
    }

    if (*facility == BaseFacilityKind::RaidGate)
    {
        // Regional commands are owned by their native down/up adapter.
        if (regionalOperationsOpen_) return;
        // Lost-record commands are owned by their native down/up adapter.
        if (lostRaidRecordsOpen_) return;
        // Ordinary deployment input is owned by the native down/up queue.
        return;
    }

    // This conditionally available page has no inventory transactions.
    if (*facility == BaseFacilityKind::KitchenWater) return;

    // Allocation owns its native down/up queue; no down-only transaction route.
    if (*facility == BaseFacilityKind::Allocation) return;

    // These facilities own native down/up queues.
    if (*facility == BaseFacilityKind::Workshop || *facility == BaseFacilityKind::Generator) return;

    // Medical owns its down/up queue; the legacy down-only adapter must
    // never execute the same transaction through a second route.
    if (*facility == BaseFacilityKind::Medical) return;

    // Dormitory owns its native down/up queue; no legacy command adapter.
    if (*facility == BaseFacilityKind::Dormitory) return;

    if (*facility == BaseFacilityKind::Supply)
    {
        // Supply owns down/up gestures; legacy down-only callbacks cannot trade.
        return;
    }

    const ProfileState &profile = gameSession_.profile();
    for (EquipmentSlotKind slot : kProfileEquipmentSlots)
    {
        if (!contains(equipmentSlotRect(slot), click.position))
        {
            continue;
        }
        if (!profileAssetSelection_.has_value())
        {
            if (const auto equipped = equippedAsset(profile, slot))
            {
                const AssetRecord *asset = profile.assets.find(*equipped);
                profileAssetSelection_ = ProfileAssetSelection{
                    *equipped, 0, asset->orientation};
            }
            return;
        }
        if(submitInventoryUi(InventoryEquipCommand{profileAssetSelection_->instanceId,slot},
            nextProfileTransactionId("equip"),false,"EQUIPMENT UPDATED",SoundEventId::InventoryEquip))profileAssetSelection_.reset();
        return;
    }

    for (std::size_t actionIndex = 0; actionIndex < 5; ++actionIndex)
    {
        if (!contains(baseActionButton(actionIndex), click.position))
        {
            continue;
        }
        if (actionIndex == 3)
        {
            const auto weapon = firstEquippedWeapon(profile);
            if (!weapon.has_value())
            {
                uiMessage_ = "NO WEAPON EQUIPPED";
                return;
            }
            const AssetRecord *record = profile.assets.find(weapon->second);
            if (record->chamberedRound.has_value())
            {
                uiMessage_ = "WEAPON ALREADY CHAMBERED";
                return;
            }
            executeProfileContextAction(weapon->second,false);
            return;
        }
        if (!profileAssetSelection_.has_value())
        {
            uiMessage_ = "SELECT AN ASSET FIRST";
            return;
        }
        const AssetRecord *selected = profile.assets.find(
            profileAssetSelection_->instanceId);
        if (selected == nullptr)
        {
            profileAssetSelection_.reset();
            return;
        }
        const AssetInstanceId selectedId = selected->instanceId;
        if (actionIndex == 0)
        {
            const ItemDefinition &definition =
                publishedContentRegistry().item(selected->definitionId);
            if (definition.category != ItemCategory::Magazine ||
                !definition.magazineUse.has_value())
            {
                uiMessage_ = "SELECT A MAGAZINE TO FILL";
                return;
            }
            const AssetRecord *ammunition{};
            for (const AssetRecord *candidate : assetsInContainer(
                     profile,
                     ProfileContainerId::stash()))
            {
                if (publishedContentRegistry().ammunitionFitsMagazine(
                        candidate->definitionId, selected->definitionId))
                {
                    ammunition = candidate;
                    break;
                }
            }
            if (ammunition == nullptr)
            {
                uiMessage_ = "NO COMPATIBLE STASH AMMUNITION";
                return;
            }
            if(gameSession_.startAlphaLoadMagazine(ammunition->instanceId,selectedId,0)) {
                uiMessage_="MAGAZINE PACKING STARTED";closeInventory();
            } else uiMessage_="AMMUNITION CANNOT BE LOADED";
            return;
        }
        if (actionIndex == 1)
        {
            executeProfileContextAction(selectedId,false);
            return;
        }
        if (actionIndex == 2)
        {
            std::optional<AssetInstanceId> weapon;
            for (const EquipmentSlotKind slot : kWeaponEquipmentSlots)
            {
                const auto candidate = equippedAsset(profile, slot);
                if (candidate.has_value() && queryWeaponAmmo(
                        profile,
                        publishedContentRegistry(),
                        InstallMagazineCommand{*candidate, selected->instanceId})
                        .canCommit)
                {
                    weapon = candidate;
                    break;
                }
            }
            if (!weapon.has_value())
            {
                uiMessage_ = "NO COMPATIBLE EQUIPPED WEAPON";
                return;
            }
            if(gameSession_.startAlphaReload(*weapon,selectedId)) {
                uiMessage_="RELOAD STARTED (2 SEC)";profileAssetSelection_.reset();closeInventory();
            } else uiMessage_="MAGAZINE CANNOT BE INSTALLED";
            return;
        }

        executeProfileContextAction(selectedId,false);
        profileAssetSelection_.reset();
        return;
    }

    for (const ProfileGridView &view : profileGridViews(profile, true))
    {
        InventoryGridSize size{};
        try
        {
            size = profileContainerSize(
                profile,
                publishedContentRegistry(),
                view.container);
        }
        catch (...)
        {
            continue;
        }
        const SDL_FRect bounds{
            view.x,
            view.y,
            static_cast<float>(size.width) * view.cellSize,
            static_cast<float>(size.height) * view.cellSize};
        if (!contains(bounds, click.position))
        {
            continue;
        }
        const GridPosition cell{
            static_cast<int>((click.position.x - view.x) / view.cellSize),
            static_cast<int>((click.position.y - view.y) / view.cellSize)};
        if (!profileAssetSelection_.has_value())
        {
            const auto occupant = profileAssetAtCell(
                profile,
                publishedContentRegistry(),
                view.container,
                cell);
            if (occupant.has_value())
            {
                const AssetRecord *asset = profile.assets.find(*occupant);
                std::uint32_t quantity{};
                if (click.controlPressed != click.shiftPressed)
                {
                    quantity = click.controlPressed
                        ? 1U
                        : (asset->quantity + 1U) / 2U;
                }
                profileAssetSelection_ = ProfileAssetSelection{
                    *occupant,
                    quantity,
                    asset->orientation};
                uiMessage_ = quantity == 0
                    ? "ASSET SELECTED"
                    : fmt::format("LOCKED QUANTITY {}", quantity);
            }
            return;
        }

        if(submitInventoryUi(InventoryMoveCommand{profileAssetSelection_->instanceId,profileAssetSelection_->quantity,
            StoredAssetLocation{view.container,cell},profileAssetSelection_->orientation},nextProfileTransactionId("move"),
            false,"INVENTORY UPDATED",SoundEventId::InventoryMoveOrPlace))profileAssetSelection_.reset();
        return;
    }

    profileAssetSelection_.reset();
    uiMessage_.clear();
}

void App::handleRaidProfileClick(const BasePointerClick &click)
{
    const ProfileState &profile = gameSession_.profile();
    if (contains(baseActionButton(4), click.position))
    {
        if (!profileAssetSelection_.has_value() ||
            !gameSession_.startAlphaHeal(
                profileAssetSelection_->instanceId))
        {
            uiMessage_ = "SELECT A CARRIED MEDKIT WHILE INJURED";
            return;
        }
        profileAssetSelection_.reset();
        uiMessage_ = "MEDKIT ACTION STARTED";
        closeInventory();
        return;
    }

    for (const ProfileGridView &view : profileGridViews(profile, false))
    {
        if (view.container.kind == ProfileContainerKind::Stash)
        {
            continue;
        }
        InventoryGridSize size{};
        try
        {
            size = profileContainerSize(
                profile,
                publishedContentRegistry(),
                view.container);
        }
        catch (...)
        {
            continue;
        }
        const SDL_FRect bounds{
            view.x,
            view.y,
            static_cast<float>(size.width) * view.cellSize,
            static_cast<float>(size.height) * view.cellSize};
        if (!contains(bounds, click.position))
        {
            continue;
        }
        const GridPosition cell{
            static_cast<int>((click.position.x - view.x) / view.cellSize),
            static_cast<int>((click.position.y - view.y) / view.cellSize)};
        if (!profileAssetSelection_.has_value())
        {
            const auto occupant = profileAssetAtCell(
                profile,
                publishedContentRegistry(),
                view.container,
                cell);
            if (occupant.has_value())
            {
                const AssetRecord *asset = profile.assets.find(*occupant);
                std::uint32_t quantity{};
                if (click.controlPressed != click.shiftPressed)
                {
                    quantity = click.controlPressed
                        ? 1U
                        : (asset->quantity + 1U) / 2U;
                }
                profileAssetSelection_ = ProfileAssetSelection{
                    *occupant,
                    quantity,
                    asset->orientation};
                uiMessage_ = "CARRIED ASSET SELECTED";
            }
            return;
        }

        const InventoryReceipt receipt = gameSession_.executeProfileInventory(
            InventoryMoveCommand{
                profileAssetSelection_->instanceId,
                profileAssetSelection_->quantity,
                StoredAssetLocation{view.container, cell},
                profileAssetSelection_->orientation},
            nextProfileTransactionId("raid-move"));
        uiMessage_ = receipt.succeeded
            ? "CARRIED INVENTORY UPDATED"
            : receipt.message;
        if (receipt.succeeded)
        {
            profileAssetSelection_.reset();
        }
        return;
    }

    profileAssetSelection_.reset();
}

const UiFieldCanvas *App::activeProfileCanvas() const
{
    return fieldKitActive() ? fieldKit_.get() : nullptr;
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
    const bool includeStash = !inRaid &&
        (inventoryOverlayState_.showsExternalContainer() || gameFlow_.activeBaseFacility() == BaseFacilityKind::Storage) &&
        !externalContainerId.has_value();
    const ProfileState &profile = gameSession_.profileForInventoryPresentation();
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
                              externalContainerId, &profilePresentation_, activeProfileCanvas());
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
            for (const ProfileGridView &view : profileGridViews(
                     profile,
                     false,
                     sourceIsExternal
                         ? std::nullopt
                         : externalContainerId))
            {
                const bool viewIsExternal =
                    view.container.kind ==
                        ProfileContainerKind::AssetCompartment &&
                    view.container.ownerAssetId == *externalContainerId;
                if (viewIsExternal == !sourceIsExternal)
                    destinations.push_back(view.container);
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
                              externalContainerId, &profilePresentation_, activeProfileCanvas());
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
    const GridPosition grabOffset =
        profileInventoryInteraction_.activeDragVisual().has_value()
            ? GridPosition{
                  static_cast<int>(std::floor(
                      profileInventoryInteraction_.activeDragVisual()
                          ->grabOffsetInCells.x)),
                  static_cast<int>(std::floor(
                      profileInventoryInteraction_.activeDragVisual()
                          ->grabOffsetInCells.y))}
            : GridPosition{};
    const auto target = profileDropTargetAt(
        profile, pointer.position, includeStash,
        !inRaid && !externalContainerId.has_value(), grabOffset,
        profileInventoryInteraction_.source().has_value()
            ? std::optional<AssetInstanceId>{profileInventoryInteraction_
                                                 .source()
                                                 ->instanceId}
            : std::nullopt,
        externalContainerId, &profilePresentation_, activeProfileCanvas());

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
                                                  externalContainerId,&profilePresentation_,canvas);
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

std::vector<UiItemActionEntry> App::availableProfileItemActions(AssetInstanceId id, bool inRaid) const
{
    const auto &profile = gameSession_.profileForInventoryPresentation();
    auto actions = projectUiItemActions(profile, publishedContentRegistry(), id, inRaid,
        gameSession_.playerGameplayContext().available ? MedicalAccess::CarriedOnly : MedicalAccess::AnyOwned);
    const auto *asset = profile.assets.find(id);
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
    const bool includeStash = !inRaid &&
        (inventoryOverlayState_.showsExternalContainer() || gameFlow_.activeBaseFacility() == BaseFacilityKind::Storage) &&
        !externalContainerId.has_value();
    const auto hit =
        profileAssetHitAt(gameSession_.profileForInventoryPresentation(), position, includeStash,
                          externalContainerId, &profilePresentation_, activeProfileCanvas());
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
        pendingInventoryUiFeedback_.insert_or_assign(submission.requestId,
            PendingInventoryUiFeedback{std::move(successMessage),sound,item});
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
        if(found!=pendingInventoryUiFeedback_.end())pendingInventoryUiFeedback_.erase(found);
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

namespace {
std::optional<WeaponComponentCommand> dragMountCommand(const ProfileState &profile,
                                                       AssetInstanceId gun, AssetInstanceId part)
{
    const auto *weapon = profile.assets.find(gun);
    const auto *component = profile.assets.find(part);
    if (!weapon || !component) return std::nullopt;
    const auto &definition = publishedContentRegistry().item(component->definitionId);
    const auto slot = weaponComponentSlotFor(definition, weapon->definitionId);
    if (!slot) return std::nullopt;
    return WeaponComponentCommand{gun, *slot, part};
}
}

void App::executeProfileDrop(const ProfileDropRequest &request, bool inRaid)
{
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
        const auto command = dragMountCommand(profile, mount->weaponAssetId, request.source.instanceId);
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
    const ItemCategory category = publishedContentRegistry()
        .item(asset->definitionId).category;
    if (gameSession_.playerGameplayContext().available)
    {
        if (category == ItemCategory::Magazine)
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
    if(category==ItemCategory::Magazine)
        submitWeaponAmmoUi(UnloadMagazineCommand{id,ProfileContainerId::stash()},nextProfileTransactionId("base-unload"),
            [this](const auto &receipt){uiMessage_=receipt.succeeded?"MAGAZINE UNLOADED":receipt.message;});
    else if(category==ItemCategory::Medical)
        submitProfileUi<MedicalUseReceipt>(ProfileUiBaseMedicalCommand{id},nextProfileTransactionId("base-medical"),
            [this](const auto &receipt){uiMessage_=receipt.succeeded?(receipt.healedAmount>0?fmt::format("HEALED {} HP",receipt.healedAmount):"MEDICAL EFFECT APPLIED"):receipt.message;});
    else if(category==ItemCategory::Weapon)
        submitWeaponAmmoUi(ChamberWeaponCommand{id},nextProfileTransactionId("base-chamber"),
            [this](const auto &receipt){uiMessage_=receipt.succeeded?"WEAPON CHAMBERED":receipt.message;});
}

InventoryGridLayout
App::inventoryGridLayout(
    InventoryContainerId container) const
{
    const GridInventory &inventory =
        inventoryFor(container);

    const GridInventory &playerInventory =
        gameSession_.world().inventory();
    const GridInventory &externalInventory =
        gameSession_.world().containerInventory();

    const float playerPanelWidth =
        static_cast<float>(playerInventory.width()) *
            kInventoryCellSize +
        kInventoryPanelPadding * 2.0F;

    const float externalPanelWidth =
        static_cast<float>(externalInventory.width()) *
            kInventoryCellSize +
        kInventoryPanelPadding * 2.0F;

    const float totalWidth =
        inventoryOverlayState_.showsExternalContainer()
            ? playerPanelWidth +
                  kInventoryPanelsGap +
                  externalPanelWidth
            : playerPanelWidth;

    const float usableWidth =
        static_cast<float>(kWindowWidth) -
        kInventoryDropWidth;

    const float firstPanelX =
        (usableWidth - totalWidth) /
        2.0F;

    const float panelX =
        container == InventoryContainerId::Player
            ? firstPanelX
            : firstPanelX +
                  playerPanelWidth +
                  kInventoryPanelsGap;

    return InventoryGridLayout{
        panelX + kInventoryPanelPadding,
        kInventoryPanelY +
            kInventoryPanelPadding +
            kInventoryHeaderHeight,
        kInventoryCellSize,
        InventoryGridSize{
            inventory.width(),
            inventory.height()}};
}

std::optional<InventoryGridLocation>
App::inventoryLocationAt(
    MousePosition position) const
{
    const std::optional<GridPosition> playerCell =
        inventoryGridLayout(InventoryContainerId::Player)
            .screenToGrid(position);

    if (playerCell.has_value())
    {
        return InventoryGridLocation{
            InventoryContainerId::Player,
            *playerCell};
    }

    if (!inventoryOverlayState_.showsExternalContainer())
    {
        return std::nullopt;
    }

    const std::optional<GridPosition> externalCell =
        inventoryGridLayout(InventoryContainerId::External)
            .screenToGrid(position);

    if (externalCell.has_value())
    {
        return InventoryGridLocation{
            InventoryContainerId::External,
            *externalCell};
    }

    return std::nullopt;
}

GridInventory &App::inventoryFor(
    InventoryContainerId container) noexcept
{
    return container == InventoryContainerId::Player
        ? gameSession_.world().inventory()
        : gameSession_.world().containerInventory();
}

const GridInventory &App::inventoryFor(
    InventoryContainerId container) const noexcept
{
    return container == InventoryContainerId::Player
        ? gameSession_.world().inventory()
        : gameSession_.world().containerInventory();
}

SDL_FRect App::inventoryDropZone() const noexcept
{
    const InventoryScreenRect zone =
        makeRightEdgeInventoryDropZone(
            static_cast<float>(kWindowWidth),
            static_cast<float>(kWindowHeight),
            kInventoryDropWidth);

    return SDL_FRect{
        zone.x,
        zone.y,
        zone.width,
        zone.height};
}

bool App::inventoryDropZoneContains(
    MousePosition position) const noexcept
{
    return makeRightEdgeInventoryDropZone(
               static_cast<float>(kWindowWidth),
               static_cast<float>(kWindowHeight),
               kInventoryDropWidth)
        .contains(position);
}

void App::handleInventoryPointerEvent(
    const InventoryPointerEvent &event)
{
    const MousePosition position = event.position;
    const std::optional<InventoryGridLocation> location =
        inventoryLocationAt(position);
    const bool overDropZone =
        inventoryDropZoneContains(position);

    if (event.type == InventoryPointerEventType::Motion)
    {
        inventoryInteraction_.updatePointerPosition(
            position,
            location,
            overDropZone);
        return;
    }

    if (event.type == InventoryPointerEventType::LeftButtonDown)
    {
        inventoryInteraction_.updatePointerPosition(
            position,
            location,
            overDropZone);

        if (!location.has_value())
        {
            inventoryInteraction_.clearSelection();
            return;
        }

        const GridInventory &inventory =
            inventoryFor(location->container);
        const std::optional<ItemInstanceId> instanceId =
            inventory.occupantAt(location->cell);

        if (!instanceId.has_value())
        {
            inventoryInteraction_.clearSelection();
            return;
        }

        const std::optional<GridPosition> itemOrigin =
            inventory.originOf(*instanceId);

        if (!itemOrigin.has_value())
        {
            inventoryInteraction_.clearSelection();
            return;
        }

        const auto &placedItems = inventory.placedItems();
        const auto placedIt = std::find_if(
            placedItems.begin(),
            placedItems.end(),
            [instanceId](const PlacedItem &placed)
            {
                return placed.item.instanceId() == *instanceId;
            });

        if (placedIt == placedItems.end())
        {
            inventoryInteraction_.clearSelection();
            return;
        }

        const ItemDefinition &definition =
            itemDefinition(
                placedIt->item.definitionId());
        const InventoryFootprint footprint =
            inventoryFootprint(
                definition,
                placedIt->item.orientation());
        const InventoryGridLayout layout =
            inventoryGridLayout(location->container);
        const float cellSize = layout.cellSize();
        const MousePosition grabOffsetInCells{
            (position.x -
             (layout.gridX() +
              static_cast<float>(itemOrigin->x) * cellSize)) /
                cellSize,
            (position.y -
             (layout.gridY() +
              static_cast<float>(itemOrigin->y) * cellSize)) /
                cellSize};

        static_cast<void>(
            inventoryInteraction_.beginPointerPress(
                InventoryItemSelection{
                    location->container,
                    *instanceId},
                *itemOrigin,
                location->cell,
                position,
                InventoryPointerItemGeometry{
                    placedIt->item.orientation(),
                    footprint,
                    definition.canRotate,
                    grabOffsetInCells}));
        return;
    }

    const std::optional<InventoryPointerRequest> request =
        inventoryInteraction_.releasePointer(
            position,
            location,
            overDropZone);

    if (!request.has_value())
    {
        return;
    }

    if (const auto *placement =
            std::get_if<InventoryPlacementRequest>(&*request))
    {
        GridInventory &source =
            inventoryFor(placement->source.container);
        GridInventory &destination =
            inventoryFor(placement->destination.container);

        bool succeeded{};

        if (placement->selectedQuantity.has_value())
        {
            succeeded = gameSession_.world().placeInventoryItemQuantity(
                placement->source.container ==
                    InventoryContainerId::Player,
                placement->destination.container ==
                    InventoryContainerId::Player,
                placement->source.instanceId,
                *placement->selectedQuantity,
                placement->destination.cell,
                placement->orientation);
        }
        else
        {
            succeeded = tryPlaceWholeItemAt(
                source,
                destination,
                placement->source.instanceId,
                placement->destination.cell,
                placement->orientation);
        }

        if (succeeded &&
            placement->source.container !=
                placement->destination.container)
        {
            inventoryInteraction_.clearSelection();
        }

        return;
    }

    const InventoryDropRequest &drop =
        std::get<InventoryDropRequest>(*request);

    if (drop.source.container ==
            InventoryContainerId::Player &&
        (drop.selectedQuantity.has_value()
             ? gameSession_.world().dropInventoryItemQuantity(
                   drop.source.instanceId,
                   *drop.selectedQuantity,
                   drop.orientation)
             : gameSession_.world().dropInventoryItem(
                   drop.source.instanceId,
                   drop.orientation)))
    {
        inventoryInteraction_.clearSelection();
    }
}

void App::handleInventoryRotateEvent() noexcept
{
    static_cast<void>(
        inventoryInteraction_.rotatePointerItemClockwise());
}

void App::handleInventoryQuickTransferEvent(
    const InventoryQuickTransferEvent &event)
{
    if (event.pointerPosition.has_value())
    {
        const MousePosition position =
            *event.pointerPosition;

        inventoryInteraction_.updatePointerPosition(
            position,
            inventoryLocationAt(position),
            inventoryDropZoneContains(position));
    }

    const std::optional<InventoryQuickTransferRequest> request =
        decideInventoryQuickTransfer(
            inventoryOverlayState_.mode(),
            inventoryInteraction_.pointerPhase(),
            inventoryInteraction_.hoveredLocation());

    if (!request.has_value())
    {
        return;
    }

    GridInventory &source =
        inventoryFor(request->source.container);

    const InventoryContainerId destinationContainer =
        request->source.container == InventoryContainerId::Player
            ? InventoryContainerId::External
            : InventoryContainerId::Player;

    GridInventory &destination =
        inventoryFor(destinationContainer);

    if (tryTransferItemAtCellFirstFit(
            source,
            destination,
            request->source.cell))
    {
        inventoryInteraction_.clearSelection();
    }
}

void App::handleInventoryPartialTransferEvent(
    const InventoryPartialTransferEvent &event)
{
    const std::optional<InventoryPartialTransferMode> mode =
        decideInventoryPartialTransferMode(
            event.controlPressed,
            event.shiftPressed);

    if (!mode.has_value())
    {
        return;
    }

    if (inventoryInteraction_.pointerPhase() !=
        InventoryPointerPhase::Idle)
    {
        return;
    }

    const std::optional<InventoryGridLocation> location =
        inventoryLocationAt(event.pointerPosition);
    inventoryInteraction_.updatePointerPosition(
        event.pointerPosition,
        location,
        inventoryDropZoneContains(event.pointerPosition));

    if (!location.has_value())
    {
        return;
    }

    GridInventory &source =
        inventoryFor(location->container);
    const std::optional<ItemInstanceId> instanceId =
        source.occupantAt(location->cell);

    if (!instanceId.has_value())
    {
        return;
    }

    const std::optional<std::uint32_t> availableQuantity =
        source.quantityOf(*instanceId);

    if (!availableQuantity.has_value())
    {
        return;
    }

    const std::uint32_t requestedQuantity =
        inventoryPartialTransferQuantity(
            *mode,
            *availableQuantity);

    const auto &placedItems = source.placedItems();
    const auto placedIt = std::find_if(
        placedItems.begin(),
        placedItems.end(),
        [instanceId](const PlacedItem &placed)
        {
            return placed.item.instanceId() == *instanceId;
        });

    if (placedIt == placedItems.end())
    {
        return;
    }

    const ItemDefinition &definition =
        itemDefinition(placedIt->item.definitionId());
    if (definition.maxStackSize <= 1)
    {
        return;
    }

    const std::optional<GridPosition> itemOrigin =
        source.originOf(*instanceId);
    if (!itemOrigin.has_value())
    {
        return;
    }

    const InventoryGridLayout layout =
        inventoryGridLayout(location->container);
    const float cellSize = layout.cellSize();
    const InventoryFootprint footprint =
        inventoryFootprint(
            definition,
            placedIt->item.orientation());
    const MousePosition grabOffsetInCells{
        (event.pointerPosition.x -
         (layout.gridX() +
          static_cast<float>(itemOrigin->x) * cellSize)) /
            cellSize,
        (event.pointerPosition.y -
         (layout.gridY() +
          static_cast<float>(itemOrigin->y) * cellSize)) /
            cellSize};

    static_cast<void>(
        inventoryInteraction_.beginQuantityPointerDrag(
            InventoryItemSelection{
                location->container,
                *instanceId},
            *itemOrigin,
            location->cell,
            event.pointerPosition,
            InventoryPointerItemGeometry{
                placedIt->item.orientation(),
                footprint,
                definition.canRotate,
                grabOffsetInCells},
            requestedQuantity));
}

// Process SDL events, set running_ to false if quit event is received
void App::processEvents()
{
    syncRaidChalkRoutes();
    syncBaseSiegeWarningUi();
    pendingSiegeWarningAction_.reset();
    pendingLostRecoveryEvents_.clear();
    pendingRegionalEvents_.clear();
    pendingDeploymentEvents_.clear();
    siegeWarningBlocksGameplayThisFrame_ = baseSiegeWarningVisible();
    pendingInventoryUiEvents_.clear();
    pendingProfileRightClicks_.clear();
    pendingBaseClicks_.clear();
    pendingSupplyEvents_.clear();
    pendingAllocationEvents_.clear();
    pendingMedicalEvents_.clear(); pendingWorkshopEvents_.clear(); pendingDormitoryEvents_.clear();
    pendingGeneratorEvents_.clear();
    pendingBaseRightClicks_.clear();
    pendingBaseRotate_ = false;
    pendingMainMenuCommand_.reset();
    pendingPauseMenuCommand_.reset();
    finalDiscreteSubmitted_ = false;
    pendingScreenConfirm_ = false;
    pendingRaidResultEvents_.clear();
    raidResultConfirmRequested_ = false;
    raidResultInputCancelledThisFrame_ = false;
    fieldIntelligenceTradeUi_.interactRequested = false;
    fireSupportUiBlocksGameplayThisFrame_ = fireSupportOrdersOpen_;
    fireSupportTreatmentStartedThisFrame_ = false;
    homeFoundingInputBlockedThisFrame_ = homeFoundingPrompt_.has_value();
    developerWeaponPanelBlocksGameplayThisFrame_ =
        developerWeaponPanelOpen_;

    SDL_Event event;
    while (SDL_PollEvent(&event))
    {
        const auto viewport=windowUiViewport();
        if(event.type==SDL_EVENT_MOUSE_MOTION) {
            const auto point=viewport.toLogical({event.motion.x,event.motion.y});
            event.motion.x=point.x; event.motion.y=point.y;
            event.motion.xrel/=viewport.scale; event.motion.yrel/=viewport.scale;
            uiPointerInside_=true;
        } else if(event.type==SDL_EVENT_MOUSE_BUTTON_DOWN || event.type==SDL_EVENT_MOUSE_BUTTON_UP) {
            if (windowHasInputFocus_) uiPointerInside_=true;
            const auto point=viewport.toLogical({event.button.x,event.button.y});
            event.button.x=point.x; event.button.y=point.y;
            if(event.button.button==SDL_BUTTON_LEFT) uiPointerPressed_=event.type==SDL_EVENT_MOUSE_BUTTON_DOWN;
        }
        if(event.type==SDL_EVENT_WINDOW_MOUSE_LEAVE || event.type==SDL_EVENT_WINDOW_FOCUS_LOST) {
            uiPointerInside_=false; uiPointerPressed_=false; uiHoveredButton_=-1;
        }
        if(event.type==SDL_EVENT_WINDOW_MOUSE_ENTER) uiPointerInside_=true;
        if (event.type == SDL_EVENT_WINDOW_MOUSE_LEAVE ||
            event.type == SDL_EVENT_WINDOW_FOCUS_LOST ||
            event.type == SDL_EVENT_WINDOW_RESIZED ||
            event.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED) {
            raidChalkRoutes_.endStroke();
            raidChalkPress_.cancel();
            fieldIntelligenceTradeUi_.press.cancel();
            fireSupportPress_.cancel();
            fieldIntelligenceTradeUi_.pendingRow.reset();
            itemDetailsInteraction_ = {}; deviceBatteryDrag_.reset();
            raidResultUi_.press.reset();
            pendingRaidResultEvents_.clear();
            raidResultConfirmRequested_ = false;
            raidResultInputCancelledThisFrame_ = true;
            regionalUi_.press.reset();
            if (regionalUi_.confirmationKey) deploymentWarningArmed_ = false;
            regionalUi_.confirmationKey.reset();
            pendingRegionalEvents_.clear();
            lostRecoveryUi_.press.reset();
            lostRecoveryUi_.confirmationKey.reset();
            pendingLostRecoveryEvents_.clear();
            deploymentUi_.press.reset();
            pendingDeploymentEvents_.clear();
            deploymentUi_.confirmAfterInventorySave = false;
            if (deploymentUi_.confirmationKey) deploymentWarningArmed_ = false;
            deploymentUi_.confirmationKey.reset();
        }
        if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat && windowHasInputFocus_ &&
            fieldKit_ && fieldKitPageOpen() && !pauseMenu_.isOpen() && !profileDetailsAsset_ &&
            !profileContextMenu_ && !inventoryWeaponComponentsOpen_ && !uiPointerPressed_ &&
            !profileInventoryInteraction_.pointerGestureActive() && pendingInventoryUiEvents_.empty() &&
            (event.key.scancode == SDL_SCANCODE_F2 || event.key.scancode == SDL_SCANCODE_F3)) {
            if (event.key.scancode == SDL_SCANCODE_F2) {
                fieldKitLegacy_ = !fieldKitLegacy_;
                fieldKitWasOpen_ = false;
                profilePresentation_.chestScroll = 0;
                clearProfileItemContext();
            } else fieldKitReducedMotion_ = !fieldKitReducedMotion_;
            continue;
        }
        if (routeSquadDeploymentShortcut(event)) continue;
        input_.handleEvent(event);
        if ((event.type == SDL_EVENT_MOUSE_BUTTON_DOWN ||
             event.type == SDL_EVENT_MOUSE_BUTTON_UP) &&
            event.button.button == SDL_BUTTON_RIGHT &&
            (event.type == SDL_EVENT_MOUSE_BUTTON_UP || !tacticalMapOpen_))
            raidChalkAimBlockedUntilRelease_ = false;
        if (gameSession_.tacticalDeviceWheelOpen()) {
            if (event.type == SDL_EVENT_KEY_UP && event.key.scancode == SDL_SCANCODE_U)
                tacticalDeviceReleasePointer_ = wheelPointerOffset_;
            if (event.type == SDL_EVENT_MOUSE_WHEEL || event.type == SDL_EVENT_MOUSE_BUTTON_DOWN ||
                event.type == SDL_EVENT_MOUSE_BUTTON_UP) continue;
        }
        if (event.type == SDL_EVENT_WINDOW_MOUSE_LEAVE) {
            allocationUi_.press.reset(); pendingAllocationEvents_.clear();
            generatorPress_.cancel();
            pendingGeneratorEvents_.clear();
        }
        if (event.type == SDL_EVENT_WINDOW_RESIZED || event.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED) {
            medicalUi_.press.reset(); pendingMedicalEvents_.clear(); workshopUi_.cancelInteraction(); pendingWorkshopEvents_.clear(); dormitoryUi_.press.reset(); pendingDormitoryEvents_.clear(); allocationUi_.press.reset(); pendingAllocationEvents_.clear();
            generatorPress_.cancel();
            pendingGeneratorEvents_.clear();
        }
        if((medicalWheelOpen_ || throwableWheelOpen_ || magazineWheelOpen_) && event.type==SDL_EVENT_MOUSE_WHEEL) {
            const auto count=medicalWheelOpen_?medicalWheelOptions_.size():magazineWheelOpen_?magazineWheelOptions_.size():throwableWheelOptions_.size();
            const int pages=static_cast<int>(std::max<std::size_t>(1,(count+7)/8));
            const float direction=event.wheel.direction==SDL_MOUSEWHEEL_FLIPPED?-1.0F:1.0F;
            const int delta=event.wheel.y*direction>0?-1:event.wheel.y*direction<0?1:0;
            quickWheelPage_=static_cast<std::size_t>(std::clamp(static_cast<int>(quickWheelPage_)+delta,0,pages-1));
            const auto selected=quickWheelPage_*8+quickWheelSector(wheelPointerOffset_).value_or(0);
            if(medicalWheelOpen_)medicalWheelSelectedIndex_=selected;else if(magazineWheelOpen_)magazineWheelSelectedIndex_=selected;else throwableWheelSelected_=selected;
            continue;
        }

        if (event.type == SDL_EVENT_WINDOW_FOCUS_GAINED)
        {
            windowHasInputFocus_ = true;
        }
        if (event.type == SDL_EVENT_WINDOW_MOUSE_LEAVE ||
            event.type == SDL_EVENT_WINDOW_FOCUS_LOST)
        {
            if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST)
            {
                gameSession_.cancelPlayerControlIntent();
                gameSession_.cancelRaidFreightUnlock();
                gameSession_.cancelRaidFreightBreach();
                gameSession_.cancelRaidFuelExtraction();
                closeFieldIntelligenceTrade();
                closeFireSupportOrders();
                windowHasInputFocus_ = false;
                if (lightingConsoleEnabled_ && gameSession_.developerLightingPreset())
                    developerRangePanelOpen_ = false;
                homeFoundingPrompt_.reset();
                static_cast<void>(
                    SDL_SetWindowRelativeMouseMode(window_, false));
                relativeMouseModeActive_ = false;wheelPointerCaptureActive_=false;wheelPointerOffset_={};quickWheelPage_=0;
                pendingRelativeAimMotion_ = Vec2{};
                static_cast<void>(SDL_ShowCursor());
                systemCursorHidden_ = false;
            }
            supplyUi_.press.reset();
            generatorPress_.cancel();
            pendingGeneratorEvents_.clear();
            medicalUi_.press.reset(); pendingMedicalEvents_.clear(); workshopUi_.cancelInteraction(); pendingWorkshopEvents_.clear(); dormitoryUi_.press.reset(); pendingDormitoryEvents_.clear(); allocationUi_.press.reset(); pendingAllocationEvents_.clear();
            componentPress_.reset(); componentHover_.reset(); componentHoverPlan_.reset();
            if (inventoryWeaponComponentsOpen_) pendingInventoryUiEvents_.clear();
            pendingSupplyEvents_.clear();
            inventoryInteraction_.cancelPointerGesture();
            profileInventoryInteraction_.cancelPointerGesture();
            clearProfileItemContext();
            medicalWheelOpen_ = false;
            medicalWheelOptions_.clear();
            cancelMagazineWheel();
            gameSession_.cancelWeaponLightInput();
            developerWeaponPanelOpen_ = false;
            developerWeaponPanelBlocksGameplayThisFrame_ = true;
            baseConstructionPanelOpen_ = false; resetBaseFinalDetailsUi();
            baseFacilityContextMenu_.reset();
            basePlacementState_.reset();
            baseFixedFacilityPlacementState_.reset();
            deactivateBaseBuildCamera();
            if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST &&
                (gameFlow_.state() == GameFlowState::Base ||
                 gameFlow_.state() == GameFlowState::Raid))
            {
                pauseMenu_.open();
            }
        }

        if (event.type == SDL_EVENT_MOUSE_MOTION)
        {
            Vec2 motion{event.motion.xrel, event.motion.yrel};
            if (quickWheelOpen())
            {
                wheelPointerOffset_=moveQuickWheelPointer(wheelPointerOffset_,motion);
            }
            else if (relativeMouseModeActive_)
            {
                pendingRelativeAimMotion_.x += motion.x;
                pendingRelativeAimMotion_.y += motion.y;
            }
            else
            {
                const std::optional<Vec2> previousPointer =
                    pointerWorldPosition_;
                pointerWorldPosition_ = Vec2{
                    event.motion.x,
                    event.motion.y};
                if (previousPointer.has_value())
                {
                    motion = Vec2{
                        pointerWorldPosition_->x - previousPointer->x,
                        pointerWorldPosition_->y - previousPointer->y};
                }
            }
            if (gameFlow_.state() == GameFlowState::Base &&
                (baseConstructionPanelOpen_ ||
                 basePlacementState_.has_value() ||
                 baseFixedFacilityPlacementState_.has_value()) &&
                baseBuildCamera_.updatePointer(
                    {event.motion.x, event.motion.y},
                    baseConstructionZoom(),
                    gameFlow_.baseWorld().worldSize(),
                    baseBuildViewportWorldSize()))
            {
                baseFacilityContextMenu_.reset();
                fortificationBuildUi_.menu.reset();
            }
            if ((gameFlow_.state() == GameFlowState::Raid ||
                 gameFlow_.state() == GameFlowState::Base) &&
                !inventoryOverlayState_.isOpen() &&
                !fieldIntelligenceTradeUi_.open && !fireSupportUiBlocksGameplayThisFrame_ &&
                !pauseMenu_.isOpen() &&
                !developerWeaponPanelOpen_ &&
                !quickWheelOpen() &&
                !baseConstructionPanelOpen_ &&
                !basePlacementState_.has_value() &&
                !baseFixedFacilityPlacementState_.has_value() &&
                gameSession_.observeAlphaWeaponClearMotion(motion))
            {
                uiMessage_ = "WEAPON MALFUNCTION CLEARED";
            }
        }
        else if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN ||
                 event.type == SDL_EVENT_MOUSE_BUTTON_UP)
        {
            if (!relativeMouseModeActive_)
            {
                pointerWorldPosition_ = Vec2{
                    event.button.x,
                    event.button.y};
            }
        }

        if (event.type == SDL_EVENT_QUIT)
        {
            requestQuitAfterInventory();
            continue;
        }
        if (routeLightingConsoleEvent(event)) continue;
        if (routeFieldIntelligenceTradeInput(event)) continue;
        if((pendingInventoryBarrierAction_ || profileUiBusy()) &&
           (event.type==SDL_EVENT_KEY_DOWN || event.type==SDL_EVENT_MOUSE_BUTTON_DOWN ||
            event.type==SDL_EVENT_MOUSE_BUTTON_UP || event.type==SDL_EVENT_MOUSE_WHEEL)) {
            input_.suppressPrimaryPointerUntilRelease();continue;
        }
        if (routeFireSupportInput(event)) continue;

        if (baseConstructionPanelOpen_ && baseFinalDetailsOpen_ && !baseFacilityContextMenu_ &&
            !fortificationBuildUi_.menu && event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
            uiContains(uiBaseManagementExplanationRect(), {event.button.x,event.button.y})) {
            finalDiscretePress_.cancel();
            if (event.button.button == SDL_BUTTON_LEFT) input_.suppressPrimaryPointerUntilRelease();
            continue;
        }
        if (event.type==SDL_EVENT_KEY_DOWN && event.key.scancode==SDL_SCANCODE_ESCAPE && !event.key.repeat)
            resetBaseFinalDetailsUi();
        if (routeFinalDiscretePointer(event)) continue;
        if (routeFinalFeedbackWheel(event)) continue;

        if (event.type == SDL_EVENT_MOUSE_WHEEL &&
            (baseConstructionPanelOpen_ || gameSession_.baseDefenseSaveBlocked() || gameSession_.baseDailySaveBlocked() || baseSiegeWarningVisible())) {
            const auto point = viewport.toLogical({event.wheel.mouse_x, event.wheel.mouse_y});
            const bool feedback = (gameSession_.baseDefenseSaveBlocked() || gameSession_.baseDailySaveBlocked())
                ? uiContains(uiBaseDefenseFeedbackRect(), point) : baseSiegeWarningVisible()
                    ? uiContains({330,584,620,112}, point)
                    : baseConstructionPanelOpen_ && baseFinalDetailsOpen_ && uiContains(uiBaseManagementExplanationRect(), point);
            if (feedback) {
                const float direction = event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1.0F : 1.0F;
                baseFinalFeedbackScroll_ = std::max(0.0F, baseFinalFeedbackScroll_ - event.wheel.y * direction * 2.0F);
                continue;
            }
        }

        if((gameFlow_.state()==GameFlowState::MainMenu && settingsOpen_) ||
           (pauseMenu_.isOpen() && pauseMenu_.settingsOpen())) {
            if(event.type==SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button==SDL_BUTTON_LEFT) {
                bool sizeClick=false;
                const auto available=availableUiWindowArea();
                for(std::size_t i=0;i<kUiWindowSizes.size();++i) if(uiWindowSizeAllowed(kUiWindowSizes[i],available.width,available.height) && uiContains(uiSettingsSizeButton(i),{event.button.x,event.button.y})) {
                    pendingUiWindowSize_=i; sizeClick=true; break;
                }
                if(sizeClick) { input_.suppressPrimaryPointerUntilRelease(); continue; }
            }
        }
        if (homeFoundingPrompt_)
        {
            homeFoundingInputBlockedThisFrame_ = true;
            const bool key = event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat;
            const bool click = event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button == SDL_BUTTON_LEFT;
            const bool confirm = (key && event.key.scancode == SDL_SCANCODE_RETURN) ||
                (click && contains(SDL_FRect{370,405,240,42}, MousePosition{event.button.x,event.button.y}));
            const bool cancel = (key && event.key.scancode == SDL_SCANCODE_ESCAPE) ||
                (click && contains(SDL_FRect{660,405,240,42}, MousePosition{event.button.x,event.button.y}));
            if (confirm)
            {
                const auto submission=gameFlow_.requestBaseWorldUiCommand(
                    BaseUiEstablishHome{*homeFoundingPrompt_},nextProfileTransactionId("establish-home"));
                trackProfileUiResult<HomeFoundingReceipt>(submission,[this](const auto &receipt) {
                    uiMessage_=receipt.succeeded?"MAIN BASE ESTABLISHED - YOUR ITEMS ARE UNCHANGED":receipt.message;
                    if(receipt.succeeded)homeFoundingPrompt_.reset();
                });
            }
            else if (cancel) homeFoundingPrompt_.reset();
            input_.suppressPrimaryPointerUntilRelease();
            continue;
        }
        if (gameFlow_.state() != GameFlowState::MainMenu &&
            !pauseMenu_.isOpen() && !developerWeaponPanelOpen_ &&
            event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat &&
            event.key.scancode == SDL_SCANCODE_H &&
            !gameSession_.profile().homeFounding.hintsDismissed)
        {
            // A Raid-local display choice is never a save of the active Raid.
            if (gameFlow_.state() == GameFlowState::Raid)
                firstRaidHintsHiddenForRun_ = true;
            else if (!failedHomeHintsProfileId_.empty() &&
                     failedHomeHintsProfileId_==gameSession_.profile().profileId &&
                     failedProfileUiContinuation_ && gameSession_.profileUiCommitPending())
                static_cast<void>(retryPendingProfileUi());
            else {
                const auto profileId=gameSession_.profile().profileId;
                trackProfileUiSubmission(gameSession_.requestProfileUiCommand(ProfileUiHintsCommand{false},nextProfileTransactionId("dismiss-home-hints")),
                    [this,profileId](const ProfileUiCompletion &completion) {
                        if(!completion.succeeded) {
                            uiMessage_=completion.message;
                            if(completion.requestId && gameSession_.profile().profileId==profileId)
                                failedHomeHintsProfileId_=profileId;
                        } else {failedHomeHintsProfileId_.clear();uiMessage_.clear();}
                    });
            }
            continue;
        }
        if (gameFlow_.state() == GameFlowState::Base &&
            !pauseMenu_.isOpen() && !developerWeaponPanelOpen_ &&
            !tacticalMapOpen_ && !inventoryOverlayState_.isOpen() &&
            !gameFlow_.activeBaseFacility() &&
            event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat)
        {
            if (event.key.scancode == SDL_SCANCODE_E && gameFlow_.baseWorld().surveying() &&
                !gameFlow_.baseWorld().townRoom())
            {
                const auto &world = gameFlow_.baseWorld();
                const Vec2 center{world.playerPosition().x + world.playerSize().x*0.5F,
                    world.playerPosition().y + world.playerSize().y*0.5F};
                for (const auto &plot : homePlotDefinitions(world.layout().layoutVersion))
                {
                    const float dx = center.x - plot.corePosition.x, dy = center.y - plot.corePosition.y;
                    if (dx*dx + dy*dy <= 140.0F*140.0F)
                    {
                        homeFoundingPrompt_ = std::string{plot.id};
                        homeFoundingInputBlockedThisFrame_ = true;
                        break;
                    }
                }
                if (homeFoundingPrompt_) continue;
            }
        }

        if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat &&
            event.key.scancode == SDL_SCANCODE_F9 &&
            (gameFlow_.state() == GameFlowState::Base ||
             gameFlow_.state() == GameFlowState::Raid))
        {
            developerPerformanceOverlayOpen_ =
                !developerPerformanceOverlayOpen_;
            performanceOverlayLines_ = {};
            uiMessage_ = developerPerformanceOverlayOpen_
                ? "DEVELOPER PERFORMANCE OVERLAY OPEN"
                : "DEVELOPER PERFORMANCE OVERLAY CLOSED";
            continue;
        }

        if (gameSession_.developerRangeActive() && !pauseMenu_.isOpen())
        {
            if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat &&
                event.key.scancode == SDL_SCANCODE_F8)
            {
                if (developerRangePanelOpen_ || gameSession_.developerRangeAtConsole())
                {
                    developerRangePanelOpen_ = !developerRangePanelOpen_;
                    closeInventory();
                    developerWeaponPanelOpen_ = false;
                    tacticalMapOpen_ = false;
                }
                else uiMessage_ = "RETURN TO RANGE CONSOLE TO OPEN F8";
                developerWeaponPanelBlocksGameplayThisFrame_ = true;
                input_.suppressPrimaryPointerUntilRelease();
                continue;
            }
            if (developerRangePanelOpen_)
            {
                developerWeaponPanelBlocksGameplayThisFrame_ = true;
                input_.suppressPrimaryPointerUntilRelease();
                if (event.type == SDL_EVENT_KEY_DOWN && event.key.scancode == SDL_SCANCODE_ESCAPE)
                    developerRangePanelOpen_ = false;
                else if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button == SDL_BUTTON_LEFT)
                    handleDeveloperRangeClick({event.button.x, event.button.y});
                continue;
            }
        }
        const bool developerPanelAvailable =
            gameFlow_.state() == GameFlowState::Base ||
            (gameFlow_.state() == GameFlowState::Raid &&
             gameSession_.alphaRaidActive());
        if (developerPanelAvailable && !pauseMenu_.isOpen())
        {
            if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat &&
                event.key.scancode == SDL_SCANCODE_F10)
            {
                developerWeaponPanelOpen_ = !developerWeaponPanelOpen_;
                developerWeaponPanelBlocksGameplayThisFrame_ = true;
                input_.suppressPrimaryPointerUntilRelease();
                if (developerWeaponPanelOpen_)
                {
                    closeInventory();
                    baseConstructionPanelOpen_ = false; resetBaseFinalDetailsUi();
                    basePlacementState_.reset();
                    baseFixedFacilityPlacementState_.reset();
                    deactivateBaseBuildCamera();
                    medicalWheelOpen_ = false;
                    medicalWheelOptions_.clear();
                    tacticalMapOpen_ = false;
                    clearProfileItemContext();
                    uiMessage_ = "DEVELOPER RUNTIME PANEL OPEN";
                }
                else
                {
                    uiMessage_ = "DEVELOPER RUNTIME PANEL CLOSED";
                }
                continue;
            }

            if (developerWeaponPanelOpen_)
            {
                if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
                    event.button.button == SDL_BUTTON_LEFT)
                {
                    input_.suppressPrimaryPointerUntilRelease();
                    handleDeveloperPanelClick(
                        MousePosition{event.button.x, event.button.y});
                    developerWeaponPanelBlocksGameplayThisFrame_ = true;
                    continue;
                }
                if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat)
                {
                    constexpr std::size_t parameterCount{
                        static_cast<std::size_t>(
                            DeveloperWeaponParameter::Count)};
                    switch (event.key.scancode)
                    {
                    case SDL_SCANCODE_UP:
                        developerWeaponParameterIndex_ =
                            (developerWeaponParameterIndex_ +
                             parameterCount - 1U) %
                            parameterCount;
                        break;
                    case SDL_SCANCODE_DOWN:
                        developerWeaponParameterIndex_ =
                            (developerWeaponParameterIndex_ + 1U) %
                            parameterCount;
                        break;
                    case SDL_SCANCODE_LEFT:
                    case SDL_SCANCODE_RIGHT:
                    {
                        const int direction =
                            event.key.scancode == SDL_SCANCODE_RIGHT ? 1 : -1;
                        if (gameSession_.adjustDeveloperWeaponTuning(
                                static_cast<DeveloperWeaponParameter>(
                                    developerWeaponParameterIndex_),
                                direction,
                                input_.isShiftPressed()))
                        {
                            uiMessage_ = "RUNTIME WEAPON TUNING UPDATED";
                        }
                        break;
                    }
                    case SDL_SCANCODE_R:
                        uiMessage_ = gameSession_.resetDeveloperWeaponTuning()
                            ? "RUNTIME WEAPON TUNING RESET"
                            : "WEAPON ALREADY USES CONTENT DEFAULTS";
                        break;
                    case SDL_SCANCODE_ESCAPE:
                        developerWeaponPanelOpen_ = false;
                        uiMessage_ = "DEVELOPER RUNTIME PANEL CLOSED";
                        break;
                    default:
                        break;
                    }
                }
                developerWeaponPanelBlocksGameplayThisFrame_ = true;
                continue;
            }
        }

        if (raidSaveProtectionVisible() && !pauseMenu_.isOpen() &&
            event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button == SDL_BUTTON_LEFT)
        {
            if(handleRaidSaveProtectionClick({event.button.x,event.button.y}))continue;
        }
        if (gameFlow_.state() == GameFlowState::Base &&
            (gameSession_.baseDefenseSaveBlocked() || gameSession_.baseDailySaveBlocked() || baseDefenseResultVisible_) &&
            !pauseMenu_.isOpen() && event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
            event.button.button == SDL_BUTTON_LEFT)
        {
            input_.suppressPrimaryPointerUntilRelease();
            pendingBaseClicks_.push_back(BasePointerClick{
                MousePosition{event.button.x,event.button.y}, false, false});
            continue;
        }
        if ((gameFlow_.state() == GameFlowState::Base ||
             gameFlow_.state() == GameFlowState::Raid) &&
            pauseMenu_.isOpen())
        {
            if (pauseMenu_.settingsOpen() &&
                event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat &&
                event.key.scancode == SDL_SCANCODE_L)
            {
                pendingPauseMenuCommand_ = PauseMenuCommand::ToggleLanguage;
                continue;
            }
            if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
                event.button.button == SDL_BUTTON_LEFT)
            {
                input_.suppressPrimaryPointerUntilRelease();
                pendingPauseMenuCommand_ = pauseMenuCommandAt(
                    event.button.x, event.button.y);
            }
            continue;
        }

        if (developerWeaponPanelBlocksGameplayThisFrame_)
            continue;
        if (routeRaidChalkEvent(event))
            continue;
        syncBaseSiegeWarningUi();
        if (routeBaseSiegeWarningEvent(event))
            continue;

        if (gameFlow_.state() == GameFlowState::Base &&
            gameSession_.playerGameplayContext().coreBuildAvailable &&
            !gameFlow_.baseWorld().townRoom() && !pauseMenu_.isOpen() &&
            event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat &&
            event.key.scancode == SDL_SCANCODE_B)
        {
            if (gameSession_.baseDefenseActive())
            {
                uiMessage_ = "BASE LAYOUT LOCKED DURING DEFENSE";
                continue;
            }
            if (!gameSession_.profile().homeFounding.established)
            {
                uiMessage_ = "Establish your main base before building";
                continue;
            }
            if (basePlacementState_.has_value())
                basePlacementState_.reset();
            if (baseFixedFacilityPlacementState_.has_value())
                baseFixedFacilityPlacementState_.reset();
            if (baseConstructionPanelOpen_)
            {
                baseConstructionPanelOpen_ = false; resetBaseFinalDetailsUi();
                deactivateBaseBuildCamera();
                selectedBasePlacedAssetId_.reset();
                selectedBaseFixedFacility_.reset();
                baseFacilityContextMenu_.reset();
                uiMessage_ = "BASE BUILD PANEL CLOSED";
            }
            else if (!gameFlow_.baseWorld().canAccessStash())
            {
                uiMessage_ =
                    "BASE BUILD PANEL REQUIRES BASE PARCEL ACCESS";
                gameAudio_.play(SoundEventId::UiDeny);
            }
            else
            {
                closeInventory();
                gameFlow_.closeBaseFacility();
                tacticalMapOpen_ = false;
                medicalWheelOpen_ = false;
                baseConstructionPanelOpen_ = true; resetBaseFinalDetailsUi();
                fortificationBuildUi_ = {};
                fortificationBuildUi_.category = gameSession_.profile().baseSiege.warningActive;
                baseConstructionCatalogPage_ = 0U;
                selectedBasePlacedAssetId_.reset();
                selectedBaseFixedFacility_.reset();
                baseFacilityContextMenu_.reset();
                activateBaseBuildCamera();
                uiMessage_ = "BASE BUILD PANEL OPEN";
            }
            input_.suppressPrimaryPointerUntilRelease();
            continue;
        }

        if (gameFlow_.state() == GameFlowState::Base &&
            !pauseMenu_.isOpen() &&
            event.type == SDL_EVENT_MOUSE_WHEEL &&
            (baseConstructionPanelOpen_ || basePlacementState_.has_value() ||
             baseFixedFacilityPlacementState_.has_value()))
        {
            if (event.wheel.y != 0.0F)
            {
                adjustBaseConstructionZoom(event.wheel.y > 0.0F ? 1 : -1);
            }
            continue;
        }

        if (gameFlow_.state() == GameFlowState::MainMenu)
        {
            if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
                event.button.button == SDL_BUTTON_LEFT)
            {
                input_.suppressPrimaryPointerUntilRelease();
                pendingMainMenuCommand_ = mainMenuCommandAt(
                    event.button.x,
                    event.button.y);
            }
            else if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat)
            {
                if (settingsOpen_ && event.key.scancode == SDL_SCANCODE_L)
                {
                    pendingMainMenuCommand_ = MainMenuCommand::ToggleLanguage;
                    continue;
                }
                switch (event.key.scancode)
                {
                case SDL_SCANCODE_C:
                    pendingMainMenuCommand_ = MainMenuCommand::Continue;
                    break;
                case SDL_SCANCODE_N:
                    pendingMainMenuCommand_ = MainMenuCommand::NewGame;
                    break;
                case SDL_SCANCODE_S:
                    pendingMainMenuCommand_ = MainMenuCommand::Settings;
                    break;
                case SDL_SCANCODE_Q:
                    pendingMainMenuCommand_ = MainMenuCommand::Exit;
                    break;
                default:
                    break;
                }
            }
        }

        else if (gameFlow_.state() == GameFlowState::Base)
        {
            if (baseConstructionPanelOpen_)
            {
                if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
                    event.button.button == SDL_BUTTON_LEFT)
                {
                    input_.suppressPrimaryPointerUntilRelease();
                    pendingBaseClicks_.push_back(BasePointerClick{
                        MousePosition{event.button.x, event.button.y},
                        input_.isControlPressed(),
                        input_.isShiftPressed()});
                }
                else if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
                         event.button.button == SDL_BUTTON_RIGHT)
                {
                    const MousePosition position{
                        event.button.x, event.button.y};
                    if (fortificationBuildUi_.category && contains(baseBuildBarBounds(), position))
                        pendingBaseRightClicks_.push_back(position);
                    else if (!contains(baseBuildBarBounds(), position) &&
                        (fortificationBuildUi_.category ||
                        (!contains(baseFacilityInspectorBounds(), position) &&
                        !contains(baseOperationsOverviewBounds(), position))))
                        baseBuildCamera_.beginPointer(
                            {position.x, position.y});
                }
                else if (event.type == SDL_EVENT_MOUSE_BUTTON_UP &&
                         event.button.button == SDL_BUTTON_RIGHT)
                {
                    const BaseBuildPointerRelease release =
                        baseBuildCamera_.endPointer();
                    if (release == BaseBuildPointerRelease::Click)
                    {
                        pendingBaseRightClicks_.push_back(
                            MousePosition{
                                event.button.x, event.button.y});
                    }
                }
            }
            else if (basePlacementState_.has_value() ||
                     baseFixedFacilityPlacementState_.has_value())
            {
                if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
                    event.button.button == SDL_BUTTON_LEFT)
                {
                    input_.suppressPrimaryPointerUntilRelease();
                    pendingBaseClicks_.push_back(BasePointerClick{
                        MousePosition{event.button.x, event.button.y},
                        input_.isControlPressed(),
                        input_.isShiftPressed()});
                }
                else if (basePlacementState_.has_value() &&
                         event.type == SDL_EVENT_KEY_DOWN &&
                         event.key.scancode == SDL_SCANCODE_R &&
                         !event.key.repeat)
                {
                    pendingBaseRotate_ = true;
                }
                else if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
                         event.button.button == SDL_BUTTON_RIGHT)
                {
                    baseBuildCamera_.beginPointer(
                        {event.button.x, event.button.y});
                }
                else if (event.type == SDL_EVENT_MOUSE_BUTTON_UP &&
                         event.button.button == SDL_BUTTON_RIGHT)
                {
                    static_cast<void>(baseBuildCamera_.endPointer());
                }
            }
            else if (inventoryOverlayState_.isOpen())
            {
                if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
                    event.button.button == SDL_BUTTON_RIGHT &&
                    !input_.isControlPressed())
                {
                    pendingProfileRightClicks_.push_back(
                        MousePosition{event.button.x, event.button.y});
                }
                else if (const auto uiEvent = toInventoryUiEvent(
                             event,
                             input_.isControlPressed(),
                             input_.isShiftPressed(), windowUiViewport()))
                {
                    pendingInventoryUiEvents_.push_back(*uiEvent);
                }
            }
            else if (gameFlow_.activeBaseFacility() == BaseFacilityKind::RaidGate && regionalOperationsOpen_)
            {
                if ((event.type == SDL_EVENT_MOUSE_BUTTON_DOWN || event.type == SDL_EVENT_MOUSE_BUTTON_UP) && event.button.button == SDL_BUTTON_LEFT) {
                    input_.suppressPrimaryPointerUntilRelease();
                    pendingRegionalEvents_.push_back({event.type == SDL_EVENT_MOUSE_BUTTON_DOWN ? UiRegionalOperationsEventKind::Down : UiRegionalOperationsEventKind::Up, {event.button.x, event.button.y}});
                } else if (event.type == SDL_EVENT_MOUSE_MOTION)
                    pendingRegionalEvents_.push_back({UiRegionalOperationsEventKind::Move, {event.motion.x, event.motion.y}});
                else if (event.type == SDL_EVENT_MOUSE_WHEEL) {
                    const float direction = event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1.0F : 1.0F;
                    const int delta = event.wheel.y * direction > 0 ? -1 : event.wheel.y * direction < 0 ? 1 : 0;
                    pendingRegionalEvents_.push_back({UiRegionalOperationsEventKind::Wheel, windowUiViewport().toLogical({event.wheel.mouse_x, event.wheel.mouse_y}), delta});
                }
            }
            else if (gameFlow_.activeBaseFacility() == BaseFacilityKind::RaidGate &&
                     lostRaidRecordsOpen_ && !regionalOperationsOpen_)
            {
                if ((event.type == SDL_EVENT_MOUSE_BUTTON_DOWN || event.type == SDL_EVENT_MOUSE_BUTTON_UP) && event.button.button == SDL_BUTTON_LEFT) {
                    input_.suppressPrimaryPointerUntilRelease();
                    pendingLostRecoveryEvents_.push_back({event.type == SDL_EVENT_MOUSE_BUTTON_DOWN ? UiLostRecoveryEventKind::Down : UiLostRecoveryEventKind::Up, {event.button.x, event.button.y}});
                } else if (event.type == SDL_EVENT_MOUSE_MOTION)
                    pendingLostRecoveryEvents_.push_back({UiLostRecoveryEventKind::Move, {event.motion.x, event.motion.y}});
                else if (event.type == SDL_EVENT_MOUSE_WHEEL) {
                    const float direction = event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1.0F : 1.0F;
                    const int delta = event.wheel.y * direction > 0 ? -1 : event.wheel.y * direction < 0 ? 1 : 0;
                    pendingLostRecoveryEvents_.push_back({UiLostRecoveryEventKind::Wheel, windowUiViewport().toLogical({event.wheel.mouse_x, event.wheel.mouse_y}), delta});
                }
            }
            else if (gameFlow_.activeBaseFacility() == BaseFacilityKind::RaidGate &&
                     !regionalOperationsOpen_ && !lostRaidRecordsOpen_)
            {
                if ((event.type == SDL_EVENT_MOUSE_BUTTON_DOWN || event.type == SDL_EVENT_MOUSE_BUTTON_UP) && event.button.button == SDL_BUTTON_LEFT) {
                    input_.suppressPrimaryPointerUntilRelease();
                    pendingDeploymentEvents_.push_back({event.type == SDL_EVENT_MOUSE_BUTTON_DOWN ? UiDeploymentEventKind::Down : UiDeploymentEventKind::Up, {event.button.x, event.button.y}});
                } else if (event.type == SDL_EVENT_MOUSE_MOTION)
                    pendingDeploymentEvents_.push_back({UiDeploymentEventKind::Move, {event.motion.x, event.motion.y}});
                else if (event.type == SDL_EVENT_MOUSE_WHEEL) {
                    const float direction = event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1.0F : 1.0F;
                    const int delta = event.wheel.y * direction > 0 ? -1 : event.wheel.y * direction < 0 ? 1 : 0;
                    pendingDeploymentEvents_.push_back({UiDeploymentEventKind::Wheel, windowUiViewport().toLogical({event.wheel.mouse_x, event.wheel.mouse_y}), delta});
                }
            }
            else if (gameFlow_.activeBaseFacility() == BaseFacilityKind::Allocation)
            {
                if ((event.type == SDL_EVENT_MOUSE_BUTTON_DOWN || event.type == SDL_EVENT_MOUSE_BUTTON_UP) && event.button.button == SDL_BUTTON_LEFT) {
                    input_.suppressPrimaryPointerUntilRelease();
                    pendingAllocationEvents_.push_back({event.type == SDL_EVENT_MOUSE_BUTTON_DOWN ? UiAllocationEventKind::Down : UiAllocationEventKind::Up, {event.button.x, event.button.y}});
                } else if (event.type == SDL_EVENT_MOUSE_MOTION)
                    pendingAllocationEvents_.push_back({UiAllocationEventKind::Move, {event.motion.x, event.motion.y}});
                else if (event.type == SDL_EVENT_MOUSE_WHEEL) {
                    const float direction = event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1.0F : 1.0F;
                    const int delta = event.wheel.y * direction > 0 ? -1 : event.wheel.y * direction < 0 ? 1 : 0;
                    pendingAllocationEvents_.push_back({UiAllocationEventKind::Wheel, windowUiViewport().toLogical({event.wheel.mouse_x, event.wheel.mouse_y}), delta});
                }
            }
            else if (gameFlow_.activeBaseFacility() == BaseFacilityKind::Dormitory)
            {
                if (const auto shortcut = uiDormitoryShortcut(event)) {
                    pendingDormitoryEvents_.push_back(*shortcut);
                } else if ((event.type == SDL_EVENT_MOUSE_BUTTON_DOWN || event.type == SDL_EVENT_MOUSE_BUTTON_UP) && event.button.button == SDL_BUTTON_LEFT) {
                    input_.suppressPrimaryPointerUntilRelease();
                    pendingDormitoryEvents_.push_back({event.type == SDL_EVENT_MOUSE_BUTTON_DOWN ? UiDormitoryEventKind::Down : UiDormitoryEventKind::Up, {event.button.x, event.button.y}});
                } else if (event.type == SDL_EVENT_MOUSE_MOTION)
                    pendingDormitoryEvents_.push_back({UiDormitoryEventKind::Move, {event.motion.x, event.motion.y}});
                else if (event.type == SDL_EVENT_MOUSE_WHEEL) {
                    const float direction = event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1.0F : 1.0F;
                    const int delta = event.wheel.y * direction > 0 ? -1 : event.wheel.y * direction < 0 ? 1 : 0;
                    pendingDormitoryEvents_.push_back({UiDormitoryEventKind::Wheel, windowUiViewport().toLogical({event.wheel.mouse_x, event.wheel.mouse_y}), delta});
                }
            }
            else if (gameFlow_.activeBaseFacility() == BaseFacilityKind::Workshop)
            {
                if (const auto shortcut = uiWorkshopExpediteShortcut(event,workshopUi_)) {
                    pendingWorkshopEvents_.push_back(*shortcut);
                } else if ((event.type == SDL_EVENT_MOUSE_BUTTON_DOWN || event.type == SDL_EVENT_MOUSE_BUTTON_UP) && event.button.button == SDL_BUTTON_LEFT) {
                    input_.suppressPrimaryPointerUntilRelease();
                    pendingWorkshopEvents_.push_back({event.type == SDL_EVENT_MOUSE_BUTTON_DOWN ? UiWorkshopEventKind::Down : UiWorkshopEventKind::Up, {event.button.x, event.button.y}});
                } else if (event.type == SDL_EVENT_MOUSE_MOTION)
                    pendingWorkshopEvents_.push_back({UiWorkshopEventKind::Move, {event.motion.x, event.motion.y}});
                else if (event.type == SDL_EVENT_MOUSE_WHEEL) {
                    const float direction = event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1.0F : 1.0F;
                    const int delta = event.wheel.y * direction > 0 ? -1 : event.wheel.y * direction < 0 ? 1 : 0;
                    pendingWorkshopEvents_.push_back({UiWorkshopEventKind::Wheel, windowUiViewport().toLogical({event.wheel.mouse_x, event.wheel.mouse_y}), delta});
                }
            }
            else if (gameFlow_.activeBaseFacility() == BaseFacilityKind::Generator)
            {
                if ((event.type == SDL_EVENT_MOUSE_BUTTON_DOWN || event.type == SDL_EVENT_MOUSE_BUTTON_UP) &&
                    event.button.button == SDL_BUTTON_LEFT) {
                    input_.suppressPrimaryPointerUntilRelease();
                    const auto kind = event.type == SDL_EVENT_MOUSE_BUTTON_DOWN ? UiWorkshopEventKind::Down : UiWorkshopEventKind::Up;
                    pendingGeneratorEvents_.push_back({kind, {event.button.x, event.button.y}});
                } else if (event.type == SDL_EVENT_MOUSE_MOTION) {
                    pendingGeneratorEvents_.push_back({UiWorkshopEventKind::Move, {event.motion.x, event.motion.y}});
                }
            }
            else if (gameFlow_.activeBaseFacility() == BaseFacilityKind::Medical)
            {
                if ((event.type == SDL_EVENT_MOUSE_BUTTON_DOWN || event.type == SDL_EVENT_MOUSE_BUTTON_UP) && event.button.button == SDL_BUTTON_LEFT) {
                    input_.suppressPrimaryPointerUntilRelease();
                    pendingMedicalEvents_.push_back({event.type == SDL_EVENT_MOUSE_BUTTON_DOWN ? UiBaseMedicalEventKind::Down : UiBaseMedicalEventKind::Up, {event.button.x, event.button.y}});
                } else if (event.type == SDL_EVENT_MOUSE_MOTION)
                    pendingMedicalEvents_.push_back({UiBaseMedicalEventKind::Move, {event.motion.x, event.motion.y}});
                else if (event.type == SDL_EVENT_MOUSE_WHEEL) {
                    const float direction = event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1.0F : 1.0F;
                    const int delta = event.wheel.y * direction > 0 ? -1 : event.wheel.y * direction < 0 ? 1 : 0;
                    pendingMedicalEvents_.push_back({UiBaseMedicalEventKind::Wheel, windowUiViewport().toLogical({event.wheel.mouse_x, event.wheel.mouse_y}), delta});
                }
            }
            else if (gameFlow_.activeBaseFacility() == BaseFacilityKind::Supply)
            {
                if ((event.type == SDL_EVENT_MOUSE_BUTTON_DOWN || event.type == SDL_EVENT_MOUSE_BUTTON_UP) && event.button.button == SDL_BUTTON_LEFT)
                {
                    input_.suppressPrimaryPointerUntilRelease();
                    pendingSupplyEvents_.push_back({event.type == SDL_EVENT_MOUSE_BUTTON_DOWN ? UiBaseSupplyEventKind::Down : UiBaseSupplyEventKind::Up, {event.button.x,event.button.y}});
                }
                else if (event.type == SDL_EVENT_MOUSE_MOTION)
                    pendingSupplyEvents_.push_back({UiBaseSupplyEventKind::Move, {event.motion.x,event.motion.y}});
                else if (event.type == SDL_EVENT_MOUSE_WHEEL)
                {
                    const float direction=event.wheel.direction==SDL_MOUSEWHEEL_FLIPPED?-1.0F:1.0F;
                    const int delta=event.wheel.y*direction>0?-1:event.wheel.y*direction<0?1:0;
                    pendingSupplyEvents_.push_back({UiBaseSupplyEventKind::Wheel, windowUiViewport().toLogical({event.wheel.mouse_x,event.wheel.mouse_y}),delta});
                }
            }
            else if (gameFlow_.activeBaseFacility().has_value() &&
                event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
                event.button.button == SDL_BUTTON_LEFT)
            {
                input_.suppressPrimaryPointerUntilRelease();
                pendingBaseClicks_.push_back(BasePointerClick{
                    MousePosition{event.button.x, event.button.y},
                    input_.isControlPressed(),
                    input_.isShiftPressed()});
            }
            else if (gameFlow_.activeBaseFacility().has_value() &&
                     event.type == SDL_EVENT_KEY_DOWN &&
                     event.key.scancode == SDL_SCANCODE_R &&
                     !event.key.repeat)
            {
                pendingBaseRotate_ = true;
            }
        }

        else if (gameFlow_.state() == GameFlowState::RaidResult)
        {
            if (gameSession_.world().isAlphaRaidWorld())
            {
                if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat &&
                    (event.key.scancode == SDL_SCANCODE_RETURN ||
                     event.key.scancode == SDL_SCANCODE_KP_ENTER) &&
                    input_.wasActionJustPressed(GameAction::ScreenConfirm))
                    raidResultConfirmRequested_ = true;
                if ((event.type == SDL_EVENT_MOUSE_BUTTON_DOWN ||
                     event.type == SDL_EVENT_MOUSE_BUTTON_UP) &&
                    event.button.button == SDL_BUTTON_LEFT)
                {
                    input_.suppressPrimaryPointerUntilRelease();
                    pendingRaidResultEvents_.push_back({
                        event.type == SDL_EVENT_MOUSE_BUTTON_DOWN
                            ? UiRaidResultEventKind::Down : UiRaidResultEventKind::Up,
                        {event.button.x, event.button.y}});
                }
                else if (event.type == SDL_EVENT_MOUSE_MOTION)
                    pendingRaidResultEvents_.push_back({UiRaidResultEventKind::Move,
                        {event.motion.x, event.motion.y}});
                else if (event.type == SDL_EVENT_MOUSE_WHEEL)
                {
                    const float direction = event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1.0F : 1.0F;
                    const int delta = event.wheel.y * direction > 0 ? -1 : event.wheel.y * direction < 0 ? 1 : 0;
                    pendingRaidResultEvents_.push_back({UiRaidResultEventKind::Wheel,
                        windowUiViewport().toLogical({event.wheel.mouse_x, event.wheel.mouse_y}), delta});
                }
                continue;
            }
            if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
                event.button.button == SDL_BUTTON_LEFT)
            {
                input_.suppressPrimaryPointerUntilRelease();
                if (screenPrimaryButtonContains(event.button.x, event.button.y))
                {
                    pendingScreenConfirm_ = true;
                }
            }
        }

        else if (inventoryOverlayState_.isOpen())
        {
            if (gameSession_.world().isAlphaRaidWorld())
            {
                if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
                    event.button.button == SDL_BUTTON_RIGHT &&
                    !input_.isControlPressed())
                {
                    pendingProfileRightClicks_.push_back(
                        MousePosition{event.button.x, event.button.y});
                }
                else if (const auto uiEvent = toInventoryUiEvent(
                             event,
                             input_.isControlPressed(),
                             input_.isShiftPressed(), windowUiViewport()))
                {
                    pendingInventoryUiEvents_.push_back(*uiEvent);
                }
                continue;
            }
            if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
                event.button.button == SDL_BUTTON_LEFT)
            {
                input_.suppressPrimaryPointerUntilRelease();
            }

            const std::optional<InventoryUiEvent> uiEvent =
                toInventoryUiEvent(
                    event,
                    input_.isControlPressed(),
                    input_.isShiftPressed(), windowUiViewport());

            if (uiEvent.has_value())
            {
                pendingInventoryUiEvents_.push_back(
                    *uiEvent);
            }
        }
    }
}

void App::handleDeveloperPanelClick(MousePosition position)
{
    constexpr std::size_t parameterCount{
        static_cast<std::size_t>(DeveloperWeaponParameter::Count)};
    const std::optional<DeveloperPanelAction> action =
        developerPanelActionAt(
            DeveloperPanelPoint{position.x, position.y},
            parameterCount);
    if (!action.has_value())
    {
        return;
    }

    switch (action->kind)
    {
    case DeveloperPanelActionKind::EnterTestRange:
        if(gameSession_.developerRangeActive()) {
            static_cast<void>(gameFlow_.leaveDeveloperRange());developerRangePanelOpen_=false;developerWeaponPanelOpen_=false;
        } else trackProfileUiSubmission(gameFlow_.requestWorldDurabilityBarrier(),[this](const ProfileUiCompletion &completion) {
            if(!completion.succeeded){uiMessage_=completion.message;return;}
            if(!gameFlow_.completeEnterDeveloperRange(completion.requestId)){uiMessage_="RANGE REQUIRES AN IDLE BASE";return;}
            closeInventory();tacticalMapOpen_=false;medicalWheelOpen_=false;developerWeaponPanelOpen_=false;
            developerRangePanelOpen_=true;developerRangeSelection_={};
            savedRangeDeveloperSettings_=std::array{developerInfiniteAmmoEnabled_,developerMapFogEnabled_,developerCrisisRevealEnabled_};
            developerInfiniteAmmoEnabled_=false;uiMessage_="RANGE: SELECT EQUIPMENT, THEN GRANT KIT";
        });
        break;
    case DeveloperPanelActionKind::ToggleMapFog:
        developerMapFogEnabled_ = !developerMapFogEnabled_;
        uiMessage_ = developerMapFogEnabled_
            ? "MAP FOG OF WAR ENABLED"
            : "MAP FOG OF WAR DISABLED - FULL STATIC MAP";
        break;
    case DeveloperPanelActionKind::ToggleInfiniteAmmo:
        developerInfiniteAmmoEnabled_ = !developerInfiniteAmmoEnabled_;
        uiMessage_ = developerInfiniteAmmoEnabled_
            ? "DEVELOPER INFINITE AMMO ENABLED"
            : "DEVELOPER INFINITE AMMO DISABLED";
        break;
    case DeveloperPanelActionKind::ToggleCrisisReveal:
        if (!gameSession_.raidHighRiskCrisisProjection().has_value())
        {
            uiMessage_ = "NO FROZEN CRISIS ON THIS MAP";
            break;
        }
        developerCrisisRevealEnabled_ = !developerCrisisRevealEnabled_;
        uiMessage_ = developerCrisisRevealEnabled_
            ? "DEVELOPER CRISIS HUD REVEAL ENABLED"
            : "DEVELOPER CRISIS HUD REVEAL DISABLED";
        break;
    case DeveloperPanelActionKind::TriggerHighRisk:
        uiMessage_ = gameSession_.triggerDeveloperHighRisk()
            ? "DEVELOPER HIGH RISK ACTIVATED"
            : "HIGH RISK ALREADY ACTIVE OR UNAVAILABLE";
        break;
    case DeveloperPanelActionKind::GrantPublishedCatalog:
    {
        const WarehouseCatalogGrantReceipt receipt =
            gameSession_.grantDeveloperWarehouseCatalog();
        uiMessage_ = !receipt.succeeded
            ? receipt.message
            : receipt.alreadyGranted
                ? "DEVELOPER CATALOG ALREADY GRANTED"
                : fmt::format(
                      "DEVELOPER CATALOG GRANTED | {} DEFINITION(S) ADDED",
                      receipt.addedDefinitionCount);
        gameAudio_.play(receipt.succeeded
            ? SoundEventId::UiConfirm
            : SoundEventId::UiDeny);
        break;
    }
    case DeveloperPanelActionKind::TriggerBaseSiegeWarning:
        uiMessage_ = gameFlow_.state() == GameFlowState::Base &&
                gameSession_.triggerDeveloperBaseSiegeWarning()
            ? "BASE SIEGE WARNING READY | CLOSE F10 TO CHOOSE"
            : "BASE SIEGE DEBUG REQUIRES AN IDLE ESTABLISHED BASE";
        break;
    case DeveloperPanelActionKind::ResetWeaponTuning:
        uiMessage_ = gameSession_.resetDeveloperWeaponTuning()
            ? "RUNTIME WEAPON TUNING RESET"
            : "WEAPON ALREADY USES CONTENT DEFAULTS";
        break;
    case DeveloperPanelActionKind::SelectWeaponParameter:
        developerWeaponParameterIndex_ = action->parameterIndex;
        break;
    case DeveloperPanelActionKind::DecreaseWeaponParameter:
    case DeveloperPanelActionKind::IncreaseWeaponParameter:
        developerWeaponParameterIndex_ = action->parameterIndex;
        if (gameSession_.adjustDeveloperWeaponTuning(
                static_cast<DeveloperWeaponParameter>(
                    action->parameterIndex),
                action->kind ==
                        DeveloperPanelActionKind::IncreaseWeaponParameter
                    ? 1
                    : -1,
                false))
        {
            uiMessage_ = "RUNTIME WEAPON TUNING UPDATED";
        }
        break;
    }
}

void App::update(float deltaTime)
{
    poseSampled_ = false;
    updateGame(deltaTime);
    if (!poseSampled_)
    {
        GameplayInput paused;
        paused.inventoryOpen = true;
        samplePlayerWeaponPose(paused, 0.0F);
    }
}

void App::samplePlayerWeaponPose(const GameplayInput &input, float deltaTime)
{
    poseSampled_ = true;
    const auto scene = gameFlow_.state();
    if (poseScene_ != scene)
    {
        playerWeaponPose_ = {};
        playerWeaponDraw_ = {};
        poseScene_ = scene;
        muzzleVfx_.clear();
        decorativeSmoke_.clear();
        explosionSmoke_.clear();
        hybridGroundFire_.clear();
        fieldPixelEffects_.clear();
        clearRaidSmokePresentation();
        currentMuzzle_.reset();
        muzzleSpace_.clear();
        raidBloodVfx_.clear();
    }
    if (scene == GameFlowState::Raid && deltaTime > 0.F) {
        const auto &world = gameSession_.world();
        if (world.isAlphaRaidWorld() && world.raidSession().isActive()) {
            raidBloodVfx_.enterSpace(world.activeRaidSpaceId().value());
            raidBloodVfx_.advance(deltaTime);
            const auto &pending=gameSession_.profile().pendingRaid;
            const auto seed=pending ? pending->seed :
                (gameSession_.developerLightingPreset()==DeveloperLightingPreset::FourEffects ? 11U : 0U);
            for (const auto &hit : world.hitResultsLastUpdate())
                raidBloodVfx_.accept(hit,world.raidSpaceWorldSize(),world.weaponLightWalls(),seed);
        }
    }
    if (scene == GameFlowState::Raid) advanceRaidSmokePresentation(deltaTime);
    if (playerWeaponLayer_.valid() && (scene == GameFlowState::Base || scene == GameFlowState::Raid))
    {
        playerWeaponPose_.update(gameSession_.authoredWeaponPoseInput(input), deltaTime);
        playerWeaponDraw_ = playerWeaponLayer_.compose(playerWeaponPose_.frame());
        samplePlayerMuzzle(deltaTime);
        if (scene==GameFlowState::Raid) sampleFieldFootfall(input,deltaTime);
    }
}

void App::updateGame(float deltaTime)
{
    if (gameFlow_.state() != GameFlowState::Raid || pauseMenu_.isOpen() ||
        !windowHasInputFocus_ || developerWeaponPanelOpen_ || developerRangePanelOpen_ ||
        raidSaveProtectionVisible())
        closeFieldIntelligenceTrade();
    if (fireSupportOrdersOpen_ &&
        (gameFlow_.state() != GameFlowState::Raid || pauseMenu_.isOpen() ||
         !windowHasInputFocus_ || developerWeaponPanelOpen_ || developerRangePanelOpen_ ||
         inventoryOverlayState_.isOpen() || tacticalMapOpen_ || raidSaveProtectionVisible()))
        closeFireSupportOrders();
    updateWeaponOpticPointerGate();
    uiClockSeconds_+=std::max(0.0F,deltaTime);
    deploymentConfirmConsumedThisFrame_ = false;
    updateInventoryUiPersistence(deltaTime);
    if(!failedHomeHintsProfileId_.empty() &&
       (failedHomeHintsProfileId_!=gameSession_.profile().profileId || !gameSession_.profileUiCommitPending())) {
        failedHomeHintsProfileId_.clear();failedProfileUiContinuation_={};
    }
    if(pendingInventoryBarrierAction_ || profileUiBusy()) {
        gameSession_.cancelPlayerControlIntent();
        gameSession_.cancelRaidFreightUnlock();
        gameSession_.cancelRaidFreightBreach();
        gameSession_.cancelRaidFuelExtraction();
        if (gameSession_.tacticalDeviceWheelOpen()) gameSession_.cancelWeaponLightInput();
        pendingBaseClicks_.clear();pendingBaseRightClicks_.clear();pendingInventoryUiEvents_.clear();
        if (deploymentUi_.confirmAfterInventorySave) pendingDeploymentEvents_.clear();
        return;
    }
    if((gameFlow_.state()!=GameFlowState::Raid && gameFlow_.state()!=GameFlowState::Base) || pauseMenu_.isOpen() ||
       developerWeaponPanelOpen_ || developerRangePanelOpen_ || !windowHasInputFocus_)cancelMagazineWheel();
    if (gameSession_.tacticalDeviceWheelOpen() &&
        (gameFlow_.state() != GameFlowState::Raid || pauseMenu_.isOpen() || !windowHasInputFocus_ ||
         developerWeaponPanelOpen_ || developerRangePanelOpen_ || raidSaveProtectionVisible()))
        gameSession_.cancelWeaponLightInput();
    if (raidSaveProtectionVisible())
    {
        gameSession_.cancelRaidFreightUnlock();
        gameSession_.cancelRaidFreightBreach();
        gameSession_.cancelRaidFuelExtraction();
    }
    if(pauseMenu_.isOpen() || !windowHasInputFocus_ || developerWeaponPanelOpen_ || developerRangePanelOpen_ ||
       developerWeaponPanelBlocksGameplayThisFrame_ || medicalWheelOpen_ || throwableWheelOpen_ || magazineWheelOpen_ || selectedThrowable_ ||
       inventoryOverlayState_.isOpen() || tacticalMapOpen_ || baseConstructionPanelOpen_ ||
       basePlacementState_ || baseFixedFacilityPlacementState_ || gameFlow_.activeBaseFacility() ||
       baseSiegeWarningVisible() || baseDefenseResultVisible_ || gameSession_.baseDailySaveBlocked() || gameSession_.baseDefenseSaveBlocked())
    {
        gameSession_.cancelPlayerControlIntent();
        gameSession_.cancelRaidFreightUnlock();
        gameSession_.cancelRaidFreightBreach();
        gameSession_.cancelRaidFuelExtraction();
    }
    updateBasePresentation(deltaTime);
    if (gameFlow_.state() == GameFlowState::RaidResult &&
        (pauseMenu_.isOpen() || developerWeaponPanelOpen_ ||
         developerWeaponPanelBlocksGameplayThisFrame_ ||
         inventoryOverlayState_.isOpen() || !windowHasInputFocus_))
    {
        raidResultUi_.press.reset();
        pendingRaidResultEvents_.clear();
        raidResultConfirmRequested_ = false;
    }
    if (gameFlow_.state() != GameFlowState::Base ||
        gameFlow_.activeBaseFacility() != BaseFacilityKind::RaidGate || !regionalOperationsOpen_) {
        if (gameFlow_.state() != GameFlowState::Base ||
            gameFlow_.activeBaseFacility() != BaseFacilityKind::RaidGate) regionalOperationsOpen_ = false;
        if (regionalProjectionRevision_ || regionalUi_.press || regionalUi_.confirmationKey || !pendingRegionalEvents_.empty())
            resetRegionalOperationsUi();
    }
    if (pauseMenu_.isOpen() || developerWeaponPanelOpen_ || developerWeaponPanelBlocksGameplayThisFrame_ ||
        inventoryOverlayState_.isOpen() || !windowHasInputFocus_ || baseSiegeWarningVisible() ||
        siegeWarningBlocksGameplayThisFrame_ || gameSession_.baseDefenseSaveBlocked() ||
        gameSession_.baseDailySaveBlocked() || baseDefenseResultVisible_) {
        regionalUi_.press.reset();
        if (regionalUi_.confirmationKey) deploymentWarningArmed_ = false;
        regionalUi_.confirmationKey.reset();
        pendingRegionalEvents_.clear();
    }
    if (gameFlow_.state() != GameFlowState::Base ||
        gameFlow_.activeBaseFacility() != BaseFacilityKind::RaidGate ||
        !lostRaidRecordsOpen_ || regionalOperationsOpen_) {
        if (lostRecoveryProjectionRevision_ || lostRecoveryUi_.press ||
            lostRecoveryUi_.confirmationKey || !pendingLostRecoveryEvents_.empty())
            resetLostRecoveryUi();
    }
    if (pauseMenu_.isOpen() || developerWeaponPanelOpen_ || developerWeaponPanelBlocksGameplayThisFrame_ ||
        inventoryOverlayState_.isOpen() || !windowHasInputFocus_ || baseSiegeWarningVisible() ||
        siegeWarningBlocksGameplayThisFrame_ || gameSession_.baseDefenseSaveBlocked() ||
        gameSession_.baseDailySaveBlocked() || baseDefenseResultVisible_) {
        lostRecoveryUi_.press.reset();
        lostRecoveryUi_.confirmationKey.reset();
        pendingLostRecoveryEvents_.clear();
    }
    if (gameFlow_.state() != GameFlowState::Base ||
        gameFlow_.activeBaseFacility() != BaseFacilityKind::RaidGate ||
        regionalOperationsOpen_ || lostRaidRecordsOpen_) {
        if (deploymentProjectionRevision_ || deploymentUi_.press ||
            deploymentUi_.confirmationKey || !pendingDeploymentEvents_.empty())
            resetBaseDeploymentUi();
    }
    if (pauseMenu_.isOpen() || developerWeaponPanelOpen_ || developerWeaponPanelBlocksGameplayThisFrame_ ||
        inventoryOverlayState_.isOpen() || !windowHasInputFocus_ || baseSiegeWarningVisible() ||
        gameSession_.baseDefenseSaveBlocked() || gameSession_.baseDailySaveBlocked() || baseDefenseResultVisible_) {
        deploymentUi_.press.reset(); pendingDeploymentEvents_.clear();
        if (deploymentUi_.confirmationKey) deploymentWarningArmed_ = false;
        deploymentUi_.confirmationKey.reset();
    }
    if (gameFlow_.state() != GameFlowState::Base || gameFlow_.activeBaseFacility() != BaseFacilityKind::Allocation) {
        if (allocationProjectionRevision_ || allocationUi_.press || !pendingAllocationEvents_.empty()) resetBaseAllocationUi();
    }
    if (pauseMenu_.isOpen() || developerWeaponPanelOpen_ || developerWeaponPanelBlocksGameplayThisFrame_ ||
        inventoryOverlayState_.isOpen() || !windowHasInputFocus_ || baseSiegeWarningVisible() ||
        gameSession_.baseDefenseSaveBlocked() || gameSession_.baseDailySaveBlocked() || baseDefenseResultVisible_) {
        allocationUi_.press.reset(); pendingAllocationEvents_.clear();
    }
    if (gameFlow_.state() != GameFlowState::Base || gameFlow_.activeBaseFacility() != BaseFacilityKind::Dormitory) {
        if (dormitoryProjectionRevision_ || dormitoryUi_.press || !pendingDormitoryEvents_.empty()) resetBaseDormitoryUi();
    }
    if (pauseMenu_.isOpen() || developerWeaponPanelOpen_ || inventoryOverlayState_.isOpen() || !windowHasInputFocus_) {
        dormitoryUi_.press.reset(); pendingDormitoryEvents_.clear();
    }
    if (gameFlow_.state() != GameFlowState::Base || gameFlow_.activeBaseFacility() != BaseFacilityKind::Workshop) {
        if (workshopProjectionRevision_ || workshopUi_.press || !pendingWorkshopEvents_.empty()) resetBaseWorkshopUi();
    }
    if (pauseMenu_.isOpen() || developerWeaponPanelOpen_ || inventoryOverlayState_.isOpen() || !windowHasInputFocus_) {
        workshopUi_.cancelInteraction(); pendingWorkshopEvents_.clear();
    }
    if (gameFlow_.state() != GameFlowState::Base || gameFlow_.activeBaseFacility() != BaseFacilityKind::Generator) {
        resetBaseGeneratorUi();
    } else if (pauseMenu_.isOpen() || developerWeaponPanelOpen_ || inventoryOverlayState_.isOpen() ||
        !windowHasInputFocus_ || baseSiegeWarningVisible() || baseDefenseResultVisible_ ||
        gameSession_.baseDefenseSaveBlocked() || gameSession_.baseDailySaveBlocked()) {
        generatorPress_.cancel();
        pendingGeneratorEvents_.clear();
    }

    if (gameFlow_.state() != GameFlowState::Base || gameFlow_.activeBaseFacility() != BaseFacilityKind::Medical) {
        if (medicalProjectionRevision_ || medicalUi_.press || !pendingMedicalEvents_.empty()) resetBaseMedicalUi();
    }
    if (pauseMenu_.isOpen() || developerWeaponPanelOpen_ || inventoryOverlayState_.isOpen() || !windowHasInputFocus_) {
        medicalUi_.press.reset(); pendingMedicalEvents_.clear(); workshopUi_.cancelInteraction(); pendingWorkshopEvents_.clear(); dormitoryUi_.press.reset(); pendingDormitoryEvents_.clear(); allocationUi_.press.reset(); pendingAllocationEvents_.clear();
    }
    if (pauseMenu_.isOpen() || developerWeaponPanelOpen_ || !windowHasInputFocus_ ||
        (!inventoryWeaponComponentsOpen_ && !weaponComponentsOpen_)) componentPress_.reset();
    if (gameFlow_.state() != GameFlowState::Base || gameFlow_.activeBaseFacility() != BaseFacilityKind::Supply)
    {
        if (supplyRowsRevision_ || supplyUi_.selection || supplyUi_.press || weaponComponentsOpen_) resetBaseSupplyUi();
    }
    if (pauseMenu_.isOpen() || developerWeaponPanelOpen_ || inventoryOverlayState_.isOpen() || !windowHasInputFocus_)
    {
        supplyUi_.press.reset(); pendingSupplyEvents_.clear();
    }
    if (profilePresentationProfileId_ != gameSession_.profile().profileId)
    {
        profilePresentation_ = {};
        profileHoverTab_ = -1;
        profileHoverSeconds_ = 0;
        profilePresentationProfileId_ = gameSession_.profile().profileId;
    }
    updateProfilePresentationHover(deltaTime);
    updateProfileItemContext(deltaTime);
    if(pendingUiWindowSize_) {const auto index=*pendingUiWindowSize_;pendingUiWindowSize_.reset();applyUiWindowSize(index);}

    // Revoke the external view before processing queued clicks or stale drags.
    if (openedRaidSceneContainerId_ && !gameSession_.raidSceneContainerAvailable(*openedRaidSceneContainerId_))
    {
        closeInventory();
        pendingInventoryUiEvents_.clear();
        pendingProfileRightClicks_.clear();
        uiMessage_ = gameSession_.world().inOutdoorRaidSpace() ? "SCENE CONTAINER OUT OF RANGE" : "STORAGE ACCESS LOST";
    }
    if (!gameSession_.developerRangeActive())
    {
        if (!(lightingConsoleEnabled_ && gameFlow_.state() == GameFlowState::MainMenu))
            developerRangePanelOpen_ = false;
        if (savedRangeDeveloperSettings_)
        {
            developerInfiniteAmmoEnabled_ = (*savedRangeDeveloperSettings_)[0];
            developerMapFogEnabled_ = (*savedRangeDeveloperSettings_)[1];
            developerCrisisRevealEnabled_ = (*savedRangeDeveloperSettings_)[2];
            savedRangeDeveloperSettings_.reset();
        }
    }
    if (developerRangePanelOpen_) return;
    if (homeFoundingInputBlockedThisFrame_) return;
    syncAmbience();
    consumePresentationAudioEvents();
    if (gameFlow_.state() != GameFlowState::Base &&
        gameFlow_.state() != GameFlowState::Raid)
    {
        developerWeaponPanelOpen_ = false;
        developerWeaponPanelBlocksGameplayThisFrame_ = false;
    }
    if (gameFlow_.state() != GameFlowState::Base &&
        gameFlow_.state() != GameFlowState::Raid)
    {
        tacticalMapOpen_ = false;
    }
    if (gameFlow_.state() != GameFlowState::Base)
    {
        basePlacementState_.reset();
        baseFixedFacilityPlacementState_.reset();
        deactivateBaseBuildCamera();
    }
    if (gameFlow_.state() != GameFlowState::Raid)
    {
        developerCrisisRevealEnabled_ = false;
    }
    const bool escapePressed = input_.wasActionJustPressed(
        GameAction::InventoryCancel);
    const bool pauseEligible =
        gameFlow_.state() == GameFlowState::Base ||
        gameFlow_.state() == GameFlowState::Raid;
    if (pauseMenu_.isOpen())
    {
        gameSession_.cancelWeaponLightInput();
        gameSession_.cancelRaidCredentialInteraction();
        gameSession_.cancelRaidFuelExtraction();
        if (escapePressed)
        {
            static_cast<void>(pauseMenu_.handleEscape());
        }
        else if (pendingPauseMenuCommand_.has_value())
        {
            handlePauseMenuCommand(*pendingPauseMenuCommand_);
        }
        pendingPauseMenuCommand_.reset();
        input_.suppressPrimaryPointerUntilRelease();
        return;
    }
    const bool existingModalHandlesEscape =
        baseSiegeWarningVisible() || siegeWarningBlocksGameplayThisFrame_ ||
        baseDefenseResultVisible_ ||
        baseConstructionPanelOpen_ ||
        inventoryOverlayState_.isOpen() ||
        fieldIntelligenceTradeUi_.open || fireSupportUiBlocksGameplayThisFrame_ ||
        basePlacementState_.has_value() ||
        baseFixedFacilityPlacementState_.has_value() ||
        quickWheelOpen() || selectedThrowable_.has_value() ||
        tacticalMapOpen_ ||
        developerWeaponPanelBlocksGameplayThisFrame_ ||
        (gameFlow_.state() == GameFlowState::Base &&
         gameFlow_.activeBaseFacility().has_value());
    if (pauseEligible && escapePressed && !existingModalHandlesEscape)
    {
        gameSession_.cancelPlayerControlIntent();
        gameSession_.cancelRaidFreightUnlock();
        gameSession_.cancelRaidFreightBreach();
        pauseMenu_.open();
        gameSession_.cancelWeaponLightInput();
        gameSession_.cancelRaidCredentialInteraction();
        gameSession_.cancelRaidFuelExtraction();
        input_.suppressPrimaryPointerUntilRelease();
        return;
    }
    const bool screenConfirm =
        pendingScreenConfirm_ ||
        input_.wasActionJustPressed(
            GameAction::ScreenConfirm);
    pendingScreenConfirm_ = false;

    if (gameFlow_.state() == GameFlowState::MainMenu)
    {
        pendingInventoryUiEvents_.clear();
        if (settingsOpen_ && escapePressed)
        {
            settingsOpen_ = false;
            return;
        }
        if (pendingMainMenuCommand_.has_value())
        {
            handleMainMenuCommand(*pendingMainMenuCommand_);
        }
        else if (screenConfirm)
        {
            static_cast<void>(
                handleScreenConfirm());
        }
        return;
    }

    if (gameFlow_.state() == GameFlowState::Base)
    {
        if (screenConfirm && !baseSiegeWarningVisible() &&
            !siegeWarningBlocksGameplayThisFrame_ && !regionalOperationsOpen_ &&
            gameFlow_.activeBaseFacility() == BaseFacilityKind::RaidGate)
        {
            // Enter and a queued pointer release share one explicit intention.
            pendingDeploymentEvents_.clear();
            deploymentUi_.press.reset();
            pendingLostRecoveryEvents_.clear();
            lostRecoveryUi_.press.reset();
            lostRecoveryUi_.confirmationKey.reset();
            static_cast<void>(handleScreenConfirm());
            return;
        }
        updateBase(deltaTime);
        return;
    }

    if (gameFlow_.state() == GameFlowState::RaidResult)
    {
        pendingInventoryUiEvents_.clear();
        if (gameSession_.world().isAlphaRaidWorld())
        {
            updateRaidResultUi(deltaTime);
            return;
        }
        if (screenConfirm)
        {
            static_cast<void>(handleScreenConfirm());
        }
        return;
    }

    const bool tacticalToggle = !fieldIntelligenceTradeUi_.open &&
        !fireSupportUiBlocksGameplayThisFrame_ && input_.wasActionJustPressed(
        GameAction::ToggleTacticalMap);
    if (tacticalMapOpen_ && (tacticalToggle || escapePressed))
    {
        tacticalMapOpen_ = false;
        uiMessage_ = "TACTICAL MAP CLOSED";
    }
    else if (tacticalToggle &&
             gameSession_.world().raidSession().isActive() &&
             !inventoryOverlayState_.isOpen() &&
             !medicalWheelOpen_ &&
             !developerWeaponPanelOpen_)
    {
        tacticalMapOpen_ = true;
        uiMessage_ = "TACTICAL MAP OPEN - WORLD CONTINUES";
        input_.suppressPrimaryPointerUntilRelease();
    }

    if (tacticalToggle || escapePressed)
        syncRaidChalkRoutes();

    const bool raidAcceptsInventoryInput =
        gameSession_.world().raidSession().isActive();

    const InventoryFrameInputDecision inputDecision =
        decideInventoryFrameInput(
            inventoryOverlayState_.isOpen(),
            !developerWeaponPanelBlocksGameplayThisFrame_ &&
            !tacticalMapOpen_ && !fieldIntelligenceTradeUi_.open &&
            !fireSupportUiBlocksGameplayThisFrame_ && raidAcceptsInventoryInput &&
                input_.wasActionJustPressed(
                    GameAction::ToggleInventory),
            !developerWeaponPanelBlocksGameplayThisFrame_ && !fieldIntelligenceTradeUi_.open &&
            !fireSupportUiBlocksGameplayThisFrame_ && input_.wasActionJustPressed(
                GameAction::InventoryCancel));

    switch (inputDecision.controlAction)
    {
    case InventoryFrameControlAction::OpenInventory:
        inventoryOverlayState_.openPlayerInventory();
        break;

    case InventoryFrameControlAction::CloseInventory:
        closeInventory();
        break;

    case InventoryFrameControlAction::CancelInteraction:
        handleInventoryCancel();
        break;

    case InventoryFrameControlAction::None:
        break;
    }

    if (inputDecision.controlAction !=
        InventoryFrameControlAction::None)
    {
        input_.suppressPrimaryPointerUntilRelease();
    }

    const bool alphaRaidInventory =
        inventoryOverlayState_.isOpen() &&
        gameSession_.world().isAlphaRaidWorld();

    if (inputDecision.processUiEvents && !alphaRaidInventory)
    {
        for (const InventoryUiEvent &event :
             pendingInventoryUiEvents_)
        {
            if (const auto *pointerEvent =
                    std::get_if<InventoryPointerEvent>(&event))
            {
                handleInventoryPointerEvent(*pointerEvent);
            }
            else if (const auto *quickTransferEvent =
                         std::get_if<InventoryQuickTransferEvent>(&event))
            {
                handleInventoryQuickTransferEvent(
                    *quickTransferEvent);
            }
            else if (std::holds_alternative<InventoryRotateEvent>(event))
            {
                handleInventoryRotateEvent();
            }
            else if (std::holds_alternative<InventoryPartialTransferEvent>(
                         event))
            {
                handleInventoryPartialTransferEvent(
                    std::get<InventoryPartialTransferEvent>(event));
            }
        }
    }

    if (alphaRaidInventory)
    {
        if (inputDecision.processUiEvents)
        {
            for (const InventoryUiEvent &event : pendingInventoryUiEvents_)
            {
                handleProfileInventoryUiEvent(event, true);
            }
            for (MousePosition position : pendingProfileRightClicks_)
            {
                handleProfileRightClick(position, true);
            }
        }
    }

    pendingInventoryUiEvents_.clear();
    pendingProfileRightClicks_.clear();

    GameplayInput gameplayInput{};

    // 背包打开时世界仍继续 update；保留移动/奔跑，屏蔽战斗、
    // 快捷动作、退出和世界交互输入。
    if (gameSession_.world().raidSession().isActive())
    {
        gameplayInput =
            makeGameplayInput();
    }

    gameplayInput.inventoryOpen = inventoryOverlayState_.isOpen();
    if (developerWeaponPanelBlocksGameplayThisFrame_)
    {
        gameplayInput = GameplayInput{};
        gameplayInput.aimWorldPosition =
            gameSession_.world().weaponAimWorldPosition();
        gameplayInput.aimMotionDelta = Vec2{};
    }
    if (inventoryOverlayState_.isOpen())
    {
        gameplayInput.fireJustPressed = false;
        gameplayInput.firePressed = false;
        gameplayInput.reloadJustPressed = false;
        gameplayInput.healJustPressed = false;
        gameplayInput.weaponSlotJustPressed.reset();
        gameplayInput.quitRaidJustPressed = false;
        gameplayInput.interactJustPressed = false;
        gameplayInput.interactPressed = false;
    }
    if (tacticalMapOpen_)
    {
        gameplayInput.movementSpeedMultiplier = 0.45F;
        gameplayInput.sprint = false;
        gameplayInput.fireJustPressed = false;
        gameplayInput.firePressed = false;
        gameplayInput.aimDownSights = false;
        gameplayInput.reloadJustPressed = false;
        gameplayInput.healJustPressed = false;
        gameplayInput.weaponSlotJustPressed.reset();
        gameplayInput.quitRaidJustPressed = false;
        gameplayInput.interactJustPressed = false;
        gameplayInput.interactPressed = false;
        gameplayInput.aimWorldPosition =
            gameSession_.world().weaponAimWorldPosition();
        gameplayInput.aimMotionDelta = Vec2{};
    }
    if (fieldIntelligenceTradeUi_.open || fireSupportUiBlocksGameplayThisFrame_)
        suppressRaidPanelControls(gameplayInput);
    else
        updatePlayerActionInput(gameplayInput);
    if (inputDecision.controlAction != InventoryFrameControlAction::None)
    {
        gameplayInput.quitRaidJustPressed = false;
    }
    const bool opticsBlocksInteraction = gameSession_.blocksInteractionForOptics(gameplayInput, deltaTime);
    const auto rendezvous = gameplayInput.interactJustPressed
        ? gameSession_.world().nightRendezvousView() : std::nullopt;
    const bool rendezvousUsesInteract = rendezvous && rendezvous->inRange && !rendezvous->secured &&
        (rendezvous->ready || (!rendezvous->inProgress && rendezvous->visible));
    const auto &raid = gameSession_.profile().pendingRaid;
    const bool escortUsesInteract = gameplayInput.interactJustPressed && raid && raid->rescue &&
        raid->rescue->escortStart && gameSession_.world().ordinarySurvivorRescueInteractionInRange();
    if (gameplayInput.interactJustPressed && !opticsBlocksInteraction && !rendezvousUsesInteract && !escortUsesInteract &&
        !inventoryOverlayState_.isOpen() && !tacticalMapOpen_ &&
        !medicalWheelOpen_ && !developerWeaponPanelOpen_ && !developerWeaponPanelBlocksGameplayThisFrame_ &&
        inputDecision.controlAction == InventoryFrameControlAction::None)
    {
        if (const auto container = gameSession_.nearbyRaidSceneContainer())
        {
            openRaidSceneContainer(*container);
            gameplayInput.inventoryOpen = true;
            gameplayInput.interactJustPressed = gameplayInput.interactPressed = false;
            gameplayInput.fireJustPressed = gameplayInput.firePressed = false;
            gameplayInput.reloadJustPressed = gameplayInput.healJustPressed = false;
            gameplayInput.weaponSlotJustPressed.reset();
        }
        else if (gameSession_.fieldClueCacheInRange())
        {
            static_cast<void>(gameSession_.searchFieldCache());
            uiMessage_ = gameSession_.persistenceMessage();
            gameplayInput.interactJustPressed = gameplayInput.interactPressed = false;
        }
        else if(const auto corpse=gameSession_.nearbyBaseCorpse())
        {
            const auto inspection=gameSession_.queryBaseCorpseInspection(corpse->corpseId);
            uiMessage_=inspection.canCommit?"CORPSE EMPTY":inspection.message;
            gameplayInput.interactJustPressed=gameplayInput.interactPressed=false;
        }
        else if (!gameSession_.world().raidSpacePortalInteractionInRange() &&
                 !gameSession_.world().ordinarySurvivorRescueInteractionInRange() &&
                 !gameSession_.canCallSignalExtraction() && gameSession_.canTakeFireSupportMagazine())
        {
            const auto receipt = gameSession_.takeFireSupportMagazine(nextProfileTransactionId("fire-support-magazine"));
            uiMessage_ = receipt.succeeded ? "TEAMMATE MAGAZINE TAKEN" : receipt.message;
            gameplayInput.interactJustPressed = gameplayInput.interactPressed = false;
        }
        else if (tryOpenFieldIntelligenceTrade())
        {
            if (fieldIntelligenceTradeUi_.open)
                suppressRaidPanelControls(gameplayInput);
            else
                gameplayInput.interactJustPressed = gameplayInput.interactPressed = false;
        }
    }
    const InventoryContainerInteractionDecision
        containerDecision =
            decideInventoryContainerInteraction(
                inventoryOverlayState_.isOpen(),
                inputDecision.controlAction !=
                    InventoryFrameControlAction::None,
                !gameSession_.world().isAlphaRaidWorld() &&
                    gameSession_.world().canInteractWithContainer(),
                gameplayInput.interactJustPressed && !opticsBlocksInteraction);

    if (containerDecision.openContainer)
    {
        if (gameSession_.world().searchStorageCabinet())
        {
            inventoryInteraction_.reset();
            inventoryOverlayState_.openContainerInventory();
        }
    }

    if (containerDecision.suppressGameplayInput &&
        !gameSession_.world().isAlphaRaidWorld())
    {
        gameplayInput = GameplayInput{};
    }

    gameplayInput.freezeObservationDirection = gameplayInput.freezeObservationDirection ||
        inventoryOverlayState_.isOpen() || tacticalMapOpen_ || quickWheelOpen() ||
        developerWeaponPanelOpen_ || developerWeaponPanelBlocksGameplayThisFrame_ || !windowHasInputFocus_;
    gameplayInput.nightRendezvousInteractionBlocked = gameplayInput.freezeObservationDirection ||
        fieldIntelligenceTradeUi_.open;
    const bool deviceWheelWasOpen = gameSession_.tacticalDeviceWheelOpen();
    const auto actionMessageBefore=gameSession_.persistenceMessage();
    gameFlow_.update(
        gameplayInput,
        deltaTime);
    samplePlayerWeaponPose(gameplayInput, deltaTime);
    if (gameSession_.world().nightRendezvousSignaledLastUpdate())
        gameAudio_.play(SoundEventId::NoiseDecoyPulse);
    updateFieldIntelligenceTradeAfterWorld();
    if (fireSupportOrdersOpen_)
    {
        if (!squadOrdersAvailable() ||
            gameSession_.world().raidSession().state() != RaidSessionState::InRaid)
            closeFireSupportOrders();
    }
    syncRaidChalkRoutes();
    if (!deviceWheelWasOpen && gameSession_.tacticalDeviceWheelOpen()) {
        wheelPointerOffset_ = tacticalDeviceReleasePointer_ = pendingRelativeAimMotion_ = {};
        input_.suppressPrimaryPointerUntilRelease();
        cancelMagazineWheel();
    }
    if((gameplayInput.cycleFireModeJustPressed || !gameplayInput.raidReloadIntents.empty() ||
        gameplayInput.lightJustPressed || gameplayInput.lightJustReleased || gameplayInput.weaponSlotJustPressed) &&
       gameSession_.persistenceMessage()!=actionMessageBefore && !gameSession_.persistenceMessage().empty())
        uiMessage_=gameSession_.persistenceMessage();
    if (gameSession_.persistenceMessage() != actionMessageBefore &&
        (gameSession_.persistenceMessage() == "ROAD BREACH OPENED" ||
         gameSession_.persistenceMessage() == "ROAD BREACH REQUIRES WEDGES"))
        uiMessage_ = gameSession_.persistenceMessage();
    if (gameFlow_.state() == GameFlowState::RaidResult &&
        gameSession_.world().isAlphaRaidWorld())
    {
        resetRaidResultUi();
        refreshRaidResultUi(true);
    }
    if (const auto opened = gameSession_.takeOpenedRaidFreightCrate();
        opened && gameFlow_.state() == GameFlowState::Raid && windowHasInputFocus_ &&
        !inventoryOverlayState_.isOpen() && !tacticalMapOpen_ && !quickWheelOpen() &&
        !selectedThrowable_ && !raidSaveProtectionVisible() &&
        gameSession_.canOpenRaidSceneContainer(*opened))
        openRaidSceneContainer(*opened);
    if (openedRaidSceneContainerId_ && !gameSession_.raidSceneContainerAvailable(*openedRaidSceneContainerId_))
    {
        closeInventory();
        uiMessage_ = gameSession_.world().inOutdoorRaidSpace() ? "SCENE CONTAINER OUT OF RANGE" : "STORAGE ACCESS LOST";
    }
    if (gameFlow_.state() == GameFlowState::Base)
    {
        closeInventory();
        tacticalMapOpen_ = false;
        medicalWheelOpen_ = false;
        developerWeaponPanelOpen_ = false;
        uiMessage_ = "RETURNED FROM TEST RANGE | ORIGINAL PROFILE RESTORED";
        input_.suppressPrimaryPointerUntilRelease();
        return;
    }
    consumePresentationAudioEvents();
    if (gameSession_.world().thrownIllumination().expiredLastAdvance() &&
        (uiMessage_.empty() || uiMessage_ == "ILLUMINATION THROWN"))
        uiMessage_ = "ILLUMINATION EXPIRED";
    for (unsigned pulse=0; pulse<gameSession_.world().noiseDecoy().pulsesLastUpdate(); ++pulse)
        gameAudio_.play(SoundEventId::NoiseDecoyPulse);
    if(gameSession_.world().grenadeExplodedLastUpdate())
        gameAudio_.play(SoundEventId::ImpactObstacle); // Existing P0 placeholder, not a new explosion sample.

    if (gameSession_.world().shotFiredLastUpdate())
    {
        const auto tuning = gameSession_.developerWeaponTuning();
        const auto &acoustics = gameSession_.world().shotAcousticsLastUpdate();
        gameAudio_.play(
            weaponShotSound(tuning), acoustics.fireGain);
        gameAudio_.play(SoundEventId::WeaponFireTailOutdoor,
                        acoustics.outdoorTailGain);
    }
    for (const auto &shot : gameSession_.world().armedScavengerShotsLastUpdate())
    {
        const auto &player = gameSession_.world().player();
        const Vec2 listener{player.position().x + player.size() * 0.5F,
            player.position().y + player.size() * 0.5F};
        const float distance = std::hypot(shot.origin.x - listener.x, shot.origin.y - listener.y);
        const float gain = std::clamp(1.0F - distance / std::max(shot.noiseRadius, 1.0F), 0.0F, 0.85F);
        if (gain > 0.0F) gameAudio_.play(SoundEventId::WeaponPistolFire, gain);
    }
    for (const auto role : {RaidSquadRole::Fire, RaidSquadRole::Support, RaidSquadRole::Sniper})
    {
        const auto shot = gameSession_.world().squadShotLastUpdate(role);
        if (!shot) continue;
        const auto &player = gameSession_.world().player();
        const Vec2 listener{player.position().x + player.size() / 2.0F,
                            player.position().y + player.size() / 2.0F};
        const float distance = std::hypot(shot->origin.x - listener.x, shot->origin.y - listener.y);
        const float gain = std::clamp(1.0F - distance / std::max(kFireSupportRange, shot->noiseRadius), 0.0F, 0.7F);
        if (gain > 0.0F)
        {
            gameAudio_.play(role == RaidSquadRole::Support ? SoundEventId::WeaponPistolFire :
                SoundEventId::WeaponRifleFire, gain);
            if (gameSession_.world().inOutdoorRaidSpace())
                gameAudio_.play(SoundEventId::WeaponFireTailOutdoor, gain);
        }
    }
    for (const HitResult &hit : gameSession_.world().hitResultsLastUpdate())
    {
        switch (hit.targetKind)
        {
        case HitTargetKind::Enemy:
            gameAudio_.play(SoundEventId::ImpactEnemy);
            gameAudio_.play(
                hit.targetKilled
                    ? SoundEventId::InfectedDeath
                    : SoundEventId::InfectedHit);
            break;
        case HitTargetKind::Obstacle:
            gameAudio_.play(SoundEventId::ImpactObstacle);
            break;
        case HitTargetKind::Ground:
            gameAudio_.play(SoundEventId::ImpactGround);
            break;
        }
    }
    for (std::size_t index{};
         index < gameSession_.world().enemiesAlertedLastUpdate();
         ++index)
    {
        gameAudio_.play(SoundEventId::InfectedAlert);
    }

    playerDamageFeedbackRemaining_ = std::max(
        0.0F,
        playerDamageFeedbackRemaining_ - std::max(0.0F, deltaTime));
    if (gameSession_.lastIncomingDamage().has_value())
    {
        lastIncomingDamageReducedByArmor_ =
            gameSession_.lastIncomingDamage()->armorReducedDamage;
        playerDamageFeedbackRemaining_ = 0.28F;
        gameAudio_.play(
            gameSession_.lastIncomingDamage()->damageApplied >= 25
                ? SoundEventId::PlayerHurtHeavy
                : SoundEventId::PlayerHurtLight);
    }

    if ((!gameFlow_.isRaidScreen() ||
         gameSession_.world().raidSession().isTerminal()) &&
        inventoryOverlayState_.isOpen())
    {
        closeInventory();
    }
    if (!gameFlow_.isRaidScreen() ||
        gameSession_.world().raidSession().isTerminal())
    {
        developerWeaponPanelOpen_ = false;
    }
}

void App::syncAmbience()
{
    switch (gameFlow_.state())
    {
    case GameFlowState::Base:
        gameAudio_.setAmbience(SoundEventId::AmbienceBaseSafeLow);
        break;
    case GameFlowState::Raid:
        gameAudio_.setAmbience(SoundEventId::AmbienceRaidUrbanLow);
        break;
    case GameFlowState::MainMenu:
    case GameFlowState::RaidResult:
        gameAudio_.setAmbience(std::nullopt);
        break;
    }
}

void App::consumePresentationAudioEvents()
{
    for (const GameSessionPresentationEvent event :
         gameSession_.takePresentationEvents())
    {
        switch (event)
        {
        case GameSessionPresentationEvent::PlayerHurtLight:
        case GameSessionPresentationEvent::PlayerHurtHeavy:
            gameAudio_.play(event == GameSessionPresentationEvent::PlayerHurtHeavy
                ? SoundEventId::PlayerHurtHeavy : SoundEventId::PlayerHurtLight);
            break;
        case GameSessionPresentationEvent::WeaponDryFire:
            gameAudio_.play(SoundEventId::WeaponDryFire);
            break;
        case GameSessionPresentationEvent::WeaponChambered:
            gameAudio_.play(SoundEventId::WeaponChamber);
            break;
        case GameSessionPresentationEvent::WeaponMagazineRemoved:
            gameAudio_.play(SoundEventId::WeaponMagazineOut);break;
        case GameSessionPresentationEvent::WeaponMagazineInserted:
            gameAudio_.play(SoundEventId::WeaponMagazineIn);break;
        case GameSessionPresentationEvent::ReloadStarted:
        case GameSessionPresentationEvent::ReloadCompleted:
            break;
        case GameSessionPresentationEvent::MagazineLoaded:
            gameAudio_.play(SoundEventId::InventoryMoveOrPlace);
            break;
        case GameSessionPresentationEvent::MagazineUnloaded:
            gameAudio_.play(SoundEventId::WeaponMagazineOut);
            break;
        case GameSessionPresentationEvent::MedicalStarted:
            gameAudio_.play(SoundEventId::MedicalStart);
            break;
        case GameSessionPresentationEvent::MedicalCompleted:
            gameAudio_.play(SoundEventId::MedicalComplete);
            break;
        case GameSessionPresentationEvent::MedicalInterrupted:
            gameAudio_.play(SoundEventId::MedicalInterrupt);
            break;
        case GameSessionPresentationEvent::WeaponEquipped:
            gameAudio_.play(SoundEventId::InventoryEquip);
            break;
        case GameSessionPresentationEvent::MalfunctionCleared:
            gameAudio_.play(SoundEventId::WeaponMalfunctionClear);
            break;
        case GameSessionPresentationEvent::LootPickedUp:
            gameAudio_.play(SoundEventId::InventoryPickup);
            break;
        case GameSessionPresentationEvent::RescueSecured:
            gameAudio_.play(SoundEventId::UiConfirm);
            break;
        case GameSessionPresentationEvent::BaseDormitoryUpgradeCompleted:
            pushBaseOperationNotice(
                BaseOperationNoticeKind::FacilityUpgrade,
                BaseFacilityKind::Dormitory);
            gameAudio_.play(SoundEventId::UiConfirm);
            break;
        case GameSessionPresentationEvent::BaseKitchenWaterUpgradeCompleted:
            pushBaseOperationNotice(
                BaseOperationNoticeKind::FacilityUpgrade,
                BaseFacilityKind::KitchenWater);
            gameAudio_.play(SoundEventId::UiConfirm);
            break;
        case GameSessionPresentationEvent::BaseWorkshopUpgradeCompleted:
            pushBaseOperationNotice(
                BaseOperationNoticeKind::FacilityUpgrade,
                BaseFacilityKind::Workshop);
            gameAudio_.play(SoundEventId::UiConfirm);
            break;
        case GameSessionPresentationEvent::BaseMedicalUpgradeCompleted:
            pushBaseOperationNotice(
                BaseOperationNoticeKind::FacilityUpgrade,
                BaseFacilityKind::Medical);
            gameAudio_.play(SoundEventId::UiConfirm);
            break;
        case GameSessionPresentationEvent::BaseManufacturingCompleted:
            pushBaseOperationNotice(
                BaseOperationNoticeKind::Manufacturing,
                BaseFacilityKind::Workshop);
            gameAudio_.play(SoundEventId::UiConfirm);
            break;
        case GameSessionPresentationEvent::BaseArmorRepairResearchCompleted:
            pushBaseOperationNotice(
                BaseOperationNoticeKind::ArmorRepairResearch,
                BaseFacilityKind::Workshop);
            gameAudio_.play(SoundEventId::UiConfirm);
            break;
        case GameSessionPresentationEvent::BaseResidentTreatmentCompleted:
            pushBaseOperationNotice(
                BaseOperationNoticeKind::ResidentTreatment,
                BaseFacilityKind::Medical);
            gameAudio_.play(SoundEventId::MedicalComplete);
            break;
        }
    }
}

void App::updateBaseOperationNotices(float deltaTime)
{
    if (!std::isfinite(deltaTime) || deltaTime <= 0.0F)
        return;
    baseOperationNoticePulseSeconds_ += deltaTime;
    for (BaseOperationNotice &notice : baseOperationNotices_)
        notice.remainingSeconds = std::max(
            0.0F, notice.remainingSeconds - deltaTime);
    std::erase_if(
        baseOperationNotices_,
        [](const BaseOperationNotice &notice)
        {
            return notice.remainingSeconds <= 0.0F;
        });
}

void App::pushBaseOperationNotice(
    BaseOperationNoticeKind kind,
    BaseFacilityKind facility)
{
    const auto matching = std::find_if(
        baseOperationNotices_.begin(), baseOperationNotices_.end(),
        [&](const BaseOperationNotice &notice)
        {
            return notice.kind == kind && notice.facility == facility;
        });
    if (matching != baseOperationNotices_.end())
    {
        return;
    }
    if (baseOperationNotices_.size() >= 4U)
        baseOperationNotices_.erase(baseOperationNotices_.begin());
    baseOperationNotices_.push_back(BaseOperationNotice{
        kind, facility, kBaseOperationNoticeLifetimeSeconds});
}

bool App::hasBaseOperationNotice(BaseFacilityKind facility) const noexcept
{
    return std::any_of(
        baseOperationNotices_.begin(), baseOperationNotices_.end(),
        [&](const BaseOperationNotice &notice)
        {
            return notice.facility == facility;
        });
}

void App::renderDebugText()
{
    if(inventoryOverlayState_.isOpen() || tacticalMapOpen_ || medicalWheelOpen_ ||
       throwableWheelOpen_ || magazineWheelOpen_ || developerWeaponPanelOpen_ || developerRangePanelOpen_ || pauseMenu_.isOpen())return;
    const auto &world=gameSession_.world();
    const auto &profile=gameSession_.profile();
    const auto &player=world.player();
    const auto &raid=world.raidSession();
    const bool zh=uiTextRenderer_.language()==UiLanguage::SimplifiedChinese;
    const auto tr=[zh](const char *cn,const char *en){return zh?cn:en;};
    UiRaidHudProjection p;
    p.health=fmt::format("HP {} / {}",player.health(),player.maxHealth());
    p.healthFraction=player.maxHealth()>0?static_cast<float>(player.health())/player.maxHealth():0;
    p.danger=p.healthFraction<0.3F || raid.phase()==RaidPhase::HighRisk;
    p.armor=tr("护甲 —","ARMOR —");
    if(const auto id=equippedAsset(profile,EquipmentSlotKind::BodyArmor))
        if(const auto *a=profile.assets.find(*id))p.armor=fmt::format("{} {:.0f}/{:.0f}",tr("护甲","ARMOR"),a->currentDurability/100.0F,a->currentMaximumDurability/100.0F);
    const auto clock=gameSession_.worldClockProjection();
    p.clock=zh?fmt::format("第 {} 天  {:02}:{:02}",clock.day,clock.hour,clock.minute):fmt::format("DAY {}  {:02}:{:02}",clock.day,clock.hour,clock.minute);
    if(world.emergencyExtractionPoint())
        p.phase=raid.phase()==RaidPhase::Regular?fmt::format("{} {:.0f}s",tr("常规阶段 · 普通撤离开放","REGULAR · NORMAL EXIT OPEN"),raid.raidTimeRemaining()):tr("高风险 · 信号撤离开放","HIGH RISK · SIGNAL EXIT OPEN");
    else p.phase=world.isAlphaRaidWorld()?tr("自由探索 · 无硬性时限","EXPLORE · NO HARD TIME LIMIT"):fmt::format("{} {:.0f}s",tr("剩余","REMAINING"),raid.raidTimeRemaining());
    if(world.emergencyExtractionPoint() && raid.phase()==RaidPhase::Regular && raid.raidTimeRemaining()<=30.0F){p.phase+=tr(" · 即将进入高危"," · HIGH RISK SOON");p.danger=true;}
    if(const auto crisis=gameSession_.raidHighRiskCrisisProjection();crisis){
        p.crisis=(crisis->detailsKnown || developerCrisisRevealEnabled_)?fmt::format("{} · {}",crisis->displayName,crisis->warning):tr("危机未知 · 购买敌情可提前了解","UNKNOWN CRISIS · ENEMY INTELLIGENCE REVEALS IT");
        if(crisis->active)p.crisis=std::string(tr("危机已激活 · ","CRISIS ACTIVE · "))+p.crisis;
    }
    if (const auto blockade = world.roadBlockade();
        blockade && blockade->phase == RaidRoadBlockadePhase::Warning)
        p.crisis = fmt::format("{} · {}s",
            blockade->awaitingClear ? tr("道路有占用 · 暂缓封闭", "ROAD OCCUPIED · CLOSURE DELAYED")
                                    : tr("道路即将封闭", "ROAD CLOSING"),
            static_cast<int>(std::ceil(blockade->phaseSecondsRemaining)));
    const bool highOptic = visibleWeaponOptic() == WeaponOpticMode::High;
    if(raid.extractionRoute()==RaidExtractionRoute::EmergencySignal)p.signal=tr("信号已发送 · 附近敌人已警觉","SIGNAL SENT · NEARBY ENEMIES ALERTED");
    else if(world.signalInterruptedVisible())p.signal=!highOptic && gameSession_.canCallSignalExtraction()?tr("信号中断 · 返回后按 F 重试","SIGNAL INTERRUPTED · RETURN AND PRESS F"):tr("信号中断","SIGNAL INTERRUPTED");
    else if(!highOptic && gameSession_.canCallSignalExtraction())p.signal=tr("F 呼叫撤离 · 会吸引附近敌人","F CALL EXTRACTION · ATTRACTS NEARBY ENEMIES");
    if(profile.pendingRaid){
        if(profile.pendingRaid->credentialExtraction &&
           profile.pendingRaid->credentialExtraction->investigationCompleted &&
           !profile.pendingRaid->credentialExtraction->unlockedAtDeploy)
            p.objective=tr("通行资料已取得 · 成功撤离后登记","TRANSIT DOCUMENTS SECURED | EXTRACT TO REGISTER");
        if(profile.pendingRaid->outpostRestoration)p.objective=gameSession_.outpostRestorationObjectiveSecured()?tr("据点清理完成 · 撤离后恢复路线","OUTPOST SECURED · EXTRACT TO RESTORE ROUTES"):fmt::format("{} {}",tr("清理据点 · 初始敌人剩余","CLEAR OUTPOST · INITIAL HOSTILES"),world.aliveInitialEnemyCount());
        else if(profile.pendingRaid->baseSiteClearance)p.objective=gameSession_.baseSiteClearanceObjectiveSecured()?tr("建家地点已清理 · 撤离解锁","BASE SITE SECURED · EXTRACT TO UNLOCK"):fmt::format("{} {}",tr("清理建家地点 · 初始敌人剩余","CLEAR BASE SITE · INITIAL HOSTILES"),world.aliveInitialEnemyCount());
        else if(profile.pendingRaid->basePerimeterSweep)p.objective=gameSession_.basePerimeterSweepObjectiveSecured()?tr("周边清剿完成 · 撤离降低威胁","PERIMETER SECURED · EXTRACT TO REDUCE THREAT"):fmt::format("{} {}",tr("周边清剿 · 初始敌人剩余","PERIMETER SWEEP · INITIAL HOSTILES"),world.aliveInitialEnemyCount());
    }
    // Compatibility worlds without the published observation scope retain
    // their original public total. Scoped maps never receive this counter.
    if (!world.lightConeObservationEnabled() && world.inOutdoorRaidSpace())
        p.objective=fmt::format("{} {}",tr("敌人剩余","HOSTILES"),world.aliveEnemyCount());
    p.weapon=tr("未装备枪械","NO FIREARM");p.ammunition=tr("F 交互 · Tab 配装","F INTERACT · TAB INVENTORY");
    if(world.isAlphaRaidWorld()){
        if(const auto id=gameSession_.activeAlphaWeapon())if(const auto *a=profile.assets.find(*id)){
            p.weapon=compactUiItemName(publishedContentRegistry().item(a->definitionId),uiTextRenderer_.language());
            if(const auto mode=gameSession_.weaponFireMode(*id))p.weapon+=" · "+std::string(uiWeaponFireModeName(*mode,uiTextRenderer_.language()));
            const auto magazine=installedMagazine(profile,*id);
            p.ammunition=fmt::format("{} {} + {}   ·   R {}",tr("弹药","AMMO"),magazine?magazineRoundCount(profile,*magazine):0U,a->chamberedRound?1:0,tr("换弹","RELOAD"));
            if(a->weaponMalfunction!=WeaponMalfunctionType::None)p.condition=tr("卡弹 · 移动鼠标排障","MALFUNCTION · SWEEP MOUSE TO CLEAR");
            else if(!a->currentDurability)p.condition=tr("枪械损坏 · 需要维修","WEAPON BROKEN · REPAIR REQUIRED");
            else if(!a->chamberedRound && magazine && magazineRoundCount(profile,*magazine)>0)
                p.condition=tr("空膛 · R上膛","EMPTY CHAMBER · R TO CHAMBER");
        }
        for(std::size_t i=0;i<kWeaponEquipmentSlots.size();++i){
            const auto slot=kWeaponEquipmentSlots[i];std::string name=tr("空","EMPTY");
            if(gameSession_.activeAlphaWeaponSlot()==slot)p.activeSlot=i;
            if(const auto id=equippedAsset(profile,slot))if(const auto *a=profile.assets.find(*id))name=compactUiItemName(publishedContentRegistry().item(a->definitionId),uiTextRenderer_.language());
            p.slots[i]=fmt::format("{} {}",i+1,name);
        }
        p.medical = projectUiRaidMedicalStatus(profile.medicalStatus, uiTextRenderer_.language());
        if(player.isControlled())p.medical+=fmt::format(" {} {:.1f}s",tr("受控","CONTROLLED"),player.controlRemaining());
        if(player.isImpactSlowed())p.medical+=fmt::format(" {} {:.1f}s",tr("踉跄","STAGGER"),player.impactSlowRemaining());
        if(const auto &action=gameSession_.raidActionState().active();action){
            const auto name=uiPlayerActionLabel(*action);
            p.actionActive=true;p.actionFraction=gameSession_.raidActionState().progress();p.action=fmt::format("{} {:.0f}%",name,p.actionFraction*100);
        }
    }
    if(world.credentialInvestigationProgress()>0.0F && world.credentialInvestigationInRange()){
        p.actionActive=true;p.actionFraction=world.credentialInvestigationProgress();
        p.action=fmt::format("{} {:.0f}%",tr("调查通行资料","INVESTIGATING TRANSIT DOCUMENTS"),p.actionFraction*100);
    }
    if (const auto freight = gameSession_.raidFreightUnlock(); freight && !highOptic)
    {
        if (freight->progress > 0.0F)
        {
            p.actionActive = true;
            p.actionFraction = freight->progress;
            p.action = fmt::format("{} {:.0f}%", tr("开锁中", "UNLOCKING FREIGHT CRATE"),
                                  p.actionFraction * 100.0F);
        }
        else if (p.action.empty())
            p.action = freight->hasKey ? "HOLD F TO UNLOCK SEALED CRATE"
                                       : "SEALED CRATE | CARRY THE KEY";
    }
    if (p.action.empty() && !highOptic)
    {
        if (const auto breach = gameSession_.raidFreightBreach())
        {
            p.actionFraction = breach->progress;
            p.actionActive = breach->progress > 0.0F;
            p.action = p.actionActive
                ? fmt::format("{} {:.0f}%", tr("破拆中", "BREACHING"), breach->progress * 100.0F)
                : breach->hasTool ? "HOLD F TO BREACH SERVICE DOOR" : "FREIGHT BREACH REQUIRES WEDGES";
        }
        else if (const auto road = gameSession_.raidRoadBlockadeBreach())
        {
            p.actionFraction = road->progress;
            p.actionActive = road->progress > 0.0F;
            p.action = p.actionActive
                ? fmt::format("{} {:.0f}%", tr("破拆路障", "BREACHING ROADBLOCK"), road->progress * 100.0F)
                : road->hasTool ? tr("长按 F 破拆路障", "HOLD F TO BREACH ROADBLOCK")
                                : tr("道路封闭 · 缺破拆楔组", "ROAD CLOSED · WEDGES REQUIRED");
        }
    }
    if (raid.state() == RaidSessionState::Extracting || raid.state() == RaidSessionState::Extracted)
    {
        p.actionActive = true;
        p.actionFraction = raid.extractionProgress();
        const char *label = raid.extractionRoute() == RaidExtractionRoute::Fuel
            ? tr("燃油撤离中", "FUEL EXTRACTION") : tr("撤离中", "EXTRACTING");
        p.action = fmt::format("{} {:.0f}%", label, p.actionFraction * 100.0F);
    }
    else if (p.action.empty() && !highOptic && gameSession_.raidFuelExtractionEnabled() &&
             world.inOutdoorRaidSpace())
    {
        const Vec2 center{player.position().x + player.size() * 0.5F,
                          player.position().y + player.size() * 0.5F};
        if (const auto &exit = world.conditionalExtractionPoint(); exit && exit->contains(center))
        {
            const bool open = raid.conditionalExtractionOpen();
            p.action = raidFuelExitStatusText(open, open && gameSession_.conditionalExtractionEligible());
        }
    }
    // Ashworks can use the legacy objective row for its public enemy count.
    // Keep that row and existing extraction notices, using the free line.
    auto &rendezvousSummary = p.objective.empty() ? p.objective : p.signal;
    if (world.nightRendezvousUnavailable() && rendezvousSummary.empty())
        rendezvousSummary = "NIGHT RENDEZVOUS UNAVAILABLE THIS RAID";
    if (const auto rendezvous = world.nightRendezvousView();
        rendezvous && rendezvous->inRange && rendezvous->discovered)
    {
        const auto language = uiTextRenderer_.language();
        const auto translate = [language](std::string_view key) { return localizeUiText(language, key); };
        if (const auto plan = gameSession_.nightRendezvousAdmissionPlan(); plan && rendezvousSummary.empty())
        {
            rendezvousSummary = translate(rendezvous->secured ? "NIGHT RENDEZVOUS | TRANSFER COMPLETE" : "NIGHT RENDEZVOUS");
            if (!plan->canCommit)
                rendezvousSummary += "\n" + translate(plan->message);
            else
                rendezvousSummary += fmt::format("\n{} {}/{} · {} {}/{}",
                    translate("BEDS"), plan->residentsAfter, plan->bedCapacity,
                    translate("RATIONS"), plan->dailyRationsAfter, tr("天","day"));
        }
        if (p.action.empty() && !rendezvous->secured)
        {
            if (rendezvous->ready && !highOptic)
                p.action = translate("F: RETRY SAFE TRANSFER");
            else if (rendezvous->inProgress)
            {
                const auto label = rendezvous->enemyInRange ? "COVER PAUSED | ENEMIES NEARBY" :
                    rendezvous->interactionBlocked ? "COVER PAUSED" : "COVER THE RENDEZVOUS";
                p.actionActive = true;
                p.actionFraction = rendezvous->progress;
                p.action = fmt::format("{} · {:.1f}s", translate(label), rendezvous->remainingSeconds);
            }
            else if (!highOptic && rendezvous->visible && !rendezvous->interactionBlocked)
                p.action = translate(rendezvous->signalSent ? "F: RESUME COVER" : "F: SIGNAL FOR RENDEZVOUS");
        }
    }
    const auto light = gameSession_.activeWeaponLight();
    const auto vision = gameSession_.activeNightVision();
    const bool tapVision = vision.binding.deviceAssetId && (!light.binding.deviceAssetId ||
        gameSession_.selectedTacticalDevice() == TacticalDeviceKind::NightVision);
    if (light.binding.deviceAssetId) {
        const auto percent = light.capacityMs
            ? static_cast<std::uint64_t>(light.remainingMs) * 100 / light.capacityMs : 0;
        p.light = fmt::format("{} · {}%{}", lightStateLabel(light), percent, tapVision ? "" : " · U");
    } else if (gameSession_.persistenceMessage() == "ONLY WEAPON LIGHT | TAP U" ||
               gameSession_.persistenceMessage() == "NO ACTIVE WEAPON LIGHT") {
        p.light = gameSession_.persistenceMessage();
    }
    if (vision.binding.deviceAssetId) {
        const auto percent = vision.capacityCharges
            ? static_cast<std::uint64_t>(vision.remainingCharges) * 100 / vision.capacityCharges : 0;
        p.nightVision = fmt::format("{} · {}%{}", uiNightVisionStateLabel(vision), percent, tapVision ? " · U" : "");
    }
    p.feedback=raidHudFeedback();
    renderUiRaidHud(renderer_,uiTextRenderer_,p);
    const RaidSession &raidSession=raid;
    if (raidSession.isTerminal() &&
        !gameSession_.world().isAlphaRaidWorld())
    {
        const std::string outcomeText =
            fmt::format(
                "RAID {} RESULT: {}",
                gameSession_.raidNumber(),
                raidSessionStateName(
                    raidSession.state()));

        const RaidSettlementSummary settlementSummary =
            gameSession_.settlement().summary();
        std::string settlementText;

        switch (gameSession_.settlement().state())
        {
        case RaidSettlementState::Blocked:
            settlementText =
                "STASH BLOCKED - INVENTORY PRESERVED";
            break;
        case RaidSettlementState::Extracted:
            settlementText = fmt::format(
                "STORED {} STACKS / {} UNITS",
                settlementSummary.stackCount,
                settlementSummary.unitCount);
            break;
        case RaidSettlementState::PlayerDead:
        case RaidSettlementState::RaidEnded:
            settlementText = fmt::format(
                "LOST {} STACKS / {} UNITS",
                settlementSummary.stackCount,
                settlementSummary.unitCount);
            break;
        case RaidSettlementState::Pending:
            settlementText = "SETTLEMENT PENDING";
            break;
        }

        uiTextRenderer_.render(
            renderer_,
            kStashPanelX + 130.0F,
            kStashPanelY + 42.0F,
            outcomeText.c_str());
        uiTextRenderer_.render(
            renderer_,
            kStashPanelX + 76.0F,
            kStashPanelY + 62.0F,
            settlementText.c_str());

        const std::string nextRaidText =
            gameFlow_.state() ==
                    GameFlowState::RaidResult
                ? "ENTER / CLICK: RETURN TO BASE"
                : "Resolve Stash capacity before returning";

        uiTextRenderer_.render(
            renderer_,
            kStashPanelX + 92.0F,
            kStashPanelY + 82.0F,
            nextRaidText.c_str());
    }

}
void App::renderInventoryPlacementPreview(
    const GridInventory &inventory,
    InventoryContainerId container,
    const InventoryGridLayout &layout)
{
    const std::optional<InventoryGridLocation> activePreview =
        inventoryInteraction_.activePreviewLocation();

    const std::optional<InventoryDragVisual> dragVisual =
        inventoryInteraction_.activeDragVisual();

    if (!activePreview.has_value() &&
        !dragVisual.has_value())
    {
        return;
    }

    const std::optional<InventoryItemSelection> selected =
        inventoryInteraction_.selectedItem();

    if (!selected.has_value())
    {
        return;
    }

    const GridInventory &sourceInventory =
        inventoryFor(selected->container);

    const auto &placedItems =
        sourceInventory.placedItems();

    const auto placedIt =
        std::find_if(
            placedItems.begin(),
            placedItems.end(),
            [selected](const PlacedItem &placed)
            {
                return placed.item.instanceId() ==
                       selected->instanceId;
            });

    // selectedItem 对应的物品理论上必须存在。
    // 如果核心模型和 UI 状态意外不同步，则不绘制预览。
    if (placedIt == placedItems.end())
    {
        return;
    }

    const ItemDefinition &definition =
        itemDefinition(
            placedIt->item.definitionId());

    const ItemOrientation previewOrientation =
        dragVisual.has_value()
            ? dragVisual->orientation
            : placedIt->item.orientation();
    const InventoryFootprint previewFootprint =
        inventoryFootprint(
            definition,
            previewOrientation);
    const int itemWidth = previewFootprint.width;
    const int itemHeight = previewFootprint.height;

    const float gridX = layout.gridX();
    const float gridY = layout.gridY();
    const float cellSize = layout.cellSize();

    std::optional<SDL_FRect> ghostDestination;

    if (dragVisual.has_value() &&
        container == selected->container)
    {
        // 用当前鼠标位置减去旋转后的连续抓取锚点，
        // 保证按 R 后虚像不会从指针下跳走。
        ghostDestination = SDL_FRect{
            dragVisual->pointerPosition.x -
                dragVisual->grabOffsetInCells.x * cellSize,
            dragVisual->pointerPosition.y -
                dragVisual->grabOffsetInCells.y * cellSize,
            static_cast<float>(itemWidth) *
                cellSize,
            static_cast<float>(itemHeight) *
                cellSize};
    }

    if (ghostDestination.has_value())
    {
        const std::size_t textureIndex =
            static_cast<std::size_t>(definition.id);

        Texture &texture =
            inventoryItemTextures_[textureIndex];

        if (texture.valid())
        {
            SDL_SetTextureAlphaMod(texture.get(), 145);

            renderOrientedTexture(
                renderer_,
                texture.get(),
                *ghostDestination,
                static_cast<float>(
                    definition.inventoryWidthCells) * cellSize,
                static_cast<float>(
                    definition.inventoryHeightCells) * cellSize,
                previewOrientation);

            renderItemQuantityBadge(
                renderer_,
                *ghostDestination,
                dragVisual->selectedQuantity.value_or(
                    placedIt->item.quantity()),
                dragVisual->selectedQuantity.has_value());

            // 纹理对象会被后续帧继续复用，
            // 因此必须恢复默认不透明度。
            SDL_SetTextureAlphaMod(texture.get(), 255);
        }
    }

    // 鼠标在网格外时仍绘制平滑虚像，但不绘制候选 footprint。
    if (!activePreview.has_value() ||
        activePreview->container != container)
    {
        return;
    }

    const GridPosition previewOrigin = activePreview->cell;

    const bool legal = dragVisual->selectedQuantity.has_value()
        ? canPlaceItemQuantityAt(
              sourceInventory,
              inventory,
              selected->instanceId,
              *dragVisual->selectedQuantity,
              previewOrigin,
              previewOrientation)
        : canPlaceWholeItemAt(
              sourceInventory,
              inventory,
              selected->instanceId,
              previewOrigin,
              previewOrientation);

    // 合法位置使用淡绿色；
    // 非法位置使用淡红色。
    if (legal)
    {
        SDL_SetRenderDrawColor(
            renderer_,
            70,
            190,
            105,
            105);
    }
    else
    {
        SDL_SetRenderDrawColor(
            renderer_,
            210,
            70,
            70,
            120);
    }

    // 对 footprint 中仍位于网格内的每个格子绘制背景。
    //
    // 当多格物品靠近右侧或底部产生越界时，
    // 网格内部分仍显示红色，不向面板外绘制。
    for (
        int offsetY = 0;
        offsetY < itemHeight;
        ++offsetY)
    {
        for (
            int offsetX = 0;
            offsetX < itemWidth;
            ++offsetX)
        {
            const GridPosition cell{
                previewOrigin.x + offsetX,
                previewOrigin.y + offsetY};

            if (
                cell.x < 0 ||
                cell.y < 0 ||
                cell.x >= inventory.width() ||
                cell.y >= inventory.height())
            {
                continue;
            }

            const SDL_FRect cellRect{
                gridX +
                    static_cast<float>(cell.x) *
                        cellSize +
                    1.0f,
                gridY +
                    static_cast<float>(cell.y) *
                        cellSize +
                    1.0f,
                cellSize - 2.0f,
                cellSize - 2.0f};

            SDL_RenderFillRect(
                renderer_,
                &cellRect);
        }
    }

    // 给候选 footprint 的网格内部分增加明确轮廓。
    if (legal)
    {
        SDL_SetRenderDrawColor(
            renderer_,
            125,
            245,
            155,
            255);
    }
    else
    {
        SDL_SetRenderDrawColor(
            renderer_,
            255,
            125,
            125,
            255);
    }

    for (
        int offsetY = 0;
        offsetY < itemHeight;
        ++offsetY)
    {
        for (
            int offsetX = 0;
            offsetX < itemWidth;
            ++offsetX)
        {
            const GridPosition cell{
                previewOrigin.x + offsetX,
                previewOrigin.y + offsetY};

            if (
                cell.x < 0 ||
                cell.y < 0 ||
                cell.x >= inventory.width() ||
                cell.y >= inventory.height())
            {
                continue;
            }

            const SDL_FRect outlineRect{
                gridX +
                    static_cast<float>(cell.x) *
                        cellSize +
                    2.0f,
                gridY +
                    static_cast<float>(cell.y) *
                        cellSize +
                    2.0f,
                cellSize - 4.0f,
                cellSize - 4.0f};

            SDL_RenderRect(
                renderer_,
                &outlineRect);
        }
    }
}

void App::renderInventoryPointerFeedback(
    InventoryContainerId container,
    const InventoryGridLayout &layout)
{
    if (inventoryInteraction_.pointerPhase() !=
        InventoryPointerPhase::Pressed)
    {
        return;
    }

    const float gridX = layout.gridX();
    const float gridY = layout.gridY();

    const std::optional<InventoryGridLocation> hovered =
        inventoryInteraction_.hoveredLocation();

    if (hovered.has_value() &&
        hovered->container == container)
    {
        SDL_SetRenderDrawColor(
            renderer_,
            80,
            205,
            225,
            255);

        const SDL_FRect hoverRect{
            gridX +
                static_cast<float>(hovered->cell.x) *
                    kInventoryCellSize +
                2.0F,
            gridY +
                static_cast<float>(hovered->cell.y) *
                    kInventoryCellSize +
                2.0F,
            kInventoryCellSize - 4.0F,
            kInventoryCellSize - 4.0F};

        SDL_RenderRect(renderer_, &hoverRect);
    }
}

void App::renderInventoryOverlay()
{
    if (!inventoryOverlayState_.isOpen())
    {
        return;
    }

    if (gameSession_.world().isAlphaRaidWorld())
    {
        renderProfileInventory(false, true, openedRaidSceneContainerId_);
        return;
    }

    const GridInventory &inventory =
        gameSession_.world().inventory();

    const InventoryGridLayout layout =
        inventoryGridLayout(
            InventoryContainerId::Player);

    const float gridWidth =
        static_cast<float>(inventory.width()) *
        layout.cellSize();

    const float gridHeight =
        static_cast<float>(inventory.height()) *
        layout.cellSize();

    const float panelWidth =
        gridWidth +
        kInventoryPanelPadding * 2.0f;

    const float panelHeight =
        gridHeight +
        kInventoryPanelPadding * 2.0f +
        kInventoryHeaderHeight;

    const float gridX = layout.gridX();
    const float gridY = layout.gridY();

    const float panelX =
        gridX - kInventoryPanelPadding;

    const float panelY =
        gridY -
        kInventoryPanelPadding -
        kInventoryHeaderHeight;

    SDL_SetRenderDrawBlendMode(
        renderer_,
        SDL_BLENDMODE_BLEND);

    // 半透明面板背景。
    SDL_SetRenderDrawColor(
        renderer_,
        12,
        16,
        20,
        225);

    const SDL_FRect panelRect{
        panelX,
        panelY,
        panelWidth,
        panelHeight};

    SDL_RenderFillRect(
        renderer_,
        &panelRect);

    // 网格底色。
    SDL_SetRenderDrawColor(
        renderer_,
        28,
        34,
        40,
        245);

    const SDL_FRect gridRect{
        gridX,
        gridY,
        gridWidth,
        gridHeight};

    SDL_RenderFillRect(
        renderer_,
        &gridRect);

    // 原物品始终正常绘制在已提交位置。
    for (
        const PlacedItem &placed :
        inventory.placedItems())
    {
        const ItemDefinition &definition =
            itemDefinition(
                placed.item.definitionId());

        const std::size_t textureIndex =
            static_cast<std::size_t>(
                definition.id);

        const Texture &texture =
            inventoryItemTextures_[textureIndex];

        if (!texture.valid())
        {
            continue;
        }

        const InventoryFootprint footprint =
            inventoryFootprint(
                definition,
                placed.item.orientation());

        const SDL_FRect destination{
            gridX +
                static_cast<float>(
                    placed.origin.x) *
                    kInventoryCellSize,
            gridY +
                static_cast<float>(
                    placed.origin.y) *
                    kInventoryCellSize,
            static_cast<float>(
                footprint.width) *
                kInventoryCellSize,
            static_cast<float>(
                footprint.height) *
                kInventoryCellSize};

        renderOrientedTexture(
            renderer_,
            texture.get(),
            destination,
            static_cast<float>(
                definition.inventoryWidthCells) *
                kInventoryCellSize,
            static_cast<float>(
                definition.inventoryHeightCells) *
                kInventoryCellSize,
            placed.item.orientation());

        renderItemQuantityBadge(
            renderer_,
            destination,
            placed.item.quantity());
    }

    renderInventoryPointerFeedback(
        InventoryContainerId::Player,
        layout);

    // 网格线最后绘制，使物品和预览 footprint
    // 仍保持清晰的格子边界。
    SDL_SetRenderDrawColor(
        renderer_,
        105,
        116,
        126,
        220);

    for (
        int column = 0;
        column <= inventory.width();
        ++column)
    {
        const float x =
            gridX +
            static_cast<float>(column) *
                kInventoryCellSize;

        SDL_RenderLine(
            renderer_,
            x,
            gridY,
            x,
            gridY + gridHeight);
    }

    for (
        int row = 0;
        row <= inventory.height();
        ++row)
    {
        const float y =
            gridY +
            static_cast<float>(row) *
                kInventoryCellSize;

        SDL_RenderLine(
            renderer_,
            gridX,
            y,
            gridX + gridWidth,
            y);
    }

    // 面板外框。
    SDL_SetRenderDrawColor(
        renderer_,
        180,
        190,
        200,
        255);

    SDL_RenderRect(
        renderer_,
        &panelRect);

    SDL_SetRenderDrawColor(
        renderer_,
        220,
        225,
        230,
        255);

    uiTextRenderer_.render(
        renderer_,
        panelX +
            kInventoryPanelPadding,
        panelY +
            kInventoryPanelPadding,
        "PLAYER");

    const std::string itemCountText =
        fmt::format(
            "{} item(s)",
            inventory.placedItems().size());

    uiTextRenderer_.render(
        renderer_,
        panelX +
            panelWidth -
            100.0f,
        panelY +
            kInventoryPanelPadding,
        itemCountText.c_str());

    const char *controlText =
        "Drag | Ctrl+LMB: 1 | Shift+LMB: half | R: rotate";

    uiTextRenderer_.render(
        renderer_,
        panelX +
            kInventoryPanelPadding,
        panelY +
            kInventoryPanelPadding +
            16.0f,
        controlText);

    const GridInventory &externalInventory =
        gameSession_.world().containerInventory();

    const InventoryGridLayout externalLayout =
        inventoryGridLayout(
            InventoryContainerId::External);

    const float externalGridX =
        externalLayout.gridX();
    const float externalGridY =
        externalLayout.gridY();
    const float externalGridWidth =
        static_cast<float>(externalInventory.width()) *
        externalLayout.cellSize();
    const float externalGridHeight =
        static_cast<float>(externalInventory.height()) *
        externalLayout.cellSize();
    const float externalPanelWidth =
        externalGridWidth +
        kInventoryPanelPadding * 2.0F;
    const float externalPanelHeight =
        externalGridHeight +
        kInventoryPanelPadding * 2.0F +
        kInventoryHeaderHeight;
    const float externalPanelX =
        externalGridX - kInventoryPanelPadding;
    const float externalPanelY =
        externalGridY -
        kInventoryPanelPadding -
        kInventoryHeaderHeight;

    if (inventoryOverlayState_.showsExternalContainer())
    {
    const SDL_FRect externalPanelRect{
        externalPanelX,
        externalPanelY,
        externalPanelWidth,
        externalPanelHeight};
    const SDL_FRect externalGridRect{
        externalGridX,
        externalGridY,
        externalGridWidth,
        externalGridHeight};

    SDL_SetRenderDrawColor(
        renderer_,
        12,
        16,
        20,
        225);
    SDL_RenderFillRect(renderer_, &externalPanelRect);

    SDL_SetRenderDrawColor(
        renderer_,
        28,
        34,
        40,
        245);
    SDL_RenderFillRect(renderer_, &externalGridRect);

    for (const PlacedItem &placed :
         externalInventory.placedItems())
    {
        const ItemDefinition &definition =
            itemDefinition(placed.item.definitionId());
        const Texture &texture =
            inventoryItemTextures_[
                static_cast<std::size_t>(definition.id)];

        if (!texture.valid())
        {
            continue;
        }

        const InventoryFootprint footprint =
            inventoryFootprint(
                definition,
                placed.item.orientation());

        const SDL_FRect destination{
            externalGridX +
                static_cast<float>(placed.origin.x) *
                    kInventoryCellSize,
            externalGridY +
                static_cast<float>(placed.origin.y) *
                    kInventoryCellSize,
            static_cast<float>(footprint.width) *
                kInventoryCellSize,
            static_cast<float>(footprint.height) *
                kInventoryCellSize};

        renderOrientedTexture(
            renderer_,
            texture.get(),
            destination,
            static_cast<float>(definition.inventoryWidthCells) *
                kInventoryCellSize,
            static_cast<float>(definition.inventoryHeightCells) *
                kInventoryCellSize,
            placed.item.orientation());

        renderItemQuantityBadge(
            renderer_,
            destination,
            placed.item.quantity());
    }

    renderInventoryPointerFeedback(
        InventoryContainerId::External,
        externalLayout);

    SDL_SetRenderDrawColor(
        renderer_,
        105,
        116,
        126,
        220);

    for (int column = 0;
         column <= externalInventory.width();
         ++column)
    {
        const float x =
            externalGridX +
            static_cast<float>(column) *
                kInventoryCellSize;
        SDL_RenderLine(
            renderer_,
            x,
            externalGridY,
            x,
            externalGridY + externalGridHeight);
    }

    for (int row = 0;
         row <= externalInventory.height();
         ++row)
    {
        const float y =
            externalGridY +
            static_cast<float>(row) *
                kInventoryCellSize;
        SDL_RenderLine(
            renderer_,
            externalGridX,
            y,
            externalGridX + externalGridWidth,
            y);
    }

    SDL_SetRenderDrawColor(
        renderer_,
        180,
        190,
        200,
        255);
    SDL_RenderRect(renderer_, &externalPanelRect);

    SDL_SetRenderDrawColor(
        renderer_,
        220,
        225,
        230,
        255);
    uiTextRenderer_.render(
        renderer_,
        externalPanelX + kInventoryPanelPadding,
        externalPanelY + kInventoryPanelPadding,
        "CONTAINER");

    const std::string externalCountText =
        fmt::format(
            "{} item(s)",
            externalInventory.placedItems().size());
    uiTextRenderer_.render(
        renderer_,
        externalPanelX + externalPanelWidth - 100.0F,
        externalPanelY + kInventoryPanelPadding,
        externalCountText.c_str());
    }

    const std::optional<InventoryItemSelection> selected =
        inventoryInteraction_.selectedItem();

    const SDL_FRect dropZone = inventoryDropZone();
    const bool draggingPlayerItem =
        inventoryInteraction_.pointerPhase() ==
            InventoryPointerPhase::Dragging &&
        selected.has_value() &&
        selected->container == InventoryContainerId::Player;
    const bool draggingExternalItem =
        inventoryInteraction_.pointerPhase() ==
            InventoryPointerPhase::Dragging &&
        selected.has_value() &&
        selected->container == InventoryContainerId::External;
    const bool dropZoneHovered =
        inventoryInteraction_.pointerOverDropZone();

    if (dropZoneHovered && draggingPlayerItem)
    {
        SDL_SetRenderDrawColor(renderer_, 35, 105, 58, 230);
    }
    else if (dropZoneHovered && draggingExternalItem)
    {
        SDL_SetRenderDrawColor(renderer_, 115, 42, 42, 230);
    }
    else
    {
        SDL_SetRenderDrawColor(renderer_, 30, 36, 42, 88);
    }

    SDL_RenderFillRect(renderer_, &dropZone);

    SDL_SetRenderDrawColor(
        renderer_,
        dropZoneHovered && draggingPlayerItem ? 125 : 160,
        dropZoneHovered && draggingPlayerItem ? 245 : 170,
        dropZoneHovered && draggingPlayerItem ? 155 : 180,
        255);
    SDL_RenderRect(renderer_, &dropZone);

    SDL_SetRenderDrawColor(renderer_, 230, 230, 230, 255);
    uiTextRenderer_.render(
        renderer_,
        dropZone.x + 28.0F,
        dropZone.y + 326.0F,
        "DROP");
    uiTextRenderer_.render(
        renderer_,
        dropZone.x + 20.0F,
        dropZone.y + 344.0F,
        "PLAYER");
    uiTextRenderer_.render(
        renderer_,
        dropZone.x + 32.0F,
        dropZone.y + 362.0F,
        "ONLY");

    // Draw the destination footprint first and the smooth source ghost last.
    // Keeping both above the panels and drop zone prevents cross-container
    // drags from being obscured by later UI layers.
    if (!inventoryOverlayState_.showsExternalContainer())
    {
        renderInventoryPlacementPreview(
            inventory,
            InventoryContainerId::Player,
            layout);
    }
    else if (selected.has_value() &&
             selected->container == InventoryContainerId::External)
    {
        renderInventoryPlacementPreview(
            inventory,
            InventoryContainerId::Player,
            layout);
        renderInventoryPlacementPreview(
            externalInventory,
            InventoryContainerId::External,
            externalLayout);
    }
    else
    {
        renderInventoryPlacementPreview(
            externalInventory,
            InventoryContainerId::External,
            externalLayout);
        renderInventoryPlacementPreview(
            inventory,
            InventoryContainerId::Player,
            layout);
    }

    SDL_SetRenderDrawBlendMode(
        renderer_,
        SDL_BLENDMODE_NONE);
}

void App::renderStashOverlay()
{
    if (gameSession_.world().isAlphaRaidWorld() &&
        gameFlow_.state() == GameFlowState::RaidResult)
    {
        renderRaidResult();
        return;
    }

    const GridInventory &stashInventory =
        gameSession_.stash().inventory();
    const float gridWidth =
        static_cast<float>(stashInventory.width()) *
        kStashCellSize;
    const float gridHeight =
        static_cast<float>(stashInventory.height()) *
        kStashCellSize;
    const SDL_FRect panel{
        kStashPanelX,
        kStashPanelY,
        kStashPanelWidth,
        kStashPanelHeight};
    const SDL_FRect grid{
        kStashGridX,
        kStashGridY,
        gridWidth,
        gridHeight};

    const bool extracted =
        gameSession_.settlement().state() ==
        RaidSettlementState::Extracted;
    const bool baseScreen =
        gameFlow_.state() == GameFlowState::Base;

    SDL_SetRenderDrawBlendMode(
        renderer_,
        SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(
        renderer_,
        baseScreen ? 18 : extracted ? 14 : 36,
        baseScreen ? 31 : extracted ? 45 : 20,
        baseScreen ? 38 : extracted ? 31 : 22,
        238);
    SDL_RenderFillRect(renderer_, &panel);

    SDL_SetRenderDrawColor(renderer_, 24, 30, 34, 248);
    SDL_RenderFillRect(renderer_, &grid);

    for (const PlacedItem &placed :
         stashInventory.placedItems())
    {
        const ItemDefinition &definition =
            itemDefinition(
                placed.item.definitionId());
        const Texture &texture =
            inventoryItemTextures_[
                static_cast<std::size_t>(
                    definition.id)];

        if (!texture.valid())
        {
            continue;
        }

        const InventoryFootprint footprint =
            inventoryFootprint(
                definition,
                placed.item.orientation());
        const SDL_FRect destination{
            kStashGridX +
                static_cast<float>(placed.origin.x) *
                    kStashCellSize,
            kStashGridY +
                static_cast<float>(placed.origin.y) *
                    kStashCellSize,
            static_cast<float>(footprint.width) *
                kStashCellSize,
            static_cast<float>(footprint.height) *
                kStashCellSize};

        renderOrientedTexture(
            renderer_,
            texture.get(),
            destination,
            static_cast<float>(
                definition.inventoryWidthCells) *
                kStashCellSize,
            static_cast<float>(
                definition.inventoryHeightCells) *
                kStashCellSize,
            placed.item.orientation());

        renderItemQuantityBadge(
            renderer_,
            destination,
            placed.item.quantity());
    }

    SDL_SetRenderDrawColor(renderer_, 91, 105, 112, 205);

    for (int column = 0;
         column <= stashInventory.width();
         ++column)
    {
        const float x =
            kStashGridX +
            static_cast<float>(column) *
                kStashCellSize;
        SDL_RenderLine(
            renderer_,
            x,
            kStashGridY,
            x,
            kStashGridY + gridHeight);
    }

    for (int row = 0;
         row <= stashInventory.height();
         ++row)
    {
        const float y =
            kStashGridY +
            static_cast<float>(row) *
                kStashCellSize;
        SDL_RenderLine(
            renderer_,
            kStashGridX,
            y,
            kStashGridX + gridWidth,
            y);
    }

    SDL_SetRenderDrawColor(
        renderer_,
        baseScreen ? 105 : extracted ? 125 : 215,
        baseScreen ? 170 : extracted ? 235 : 110,
        baseScreen ? 205 : extracted ? 155 : 110,
        255);
    SDL_RenderRect(renderer_, &panel);
    SDL_RenderRect(renderer_, &grid);

    SDL_SetRenderDrawColor(renderer_, 225, 230, 232, 255);
    uiTextRenderer_.render(
        renderer_,
        kStashPanelX + 18.0F,
        kStashPanelY + 16.0F,
        baseScreen
            ? "BASE STASH - READ ONLY"
            : "STASH - READ ONLY");

    const std::string countText =
        fmt::format(
            "{} STACKS / {} UNITS",
            gameSession_.stash().stackCount(),
            gameSession_.stash().unitCount());
    uiTextRenderer_.render(
        renderer_,
        kStashPanelX + 282.0F,
        kStashPanelY + 16.0F,
        countText.c_str());

    SDL_SetRenderDrawBlendMode(
        renderer_,
        SDL_BLENDMODE_NONE);
}

void App::renderBackground(bool drawOutdoorDetails, bool terrainOnly,
                           std::optional<Rect> worldView, bool useVisibilityField)
{
    if (const auto preset = gameSession_.developerLightingPreset())
    {
        const Vec2 size = gameSession_.world().raidSpaceWorldSize();
        const SDL_FRect floor{0, 0, size.x, size.y};
        SDL_SetRenderDrawColor(renderer_, 107, 108, 102, 255);
        SDL_RenderFillRect(renderer_, &floor);
        if (drawOutdoorDetails)
        {
            using Material = FrontierSurfaceArt::SampleMaterial;
            frontierSurfaceArt_.drawMaterialSample(renderer_, Material::Concrete, floor);
            if (*preset != DeveloperLightingPreset::DarkRoom && *preset != DeveloperLightingPreset::SmokeRoom)
            {
                const SDL_FRect verge{0, 0, size.x, size.y * 0.25F};
                frontierSurfaceArt_.drawMaterialSample(renderer_, Material::Grass, verge);
            }
        }
        if (*preset==DeveloperLightingPreset::FourEffects) {
            for (const auto &lane:{kDeveloperWaterLane,kDeveloperMudLane}) {
                const bool water=lane.position.y==kDeveloperWaterLane.position.y;
                const SDL_FRect patch{lane.position.x,lane.position.y,lane.size.x,lane.size.y};
                SDL_SetRenderDrawColor(renderer_,water?61:106,water?89:86,water?94:61,255);
                SDL_RenderFillRect(renderer_,&patch);
                if (!terrainOnly) uiFinalWorldLabel(renderer_,uiTextRenderer_,patch.x+5,patch.y+5,water?"积水":"湿泥");
            }
            if (!terrainOnly) {
                uiFinalWorldLabel(renderer_,uiTextRenderer_,860,407,"金属货架");
                uiFinalWorldLabel(renderer_,uiTextRenderer_,860,672,"木托盘");
            }
        }
        return;
    }
    if (gameSession_.developerRangeActive())
    {
        SDL_SetRenderDrawColor(renderer_, 24, 31, 33, 255);
        SDL_RenderClear(renderer_);
        SDL_SetRenderDrawColor(renderer_, 48, 62, 65, 255);
        for (float x = 0; x <= kDeveloperRangeSize.x; x += 100)
            SDL_RenderLine(renderer_, x, 0, x, kDeveloperRangeSize.y);
        for (float y = 0; y <= kDeveloperRangeSize.y; y += 100)
            SDL_RenderLine(renderer_, 0, y, kDeveloperRangeSize.x, y);
        for (std::size_t i = 0; i < kDeveloperRangePads.size(); ++i)
        {
            const auto p = kDeveloperRangePads[i];
            const SDL_FRect rect{p.x - 10, p.y - 10, 240, 160};
            SDL_SetRenderDrawColor(renderer_, 193, 151, 79, 255);
            SDL_RenderRect(renderer_, &rect);
            if (!terrainOnly && (!useVisibilityField || raidVisibilityV6_.visiblePoint(p)))
                uiTextRenderer_.render(renderer_, p.x, p.y - 35, fmt::format("TARGET PAD {}", i + 1).c_str());
        }
        const SDL_FRect console{kDeveloperRangeConsole.x - 40, kDeveloperRangeConsole.y - 35, 200, 110};
        SDL_SetRenderDrawColor(renderer_, 80, 181, 158, 255);
        SDL_RenderRect(renderer_, &console);
        if (!terrainOnly && (!useVisibilityField || raidVisibilityV6_.visiblePoint(kDeveloperRangeConsole)))
            uiTextRenderer_.render(renderer_, console.x, console.y - 30, "RANGE CONSOLE | F8");
        return;
    }
    if (gameSession_.world().isAlphaRaidWorld() &&
        !gameSession_.world().inOutdoorRaidSpace())
    {
        SDL_SetRenderDrawColor(renderer_, 17, 20, 18, 255);
        SDL_RenderClear(renderer_);
        const Vec2 worldSize = gameSession_.world().raidSpaceWorldSize();
        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(renderer_, 54, 59, 51, 75);
        for (float x = 0.0F; x <= worldSize.x; x += 64.0F)
        {
            SDL_RenderLine(renderer_, x, 0.0F, x, worldSize.y);
        }
        for (float y = 0.0F; y <= worldSize.y; y += 64.0F)
        {
            SDL_RenderLine(renderer_, 0.0F, y, worldSize.x, y);
        }
        const SDL_FRect room{1.0F, 1.0F,
                             worldSize.x - 2.0F, worldSize.y - 2.0F};
        SDL_SetRenderDrawColor(renderer_, 130, 119, 84, 255);
        SDL_RenderRect(renderer_, &room);
        if (!terrainOnly && gameSession_.profile().pendingRaid)
        {
            const auto &map = publishedContentRegistry().map(
                gameSession_.profile().pendingRaid->mapDefinitionId);
            const Rect bounds = worldView.value_or(Rect{raidWorldCameraOffset(),
                {static_cast<float>(kWindowWidth), static_cast<float>(kWindowHeight)}});
            const ContentRect view{bounds.position, bounds.size};
            for (const auto &sign : raidRoomSigns(map,
                     gameSession_.world().activeRaidSpaceId(), worldSize))
            {
                if (!raidSignVisible(sign.bounds, view)) continue;
                if (useVisibilityField && !raidVisibilityV6_.visibleLandmarkFace(
                        {sign.bounds.position, sign.bounds.size})) continue;
                const SDL_FRect plate{sign.bounds.position.x, sign.bounds.position.y,
                    sign.bounds.size.x, sign.bounds.size.y};
                SDL_SetRenderDrawColor(renderer_, 24, 44, 39, 220);
                SDL_RenderFillRect(renderer_, &plate);
                SDL_SetRenderDrawColor(renderer_, 176, 217, 193, 255);
                uiTextRenderer_.render(renderer_, plate.x + 5, plate.y + 5,
                    sign.displayName.c_str());
            }
        }
        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
        return;
    }
    const MapDefinition *map = &defaultV0MapDefinition();
    if (gameSession_.profile().pendingRaid.has_value())
    {
        map = &publishedContentRegistry().map(
            gameSession_.profile().pendingRaid->mapDefinitionId);
    }
    if (map->proceduralOutdoor.enabled &&
        gameSession_.world().inOutdoorRaidSpace() &&
        gameSession_.profile().pendingRaid.has_value() &&
        gameSession_.profile().pendingRaid->spatialLayout.layoutVersion >= 2U)
    {
        const SDL_FRect ground{
            map->walkableBounds.position.x,
            map->walkableBounds.position.y,
            map->walkableBounds.size.x,
            map->walkableBounds.size.y};
        SDL_SetRenderDrawColor(renderer_, 45, 49, 36, 255);
        SDL_RenderFillRect(renderer_, &ground);

        const float cellWidth = map->walkableBounds.size.x /
            static_cast<float>(map->proceduralOutdoor.columns);
        const float cellHeight = map->walkableBounds.size.y /
            static_cast<float>(map->proceduralOutdoor.rows);
        if (gameSession_.profile().pendingRaid->spatialLayout.layoutVersion >=
            3U)
        {
            if (!drawOutdoorDetails)
            {
                return;
            }
            const Rect visible = worldView.value_or(Rect{raidWorldCameraOffset(),
                {static_cast<float>(kWindowWidth), static_cast<float>(kWindowHeight)}});
            const RaidOutdoorPresentationProjection &projection =
                gameSession_.world().outdoorPresentation({visible.position, visible.size});
            for (const RaidTerrainSpan &span : projection.terrainSpans)
            {
                switch (span.kind)
                {
                case RaidTerrainKind::Grass:
                    SDL_SetRenderDrawColor(renderer_, 54, 66, 42, 255);
                    break;
                case RaidTerrainKind::Concrete:
                    SDL_SetRenderDrawColor(renderer_, 76, 75, 68, 255);
                    break;
                case RaidTerrainKind::Dirt:
                    SDL_SetRenderDrawColor(renderer_, 84, 69, 49, 255);
                    break;
                case RaidTerrainKind::Asphalt:
                    SDL_SetRenderDrawColor(renderer_, 50, 52, 50, 255);
                    break;
                case RaidTerrainKind::Puddle:
                    SDL_SetRenderDrawColor(renderer_, 48, 70, 76, 255);
                    break;
                }
                const SDL_FRect terrain{
                    map->walkableBounds.position.x +
                        span.firstColumn * cellWidth,
                    map->walkableBounds.position.y + span.row * cellHeight,
                    span.length * cellWidth + 0.5F,
                    cellHeight + 0.5F};
                SDL_RenderFillRect(renderer_, &terrain);
            }
            const auto &layout = gameSession_.profile().pendingRaid->spatialLayout;
            if (!layout.roadNetwork.empty())
            {
                const auto &raid = *gameSession_.profile().pendingRaid;
                const bool useSurfaces = raid.outdoorSurfacesV1 &&
                    raid.mapDefinitionId.value() == "map.raid.frontier_exchange";
                if (useSurfaces)
                    frontierSurfaceArt_.draw(renderer_, layout, map->walkableBounds,
                        {visible.position, visible.size}, map->proceduralOutdoor.columns,
                        map->proceduralOutdoor.rows, raid.seed);
                frontierRoadArt_.draw(renderer_, layout, map->walkableBounds,
                    {visible.position, visible.size}, useSurfaces ? &frontierSurfaceArt_ : nullptr);
            }
            else
                for (const RaidOutdoorRoadCell &road : projection.roadCells)
                {
                    const SDL_FRect roadBounds{
                        map->walkableBounds.position.x + road.column * cellWidth,
                        map->walkableBounds.position.y + road.row * cellHeight, cellWidth + 0.5F,
                        cellHeight + 0.5F};
                    if (road.kind == RaidOutdoorRoadKind::Primary)
                        SDL_SetRenderDrawColor(renderer_, 91, 91, 83, 255);
                    else if (road.kind == RaidOutdoorRoadKind::Secondary)
                        SDL_SetRenderDrawColor(renderer_, 76, 78, 72, 255);
                    else
                        SDL_SetRenderDrawColor(renderer_, 66, 69, 62, 255);
                    SDL_RenderFillRect(renderer_, &roadBounds);
                }
            SDL_SetRenderDrawColor(renderer_, 139, 127, 86, 220);
            SDL_RenderRect(renderer_, &ground);
            return;
        }
        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(renderer_, 82, 86, 62, 70);
        for (std::uint32_t column{};
             column <= map->proceduralOutdoor.columns;
             ++column)
        {
            const float x = map->walkableBounds.position.x +
                static_cast<float>(column) * cellWidth;
            SDL_RenderLine(renderer_, x, ground.y, x, ground.y + ground.h);
        }
        for (std::uint32_t row{}; row <= map->proceduralOutdoor.rows; ++row)
        {
            const float y = map->walkableBounds.position.y +
                static_cast<float>(row) * cellHeight;
            SDL_RenderLine(renderer_, ground.x, y, ground.x + ground.w, y);
        }
        for (const RaidOutdoorRoadCell &road :
             gameSession_.profile().pendingRaid->spatialLayout.roadCells)
        {
            const SDL_FRect roadBounds{
                map->walkableBounds.position.x + road.column * cellWidth + 2.0F,
                map->walkableBounds.position.y + road.row * cellHeight + 2.0F,
                cellWidth - 4.0F,
                cellHeight - 4.0F};
            if (road.kind == RaidOutdoorRoadKind::Primary)
            {
                SDL_SetRenderDrawColor(renderer_, 104, 103, 90, 255);
            }
            else if (road.kind == RaidOutdoorRoadKind::Secondary)
            {
                SDL_SetRenderDrawColor(renderer_, 88, 89, 77, 255);
            }
            else
            {
                SDL_SetRenderDrawColor(renderer_, 73, 75, 65, 255);
            }
            SDL_RenderFillRect(renderer_, &roadBounds);
            SDL_SetRenderDrawColor(renderer_, 133, 126, 96, 150);
            SDL_RenderRect(renderer_, &roadBounds);
        }
        SDL_SetRenderDrawColor(renderer_, 139, 127, 86, 220);
        SDL_RenderRect(renderer_, &ground);
        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
        return;
    }
    SDL_SetTextureColorMod(
        backgroundTexture_.get(),
        map->backgroundTint.red,
        map->backgroundTint.green,
        map->backgroundTint.blue);
    SDL_RenderTexture(renderer_, backgroundTexture_.get(), nullptr, nullptr);
}

SDL_FRect App::worldLabelBounds(float x, float y, std::string_view label)
{
    const bool inBase = gameFlow_.state() == GameFlowState::Base;
    const Vec2 position = inBase ? gameFlow_.baseWorld().playerPosition()
                                : gameSession_.world().player().position();
    const Vec2 bodySize = inBase ? gameFlow_.baseWorld().playerSize()
                                : Vec2{gameSession_.world().player().size(),
                                       gameSession_.world().player().size()};
    const SDL_FRect avatar = playerAvatarBounds(position, bodySize);
    const Vec2 camera = inBase ? baseWorldCameraOffset() : raidWorldCameraOffset();
    const float zoom = inBase ? baseConstructionZoom() : 1.0F;
    const Vec2 shake = raidWorldScreenShakePixels();
    SDL_FRect visible{camera.x - shake.x / zoom, camera.y - shake.y / zoom,
        kWindowWidth / zoom, kWindowHeight / zoom};
    if (const auto *projection = visibleWeaponOpticView())
    {
        const auto bounds = projection->worldBounds();
        visible = {bounds.position.x, bounds.position.y, bounds.size.x, bounds.size.y};
    }
    const auto localized = localizeUiText(uiTextRenderer_.language(), label);
    const float width = std::clamp(uiTextRenderer_.measure(localized, 12), 24.0F, 280.0F);
    const auto observed = [&](const SDL_FRect &bounds) {
        if (inBase || !gameSession_.world().isAlphaRaidWorld()) return true;
        // Consume the existing cached observation. A moved label must remain
        // inside the original information-layer geometry; never remove its mask.
        const std::array<Vec2, 5> points{{
            {bounds.x + 1, bounds.y + 1},
            {bounds.x + bounds.w - 1, bounds.y + 1},
            {bounds.x + 1, bounds.y + bounds.h - 1},
            {bounds.x + bounds.w - 1, bounds.y + bounds.h - 1},
            {bounds.x + bounds.w * 0.5F, bounds.y + bounds.h * 0.5F}}};
        return std::all_of(points.begin(), points.end(), [&](Vec2 point) {
            return gameSession_.world().raidBoundsObservable({point, {0.25F, 0.25F}});
        });
    };
    return uiFinalWorldLabelBounds({x, y, width, 18}, avatar, visible, observed);
}

void App::renderWorldLabel(float x, float y, std::string_view label)
{
    const auto bounds = worldLabelBounds(x, y, label);
    if (deferWorldLabels_) {
        deferredWorldLabels_.push_back({{bounds.x, bounds.y}, std::string{label}});
        return;
    }
    uiFinalWorldLabel(renderer_, uiTextRenderer_, bounds.x, bounds.y, label);
}

void App::renderExtractionPoint()
{
    if (!gameSession_.world().inOutdoorRaidSpace())
    {
        return;
    }
    const RaidSession &raidSession =
        gameSession_.world().raidSession();
    const bool extracted =
        raidSession.state() ==
        RaidSessionState::Extracted;

    SDL_SetRenderDrawBlendMode(
        renderer_,
        SDL_BLENDMODE_BLEND);

    const auto renderZone =
        [&](const ExtractionPoint &point,
            RaidExtractionRoute route,
            bool open,
            const char *label,
            bool signal,
            const char *closedLabel)
    {
        const Rect &bounds = point.bounds();
        const SDL_FRect zone{
            bounds.position.x,
            bounds.position.y,
            bounds.size.x,
            bounds.size.y};
        const bool active =
            raidSession.extractionRoute() == route &&
            (raidSession.state() == RaidSessionState::Extracting || extracted);

        if (!open && !active)
        {
            SDL_SetRenderDrawColor(renderer_, 72, 30, 30, 54);
            SDL_RenderFillRect(renderer_, &zone);
            SDL_SetRenderDrawColor(renderer_, 138, 68, 68, 180);
            SDL_RenderRect(renderer_, &zone);
            renderWorldLabel(zone.x + 18.0F,
                zone.y - 22.0F,
                closedLabel);
            return;
        }

        SDL_SetRenderDrawColor(
            renderer_,
            signal ? 145 : 25,
            signal ? 94 : (active ? 155 : 92),
            signal ? 28 : 62,
            active ? 128 : 82);
        SDL_RenderFillRect(renderer_, &zone);
        SDL_SetRenderDrawColor(
            renderer_,
            signal ? 255 : (active ? 132 : 88),
            signal ? 196 : (active ? 245 : 188),
            signal ? 88 : (active ? 158 : 112),
            255);
        SDL_RenderRect(renderer_, &zone);
        renderWorldLabel(zone.x + 18.0F,
            zone.y - 22.0F,
            label);

        if (!active)
        {
            return;
        }

        const float progress = raidSession.extractionProgress();
        const SDL_FRect progressTrack{
            zone.x + 12.0F,
            zone.y + zone.h - 24.0F,
            zone.w - 24.0F,
            10.0F};
        SDL_SetRenderDrawColor(
            renderer_,
            10,
            30,
            18,
            190);
        SDL_RenderFillRect(
            renderer_,
            &progressTrack);

        const SDL_FRect progressFill{
            progressTrack.x,
            progressTrack.y,
            progressTrack.w * progress,
            progressTrack.h};

        SDL_SetRenderDrawColor(
            renderer_,
            signal ? 255 : 126,
            signal ? 202 : 235,
            signal ? 98 : 154,
            240);
        SDL_RenderFillRect(renderer_, &progressFill);

        const float timeRemaining =
            std::max(
                0.0F,
                raidSession.extractionDuration() -
                    raidSession.extractionTimeElapsed());

        const std::string extractionPrompt =
            extracted
                ? "EXTRACTED"
                : fmt::format(
                      fmt::runtime(uiTextRenderer_.language() == UiLanguage::SimplifiedChinese
                          ? "保持位置 {:.1f}秒" : "HOLD POSITION {:.1f}s"),
                      timeRemaining);

        renderWorldLabel(zone.x + 22.0F,
            zone.y + 48.0F,
            extractionPrompt.c_str());
    };

    renderZone(
        gameSession_.world().extractionPoint(),
        RaidExtractionRoute::Normal,
        raidSession.normalExtractionOpen() ||
            raidSession.normalExtractionGraceActive(),
        raidSession.normalExtractionGraceActive()
            ? "NORMAL - GRACE"
            : "NORMAL EXTRACTION",
        false,
        "EXTRACTION CLOSED");

    if (const std::optional<ExtractionPoint> &emergency =
            gameSession_.world().emergencyExtractionPoint();
        emergency.has_value())
    {
        renderZone(
            *emergency,
            RaidExtractionRoute::EmergencySignal,
            raidSession.emergencyExtractionOpen(),
            gameSession_.canCallSignalExtraction(inventoryOverlayState_.isOpen())
                ? "SIGNAL EXTRACTION | F TO CALL" : "SIGNAL EXTRACTION",
            true,
            "SIGNAL LOCKED");
    }

    if (const std::optional<ExtractionPoint> &conditional =
            gameSession_.world().conditionalExtractionPoint();
        conditional.has_value())
    {
        const bool phaseOpen = raidSession.conditionalExtractionOpen();
        if (gameSession_.raidFuelExtractionEnabled())
        {
            const Rect &bounds = conditional->bounds();
            const Vec2 camera = raidWorldCameraOffset();
            const Vec2 shake = raidWorldScreenShakePixels();
            SDL_FRect viewport{camera.x - shake.x, camera.y - shake.y, kWindowWidth, kWindowHeight};
            if (const auto *optic = visibleWeaponOpticView())
            {
                const Rect visible = optic->worldBounds();
                viewport = {visible.position.x, visible.position.y, visible.size.x, visible.size.y};
            }
            const SDL_FRect zoneAndLabel{bounds.position.x, bounds.position.y - 22.0F,
                std::max(bounds.size.x, 300.0F), bounds.size.y + 22.0F};
            if (SDL_HasRectIntersectionFloat(&viewport, &zoneAndLabel))
            {
                const bool eligible = phaseOpen && gameSession_.conditionalExtractionEligible();
                const char *status = raidFuelExitStatusText(phaseOpen, eligible);
                renderZone(*conditional, RaidExtractionRoute::Fuel, eligible, status, false, status);
            }
        }
        else
        {
            const std::uint64_t weight = gameSession_.currentRaidCarriedWeightGrams();
            const std::uint64_t limit = gameSession_.conditionalExtractionWeightLimitGrams();
            const bool eligible = gameSession_.conditionalExtractionEligible();
            const std::string label = fmt::format(
                "LIGHT EXIT {:.1f}/{:.1f} KG",
                static_cast<double>(weight) / 1000.0,
                static_cast<double>(limit) / 1000.0);
            const std::string closedLabel = phaseOpen
                ? fmt::format(
                      "TOO HEAVY {:.1f}/{:.1f} KG",
                      static_cast<double>(weight) / 1000.0,
                      static_cast<double>(limit) / 1000.0)
                : "LIGHT EXTRACTION LOCKED";
            renderZone(*conditional, RaidExtractionRoute::EmergencyConditional,
                phaseOpen && eligible, label.c_str(), false, closedLabel.c_str());
        }
    }

    if (const auto &credential = gameSession_.world().credentialExtractionPoint(); credential)
    {
        const bool unlocked = gameSession_.world().credentialExtractionUnlocked();
        renderZone(*credential, RaidExtractionRoute::Credential,
            unlocked && raidSession.credentialExtractionOpen(),
            "CREDENTIAL EXIT | 6s", false,
            unlocked ? "CREDENTIAL EXIT | WAIT FOR HIGH RISK" : "CREDENTIAL EXIT | PERMISSION REQUIRED");
    }

    const bool highRisk = raidSession.phase() == RaidPhase::HighRisk;
    if (const auto &resourceArea =
            gameSession_.world().highRiskAdvancedResourceArea();
        resourceArea.has_value())
    {
        const SDL_FRect zone{resourceArea->position.x,
                             resourceArea->position.y,
                             resourceArea->size.x,
                             resourceArea->size.y};
        SDL_SetRenderDrawColor(renderer_,
                               highRisk ? 132 : 48,
                               highRisk ? 98 : 38,
                               highRisk ? 24 : 34,
                               highRisk ? 62 : 72);
        SDL_RenderFillRect(renderer_, &zone);
        SDL_SetRenderDrawColor(renderer_,
                               highRisk ? 244 : 126,
                               highRisk ? 190 : 72,
                               highRisk ? 68 : 72,
                               220);
        SDL_RenderRect(renderer_, &zone);
        renderWorldLabel(zone.x + 12.0F,
                            zone.y + 12.0F,
                            highRisk ? "ADVANCED RESOURCE OPEN"
                                     : "ADVANCED RESOURCE LOCKED");
    }

    if (const auto &controlPoint = gameSession_.world().highRiskControlPoint();
        controlPoint.has_value())
    {
        const SDL_FRect control{controlPoint->position.x,
                                controlPoint->position.y,
                                controlPoint->size.x,
                                controlPoint->size.y};
        const bool inRange =
            gameSession_.world().highRiskControlInteractionInRange();
        SDL_SetRenderDrawColor(renderer_,
                               highRisk ? 80 : (inRange ? 168 : 106),
                               highRisk ? 54 : (inRange ? 112 : 72),
                               highRisk ? 42 : 28,
                               150);
        SDL_RenderFillRect(renderer_, &control);
        SDL_SetRenderDrawColor(renderer_,
                               highRisk ? 150 : 255,
                               highRisk ? 104 : 176,
                               highRisk ? 80 : 68,
                               255);
        SDL_RenderRect(renderer_, &control);
        renderWorldLabel(control.x + 6.0F,
            control.y + 8.0F,
            highRisk ? "HIGH RISK ACTIVE"
                     : (inRange ? "HOLD F: TRIGGER" : "HIGH RISK CONTROL"));

        const float progress = gameSession_.world().highRiskControlProgress();
        if (!highRisk && progress > 0.0F)
        {
            const SDL_FRect track{control.x + 6.0F,
                                  control.y + control.h - 16.0F,
                                  control.w - 12.0F,
                                  8.0F};
            SDL_SetRenderDrawColor(renderer_, 32, 20, 16, 220);
            SDL_RenderFillRect(renderer_, &track);
            const SDL_FRect fill{track.x, track.y, track.w * progress, track.h};
            SDL_SetRenderDrawColor(renderer_, 255, 176, 68, 245);
            SDL_RenderFillRect(renderer_, &fill);
            const std::string remaining = fmt::format(
                "{:.1f}s", gameSession_.world().highRiskControlTimeRemaining());
            renderWorldLabel(control.x + 8.0F,
                                control.y + 30.0F,
                                remaining.c_str());
        }
    }

    if (const auto escort = gameSession_.world().hospitalEscort())
    {
        renderHospitalEscortWorld(*escort);
    }
    else if (const auto &rescuePoint =
            gameSession_.world().ordinarySurvivorRescuePoint();
        rescuePoint.has_value())
    {
        const SDL_FRect rescue{
            rescuePoint->position.x,
            rescuePoint->position.y,
            rescuePoint->size.x,
            rescuePoint->size.y};
        const bool inRange =
            gameSession_.world().ordinarySurvivorRescueInteractionInRange();
        const auto plan = gameSession_.ordinarySurvivorRescuePlan();
        const bool secured = plan.has_value() && plan->alreadyCommitted;
        const auto &pending = gameSession_.profile().pendingRaid;
        const auto specialist = pending ? pending->specialistRescue : std::nullopt;
        const bool zh = uiTextRenderer_.language() == UiLanguage::SimplifiedChinese;
        SDL_SetRenderDrawColor(
            renderer_,
            secured ? 48 : (inRange ? 46 : 34),
            secured ? 112 : (inRange ? 154 : 92),
            secured ? 88 : (inRange ? 132 : 78),
            150);
        SDL_RenderFillRect(renderer_, &rescue);
        SDL_SetRenderDrawColor(
            renderer_,
            secured ? 116 : 116,
            secured ? 224 : 246,
            secured ? 174 : 206,
            255);
        SDL_RenderRect(renderer_, &rescue);
        if (specialist || (pending && pending->fireSupportReplacementSource)) {
            const auto name = !specialist ? (zh ? "火力队员继任者" : "Fire support replacement") :
                *specialist == RaidSquadRole::Support ?
                (zh ? "支援干员" : "Field medic") : (zh ? "狙击干员" : "Scout sniper");
            renderWorldLabel(rescue.x + 7.0F, rescue.y + 7.0F, fmt::format("{}{}",
                secured ? (zh ? "已接纳 · " : "Recruited · ") : inRange ? (zh ? "按住 F 营救 · " : "Hold F to rescue · ") : "", name));
        } else renderWorldLabel(rescue.x + 7.0F,
            rescue.y + 7.0F, secured
                ? "SAFE TRANSFER COMPLETE"
                : (inRange
                       ? "HOLD F: SECURE TRANSFER"
                       : "ORDINARY SURVIVOR"));

        if (plan.has_value())
        {
            const std::string population = fmt::format(
                "RESIDENTS {} -> {} | BEDS {}",
                plan->residentsBefore,
                plan->residentsAfter,
                plan->bedCapacity);
            renderWorldLabel(rescue.x + 7.0F,
                rescue.y + 29.0F,
                population.c_str());
            const std::string rations = fmt::format(
                "RATIONS {}/DAY",
                plan->dailyRationsAfter);
            renderWorldLabel(rescue.x + 7.0F,
                rescue.y + 48.0F,
                rations.c_str());
            if (plan->bedShortfallAfter > 0U)
            {
                const std::string warning = fmt::format(
                    "WARNING: BED SHORTFALL +{}",
                    plan->bedShortfallAfter);
                renderWorldLabel(rescue.x + 7.0F,
                    rescue.y + 67.0F,
                    warning.c_str());
            }
        }

        const float progress =
            gameSession_.world().ordinarySurvivorRescueProgress();
        if (!secured && progress > 0.0F)
        {
            const SDL_FRect track{
                rescue.x + 7.0F,
                rescue.y + rescue.h - 15.0F,
                rescue.w - 14.0F,
                8.0F};
            SDL_SetRenderDrawColor(renderer_, 14, 34, 28, 220);
            SDL_RenderFillRect(renderer_, &track);
            const SDL_FRect fill{
                track.x, track.y, track.w * progress, track.h};
            SDL_SetRenderDrawColor(renderer_, 116, 246, 206, 245);
            SDL_RenderFillRect(renderer_, &fill);
        }
    }

    SDL_SetRenderDrawBlendMode(
        renderer_,
        SDL_BLENDMODE_NONE);
}

void App::renderNightRendezvousWorld()
{
    const auto rendezvous = gameSession_.world().nightRendezvousView();
    if (!rendezvous || !rendezvous->visible)
        return;
    const auto &bounds = rendezvous->bounds;
    const Vec2 center{bounds.position.x + bounds.size.x * 0.5F,
                      bounds.position.y + bounds.size.y * 0.5F};
    const SDL_FRect signalMarker{center.x - 8.0F, center.y - 8.0F, 16.0F, 16.0F};
    SDL_BlendMode previous{};
    SDL_GetRenderDrawBlendMode(renderer_, &previous);
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer_, 27, 49, 52, 225);
    SDL_RenderFillRect(renderer_, &signalMarker);
    SDL_SetRenderDrawColor(renderer_, 135, 224, 205, 245);
    SDL_RenderRect(renderer_, &signalMarker);
    if (rendezvous->inRange && !rendezvous->secured)
    {
        std::array<SDL_FPoint, 25> circle{};
        for (std::size_t i = 0; i < circle.size(); ++i)
        {
            const float angle = 6.283185307F * static_cast<float>(i) / (circle.size() - 1U);
            circle[i] = {center.x + std::cos(angle) * bounds.size.x * 0.5F,
                         center.y + std::sin(angle) * bounds.size.y * 0.5F};
        }
        SDL_SetRenderDrawColor(renderer_, 135, 224, 205, 170);
        SDL_RenderLines(renderer_, circle.data(), static_cast<int>(circle.size()));
    }
    renderWorldLabel(center.x + 12.0F, center.y - 12.0F, "NIGHT RENDEZVOUS");
    SDL_SetRenderDrawBlendMode(renderer_, previous);
}

void App::renderStorageCabinet()
{
    const StorageCabinet &cabinet =
        gameSession_.world().storageCabinet();
    const Rect bounds = cabinet.bounds();

    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);

    const SDL_FRect shadow{
        bounds.position.x + 7.0F,
        bounds.position.y + 9.0F,
        bounds.size.x,
        bounds.size.y};
    SDL_SetRenderDrawColor(renderer_, 18, 13, 10, 120);
    SDL_RenderFillRect(renderer_, &shadow);

    const SDL_FRect body{
        bounds.position.x,
        bounds.position.y,
        bounds.size.x,
        bounds.size.y};
    SDL_SetRenderDrawColor(renderer_, 92, 62, 40, 255);
    SDL_RenderFillRect(renderer_, &body);

    const SDL_FRect inset{
        body.x + 8.0F,
        body.y + 10.0F,
        body.w - 16.0F,
        body.h - 20.0F};
    SDL_SetRenderDrawColor(renderer_, 54, 39, 29, 255);
    SDL_RenderFillRect(renderer_, &inset);

    SDL_SetRenderDrawColor(renderer_, 132, 91, 54, 255);
    SDL_RenderLine(
        renderer_,
        body.x + body.w / 2.0F,
        inset.y,
        body.x + body.w / 2.0F,
        inset.y + inset.h);
    SDL_RenderLine(
        renderer_,
        inset.x,
        inset.y + inset.h / 2.0F,
        inset.x + inset.w,
        inset.y + inset.h / 2.0F);

    const SDL_FRect handle{
        body.x + body.w / 2.0F - 2.0F,
        body.y + body.h / 2.0F - 8.0F,
        4.0F,
        16.0F};
    SDL_SetRenderDrawColor(renderer_, 205, 174, 92, 255);
    SDL_RenderFillRect(renderer_, &handle);

    SDL_SetRenderDrawColor(
        renderer_,
        gameSession_.world().canInteractWithContainer() ? 225 : 45,
        gameSession_.world().canInteractWithContainer() ? 205 : 32,
        gameSession_.world().canInteractWithContainer() ? 115 : 25,
        255);
    SDL_RenderRect(renderer_, &body);

    if (gameSession_.world().canInteractWithContainer() &&
        !inventoryOverlayState_.isOpen())
    {
        uiTextRenderer_.render(
            renderer_,
            body.x - 12.0F,
            body.y - 20.0F,
            cabinet.isSearched()
                ? "F: OPEN CABINET"
                : "F: SEARCH CABINET");
    }

    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
}

void App::renderShotPresentations()
{
    const auto shots = gameFlow_.state() == GameFlowState::Base
        ? gameFlow_.baseWorld().shotPresentationSnapshots() : gameSession_.world().shotPresentationSnapshots();
    SDL_SetRenderDrawBlendMode(renderer_,SDL_BLENDMODE_BLEND);
    for (const auto &shot : shots) muzzleVfx_.tracer(renderer_,shot,muzzleBlockers());
    SDL_SetRenderDrawBlendMode(renderer_,SDL_BLENDMODE_NONE);
}

Vec2 App::raidWorldCameraOffset() const noexcept
{
    if (!gameFlow_.isRaidScreen() ||
        !gameSession_.world().raidSession().isActive())
    {
        return {};
    }
    const Player &player = gameSession_.world().player();
    const Vec2 focus{
        player.position().x + player.size() * 0.5F,
        player.position().y + player.size() * 0.5F};
    return ::raidCameraOffset(
        focus,
        gameSession_.world().raidSpaceWorldSize(),
        {static_cast<float>(kWindowWidth),
         static_cast<float>(kWindowHeight)});
}

Vec2 App::baseWorldCameraOffset() const noexcept
{
    if (gameFlow_.state() != GameFlowState::Base)
        return {};
    const BaseWorld &world = gameFlow_.baseWorld();
    const Vec2 position = world.playerPosition();
    const Vec2 size = world.playerSize();
    const Vec2 viewport = baseBuildViewportWorldSize();
    if (baseBuildCamera_.active())
        return baseBuildCamera_.offset(world.worldSize(), viewport);
    return ::raidCameraOffset(
        {position.x + size.x * 0.5F, position.y + size.y * 0.5F},
        world.worldSize(),
        viewport);
}

float App::baseConstructionZoom() const noexcept
{
    if (!baseConstructionPanelOpen_ && !basePlacementState_.has_value() &&
        !baseFixedFacilityPlacementState_.has_value())
        return 1.0F;
    constexpr std::array<float, 5U> zoomLevels{
        0.60F, 0.75F, 1.00F, 1.25F, 1.50F};
    return zoomLevels[std::min(
        baseConstructionZoomIndex_, zoomLevels.size() - 1U)];
}

Vec2 App::baseScreenToWorld(Vec2 screenPosition) const noexcept
{
    const float zoom = baseConstructionZoom();
    const Vec2 camera = baseWorldCameraOffset();
    return baseBuildScreenToWorld(
        screenPosition,
        camera,
        zoom,
        raidWorldScreenShakePixels());
}

Vec2 App::baseBuildViewportWorldSize() const noexcept
{
    const float zoom = baseConstructionZoom();
    return {
        static_cast<float>(kWindowWidth) / zoom,
        static_cast<float>(kWindowHeight) / zoom};
}

void App::activateBaseBuildCamera() noexcept
{
    if (gameFlow_.state() != GameFlowState::Base ||
        baseBuildCamera_.active())
    {
        return;
    }
    const BaseWorld &world = gameFlow_.baseWorld();
    const Vec2 position = world.playerPosition();
    const Vec2 size = world.playerSize();
    baseBuildCamera_.activate(
        {position.x + size.x * 0.5F,
         position.y + size.y * 0.5F},
        world.worldSize(),
        baseBuildViewportWorldSize());
}

void App::focusBaseFixedFacility(BaseFacilityKind facility) noexcept
{
    if (gameFlow_.state() != GameFlowState::Base)
        return;
    const BaseWorld &world = gameFlow_.baseWorld();
    const auto found = std::find_if(
        world.facilities().begin(), world.facilities().end(),
        [facility](const BaseFacility &candidate)
        {
            return candidate.kind == facility;
        });
    if (found == world.facilities().end())
        return;
    const BaseFacilityAccessGeometry access =
        baseFacilityAccessGeometry(*found);
    baseBuildCamera_.activate(
        access.entrancePoint,
        world.worldSize(),
        baseBuildViewportWorldSize());
}

void App::deactivateBaseBuildCamera() noexcept
{
    fortificationBuildUi_ = {};
    baseBuildCamera_.deactivate();
}

bool App::updateBaseBuildCameraKeyboard(float deltaTime) noexcept
{
    Vec2 direction{};
    direction.x += input_.isActionPressed(GameAction::MoveRight) ? 1.0F : 0.0F;
    direction.x -= input_.isActionPressed(GameAction::MoveLeft) ? 1.0F : 0.0F;
    direction.y += input_.isActionPressed(GameAction::MoveDown) ? 1.0F : 0.0F;
    direction.y -= input_.isActionPressed(GameAction::MoveUp) ? 1.0F : 0.0F;
    return baseBuildCamera_.panKeyboard(
        direction,
        deltaTime,
        kBaseBuildCameraPanSpeed,
        baseConstructionZoom(),
        gameFlow_.baseWorld().worldSize(),
        baseBuildViewportWorldSize());
}

Vec2 App::raidWorldScreenShakePixels() const noexcept
{
    const Vec2 normalized = gameFlow_.state() == GameFlowState::Base
        ? gameFlow_.baseWorld().normalizedShotScreenShakeOffset()
        : gameSession_.world().normalizedShotScreenShakeOffset();
    // Deliberately below the threshold that would displace the crosshair or
    // interfere with ordinary visual reading. Only the world viewport moves.
    return Vec2{normalized.x * 1.8F, normalized.y * 1.3F};
}

void App::renderShotFeedbackPresentations()
{
    muzzleVfx_.draw(renderer_,muzzleBlockers());
    decorativeSmoke_.draw(renderer_,&playerSmokeGeometry());
}

void App::renderMuzzleLighting(float ambient, std::span<const Rect> walls, const UiRaidVisibilityV6 *visibility)
{
    // Geometry and colour are derived from the shot accepted by the simulation.
    // The world clock is shared by normal view and optics, including pause.
    for (const auto &shot : muzzleVfx_.shots()) {
        if (shot.blocked || shot.age >= .068F) continue;
        const float t = std::clamp((shot.age - .016F) / .052F, 0.F, 1.F);
        const float pulse = (1.F - t*t*(3.F - 2.F*t)) * std::lerp(.70F, .16F, std::clamp(ambient, 0.F, 1.F));
        drawUiMuzzleLight(renderer_, shot.muzzle, shot.direction, shot.scale >= 3.F ? 166.F : 124.F,
                          pulse, walls, visibility);
    }
}

std::span<const BallisticBlocker> App::muzzleBlockers() const
{
    if (gameFlow_.state()==GameFlowState::Base) return gameFlow_.baseWorld().shotVisualBlockers();
    return gameSession_.world().ballisticBlockers();
}

const RaidSpaceBlockerIndex& App::playerSmokeGeometry() const
{
    return gameFlow_.state()==GameFlowState::Base ? gameFlow_.baseWorld().playerEffectsGeometry()
                                                : gameSession_.world().raidPresentationBlockers();
}

void App::samplePlayerMuzzle(float dt)
{
    const bool base = gameFlow_.state()==GameFlowState::Base;
    const auto &home=gameFlow_.baseWorld();
    const auto &world=gameSession_.world();
    const std::string_view space=base ? std::string_view(home.siteDefinitionId()) : world.activeRaidSpaceId().value();
    if (space!=muzzleSpace_) {
        muzzleVfx_.clear();
        decorativeSmoke_.clear();
        explosionSmoke_.clear();
        hybridGroundFire_.clear();
        fieldPixelEffects_.clear();
        muzzleSpace_=space;
    }
    // Base scenes render their outside yard. Raid interiors use still air.
    const float sceneWind = (base || world.inOutdoorRaidSpace()) ? 15.F : 0.F;
    const float smokeWind = !base && lightingConsoleEnabled_ && gameSession_.developerLightingPreset()
        ? lightingConsoleSmokeWind_.value_or(sceneWind) : sceneWind;
    const auto& smokeGeometry=playerSmokeGeometry();
    fieldPixelEffects_.advance(dt,smokeGeometry);
    muzzleVfx_.advance(dt,smokeWind,&smokeGeometry);
    explosionSmoke_.advance(dt,smokeGeometry);
    if (!base) hybridGroundFire_.advance(dt,world.raidObservation().observer);
    if (dt>0.F) {
        if (base) {
            const auto& event=home.lastGrenadeExplosion();
            if (home.grenadeExplodedLastUpdate() && event && event->landing.space==home.activeSpaceId())
                explosionSmoke_.accept(event->id,event->landing.point,smokeWind,smokeGeometry);
        } else {
            for (const auto& event : world.explosionsLastUpdate())
                if (event.space==world.activeRaidSpaceId()) {
                    explosionSmoke_.accept(event.id,event.point,smokeWind,smokeGeometry);
                    if (event.volatileBarrel) hybridGroundFire_.accept(event.id,event.point);
                }
        }
    }
    decorativeSmoke_.advance(dt,smokeWind,
        !base && lightingConsoleEnabled_ && gameSession_.developerLightingPreset()
            ? developerSmokeSockets() : DecorativeSmokeSockets{}, &smokeGeometry);
    const Vec2 position=base ? home.playerPosition() : world.player().position();
    const Vec2 size=base ? home.playerSize() : Vec2{world.player().size(),world.player().size()};
    muzzleVfx_.trackMovement(position, dt);
    const auto &pose = playerWeaponPose_.frame();
    // Compose from the authored frame each update. The kick starts *after* shot capture.
    const auto bounds = playerAvatarBounds(position, size);
    const auto recoil = muzzleVfx_.recoilOffset(pose.weaponId);
    AuthoredWeaponLayer::applyRecoil(playerWeaponDraw_, bounds, {pose.aimDirection.x, pose.aimDirection.y},
                                     recoil.backPixels, recoil.liftDegrees);
    const auto replacement=heldPlayerSprite();
    const auto muzzle=AuthoredWeaponLayer::muzzlePoint(playerAvatarBounds(position,size),
        playerWeaponDraw_,replacement ? &*replacement : nullptr);
    currentMuzzle_.reset();
    if (muzzle) currentMuzzle_=Vec2{muzzle->x,muzzle->y};
    if (dt<=0) return;
    const auto events=base ? home.shotFeedbackPresentationSnapshots() : world.shotFeedbackPresentationSnapshots();
    if (!events.empty()) {
        const auto port=replacement ? AuthoredWeaponLayer::ejectionPoint(bounds,playerWeaponDraw_,*replacement)
                                    : std::nullopt;
        const auto at=port ? Vec2{port->x,port->y} : Vec2{};
        const float height=std::clamp(bounds.y+bounds.h*61.F/64.F-at.y,11.F,69.F);
        for (const auto &event:events)
            fieldPixelEffects_.eject(event.shotId,at,event.direction,pose.motion.left,
                port && replacement ? replacement->casingLength : 0.F,height,smokeGeometry);
    }
    for (const auto &event : events) {
        // Legacy simulated worlds have no Profile weapon or held sprite.
        // Keep their own presentation origin; F8 only labels an actual held image.
        if (!currentMuzzle_ && (base || world.isAlphaRaidWorld())) continue;
        const auto *previous = muzzleVfx_.last();
        if (!event.shotId || (previous && event.shotId <= previous->id)) continue;
        WeaponRecoilStroke stroke{};
        if (const auto *asset = gameSession_.profile().assets.find(pose.weaponId)) {
            const auto &definition = publishedContentRegistry().item(asset->definitionId);
            if (definition.weaponUse)
                stroke = visualWeaponRecoil(definition.visualRecoilFamily, gameSession_.equippedWeaponUse(pose.weaponId));
        }
        muzzleVfx_.accept(event,currentMuzzle_.value_or(event.origin),
            {position.x+size.x*.5F,position.y+size.y*.5F},pose.gun==AuthoredGunKind::Rifle ? 3.F : 2.F,
            pose.weaponId,muzzleBlockers(),stroke);
    }
    for (const auto &hit : base ? home.hitResultsLastUpdate() : world.hitResultsLastUpdate()) {
        fieldPixelEffects_.impact(hit,smokeGeometry);
        muzzleVfx_.hit(hit);
    }
}

FootfallSurface App::footfallSurface(Vec2 at) const
{
    const auto contains=[](Rect r,Vec2 p) {
        return p.x>=r.position.x && p.x<r.position.x+r.size.x &&
               p.y>=r.position.y && p.y<r.position.y+r.size.y;
    };
    if (gameSession_.developerLightingPreset()==DeveloperLightingPreset::FourEffects) {
        if (contains(kDeveloperWaterLane,at)) return FootfallSurface::Water;
        if (contains(kDeveloperMudLane,at)) return FootfallSurface::Mud;
        return FootfallSurface::Dry;
    }
    const auto &world=gameSession_.world();
    const auto &pending=gameSession_.profile().pendingRaid;
    if (!pending || !world.inOutdoorRaidSpace()) return FootfallSurface::Dry;
    const auto &map=publishedContentRegistry().map(pending->mapDefinitionId);
    if (!map.proceduralOutdoor.columns || !map.proceduralOutdoor.rows) return FootfallSurface::Dry;
    const auto from=map.walkableBounds.position;
    const Vec2 cell{map.walkableBounds.size.x/map.proceduralOutdoor.columns,
                    map.walkableBounds.size.y/map.proceduralOutdoor.rows};
    const auto &local=world.outdoorPresentation({{at.x-cell.x,at.y-cell.y},{2.F*cell.x,2.F*cell.y}});
    bool dirt=false, puddleEdge=false;
    for (const auto &span:local.terrainSpans) {
        const Rect patch{{from.x+span.firstColumn*cell.x,from.y+span.row*cell.y},
                         {span.length*cell.x,cell.y}};
        if (span.kind==RaidTerrainKind::Dirt && contains(patch,at)) dirt=true;
        if (span.kind!=RaidTerrainKind::Puddle) continue;
        if (contains(patch,at)) return FootfallSurface::Water;
        const Rect edge{{patch.position.x-cell.x*.5F,patch.position.y-cell.y*.5F},
                        {patch.size.x+cell.x,patch.size.y+cell.y}};
        if (contains(edge,at)) puddleEdge=true;
    }
    return dirt && puddleEdge ? FootfallSurface::Mud : FootfallSurface::Dry;
}

void App::sampleFieldFootfall(const GameplayInput &input,float seconds)
{
    if (!(seconds>0.F)) return;
    const auto &player=gameSession_.world().player();
    const auto p=player.position();
    const auto size=player.size();
    const auto bounds=playerAvatarBounds(p,{size,size});
    if (!playerWeaponDraw_.count) return;
    std::array<FieldFootPose,2> feet;
    for (std::size_t i=0;i<feet.size();++i) {
        const auto local=playerWeaponDraw_.soles[i];
        // Pixel row 60 is the floor in the authored 64 px cell. findSole returns its lower edge.
        feet[i]={{bounds.x+local.x*bounds.w/64.F,bounds.y+local.y*bounds.h/64.F},local.y>=61.F};
    }
    fieldPixelEffects_.sampleFootfall(p,playerWeaponPose_.frame().motion,feet,seconds,
        input.moveUp||input.moveDown||input.moveLeft||input.moveRight,
        [&](Vec2 point){return footfallSurface(point);},gameSession_.world().raidPresentationBlockers());
}

void App::renderMuzzleCross(const UiWeaponOpticView *view)
{
    if (!lightingConsoleEnabled_ || !muzzleCross_) return;
    SDL_BlendMode previousBlend;
    SDL_GetRenderDrawBlendMode(renderer_, &previousBlend);
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
    const auto draw = [&](Vec2 world, bool frozen) {
        if (view && !view->includes(world)) return;
        const Vec2 point = view ? view->projection.worldToScreen(world) : world;
        const float x = std::round(point.x), y = std::round(point.y);
        if (frozen) SDL_SetRenderDrawColor(renderer_,255,184,62,255);
        else SDL_SetRenderDrawColor(renderer_,68,245,231,255);
        for (int offset=-4; offset<=4; ++offset) {
            const float delta = static_cast<float>(offset);
            const SDL_FRect a{x + delta, y + (frozen ? delta : 0.F), 1.F, 1.F};
            const SDL_FRect b{x + (frozen ? -delta : 0.F), y + delta, 1.F, 1.F};
            SDL_RenderFillRect(renderer_, &a);
            SDL_RenderFillRect(renderer_, &b);
        }
    };
    if (const auto *shot = muzzleVfx_.last()) draw(shot->muzzle, true);
    if (currentMuzzle_) draw(*currentMuzzle_, false);
    SDL_SetRenderDrawBlendMode(renderer_, previousBlend);
}

void App::renderBallisticBlockers(bool terrainOnly, std::optional<Rect> worldView, bool useVisibilityField)
{
    if (gameSession_.developerLightingPreset())
    {
        for (const auto &blocker : gameSession_.world().ballisticBlockers())
        {
            const auto &rect = blocker.bounds;
            const SDL_FRect face{rect.position.x, rect.position.y, rect.size.x, rect.size.y};
            SDL_SetRenderDrawColor(renderer_, 114, 114, 105, 255);
            SDL_RenderFillRect(renderer_, &face);
            frontierSurfaceArt_.drawMaterialSample(renderer_, FrontierSurfaceArt::SampleMaterial::Paver, face);
        }
        return;
    }
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
    if (gameSession_.world().isAlphaRaidWorld() &&
        gameSession_.world().inOutdoorRaidSpace() &&
        gameSession_.profile().pendingRaid.has_value() &&
        gameSession_.profile().pendingRaid->spatialLayout.layoutVersion >= 3U)
    {
        const Rect bounds = worldView.value_or(Rect{raidWorldCameraOffset(),
            {static_cast<float>(kWindowWidth), static_cast<float>(kWindowHeight)}});
        const ContentRect visibleWorldBounds{bounds.position, bounds.size};
        const RaidOutdoorPresentationProjection &projection =
            gameSession_.world().outdoorPresentation(visibleWorldBounds);
        const auto visible = [&visibleWorldBounds](ContentRect bounds)
        {
            return bounds.position.x <
                    visibleWorldBounds.position.x + visibleWorldBounds.size.x &&
                bounds.position.x + bounds.size.x >
                    visibleWorldBounds.position.x &&
                bounds.position.y <
                    visibleWorldBounds.position.y + visibleWorldBounds.size.y &&
                bounds.position.y + bounds.size.y >
                    visibleWorldBounds.position.y;
        };
        if (!terrainOnly)
        {
            for (const RaidResourcePointSnapshot &resourcePoint :
                 projection.resourcePoints)
            {
                if (!visible(resourcePoint.bounds))
                    continue;
                if (useVisibilityField && !raidVisibilityV6_.visibleLandmarkFace(
                        {resourcePoint.bounds.position, resourcePoint.bounds.size})) continue;
                const SDL_FRect bounds{
                    resourcePoint.bounds.position.x,
                    resourcePoint.bounds.position.y,
                    resourcePoint.bounds.size.x,
                    resourcePoint.bounds.size.y};
                if (resourcePoint.kind == RaidResourcePointKind::HighValue)
                    SDL_SetRenderDrawColor(renderer_, 218, 178, 58, 52);
                else if (resourcePoint.kind ==
                         RaidResourcePointKind::LandmarkSpecific)
                    SDL_SetRenderDrawColor(renderer_, 86, 176, 190, 48);
                else
                    SDL_SetRenderDrawColor(renderer_, 92, 158, 102, 42);
                SDL_RenderFillRect(renderer_, &bounds);
                if (resourcePoint.kind == RaidResourcePointKind::HighValue)
                    SDL_SetRenderDrawColor(renderer_, 236, 198, 80, 220);
                else if (resourcePoint.kind ==
                         RaidResourcePointKind::LandmarkSpecific)
                    SDL_SetRenderDrawColor(renderer_, 118, 214, 224, 210);
                else
                    SDL_SetRenderDrawColor(renderer_, 126, 196, 132, 190);
                SDL_RenderRect(renderer_, &bounds);
                const std::string label = resourcePoint.displayName +
                    " | RISK TIER " + std::to_string(resourcePoint.riskTier);
                uiTextRenderer_.render(
                    renderer_, bounds.x + 4.0F, bounds.y + 4.0F,
                    label.c_str());
            }
        }
        const auto &pending = *gameSession_.profile().pendingRaid;
        const bool hospitalStreets = isHospitalHybridLayoutVersion(pending.spatialLayout.layoutVersion) &&
            pending.mapDefinitionId == kHospitalFloorplanMapId;
        if (hospitalStreets && hospitalFacadeLayout_ != pending.spatialLayout.layoutHash)
        {
            hospitalFacades_.clear();
            const auto &map = publishedContentRegistry().map(pending.mapDefinitionId);
            for (const auto &parcel : inspectHospitalParcels(map, pending.spatialLayout))
                for (const auto &part : parcel.parts)
                    hospitalFacades_.emplace(part.instanceId,
                        HospitalFacade{parcel.family, part.instanceId == parcel.parts.front().instanceId});
            hospitalFacadeLayout_ = pending.spatialLayout.layoutHash;
        }
        for (const RaidOutdoorPropSnapshot &prop : projection.props)
        {
            if (!visible(prop.bounds))
                continue;
            const SDL_FRect bounds{
                prop.bounds.position.x,
                prop.bounds.position.y,
                prop.bounds.size.x,
                prop.bounds.size.y};
            switch (prop.kind)
            {
            case RaidOutdoorPropKind::Factory:
                SDL_SetRenderDrawColor(renderer_, 62, 66, 62, 242);
                break;
            case RaidOutdoorPropKind::Warehouse:
                SDL_SetRenderDrawColor(renderer_, 69, 67, 57, 242);
                break;
            case RaidOutdoorPropKind::Container:
                SDL_SetRenderDrawColor(renderer_, 91, 72, 48, 235);
                break;
            case RaidOutdoorPropKind::EngineeringEquipment:
                SDL_SetRenderDrawColor(renderer_, 112, 89, 43, 235);
                break;
            case RaidOutdoorPropKind::Car:
                SDL_SetRenderDrawColor(renderer_, 69, 78, 73, 235);
                break;
            case RaidOutdoorPropKind::Truck:
                SDL_SetRenderDrawColor(renderer_, 79, 76, 61, 235);
                break;
            case RaidOutdoorPropKind::RoadBarrier:
                SDL_SetRenderDrawColor(renderer_, 119, 103, 70, 235);
                break;
            case RaidOutdoorPropKind::Debris:
                SDL_SetRenderDrawColor(renderer_, 97, 91, 75, 160);
                break;
            }
            SDL_RenderFillRect(renderer_, &bounds);
            if (prop.collidable)
            {
                SDL_SetRenderDrawColor(renderer_, 151, 134, 92, 230);
                SDL_RenderRect(renderer_, &bounds);
            }
            const auto facade = hospitalStreets ? hospitalFacades_.find(prop.instanceId) : hospitalFacades_.end();
            if (facade != hospitalFacades_.end())
            {
                if (facade->second.mainBuilding)
                {
                    // The coloured edge faces the parcel's street entrance after rotation.
                    SDL_FRect edge = bounds;
                    const float depth = std::min(12.0F, std::min(bounds.w, bounds.h) / 5.0F);
                    switch (prop.quarterTurns)
                    {
                    case 0: edge.h = depth; break;
                    case 1: edge.x += edge.w - depth; edge.w = depth; break;
                    case 2: edge.y += edge.h - depth; edge.h = depth; break;
                    default: edge.w = depth; break;
                    }
                    const char *name = nullptr;
                    switch (facade->second.family)
                    {
                    case HospitalParcelFamily::Shopfront:
                        SDL_SetRenderDrawColor(renderer_, 119, 151, 140, 245); name = "STREET SHOP"; break;
                    case HospitalParcelFamily::Courtyard:
                        SDL_SetRenderDrawColor(renderer_, 157, 125, 101, 245); name = "COURTYARD"; break;
                    case HospitalParcelFamily::ServiceShed:
                        SDL_SetRenderDrawColor(renderer_, 148, 144, 107, 245); name = "SERVICE SHED"; break;
                    }
                    SDL_RenderFillRect(renderer_, &edge);
                    if (!terrainOnly && name && (!useVisibilityField ||
                        raidVisibilityV6_.visibleLandmarkFace({prop.bounds.position, prop.bounds.size})))
                        uiTextRenderer_.render(renderer_, bounds.x + 15.0F, bounds.y + 15.0F, name);
                }
                continue;
            }
            if (!terrainOnly && (!useVisibilityField ||
                raidVisibilityV6_.visibleLandmarkFace({prop.bounds.position, prop.bounds.size})))
            {
                SDL_SetRenderDrawColor(renderer_, 226, 218, 176, 245);
                const auto structureSign = raidLandmarkStructureSign(prop,
                    gameSession_.profile().pendingRaid->spatialLayout.landmarks);
                uiTextRenderer_.render(
                    renderer_, bounds.x + 3.0F,
                    prop.collidable ? bounds.y + 3.0F : bounds.y - 14.0F,
                    structureSign.empty() ? raidOutdoorPropLabel(prop.kind) : structureSign.data());
            }
        }
        if (!terrainOnly)
        {
            const auto blockade = gameSession_.world().roadBlockade();
            if (blockade && blockade->visible && visible(blockade->bounds) &&
                (!useVisibilityField || raidVisibilityV6_.visibleLandmarkFace(
                    {blockade->bounds.position, blockade->bounds.size})) &&
                (blockade->phase == RaidRoadBlockadePhase::Warning ||
                 blockade->phase == RaidRoadBlockadePhase::Closed))
            {
                const auto &b = blockade->bounds;
                const SDL_FRect road{b.position.x, b.position.y, b.size.x, b.size.y};
                const bool closed = blockade->phase == RaidRoadBlockadePhase::Closed;
                // A closed blocker clips the observation mask at its face.
                // Draw a narrow outside band so that face remains visible.
                if (closed)
                {
                    const SDL_FRect outside{road.x - 4.0F, road.y - 4.0F,
                        road.w + 8.0F, road.h + 8.0F};
                    SDL_SetRenderDrawColor(renderer_, 250, 186, 115, 255);
                    SDL_RenderFillRect(renderer_, &outside);
                }
                SDL_SetRenderDrawColor(renderer_, 91, 48, 33, closed ? 245 : 48);
                SDL_RenderFillRect(renderer_, &road);
                SDL_SetRenderDrawColor(renderer_, 250, 186, 115, 255);
                SDL_RenderRect(renderer_, &road);
                if (closed)
                {
                    SDL_RenderLine(renderer_, road.x, road.y, road.x + road.w, road.y + road.h);
                    SDL_RenderLine(renderer_, road.x + road.w, road.y, road.x, road.y + road.h);
                }
            }
        }
        if (!terrainOnly)
        {
            SDL_SetRenderDrawColor(renderer_, 226, 218, 176, 245);
            for (const RaidOutdoorLabelProjection &label : projection.labels)
            {
                if (useVisibilityField && !raidVisibilityV6_.visiblePoint(label.position)) continue;
                if (label.position.x < visibleWorldBounds.position.x ||
                    label.position.y < visibleWorldBounds.position.y ||
                    label.position.x > visibleWorldBounds.position.x +
                        visibleWorldBounds.size.x ||
                    label.position.y > visibleWorldBounds.position.y +
                        visibleWorldBounds.size.y)
                    continue;
                uiTextRenderer_.render(
                    renderer_, label.position.x, label.position.y,
                    label.text.c_str());
            }
        }
        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
        return;
    }
    for (const BallisticBlocker &blocker :
         gameSession_.world().ballisticBlockers())
    {
        const SDL_FRect bounds{
            blocker.bounds.position.x,
            blocker.bounds.position.y,
            blocker.bounds.size.x,
            blocker.bounds.size.y};
        SDL_SetRenderDrawColor(renderer_, 44, 48, 43, 235);
        SDL_RenderFillRect(renderer_, &bounds);
        SDL_SetRenderDrawColor(renderer_, 126, 112, 82, 255);
        SDL_RenderRect(renderer_, &bounds);

        const SDL_FRect inset{
            bounds.x + 4.0F,
            bounds.y + 4.0F,
            std::max(0.0F, bounds.w - 8.0F),
            std::max(0.0F, bounds.h - 8.0F)};
        SDL_SetRenderDrawColor(renderer_, 71, 76, 67, 220);
        SDL_RenderRect(renderer_, &inset);
    }
    const auto &world = gameSession_.world();
    if (const auto door = world.freightBreachDoorBounds())
    {
        const auto &player = world.player();
        const float playerX = player.position().x + player.size() * 0.5F;
        const bool west = playerX <= door->position.x + door->size.x * 0.5F;
        const float edgeX = west ? door->position.x - 4.0F
                                 : door->position.x + door->size.x;
        const Rect face{{edgeX, door->position.y}, {4.0F, door->size.y}};
        if (useVisibilityField ? raidVisibilityV6_.visibleLandmarkFace(face) : world.raidBoundsObservable(face))
        {
            const SDL_FRect strip{face.position.x, face.position.y, face.size.x, face.size.y};
            SDL_SetRenderDrawColor(renderer_, 191, 155, 90, 235);
            SDL_RenderFillRect(renderer_, &strip);
        }
    }
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
}

bool App::quickWheelOpen() const noexcept
{
    return medicalWheelOpen_ || throwableWheelOpen_ || magazineWheelOpen_ ||
        gameSession_.tacticalDeviceWheelOpen();
}

bool App::shouldCaptureWorldPointer() const noexcept
{
    const bool baseWorldActive = gameFlow_.state() == GameFlowState::Base &&
        !gameFlow_.activeBaseFacility().has_value() &&
        !gameSession_.baseDefenseSaveBlocked() && !gameSession_.baseDailySaveBlocked() && !baseDefenseResultVisible_ &&
        !baseSiegeWarningVisible() && !siegeWarningBlocksGameplayThisFrame_;
    const bool raidWorldActive = gameFlow_.isRaidScreen() && !raidSaveProtectionVisible() &&
        gameSession_.world().raidSession().isActive();
    return shouldCaptureRaidPointer(
        RaidPointerCaptureContext{
            raidWorldActive || baseWorldActive,
            raidWorldActive || baseWorldActive,
            inventoryOverlayState_.isOpen() ||
                fieldIntelligenceTradeUi_.open || fireSupportOrdersOpen_ ||
                basePlacementState_.has_value() ||
                baseFixedFacilityPlacementState_.has_value() ||
                baseConstructionPanelOpen_ || homeFoundingPrompt_.has_value(),
            quickWheelOpen(),
            developerWeaponPanelOpen_ || developerRangePanelOpen_,
            pauseMenu_.isOpen(),
            tacticalMapOpen_,
            windowHasInputFocus_});
}

void App::syncRaidPointerCapture() noexcept
{
    const bool wheel=quickWheelOpen() && windowHasInputFocus_ &&
        !inventoryOverlayState_.isOpen() && !pauseMenu_.isOpen() && !tacticalMapOpen_;
    if(wheelPointerCaptureActive_!=wheel) {
        wheelPointerCaptureActive_=wheel;pendingRelativeAimMotion_={};
        if(!wheel) {wheelPointerOffset_={};quickWheelPage_=0;}
        input_.suppressPrimaryPointerUntilRelease();
    }
    const bool shouldCapture = shouldCaptureWorldPointer() || wheel;
    if (shouldCapture != relativeMouseModeActive_)
    {
        const bool inRaid = gameFlow_.isRaidScreen();
        const Vec2 aim = inRaid ? gameSession_.world().weaponAimWorldPosition()
                               : gameFlow_.baseWorld().weaponAimWorldPosition();
        const auto &optic = inRaid ? gameSession_.world().weaponOpticView()
                                   : gameFlow_.baseWorld().weaponOpticView();
        const Vec2 reticle = optic ? optic->worldToScreen(aim)
            : raidWorldToScreen(aim, inRaid ? raidWorldCameraOffset() : baseWorldCameraOffset());
        if (!shouldCapture && windowHasInputFocus_ && window_ != nullptr)
        {
            pointerWorldPosition_ = Vec2{
                std::clamp(reticle.x, 0.0F, static_cast<float>(kWindowWidth - 1)),
                std::clamp(reticle.y, 0.0F, static_cast<float>(kWindowHeight - 1))};
            // SDL uses this position when relative mode ends. Warp before
            // releasing capture so its motion cannot enter world aiming.
            const auto windowPoint=windowUiViewport().toWindow(*pointerWorldPosition_);
            SDL_WarpMouseInWindow(window_, windowPoint.x, windowPoint.y);
        }
        if (SDL_SetWindowRelativeMouseMode(window_, shouldCapture))
        {
            if (shouldCapture && !worldAimPointerAnchor_)
                worldAimPointerAnchor_ = pointerWorldPosition_.value_or(reticle);
            relativeMouseModeActive_ = shouldCapture;
            pendingRelativeAimMotion_ = Vec2{};
            if (shouldCapture) input_.suppressPrimaryPointerUntilRelease();
        }
    }

    if (relativeMouseModeActive_ && !systemCursorHidden_)
    {
        if (SDL_HideCursor())
        {
            systemCursorHidden_ = true;
        }
        return;
    }

    if (!relativeMouseModeActive_ && systemCursorHidden_ && SDL_ShowCursor())
    {
        systemCursorHidden_ = false;
    }
}

void App::renderAimCrosshair()
{
    const bool inBaseWorld = gameFlow_.state() == GameFlowState::Base &&
        !gameFlow_.activeBaseFacility().has_value() &&
        !gameSession_.baseDefenseSaveBlocked() && !gameSession_.baseDailySaveBlocked() && !baseDefenseResultVisible_ &&
        !baseSiegeWarningVisible() && !siegeWarningBlocksGameplayThisFrame_;
    const bool inRaidWorld = gameFlow_.isRaidScreen() &&
        gameSession_.world().raidSession().isActive();
    if (inventoryOverlayState_.isOpen() ||
        fieldIntelligenceTradeUi_.open || fireSupportOrdersOpen_ ||
        basePlacementState_.has_value() ||
        baseFixedFacilityPlacementState_.has_value() ||
        baseConstructionPanelOpen_ ||
        quickWheelOpen() ||
        tacticalMapOpen_ ||
        developerWeaponPanelOpen_ ||
        developerRangePanelOpen_ ||
        pauseMenu_.isOpen() ||
        (!inBaseWorld && !inRaidWorld))
    {
        return;
    }

    const WeaponAccuracyProjection accuracy = inBaseWorld
        ? gameFlow_.baseWorld().weaponAccuracyProjection()
        : gameSession_.world().weaponAccuracyProjection();
    const Vec2 camera = inBaseWorld
        ? baseWorldCameraOffset() : raidWorldCameraOffset();
    const auto *optic = visibleWeaponOpticView();
    const Vec2 screenCenter = optic ? optic->worldToScreen(accuracy.center)
                                    : raidWorldToScreen(accuracy.center, camera);
    const Vec2 center{
        std::round(screenCenter.x),
        std::round(screenCenter.y)};

    const bool high = optic && optic->lensRadius > 0.0F;
    const float weight = optic ? optic->transitionWeight : 0.0F;
    const float armLength = high ? std::lerp(15.0F, 12.0F, weight) : 15.0F;
    const float ordinarySpread = std::max(10.0F, accuracy.reticleRadius);
    const float projectedSpread = optic
        ? std::lerp(ordinarySpread, std::max(4.0F, accuracy.worldRadius * optic->scale), weight)
        : ordinarySpread;
    const float feedbackRadius = std::round(projectedSpread);
    const bool armsFit = !high || feedbackRadius + armLength + 2.0F < optic->lensRadius;
    const float armsOpacity = armsFit ? 1.0F : std::max(0.0F, 1.0F - 2.0F * weight);
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
    if (accuracy.beyondEffectiveRange)
    {
        SDL_SetRenderDrawColor(renderer_, 232, 62, 52, static_cast<Uint8>(235.0F * armsOpacity));
    }
    else
    {
        SDL_SetRenderDrawColor(renderer_, 235, 240, 225, static_cast<Uint8>(220.0F * armsOpacity));
    }
    const auto drawHorizontalArm = [&](float startX, float endX)
    {
        for (const float offset : {-1.0F, 0.0F, 1.0F})
        {
            SDL_RenderLine(
                renderer_, startX, center.y + offset,
                endX, center.y + offset);
        }
    };
    const auto drawVerticalArm = [&](float startY, float endY)
    {
        for (const float offset : {-1.0F, 0.0F, 1.0F})
        {
            SDL_RenderLine(
                renderer_, center.x + offset, startY,
                center.x + offset, endY);
        }
    };
    if (armsOpacity > 0.0F)
    {
        drawHorizontalArm(
            center.x - feedbackRadius - armLength,
            center.x - feedbackRadius);
        drawHorizontalArm(
            center.x + feedbackRadius,
            center.x + feedbackRadius + armLength);
        drawVerticalArm(
            center.y - feedbackRadius - armLength,
            center.y - feedbackRadius);
        drawVerticalArm(
            center.y + feedbackRadius,
            center.y + feedbackRadius + armLength);
    }
    if (high)
    {
        SDL_SetRenderDrawColor(renderer_, 16, 23, 19, static_cast<Uint8>(210.0F * weight));
        const SDL_FRect centerShadow{center.x - 2.0F, center.y - 2.0F, 5.0F, 5.0F};
        SDL_RenderFillRect(renderer_, &centerShadow);
        SDL_SetRenderDrawColor(renderer_, 235, 240, 225, static_cast<Uint8>(235.0F * weight));
        SDL_RenderPoint(renderer_, center.x, center.y);
    }
    const HitFeedbackPresentationSnapshot hitFeedback = inBaseWorld
        ? gameFlow_.baseWorld().hitFeedbackPresentation()
        : gameSession_.world().observableHitFeedback();
    const auto feedbackSourceOnScreen = [&](const std::optional<HitFeedbackSource> &source)
    {
        if (optic)
        {
            if (!source || !makeUiWeaponOpticView(*optic, accuracy.center).includes(source->position))
                return false;
            const Rect bounds{{source->position.x - 1.0F, source->position.y - 1.0F}, {2.0F, 2.0F}};
            if (inBaseWorld)
                return gameFlow_.baseWorld().boundsObservable(bounds);
            const auto &raid = gameSession_.world();
            return !raid.isAlphaRaidWorld() || raid.raidObservation().pointVisible(source->position);
        }
        if (inBaseWorld || !gameSession_.world().lightConeObservationEnabled()) return true;
        if (!source) return false;
        const Vec2 camera=raidWorldCameraOffset();
        return source->position.x>=camera.x && source->position.y>=camera.y &&
            source->position.x<camera.x+kWindowWidth && source->position.y<camera.y+kWindowHeight;
    };
    if (hitFeedback.armorFeedbackSeconds > 0.0F && feedbackSourceOnScreen(hitFeedback.armorSource))
    {
        const char *label = hitFeedback.armorBroken ? "ENEMY ARMOR BROKEN" : "ENEMY ARMOR ABSORBED HIT";
        if (high)
        {
            const float width = optic->lensRadius;
            uiTextRenderer_.renderBox(renderer_,
                {center.x - width / 2.0F, center.y + 26.0F, width, 24.0F},
                label, {12, UiTextAlign::Center, 1});
        }
        else
            uiTextRenderer_.render(renderer_, center.x + 24, center.y + 26, label);
    }
    if (hitFeedback.remainingSeconds > 0.0F && feedbackSourceOnScreen(hitFeedback.semanticSource))
    {
        const Uint8 red = hitFeedback.semantic == HitSemantic::WeakPoint
            ? 246
            : 250;
        const Uint8 green = hitFeedback.semantic == HitSemantic::WeakPoint
            ? 92
            : 194;
        const Uint8 blue = hitFeedback.semantic == HitSemantic::WeakPoint
            ? 92
            : 72;
        SDL_SetRenderDrawColor(renderer_, red, green, blue, 245);
        constexpr float kHitMarkHalfExtent{5.0F};
        SDL_RenderLine(
            renderer_,
            center.x - kHitMarkHalfExtent,
            center.y - kHitMarkHalfExtent,
            center.x + kHitMarkHalfExtent,
            center.y + kHitMarkHalfExtent);
        SDL_RenderLine(
            renderer_,
            center.x + kHitMarkHalfExtent,
            center.y - kHitMarkHalfExtent,
            center.x - kHitMarkHalfExtent,
            center.y + kHitMarkHalfExtent);
    }
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
}

void App::openMedicalWheel()
{
    medicalWheelOptions_=quickWheelCandidates(gameSession_.profile(),publishedContentRegistry(),UiQuickWheelKind::Medical);
    medicalWheelSelectedIndex_=0;quickWheelPage_=0;wheelPointerOffset_={};
    pendingRelativeAimMotion_={};medicalWheelOpen_=true;uiMessage_.clear();
}

void App::cancelMagazineWheel()
{
    if(magazineWheelOpen_)magazineFireSuppressedUntilRelease_=input_.isActionPressed(GameAction::Fire);
    magazineWheelOpen_=false;magazineWheelOptions_.clear();magazineWheelWeapon_.reset();
    reloadGesture_.cancel(input_.isActionPressed(GameAction::Reload));
    reloadGestureWeapon_.reset();
}

void App::openMagazineWheel(AssetInstanceId weapon)
{
    if(gameSession_.playerGameplayContext().activeWeapon!=weapon)return;
    magazineWheelWeapon_=weapon;
    magazineWheelOptions_=quickWheelCandidates(gameSession_.profile(),publishedContentRegistry(),
        UiQuickWheelKind::Magazine,weapon);
    magazineWheelSelectedIndex_=0;quickWheelPage_=0;wheelPointerOffset_={};
    if(const auto preferred=selectRaidReloadMagazine(gameSession_.profile(),publishedContentRegistry(),weapon)) {
        const auto at=std::find(magazineWheelOptions_.begin(),magazineWheelOptions_.end(),*preferred);
        if(at!=magazineWheelOptions_.end())magazineWheelSelectedIndex_=static_cast<std::size_t>(at-magazineWheelOptions_.begin());
        quickWheelPage_=magazineWheelSelectedIndex_/8;
    }
    pendingRelativeAimMotion_={};magazineWheelOpen_=true;
    magazineFireSuppressedUntilRelease_=true;uiMessage_.clear();
}

void App::updateTacticalDeviceWheelInput(GameplayInput &input)
{
    const bool cancel = inventoryOverlayState_.isOpen() || tacticalMapOpen_ ||
        developerWeaponPanelBlocksGameplayThisFrame_ ||
        input_.wasActionJustPressed(GameAction::InventoryCancel) ||
        input_.wasSecondaryPointerJustPressed();
    if (cancel || input_.wasActionJustReleased(GameAction::WeaponLight)) {
        const auto sector = cancel ? std::nullopt : quickWheelSector(tacticalDeviceReleasePointer_);
        if (sector == kTacticalWheelLightSector || sector == kTacticalWheelVisionSector) {
            const auto kind = sector == kTacticalWheelLightSector
                ? TacticalDeviceKind::WeaponLight : TacticalDeviceKind::NightVision;
            const auto result = gameSession_.selectTacticalDevice(kind);
            uiMessage_ = result.succeeded ? gameSession_.persistenceMessage() : result.message;
        } else {
            gameSession_.cancelWeaponLightInput();
            if (!inventoryOverlayState_.isOpen() && !tacticalMapOpen_)
                uiMessage_ = "TACTICAL DEVICE SELECTION CANCELLED";
        }
    }
    if (input_.isSecondaryPointerPressed()) opticAimBlockedUntilRelease_ = true;
    gameSession_.cancelPlayerControlIntent();
    input_.suppressPrimaryPointerUntilRelease();
    GameplayInput wheelInput;
    wheelInput.firePhysicallyPressed = input.firePhysicallyPressed;
    wheelInput.aimWorldPosition = input.aimWorldPosition;
    wheelInput.aimViewport = input.aimViewport;
    wheelInput.aimWorldBounds = input.aimWorldBounds;
    wheelInput.aimMotionDelta = Vec2{};
    wheelInput.allowWeaponOptics = false;
    wheelInput.freezeObservationDirection = true;
    input = std::move(wheelInput);
}

void App::updatePlayerActionInput(GameplayInput &gameplayInput)
{
    if (gameSession_.tacticalDeviceWheelOpen()) {
        updateTacticalDeviceWheelInput(gameplayInput);
        return;
    }
    gameplayInput.healJustPressed=false;
    if(gameFlow_.state()==GameFlowState::Base && gameSession_.playerGameplayContext().coreBuildAvailable)
        gameplayInput.cycleFireModeJustPressed=false;
    updateRaidReloadInput(gameplayInput);
    const auto context=gameSession_.playerGameplayContext();
    if (context.available && windowHasInputFocus_ &&
        !pauseMenu_.isOpen() && !baseConstructionPanelOpen_ &&
        !basePlacementState_ && !baseFixedFacilityPlacementState_ && !gameFlow_.activeBaseFacility() &&
        !inventoryOverlayState_.isOpen() &&
        !tacticalMapOpen_ &&
        !developerWeaponPanelOpen_)
    {
        if (!throwableWheelOpen_ && !magazineWheelOpen_ && !selectedThrowable_ &&
            input_.wasActionJustPressed(GameAction::Heal) &&
            !gameSession_.playerActionState().active().has_value())
        {
            openMedicalWheel();
            gameplayInput.healJustPressed = false;
            gameplayInput.weaponSlotJustPressed.reset();
        }
        if (medicalWheelOpen_)
        {
            updateMedicalWheelSelection();
            gameplayInput.aimMotionDelta={};
            input_.suppressPrimaryPointerUntilRelease();
            gameplayInput.fireJustPressed = false;
            gameplayInput.firePressed = false;
            gameplayInput.reloadJustPressed = false;
            gameplayInput.interactJustPressed = false;
            gameplayInput.interactPressed = false;
            gameplayInput.healJustPressed = false;
            if (input_.wasActionJustPressed(GameAction::InventoryCancel))
            {
                medicalWheelOpen_ = false;
                medicalWheelOptions_.clear();
                gameplayInput.quitRaidJustPressed = false;
                uiMessage_ = "MEDICAL SELECTION CANCELLED";
            }
            else if (input_.wasActionJustReleased(GameAction::Heal))
            {
                commitMedicalWheelSelection();
            }
        }
    }
    else
    {
        medicalWheelOpen_ = false;
        medicalWheelOptions_.clear();
    }
    updateThrowableInput(gameplayInput);
    updateWeaponOpticPointerGate();
    gameplayInput.allowWeaponOptics = !opticAimBlockedUntilRelease_ && !gameplayInput.throwableModal;
    if(gameplayInput.throwableModal || medicalWheelOpen_ || inventoryOverlayState_.isOpen() || tacticalMapOpen_) {
        gameSession_.cancelPlayerControlIntent();
        gameplayInput.meleeHeavyJustPressed = gameplayInput.meleeHeavyHeld = false;
        gameplayInput.cycleFireModeJustPressed=false;gameplayInput.raidReloadIntents.clear();
        gameplayInput.reloadGestureJustPressed=false;
    }
}

void App::updateRaidReloadInput(GameplayInput &input)
{
    // All weapon activities consume the R edges through this one gesture.
    // Never let the old press shortcut start a reload alongside a long hold.
    input.reloadJustPressed=false;
    bool wheelThisFrame=magazineWheelOpen_;
    const auto suppressWheelInput=[&] {
        input.fireJustPressed=input.firePressed=false;input.interactJustPressed=input.interactPressed=false;
        input.reloadJustPressed=input.healJustPressed=input.meleeJustPressed=input.meleePressed=false;
        input.meleeHeavyJustPressed = input.meleeHeavyHeld = false;
        input.sprint=false;input.cycleFireModeJustPressed=false;input.weaponSlotJustPressed.reset();
        input.aimMotionDelta=Vec2{};input.quitRaidJustPressed=false;
        input_.suppressPrimaryPointerUntilRelease();
    };
    if(magazineFireSuppressedUntilRelease_) {
        if(input_.isActionPressed(GameAction::Fire) || input_.isPrimaryPointerPressed())
            input.fireJustPressed=input.firePressed=false;
        else magazineFireSuppressedUntilRelease_=false;
    }
    const auto context=gameSession_.playerGameplayContext();
    const bool available=context.available && windowHasInputFocus_ &&
        !inventoryOverlayState_.isOpen() && !tacticalMapOpen_ && !pauseMenu_.isOpen() &&
        !developerWeaponPanelOpen_ && !developerRangePanelOpen_ &&
        !developerWeaponPanelBlocksGameplayThisFrame_ && !medicalWheelOpen_ &&
        !throwableWheelOpen_ && !selectedThrowable_ && !baseConstructionPanelOpen_ &&
        !basePlacementState_ && !baseFixedFacilityPlacementState_ && !gameFlow_.activeBaseFacility();
    const auto weapon=context.activeWeapon;
    if(!available || !weapon) {
        cancelMagazineWheel();input.cycleFireModeJustPressed=false;input.reloadGestureJustPressed=false;
        return;
    }
    if(reloadGestureWeapon_ && reloadGestureWeapon_!=weapon)cancelMagazineWheel();
    if(input.weaponSlotJustPressed || input.meleeJustPressed || input.meleeHeavyJustPressed || input.sprint ||
        context.controlled) {
        cancelMagazineWheel();return;
    }
    if(magazineWheelOpen_)
        if(const auto sector=quickWheelSector(wheelPointerOffset_))magazineWheelSelectedIndex_=quickWheelPage_*8+*sector;
    double now=static_cast<double>(SDL_GetTicksNS())/1e9;
    for(const auto &edge:input_.reloadTransitions())now=std::max(now,edge.timeSeconds);
    const bool cancelRequested=input_.wasActionJustPressed(GameAction::InventoryCancel) ||
        input_.wasSecondaryPointerJustPressed();
    const auto emit=[&](const std::vector<RaidReloadGestureEvent> &events) {
        for(const auto &event:events) {
            if(event.kind==RaidReloadGestureKind::OpenWheel) {
                wheelThisFrame=true;
                if(cancelRequested) {cancelMagazineWheel();continue;}
                openMagazineWheel(*weapon);
                continue;
            }
            RaidReloadIntent intent;
            intent.expectedWeaponId=reloadGestureWeapon_.value_or(0);
            intent.ageSeconds=static_cast<float>(std::max(0.0,now-event.timeSeconds));
            intent.gestureId=event.gestureId;
            intent.doubleTapSeconds=event.doubleTapSeconds;
            if(event.kind==RaidReloadGestureKind::Selected) {
                if(magazineWheelOpen_ && magazineWheelSelectedIndex_<magazineWheelOptions_.size()) {
                    intent.kind=RaidReloadInputKind::Selected;
                    intent.magazineId=magazineWheelOptions_[magazineWheelSelectedIndex_];
                } else {
                    magazineWheelOpen_=false;magazineWheelOptions_.clear();magazineWheelWeapon_.reset();
                    magazineFireSuppressedUntilRelease_=input_.isActionPressed(GameAction::Fire);
                    continue;
                }
                magazineWheelOpen_=false;magazineWheelOptions_.clear();magazineWheelWeapon_.reset();
                magazineFireSuppressedUntilRelease_=input_.isActionPressed(GameAction::Fire);
            } else {
                intent.kind=event.kind==RaidReloadGestureKind::Automatic ?
                    RaidReloadInputKind::Automatic:RaidReloadInputKind::UpgradeEmergency;
                if(event.kind==RaidReloadGestureKind::Automatic && magazineWheelOpen_) {
                    magazineWheelOpen_=false;magazineWheelOptions_.clear();magazineWheelWeapon_.reset();
                }
            }
            if(input.raidReloadIntents.size()<2)input.raidReloadIntents.push_back(intent);
        }
    };
    const bool cancel=magazineWheelOpen_ && cancelRequested;
    if(cancel) {
        cancelMagazineWheel();input_.suppressPrimaryPointerUntilRelease();
        input.quitRaidJustPressed=false;input.cycleFireModeJustPressed=false;
        uiMessage_="MAGAZINE SELECTION CANCELLED";
        suppressWheelInput();
        return;
    }
    const auto &active=gameSession_.playerActionState().active();
    const bool unrelated=active && !std::holds_alternative<ReloadRaidAction>(*active) &&
        !std::holds_alternative<ChamberRaidAction>(*active);
    for(const auto &edge:input_.reloadTransitions()) {
        if(edge.pressed) {
            if(unrelated)reloadGesture_.cancel(false);
            reloadGestureWeapon_=weapon;
            emit(reloadGesture_.press(edge.timeSeconds,active.has_value() || !input.raidReloadIntents.empty()));
        } else emit(reloadGesture_.release(edge.timeSeconds));
    }
    emit(reloadGesture_.advance(now));
    if(wheelThisFrame) {
        gameSession_.cancelPlayerControlIntent();
        if(const auto sector=quickWheelSector(wheelPointerOffset_))magazineWheelSelectedIndex_=quickWheelPage_*8+*sector;
        suppressWheelInput();
    }
}

void App::updateMedicalWheelSelection()
{
    if(!medicalWheelOpen_)return;
    if(const auto sector=quickWheelSector(wheelPointerOffset_))medicalWheelSelectedIndex_=quickWheelPage_*8+*sector;
}

void App::commitMedicalWheelSelection()
{
    if (!medicalWheelOpen_ || medicalWheelSelectedIndex_ >= medicalWheelOptions_.size())
    {
        medicalWheelOpen_ = false;
        medicalWheelOptions_.clear();
        return;
    }
    const AssetInstanceId selected =
        medicalWheelOptions_[medicalWheelSelectedIndex_];
    medicalWheelOpen_ = false;
    medicalWheelOptions_.clear();
    if (gameSession_.startAlphaMedical(selected))
    {
        uiMessage_ = "MEDICAL ACTION STARTED";
    }
    else
    {
        uiMessage_ = "SELECTED MEDICAL ITEM IS NOT APPLICABLE";
    }
}

void App::renderCombatFeedback()
{
    if (playerDamageFeedbackRemaining_ <= 0.0F ||
        !gameSession_.world().raidSession().isActive())
    {
        return;
    }

    const float normalized = std::clamp(
        playerDamageFeedbackRemaining_ / 0.28F,
        0.0F,
        1.0F);
    const auto *optic = visibleWeaponOpticView();
    const float edgeOpacity = optic && optic->lensRadius > 0.0F
        ? 1.0F - optic->transitionWeight : 1.0F;
    const Uint8 alpha = static_cast<Uint8>((80.0F + normalized * 120.0F) * edgeOpacity);
    if (lastIncomingDamageReducedByArmor_)
    {
        SDL_SetRenderDrawColor(renderer_, 70, 160, 202, alpha);
    }
    else
    {
        SDL_SetRenderDrawColor(renderer_, 196, 42, 42, alpha);
    }
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
    constexpr float kEdgeThickness{14.0F};
    const SDL_FRect top{0.0F, 0.0F, 1280.0F, kEdgeThickness};
    const SDL_FRect bottom{0.0F, 720.0F - kEdgeThickness, 1280.0F, kEdgeThickness};
    const SDL_FRect left{0.0F, 0.0F, kEdgeThickness, 720.0F};
    const SDL_FRect right{1280.0F - kEdgeThickness, 0.0F, kEdgeThickness, 720.0F};
    if (alpha > 0)
    {
        SDL_RenderFillRect(renderer_, &top);
        SDL_RenderFillRect(renderer_, &bottom);
        SDL_RenderFillRect(renderer_, &left);
        SDL_RenderFillRect(renderer_, &right);
    }
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);

    if (lastIncomingDamageReducedByArmor_)
    {
        uiTextRenderer_.render(renderer_, 594.0F, 42.0F, "ARMOR HIT");
    }
}

void App::renderGroundItems()
{
    for (
        const GroundItem &groundItem :
        gameSession_.world().groundItems())
    {
        const ItemInstance &item =
            groundItem.item();

        if (!item.valid())
        {
            continue;
        }

        const ItemDefinition &definition =
            itemDefinition(
                item.definitionId());

        const std::size_t textureIndex =
            static_cast<std::size_t>(
                definition.id);

        const Texture &texture =
            worldItemTextures_[textureIndex];

        if (!texture.valid())
        {
            continue;
        }

        const Vec2 center =
            groundItem.position();

        const Vec2 renderSize =
            orientedSize(
                definition.worldRenderSize,
                item.orientation());

        SDL_FRect destination{
            center.x -
                renderSize.x / 2.0f,
            center.y -
                renderSize.y / 2.0f,
            renderSize.x,
            renderSize.y};

        renderOrientedTexture(
            renderer_,
            texture.get(),
            destination,
            definition.worldRenderSize.x,
            definition.worldRenderSize.y,
            item.orientation());

        renderItemQuantityBadge(
            renderer_,
            destination,
            item.quantity());
    }
}

std::optional<AuthoredGunSprite> App::heldPlayerSprite()
{
    const auto& pose = playerWeaponPose_.frame();
    std::optional<AuthoredGunSprite> replacement;
    if (pose.weaponId) {
        if (const auto* sprite = gunsmithArt_.sprite(renderer_, gameSession_.profile(), publishedContentRegistry(),
                                                   pose.weaponId, pose.motion.left, true)) {
            const auto grip = [&](const char* name) -> std::optional<SDL_FPoint> {
                const auto it = sprite->anchors.find(name);
                if (it == sprite->anchors.end()) return std::nullopt;
                return it->second;
            };
            replacement = AuthoredGunSprite{sprite->texture.get(), sprite->content, grip("grip_near"), grip("grip_far"),
                sprite->nativeWorldPixels, sprite->muzzleExit,grip("ejection_port"),
                sprite->casingLength};
        }
    }
    return replacement;
}

void App::renderPlayerAvatar(Vec2 position, Vec2 bodySize, PlayerMotionFrame frame, bool playerAir)
{
    const Vec2 observer{position.x+bodySize.x*.5F,position.y+bodySize.y*.5F};
    if (playerAir) renderFieldPlayerAir(observer,false);
    if (playerWeaponDraw_.count)
    {
        const auto replacement = heldPlayerSprite();
        playerWeaponLayer_.draw(renderer_, playerAvatarBounds(position, bodySize), playerWeaponDraw_,
                                replacement ? &*replacement : nullptr);
    }
    else if (playerAtlas_.valid())
    {
        const auto source = playerAtlasFrame(frame);
        const auto destination = playerAvatarBounds(position, bodySize);
        SDL_RenderTexture(renderer_, playerAtlas_.get(), &source, &destination);
    }
    if (playerAir) renderFieldPlayerAir(observer,true);
}

void App::renderFieldPlayerAir(Vec2 observer,bool foreground)
{
    const bool base=gameFlow_.state()==GameFlowState::Base;
    const bool field=!base && useRaidVisibilityV6();
    const float ambient=base ? uiTerrainAmbient(gameFlow_.baseWorld().observation().environment)
                             : raidTerrainBrightness();
    fieldPixelEffects_.drawPlayerAir(renderer_,foreground,observer,ambient,[&](Vec2 p) {
        if (base) return gameFlow_.baseWorld().boundsObservable({p,{1,1}});
        return field ? raidVisibilityV6_.visiblePoint(p)
                     : gameSession_.world().raidBoundsObservable({p,{1,1}});
    },playerSmokeGeometry());
}

void App::renderScavengerAvatar(
    Vec2 position,
    Vec2 bodySize,
    Vec2 facingDirection,
    bool moving,
    std::size_t animationFrame)
{
    const float spriteW = kScavengerSpriteWidth;
    const float spriteH = kScavengerSpriteHeight;
    // The camera is committed through an integer SDL viewport. Align the
    // player to the same pixel grid so fractional simulation positions cannot
    // make the centered avatar oscillate by one pixel against the world.
    const float spriteX = std::round(
        position.x + (bodySize.x - spriteW) / 2.0F);
    const float spriteY = std::round(
        position.y + (bodySize.y - spriteH) / 2.0F);

    SDL_FRect playerRect{
        spriteX,
        spriteY,
        spriteW,
        spriteH};
    if (!moving && facingDirection.x <= 0.0F)
    {
        SDL_RenderTexture(
            renderer_,
            scavengerIdleTexture_.get(),
            nullptr,
            &playerRect);
    }
    else
    {
        std::size_t frameIndex = moving ? animationFrame : 0U;
        if (frameIndex >= kScavengerMoveFrameCount)
        {
            frameIndex = 0;
        }
        const float sourceX =
            static_cast<float>(frameIndex) *
            kScavengerMoveSourceFrameWidth;
        const float sourceY =
            facingDirection.x < 0.0f
                ? kScavengerMoveLeftRowY
                : kScavengerMoveRightRowY;
        SDL_FRect sourceRect{
            sourceX,
            sourceY,
            kScavengerMoveSourceFrameWidth,
            kScavengerMoveSourceFrameHeight};
        SDL_RenderTexture(
            renderer_,
            scavengerMoveTexture_.get(),
            &sourceRect,
            &playerRect);
    }
}

void App::renderPlayerPreview(const SDL_FRect &bounds)
{
    if (!playerAtlas_.valid()) return;
    const auto source = playerAtlas_.contentBounds();
    const auto fit = fitInventoryTexture(source.w, source.h,
        {bounds.x, bounds.y, bounds.w, bounds.h}, ItemOrientation::Degrees0, 0);
    const SDL_FRect destination{fit.x, fit.y, fit.width, fit.height};
    SDL_RenderTexture(renderer_, playerAtlas_.get(), &source, &destination);
}

void App::renderPlayer(bool playerAir)
{
    const Player &player = gameSession_.world().player();
    const Vec2 logicPos = player.position();
    const float logicSize = player.size();
    const Vec2 bodySize{logicSize, logicSize};
    renderPlayerAvatar(logicPos, bodySize, player.motionFrame(),playerAir);

    if (player.isImpactSlowed())
    {
        SDL_SetRenderDrawColor(
            renderer_,
            255U,
            196U,
            72U,
            255U);
        const SDL_FRect playerRect = playerAvatarBounds(logicPos, bodySize);
        SDL_RenderRect(renderer_, &playerRect);
    }
}

void App::renderRaidUrbanWildlife(const Rect &visible, bool useVisibilityField)
{
    const auto &world = gameSession_.world();
    const auto birds = world.urbanWildlife();
    if (!world.inOutdoorRaidSpace() || birds.empty())
        return;
    if (!urbanWildlifeArtLoadAttempted_)
    {
        urbanWildlifeArtLoadAttempted_ = true;
        if (!urbanWildlifeArt_.load(renderer_, assetRoot_))
            fmt::print("Urban wildlife art unavailable: {}\n", SDL_GetError());
    }
    if (!urbanWildlifeArt_.valid())
        return;
    for (const RaidUrbanBirdProjection &bird : birds)
        if (!useVisibilityField || raidVisibilityV6_.visiblePoint(bird.position))
            static_cast<void>(urbanWildlifeArt_.draw(renderer_, bird, &visible));
}

void App::renderEnemies()
{
    renderFireSupportWorld();
    const auto &world = gameSession_.world();
    const std::vector<Enemy> &enemies =
        world.enemies();
    for (std::size_t enemyIndex{0U};
         enemyIndex < enemies.size();
         ++enemyIndex)
    {
        const Enemy &enemy = enemies[enemyIndex];
        if (gameSession_.world().isAlphaRaidWorld() && !gameSession_.world().raidEnemyObservable(enemy.combatTargetId())) continue;
        const Rect bounds = enemy.bounds();
        const float spriteX =
            bounds.position.x +
            (bounds.size.x - kEnemySpriteWidth) / 2.0f;

        const float spriteY =
            bounds.position.y +
            (bounds.size.y - kEnemySpriteHeight) / 2.0f;

        SDL_FRect enemyRect{
            spriteX,
            spriteY,
            kEnemySpriteWidth,
            kEnemySpriteHeight};
        if (enemy.isArmedScavenger())
        {
            const auto &scavengers = world.armedScavengers();
            const auto found = std::ranges::find(scavengers, enemy.combatTargetId(), &RaidArmedScavengerView::id);
            if (found == scavengers.end() || !found->alive || found->escaped) continue;

            const Vec2 facing = found->retreating ? found->retreatDirection :
                found->aiming ? found->aimDirection : Vec2{-1.0F, 0.0F};
            const bool running = found->retreating && (facing.x != 0 || facing.y != 0);
            const auto frame = running ? static_cast<std::size_t>(
                std::fmod(uiClockSeconds_ * 8.0F, static_cast<float>(kScavengerMoveFrameCount))) : 0U;
            renderScavengerAvatar(bounds.position, bounds.size, facing, running, frame);
            const float x = bounds.position.x + bounds.size.x * 0.5F;
            const float y = bounds.position.y + bounds.size.y * 0.5F;
            // The warning stays on the figure; its short stroke shows the raised pistol.
            SDL_SetRenderDrawColor(renderer_, 255, 163, 94, 255);
            if (found->aiming && !found->retreating)
            {
                SDL_RenderLine(renderer_, x + facing.x * 10, y + facing.y * 10,
                    x + facing.x * 28, y + facing.y * 28);
            }
            renderWorldLabel(enemyRect.x, enemyRect.y - (found->retreating ? 38.0F : 18.0F), found->retreating ? "FALLING BACK" :
                found->aiming ? "SCAVENGER AIMING" :
                found->reloading ? "SCAVENGER RELOADING" : "ARMED SCAVENGER");
            continue;
        }
        std::size_t frameIndex =
            enemy.currentAnimationFrameIndex();
        if (frameIndex >= kEnemyMoveFrameCount)
        {
            frameIndex = 0;
        }
        const float sourceY =
            enemy.facingDirection() ==
                    EnemyFacingDirection::Left
                ? kEnemyMoveLeftRowY
                : kEnemyMoveRightRowY;
        const float sourceX =
            static_cast<float>(frameIndex) *
            kEnemyMoveSourceFrameWidth;
        SDL_FRect sourceRect{
            sourceX,
            sourceY,
            kEnemyMoveSourceFrameWidth,
            kEnemyMoveSourceFrameHeight};
        if (enemy.attackPhase() == EnemyAttackPhase::OffBalance)
        {
            SDL_RenderTextureRotated(
                renderer_,
                enemyMoveHorizontalTexture_.get(),
                &sourceRect,
                &enemyRect,
                90.0,
                nullptr,
                SDL_FLIP_NONE);
        }
        else
        {
            SDL_RenderTexture(
                renderer_,
                enemyMoveHorizontalTexture_.get(),
                &sourceRect,
                &enemyRect);
        }

        if (!enemy.isDead() && isRunnerEnemyVariant(enemy.variant()))
        {
            SDL_SetRenderDrawColor(renderer_, 230U, 230U, 218U, 255U);
            uiTextRenderer_.render(
                renderer_, enemyRect.x, enemyRect.y - 18.0F, "RUNNER");
        }

        if (enemy.torsoArmor())
        {
            const bool intact = enemy.torsoArmor()->durability > 0;
            const SDL_FRect vest{bounds.position.x + bounds.size.x * 0.20F,
                bounds.position.y + bounds.size.y * 0.29F, bounds.size.x * 0.60F, bounds.size.y * 0.43F};
            SDL_SetRenderDrawColor(renderer_, 48, 58, 62, 255);
            SDL_RenderFillRect(renderer_, &vest);
            SDL_SetRenderDrawColor(renderer_, 220, 215, 175, 255);
            SDL_RenderRect(renderer_, &vest);
            if (intact) {
                SDL_RenderLine(renderer_, vest.x, vest.y + vest.h/2, vest.x + vest.w, vest.y + vest.h/2);
                SDL_RenderLine(renderer_, vest.x + vest.w/2, vest.y, vest.x + vest.w/2, vest.y + vest.h);
            } else {
                SDL_RenderLine(renderer_, vest.x, vest.y, vest.x + vest.w*0.4F, vest.y + vest.h*0.5F);
                SDL_RenderLine(renderer_, vest.x + vest.w*0.6F, vest.y + vest.h*0.5F, vest.x + vest.w, vest.y + vest.h);
            }
            uiTextRenderer_.render(renderer_, enemyRect.x, enemyRect.y - 16,
                intact ? "TORSO ARMOR" : "BROKEN VEST");
        }

        if (enemy.isImpactSlowed())
        {
            SDL_SetRenderDrawColor(
                renderer_,
                255U,
                196U,
                72U,
                255U);
            SDL_RenderRect(renderer_, &enemyRect);
        }
        else if (!enemy.isDead())
        {
            switch (enemy.awarenessState())
            {
            case EnemyAwarenessState::Unaware:
                SDL_SetRenderDrawColor(
                    renderer_, 120U, 132U, 146U, 220U);
                break;
            case EnemyAwarenessState::Alerted:
                if (enemy.tacticalRole() == EnemyTacticalRole::Engage)
                {
                    SDL_SetRenderDrawColor(
                        renderer_, 255U, 76U, 60U, 255U);
                }
                else
                {
                    SDL_SetRenderDrawColor(
                        renderer_, 72U, 190U, 255U, 235U);
                }
                break;
            case EnemyAwarenessState::Searching:
                SDL_SetRenderDrawColor(
                    renderer_, 255U, 152U, 48U, 240U);
                break;
            }
            SDL_RenderRect(renderer_, &enemyRect);
        }

        // Per-enemy text causes texture-cache and draw-call pressure exactly
        // when enemy density is highest. Keep a bounded sample available as
        // diagnostics only while the explicit performance overlay is open.
        if (!enemy.isDead() && developerPerformanceOverlayOpen_ &&
            enemyIndex < 16U)
        {
            const std::string enemyStateText = fmt::format(
                "E{} {} {}",
                enemyIndex + 1U,
                enemyAwarenessStateName(
                    enemy.awarenessState()),
                enemyTacticalRoleName(
                    enemy.tacticalRole()));
            uiTextRenderer_.render(
                renderer_,
                enemyRect.x,
                enemyRect.y - 10.0F,
                enemyStateText.c_str());
        }
    }
    if (const auto carrier = world.visibleLostWeaponCarrier())
    {
        SDL_SetRenderDrawColor(renderer_, 244, 230, 180, 255);
        renderWorldLabel(carrier->position.x, carrier->position.y - 16.0F,
            "LOST WEAPON CARRIER");
    }
}

void App::renderEnemyAttackTelegraphs()
{
    SDL_SetRenderDrawBlendMode(
        renderer_,
        SDL_BLENDMODE_BLEND);

    for (const Enemy &enemy :
         gameSession_.world().enemies())
    {
        if (gameSession_.world().isAlphaRaidWorld() && !gameSession_.world().raidEnemyObservable(enemy.combatTargetId())) continue;
        const std::optional<EnemyAttackType> attackType =
            enemy.attackType();
        if (!attackType.has_value())
        {
            continue;
        }

        const EnemyAttackPhase phase =
            enemy.attackPhase();
        if (*attackType == EnemyAttackType::LowLunge)
        {
            if (const auto corridor = gameSession_.world().lowLungeTelegraph(enemy))
            {
                const auto corners = corridor->corners();
                const std::array<SDL_FPoint, 5> outline{{
                    {corners[0].x, corners[0].y}, {corners[1].x, corners[1].y},
                    {corners[2].x, corners[2].y}, {corners[3].x, corners[3].y},
                    {corners[0].x, corners[0].y}}};
                const Vec2 tip{
                    corridor->origin.x + corridor->direction.x * corridor->reach,
                    corridor->origin.y + corridor->direction.y * corridor->reach};
                const float arrowLength = std::min(14.0F, corridor->reach * 0.25F);
                const Vec2 tail{tip.x - corridor->direction.x * arrowLength,
                                tip.y - corridor->direction.y * arrowLength};
                const Vec2 flank{-corridor->direction.y * arrowLength * 0.55F,
                                  corridor->direction.x * arrowLength * 0.55F};
                SDL_SetRenderDrawColor(renderer_, 255, 162, 80,
                    phase == EnemyAttackPhase::Active ? 255 : 225);
                SDL_RenderLines(renderer_, outline.data(), static_cast<int>(outline.size()));
                SDL_RenderLine(renderer_, corridor->origin.x, corridor->origin.y, tip.x, tip.y);
                SDL_RenderLine(renderer_, tail.x + flank.x, tail.y + flank.y, tip.x, tip.y);
                SDL_RenderLine(renderer_, tail.x - flank.x, tail.y - flank.y, tip.x, tip.y);
                const Rect body = enemy.bounds();
                renderWorldLabel(body.position.x, body.position.y - 16.0F, "LOW LUNGE");
            }
            continue;
        }
        const std::optional<Rect> attackRegion =
            phase == EnemyAttackPhase::Active
                ? enemy.attackHitbox()
                : enemy.attackTelegraphBounds();
        if (!attackRegion.has_value())
        {
            continue;
        }

        Uint8 red{255U};
        Uint8 green{196U};
        Uint8 blue{64U};
        switch (*attackType)
        {
        case EnemyAttackType::Grab:
            red = 30U;
            green = 210U;
            blue = 255U;
            break;
        case EnemyAttackType::Scratch:
        case EnemyAttackType::LowLunge:
            break;
        case EnemyAttackType::Bite:
            red = 255U;
            green = 62U;
            blue = 132U;
            break;
        }

        if (phase == EnemyAttackPhase::OffBalance)
        {
            red = 255U;
            green = 92U;
            blue = 48U;
        }

        Uint8 fillAlpha{50U};
        Uint8 borderAlpha{235U};
        if (phase == EnemyAttackPhase::Active)
        {
            fillAlpha = 112U;
            borderAlpha = 255U;
        }
        else if (phase == EnemyAttackPhase::Recovery)
        {
            fillAlpha = 18U;
            borderAlpha = 90U;
        }
        else if (phase == EnemyAttackPhase::OffBalance)
        {
            fillAlpha = 36U;
            borderAlpha = 220U;
        }

        const SDL_FRect region{
            attackRegion->position.x,
            attackRegion->position.y,
            attackRegion->size.x,
            attackRegion->size.y};
        SDL_SetRenderDrawColor(
            renderer_,
            red,
            green,
            blue,
            fillAlpha);
        SDL_RenderFillRect(renderer_, &region);
        SDL_SetRenderDrawColor(
            renderer_,
            red,
            green,
            blue,
            borderAlpha);
        SDL_RenderRect(renderer_, &region);

        const Rect enemyBounds = enemy.bounds();
        const Vec2 direction = enemy.attackDirection();
        const float centerX =
            enemyBounds.position.x + enemyBounds.size.x / 2.0F;
        const float centerY =
            enemyBounds.position.y + enemyBounds.size.y / 2.0F;
        if (phase != EnemyAttackPhase::OffBalance)
        {
            SDL_RenderLine(
                renderer_,
                centerX,
                centerY,
                centerX + direction.x * 72.0F,
                centerY + direction.y * 72.0F);
        }

        const std::string label = fmt::format(
            "{} {}",
            enemyAttackTypeName(*attackType),
            enemyAttackPhaseName(phase));
        uiTextRenderer_.render(
            renderer_,
            enemyBounds.position.x,
            enemyBounds.position.y - 14.0F,
            label.c_str());
    }

    SDL_SetRenderDrawBlendMode(
        renderer_,
        SDL_BLENDMODE_NONE);
}

void App::renderRaidBloodAir()
{
    const bool field=useRaidVisibilityV6();
    if (field) raidBloodVfx_.drawAir(renderer_,raidVisibilityV6_);
    fieldPixelEffects_.drawAir(renderer_,[&](Vec2 p){
        return field ? raidVisibilityV6_.visiblePoint(p)
                     : gameSession_.world().raidBoundsObservable({p,{1,1}});
    });
}

void App::renderParticles()
{
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);

    const std::vector<Particle> &particles =
        gameFlow_.state() == GameFlowState::Base
        ? gameFlow_.baseWorld().particles()
        : gameSession_.world().particles();
    for (const Particle &particle : particles)
    {
        const float life = particle.normalizedLifetime();
        const Vec2 center = particle.position();
        const Vec2 velocity = particle.velocity();
        const float speed = std::sqrt(
            velocity.x * velocity.x +
            velocity.y * velocity.y);
        const Vec2 direction =
            std::isfinite(speed) && speed > 0.0F
                                   ? Vec2{
                                         velocity.x / speed,
                                         velocity.y / speed}
                                   : Vec2{};

        const float sparkLength = std::clamp(
            particle.size() * (1.5F + life * 1.5F),
            3.0F,
            12.0F);
        const Uint8 emberAlpha = static_cast<Uint8>(
            std::clamp(life, 0.0F, 1.0F) * 170.0F);
        const Uint8 hotAlpha = static_cast<Uint8>(
            std::clamp(life, 0.0F, 1.0F) * 255.0F);

        SDL_SetRenderDrawColor(renderer_, 255, 72, 8, emberAlpha);
        SDL_RenderLine(
            renderer_,
            center.x - direction.x * sparkLength,
            center.y - direction.y * sparkLength,
            center.x,
            center.y);

        SDL_SetRenderDrawColor(renderer_, 255, 188, 40, hotAlpha);
        SDL_RenderLine(
            renderer_,
            center.x - direction.x * sparkLength * 0.5F,
            center.y - direction.y * sparkLength * 0.5F,
            center.x,
            center.y);

        const float glowSize = std::max(
            2.0F,
            particle.size() * life * 1.6F);
        const SDL_FRect glow{
            center.x - glowSize / 2.0F,
            center.y - glowSize / 2.0F,
            glowSize,
            glowSize};
        SDL_SetRenderDrawColor(renderer_, 255, 112, 12, emberAlpha / 2U);
        SDL_RenderFillRect(renderer_, &glow);

        const float coreSize = std::max(
            1.0F,
            particle.size() * life * 0.55F);
        const SDL_FRect core{
            center.x - coreSize / 2.0F,
            center.y - coreSize / 2.0F,
            coreSize,
            coreSize};
        SDL_SetRenderDrawColor(renderer_, 255, 244, 176, hotAlpha);
        SDL_RenderFillRect(renderer_, &core);
    }

    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
}

void App::renderScreenPrimaryButton(
    const char *label)
{
    const SDL_FRect button =
        screenPrimaryButton();

    SDL_SetRenderDrawBlendMode(
        renderer_,
        SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(
        renderer_,
        42,
        102,
        82,
        245);
    SDL_RenderFillRect(renderer_, &button);
    SDL_SetRenderDrawColor(
        renderer_,
        132,
        225,
        176,
        255);
    SDL_RenderRect(renderer_, &button);

    const float textWidth =
        static_cast<float>(
            std::char_traits<char>::length(label)) *
        8.0F;
    uiTextRenderer_.render(
        renderer_,
        button.x + (button.w - textWidth) / 2.0F,
        button.y + 26.0F,
        label);
    SDL_SetRenderDrawBlendMode(
        renderer_,
        SDL_BLENDMODE_NONE);
}

void App::renderMainMenu() { renderFoundationMenu(false); }
void App::renderPauseMenu() { if(pauseMenu_.isOpen()) renderFoundationMenu(true); }

namespace {
UiVisibilityField playerVisibilityField(Vec2 center, Vec2 aim, Vec2 facing, float brightness,
                                        float reach, std::span<const Rect> walls)
{
    const auto emitter = uiFlashlightAim(center, aim, facing, reach, walls);
    static const float worldScale = publishedContentRegistry().item(
        ItemDefinitionId{"item.component.weapon_flashlight_basic"}).weaponLight->maximumDistance / 292.0F;
    return makeUiVisibilityField(center, emitter.direction, brightness, worldScale,
                                 emitter.origin, emitter.groundDistance, reach);
}
}

void App::renderBaseOutdoorGeometry(Rect visible, bool terrainOnly)
{
    const BaseWorld &world = gameFlow_.baseWorld();
    const Vec2 worldSize = world.worldSize();
    SDL_SetRenderDrawColor(renderer_, 45, 49, 36, 255);
    const SDL_FRect worldGround{0.0F, 0.0F, worldSize.x, worldSize.y};
    SDL_RenderFillRect(renderer_, &worldGround);

    const HomeRegionLayout &layout = world.layout();
    const HomeRegionPresentationProjection &projection =
        world.outdoorPresentation({visible.position, visible.size});
    const float cellWidth = worldSize.x / static_cast<float>(layout.columns);
    const float cellHeight = worldSize.y / static_cast<float>(layout.rows);
    for (const RaidTerrainSpan &span : projection.terrainSpans)
    {
        switch (span.kind)
        {
        case RaidTerrainKind::Grass:
            SDL_SetRenderDrawColor(renderer_, 54, 66, 42, 255); break;
        case RaidTerrainKind::Concrete:
            SDL_SetRenderDrawColor(renderer_, 76, 75, 68, 255); break;
        case RaidTerrainKind::Dirt:
            SDL_SetRenderDrawColor(renderer_, 84, 69, 49, 255); break;
        case RaidTerrainKind::Asphalt:
            SDL_SetRenderDrawColor(renderer_, 50, 52, 50, 255); break;
        case RaidTerrainKind::Puddle:
            SDL_SetRenderDrawColor(renderer_, 48, 70, 76, 255); break;
        }
        const SDL_FRect bounds{
            span.firstColumn * cellWidth, span.row * cellHeight,
            span.length * cellWidth + 0.5F, cellHeight + 0.5F};
        SDL_RenderFillRect(renderer_, &bounds);
    }
    if (layout.layoutVersion == kFixedHomeTownLayout)
    {
        const ContentRect ground{{0,0},worldSize};
        const ContentRect view{visible.position,visible.size};
        frontierSurfaceArt_.draw(renderer_,layout.fixedTownArt,ground,view,
            static_cast<int>(layout.columns),static_cast<int>(layout.rows),0);
        frontierRoadArt_.draw(renderer_,layout.fixedTownArt,ground,view,&frontierSurfaceArt_);
    }
    else for (const RaidOutdoorRoadCell &road : projection.roadCells)
    {
        if (road.kind == RaidOutdoorRoadKind::Primary)
            SDL_SetRenderDrawColor(renderer_, 91, 91, 83, 255);
        else if (road.kind == RaidOutdoorRoadKind::Secondary)
            SDL_SetRenderDrawColor(renderer_, 76, 78, 72, 255);
        else
            SDL_SetRenderDrawColor(renderer_, 66, 69, 62, 255);
        const SDL_FRect bounds{road.column * cellWidth,
                               road.row * cellHeight,
                               cellWidth + 0.5F, cellHeight + 0.5F};
        SDL_RenderFillRect(renderer_, &bounds);
    }

    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
    const ContentRect &baseParcel = world.baseParcel();
    const SDL_FRect transition{
        baseParcel.position.x - kHomePerimeterTransitionWidth,
        baseParcel.position.y - kHomePerimeterTransitionWidth,
        baseParcel.size.x + kHomePerimeterTransitionWidth * 2.0F,
        baseParcel.size.y + kHomePerimeterTransitionWidth * 2.0F};
    SDL_SetRenderDrawColor(renderer_, 188, 174, 92, 82);
    SDL_RenderRect(renderer_, &transition);
    const SDL_FRect parcel{baseParcel.position.x, baseParcel.position.y,
                           baseParcel.size.x, baseParcel.size.y};
    SDL_SetRenderDrawColor(renderer_, 30, 56, 50, 120);
    SDL_RenderFillRect(renderer_, &parcel);
    SDL_SetRenderDrawColor(renderer_, 126, 196, 166, 240);
    SDL_RenderRect(renderer_, &parcel);

    if (world.hasFoundingPlots())
        for (const auto &plot : homePlotDefinitions(world.layout().layoutVersion))
        {
            const SDL_FRect bounds{plot.bounds.position.x,plot.bounds.position.y,plot.bounds.size.x,plot.bounds.size.y};
            SDL_SetRenderDrawColor(renderer_, 165,180,120,180);
            SDL_RenderRect(renderer_, &bounds);
            const SDL_FRect core{plot.corePosition.x-20,plot.corePosition.y-20,40,40};
            SDL_RenderFillRect(renderer_, &core);
        }

    for (const RaidOutdoorPropSnapshot &prop : projection.props)
    {
        const SDL_FRect bounds{prop.bounds.position.x, prop.bounds.position.y,
                               prop.bounds.size.x, prop.bounds.size.y};
        switch (prop.kind)
        {
        case RaidOutdoorPropKind::Factory:
            SDL_SetRenderDrawColor(renderer_, 62, 66, 62, 242); break;
        case RaidOutdoorPropKind::Warehouse:
            SDL_SetRenderDrawColor(renderer_, 69, 67, 57, 242); break;
        case RaidOutdoorPropKind::Container:
            SDL_SetRenderDrawColor(renderer_, 91, 72, 48, 235); break;
        case RaidOutdoorPropKind::EngineeringEquipment:
            SDL_SetRenderDrawColor(renderer_, 112, 89, 43, 235); break;
        case RaidOutdoorPropKind::Car:
            SDL_SetRenderDrawColor(renderer_, 69, 78, 73, 235); break;
        case RaidOutdoorPropKind::Truck:
            SDL_SetRenderDrawColor(renderer_, 79, 76, 61, 235); break;
        case RaidOutdoorPropKind::RoadBarrier:
            SDL_SetRenderDrawColor(renderer_, 119, 103, 70, 235); break;
        case RaidOutdoorPropKind::Debris:
            SDL_SetRenderDrawColor(renderer_, 97, 91, 75, 160); break;
        }
        SDL_RenderFillRect(renderer_, &bounds);
        if (prop.collidable)
        {
            SDL_SetRenderDrawColor(renderer_, 151, 134, 92, 230);
            SDL_RenderRect(renderer_, &bounds);
        }
    }
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);

    for (const BaseFacility &facility : world.facilities())
    {
        if (!facility.active)
            continue;
        const BaseFacilityAccessGeometry access =
            baseFacilityAccessGeometry(facility);
        const SDL_FRect bounds{
            facility.bounds.position.x,
            facility.bounds.position.y,
            facility.bounds.size.x,
            facility.bounds.size.y};
        if (baseConstructionPanelOpen_)
        {
            const SDL_FRect workZone{
                access.workZone.position.x,
                access.workZone.position.y,
                access.workZone.size.x,
                access.workZone.size.y};
            SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(renderer_, 84, 188, 142, 42);
            SDL_RenderFillRect(renderer_, &workZone);
            SDL_SetRenderDrawColor(renderer_, 112, 224, 174, 170);
            SDL_RenderRect(renderer_, &workZone);
            SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
        }
        switch (facility.kind)
        {
        case BaseFacilityKind::Storage:
            SDL_SetRenderDrawColor(renderer_, 48, 78, 96, 255);
            break;
        case BaseFacilityKind::Supply:
            SDL_SetRenderDrawColor(renderer_, 78, 76, 48, 255);
            break;
        case BaseFacilityKind::Allocation:
            SDL_SetRenderDrawColor(renderer_, 42, 82, 68, 255);
            break;
        case BaseFacilityKind::Medical:
            SDL_SetRenderDrawColor(renderer_, 54, 72, 74, 255);
            break;
        case BaseFacilityKind::Dormitory:
            SDL_SetRenderDrawColor(renderer_, 66, 64, 78, 255);
            break;
        case BaseFacilityKind::KitchenWater:
            SDL_SetRenderDrawColor(renderer_, 50, 82, 88, 255);
            break;
        case BaseFacilityKind::Workshop:
            SDL_SetRenderDrawColor(renderer_, 80, 66, 44, 255);
            break;
        case BaseFacilityKind::Generator:
            SDL_SetRenderDrawColor(renderer_, 74, 78, 52, 255);
            break;
        case BaseFacilityKind::RaidGate:
            SDL_SetRenderDrawColor(renderer_, 76, 48, 48, 255);
            break;
        }
        SDL_RenderFillRect(renderer_, &bounds);
        SDL_SetRenderDrawColor(renderer_, 174, 188, 180, 255);
        SDL_RenderRect(renderer_, &bounds);
        if (terrainOnly)
            continue;
        if (baseConstructionPanelOpen_ &&
            selectedBaseFixedFacility_ == facility.kind)
        {
            SDL_SetRenderDrawColor(renderer_, 126, 244, 178, 255);
            const SDL_FRect halo{
                bounds.x - 5.0F, bounds.y - 5.0F,
                bounds.w + 10.0F, bounds.h + 10.0F};
            SDL_RenderRect(renderer_, &halo);
            const SDL_FRect outer{
                halo.x - 3.0F, halo.y - 3.0F,
                halo.w + 6.0F, halo.h + 6.0F};
            SDL_RenderRect(renderer_, &outer);
        }
        if (baseConstructionPanelOpen_ &&
            hasBaseOperationNotice(facility.kind))
        {
            const float pulse = 0.5F + 0.5F * std::sin(
                baseOperationNoticePulseSeconds_ * 5.0F);
            SDL_SetRenderDrawColor(
                renderer_, 246, 190, 72,
                static_cast<Uint8>(150.0F + 105.0F * pulse));
            const SDL_FRect noticeHalo{
                bounds.x - 10.0F, bounds.y - 10.0F,
                bounds.w + 20.0F, bounds.h + 20.0F};
            SDL_RenderRect(renderer_, &noticeHalo);
        }

    }
    if (layout.layoutVersion == kFixedHomeTownLayout)
        renderHomeTownStreetDetails(visible);
}

void App::renderBaseWorldScene(Rect visible, bool terrainOnly, bool drawAvatar)
{
    const BaseWorld &world = gameFlow_.baseWorld();
    if (const auto *room = world.townRoom())
        renderHomeTownInterior(*room);
    else
        renderBaseOutdoorGeometry(visible, terrainOnly);

    const auto &observation = world.observation();
    const bool walkingView = !baseConstructionPanelOpen_ && !basePlacementState_ && !baseFixedFacilityPlacementState_;
    const auto &geometry=world.playerEffectsGeometry();
    const float brightness = uiTerrainAmbient(observation.environment);
    if (walkingView) {
        const auto field = playerVisibilityField(observation.observer, world.weaponAimWorldPosition(),
            world.playerFacingDirection(), brightness, world.weaponLightReach(), geometry.allBlockerBounds());
        raidVisibilityV6_.prepare(field, geometry, observation.smoke, brightness, visible,
                                  observation.geometryRevision, observation.spaceId.value());
    }
    fieldPixelEffects_.drawGround(renderer_,observation.observer,[&](Vec2 p) {
        if (p.x<visible.position.x || p.x>=visible.position.x+visible.size.x ||
            p.y<visible.position.y || p.y>=visible.position.y+visible.size.y) return false;
        return walkingView ? raidVisibilityV6_.visiblePoint(p) : world.boundsObservable({p,{1,1}});
    },geometry);
    drawUiTerrainAmbient(renderer_, visible, brightness);
    if (world.weaponLightReach() > 0)
        weaponFlashlight_.draw(renderer_, observation.observer, world.weaponAimWorldPosition(),
            world.playerFacingDirection(), world.weaponLightReach(), world.weaponLightWalls());
    drawUiThrownIllumination(renderer_, world.thrownIlluminationBackgroundObservations(), visible);
    if (walkingView) {
        renderMuzzleLighting(brightness, world.weaponLightWalls(), &raidVisibilityV6_);
        raidVisibilityV6_.drawVeil(renderer_);
    }
    else if (!terrainOnly)
        renderBaseLandmarks(visible, false);
    for (const BaseGroundAssetProjection &ground :
         gameFlow_.baseGroundAssets())
    {
        if (ground.position.x < visible.position.x - 96.0F ||
            ground.position.y < visible.position.y - 96.0F ||
            ground.position.x > visible.position.x + visible.size.x + 96.0F ||
            ground.position.y > visible.position.y + visible.size.y + 96.0F)
        {
            continue;
        }
        const AssetRecord *asset = gameSession_.profile().assets.find(
            ground.assetId);
        if (asset == nullptr)
            continue;
        const ItemDefinition &definition =
            publishedContentRegistry().item(asset->definitionId);
        const InventoryFootprint footprint = inventoryFootprint(
            definition, asset->orientation);
        constexpr float cellSize{22.0F};
        const Vec2 drawSize = definition.basePlacement.has_value()
            ? orientedSize(definition.worldRenderSize, asset->orientation)
            : Vec2{
                  static_cast<float>(footprint.width) * cellSize,
                  static_cast<float>(footprint.height) * cellSize};
        const SDL_FRect bounds{
            ground.position.x - drawSize.x * 0.5F,
            ground.position.y - drawSize.y * 0.5F,
            drawSize.x,
            drawSize.y};
        if (walkingView && !definition.basePlacement) {
            const Rect footprint{{bounds.x - 5, bounds.y - 5}, {bounds.w + 10, bounds.h + 10}};
            static_cast<void>(raidVisibilityV6_.drawItem(renderer_, footprint, [&](const SDL_FRect &area) {
                SDL_SetRenderDrawColor(renderer_, 86, 166, 190, 80);
                SDL_RenderFillRect(renderer_, &area);
                const float sx = area.w / footprint.size.x, sy = area.h / footprint.size.y;
                const SDL_FRect item{area.x + 5*sx, area.y + 5*sy, bounds.w*sx, bounds.h*sy};
                renderProfileAsset(*asset, item, cellSize, 255, false, false);
            }));
            continue;
        }
        if (walkingView && !raidVisibilityV6_.visibleLandmarkFace(
                {{bounds.x, bounds.y}, {bounds.w, bounds.h}})) continue;
        SDL_SetRenderDrawColor(renderer_, 86, 166, 190, 80);
        const SDL_FRect halo{
            bounds.x - 5.0F, bounds.y - 5.0F,
            bounds.w + 10.0F, bounds.h + 10.0F};
        SDL_RenderFillRect(renderer_, &halo);
        if (baseConstructionPanelOpen_ &&
            selectedBasePlacedAssetId_ == ground.assetId)
        {
            SDL_SetRenderDrawColor(renderer_, 126, 244, 178, 255);
            SDL_RenderRect(renderer_, &halo);
            const SDL_FRect outer{
                halo.x - 3.0F, halo.y - 3.0F,
                halo.w + 6.0F, halo.h + 6.0F};
            SDL_RenderRect(renderer_, &outer);
        }
        renderProfileAsset(*asset, bounds, cellSize, 255, false, false);
    }

    if (!world.townRoom()) renderBaseFortifications(walkingView);
    if (walkingView && !world.townRoom()) renderEmptyPlayerCorpses(true);
    if (!terrainOnly) renderBaseWorldActivity(visible, drawAvatar);
}

void App::renderBaseWorldActivity(Rect visible, bool drawAvatar)
{
    const auto &world = gameFlow_.baseWorld();
    const auto visibleEffect=[&](Vec2 p) {
        return p.x>=visible.position.x && p.x<visible.position.x+visible.size.x &&
               p.y>=visible.position.y && p.y<visible.position.y+visible.size.y &&
               world.playerEffectsGeometry().hasLineOfSight(
                   {world.playerPosition().x+world.playerSize().x*.5F,
                    world.playerPosition().y+world.playerSize().y*.5F},p);
    };
    renderBasePlacementPreview();
    renderBaseDefenseWorld();
    renderBaseFortificationPreview();

    if (baseConstructionPanelOpen_ || basePlacementState_ || baseFixedFacilityPlacementState_)
        renderEmptyPlayerCorpses();

    for (const Enemy &enemy : world.baseDefenseActive() ? world.baseDefenseEnemies() : world.perimeterEnemies())
    {
        if(!baseConstructionPanelOpen_ && !world.enemyObservable(enemy.combatTargetId()))continue;
        const Rect enemyBounds = enemy.bounds();
        if (enemyBounds.position.x < visible.position.x - 96.0F ||
            enemyBounds.position.y < visible.position.y - 96.0F ||
            enemyBounds.position.x > visible.position.x + visible.size.x + 96.0F ||
            enemyBounds.position.y > visible.position.y + visible.size.y + 96.0F)
            continue;
        SDL_FRect destination{
            enemyBounds.position.x +
                (enemyBounds.size.x - kEnemySpriteWidth) * 0.5F,
            enemyBounds.position.y +
                (enemyBounds.size.y - kEnemySpriteHeight) * 0.5F,
            kEnemySpriteWidth,
            kEnemySpriteHeight};
        std::size_t frame = enemy.currentAnimationFrameIndex();
        if (frame >= kEnemyMoveFrameCount)
            frame = 0U;
        const SDL_FRect source{
            static_cast<float>(frame) * kEnemyMoveSourceFrameWidth,
            enemy.facingDirection() == EnemyFacingDirection::Left
                ? kEnemyMoveLeftRowY : kEnemyMoveRightRowY,
            kEnemyMoveSourceFrameWidth,
            kEnemyMoveSourceFrameHeight};
        SDL_RenderTexture(
            renderer_, enemyMoveHorizontalTexture_.get(), &source,
            &destination);
        if (!enemy.isDead())
        {
            SDL_SetRenderDrawColor(
                renderer_,
                enemy.awarenessState() == EnemyAwarenessState::Alerted
                    ? 255U : 134U,
                enemy.awarenessState() == EnemyAwarenessState::Alerted
                    ? 76U : 146U,
                72U,
                235U);
            SDL_RenderRect(renderer_, &destination);
        }
    }

    if (drawAvatar)
        renderPlayerAvatar(world.playerPosition(), world.playerSize(), world.playerMotionFrame(),true);
    renderMeleeSwing(world.melee());
    renderShotPresentations();
    renderShotFeedbackPresentations();
    renderParticles();
    renderNoiseDecoyWorld();
    fieldPixelEffects_.drawAir(renderer_,visibleEffect);

}

void App::renderBaseLandmarks(Rect visible, bool useVisibility)
{
    const auto &world = gameFlow_.baseWorld();
    if (world.layout().layoutVersion == kFixedHomeTownLayout) {
        renderHomeTownSigns(visible, useVisibility);
        if (world.townRoom()) return;
    }
    const auto &projection = world.outdoorPresentation({visible.position, visible.size});
    const auto pointVisible = [&](Vec2 p) {
        return !useVisibility || raidVisibilityV6_.visiblePoint(p);
    };
    const auto camp = world.baseParcel().position;
    if (world.surveying() && pointVisible(camp))
        renderWorldLabel(camp.x, camp.y - 26,
            "TEMPORARY SUPPLY POINT - SHARED STASH");
    if (world.hasFoundingPlots())
        for (const auto &plot : homePlotDefinitions(world.layout().layoutVersion)) {
            const Vec2 label{plot.bounds.position.x + 24, plot.bounds.position.y + 24};
            if (pointVisible(label)) renderWorldLabel(label.x, label.y, plot.name.data());
            if (world.surveying() && pointVisible(plot.corePosition))
                renderWorldLabel(plot.corePosition.x - 120, plot.corePosition.y + 34, "E INSPECT BASE SITE");
        }
    if (world.layout().layoutVersion != kFixedHomeTownLayout) for (const auto &prop : projection.props) {
        if (!useVisibility || raidVisibilityV6_.visibleLandmarkFace({prop.bounds.position, prop.bounds.size}))
            renderWorldLabel(prop.bounds.position.x + 3, prop.bounds.position.y + 3, raidOutdoorPropLabel(prop.kind));
    }
    for (const auto &district : projection.districts) {
        if (pointVisible(district.labelPosition))
            renderWorldLabel(district.labelPosition.x, district.labelPosition.y, homeRegionDistrictLabel(district));
    }
    const auto &profile = gameSession_.profile();
    const auto &registry = publishedContentRegistry();
    for (const auto &facility : world.facilities()) {
        if (!facility.active) continue;
        const auto entrance = baseFacilityAccessGeometry(facility).entrancePoint;
        const bool showEntrance = pointVisible(entrance);
        const auto &bounds = facility.bounds;
        if (showEntrance || raidVisibilityV6_.visibleLandmarkFace(bounds))
            renderWorldLabel(bounds.position.x + 18, bounds.position.y + bounds.size.y * 0.5F,
                uiBaseFacilityShortName(facility.kind, uiTextRenderer_.language()));
        const auto socket = baseFacilityWorkSocket(facility);
        const bool showSocket = socket && pointVisible(socket->interactionPoint);
        if (!showEntrance && !showSocket) continue;
        const auto service = projectBaseFacilityWorldService(profile, registry, facility.kind);
        if (showEntrance)
            renderUiBaseEntranceGlyph(renderer_, {entrance.x - 12, entrance.y - 14, 24, 28}, service);
        if (showSocket)
            renderUiBaseWorkSocketGlyph(renderer_, *socket, service,
                projectBaseFacilityWorkerWorldStatus(profile, registry, facility.kind),
                projectBaseResidentWorldStatus(profile, facility.kind),
                projectBaseResourceFlowWorldStatus(profile, registry, facility.kind));
    }
}

void App::renderBaseWorld()
{
    const BaseWorld &world = gameFlow_.baseWorld();
    const Vec2 screen{static_cast<float>(kWindowWidth), static_cast<float>(kWindowHeight)};
    if (const auto *optic = visibleWeaponOpticView())
    {
        if (!renderWeaponOpticWorld(*optic, true, world.weaponAimWorldPosition()))
            clearUnavailableOpticView();
        renderBaseWorldInteractionHud();
        return;
    }
    SDL_Texture *sceneTarget=SDL_GetRenderTarget(renderer_);
    bool observationLayer = !baseConstructionPanelOpen_ && !basePlacementState_ &&
        !baseFixedFacilityPlacementState_ && ensureIndoorObservationTargets();
    const Vec2 camera = baseWorldCameraOffset();
    const Vec2 shakePixels = raidWorldScreenShakePixels();
    const Vec2 worldSize = world.worldSize();
    const float zoom = baseConstructionZoom();
    static_cast<void>(SDL_SetRenderScale(renderer_, zoom, zoom));
    const Vec2 viewportOrigin = baseBuildViewportOrigin(
        camera, zoom, shakePixels);
    const SDL_Rect worldViewport{
        static_cast<int>(std::lround(viewportOrigin.x)),
        static_cast<int>(std::lround(viewportOrigin.y)),
        static_cast<int>(std::ceil(worldSize.x)),
        static_cast<int>(std::ceil(worldSize.y))};
    static_cast<void>(SDL_SetRenderViewport(renderer_, &worldViewport));

    const Rect sceneBounds{camera, {screen.x / zoom, screen.y / zoom}};
    if (observationLayer)
    {
        // Terrain stays readable outside the exact information clip.
        renderBaseWorldScene(sceneBounds, true, false);
        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
        observationLayer = SDL_SetRenderTarget(renderer_, indoorInformationLayer_.get());
        if (observationLayer)
        {
            SDL_SetRenderViewport(renderer_, nullptr);
            SDL_SetRenderScale(renderer_, zoom, zoom);
            SDL_SetRenderDrawColor(renderer_, 15, 21, 21, 255);
            SDL_RenderClear(renderer_);
            SDL_SetRenderViewport(renderer_, &worldViewport);
        }
    }
    renderBaseWorldScene(sceneBounds, false, !observationLayer);

    if(observationLayer) {
        SDL_SetRenderTarget(renderer_,sceneTarget);
        SDL_SetRenderViewport(renderer_,nullptr);SDL_SetRenderScale(renderer_,1,1);
        const Rect visible{camera,{static_cast<float>(kWindowWidth),static_cast<float>(kWindowHeight)}};
        const auto paintVisibility=[&](const RaidVisibilityProjection &view) {
            if(!view.valid)return;
            std::vector<SDL_Vertex> vertices;
            for(std::size_t i=0;i<view.boundary.size();++i) {
                const auto polygon=clipRaidVisibilityTriangle(view.observer,view.boundary[i],
                    view.boundary[(i+1)%view.boundary.size()],visible);
                for(std::size_t j=1;j+1<polygon.size();++j)
                    for(const auto point:{polygon[0],polygon[j],polygon[j+1]}) {
                        const SDL_FPoint screen{point.x-camera.x,point.y-camera.y};
                        vertices.push_back({screen,{1,1,1,1},
                            {screen.x/kWindowWidth,screen.y/kWindowHeight}});
                    }
            }
            if(!vertices.empty())SDL_RenderGeometry(renderer_,indoorInformationLayer_.get(),
                vertices.data(),static_cast<int>(vertices.size()),nullptr,0);
        };
        const auto &observation = world.observation();
        paintVisibility(observation);
        std::vector<SDL_Vertex> litVertices;
        for (const auto &triangle : clipUiIlluminatedObservation(observation, visible)) {
            for (const auto point : triangle) {
                const SDL_FPoint pixel{point.x - camera.x, point.y - camera.y};
                litVertices.push_back({pixel, {1,1,1,1}, {pixel.x / kWindowWidth, pixel.y / kWindowHeight}});
            }
        }
        if (!litVertices.empty())
            SDL_RenderGeometry(renderer_, indoorInformationLayer_.get(), litVertices.data(),
                static_cast<int>(litVertices.size()), nullptr, 0);
        SDL_SetRenderViewport(renderer_,&worldViewport);
        renderBaseLandmarks(sceneBounds, true);
        renderPlayerAvatar(world.playerPosition(), world.playerSize(), world.playerMotionFrame(),true);
    }
    else if (!baseConstructionPanelOpen_ && !basePlacementState_ && !baseFixedFacilityPlacementState_)
        renderBaseLandmarks(sceneBounds, true);

    renderMuzzleCross();
    static_cast<void>(SDL_SetRenderViewport(renderer_, nullptr));
    static_cast<void>(SDL_SetRenderScale(renderer_, 1.0F, 1.0F));

    renderBaseWorldInteractionHud();
}

void App::renderBaseWorldInteractionHud()
{
    if (!baseWorldHudVisible()) return;
    renderBaseCombatVitals();
    renderMeleeStatus();
    if (visibleWeaponOptic() == WeaponOpticMode::High) return;
    const auto &world = gameFlow_.baseWorld();

    // One nearby interaction, with the same ground-first target selection and
    // eligibility as before. Population, service and regional ledgers remain
    // in the existing management pages rather than the walking view.
    const bool zh = uiTextRenderer_.language() == UiLanguage::SimplifiedChinese;
    std::string prompt;
    if (const auto ground = gameFlow_.nearestBaseGroundAsset())
    {
        const ItemDefinition &definition =
            publishedContentRegistry().item(ground->definitionId);
        const auto name = compactUiItemName(definition, uiTextRenderer_.language());
        prompt = definition.containerCompartments.empty()
            ? fmt::format(fmt::runtime(zh ? "E · 拾取 {} ×{}" : "E · Pick up {} ×{}"), name, ground->quantity)
            : fmt::format(fmt::runtime(zh ? "E · 打开 {}" : "E · Open {}"), name);
    }
    else if (const auto townPrompt = gameFlow_.townInteractionPrompt(); !townPrompt.empty())
        prompt = townPrompt;
    else if (const auto facility = world.interactableFacility())
        prompt = fmt::format(fmt::runtime(zh ? "E · 打开 {}" : "E · Open {}"),
            uiBaseFacilityShortName(*facility, uiTextRenderer_.language()));
    if (!prompt.empty())
    {
        SDL_SetRenderDrawColor(renderer_, 222, 231, 226, 255);
        uiTextRenderer_.renderBox(renderer_, baseBottomHudLayout().interaction, prompt,
            {13, UiTextAlign::Center, 1});
    }

}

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
        const auto definitionId = spatialFacilityDefinitionId(facility);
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
                    spatialFacilityDefinitionId(facility);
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

void App::renderHomeRegionMap()
{
    if (!tacticalMapOpen_ || gameFlow_.state() != GameFlowState::Base)
    {
        return;
    }

    const BaseWorld &world = gameFlow_.baseWorld();
    const HomeRegionLayout &layout = world.layout();
    const Vec2 worldSize = world.worldSize();
    const SDL_FRect shade{0.0F, 0.0F,
                          static_cast<float>(kWindowWidth),
                          static_cast<float>(kWindowHeight)};
    const SDL_FRect panel{104.0F, 54.0F, 1072.0F, 612.0F};
    const SDL_FRect chart{192.0F, 114.0F, 896.0F, 504.0F};
    if (const auto *room = world.townRoom()) {
        renderHomeTownRoomMap(*room, panel, chart);
        return;
    }
    const float cellWidth = chart.w / static_cast<float>(layout.columns);
    const float cellHeight = chart.h / static_cast<float>(layout.rows);
    const auto screenPoint = [chart, worldSize](Vec2 point)
    {
        return Vec2{
            chart.x + point.x / worldSize.x * chart.w,
            chart.y + point.y / worldSize.y * chart.h};
    };
    const auto screenRect = [chart, worldSize](ContentRect rect)
    {
        return SDL_FRect{
            chart.x + rect.position.x / worldSize.x * chart.w,
            chart.y + rect.position.y / worldSize.y * chart.h,
            rect.size.x / worldSize.x * chart.w,
            rect.size.y / worldSize.y * chart.h};
    };

    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer_, 3, 7, 9, 220);
    SDL_RenderFillRect(renderer_, &shade);
    uiFinalPanel(renderer_,panel);

    SDL_SetRenderDrawColor(renderer_, 42, 50, 38, 255);
    SDL_RenderFillRect(renderer_, &chart);
    for (const RaidTerrainSpan &span : layout.terrainSpans)
    {
        switch (span.kind)
        {
        case RaidTerrainKind::Grass:
            SDL_SetRenderDrawColor(renderer_, 68, 91, 56, 235); break;
        case RaidTerrainKind::Concrete:
            SDL_SetRenderDrawColor(renderer_, 104, 106, 98, 235); break;
        case RaidTerrainKind::Dirt:
            SDL_SetRenderDrawColor(renderer_, 104, 79, 50, 235); break;
        case RaidTerrainKind::Asphalt:
            SDL_SetRenderDrawColor(renderer_, 62, 66, 64, 235); break;
        case RaidTerrainKind::Puddle:
            SDL_SetRenderDrawColor(renderer_, 48, 86, 98, 235); break;
        }
        const SDL_FRect terrain{
            chart.x + static_cast<float>(span.firstColumn) * cellWidth,
            chart.y + static_cast<float>(span.row) * cellHeight,
            std::ceil(static_cast<float>(span.length) * cellWidth),
            std::ceil(cellHeight)};
        SDL_RenderFillRect(renderer_, &terrain);
    }

    for (const RaidOutdoorRoadCell &road : layout.roadCells)
    {
        if (road.kind == RaidOutdoorRoadKind::Primary)
            SDL_SetRenderDrawColor(renderer_, 146, 142, 116, 235);
        else if (road.kind == RaidOutdoorRoadKind::Secondary)
            SDL_SetRenderDrawColor(renderer_, 112, 116, 98, 225);
        else
            SDL_SetRenderDrawColor(renderer_, 82, 98, 86, 215);
        const SDL_FRect roadCell{
            chart.x + static_cast<float>(road.column) * cellWidth,
            chart.y + static_cast<float>(road.row) * cellHeight,
            std::ceil(cellWidth),
            std::ceil(cellHeight)};
        SDL_RenderFillRect(renderer_, &roadCell);
    }

    for (const RaidOutdoorPropSnapshot &prop : layout.props)
    {
        SDL_FRect bounds = screenRect(prop.bounds);
        bounds.w = std::max(bounds.w, prop.collidable ? 2.0F : 1.0F);
        bounds.h = std::max(bounds.h, prop.collidable ? 2.0F : 1.0F);
        SDL_SetRenderDrawColor(
            renderer_, prop.collidable ? 82 : 104,
            prop.collidable ? 76 : 92,
            prop.collidable ? 62 : 72,
            prop.collidable ? 235 : 155);
        SDL_RenderFillRect(renderer_, &bounds);
    }

    const SDL_FRect baseBounds = screenRect(world.baseParcel());
    SDL_SetRenderDrawColor(renderer_, 30, 92, 72, 185);
    SDL_RenderFillRect(renderer_, &baseBounds);
    SDL_SetRenderDrawColor(renderer_, 126, 224, 174, 255);
    SDL_RenderRect(renderer_, &baseBounds);
    if (world.hasFoundingPlots())
        for (const auto &plot : homePlotDefinitions(world.layout().layoutVersion))
        {
            const auto bounds = screenRect(plot.bounds);
            SDL_SetRenderDrawColor(renderer_,210,201,129,240);
            SDL_RenderRect(renderer_, &bounds);
            uiFinalTextAt(renderer_,uiTextRenderer_,bounds.x+4,std::min(chart.y+chart.h-18.0F,layout.layoutVersion==kFixedHomeTownLayout ? bounds.y+4 : bounds.y+bounds.h+4),plot.name.data(),std::max(40.0F, 1136.0F-(bounds.x)),11,1);
        }
    for (const BaseFacility &facility : world.facilities())
    {
        if (!facility.active)
            continue;
        SDL_FRect bounds = screenRect(ContentRect{
            facility.bounds.position, facility.bounds.size});
        bounds.w = std::max(bounds.w, 4.0F);
        bounds.h = std::max(bounds.h, 4.0F);
        SDL_SetRenderDrawColor(renderer_, 174, 198, 184, 235);
        SDL_RenderFillRect(renderer_, &bounds);
        const BaseFacilityAccessGeometry access =
            baseFacilityAccessGeometry(facility);
        const BaseFacilityWorldServiceProjection service =
            projectBaseFacilityWorldService(
                gameSession_.profile(),
                publishedContentRegistry(),
                facility.kind);
        const Vec2 entrance = screenPoint(access.entrancePoint);
        const SDL_FRect entranceMarker{
            entrance.x - 2.5F, entrance.y - 2.5F, 5.0F, 5.0F};
        const SDL_Color serviceColor =
            baseFacilityWorldServiceColor(service.status);
        SDL_SetRenderDrawColor(
            renderer_, serviceColor.r, serviceColor.g,
            serviceColor.b, serviceColor.a);
        SDL_RenderFillRect(renderer_, &entranceMarker);
    }

    for (const HomeRegionDistrictSnapshot &district : layout.districts)
    {
        Vec2 label = district.kind == HomeRegionDistrictKind::Base
            ? Vec2{baseBounds.x, std::clamp(baseBounds.y+baseBounds.h+4.0F,114.0F,600.0F)}
            : screenPoint(district.labelPosition);
        if (layout.layoutVersion == kFixedHomeTownLayout) {
            if (district.stableId == "electronics" || district.stableId == "clothes")
                label.y += 14;
            if (district.stableId == "east_culvert") label.x = std::min(label.x, chart.x+chart.w-56);
        }
        uiFinalTextAt(renderer_,uiTextRenderer_,label.x,label.y,homeRegionDistrictLabel(district),std::max(40.0F, 1136.0F-(label.x)),11,1);
    }

    for (const BaseGroundAssetProjection &ground :
         gameFlow_.baseGroundAssets())
    {
        const Vec2 marker = screenPoint(ground.position);
        const SDL_FRect bounds{marker.x - 2.5F, marker.y - 2.5F, 5.0F, 5.0F};
        SDL_SetRenderDrawColor(renderer_, 92, 206, 230, 245);
        SDL_RenderFillRect(renderer_, &bounds);
    }

    const Vec2 player = screenPoint(Vec2{
        world.playerPosition().x + world.playerSize().x * 0.5F,
        world.playerPosition().y + world.playerSize().y * 0.5F});
    SDL_SetRenderDrawColor(renderer_, 238, 242, 224, 255);
    SDL_RenderLine(renderer_, player.x - 7.0F, player.y,
                   player.x + 7.0F, player.y);
    SDL_RenderLine(renderer_, player.x, player.y - 7.0F,
                   player.x, player.y + 7.0F);

    uiFinalTextAt(renderer_,uiTextRenderer_,144.0F,76.0F,layout.layoutVersion==kFixedHomeTownLayout ? "小镇地图  ·  M / Esc 关闭" : "HOME REGION MAP | M/ESC CLOSE | WORLD CONTINUES",992,15,1);
    if (world.layout().layoutVersion == kFixedHomeTownLayout)
        uiFinalTextAt(renderer_,uiTextRenderer_,144,638,homeTownMapObjective(),992,13,1);
    else uiFinalTextAt(renderer_,uiTextRenderer_,144.0F,638.0F,world.canAccessStash()
            ? "WAREHOUSE LINK: CONNECTED INSIDE BASE PARCEL"
            : "WAREHOUSE LINK: DISCONNECTED OUTSIDE BASE PARCEL",992,12,1);
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
}

const Texture *App::inventoryIconFor(const ItemDefinitionId &id) const
{
    if (const auto icon = catalogWeaponIcons_.find(id); icon != catalogWeaponIcons_.end())
        return &icon->second;
    if (const auto legacy = legacyItemId(id))
        return &inventoryItemTextures_[static_cast<std::size_t>(*legacy)];
    const auto &definition = publishedContentRegistry().item(id);
    if (definition.category == ItemCategory::Medical && definition.visualAssetsPublished)
        return &inventoryItemTextures_[static_cast<std::size_t>(ItemId::Medkit)];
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

    if (definition.smokeUse || definition.fireZoneUse || definition.alarmUse)
    {
        renderAreaThrowableIcon(definition,{bounds.x,bounds.y,bounds.w,bounds.h*.66F}, alpha);
        SDL_SetRenderDrawColor(renderer_, 214,229,222,alpha);
        uiTextRenderer_.renderBox(renderer_, {bounds.x,bounds.y+bounds.h*.62F,bounds.w,bounds.h*.38F},
            compactUiItemName(definition,uiTextRenderer_.language()), {11,UiTextAlign::Center,1});
    }
    else if (texture != nullptr && texture->valid())
    {
        SDL_SetTextureAlphaMod(texture->get(), alpha);
        if (assembled && assembled->premultiplied) SDL_SetTextureColorMod(texture->get(), alpha, alpha, alpha);
        if (assembled || fitImage)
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
        else
            renderOrientedTexture(renderer_, texture->get(), bounds,
                                  definition.inventoryWidthCells * cellSize,
                                  definition.inventoryHeightCells * cellSize,
                                  asset.orientation);
        SDL_SetTextureAlphaMod(texture->get(), 255);
        if (assembled && assembled->premultiplied) SDL_SetTextureColorMod(texture->get(), 255, 255, 255);
    }
    else
    {
        switch (definition.category)
        {
        case ItemCategory::Weapon:
        case ItemCategory::MeleeWeapon:
            SDL_SetRenderDrawColor(renderer_, 94, 112, 122, alpha);
            break;
        case ItemCategory::Battery:
        case ItemCategory::Magazine:
        case ItemCategory::Ammunition:
            SDL_SetRenderDrawColor(renderer_, 116, 98, 54, alpha);
            break;
        case ItemCategory::Container:
            SDL_SetRenderDrawColor(renderer_, 78, 104, 82, alpha);
            break;
        case ItemCategory::Medical:
            SDL_SetRenderDrawColor(renderer_, 126, 68, 68, alpha);
            break;
        case ItemCategory::ProtectiveGear:
            SDL_SetRenderDrawColor(renderer_, 70, 92, 112, alpha);
            break;
        case ItemCategory::Maintenance:
            SDL_SetRenderDrawColor(renderer_, 72, 112, 106, alpha);
            break;
        default:
            SDL_SetRenderDrawColor(renderer_, 92, 80, 112, alpha);
            break;
        }
        SDL_SetRenderDrawColor(renderer_,37,47,48,static_cast<Uint8>(alpha*0.6F));
        SDL_RenderFillRect(renderer_, &bounds);
        const std::string shortName = localizeUiLabel(
            uiTextRenderer_.language(),
            compactUiItemName(definition,uiTextRenderer_.language()), 80);
        SDL_SetRenderDrawColor(renderer_, 232, 236, 232, 255);
        uiTextRenderer_.renderBox(renderer_,
                                  {bounds.x + 3, bounds.y + 3,
                                   std::max(0.0F, bounds.w - 6),
                                   std::max(0.0F, bounds.h - 24)},
                                  shortName, {12, UiTextAlign::Left, 1});
    }

    SDL_SetRenderDrawColor(renderer_, 214, 220, 214, alpha);
    SDL_RenderRect(renderer_, &bounds);
    if(showQuantity)renderItemQuantityBadge(renderer_, bounds, asset.quantity);
    if(texture && texture->valid() && bounds.w>30 && bounds.h>34) {
        SDL_SetRenderDrawColor(renderer_,224,234,229,alpha);
        uiTextRenderer_.renderBox(renderer_,{bounds.x+3,bounds.y+3,bounds.w-6,18},
            compactUiItemName(definition,uiTextRenderer_.language()),{12,UiTextAlign::Left,1});
    }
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

    for (const AssetRecord *asset : assetsInContainer(profile, container))
    {
        const auto &stored = std::get<StoredAssetLocation>(asset->location);
        const InventoryFootprint footprint = inventoryFootprint(
            publishedContentRegistry().item(asset->definitionId),
            asset->orientation);
        renderProfileAsset(
            *asset,
            SDL_FRect{
                x + static_cast<float>(stored.origin.x) * cellSize,
                y + static_cast<float>(stored.origin.y) * cellSize,
                static_cast<float>(footprint.width) * cellSize,
                static_cast<float>(footprint.height) * cellSize},
            cellSize);
        if (container.kind != ProfileContainerKind::Stash &&
            SDL_RenderClipEnabled(renderer_))
        {
            SDL_Rect c{};
            SDL_GetRenderClipRect(renderer_, &c);
            const SDL_FRect full{
                x + stored.origin.x * cellSize, y + stored.origin.y * cellSize,
                footprint.width * cellSize, footprint.height * cellSize};
            const SDL_FRect clip{
                static_cast<float>(c.x), static_cast<float>(c.y),
                static_cast<float>(c.w), static_cast<float>(c.h)};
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
            renderProfileAsset(*weapon, {x, y, footprint.width * cellSize, footprint.height * cellSize},
                cellSize);
        }
    if(container.kind==ProfileContainerKind::Stash) {
        constexpr int rowsPerPage=8;
        for(int row=0;row<size.height;row+=rowsPerPage)
            uiFinalInventoryFrame(renderer_,{x,y+row*cellSize,grid.w,std::min(rowsPerPage,size.height-row)*cellSize},pendingReturns);
    } else uiFinalInventoryFrame(renderer_,grid,pendingReturns);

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
    const AssetRecord *asset = profile.assets.find(source->instanceId);
    if (asset == nullptr)
    {
        return;
    }

    ProfileDropFeedback feedback;
    const auto target = profileInventoryInteraction_.hoveredTarget();
    const auto *canvas = activeProfileCanvas();
    const bool currentProjection = canvas && fieldKitProjection_.source == &profile &&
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
                    const auto command = dragMountCommand(profile, typedTarget.weaponAssetId, source->instanceId);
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
    renderProfileAsset(ghost, ghostBounds, ghostCell, 150);
    SDL_SetRenderDrawColor(renderer_, color.r, color.g, color.b, 255);
    SDL_RenderRect(renderer_, &ghostBounds);
    uiTextRenderer_.render(
        renderer_,
        visual->pointerPosition.x + 16.0F,
        visual->pointerPosition.y + 16.0F,
        feedback.label);
}

void App::renderMedicalWheel()
{
    if (!medicalWheelOpen_)
    {
        if (!throwableWheelOpen_ && !magazineWheelOpen_) {quickWheelEmphasis_ = {};quickWheelVisualIndex_=static_cast<std::size_t>(-1);}
        return;
    }
    renderQuickWheel(UiQuickWheelKind::Medical, medicalWheelOptions_, medicalWheelSelectedIndex_);
}

void App::renderDeveloperWeaponPanel()
{
    if (!developerWeaponPanelOpen_)
    {
        return;
    }

    const std::optional<DeveloperWeaponTuningSnapshot> tuning =
        gameSession_.developerWeaponTuning();
    const auto sdlRect = [](DeveloperPanelRect rect) noexcept
    {
        return SDL_FRect{rect.x, rect.y, rect.width, rect.height};
    };
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
    const SDL_FRect shade{0.0F, 0.0F, 1280.0F, 720.0F};
    SDL_SetRenderDrawColor(renderer_, 4, 7, 8, 175);
    SDL_RenderFillRect(renderer_, &shade);
    const SDL_FRect panel = sdlRect(developerPanelBounds());
    uiFinalPanel(renderer_,panel);

    SDL_SetRenderDrawColor(renderer_, 220, 235, 226, 255);
    uiFinalTextAt(
        renderer_,uiTextRenderer_, panel.x + 22.0F, panel.y + 18.0F,
        "DEVELOPER RUNTIME PANEL",1032,18);
    int buttonId=22000;
    const auto renderButton = [&](DeveloperPanelRect definition,bool active,const char *label) {
        const char *visible=std::string_view(label)=="RESET WEAPON PARAMETERS"
            ? (uiTextRenderer_.language()==UiLanguage::SimplifiedChinese?"重置枪械":"RESET WEAPON") : label;
        renderFoundationButton(buttonId++,sdlRect(definition),visible,true,false,active,label,12);
    };
    renderButton(
        developerFogButton(),
        developerMapFogEnabled_,
        developerMapFogEnabled_ ? "MAP FOG: ON" : "MAP FOG: OFF");
    renderButton(
        developerInfiniteAmmoButton(),
        developerInfiniteAmmoEnabled_,
        developerInfiniteAmmoEnabled_
            ? "INFINITE AMMO: ON"
            : "INFINITE AMMO: OFF");
    const std::optional<RaidHighRiskCrisisProjection> crisis =
        gameSession_.raidHighRiskCrisisProjection();
    renderButton(
        developerCrisisRevealButton(),
        developerCrisisRevealEnabled_,
        developerCrisisRevealEnabled_
            ? "CRISIS HUD: REVEALED"
            : "CRISIS HUD: NORMAL");
    renderButton(
        developerTriggerHighRiskButton(),
        crisis.has_value() && crisis->active,
        crisis.has_value() && crisis->active
            ? "HIGH RISK: ACTIVE"
            : "ACTIVATE HIGH RISK NOW");
    renderButton(
        developerResetWeaponButton(), false, "RESET WEAPON PARAMETERS");
    renderButton(
        developerPublishedCatalogButton(),
        gameSession_.developerWarehouseCatalogGranted(),
        gameSession_.developerWarehouseCatalogGranted()
            ? "PUBLISHED CATALOG: GRANTED"
            : "GRANT PUBLISHED CATALOG");
    if (gameFlow_.state() == GameFlowState::Base)
        renderButton(developerBaseSiegeButton(), gameSession_.baseDefenseActive(),
            "CREATE BASE SIEGE WARNING");
    renderButton({670, 108, 280, 34}, gameSession_.developerRangeActive(),
        gameSession_.developerRangeActive() ? "LEAVE TEST RANGE" : "ENTER COMBAT TEST RANGE");
    const std::string crisisIdentityLine = crisis.has_value()
        ? fmt::format(
              "CRISIS DEBUG: {} | DISTRICT {} | RESOURCE POINT {}",
              crisis->displayName,
              crisis->districtInstanceId,
              crisis->resourcePointInstanceId)
        : "NO FROZEN CRISIS ON THIS MAP";
    const std::string crisisPressureLine = crisis.has_value()
        ? fmt::format(
              "PRESSURE DEBUG: NEXT {:.1f}s | INTERVAL {:.0f}s | WAVE {} | CAP {} | SOURCES {}",
              crisis->nextWaveSeconds,
              crisis->waveIntervalSeconds,
              crisis->waveSize,
              crisis->activeEnemyCap,
              crisis->pressureSpawnCount)
        : "PRESSURE DEBUG: UNAVAILABLE";
    if (!tuning.has_value())
    {
        uiFinalTextAt(
            renderer_,uiTextRenderer_, panel.x + 22.0F, panel.y + 138.0F,
            "NO ACTIVE WEAPON");
        uiFinalTextAt(
            renderer_,uiTextRenderer_, panel.x + 22.0F, 684.0F,
            "CLICK OPTIONS | F10 / ESC CLOSE",1032,12);
        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
        return;
    }

    const std::string weaponLine = fmt::format(
        "{} | ASSET {} | {}",
        tuning->weaponDefinitionId.value(),
        tuning->weaponAssetId,
        tuning->overridden ? "OVERRIDDEN" : "CONTENT DEFAULT");
    uiFinalTextAt(
        renderer_,uiTextRenderer_, panel.x + 22.0F, panel.y + 138.0F,
        weaponLine.c_str(),1032,12);

    constexpr std::array<const char *,
        static_cast<std::size_t>(DeveloperWeaponParameter::Count)> labels{
        "Recoil control", "Stability", "Handling speed", "Ergonomics",
        "Accuracy", "Shot interval", "Base damage", "Effective range",
        "Maximum range", "Logical ballistic speed",
        "High-scope maximum speed", "High-scope control accel",
        "Spread per shot", "Recoil lateral ratio", "Recoil bend duration",
        "Moving spread fraction", "Sprinting spread fraction",
        "Reticle motion spread rate",
        "Near-distance spread scale", "Effective-range distance bloom",
        "Right-click aim accuracy", "Right-click aim stability",
        "Weak tracer length", "Weak tracer opacity",
        "Weak tracer lifetime"};

    const WeaponUseDefinition &weapon = tuning->weaponUse;
    const WeaponHandlingParameters &handling = tuning->handling;
    for (std::size_t index{}; index < labels.size(); ++index)
    {
        const DeveloperWeaponParameter parameter =
            static_cast<DeveloperWeaponParameter>(index);
        std::string value;
        switch (parameter)
        {
        case DeveloperWeaponParameter::RecoilControl:
            value = fmt::format(
                "{}  (recoil speed {:.1f})",
                weapon.recoilControl,
                handling.recoilInitialSpeed);
            break;
        case DeveloperWeaponParameter::Stability:
            value = fmt::format(
                "{}  (max spread {:.2f} deg)",
                weapon.stability,
                handling.maximumSpreadDegrees);
            break;
        case DeveloperWeaponParameter::HandlingSpeed:
            value = fmt::format(
                "{}  (recovery {:.2f} deg/s)",
                weapon.handlingSpeed,
                handling.spreadRecoveryDegreesPerSecond);
            break;
        case DeveloperWeaponParameter::Ergonomics:
            value = fmt::format(
                "{}  (control accel {:.0f})",
                weapon.ergonomics,
                handling.reticleControlAcceleration);
            break;
        case DeveloperWeaponParameter::Accuracy:
            value = fmt::format(
                "{}  (min spread {:.2f} deg)",
                weapon.accuracy,
                handling.minimumSpreadDegrees);
            break;
        case DeveloperWeaponParameter::ShotInterval:
            value = fmt::format("{:.3f} s", weapon.shotIntervalSeconds);
            break;
        case DeveloperWeaponParameter::BaseDamage:
            value = fmt::format("{}", weapon.baseDamage);
            break;
        case DeveloperWeaponParameter::EffectiveRange:
            value = fmt::format("{:.0f} px", weapon.effectiveRange);
            break;
        case DeveloperWeaponParameter::MaximumRange:
            value = fmt::format("{:.0f} px", weapon.maximumRange);
            break;
        case DeveloperWeaponParameter::LogicalBallisticSpeed:
            value = fmt::format(
                "{:.0f} px/s", weapon.logicalBallisticSpeed);
            break;
        case DeveloperWeaponParameter::MaximumReticleSpeed:
            value = fmt::format("{:.0f} px/s", handling.maximumReticleSpeed);
            break;
        case DeveloperWeaponParameter::ReticleControlAcceleration:
            value = fmt::format(
                "{:.0f} px/s2", handling.reticleControlAcceleration);
            break;
        case DeveloperWeaponParameter::SpreadPerShot:
            value = fmt::format("{:.2f} deg", handling.spreadPerShotDegrees);
            break;
        case DeveloperWeaponParameter::RecoilLateralRatio:
            value = fmt::format("{:.2f}", handling.recoilLateralRatio);
            break;
        case DeveloperWeaponParameter::RecoilBendDuration:
            value = fmt::format(
                "{:.3f} s", handling.recoilBendDurationSeconds);
            break;
        case DeveloperWeaponParameter::MovingSpreadFraction:
            value = fmt::format("{:.2f}", handling.movingSpreadFraction);
            break;
        case DeveloperWeaponParameter::SprintingSpreadFraction:
            value = fmt::format("{:.2f}", handling.sprintingSpreadFraction);
            break;
        case DeveloperWeaponParameter::ReticleMotionSpreadRate:
            value = fmt::format(
                "{:.2f} deg/s",
                handling.reticleMotionSpreadDegreesPerSecond);
            break;
        case DeveloperWeaponParameter::NearDistanceSpreadScale:
            value = fmt::format(
                "{:.2f}", handling.nearDistanceSpreadScale);
            break;
        case DeveloperWeaponParameter::DistanceBloomAtEffectiveRange:
            value = fmt::format(
                "{:.2f}", handling.distanceBloomAtEffectiveRange);
            break;
        case DeveloperWeaponParameter::AdsAccuracyMultiplier:
            value = fmt::format(
                "{:.2f}", handling.aimDownSightsAccuracyMultiplier);
            break;
        case DeveloperWeaponParameter::AdsStabilityMultiplier:
            value = fmt::format(
                "{:.2f}", handling.aimDownSightsStabilityMultiplier);
            break;
        case DeveloperWeaponParameter::WeakTracerLength:
            value = fmt::format("{:.0f} px", handling.weakTracerLength);
            break;
        case DeveloperWeaponParameter::WeakTracerOpacity:
            value = fmt::format("{:.2f}", handling.weakTracerOpacity);
            break;
        case DeveloperWeaponParameter::WeakTracerLifetime:
            value = fmt::format(
                "{:.3f} s", handling.weakTracerLifetimeSeconds);
            break;
        case DeveloperWeaponParameter::Count:
            break;
        }

        const DeveloperPanelRect rowDefinition =
            developerParameterRow(index);
        const float rowY = rowDefinition.y + 4.0F;
        if (index == developerWeaponParameterIndex_)
        {
            const SDL_FRect selected = sdlRect(rowDefinition);
            SDL_SetRenderDrawColor(renderer_, 42, 94, 91, 235);
            SDL_RenderFillRect(renderer_, &selected);
            SDL_SetRenderDrawColor(renderer_, 136, 226, 207, 255);
            SDL_RenderRect(renderer_, &selected);
        }
        SDL_SetRenderDrawColor(renderer_, 220, 235, 226, 255);
        uiFinalText(renderer_,uiTextRenderer_,{rowDefinition.x+8,rowDefinition.y,530,19},labels[index],12,1);
        uiFinalText(renderer_,uiTextRenderer_,{660,rowDefinition.y,375,19},value,12,1);

        const SDL_FRect decrease = sdlRect(
            developerParameterDecreaseButton(index));
        const SDL_FRect increase = sdlRect(
            developerParameterIncreaseButton(index));
        renderFoundationButton(22100+static_cast<int>(index)*2,decrease,"-",true,false,false,{},12);
        renderFoundationButton(22101+static_cast<int>(index)*2,increase,"+",true,false,false,{},12);

    }

    uiFinalText(renderer_,uiTextRenderer_,{124,630,1032,16},crisisIdentityLine,11,1);
    uiFinalText(renderer_,uiTextRenderer_,{124,647,1032,16},crisisPressureLine,11,1);
    const std::string derived = fmt::format(
        "RECOIL DECEL {:.0f} | RMB AIM {:.2f}s | MOVE {:.2f}x",
        handling.recoilDeceleration,
        handling.aimDownSightsDurationSeconds,
        handling.aimDownSightsMovementMultiplier);
    uiFinalTextAt(
        renderer_,uiTextRenderer_, panel.x + 22.0F, 664.0F,
        derived.c_str(),1032,11);
    uiFinalTextAt(
        renderer_,uiTextRenderer_, panel.x + 22.0F, 684.0F,
        "CLICK ROW OR - / + | F10 / ESC CLOSE",1032,11);
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
}

void App::rebuildFieldKitProjection(const ProfileState &profile)
{
    auto &page = fieldKitProjection_;
    const auto &content = publishedContentRegistry();
    page = {};
    page.source = &profile;
    page.profileId = profile.profileId;
    page.revision = profile.revision;
    page.maxScroll = maximumProfileCarriedScroll(profile, content, carriedMetrics(fieldKit_.get()));
    profilePresentation_.chestScroll = std::clamp(profilePresentation_.chestScroll, 0, page.maxScroll);
    page.view = profilePresentation_;
    page.weightGrams = gameSession_.currentRaidCarriedWeightGrams();
    const auto views = profileGridViews(profile, true, std::nullopt, &page.view, fieldKit_.get());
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
            if (SDL_HasRectIntersectionFloat(&cell, &*view.clip))
                grid.items.push_back({asset->instanceId, cell});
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

bool App::renderFieldKit()
{
    if (!fieldKit_->draw(uiTextRenderer_.language() == UiLanguage::SimplifiedChinese)) {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Field kit unavailable. Restoring storage layout.");
        fieldKitLegacy_ = true;
        profileInventoryInteraction_.reset();
        clearProfileItemContext();
        return false;
    }
    const auto &profile = gameSession_.profileForInventoryPresentation();
    if (!fieldKitWasOpen_ || fieldKitProjection_.source != &profile ||
        fieldKitProjection_.profileId != profile.profileId || fieldKitProjection_.revision != profile.revision ||
        !sameItemContextView(fieldKitProjection_.view, profilePresentation_))
        rebuildFieldKitProjection(profile);
    const Uint64 now = SDL_GetTicks();
    const float dt = fieldKitWasOpen_ ? std::min(0.25F, static_cast<float>(now-fieldKitLastTick_)/1000.0F) : 0;
    if (!fieldKitWasOpen_) fieldKitOpenProgress_ = 0;
    fieldKitWasOpen_ = true;
    fieldKitLastTick_ = now;
    fieldKitOpenProgress_ = fieldKitReducedMotion_ ? 1.0F : std::min(1.0F, fieldKitOpenProgress_ + dt / .18F);
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
    uiTextRenderer_.setPixelStyle(true);
    renderFieldKitContents(profile);
    for (const auto &grid : fieldKitProjection_.grids)
        if (!grid.carried) renderFieldKitToolbar(grid.viewport, fieldKitProjection_.hasReturns, fieldKitProjection_.hasLegacy);
    updateProfileItemContext(0);
    if (!inventoryWeaponComponentsOpen_ && !profileContextMenu_) {
        renderFieldKitDetail(profile, dt);
        if (SDL_GetModState() & SDL_KMOD_SHIFT) renderProfileItemCard(true, false);
    }
    renderProfileDragFeedback(true, false, std::nullopt);
    if (inventoryWeaponComponentsOpen_) renderWeaponComponents();
    else renderProfileContextMenu(false);
    if (fieldKitOpenProgress_ < 1) {
        SDL_SetRenderDrawColor(renderer_, 17,19,24, static_cast<Uint8>(65 * (1-fieldKitOpenProgress_)));
        SDL_RenderFillRect(renderer_, nullptr);
    }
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
    if (includeStash && !inRaid && !externalContainerId && fieldKitActive() && renderFieldKit()) return;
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

void App::renderAlphaRaidLoot(bool visibilityPass)
{
    const auto &world = gameSession_.world();
    const auto &profile = gameSession_.profile();
    const auto &content = publishedContentRegistry();
    if (!visibilityPass) {
        if (profile.pendingRaid) renderRaidCredentialDocuments();
        if (useRaidVisibilityV6()) return;
    }
    renderEmptyPlayerCorpses(visibilityPass);
    if (visibilityPass || profile.pendingRaid || gameSession_.developerLightingPreset() == DeveloperLightingPreset::HybridFireMelee)
        renderRaidVolatileBarrels(visibilityPass);

    const auto draw = [&](Rect bounds, const UiRaidVisibilityV6::ItemPainter &paint) {
        if (visibilityPass) return raidVisibilityV6_.drawItem(renderer_,bounds,paint);
        if (!world.raidBoundsObservable(bounds)) return false;
        paint({bounds.position.x,bounds.position.y,bounds.size.x,bounds.size.y});
        return true;
    };
    const auto footprint = [](Vec2 center, Vec2 size) {
        return Rect{{center.x-size.x*0.5F,center.y-size.y*0.5F},size};
    };
    const auto canOpen = [&](AssetInstanceId id, Vec2 center, bool full) {
        if (inventoryOverlayState_.isOpen()) return false;
        if (!full) {
            if (!visibilityPass) return false;
            const Vec2 p = world.player().position();
            const float half = world.player().size()*0.5F;
            // Cheap broad phase only. The service owns the actual reach,
            // observation and interaction restrictions.
            constexpr float hintScan = 96.0F;
            if (std::abs(p.x+half-center.x) > hintScan || std::abs(p.y+half-center.y) > hintScan ||
                raidVisibilityV6_.exposure(center).coverage <= 0.0F) return false;
        }
        return gameSession_.canOpenRaidSceneContainer(id);
    };
    const auto rectangle = [&](const SDL_FRect &body, SDL_Color fill, SDL_Color edge) {
        SDL_SetRenderDrawColor(renderer_,fill.r,fill.g,fill.b,fill.a);
        SDL_RenderFillRect(renderer_,&body);
        SDL_SetRenderDrawColor(renderer_,edge.r,edge.g,edge.b,edge.a);
        SDL_RenderRect(renderer_,&body);
    };
    const auto box = [&](const SDL_FRect &body, bool locked) {
        rectangle(body,{86,76,52,255},{224,195,123,255});
        SDL_RenderLine(renderer_,body.x,body.y+body.h/3,body.x+body.w,body.y+body.h/3);
        if (locked) {
            const SDL_FRect latch{body.x+body.w*0.42F,body.y+body.h*0.28F,body.w*0.16F,body.h*0.22F};
            SDL_RenderFillRect(renderer_,&latch);
        }
    };
    if (visibilityPass && gameSession_.developerLightingPreset()) {
        const auto marker = footprint(kDeveloperVisibilityProbe,{64,44});
        static_cast<void>(draw(marker,[&](const SDL_FRect &body) { box(body,true); }));
    }
    if (!profile.pendingRaid) return;

    const auto *clueCache = gameSession_.fieldClueCacheLoot();
    if (clueCache) renderFieldClueCache(*clueCache,visibilityPass);
    const auto recovery = gameSession_.raidSelfRecoveryProjection();
    if (recovery && !recovery->opened && world.inOutdoorRaidSpace()) {
        const auto bounds = footprint(recovery->cachePosition,{76,60});
        if (draw(bounds,[&](const SDL_FRect &body) {
            SDL_BlendMode blend{};
            SDL_GetRenderDrawBlendMode(renderer_,&blend);
            SDL_SetRenderDrawBlendMode(renderer_,SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(renderer_,196,132,72,recovery->interactionInRange ? 76 : 38);
            SDL_RenderFillRect(renderer_,&body);
            const SDL_FRect cache{body.x+8,body.y+8,60,44};
            rectangle(cache,{72,58,44,245},{232,Uint8(recovery->interactionInRange ? 206 : 166),116,255});
            SDL_RenderLine(renderer_,cache.x+8,cache.y+12,cache.x+52,cache.y+12);
            SDL_SetRenderDrawBlendMode(renderer_,blend);
        })) {
            const Vec2 p{bounds.position.x+8,bounds.position.y+8};
            renderWorldLabel(p.x,p.y-22,recovery->interactionInRange ? "LOST CACHE | HOLD F" : "LOST CACHE");
            if (recovery->interactionProgress > 0.0F) {
                const SDL_FRect track{p.x,p.y+49,60,6};
                const SDL_FRect bar{track.x,track.y,track.w*recovery->interactionProgress,track.h};
                SDL_SetRenderDrawColor(renderer_,40,34,28,220);
                SDL_RenderFillRect(renderer_,&track);
                SDL_SetRenderDrawColor(renderer_,236,190,92,255);
                SDL_RenderFillRect(renderer_,&bar);
            }
        }
    }

    const auto *pursuit = lostWeaponPursuit(profile);
    const auto &space = world.activeRaidSpaceId();
    const auto corpseBody = [&](const SDL_FRect &body,SDL_Color accent) {
        rectangle(body,{86,63,58,255},accent);
        SDL_RenderLine(renderer_,body.x+12,body.y+10,body.x+body.w-12,body.y+10);
    };
    for (const auto &[id,asset] : profile.assets.records()) {
        if (const auto *scene = std::get_if<RaidSceneContainerAssetLocation>(&asset.location);
            scene && scene->spaceId == space) {
            if (pursuit && pursuit->corpseAssetId == id) {
                if (!pursuit->deathPosition || !world.lostWeaponCorpseObservable()) continue;
                const auto body = footprint(*pursuit->deathPosition,{52,20});
                const bool full = draw(body,[&](const SDL_FRect &r) { corpseBody(r,{244,230,180,255}); });
                const bool open = canOpen(id,*pursuit->deathPosition,full);
                if (full || open) {
                    renderWorldLabel(body.position.x,body.position.y-20,pursuit->claimed ? "EMPTY CORPSE" :
                        open ? "F: SEARCH CORPSE" : "LOST WEAPON CORPSE");
                }
                continue;
            }
            const bool sealed = gameSession_.isRaidFreightCrate(id);
            const bool locked = sealed && !profile.pendingRaid->sealedFreightCrate->unlocked;
            const auto bounds = footprint(scene->position,{48,36});
            const bool full = draw(bounds,[&](const SDL_FRect &body) { box(body,locked); });
            const bool open = canOpen(id,scene->position,full);
            if (full || open) {
                const char *label = sealed ? (locked ? "SEALED CRATE | LOCKED" :
                    open ? "F: OPEN SEALED CRATE" : "SEALED FREIGHT CRATE") :
                    open ? "F: OPEN STORAGE" : "SCENE STORAGE";
                renderWorldLabel(bounds.position.x,bounds.position.y-20,label);
            }
            continue;
        }
        if (const auto *corpse = std::get_if<RaidCorpseContainerAssetLocation>(&asset.location);
            corpse && corpse->deathPosition && corpse->spaceId == space) {
            const auto body = footprint(*corpse->deathPosition,{52,20});
            const bool full = draw(body,[&](const SDL_FRect &r) { corpseBody(r,{191,164,150,255}); });
            const bool canSearch = canOpen(id,*corpse->deathPosition,full);
            if (!full && !canSearch) continue;
            const bool empty = assetsInContainer(profile,ProfileContainerId::compartment(id,0)).empty();
            const char *label = canSearch ? "F: SEARCH CORPSE" : empty ? "EMPTY CORPSE" : "SEARCHABLE CORPSE";
            if (corpse->sourceKind == RaidCorpseSourceKind::ArmedScavenger)
                label = empty ? "EMPTY SCAVENGER CORPSE" : canSearch ? "F: SEARCH SCAVENGER CORPSE" : "SCAVENGER CORPSE";
            else if (corpse->sourceKind == RaidCorpseSourceKind::FireSupport)
                label = canSearch ? "F: SEARCH TEAMMATE CORPSE" : empty ? "EMPTY TEAMMATE CORPSE" : "TEAMMATE CORPSE";
            renderWorldLabel(body.position.x,body.position.y-20,label);
            continue;
        }
        if (const auto *drop = std::get_if<RaidDroppedBatteryLocation>(&asset.location);
            drop && drop->spaceId == space) {
            const auto body = footprint(drop->position,{20,14});
            if (draw(body,[&](const SDL_FRect &r) { rectangle(r,{160,154,86,255},{230,224,168,255}); }))
                renderWorldLabel(body.position.x-12,body.position.y-24,
                    world.raidBoundsObservable(body) ? "USED BATTERY | F" : "USED BATTERY");
        }
    }

    for (const auto id : gameSession_.droppedRaidBackpackIds()) {
        const auto *asset = profile.assets.find(id);
        const auto *drop = asset ? std::get_if<RaidDroppedBackpackLocation>(&asset->location) : nullptr;
        if (!drop || drop->spaceId != space || drop->raidId != profile.pendingRaid->raidId ||
            !profile.pendingRaid->backpackRecoveryEnabled ||
            (!visibilityPass && !gameSession_.observableRaidBackpackPosition(id))) continue;
        const Rect body = raidBackpackGroundBounds(drop->position);
        if (draw(body,[&](const SDL_FRect &r) {
            rectangle(r,{78,98,78,255},{205,224,187,255});
            SDL_RenderLine(renderer_,r.x+3,r.y+9,r.x+r.w-3,r.y+9);
            SDL_RenderLine(renderer_,r.x+r.w*0.5F,r.y+9,r.x+r.w*0.5F,r.y+13);
        })) renderWorldLabel(body.position.x,body.position.y-20,
            gameSession_.observableRaidBackpackPosition(id) ? "BACKPACK | E" : "BACKPACK");
    }
    for (const auto id : gameSession_.droppedRaidMagazineIds()) {
        const auto *asset = profile.assets.find(id);
        const auto *drop = asset ? std::get_if<RaidDroppedMagazineLocation>(&asset->location) : nullptr;
        if (!drop || drop->spaceId != space || drop->raidId != profile.pendingRaid->raidId) continue;
        const auto body = footprint(drop->position,{10,20});
        if (draw(body,[&](const SDL_FRect &r) { rectangle(r,{102,115,106,255},{208,222,204,255}); }))
            renderWorldLabel(body.position.x-16,body.position.y-22,
                world.raidBoundsObservable(body) ? "MAGAZINE | F" : "MAGAZINE");
    }
    for (const auto &loot : profile.pendingRaid->loot) {
        if ((clueCache && loot.assetId == clueCache->assetId) || loot.spaceId != space ||
            (loot.requiresHighRisk && world.raidSession().phase() != RaidPhase::HighRisk)) continue;
        const auto *asset = profile.assets.find(loot.assetId);
        const auto *ground = asset ? std::get_if<RaidGroundAssetLocation>(&asset->location) : nullptr;
        if (!ground || ground->raidId != profile.pendingRaid->raidId) continue;
        const auto &definition = content.item(asset->definitionId);
        const auto body = footprint(loot.position,definition.worldRenderSize);
        const auto paint = [&](const SDL_FRect &destination) {
            if (definition.definitionId == kFreightCrateKeyId) {
                const float middle = destination.y+destination.h*0.5F;
                const SDL_FRect bow{destination.x+3,middle-4,8,8};
                const float bit = destination.x+destination.w-3;
                SDL_SetRenderDrawColor(renderer_,238,214,132,255);
                SDL_RenderRect(renderer_,&bow);
                SDL_RenderLine(renderer_,bow.x+bow.w,middle,bit,middle);
                SDL_RenderLine(renderer_,bit,middle,bit,middle+4);
                SDL_RenderLine(renderer_,bit-4,middle,bit-4,middle+3);
                return;
            }
            const auto *assembly = definition.weaponUse
                ? gunsmithArt_.sprite(renderer_,profile,content,asset->instanceId) : nullptr;
            const Texture *icon = nullptr;
            if (assembly) icon = &assembly->texture;
            else if (const auto legacy = legacyItemId(asset->definitionId))
                icon = &worldItemTextures_[static_cast<std::size_t>(*legacy)];
            else if (const auto it = catalogWorldIcons_.find(asset->definitionId); it != catalogWorldIcons_.end())
                icon = &it->second;
            bool rendered = false;
            if (icon && icon->valid()) {
                if (definition.weaponUse || definition.weaponComponent) {
                    const auto src = assembly ? assembly->content : icon->contentBounds();
                    const auto fit = fitInventoryTexture(src.w,src.h,
                        {destination.x,destination.y,destination.w,destination.h},ItemOrientation::Degrees0,1.0F);
                    const SDL_FRect dst{fit.x,fit.y,fit.width,fit.height};
                    rendered = SDL_RenderTexture(renderer_,icon->get(),&src,&dst);
                } else {
                    rendered = SDL_RenderTexture(renderer_,icon->get(),nullptr,&destination);
                }
            }
            if (!rendered) rectangle(destination,{176,142,76,255},{238,214,132,255});
        };
        if (!draw(body,paint)) continue;
        const bool key = definition.definitionId == kFreightCrateKeyId;
        if (key || (loot.requiresHighRisk && asset->definitionId == kBlockadeSalvageItemId &&
            profile.pendingRaid->highRiskCrisis && profile.pendingRaid->highRiskCrisis->roadBlockade))
            renderWorldLabel(body.position.x,body.position.y-20,definition.displayName);
        if (!key)
            renderItemQuantityBadge(renderer_,{body.position.x,body.position.y,body.size.x,body.size.y},asset->quantity);
    }
}

void App::renderRaidSpacePortal(bool useVisibilityField)
{
    for (const RaidSpacePortalProjection &portal :
         gameSession_.world().visibleRaidSpacePortals())
    {
        if (useVisibilityField && !raidVisibilityV6_.visibleLandmarkFace(
                {portal.bounds.position, portal.bounds.size})) continue;
        const SDL_FRect bounds{
            portal.bounds.position.x,
            portal.bounds.position.y,
            portal.bounds.size.x,
            portal.bounds.size.y};
        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(
            renderer_, 50, portal.interactionInRange ? 116 : 82, 105,
            portal.interactionInRange ? 118 : 70);
        SDL_RenderFillRect(renderer_, &bounds);
        SDL_SetRenderDrawColor(
            renderer_, 112, portal.interactionInRange ? 230 : 162, 192, 255);
        SDL_RenderRect(renderer_, &bounds);
        const SDL_FRect inset{
            bounds.x + 5.0F,
            bounds.y + 5.0F,
            std::max(0.0F, bounds.w - 10.0F),
            std::max(0.0F, bounds.h - 10.0F)};
        SDL_RenderRect(renderer_, &inset);
        const std::string label = portal.returnsOutside
            ? "OUTDOOR | F EXIT"
            : fmt::format("{} | F ENTER", portal.displayName);
        renderWorldLabel(bounds.x + 8.0F, bounds.y + 8.0F, label.c_str());
    }
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
}

void App::renderDeveloperPerformanceOverlay()
{
    if(!developerPerformanceOverlayOpen_)return;
    const SDL_FRect panel{656,12,608,408};uiFinalPanel(renderer_,panel);
    uiFinalText(renderer_,uiTextRenderer_,{670,20,580,26},"RAID PERFORMANCE | F9 CLOSE",16,1);
    if(performanceOverlayLines_.front().empty())uiFinalText(renderer_,uiTextRenderer_,{670,50,580,26},"NO FRAME SAMPLES",13,1);
    else for(std::size_t i=0;i<performanceOverlayLines_.size();++i)
        uiFinalText(renderer_,uiTextRenderer_,{670,50+31.0F*static_cast<float>(i),580,31},performanceOverlayLines_[i],11,2);
    uiFinalText(renderer_,uiTextRenderer_,{670,308,580,20},fmt::format("Flow: {} | Session: {} | Raid {}",gameFlowStateName(gameFlow_.state()),gameSessionStateName(gameSession_.state()),gameSession_.raidNumber()),11,1);
    uiFinalText(renderer_,uiTextRenderer_,{670,330,580,20},fmt::format("Settlement: {} | Score: {}",raidSettlementStateName(gameSession_.settlement().state()),gameSession_.world().score()),11,1);
    const auto camera=raidWorldCameraOffset();
    const auto &actors=gameSession_.world().enemies();
    const auto actor=std::find_if(actors.begin(),actors.end(),[&](const Enemy &e){const auto b=e.bounds();return !e.isDead() && b.position.x<camera.x+kWindowWidth && b.position.y<camera.y+kWindowHeight && b.position.x+b.size.x>camera.x && b.position.y+b.size.y>camera.y && (!gameSession_.world().isAlphaRaidWorld() || gameSession_.world().raidEnemyObservable(e.combatTargetId()));});
    const std::string ai=actor==actors.end()?"Enemy AI: none":fmt::format("Visible target AI | {} | {} | Move {} {:.0f}",enemyAwarenessStateName(actor->awarenessState()),enemyTacticalRoleName(actor->tacticalRole()),enemyMovementStateName(actor->movementState()),actor->movementSpeed());
    uiFinalText(renderer_,uiTextRenderer_,{670,352,580,40},ai,11,2);
}

void App::refreshDeveloperPerformanceOverlay()
{
    const FramePerformanceSummary performance = framePerformance_.summary();
    if (performance.sampleCount == 0U)
    {
        performanceOverlayLines_ = {};
        return;
    }
    const RaidSimulationWorkload workload =
        gameFlow_.state() == GameFlowState::Raid
        ? gameSession_.world().simulationWorkloadLastUpdate()
        : RaidSimulationWorkload{};
    const float averageFps = performance.average.totalMilliseconds > 0.0F
        ? 1000.0F / performance.average.totalMilliseconds
        : 0.0F;
    const auto timings = [](const FramePhaseDurations &sample)
    {
        return fmt::format(
            "{:.2f}/{:.2f}/{:.2f}/{:.2f}/{:.2f}",
            sample.eventMilliseconds,
            sample.updateMilliseconds,
            sample.renderMilliseconds,
            sample.pacingMilliseconds,
            sample.totalMilliseconds);
    };
    const std::string header = fmt::format(
        "FRAME EVENT/UPDATE/PRESENT/PACING/TOTAL MS | {:.0f} FPS | {} SAMPLES",
        averageFps,
        performance.sampleCount);
    const std::string pacing = fmt::format(
        "PACING {} | TARGET {:.1f} HZ",
        framePacingConfiguration_.mode == FramePacingMode::VSync
            ? "VSYNC + DEADLINE"
            : "SOFTWARE DEADLINE",
        framePacingConfiguration_.targetRefreshHz);
    const std::string average =
        "AVG  " + timings(performance.average);
    const std::string percentile =
        "P95  " + timings(performance.percentile95);
    const std::string maximum =
        "MAX  " + timings(performance.maximum);
    const std::string simulation = fmt::format(
        "SIM ENEMIES {} | BLOCKERS {} | SUBSTEPS {}",
        workload.activeEnemies,
        workload.activeBlockers,
        workload.enemySubsteps);
    const std::string navigation = fmt::format(
        "NAV QUERY {} | DEFERRED {} | NEIGHBOR {}",
        workload.navigationQueries,
        workload.navigationRefreshesDeferred,
        workload.neighborCandidatesExamined);
    const std::string collision = fmt::format(
        "LOS TESTS {} | MOVE TESTS {}",
        workload.lineOfSightBlockersExamined,
        workload.movementBlockersExamined);
    performanceOverlayLines_ = {
        header, average, percentile, maximum,
        pacing, simulation, navigation, collision};
}

void App::renderBaseKitchenWater()
{
    const auto language=uiTextRenderer_.language();const auto tr=[&](auto en,auto zh){return uiBaseManagementText(language,en,zh);};
    const auto &profile=gameSession_.profile();const auto &content=publishedContentRegistry();
    const auto facts=projectUiBaseKitchenFacts(profile,content);
    uiFinalPanel(renderer_,{40,70,1200,636});
    uiFinalTextAt(renderer_,uiTextRenderer_,80,94,tr("KITCHEN & WATER","厨房与净水"),950,26);
    uiFinalTextAt(renderer_,uiTextRenderer_,80,140,fmt::format(fmt::runtime(tr("{} · Level {}","{} · 等级 {}")),
        facts.installed?tr("Installed","已安装"):tr("Inactive","未启用"),facts.level),1100,14);
    uiFinalTextAt(renderer_,uiTextRenderer_,80,171,tr("Current resource status. This facility has no separate cooking or water-production operation.",
        "查看当前资源与需求；本设施当前没有独立烹饪或净水操作。"),1100,14,2);
    const std::array values{facts.pool.food,facts.pool.hygiene,facts.pool.morale,facts.pool.security};
    const std::array demand{facts.demand.food,facts.demand.hygiene,facts.demand.morale,facts.demand.security};
    const std::array shortage{facts.lastShortfall.food,facts.lastShortfall.hygiene,facts.lastShortfall.morale,facts.lastShortfall.security};
    const std::array names{tr("Rations","口粮"),tr("Hygiene","卫生"),tr("Operations support","运营支持"),tr("Security","安保")};
    for(std::size_t i=0;i<values.size();++i) {
        const SDL_FRect card{80+static_cast<float>(i%2)*288,222+static_cast<float>(i/2)*140,272,124};uiFinalPanel(renderer_,card);
        uiFinalTextAt(renderer_,uiTextRenderer_,card.x+16,card.y+12,names[i],240,16);
        uiFinalTextAt(renderer_,uiTextRenderer_,card.x+16,card.y+43,fmt::format("{} / {}",values[i],kMaximumBaseResource),240,20);
        uiFinalTextAt(renderer_,uiTextRenderer_,card.x+16,card.y+80,fmt::format(fmt::runtime(tr("Daily {} · Last shortfall {}","每日需求 {} · 上次缺口 {}")),demand[i],shortage[i]),240,12);
        const SDL_FRect track{card.x+16,card.y+109,240,3},fill{track.x,track.y,track.w*std::clamp(static_cast<float>(values[i])/kMaximumBaseResource,0.0F,1.0F),track.h};
        SDL_SetRenderDrawColor(renderer_,49,65,64,255);SDL_RenderFillRect(renderer_,&track);
        SDL_SetRenderDrawColor(renderer_,125,194,170,255);SDL_RenderFillRect(renderer_,&fill);
    }
    uiFinalPanel(renderer_,{680,222,518,264});
    uiFinalTextAt(renderer_,uiTextRenderer_,700,238,tr("DAILY STATUS","每日状态"),478,18);
    const auto &clock=facts.clock;
    const auto &morale=profile.baseMorale;
    const auto &event=content.baseCommunityEvent(profile.baseCommunityEvent.definitionId);
    const std::string status=fmt::format(fmt::runtime(tr("Day {}  {:02}:{:02}\nNext daily need: {}h {:02}m\nResolved daily cycles: {}\nOperations: {}\nResident morale: {} · {}\nCurrent event: {} ({:+})",
        "第 {} 天  {:02}:{:02}\n下次日需求：{}小时 {:02}分\n已结算日需求：{}次\n基地运转：{}\n居民士气：{} · {}\n当前事件：{} ({:+})")),
        clock.day,clock.hour,clock.minute,clock.minutesUntilNextDay/60,clock.minutesUntilNextDay%60,facts.dailyCycles,
        localizeUiText(language,baseOperationalTierName(facts.operations.tier)),localizeUiText(language,baseMoraleTierName(morale.tier)),
        uiBaseMoraleTrendTitle(morale.trend,language),localizeUiText(language,event.displayName),event.moraleEffect);
    uiFinalText(renderer_,uiTextRenderer_,{700,276,478,194},status,14,9);
    const auto wishes=projectBasePriorities(profile,content);
    const auto fulfilled=std::count_if(wishes.begin(),wishes.end(),[](const auto &wish){return wish.fulfilled;});
    uiFinalTextAt(renderer_,uiTextRenderer_,80,536,fmt::format(fmt::runtime(tr("Wishes fulfilled {}/{} · Production duration {}%","已完成愿望 {}/{} · 生产时长 {}%")),fulfilled,wishes.size(),
        baseManufacturingDurationPercent(morale.tier,content.baseMorale())),1100,15);
    uiFinalTextAt(renderer_,uiTextRenderer_,80,574,tr("Use Resources & Needs for supply authorization, wish contributions and building materials. Items keep their original location until an existing transaction consumes them.",
        "供给授权、愿望提交与建设材料处理仍在「资源分配与需求」。物品继续保留原位置，直至原有事务实际消耗。"),1100,14,2);
    if(!uiMessage_.empty())uiFinalTextAt(renderer_,uiTextRenderer_,80,628,uiMessage_,1100,13,2);
    uiFinalTextAt(renderer_,uiTextRenderer_,80,677,tr("Esc · close","Esc · 关闭"),1100,13);
}

void App::renderBase()
{
    bool wheelBackdrop=medicalWheelOpen_ || throwableWheelOpen_ || magazineWheelOpen_;
    if(wheelBackdrop && !quickWheelBackdrop_.begin(renderer_)) {
        medicalWheelOpen_=false;medicalWheelOptions_.clear();cancelThrowableUi();cancelMagazineWheel();
        uiMessage_="QUICK WHEEL BACKDROP UNAVAILABLE";wheelBackdrop=false;
    }
    renderBaseWorld();
    if(wheelBackdrop) {
        if(quickWheelBackdrop_.compose()) {
            renderMedicalWheel();
            if(throwableWheelOpen_)renderQuickWheel(UiQuickWheelKind::Throwable,throwableWheelOptions_,throwableWheelSelected_);
            if(magazineWheelOpen_)renderQuickWheel(UiQuickWheelKind::Magazine,magazineWheelOptions_,magazineWheelSelectedIndex_);
        } else {
            medicalWheelOpen_=false;medicalWheelOptions_.clear();cancelThrowableUi();cancelMagazineWheel();
            uiMessage_="QUICK WHEEL BACKDROP UNAVAILABLE";
        }
        return;
    }
    if (!baseConstructionPanelOpen_ && !basePlacementState_.has_value() &&
        !baseFixedFacilityPlacementState_.has_value())
        renderAimCrosshair();

    renderBaseDailyHud();
    renderBasePlayerActionHud();
    renderBaseFeedback();
    renderBaseSiegeQueuedNotice();

    std::string goal;
    switch (gameSession_.profile().tutorial)
    {
    case TutorialProgress::FindStorage:
        goal = "OBJECTIVE: FIND STORAGE";
        break;
    case TutorialProgress::PrepareLoadout:
    {
        const LoadoutReadinessProjection readiness = projectLoadoutReadiness(
            gameSession_.profile(),
            publishedContentRegistry(),
            LoadoutArchetypeDefinitionId{
                "loadout_archetype.light_scavenger"});
        std::string gaps;
        const auto appendGap = [&](const char *label)
        {
            if (!gaps.empty())
            {
                gaps += '/';
            }
            gaps += label;
        };
        for (const LoadoutReadinessIssue issue : readiness.issues)
        {
            switch (issue)
            {
            case LoadoutReadinessIssue::Weapon:
                appendGap("[WEAPON]");
                break;
            case LoadoutReadinessIssue::CompatibleAmmunition:
                appendGap("[AMMO]");
                break;
            case LoadoutReadinessIssue::BodyArmor:
                appendGap("[ARMOR]");
                break;
            case LoadoutReadinessIssue::ChestRig:
                appendGap("[RIG]");
                break;
            case LoadoutReadinessIssue::Backpack:
                appendGap("[PACK]");
                break;
            }
        }
        goal = fmt::format(
            "OBJECTIVE: PREPARE LIGHT LOADOUT | NEED {} | AMMO {}/{}",
            gaps,
            readiness.compatibleRoundCount,
            readiness.minimumCompatibleRounds);
        break;
    }
    case TutorialProgress::FindRaidGate:
        goal = "OBJECTIVE: FIND RAID GATE";
        break;
    case TutorialProgress::Complete:
        break;
    }
    const auto &founding = gameSession_.profile().homeFounding;
    if (!founding.established)
        goal = founding.hintsDismissed ? "" : "SURVEY THREE SITES | M MAP | E INSPECT | H HIDE HINTS";
    else if (!founding.plots.empty())
        goal.clear(); // The contextual first-Raid card owns new-profile guidance.
    const bool ordinaryHud = !baseConstructionPanelOpen_ && !basePlacementState_ &&
        !baseFixedFacilityPlacementState_ && !inventoryOverlayState_.isOpen() &&
        !gameFlow_.activeBaseFacility() && !tacticalMapOpen_ && !baseSiegeWarningVisible();
    if (ordinaryHud && founding.established && founding.plots.empty() && !goal.empty()) {
        uiFinalPanel(renderer_, {330,22,620,72});
        uiFinalText(renderer_, uiTextRenderer_, {346,32,588,52}, goal, 14, 2);
    }
    if (const auto facility = gameFlow_.activeBaseFacility())
    {
        switch (*facility)
        {
        case BaseFacilityKind::Storage:
            renderBaseStorage();
            break;
        case BaseFacilityKind::Supply:
            renderBaseSupply();
            break;
        case BaseFacilityKind::Allocation:
            renderBaseAllocation();
            break;
        case BaseFacilityKind::Medical:
            renderBaseMedicalService();
            break;
        case BaseFacilityKind::Dormitory:
            renderBaseDormitory();
            break;
        case BaseFacilityKind::KitchenWater:
            renderBaseKitchenWater();
            break;
        case BaseFacilityKind::Workshop:
            renderBaseWorkshop();
            break;
        case BaseFacilityKind::Generator:
            renderBaseGenerator();
            break;
        case BaseFacilityKind::RaidGate:
            renderBaseDeployment();
            break;
        }
    }
    if (inventoryOverlayState_.isOpen())
    {
        renderProfileInventory(
            inventoryOverlayState_.showsExternalContainer() &&
                !openedBaseGroundContainerId_.has_value(),
            false,
            openedBaseGroundContainerId_);
    }
    renderHomeRegionMap();
    renderBaseConstructionPanel();
    renderBaseOperationNotices();
    renderBaseSiegeWarning();
    renderBaseDefenseHud();
    if (homeFoundingPrompt_)
    {
        const auto *plot = homePlotDefinition(*homeFoundingPrompt_,founding.layoutVersion);
        if (plot)
        {
            uiFinalPanel(renderer_, {310,220,660,255}, true);
            uiFinalTextAt(renderer_,uiTextRenderer_,340,240,"ESTABLISH YOUR ONLY MAIN BASE HERE?",600,20);
            uiFinalTextAt(renderer_,uiTextRenderer_,340,277,plot->name,600,16);
            uiFinalText(renderer_,uiTextRenderer_,{340,307,600,60},plot->description,14,3);
            uiFinalTextAt(renderer_,uiTextRenderer_,340,375,"One core / one starter budget / existing items kept",600,12);
            renderFoundationButton(23001,{370,405,240,42},"ENTER - ESTABLISH",true,false,false,{},14);
            renderFoundationButton(23002,{660,405,240,42},"ESC - KEEP LOOKING",true,false,false,{},14);
        }
    }
}

void App::renderBaseOperationNotices()
{
    if(baseOperationNotices_.empty() || gameFlow_.activeBaseFacility() ||
       inventoryOverlayState_.isOpen() || tacticalMapOpen_ || baseConstructionPanelOpen_ ||
       baseFacilityContextMenu_ || selectedBasePlacedAssetId_ || selectedBaseFixedFacility_ ||
       homeFoundingPrompt_ || developerWeaponPanelOpen_ || developerRangePanelOpen_ || pauseMenu_.isOpen())return;
    for(std::size_t i=0;i<baseOperationNotices_.size();++i){
        const auto &notice=baseOperationNotices_[i];const SDL_FRect row{896,142+54.0F*static_cast<float>(i),368,48};
        uiFinalPanel(renderer_,row);
        const char *label="FACILITY UPGRADE COMPLETE";
        if(notice.kind==BaseOperationNoticeKind::Manufacturing)label="MANUFACTURING COMPLETE | OUTPUT READY";
        else if(notice.kind==BaseOperationNoticeKind::ArmorRepairResearch)label="ARMOR REPAIR RECIPE UNLOCKED";
        else if(notice.kind==BaseOperationNoticeKind::ResidentTreatment)label="RESIDENT TREATMENT COMPLETE";
        uiFinalText(renderer_,uiTextRenderer_,{row.x+12,row.y+5,row.w-24,38},fmt::format("{} | {}",label,baseFacilityName(notice.facility)),12,2);
    }
}

void App::renderBaseSiegeQueuedNotice()
{
    const auto threat=gameSession_.baseThreatProjection();if(!threat.siegeQueued)return;
    const auto language=uiTextRenderer_.language();const auto tr=[&](auto en,auto zh){return uiBaseManagementText(language,en,zh);};
    const SDL_FRect box{330,82,620,46};uiFinalPanel(renderer_,box,true);
    uiFinalTextAt(renderer_,uiTextRenderer_,box.x+14,box.y+3,
        fmt::format(fmt::runtime(tr("Siege queued · Safety {}","围攻已排队 · 安全期 {}")),uiBaseRemainingTime(threat.safeMinutesRemaining,language)),box.w-28,13);
    uiFinalTextAt(renderer_,uiTextRenderer_,box.x+14,box.y+24,tr("Raids remain available · 3-minute warning after safety","仍可出击 · 安全期结束后进入3分钟预警"),box.w-28,12);
}

void App::renderBaseSiegeWarning()
{
    const auto threat=gameSession_.baseThreatProjection();if(!threat.warningActive || gameSession_.baseDefenseActive() || gameSession_.baseDailySaveBlocked())return;
    const auto language=uiTextRenderer_.language();const auto tr=[&](auto en,auto zh){return uiBaseManagementText(language,en,zh);};
    if(!baseSiegeWarningVisible()) {
        renderFoundationButton(20400,base_siege_warning_layout::banner,fmt::format(fmt::runtime(tr("Siege {:02}:{:02} · F6 / click to reopen","围攻预警 {:02}:{:02} · F6 / 点击重开")),
            threat.warningRemainingSeconds/60,threat.warningRemainingSeconds%60),true,true,false,{},14);return;
    }
    SDL_SetRenderDrawBlendMode(renderer_,SDL_BLENDMODE_BLEND);SDL_SetRenderDrawColor(renderer_,8,14,16,212);
    const SDL_FRect shade{0,0,1280,720};SDL_RenderFillRect(renderer_,&shade);
    uiFinalPanel(renderer_,{330,190,620,390},true);
    uiFinalTextAt(renderer_,uiTextRenderer_,356,211,tr("BASE SIEGE WARNING","基地围攻预警"),526,22);
    const auto timer=threat.warningRemainingSeconds?fmt::format(fmt::runtime(tr("Prepare {:02}:{:02}","准备时间 {:02}:{:02}")),threat.warningRemainingSeconds/60,threat.warningRemainingSeconds%60):
        tr("Preparation complete · Confirm a defense option","准备时间已到 · 请选择防守方式");
    uiFinalTextAt(renderer_,uiTextRenderer_,356,248,timer,568,16);
    uiFinalTextAt(renderer_,uiTextRenderer_,356,278,fmt::format(fmt::runtime(tr("Threat · Raid {} / Population {} / Site {}","威胁来源 · 对局 {} / 人口 {} / 地点 {}")),
        threat.raidThreatUnits,threat.populationThreatUnits,threat.siteThreatUnits),568,13);
    const auto defense=gameSession_.baseAutoDefensePlan();
    uiFinalTextAt(renderer_,uiTextRenderer_,356,307,fmt::format(fmt::runtime(tr("Auto · Security {}/{} · {}","自动防守 · 安保 {}/{} · {}")),defense.availableSecurity,defense.requiredSecurity,
        defense.projectedSuccess?tr("Success projected","预计成功"):tr("Public-loss risk","有公共损失风险")),568,14);
    uiFinalTextAt(renderer_,uiTextRenderer_,356,335,base_siege_warning_layout::fortificationCostText(defense),568,12);
    uiFinalTextAt(renderer_,uiTextRenderer_,356,358,tr("Success: material +8, morale support, 7 safe days.","成功：材料 +8、士气支持、7天安全期。"),568,13);
    uiFinalTextAt(renderer_,uiTextRenderer_,356,381,tr("Failure: limited public loss, 12 safe days; personal gear stays.","失败：有限公共损失、12天安全期；个人装备保留。"),568,13);
    uiFinalTextAt(renderer_,uiTextRenderer_,356,404,threat.autoDefensePresetSaved?
        tr("Saved preset resolves at deadline.","已有预设将在倒计时结束时自动执行。"):
        tr("First siege waits for your choice.","首次围攻会等待你明确选择。"),568,13);
    uiFinalTextAt(renderer_,uiTextRenderer_,356,431,tr("Manual: real ammo / medicine; no Security fee.","亲自防守：消耗真实弹药和药品；不收安保费用。"),568,13);
    renderFoundationButton(20401,base_siege_warning_layout::automatic,tr("Auto defense","自动防守"),defense.canCommit,true,false,localizeUiText(language,defense.message),17);
    const auto &warning=gameSession_.profile().baseDefenseWarning;
    const bool manualAvailable=!warning || warning->layout.has_value();
    renderFoundationButton(20402,base_siege_warning_layout::manual,manualAvailable?tr("Defend personally","亲自防守"):tr("Manual unavailable","亲自防守不可用"),manualAvailable,false,false,
        manualAvailable?std::string{}:tr("No legal defense approach. Auto defense remains available.","没有合法防守进路，仍可选择自动防守。"),17);
    renderFoundationButton(20403,base_siege_warning_layout::close,"X",true,false,false,{},14);
    if(!uiMessage_.empty()) {
        // Error reasons are never compressed into the countdown/button area.
        // Keep controls at their shared original rectangles; expand the error
        // into a separate scrollable panel below the modal.
        const SDL_FRect error{330,584,620,112};uiFinalPanel(renderer_,error,true);
        if(baseFinalFeedbackKey_!=uiMessage_){baseFinalFeedbackKey_=uiMessage_;baseFinalFeedbackScroll_=0;}
        renderUiBaseManagementFeedback(renderer_,uiTextRenderer_,{error.x+14,error.y+9,error.w-28,error.h-18},uiMessage_,baseFinalFeedbackScroll_);
    } else uiFinalTextAt(renderer_,uiTextRenderer_,356,543,tr("Esc / X · Keep preparing; countdown continues","Esc / X · 继续准备，倒计时保持推进"),568,13);
    SDL_SetRenderDrawBlendMode(renderer_,SDL_BLENDMODE_NONE);
}

std::optional<App::RaidChalkContext> App::raidChalkContext() const
{
    if (!tacticalMapOpen_ || gameFlow_.state() != GameFlowState::Raid ||
        !gameSession_.world().raidSession().isActive() ||
        !supportsHospitalFloorplanRoutesContent(publishedContentRegistry().contentVersion()))
        return std::nullopt;

    const auto &raid = gameSession_.profile().pendingRaid;
    if (!raid || raid->mapDefinitionId != kHospitalFloorplanMapId ||
        raid->selfRecovery || raid->outpostRestoration ||
        raid->baseSiteClearance || raid->basePerimeterSweep)
        return std::nullopt;

    const auto &world = gameSession_.world();
    if (world.inOutdoorRaidSpace())
    {
        if (world.tacticalMap().configured())
            return RaidChalkContext{world.activeRaidSpaceId(), {world.tacticalMap().worldSize()}};
    }
    else if (const auto room = world.activeInteriorMapProjection();
             room && room->layoutKnown)
    {
        return RaidChalkContext{world.activeRaidSpaceId(), {room->worldSize}};
    }
    return std::nullopt;
}

void App::syncRaidChalkRoutes()
{
    if (!tacticalMapOpen_ && raidChalkRaidId_.empty())
        return;

    const auto &raid = gameSession_.profile().pendingRaid;
    if (!raidChalkRaidId_.empty() &&
        (gameFlow_.state() != GameFlowState::Raid || !raid ||
         raid->raidId != raidChalkRaidId_ || !gameSession_.world().raidSession().isActive()))
    {
        raidChalkRoutes_ = {};
        raidChalkPress_.cancel();
        raidChalkRaidId_.clear();
    }

    const auto context = raidChalkContext();
    if (!context || !windowHasInputFocus_ || pauseMenu_.isOpen() ||
        raidSaveProtectionVisible() || developerWeaponPanelOpen_ || quickWheelOpen())
    {
        raidChalkRoutes_.setSpace({});
        raidChalkPress_.cancel();
        return;
    }

    if (raidChalkRaidId_.empty())
        raidChalkRaidId_ = raid->raidId;
    raidChalkRoutes_.setSpace(context->space);
    if (raidChalkPress_.context != context->space.value())
        raidChalkPress_.cancel();
    if (input_.isSecondaryPointerPressed())
        raidChalkAimBlockedUntilRelease_ = true;
}

bool App::routeRaidChalkEvent(const SDL_Event &event)
{
    const bool motion = event.type == SDL_EVENT_MOUSE_MOTION;
    const bool press = event.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
    const bool release = event.type == SDL_EVENT_MOUSE_BUTTON_UP;
    if (!tacticalMapOpen_ || (!motion && !press && !release) ||
        (motion && !raidChalkRoutes_.drawing()) ||
        !windowHasInputFocus_ || raidSaveProtectionVisible() || quickWheelOpen())
        return false;

    const auto context = raidChalkContext();
    if (!context)
        return false;

    if (motion)
    {
        if (const auto point = context->chart.worldPoint({event.motion.x, event.motion.y}))
            raidChalkRoutes_.extendStroke(*point);
        else
            raidChalkRoutes_.endStroke();
        return true;
    }

    const Vec2 position{event.button.x, event.button.y};
    if (event.button.button == SDL_BUTTON_RIGHT)
    {
        const auto point = context->chart.worldPoint(position);
        if (press)
        {
            raidChalkAimBlockedUntilRelease_ = true;
            raidChalkPress_.cancel();
            if (point)
                raidChalkRoutes_.beginStroke(*point);
        }
        else
        {
            if (point)
                raidChalkRoutes_.extendStroke(*point);
            raidChalkRoutes_.endStroke();
        }
        return true;
    }

    if (event.button.button != SDL_BUTTON_LEFT)
        return false;

    input_.suppressPrimaryPointerUntilRelease();
    const bool canEdit = !raidChalkRoutes_.strokes(context->space).empty() &&
        !input_.isSecondaryPointerPressed();
    int action{};
    if (canEdit && uiContains(kRaidChalkUndo, position))
        action = kRaidChalkUndoAction;
    if (canEdit && uiContains(kRaidChalkClear, position))
        action = kRaidChalkClearAction;
    const auto key = context->space.value();
    if (press)
        raidChalkPress_.begin(action, key);
    else if (raidChalkPress_.release(action, key))
    {
        if (action == kRaidChalkUndoAction)
            raidChalkRoutes_.undo(context->space);
        else
            raidChalkRoutes_.clear(context->space);
    }
    return true;
}

void App::renderRaidChalkLines(const RaidChalkContext &context)
{
    SDL_SetRenderDrawColor(renderer_, 113, 191, 179, 255);
    std::array<SDL_FPoint, RaidChalkRoutes::kMaximumStrokePoints> screenPoints;
    for (const auto &stroke : raidChalkRoutes_.strokes(context.space))
    {
        std::transform(stroke.points.begin(), stroke.points.end(), screenPoints.begin(),
            [&](Vec2 worldPoint)
            {
                const Vec2 point = context.chart.screenPoint(worldPoint);
                return SDL_FPoint{point.x, point.y};
            });
        SDL_RenderLines(renderer_, screenPoints.data(), static_cast<int>(stroke.points.size()));
    }
}

void App::renderRaidChalkFooter(const RaidSpaceDefinitionId &space)
{
    const bool canEdit = !raidChalkRoutes_.strokes(space).empty() &&
        !input_.isSecondaryPointerPressed();
    const bool exhausted = raidChalkRoutes_.remainingLength() <= 0.0;
    SDL_SetRenderDrawColor(renderer_, 65, 81, 99, 255);
    SDL_RenderLine(renderer_, kRaidChart.x, 664.0F, kRaidChart.x + kRaidChart.w, 664.0F);
    uiFinalTextAt(renderer_, uiTextRenderer_, kRaidChart.x, 674.0F,
                  exhausted ? "CHALK LIMIT REACHED" : "HOLD RMB TO DRAW", 744.0F, 13, 1);
    renderFoundationButton(kRaidChalkUndoAction, kRaidChalkUndo, "UNDO STROKE",
                           canEdit, false, false, {}, 13);
    renderFoundationButton(kRaidChalkClearAction, kRaidChalkClear, "CLEAR ROUTE",
                           canEdit, false, false, {}, 13);
}

void App::renderRaidTacticalMap()
{
    if (!tacticalMapOpen_ ||
        !gameSession_.world().raidSession().isActive())
    {
        return;
    }

    const auto chalk = raidChalkContext();
    const SDL_FRect panel{104.0F, 54.0F, 1072.0F, chalk ? 654.0F : 612.0F};
    const SDL_FRect &chart = kRaidChart;
    if (!gameSession_.world().inOutdoorRaidSpace())
    {
        const std::optional<RaidInteriorMapProjection> interior =
            gameSession_.world().activeInteriorMapProjection();
        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
        const SDL_FRect shade{0.0F, 0.0F,
                              static_cast<float>(kWindowWidth),
                              static_cast<float>(kWindowHeight)};
        SDL_SetRenderDrawColor(renderer_, 3, 7, 9, 210);
        SDL_RenderFillRect(renderer_, &shade);
        if (interior.has_value())
        {
            uiFinalPanel(renderer_,panel);
            SDL_SetRenderDrawColor(renderer_, 0, 0, 0, 255);
            SDL_RenderFillRect(renderer_, &chart);
            const auto screenRect = [chart, &interior](ContentRect rect)
            {
                return SDL_FRect{
                    chart.x + rect.position.x / interior->worldSize.x * chart.w,
                    chart.y + rect.position.y / interior->worldSize.y * chart.h,
                    rect.size.x / interior->worldSize.x * chart.w,
                    rect.size.y / interior->worldSize.y * chart.h};
            };
            const SDL_FRect visible = screenRect(interior->visibleBounds);
            const SDL_Rect mapClip{static_cast<int>(std::ceil(visible.x)),
                static_cast<int>(std::ceil(visible.y)),
                static_cast<int>(visible.w), static_cast<int>(visible.h)};
            SDL_SetRenderClipRect(renderer_, &mapClip);
            SDL_SetRenderDrawColor(renderer_, 31, 52, 52, 255);
            SDL_RenderFillRect(renderer_, &chart);
            for (const BallisticBlocker &blocker : interior->blockers)
            {
                const SDL_FRect bounds = screenRect(ContentRect{
                    blocker.bounds.position, blocker.bounds.size});
                SDL_SetRenderDrawColor(renderer_, 76, 88, 88, 235);
                SDL_RenderFillRect(renderer_, &bounds);
                SDL_SetRenderDrawColor(renderer_, 124, 146, 140, 245);
                SDL_RenderRect(renderer_, &bounds);
            }
            const auto &pending = gameSession_.profile().pendingRaid;
            if (pending && interior->layoutKnown && pending->mapDefinitionId == kHospitalFloorplanMapId)
            {
                const auto &map = publishedContentRegistry().map(pending->mapDefinitionId);
                for (const auto &sign : raidRoomSigns(map, interior->id, interior->worldSize))
                {
                    if (sign.id == "exit")
                        continue;
                    const auto bounds = screenRect(sign.bounds);
                    uiFinalTextAt(renderer_, uiTextRenderer_, bounds.x, bounds.y, sign.displayName,
                                  bounds.w, 12, 1);
                }
            }
            if (chalk)
                renderRaidChalkLines(*chalk);
            const SDL_FRect exit = screenRect(interior->exit);
            SDL_SetRenderDrawColor(renderer_, 82, 216, 132, 245);
            SDL_RenderRect(renderer_, &exit);
            uiFinalTextAt(renderer_,uiTextRenderer_,exit.x + 5.0F,exit.y + 4.0F,"EXIT",80,11,1);

            SDL_SetRenderClipRect(renderer_, nullptr);

            const Player &player = gameSession_.world().player();
            const Vec2 center{
                player.position().x + player.size() * 0.5F,
                player.position().y + player.size() * 0.5F};
            const Vec2 marker{
                chart.x + center.x / interior->worldSize.x * chart.w,
                chart.y + center.y / interior->worldSize.y * chart.h};
            SDL_SetRenderDrawColor(renderer_, 226, 238, 224, 255);
            SDL_RenderLine(
                renderer_, marker.x - 7.0F, marker.y,
                marker.x + 7.0F, marker.y);
            SDL_RenderLine(
                renderer_, marker.x, marker.y - 7.0F,
                marker.x, marker.y + 7.0F);
            const std::string title=uiRaidInteriorMapTitle(
                uiTextRenderer_.language(),interior->displayName,interior->layoutKnown);
            uiFinalTextAt(renderer_,uiTextRenderer_,144.0F,76.0F,title.c_str(),570,15,1);
            uiFinalTextAt(renderer_,uiTextRenderer_,740.0F,76.0F,"M/ESC CLOSE | WORLD CONTINUES | MOVE 45%",396,11,1);
            if (const auto escort = gameSession_.world().hospitalEscort(); escort &&
                (escort->state == HospitalEscortState::Following || escort->state == HospitalEscortState::Waiting))
                uiFinalTextAt(renderer_,uiTextRenderer_,144.0F,98.0F,"Survivor stays on the street",412,11,1);
            if (chalk)
                renderRaidChalkFooter(chalk->space);
            SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
            return;
        }
        const SDL_FRect panel{252.0F, 188.0F, 776.0F, 344.0F};
        uiFinalPanel(renderer_,panel);
        uiFinalTextAt(renderer_,uiTextRenderer_,322.0F,246.0F,"INTERIOR LAYOUT INTELLIGENCE REQUIRED",630,15,2);
        uiFinalTextAt(renderer_,uiTextRenderer_,322.0F,298.0F,"BUY THE BUILDING PLAN AT THE RAID GATE",630,15,2);
        uiFinalTextAt(renderer_,uiTextRenderer_,322.0F,350.0F,"M/ESC CLOSE | WORLD CONTINUES | MOVE 45%",630,15,2);
        if (const auto escort = gameSession_.world().hospitalEscort(); escort &&
            (escort->state == HospitalEscortState::Following || escort->state == HospitalEscortState::Waiting))
            uiFinalTextAt(renderer_,uiTextRenderer_,322.0F,398.0F,"Survivor stays on the street",630,14,1);
        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
        return;
    }

    const RaidTacticalMapState &map = gameSession_.world().tacticalMap();
    if (!map.configured())
    {
        return;
    }
    const RaidTacticalMapPresentationMode presentationMode =
        developerMapFogEnabled_
            ? RaidTacticalMapPresentationMode::FogOfWar
            : RaidTacticalMapPresentationMode::FullStaticMap;

    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
    const SDL_FRect shade{0.0F, 0.0F,
                          static_cast<float>(kWindowWidth),
                          static_cast<float>(kWindowHeight)};
    SDL_SetRenderDrawColor(renderer_, 3, 7, 9, 210);
    SDL_RenderFillRect(renderer_, &shade);

    uiFinalPanel(renderer_,panel);

    const float cellWidth = chart.w / static_cast<float>(map.columns());
    const float cellHeight = chart.h / static_cast<float>(map.rows());
    const auto setDistrictColor = [&](RaidDistrictKind district)
    {
        switch (district)
        {
        case RaidDistrictKind::Industrial:
            SDL_SetRenderDrawColor(renderer_, 58, 64, 61, 245);
            break;
        case RaidDistrictKind::Logistics:
            SDL_SetRenderDrawColor(renderer_, 67, 62, 50, 245);
            break;
        case RaidDistrictKind::Highway:
            SDL_SetRenderDrawColor(renderer_, 48, 51, 50, 245);
            break;
        case RaidDistrictKind::OpenGround:
            SDL_SetRenderDrawColor(renderer_, 72, 57, 39, 245);
            break;
        case RaidDistrictKind::Greenbelt:
            SDL_SetRenderDrawColor(renderer_, 43, 61, 42, 245);
            break;
        case RaidDistrictKind::RoadsideService:
            SDL_SetRenderDrawColor(renderer_, 69, 66, 47, 245);
            break;
        }
    };
    const auto setTerrainColor = [&](RaidTerrainKind terrain)
    {
        switch (terrain)
        {
        case RaidTerrainKind::Grass:
            SDL_SetRenderDrawColor(renderer_, 78, 112, 70, 220);
            break;
        case RaidTerrainKind::Concrete:
            SDL_SetRenderDrawColor(renderer_, 132, 138, 128, 220);
            break;
        case RaidTerrainKind::Dirt:
            SDL_SetRenderDrawColor(renderer_, 126, 91, 55, 220);
            break;
        case RaidTerrainKind::Asphalt:
            SDL_SetRenderDrawColor(renderer_, 86, 92, 91, 220);
            break;
        case RaidTerrainKind::Puddle:
            SDL_SetRenderDrawColor(renderer_, 58, 112, 132, 230);
            break;
        }
    };
    for (int row = 0; row < map.rows(); ++row)
    {
        for (int column = 0; column < map.columns(); ++column)
        {
            const SDL_FRect cell{
                chart.x + static_cast<float>(column) * cellWidth,
                chart.y + static_cast<float>(row) * cellHeight,
                cellWidth + 0.5F,
                cellHeight + 0.5F};
            const bool visible = tacticalMapCellVisible(
                map, column, row, presentationMode);
            if (visible)
            {
                setDistrictColor(map.outdoorDistrictKind(
                    column, row).value_or(RaidDistrictKind::OpenGround));
            }
            else
            {
                SDL_SetRenderDrawColor(renderer_, 4, 8, 10, 252);
            }
            SDL_RenderFillRect(renderer_, &cell);
            const std::optional<RaidTerrainKind> terrain =
                visible ? map.outdoorTerrainKind(column, row) : std::nullopt;
            if (terrain.has_value())
            {
                const SDL_FRect terrainMark{
                    cell.x + cell.w * 0.32F,
                    cell.y + cell.h * 0.32F,
                    std::max(2.0F, cell.w * 0.36F),
                    std::max(2.0F, cell.h * 0.36F)};
                setTerrainColor(*terrain);
                SDL_RenderFillRect(renderer_, &terrainMark);
            }
        }
    }

    if (!map.outdoorRoadCells().empty())
    {
        for (const RaidTacticalRoadCell &road : map.outdoorRoadCells())
        {
            const int column = road.column;
            const int row = road.row;
            if (column < 0 || row < 0 || column >= map.columns() ||
                row >= map.rows() || !tacticalMapCellVisible(
                    map, column, row, presentationMode))
            {
                continue;
            }
            const SDL_FRect roadCell{
                chart.x + static_cast<float>(column) * cellWidth + 1.0F,
                chart.y + static_cast<float>(row) * cellHeight + 1.0F,
                std::max(1.0F, cellWidth - 2.0F),
                std::max(1.0F, cellHeight - 2.0F)};
            if (road.kind == RaidOutdoorRoadKind::Primary)
            {
                SDL_SetRenderDrawColor(renderer_, 146, 142, 116, 235);
            }
            else if (road.kind == RaidOutdoorRoadKind::Secondary)
            {
                SDL_SetRenderDrawColor(renderer_, 112, 116, 98, 225);
            }
            else
            {
                SDL_SetRenderDrawColor(renderer_, 82, 98, 86, 215);
            }
            SDL_RenderFillRect(renderer_, &roadCell);
        }
    }

    const Vec2 worldSize = map.worldSize();
    const auto screenPoint = [chart, worldSize](Vec2 point)
    {
        return Vec2{
            chart.x + point.x / worldSize.x * chart.w,
            chart.y + point.y / worldSize.y * chart.h};
    };
    const auto screenRect = [chart, worldSize](ContentRect rect)
    {
        return SDL_FRect{
            chart.x + rect.position.x / worldSize.x * chart.w,
            chart.y + rect.position.y / worldSize.y * chart.h,
            rect.size.x / worldSize.x * chart.w,
            rect.size.y / worldSize.y * chart.h};
    };
    for (const RaidTacticalWorldLabel &label : map.outdoorLabels())
    {
        if (!tacticalMapPointVisible(
                map, label.position, presentationMode))
            continue;
        const Vec2 point = screenPoint(label.position);
        uiFinalTextAt(renderer_,uiTextRenderer_,point.x,point.y,label.text.c_str(),std::max(40.0F, 1136.0F-(point.x)),11,1);
    }

    const auto blockade = gameSession_.world().roadBlockade();
    SDL_SetRenderDrawColor(renderer_, 76, 88, 88, 220);
    for (const BallisticBlocker &blocker :
         gameSession_.world().ballisticBlockers())
    {
        if (blockade &&
            blocker.bounds.position.x == blockade->bounds.position.x &&
            blocker.bounds.position.y == blockade->bounds.position.y &&
            blocker.bounds.size.x == blockade->bounds.size.x &&
            blocker.bounds.size.y == blockade->bounds.size.y)
            continue;
        const Vec2 center{
            blocker.bounds.position.x + blocker.bounds.size.x * 0.5F,
            blocker.bounds.position.y + blocker.bounds.size.y * 0.5F};
        if (tacticalMapPointVisible(map, center, presentationMode))
        {
            const SDL_FRect rect = screenRect(ContentRect{
                blocker.bounds.position, blocker.bounds.size});
            SDL_RenderFillRect(renderer_, &rect);
        }
    }

    const auto renderExtraction = [&](
        RaidMapExtractionKind kind,
        const std::optional<ContentRect> &rect,
        const char *label,
        Uint8 red,
        Uint8 green,
        Uint8 blue)
    {
        if (!rect.has_value() || !tacticalMapExtractionVisible(
                map, kind, presentationMode))
        {
            return;
        }
        const SDL_FRect marker = screenRect(*rect);
        SDL_SetRenderDrawColor(renderer_, red, green, blue, 245);
        SDL_RenderRect(renderer_, &marker);
        const SDL_FRect inset{
            marker.x + 3.0F, marker.y + 3.0F,
            std::max(0.0F, marker.w - 6.0F),
            std::max(0.0F, marker.h - 6.0F)};
        SDL_RenderRect(renderer_, &inset);
        uiFinalTextAt(renderer_,uiTextRenderer_,marker.x + 5.0F,marker.y + 4.0F,label,std::max(40.0F, 1136.0F-(marker.x + 5.0F)),11,1);
    };
    renderExtraction(
        RaidMapExtractionKind::Normal,
        std::optional<ContentRect>{map.normalExtraction()},
        "N",
        82, 216, 132);
    renderExtraction(
        RaidMapExtractionKind::EmergencySignal,
        map.emergencyExtraction(),
        "S",
        230, 168, 76);
    const bool fuelExit = gameSession_.raidFuelExtractionEnabled();
    renderExtraction(
        RaidMapExtractionKind::EmergencyConditional,
        map.conditionalExtraction(),
        fuelExit ? (uiTextRenderer_.language() == UiLanguage::SimplifiedChinese ? "油" : "F") : "L",
        104, 180, 230);
    renderExtraction(
        RaidMapExtractionKind::Credential,
        map.credentialExtraction(),
        uiTextRenderer_.language() == UiLanguage::SimplifiedChinese ? "凭" : "C",
        172, 214, 176);

    if (const auto rendezvous = gameSession_.world().nightRendezvousView();
        rendezvous && rendezvous->discovered)
    {
        const auto &bounds = rendezvous->bounds;
        const Vec2 center = screenPoint({bounds.position.x + bounds.size.x * 0.5F,
                                         bounds.position.y + bounds.size.y * 0.5F});
        constexpr float halfSize = 9.0F;
        const std::array<SDL_FPoint, 5> marker{{
            {center.x, center.y - halfSize}, {center.x + halfSize, center.y},
            {center.x, center.y + halfSize}, {center.x - halfSize, center.y},
            {center.x, center.y - halfSize}}};
        SDL_SetRenderDrawColor(renderer_, 135, 224, 205, 245);
        SDL_RenderLines(renderer_, marker.data(), static_cast<int>(marker.size()));
        constexpr float labelWidth = 176.0F;
        const float labelX = std::min(center.x + 14.0F, chart.x + chart.w - labelWidth);
        const float labelY = std::clamp(center.y - 10.0F, chart.y, chart.y + chart.h - 20.0F);
        uiFinalTextAt(renderer_, uiTextRenderer_, labelX, labelY, "NIGHT RENDEZVOUS", labelWidth, 11, 1);
    }

    if (tacticalMapAdvancedResourceVisible(map, presentationMode))
    {
        ContentRect coarse = *map.advancedResourceArea();
        coarse.position.x = std::max(0.0F, coarse.position.x - 90.0F);
        coarse.position.y = std::max(0.0F, coarse.position.y - 70.0F);
        coarse.size.x = std::min(
            worldSize.x - coarse.position.x, coarse.size.x + 180.0F);
        coarse.size.y = std::min(
            worldSize.y - coarse.position.y, coarse.size.y + 140.0F);
        const SDL_FRect resource = screenRect(coarse);
        SDL_SetRenderDrawColor(renderer_, 218, 188, 82, 110);
        SDL_RenderFillRect(renderer_, &resource);
        SDL_SetRenderDrawColor(renderer_, 232, 206, 106, 235);
        SDL_RenderRect(renderer_, &resource);
    }

    const std::optional<RaidHighRiskCrisisProjection> crisis =
        gameSession_.raidHighRiskCrisisProjection();
    if (crisis.has_value() &&
        (crisis->active || developerCrisisRevealEnabled_))
    {
        const Vec2 targetCenterWorld{
            crisis->focusArea.position.x + crisis->focusArea.size.x * 0.5F,
            crisis->focusArea.position.y + crisis->focusArea.size.y * 0.5F};
        const Vec2 targetCenter = screenPoint(targetCenterWorld);
        SDL_SetRenderDrawColor(renderer_, 246, 92, 52, 205);
        for (std::size_t index{}; index < crisis->pressureSpawnCount; ++index)
        {
            const Vec2 source = screenPoint(crisis->pressureSpawnCenters[index]);
            SDL_RenderLine(
                renderer_, source.x, source.y,
                targetCenter.x, targetCenter.y);
            SDL_RenderLine(
                renderer_, source.x + 1.0F, source.y,
                targetCenter.x + 1.0F, targetCenter.y);
            const SDL_FRect sourceMarker{
                source.x - 4.0F, source.y - 4.0F, 8.0F, 8.0F};
            SDL_RenderRect(renderer_, &sourceMarker);
        }

        SDL_FRect crisisTarget = screenRect(crisis->focusArea);
        crisisTarget.w = std::max(crisisTarget.w, 18.0F);
        crisisTarget.h = std::max(crisisTarget.h, 18.0F);
        SDL_SetRenderDrawColor(renderer_, 126, 24, 16, 150);
        SDL_RenderFillRect(renderer_, &crisisTarget);
        SDL_SetRenderDrawColor(renderer_, 255, 164, 68, 250);
        SDL_RenderRect(renderer_, &crisisTarget);
        const SDL_FRect targetInset{
            crisisTarget.x + 3.0F,
            crisisTarget.y + 3.0F,
            std::max(0.0F, crisisTarget.w - 6.0F),
            std::max(0.0F, crisisTarget.h - 6.0F)};
        SDL_RenderRect(renderer_, &targetInset);
        uiFinalTextAt(renderer_,uiTextRenderer_,crisisTarget.x + 5.0F,crisisTarget.y + 4.0F,"CRISIS TARGET",std::max(40.0F, 1136.0F-(crisisTarget.x + 5.0F)),11,1);
    }

    const auto wishHints = gameSession_.profile().pendingRaid ? projectBaseWishResourceHints(
        *gameSession_.profile().pendingRaid, publishedContentRegistry()) : std::vector<std::string>{};
    for (const RaidTacticalResourcePoint &resourcePoint :
         map.outdoorResourcePoints())
    {
        if (!tacticalMapResourcePointVisible(
                map, resourcePoint, presentationMode))
            continue;
        SDL_FRect marker = screenRect(resourcePoint.bounds);
        marker.w = std::max(marker.w, 5.0F);
        marker.h = std::max(marker.h, 5.0F);
        if (resourcePoint.kind == RaidResourcePointKind::HighValue)
            SDL_SetRenderDrawColor(renderer_, 236, 198, 80, 210);
        else if (resourcePoint.kind ==
                 RaidResourcePointKind::LandmarkSpecific)
            SDL_SetRenderDrawColor(renderer_, 118, 214, 224, 205);
        else
            SDL_SetRenderDrawColor(renderer_, 126, 196, 132, 185);
        SDL_RenderFillRect(renderer_, &marker);
        SDL_SetRenderDrawColor(renderer_, 234, 228, 188, 235);
        SDL_RenderRect(renderer_, &marker);
        if (std::find(wishHints.begin(), wishHints.end(), resourcePoint.instanceId) != wishHints.end())
        {
            // Reuse the already-permitted resource marker, never a route or an actual item position.
            SDL_SetRenderDrawColor(renderer_, 234, 222, 140, 255);
            uiFinalTextAt(renderer_,uiTextRenderer_,marker.x + marker.w + 3.0F,marker.y,"WISH SOURCE?",std::max(40.0F, 1136.0F-(marker.x + marker.w + 3.0F)),11,1);
        }
    }

    if (tacticalMapEnemyDeploymentVisible(map))
    {
        for (Vec2 enemy : map.initialEnemyCenters())
        {
            const Vec2 center = screenPoint(enemy);
            const SDL_FRect coarse{
                center.x - 26.0F, center.y - 20.0F, 52.0F, 40.0F};
            SDL_SetRenderDrawColor(renderer_, 190, 72, 70, 86);
            SDL_RenderFillRect(renderer_, &coarse);
            SDL_SetRenderDrawColor(renderer_, 224, 104, 96, 220);
            SDL_RenderRect(renderer_, &coarse);
        }
    }

    for (const RaidSpecialLocationMapState &location :
         map.specialLocations())
    {
        if (!tacticalMapSpecialLocationVisible(
                location, presentationMode))
        {
            continue;
        }
        const SDL_FRect marker = screenRect(location.entrance);
        SDL_SetRenderDrawColor(renderer_, 86, 194, 178, 104);
        SDL_RenderFillRect(renderer_, &marker);
        SDL_SetRenderDrawColor(renderer_, 126, 234, 210, 245);
        SDL_RenderRect(renderer_, &marker);
        const SDL_FRect inset{
            marker.x + 3.0F,
            marker.y + 3.0F,
            std::max(0.0F, marker.w - 6.0F),
            std::max(0.0F, marker.h - 6.0F)};
        SDL_RenderRect(renderer_, &inset);
        uiFinalTextAt(renderer_,uiTextRenderer_,marker.x + 5.0F,marker.y + 4.0F,"SPECIAL SITE",std::max(40.0F, 1136.0F-(marker.x + 5.0F)),11,1);
    }

    const auto hospitalEscort = gameSession_.world().hospitalEscort();
    for (const RaidTacticalObjective &objective : map.objectives())
    {
        if (objective.kind == RaidTacticalObjectiveKind::Rescue &&
            (hospitalEscort || !gameSession_.profile().pendingRaid.has_value() ||
             !gameSession_.profile().pendingRaid->rescue.has_value() ||
             gameSession_.profile().pendingRaid->rescue->secured))
        {
            continue;
        }
        if (objective.kind == RaidTacticalObjectiveKind::SelfRecovery)
        {
            const auto recovery =
                gameSession_.raidSelfRecoveryProjection();
            if (!recovery.has_value() || recovery->opened)
                continue;
        }
        if (!tacticalMapObjectiveVisible(map, objective, presentationMode))
            continue;
        SDL_FRect marker = screenRect(objective.bounds);
        marker.w = std::max(marker.w, 8.0F);
        marker.h = std::max(marker.h, 8.0F);
        const char *label{};
        switch (objective.kind)
        {
        case RaidTacticalObjectiveKind::HighRiskControl:
            SDL_SetRenderDrawColor(renderer_, 224, 110, 72, 100);
            label = "HIGH-RISK CONTROL";
            break;
        case RaidTacticalObjectiveKind::Rescue:
            SDL_SetRenderDrawColor(renderer_, 86, 194, 178, 110);
            label = "RESCUE TARGET";
            break;
        case RaidTacticalObjectiveKind::SelfRecovery:
            SDL_SetRenderDrawColor(renderer_, 226, 188, 76, 115);
            label = "LOST CACHE";
            break;
        }
        SDL_RenderFillRect(renderer_, &marker);
        switch (objective.kind)
        {
        case RaidTacticalObjectiveKind::HighRiskControl:
            SDL_SetRenderDrawColor(renderer_, 242, 148, 96, 245);
            break;
        case RaidTacticalObjectiveKind::Rescue:
            SDL_SetRenderDrawColor(renderer_, 126, 234, 210, 245);
            break;
        case RaidTacticalObjectiveKind::SelfRecovery:
            SDL_SetRenderDrawColor(renderer_, 242, 214, 112, 245);
            break;
        }
        SDL_RenderRect(renderer_, &marker);
        uiFinalTextAt(renderer_,uiTextRenderer_,marker.x + 5.0F,marker.y + 4.0F,label,std::max(40.0F, 1136.0F-(marker.x + 5.0F)),11,1);
    }

    if (const auto contact = map.discoveredFieldIntelligenceContact())
    {
        const Vec2 center = screenPoint(*contact);
        const SDL_FRect marker{center.x - 4.0F, center.y - 4.0F, 8.0F, 8.0F};
        SDL_SetRenderDrawColor(renderer_, 126, 224, 200, 245);
        SDL_RenderRect(renderer_, &marker);
        uiFinalTextAt(renderer_, uiTextRenderer_, center.x + 9.0F, center.y - 9.0F,
            "Intelligence contact", chart.x + chart.w - center.x - 9.0F, 11);
    }
    if (chalk)
        renderRaidChalkLines(*chalk);
    if (const auto *pursuit = lostWeaponPursuit(gameSession_.profile()))
    {
        if (!pursuit->claimed)
        {
            const SDL_FRect region = screenRect(pursuit->searchArea);
            SDL_SetRenderDrawColor(renderer_, 229, 199, 112, 50);
            SDL_RenderFillRect(renderer_, &region);
            SDL_SetRenderDrawColor(renderer_, 242, 214, 112, 245);
            SDL_RenderRect(renderer_, &region);
        }
        uiFinalTextAt(renderer_, uiTextRenderer_, 880.0F, 95.0F,
            pursuit->claimed ? "LOST WEAPON TAKEN" : "LOST WEAPON SEARCH AREA",
            256.0F, 11, 1);
    }
    if (const auto marker = map.discoveredRoadBlockade())
    {
        const auto area = screenRect(marker->bounds);
        const Vec2 center{area.x + area.w * 0.5F, area.y + area.h * 0.5F};
        const SDL_FRect badge{center.x - 5.0F, center.y - 5.0F, 10.0F, 10.0F};
        const bool open = marker->phase == RaidRoadBlockadePhase::Breached ||
            marker->phase == RaidRoadBlockadePhase::Skipped;
        const bool closed = marker->phase == RaidRoadBlockadePhase::Closed;
        SDL_SetRenderDrawColor(renderer_, 25, 21, 18, 255);
        SDL_RenderFillRect(renderer_, &badge);
        if (open)
            SDL_SetRenderDrawColor(renderer_, 126, 234, 210, 255);
        else
            SDL_SetRenderDrawColor(renderer_, 250, 186, 115, 255);
        SDL_RenderRect(renderer_, &badge);
        if (closed)
        {
            SDL_RenderLine(renderer_, badge.x + 2, badge.y + 2, badge.x + 8, badge.y + 8);
            SDL_RenderLine(renderer_, badge.x + 8, badge.y + 2, badge.x + 2, badge.y + 8);
        }
        else if (open)
        {
            SDL_RenderLine(renderer_, badge.x + 2, badge.y + 5, badge.x + 4, badge.y + 7);
            SDL_RenderLine(renderer_, badge.x + 4, badge.y + 7, badge.x + 8, badge.y + 3);
        }
        const char *label = open ? "ROAD OPEN" : closed ? "ROAD CLOSED" : "ROAD CLOSING";
        // Roadblocks are selected near crisis targets. Keep the text in the
        // header so the badge doesn't compete with their map labels.
        uiFinalTextAt(renderer_, uiTextRenderer_, 978.0F, 95.0F, label, 158.0F, 11, 1);
    }
    if (hospitalEscort) renderHospitalEscortMap(*hospitalEscort, chart, worldSize);
    renderFieldClueCacheMap(chart, worldSize);
    const Player &player = gameSession_.world().player();
    const Vec2 playerMarker = screenPoint(Vec2{
        player.position().x + player.size() * 0.5F,
        player.position().y + player.size() * 0.5F});
    SDL_SetRenderDrawColor(renderer_, 226, 238, 224, 255);
    SDL_RenderLine(renderer_, playerMarker.x - 7.0F, playerMarker.y,
                   playerMarker.x + 7.0F, playerMarker.y);
    SDL_RenderLine(renderer_, playerMarker.x, playerMarker.y - 7.0F,
                   playerMarker.x, playerMarker.y + 7.0F);

    const char *mapMode = developerMapFogEnabled_
        ? "FOG OF WAR"
        : "FULL STATIC MAP";
    const std::string tacticalTitle = fmt::format(
        "TACTICAL MAP | {} | M/ESC CLOSE",
        mapMode);
    uiFinalTextAt(renderer_,uiTextRenderer_,144.0F,76.0F,tacticalTitle.c_str(),370,14,1);
    const std::string permissions = fmt::format(
        "TRANSPORT {} | RESOURCE {} | ENEMY {} | NO LIVE TRACKING",
        map.hasIntelligence(RaidIntelligenceCategory::Transport)
            ? "ACTIVE" : "UNKNOWN",
        map.hasIntelligence(RaidIntelligenceCategory::Resource)
            ? "ACTIVE" : "UNKNOWN",
        map.hasIntelligence(RaidIntelligenceCategory::Enemy)
            ? "ACTIVE" : "UNKNOWN");
    uiFinalTextAt(renderer_,uiTextRenderer_,532.0F,76.0F,permissions.c_str(),608,11,1);
    if (map.hasIntelligence(RaidIntelligenceCategory::Enemy) && gameSession_.profile().pendingRaid &&
        std::any_of(gameSession_.profile().pendingRaid->enemies.begin(), gameSession_.profile().pendingRaid->enemies.end(),
            [](const RaidEnemySnapshot &enemy) { return enemy.torsoArmor.has_value(); }))
        uiFinalTextAt(renderer_,uiTextRenderer_,144,622,"ENEMY INTEL: SOME RESOURCE GUARDS WEAR TORSO ARMOR",500,11,1);

    if (fuelExit && map.conditionalExtraction() &&
        map.extractionVisible(RaidMapExtractionKind::EmergencyConditional))
    {
        const bool open = gameSession_.world().raidSession().conditionalExtractionOpen();
        const bool eligible = open && gameSession_.conditionalExtractionEligible();
        const auto language = uiTextRenderer_.language();
        const auto status = fmt::format("{} · {}",
            localizeUiText(language, raidFuelExitStatusText(open, eligible)),
            localizeUiText(language, "1 CAN · 6s"));
        uiFinalTextAt(renderer_, uiTextRenderer_, 674, 622, status.c_str(), 462, 11, 1);
    }
    if (map.hasIntelligence(RaidIntelligenceCategory::Transport))
    {
        const RaidSession &raidSession =
            gameSession_.world().raidSession();
        std::string exitStatus = fmt::format(
            "EXITS | NORMAL {} | SIGNAL {}",
            (raidSession.normalExtractionOpen() ||
             raidSession.normalExtractionGraceActive())
                ? "OPEN" : "CLOSED",
            raidSession.emergencyExtractionOpen() ? "OPEN" : "LOCKED");
        if (!fuelExit)
            exitStatus += fmt::format(" | LIGHT {}", raidSession.conditionalExtractionOpen() &&
                    gameSession_.conditionalExtractionEligible()
                ? "OPEN" : "LOCKED");
        uiFinalTextAt(renderer_,uiTextRenderer_,674,640,exitStatus.c_str(),462,11,1);
    }
    if (map.credentialExtraction() &&
        tacticalMapExtractionVisible(map, RaidMapExtractionKind::Credential, presentationMode))
    {
        const bool unlocked = gameSession_.world().credentialExtractionUnlocked();
        const char *status = !unlocked ? "CREDENTIAL EXIT | PERMISSION REQUIRED" :
            gameSession_.world().raidSession().credentialExtractionOpen() ?
            "CREDENTIAL EXIT | 6s | NO WEIGHT LIMIT" : "CREDENTIAL EXIT | WAIT FOR HIGH RISK";
        uiFinalTextAt(renderer_,uiTextRenderer_,144,644,status,500,11,1);
    }
    const RaidOperationProjection operation =
        gameSession_.raidOperationProjection();
    if (operation.basePerimeterSweepActive)
    {
        uiFinalTextAt(renderer_,uiTextRenderer_,144.0F,644,operation.objectiveSecured
                ? "OPERATION | PERIMETER SWEEP | SECURED"
                : "OPERATION | PERIMETER SWEEP | ACTIVE",500,11,1);
    }
    if (chalk)
        renderRaidChalkFooter(chalk->space);
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
}

bool App::ensureIndoorObservationTargets()
{
    if (!renderer_)
        return false;
    if (!indoorInformationLayer_.valid())
        indoorInformationLayer_ = Texture{SDL_CreateTexture(
            renderer_, SDL_PIXELFORMAT_RGBA8888, SDL_TEXTUREACCESS_TARGET,
            kWindowWidth, kWindowHeight)};
    if (!indoorShadowMask_.valid())
        indoorShadowMask_ = Texture{SDL_CreateTexture(
            renderer_, SDL_PIXELFORMAT_RGBA8888, SDL_TEXTUREACCESS_TARGET,
            kWindowWidth, kWindowHeight)};
    return indoorInformationLayer_.valid() && indoorShadowMask_.valid() &&
           SDL_SetTextureBlendMode(indoorInformationLayer_.get(),
                                   SDL_BLENDMODE_NONE) &&
           SDL_SetTextureBlendMode(indoorShadowMask_.get(),
                                   SDL_BLENDMODE_BLEND) &&
           SDL_SetTextureScaleMode(indoorInformationLayer_.get(),
                                   SDL_SCALEMODE_NEAREST);
}

bool App::useRaidVisibilityV6() const noexcept
{
    return gameSession_.world().isAlphaRaidWorld();
}

float App::raidTerrainBrightness() const
{
    if (lightingConsoleEnabled_ && gameSession_.developerLightingPreset())
        return lightingConsoleAmbient_;
    return uiTerrainAmbient(gameSession_.world().spaceLightEnvironment());
}

void App::prepareRaidVisibilityV6(Rect visible)
{
    const auto &world = gameSession_.world();
    const auto &observation = world.raidObservation();
    const auto &player = world.player();
    const auto p = player.position();
    const Vec2 center{p.x+player.size()*0.5F,p.y+player.size()*0.5F};
    const float brightness = raidTerrainBrightness();
    const auto field = playerVisibilityField(center, world.weaponAimWorldPosition(),
        player.facingDirection(), brightness, world.weaponLightReach(), world.weaponLightWalls());
    raidVisibilityV6_.prepare(field,world.raidPresentationBlockers(),observation.smoke,
        brightness,visible,observation.geometryRevision,world.activeRaidSpaceId().value());
}

void App::renderRaidTerrainLighting(Rect visible, bool fieldPrepared)
{
    const auto &world = gameSession_.world();
    const bool trial = lightingConsoleEnabled_ && gameSession_.developerLightingPreset().has_value();
    const bool v6 = useRaidVisibilityV6();
    if (v6) {
        if (!fieldPrepared) prepareRaidVisibilityV6(visible);
        raidBloodVfx_.drawGround(renderer_,visible,raidVisibilityV6_);
    }
    const auto &player=world.player();
    const auto p=player.position();
    const Vec2 center{p.x+player.size()*.5F,p.y+player.size()*.5F};
    fieldPixelEffects_.drawGround(renderer_,center,[&](Vec2 p) {
        if (p.x<visible.position.x || p.x>=visible.position.x+visible.size.x ||
            p.y<visible.position.y || p.y>=visible.position.y+visible.size.y) return false;
        return v6 ? raidVisibilityV6_.visiblePoint(p) : world.raidBoundsObservable({p,{1,1}});
    },world.raidPresentationBlockers());
    if (v6) raidBloodVfx_.drawSettledInfected(renderer_,raidVisibilityV6_);
    hybridGroundFire_.drawGround(renderer_,world.raidPresentationBlockers(),[&](Vec2 point) {
        if (point.x<visible.position.x-64.F || point.x>visible.position.x+visible.size.x+64.F ||
            point.y<visible.position.y-64.F || point.y>visible.position.y+visible.size.y+64.F) return false;
        return v6 ? raidVisibilityV6_.visiblePoint(point) : world.raidBoundsObservable({point,{1,1}});
    });
    drawUiTerrainAmbient(renderer_, visible, raidTerrainBrightness());
    if (world.weaponLightReach() > 0 && world.isAlphaRaidWorld())
    {
        weaponFlashlight_.draw(renderer_, center, world.weaponAimWorldPosition(), player.facingDirection(),
                              world.weaponLightReach(), world.weaponLightWalls());
    }
    drawUiThrownIllumination(renderer_, world.thrownIlluminationBackgroundObservations(), visible,
                             world.thrownIlluminationGlareSeconds());
    if (v6) {
        renderMuzzleLighting(raidTerrainBrightness(), world.weaponLightWalls(), &raidVisibilityV6_);
        raidVisibilityV6_.drawVeil(renderer_);
    } else {
        renderMuzzleLighting(raidTerrainBrightness(), world.weaponLightWalls(), nullptr);
    }
    if (trial) renderLightingConsoleDiagnostics();
}

bool App::renderIndoorInformationLayer(const SDL_Rect &worldViewport)
{
    if (!ensureIndoorObservationTargets())
        return false;
    SDL_Texture *originalTarget = SDL_GetRenderTarget(renderer_);
    SDL_Rect originalViewport{}, originalClip{};
    SDL_GetRenderViewport(renderer_, &originalViewport);
    const bool viewportSet = SDL_RenderViewportSet(renderer_);
    const bool clipSet = SDL_RenderClipEnabled(renderer_);
    SDL_GetRenderClipRect(renderer_, &originalClip);
    SDL_BlendMode originalBlend{};
    SDL_GetRenderDrawBlendMode(renderer_, &originalBlend);
    Uint8 r{}, g{}, b{}, a{};
    SDL_GetRenderDrawColor(renderer_, &r, &g, &b, &a);
    struct Restore
    {
        SDL_Renderer *renderer;
        SDL_Texture *target;
        SDL_Rect viewport, clip;
        bool viewportSet, clipSet;
        SDL_BlendMode blend;
        Uint8 r, g, b, a;
        ~Restore()
        {
            SDL_SetRenderTarget(renderer, target);
            SDL_SetRenderViewport(renderer, viewportSet ? &viewport : nullptr);
            SDL_SetRenderClipRect(renderer, clipSet ? &clip : nullptr);
            SDL_SetRenderDrawBlendMode(renderer, blend);
            SDL_SetRenderDrawColor(renderer, r, g, b, a);
        }
    } restore{renderer_,
              originalTarget,
              originalViewport,
              originalClip,
              viewportSet,
              clipSet,
              originalBlend,
              r,
              g,
              b,
              a};

    const auto &view = gameSession_.world().raidObservation();
    std::vector<SDL_Vertex> vertices;
    std::vector<int> indices;
    const Rect screenWorld{
        {-static_cast<float>(worldViewport.x),
         -static_cast<float>(worldViewport.y)},
        {static_cast<float>(kWindowWidth), static_cast<float>(kWindowHeight)}};
    if (view.valid)
        for (std::size_t i = 0; i < view.boundary.size(); ++i)
        {
            const auto polygon = clipRaidVisibilityTriangle(
                view.observer, view.boundary[i],
                view.boundary[(i + 1) % view.boundary.size()], screenWorld);
            if (polygon.size() < 3)
                continue;
            const int first = static_cast<int>(vertices.size());
            for (auto p : polygon)
            {
                const SDL_FPoint screen{
                    p.x + static_cast<float>(worldViewport.x),
                    p.y + static_cast<float>(worldViewport.y)};
                vertices.push_back(
                    {screen,
                     {1, 1, 1, 1},
                     {std::clamp(screen.x / static_cast<float>(kWindowWidth),
                                 0.0F, 1.0F),
                      std::clamp(screen.y / static_cast<float>(kWindowHeight),
                                 0.0F, 1.0F)}});
            }
            for (int j = 1; j + 1 < static_cast<int>(polygon.size()); ++j)
            {
                indices.push_back(first);
                indices.push_back(first + j);
                indices.push_back(first + j + 1);
            }
        }
    for (const auto &triangle : clipUiIlluminatedObservation(view, screenWorld))
    {
        for (const auto p : triangle)
        {
            const SDL_FPoint pixel{p.x + worldViewport.x, p.y + worldViewport.y};
            indices.push_back(static_cast<int>(vertices.size()));
            vertices.push_back({pixel, {1, 1, 1, 1},
                {std::clamp(pixel.x / kWindowWidth, 0.0F, 1.0F),
                 std::clamp(pixel.y / kWindowHeight, 0.0F, 1.0F)}});
        }
    }
    // The optic pass shares these targets. SDL retains scale per target.
    if (!SDL_SetRenderTarget(renderer_, indoorShadowMask_.get()) ||
        !SDL_SetRenderScale(renderer_, 1.0F, 1.0F))
        return false;
    SDL_SetRenderViewport(renderer_, nullptr);
    SDL_SetRenderClipRect(renderer_, nullptr);
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(renderer_, 0, 0, 0, 255);
    SDL_RenderClear(renderer_);
    auto maskVertices = vertices;
    for (auto &vertex : maskVertices)
        vertex.color = {0, 0, 0, 0};
    if (!indices.empty() &&
        !SDL_RenderGeometry(renderer_, nullptr, maskVertices.data(),
                            static_cast<int>(maskVertices.size()),
                            indices.data(), static_cast<int>(indices.size())))
        return false;

    if (!SDL_SetRenderTarget(renderer_, indoorInformationLayer_.get()) ||
        !SDL_SetRenderScale(renderer_, 1.0F, 1.0F))
        return false;
    SDL_SetRenderViewport(renderer_, nullptr);
    SDL_SetRenderClipRect(renderer_, nullptr);
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(renderer_, 0, 0, 0, 0);
    SDL_RenderClear(renderer_);
    SDL_SetRenderViewport(renderer_, &worldViewport);
    // An opaque copy of the original background preserves straight-alpha
    // sprites/effects exactly; clipping the finished pixels avoids blending
    // their alpha a second time and works on the software renderer too.
    const bool previouslyDeferred = deferWorldLabels_;
    deferWorldLabels_ = true;
    deferredWorldLabels_.clear();
    const bool v6 = useRaidVisibilityV6();
    if (v6) prepareRaidVisibilityV6(screenWorld);
    renderBackground(true, false, screenWorld, v6);
    renderExtractionPoint();
    renderNightRendezvousWorld();
    renderRaidSpacePortal(v6);
    renderBallisticBlockers(false, screenWorld, v6);
    renderRaidTerrainLighting(screenWorld, v6);
    renderRaidFireZones();
    renderRaidAlarmDevices();
    renderAlphaRaidLoot();
    if (useRaidVisibilityV6()) renderAlphaRaidLoot(true);
    renderRaidUrbanWildlife(screenWorld, v6);
    renderEnemyAttackTelegraphs();
    renderEnemies();
    renderShotPresentations();
    renderShotFeedbackPresentations();
    renderParticles();
    renderNoiseDecoyWorld();
    // Text belongs above the observed actors, inside this same information
    // layer. Its original cone/wall mask still clips the completed pixels.
    for (const auto &label : deferredWorldLabels_)
        uiFinalWorldLabel(renderer_, uiTextRenderer_, label.position.x,
                          label.position.y, label.text);
    deferredWorldLabels_.clear();
    deferWorldLabels_ = previouslyDeferred;
    renderRaidSmokeCover(screenWorld);

    if (!SDL_SetRenderTarget(renderer_, originalTarget))
        return false;
    SDL_SetRenderViewport(renderer_, nullptr);
    SDL_SetRenderClipRect(renderer_, nullptr);
    SDL_Rect screenClip = originalClip;
    screenClip.x += originalViewport.x;
    screenClip.y += originalViewport.y;
    SDL_SetRenderClipRect(renderer_, clipSet ? &screenClip : nullptr);
    SDL_SetTextureAlphaMod(indoorShadowMask_.get(), kUiObservationShadeAlpha);
    if (!useRaidVisibilityV6() && !SDL_RenderTexture(renderer_, indoorShadowMask_.get(), nullptr,
                           nullptr))
        return false;
    if (!indices.empty() &&
        !SDL_RenderGeometry(renderer_, indoorInformationLayer_.get(),
                            vertices.data(), static_cast<int>(vertices.size()),
                            indices.data(), static_cast<int>(indices.size())))
        return false;
    // Static portal labels are information about the layout, not hidden actors.
    SDL_SetRenderViewport(renderer_, &worldViewport);
    SDL_SetRenderClipRect(renderer_, clipSet ? &originalClip : nullptr);
    renderRaidSpacePortal(v6);
    return true;
}

void App::renderUnscopedRaidWorld()
{
    const Vec2 cameraOffset = raidWorldCameraOffset();
    const Vec2 shakePixels = raidWorldScreenShakePixels();
    const SDL_Rect worldViewport = raidWorldDrawingViewport(
        static_cast<int>(std::lround(shakePixels.x - cameraOffset.x)),
        static_cast<int>(std::lround(shakePixels.y - cameraOffset.y)), kWindowWidth, kWindowHeight);
    const bool worldIsTranslated = worldViewport.x != 0 || worldViewport.y != 0;
    if (worldIsTranslated)
    {
        // Keep only the inexpensive ground layer underneath camera and
        // screen-shake translation so viewport edges never expose black
        // strips. Outdoor details are queried and drawn once in world space.
        renderBackground(false);
        static_cast<void>(SDL_SetRenderViewport(renderer_, &worldViewport));
    }
    const bool smoke = activeRaidSmoke();
    const Rect visible{{-static_cast<float>(worldViewport.x), -static_cast<float>(worldViewport.y)},
        {static_cast<float>(kWindowWidth), static_cast<float>(kWindowHeight)}};
    const bool v6 = useRaidVisibilityV6();
    if (v6) prepareRaidVisibilityV6(visible);
    renderBackground(true, smoke && !v6, visible, v6);
    if (!smoke) renderExtractionPoint();
    renderRaidSpacePortal(v6);
    renderBallisticBlockers(smoke && !v6, visible, v6);
    renderRaidTerrainLighting(visible, v6);
    if (!gameSession_.world().isAlphaRaidWorld())
    {
        renderStorageCabinet();
    }

    const bool indoorVisibility = gameSession_.world().isAlphaRaidWorld() &&
        (gameSession_.world().lightConeObservationEnabled() || !gameSession_.world().inOutdoorRaidSpace());
    if (v6) {
        renderAlphaRaidLoot(true);
        renderRaidUrbanWildlife(visible, true);
    }
    if (indoorVisibility)
    {
        if (!renderIndoorInformationLayer(worldViewport))
        {
            uiMessage_ = "RAID OBSERVATION UNAVAILABLE";
            SDL_LogError(SDL_LOG_CATEGORY_RENDER,
                         "Indoor observation failed: %s", SDL_GetError());
        }
    }
    else
    {
        // 地面物品位于角色与敌人下层。
        renderRaidFireZones();
        renderRaidAlarmDevices();
        if (gameSession_.world().isAlphaRaidWorld())
        {
            renderNightRendezvousWorld();
            renderAlphaRaidLoot();
        }
        else
        {
            renderGroundItems();
        }

        if (!v6) renderRaidUrbanWildlife(visible);
        renderEnemyAttackTelegraphs();
        renderEnemies();
        const bool repaintAvatar=smoke || smokeScreenVfx_.active();
        renderPlayer(!repaintAvatar);
        renderShotPresentations();
        renderShotFeedbackPresentations();
        renderParticles();
        renderNoiseDecoyWorld();
        renderRaidBloodAir();
        if (repaintAvatar) {
            renderRaidSmokeCover(visible);
            renderPlayer();
        }
    }

    if (indoorVisibility) {
        renderRaidBloodAir();
        renderPlayer(); // Own avatar is never hidden by its observation cone.
    }
    renderMeleeSwing(gameSession_.world().melee());
    if (!inventoryOverlayState_.isOpen() && !tacticalMapOpen_ && !quickWheelOpen() &&
        !pauseMenu_.isOpen())
        renderFieldIntelligenceContact();

    renderMuzzleCross();

    // Crosshair and every UI/modal layer stay in stable screen coordinates;
    // screen shake therefore cannot alter aiming or inventory interaction.
    if (worldIsTranslated)
    {
        static_cast<void>(SDL_SetRenderViewport(renderer_, nullptr));
    }
}

void App::renderRaidWorldForPresentation()
{
    const auto size = gameSession_.world().raidSpaceWorldSize();
    int outputWidth{}, outputHeight{};
    SDL_GetCurrentRenderOutputSize(renderer_, &outputWidth, &outputHeight);
    const float scale = std::min(float(outputWidth) / kWindowWidth,
                                 float(outputHeight) / kWindowHeight);
    // On a scaled window even a visible-only translated viewport can begin
    // outside D3D11's signed coordinate range at the far edge of the map.
    // Composite only the world at its logical resolution in that case.
    const bool needsLogicalTarget = !SDL_GetRenderTarget(renderer_) &&
        std::max(size.x, size.y) * scale >= 32767.0F;
    bool onLogicalTarget = false;
    if (needsLogicalTarget)
    {
        if (!largeRaidScene_.valid())
        {
            largeRaidScene_ = Texture{SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_RGBA8888,
                SDL_TEXTUREACCESS_TARGET, kWindowWidth, kWindowHeight)};
            if (largeRaidScene_.valid())
            {
                SDL_SetTextureScaleMode(largeRaidScene_.get(), SDL_SCALEMODE_NEAREST);
                SDL_SetTextureBlendMode(largeRaidScene_.get(), SDL_BLENDMODE_NONE);
            }
        }
        onLogicalTarget = largeRaidScene_.valid() && SDL_SetRenderTarget(renderer_, largeRaidScene_.get());
        if (onLogicalTarget)
        {
            SDL_SetRenderDrawColor(renderer_, 0, 0, 0, 255);
            SDL_RenderClear(renderer_);
        }
    }
    if (const auto *optic = visibleWeaponOpticView())
    {
        const auto &world = gameSession_.world();
        if (!renderWeaponOpticWorld(*optic, false,
                                   world.weaponAimWorldPosition()))
            clearUnavailableOpticView();
    }
    else
    {
        renderUnscopedRaidWorld();
    }
    if (onLogicalTarget)
    {
        SDL_SetRenderTarget(renderer_, nullptr);
        SDL_RenderTexture(renderer_, largeRaidScene_.get(), nullptr, nullptr);
    }
}

void App::renderRaidScreen()
{
    bool wheelBackdrop=quickWheelOpen();
    if(wheelBackdrop && !quickWheelBackdrop_.begin(renderer_)) {
        if (gameSession_.tacticalDeviceWheelOpen()) gameSession_.cancelWeaponLightInput();
        medicalWheelOpen_=false;medicalWheelOptions_.clear();cancelThrowableUi();cancelMagazineWheel();
        uiMessage_="QUICK WHEEL BACKDROP UNAVAILABLE";wheelBackdrop=false;
        SDL_LogError(SDL_LOG_CATEGORY_RENDER,"Quick wheel backdrop: %s",SDL_GetError());
    }
    renderRaidWorldForPresentation();
    if(wheelBackdrop) {
        if(!quickWheelBackdrop_.compose()) {
            if (gameSession_.tacticalDeviceWheelOpen()) gameSession_.cancelWeaponLightInput();
            medicalWheelOpen_=false;medicalWheelOptions_.clear();cancelThrowableUi();cancelMagazineWheel();
            uiMessage_="QUICK WHEEL BACKDROP UNAVAILABLE";
            SDL_LogError(SDL_LOG_CATEGORY_RENDER,"Quick wheel filter: %s",SDL_GetError());
        } else {
            renderMedicalWheel();
            if(magazineWheelOpen_)renderQuickWheel(UiQuickWheelKind::Magazine,magazineWheelOptions_,magazineWheelSelectedIndex_);
            if(throwableWheelOpen_)renderQuickWheel(UiQuickWheelKind::Throwable,throwableWheelOptions_,throwableWheelSelected_);
            if (gameSession_.tacticalDeviceWheelOpen()) renderTacticalDeviceWheel();
        }
        return;
    }
    renderAimCrosshair();
    renderCombatFeedback();
    renderMeleeStatus();
    renderRaidTacticalMap();

    // 背包覆盖层显示在游戏世界上方。
    renderInventoryOverlay();
    renderMedicalWheel();
    renderThrowableUi();

    if (gameSession_.world().raidSession().isTerminal() ||
        gameFlow_.state() == GameFlowState::RaidResult)
    {
        renderStashOverlay();
    }

    // Player HUD consumes current public projections; diagnostics use F9.
    renderDebugText();
    renderFieldIntelligenceTrade();
    renderFireSupportOrders();
}

void App::render()
{
    int outputWidth=1280,outputHeight=720;
    SDL_GetRenderOutputSize(renderer_,&outputWidth,&outputHeight);
    if(window_)SDL_SetFloatProperty(SDL_GetRendererProperties(renderer_),"raidline.ui.display-scale",SDL_GetWindowDisplayScale(window_));
    uiTextRenderer_.setRasterScale(std::min(outputWidth/1280.0F,outputHeight/720.0F));
    syncRaidPointerCapture();

    SDL_SetRenderDrawColor(
        renderer_,
        0,
        0,
        0,
        255);

    SDL_RenderClear(
        renderer_);

    switch (gameFlow_.state())
    {
    case GameFlowState::MainMenu:
        renderMainMenu();
        break;
    case GameFlowState::Base:
        renderBase();
        break;
    case GameFlowState::Raid:
        renderRaidScreen();
        break;
    case GameFlowState::RaidResult:
        if (gameSession_.world().isAlphaRaidWorld())
        {
            renderRaidResult();
            break;
        }
        renderRaidScreen();
        renderScreenPrimaryButton(
            "RETURN TO BASE");
        if (uiMessage_ == "hint acknowledgement save failed")
        {
            SDL_SetRenderDrawColor(renderer_, 244, 204, 156, 255);
            uiTextRenderer_.render(renderer_, 410.0F, 478.0F, uiMessage_.c_str());
        }
        break;
    }

    if(raidSaveProtectionVisible())renderBaseDefenseHud();
    if(!medicalWheelOpen_ && !throwableWheelOpen_ && !magazineWheelOpen_) {
    renderFirstRaidHints();
    renderPauseMenu();
    renderDeveloperPerformanceOverlay();
    renderDeveloperWeaponPanel();
    renderDeveloperRangePanel();
    }

    SDL_RenderPresent(
        renderer_);
}

void App::releaseRenderResources()
{
    raidBloodVfx_.releaseTextures();
    // 所有 SDL_Texture 必须在 Renderer 之前释放。
    for (
        Texture &texture :
        inventoryItemTextures_)
    {
        texture.reset();
    }

    for (
        Texture &texture :
        worldItemTextures_)
    {
        texture.reset();
    }

    gunsmithArt_ = {};
    enemyMoveHorizontalTexture_.reset();
    quickWheelBackdrop_.reset();
    largeRaidScene_.reset();
    indoorInformationLayer_.reset();
    indoorShadowMask_.reset();
    raidSmokeTerrain_.reset();
    raidVisibilityV6_.reset();
    playerWeaponDraw_ = {};
    playerWeaponLayer_ = {};
    muzzleVfx_ = {};
    decorativeSmoke_.clear();
    explosionSmoke_ = {};
    hybridGroundFire_ = {};
    fieldPixelEffects_ = {};
    clearRaidSmokePresentation();
    catalogWeaponIcons_.clear();
    catalogWorldIcons_.clear();
    playerAtlas_.reset();
    urbanWildlifeArt_.reset();
    assetRoot_.clear();
    fieldKit_.reset();
    urbanWildlifeArtLoadAttempted_ = false;
    scavengerMoveTexture_.reset();
    scavengerIdleTexture_.reset();
    frontierSurfaceArt_ = FrontierSurfaceArt{};
    frontierRoadArt_ = FrontierRoadArt{};
    backgroundTexture_.reset();
    uiTextRenderer_.shutdown();
}

void App::shutdown()
{
    if (window_ != nullptr)
    {
        static_cast<void>(
            SDL_SetWindowRelativeMouseMode(window_, false));
    }
    relativeMouseModeActive_ = false;
    static_cast<void>(SDL_ShowCursor());
    gameAudio_.shutdown();
    systemCursorHidden_ = false;

    releaseRenderResources();

    SDL_DestroyRenderer(
        renderer_);

    renderer_ = nullptr;

    SDL_DestroyWindow(
        window_);

    window_ = nullptr;

    SDL_Quit();
}

int App::run(std::string_view testProfile)
{
    if (!initialize(testProfile))
    {
        return 1;
    }

    running_ = true;
    lastCounter_ = SDL_GetPerformanceCounter();
    softwareFramePacer_.reset(SDL_GetTicksNS());

    while (running_)
    {
        const Uint64 currentCounter = SDL_GetPerformanceCounter();
        const Uint64 frequency = SDL_GetPerformanceFrequency();

        const float deltaTime = boundedFrameDeltaSeconds(
            static_cast<float>(currentCounter - lastCounter_) /
            static_cast<float>(frequency));
        lastCounter_ = currentCounter;

        const Uint64 frameStart = currentCounter;
        processEvents();
        const Uint64 eventsComplete = SDL_GetPerformanceCounter();
        update(deltaTime);
        const Uint64 updateComplete = SDL_GetPerformanceCounter();
        render();
        const Uint64 renderComplete = SDL_GetPerformanceCounter();
        if (framePacingConfiguration_.absoluteDeadlineEnabled)
        {
            const Uint64 waitNanoseconds =
                softwareFramePacer_.waitDuration(SDL_GetTicksNS());
            if (waitNanoseconds > 0U)
            {
                SDL_DelayPrecise(waitNanoseconds);
            }
        }
        const Uint64 pacingComplete = SDL_GetPerformanceCounter();
        const auto milliseconds = [frequency](Uint64 start, Uint64 end)
        {
            return frequency == 0U
                ? 0.0F
                : static_cast<float>(end - start) * 1000.0F /
                    static_cast<float>(frequency);
        };
        framePerformance_.record(FramePhaseDurations{
            milliseconds(frameStart, eventsComplete),
            milliseconds(eventsComplete, updateComplete),
            milliseconds(updateComplete, renderComplete),
            milliseconds(renderComplete, pacingComplete),
            milliseconds(frameStart, pacingComplete)});
        ++framePerformanceSequence_;
        if (developerPerformanceOverlayOpen_ &&
            (performanceOverlayLines_.front().empty() ||
             framePerformanceSequence_ % 30U == 0U))
        {
            refreshDeveloperPerformanceOverlay();
        }
        pendingRelativeAimMotion_ = Vec2{};
        input_.endFrame();
    }
    shutdown();
    return 0;
}



namespace
{
std::vector<AssetInstanceId> detailBatteries(const ProfileState &profile, bool inRaid)
{
    std::vector<AssetInstanceId> result;
    for (const auto &[id, asset] : profile.assets.records())
        if (std::holds_alternative<StoredAssetLocation>(asset.location) && publishedContentRegistry().item(asset.definitionId).battery &&
            (inRaid ? assetIsCarried(profile,id) : assetIsBaseAccessible(profile,id))) result.push_back(id);
    return result;
}
const char *lightStateLabel(const WeaponLightProjection &light)
{
    if (!light.binding.deviceAssetId) return "NO WEAPON LIGHT INSTALLED";
    if (!light.remainingMs) return "LIGHT EMPTY";
    if (!light.switchOn) return "WEAPON LIGHT OFF";
    if (light.interrupted || light.flickering) return "LIGHT INTERRUPTED | SHAKE TO RESTORE";
    return light.output ? "WEAPON LIGHT ON" : "LIGHT OUTPUT PAUSED";
}

ItemDetailsDevice detailDevice(const GameSession &session, const ProfileState &profile,
                               const ContentRegistry &content, const AssetRecord &asset, bool inRaid)
{
    const auto &definition = content.item(asset.definitionId);
    if (definition.weaponUse) {
        const auto binding = findWeaponLight(profile, content, asset.instanceId);
        const auto active = session.activeWeaponLight();
        const auto light = queryWeaponLight(profile, content, binding,
            inRaid && active.binding.weaponAssetId == asset.instanceId && active.output);
        return {binding.deviceAssetId, binding.batteryAssetId, light.remainingMs,
            light.capacityMs, lightStateLabel(light)};
    }

    NightVisionProjection vision;
    if (supportsUiNightVisionMount(content, definition)) {
        const auto binding = findNightVision(profile, content, asset.instanceId);
        const auto active = session.activeNightVision();
        vision = queryNightVision(profile, content, binding,
            inRaid && active.binding.helmetAssetId == asset.instanceId && active.output);
    } else if (definition.nightVision && asset.deviceState) {
        vision.binding.deviceAssetId = asset.instanceId;
        vision.vision = definition.nightVision->output;
        vision.switchOn = asset.deviceState->switchOn;
        vision.interrupted = asset.deviceState->interrupted;
        vision.flickering = asset.deviceState->flickerRemainingMs != 0;
        for (const auto &[id, cell] : profile.assets.records()) {
            const auto *installed = std::get_if<InstalledDeviceBatteryLocation>(&cell.location);
            if (!installed || installed->deviceAssetId != asset.instanceId) continue;
            vision.binding.batteryAssetId = id;
            vision.remainingCharges = cell.remainingCharges;
            vision.capacityCharges = content.item(cell.definitionId).maximumCharges;
            break;
        }
    }
    return {vision.binding.deviceAssetId, vision.binding.batteryAssetId,
        vision.remainingCharges, vision.capacityCharges, uiNightVisionStateLabel(vision)};
}

std::optional<HelmetDeviceCommand> detailHelmetFitting(const ProfileState &profile,
    const ContentRegistry &content, const AssetRecord &helmet, AssetInstanceId attachedDevice)
{
    if (profile.pendingRaid || profile.activeBaseDefense || !assetIsBaseAccessible(profile, helmet.instanceId))
        return std::nullopt;
    if (attachedDevice) return HelmetDeviceCommand{helmet.instanceId, 0};
    for (const auto &[id, asset] : profile.assets.records()) {
        if (!std::holds_alternative<StoredAssetLocation>(asset.location)) continue;
        const auto &device = content.item(asset.definitionId).nightVision;
        if (device && device->helmetDefinitionId == helmet.definitionId &&
            assetIsBaseAccessible(profile, id)) return HelmetDeviceCommand{helmet.instanceId, id};
    }
    return std::nullopt;
}
}

void App::handleProfileDetailsPointer(const InventoryPointerEvent &event, bool inRaid)
{
    if (!profileDetailsAsset_ || !windowHasInputFocus_ || pauseMenu_.isOpen() || !inventoryOverlayState_.isOpen()) {
        itemDetailsInteraction_ = {};
        deviceBatteryDrag_.reset();
        return;
    }
    if (event.type == InventoryPointerEventType::Motion && !itemDetailsInteraction_.held && !deviceBatteryDrag_) {
        deviceBatteryDragPosition_ = event.position;
        return;
    }
    const auto &profile = gameSession_.profileForInventoryPresentation();
    const auto *asset = profile.assets.find(*profileDetailsAsset_);
    if (!asset) {
        profileDetailsAsset_.reset();
        itemDetailsInteraction_ = {};
        deviceBatteryDrag_.reset();
        return;
    }
    const auto &content = publishedContentRegistry();
    const auto &definition = content.item(asset->definitionId);
    const bool helmet = supportsUiNightVisionMount(content, definition);
    const bool diagram = definition.weaponUse && weaponDiagramAvailable();
    const auto devices = diagram ? findWeaponPowerDevices(profile, content, asset->instanceId) : std::vector<WeaponLightBinding>{};
    ItemDetailsDevice device;
    if (diagram) {
        for (const auto &binding : devices)
            if (binding.deviceAssetId == itemDetailsInteraction_.expandedDevice)
                device = {binding.deviceAssetId, binding.batteryAssetId};
    } else {
        device = detailDevice(gameSession_, profile, content, *asset, inRaid);
    }
    const bool canFit = helmet && gameFlow_.state() == GameFlowState::Base &&
        gameFlow_.baseWorld().canAccessStash();
    const auto fitting = canFit
        ? detailHelmetFitting(profile, content, *asset, device.device) : std::nullopt;
    const bool accessible = inRaid ? assetIsCarried(profile, asset->instanceId)
                                   : assetIsBaseAccessible(profile, asset->instanceId);
    const bool hasBatteryTray = (definition.weaponUse && (!diagram || device.device)) ||
        ((helmet || definition.nightVision) && device.device && accessible);
    const auto batteries = hasBatteryTray ? detailBatteries(profile, inRaid) : std::vector<AssetInstanceId>{};
    if (deviceBatteryPage_ * kUiDetailsBatteryPageSize >= batteries.size()) deviceBatteryPage_ = 0;
    const bool hadDrag = deviceBatteryDrag_.has_value();
    const bool changed = itemDetailsInteraction_.synchronize({asset->instanceId, device.device,
        profile.revision, deviceBatteryPage_, uiTextRenderer_.language(), inRaid,
        fitting ? std::optional{fitting->deviceAssetId} : std::nullopt});
    if (changed) deviceBatteryDrag_.reset();
    deviceBatteryDragPosition_ = event.position;
    const auto controls = diagram ? weaponDiagramControls() : classicItemDetailsControls();
    auto hit = hitUiItemDetailsControl({event.position.x, event.position.y}, hasBatteryTray && (!diagram || device.device),
        deviceBatteryPage_, batteries.size(), device.battery != 0, fitting.has_value(), controls);
    AssetInstanceId icon{};
    for (const auto &binding : devices) {
        const auto target=weaponBatteryTarget(binding.deviceAssetId);
        if (target.w>0 && uiContains(target, {event.position.x,event.position.y})) {
            icon = binding.deviceAssetId;
            hit = UiItemDetailsControl::DeviceIcon;
            break;
        }
    }
    if (event.type == InventoryPointerEventType::Motion) {
        if (itemDetailsInteraction_.pressedDevice != icon) itemDetailsInteraction_.pressedDevice = 0;
        itemDetailsInteraction_.move(hit);
        return;
    }
    if (event.type == InventoryPointerEventType::LeftButtonDown) {
        if (!itemDetailsInteraction_.down(hit)) return;
        itemDetailsInteraction_.pressedDevice = icon;
        deviceBatteryDrag_.reset();
        if (hit || !hasBatteryTray || !device.device) return;
        for (std::size_t slot = 0; slot < kUiDetailsBatteryPageSize; ++slot) {
            const auto index = deviceBatteryPage_ * kUiDetailsBatteryPageSize + slot;
            if (index >= batteries.size() || !uiContains(controls.cell(slot), {event.position.x, event.position.y})) continue;
            const auto *source = profile.assets.find(batteries[index]);
            if (!source) return;
            deviceBatteryDrag_ = ProfileDragSource{source->instanceId, profile.revision, source->location, 1, source->orientation};
            input_.suppressPrimaryPointerUntilRelease();
            return;
        }
        return;
    }
    if (event.type != InventoryPointerEventType::LeftButtonUp) return;
    const auto operation = itemDetailsInteraction_.up(hit);
    const auto source = deviceBatteryDrag_;
    deviceBatteryDrag_.reset();
    if (changed) {
        if (hadDrag) uiMessage_ = "BATTERY SOURCE CHANGED";
        return;
    }
    if (operation == UiItemDetailsControl::DeviceIcon && icon && icon == itemDetailsInteraction_.pressedDevice) {
        itemDetailsInteraction_.expandedDevice = itemDetailsInteraction_.expandedDevice == icon ? 0 : icon;
        deviceBatteryPage_ = 0;
        uiMessage_.clear();
    } else if (operation == UiItemDetailsControl::Back) {
        inventoryWeaponComponentsOpen_ = false;
        profileDetailsAsset_.reset();
        itemDetailsInteraction_ = {};
        uiMessage_.clear();
    } else if (operation == UiItemDetailsControl::Previous || operation == UiItemDetailsControl::Next) {
        if (operation == UiItemDetailsControl::Previous) --deviceBatteryPage_;
        else ++deviceBatteryPage_;
        itemDetailsInteraction_.pressed.reset();
    } else if (operation == UiItemDetailsControl::ChangeHelmetDevice && fitting) {
        changeInventoryHelmetDevice(*fitting);
        itemDetailsInteraction_.pressed.reset();
    } else if (operation == UiItemDetailsControl::RemoveBattery) {
        changeInventoryBattery({device.device, 0});
        itemDetailsInteraction_.pressed.reset();
    } else if (source && hasBatteryTray && device.device &&
               uiContains(controls.drop, {event.position.x, event.position.y})) {
        if (!profileDragSourceMatches(profile, *source)) {
            uiMessage_ = "BATTERY SOURCE CHANGED";
        } else {
            changeInventoryBattery({device.device, source->instanceId});
        }
        itemDetailsInteraction_.pressed.reset();
    }
    input_.suppressPrimaryPointerUntilRelease();
}

void App::changeInventoryBattery(DeviceBatteryCommand command)
{
    if(deferInventoryBarrier([this,command]{changeInventoryBattery(command);}))return;
    const auto finish=[this](const InventoryReceipt &receipt){uiMessage_=receipt.succeeded?"BATTERY CHANGE COMPLETE":receipt.message;};
    if(gameSession_.alphaRaidActive() || gameSession_.developerRangeActive())
        finish(gameSession_.changeDeviceBattery(command,nextProfileTransactionId("device-battery")));
    else submitProfileUi<InventoryReceipt>(command,nextProfileTransactionId("device-battery"),finish);
}

void App::changeInventoryHelmetDevice(HelmetDeviceCommand command)
{
    if (deferInventoryBarrier([this, command] { changeInventoryHelmetDevice(command); })) return;
    submitProfileUi<InventoryReceipt>(command, nextProfileTransactionId("helmet-device"),
        [this, installing = command.deviceAssetId != 0](const InventoryReceipt &receipt) {
            uiMessage_ = !receipt.succeeded ? receipt.message :
                installing ? "NIGHT VISION INSTALLED" : "NIGHT VISION REMOVED";
        });
}

bool App::drawCurrentWeaponDiagram(const ProfileState &profile, const AssetRecord &asset)
{
    const auto &content = publishedContentRegistry();
    const auto language = uiTextRenderer_.language();
    const bool raid = gameSession_.alphaRaidActive();
    auto &cache = weaponDetailsCache_;
    if (!cache.model || !itemDetailsInteraction_.identity || cache.profile != &profile ||
        cache.profileId != profile.profileId || cache.revision != profile.revision ||
        cache.model->instanceId != asset.instanceId || cache.language != language || cache.inRaid != raid) {
        cache.profile = &profile;
        cache.profileId = profile.profileId;
        cache.revision = profile.revision;
        cache.language = language;
        cache.inRaid = raid;
        cache.model = projectUiItemDetails(profile, content, asset.instanceId, language);
        cache.slots = weaponDiagramSlots(profile,asset);
        cache.devices = findWeaponPowerDevices(profile, content, asset.instanceId);
        cache.batteries = detailBatteries(profile, raid);
        cache.ammo = projectUiAmmoInspectionLines(profile, content, asset, language);
    }
    if (!cache.model || !fieldKit_->draw(language == UiLanguage::SimplifiedChinese, true)) return false;
    ItemDetailsDevice device;
    for (const auto &binding : cache.devices) {
        if (binding.deviceAssetId != itemDetailsInteraction_.expandedDevice) continue;
        const auto light = queryWeaponLight(profile, content, binding, false);
        device = {binding.deviceAssetId, light.capacityMs ? binding.batteryAssetId : 0, light.remainingMs, light.capacityMs,
                  binding.laser ? "Laser Indicator" : "Weapon Flashlight"};
    }
    if (deviceBatteryPage_ * kUiDetailsBatteryPageSize >= cache.batteries.size()) deviceBatteryPage_ = 0;
    if (itemDetailsInteraction_.synchronize({asset.instanceId, device.device, profile.revision, deviceBatteryPage_,
                                              language, raid, std::nullopt})) deviceBatteryDrag_.reset();
    renderWeaponDiagram(profile, asset, *cache.model, device, cache.batteries);
    return true;
}

void App::renderProfileWeaponDetails()
{
    if (!profileDetailsAsset_) return;
    const auto &profile = gameSession_.profileForInventoryPresentation();
    const auto &content = publishedContentRegistry();
    if (weaponDiagramAvailable()) {
        const auto *selected = profile.assets.find(*profileDetailsAsset_);
        if (selected && content.item(selected->definitionId).weaponUse) {
            if (drawCurrentWeaponDiagram(profile, *selected)) return;
            weaponDiagramFailed_ = true;
        }
    }
    const auto model = projectUiItemDetails(profile, content, *profileDetailsAsset_, uiTextRenderer_.language());
    if (!model) {
        profileDetailsAsset_.reset();
        deviceBatteryDrag_.reset();
        itemDetailsInteraction_ = {};
        return;
    }
    const auto &asset = *profile.assets.find(*profileDetailsAsset_);
    const auto &definition = content.item(asset.definitionId);
    if (model->kind == UiItemDetailsKind::Melee) { renderProfileMeleeDetails(asset, definition); return; }
    if (model->kind == UiItemDetailsKind::Decoy || model->kind == UiItemDetailsKind::Grenade ||
        model->kind == UiItemDetailsKind::Illumination || model->kind == UiItemDetailsKind::Smoke ||
        model->kind == UiItemDetailsKind::FireZone || model->kind == UiItemDetailsKind::Alarm) {
        renderProfileDecoyDetails(asset, definition); return;
    }
    const auto choose = [&](const char *zh, const char *en) { return uiTextRenderer_.language() == UiLanguage::SimplifiedChinese ? zh : en; };
    const bool inRaid = gameSession_.alphaRaidActive();
    const bool helmet = model->kind == UiItemDetailsKind::Helmet;
    const bool weapon = model->kind == UiItemDetailsKind::Weapon;
    const bool freightKey = model->kind == UiItemDetailsKind::FreightKey;
    const auto device = detailDevice(gameSession_, profile, content, asset, inRaid);
    const bool canFit = helmet && gameFlow_.state() == GameFlowState::Base &&
        gameFlow_.baseWorld().canAccessStash();
    const auto fitting = canFit
        ? detailHelmetFitting(profile, content, asset, device.device) : std::nullopt;
    const bool accessible = inRaid ? assetIsCarried(profile, asset.instanceId)
                                   : assetIsBaseAccessible(profile, asset.instanceId);
    const bool hasBatteryTray = weapon || (device.device && accessible);
    const auto batteries = hasBatteryTray ? detailBatteries(profile, inRaid) : std::vector<AssetInstanceId>{};
    if (deviceBatteryPage_ * kUiDetailsBatteryPageSize >= batteries.size()) deviceBatteryPage_ = 0;
    if (itemDetailsInteraction_.synchronize({asset.instanceId, device.device, profile.revision,
        deviceBatteryPage_, uiTextRenderer_.language(), inRaid,
        fitting ? std::optional{fitting->deviceAssetId} : std::nullopt})) deviceBatteryDrag_.reset();
    uiFinalPanel(renderer_, uiItemDetailsPanel());
    uiFinalTextAt(renderer_, uiTextRenderer_, 70, 96, model->title, 600, 22);
    renderFoundationButton(21000, uiItemDetailsBack(), "BACK TO INVENTORY", true, false, false, {}, 14);
    uiFinalTextAt(renderer_, uiTextRenderer_, 70, 148, model->name, 530, 20);
    uiFinalPanel(renderer_, {70, 184, 540, 140});
    renderBaseSupplyImage(model->definitionId, uiItemDetailsImage(model->kind));
    for (std::size_t i = 0; i < model->metrics.size(); ++i) {
        const auto r = uiItemDetailsMetric(model->kind, i);
        uiFinalText(renderer_, uiTextRenderer_, {r.x, r.y, r.w, 20}, model->metrics[i].label, 12, 1, {157, 181, 174, 255});
        uiFinalText(renderer_, uiTextRenderer_, {r.x, r.y + 21, r.w, 29}, model->metrics[i].value, 20);
    }
    uiFinalTextAt(renderer_, uiTextRenderer_, 70, 452, model->status, 530, 12, 1, {157, 181, 174, 255});
    if (weapon) {
        uiFinalTextAt(renderer_, uiTextRenderer_, 640, 148, "INSTALLED COMPONENTS", 548, 16);
        uiFinalPanel(renderer_, {630, 184, 570, 140});
        if (model->components.empty()) uiFinalTextAt(renderer_, uiTextRenderer_, 648, 198, "DEFAULT CONFIGURATION", 530, 14);
        const float componentStride = model->components.size() > 4 ? 21.0F : 30.0F;
        for (std::size_t i = 0; i < model->components.size(); ++i)
            uiFinalTextAt(renderer_, uiTextRenderer_, 648, 193 + static_cast<float>(i) * componentStride, model->components[i], 530, 14);
    } else if (freightKey) {
        uiFinalTextAt(renderer_, uiTextRenderer_, 640, 148, "UNLOCK LOCATION", 548, 16);
        uiFinalPanel(renderer_, {630, 184, 570, 140});
        for (std::size_t i = 0; i < model->notes.size(); ++i)
            uiFinalTextAt(renderer_, uiTextRenderer_, 648, 198 + static_cast<float>(i) * 32,
                          model->notes[i], 530, i == 0 ? 16 : 14);
    } else {
        uiFinalTextAt(renderer_, uiTextRenderer_, 640, 148, "NIGHT VISION MOUNT", 548, 16);
        uiFinalPanel(renderer_, {630, 184, 570, 140});
        if (helmet) {
            const auto *installed = profile.assets.find(device.device);
            const auto *candidate = fitting ? profile.assets.find(fitting->deviceAssetId) : nullptr;
            uiFinalTextAt(renderer_, uiTextRenderer_, 648, 198,
                installed ? content.item(installed->definitionId).displayName : "NO NIGHT VISION INSTALLED", 530, 16);
            if (!installed) uiFinalTextAt(renderer_, uiTextRenderer_, 648, 230,
                candidate ? content.item(candidate->definitionId).displayName :
                    canFit ? "NO ACCESSIBLE NIGHT VISION" : "HELMET FITTING NEEDS BASE STORAGE", 530, 14);
            renderFoundationButton(21004, uiItemDetailsHelmetDeviceButton(),
                installed ? "REMOVE NIGHT VISION" : "INSTALL NIGHT VISION",
                fitting.has_value(), false, false, {}, 14);
        } else {
            uiFinalTextAt(renderer_, uiTextRenderer_, 648, 198, "FITS BASIC HELMET", 530, 16);
            uiFinalTextAt(renderer_, uiTextRenderer_, 648, 230, "FIT AT BASE VIA HELMET DETAILS", 530, 14);
        }
    }
    if (!hasBatteryTray) {
        renderUiItemDetailsFeedback(renderer_, uiTextRenderer_, itemDetailsInteraction_, model->kind, uiMessage_);
        return;
    }
    uiFinalTextAt(renderer_, uiTextRenderer_, 640, 340, weapon ? "WEAPON LIGHT" : "NIGHT VISION", 420, 16);
    uiFinalTextAt(renderer_, uiTextRenderer_, 640, 373, device.state, 432, 14);
    uiFinalTextAt(renderer_, uiTextRenderer_, 640, 398,
        fmt::format("{} {}%", choose("电量", "Charge"), device.capacity ? static_cast<std::uint64_t>(device.remaining) * 100 / device.capacity : 0), 432, 12);
    renderFoundationButton(21001, uiItemDetailsRemoveBattery(), "REMOVE BATTERY", device.device && device.battery, false, false, {}, 12);
    uiFinalPanel(renderer_, uiItemDetailsBatterySlot(), device.device && !device.battery);
    if (device.battery) {
        const auto *battery = profile.assets.find(device.battery);
        if (battery) renderBaseSupplyImage(battery->definitionId, {1105, 357, 66, 38});
    }
    uiFinalText(renderer_, uiTextRenderer_, {1096, 397, 84, 24}, choose("电池槽", "SLOT"), 12);
    uiFinalTextAt(renderer_, uiTextRenderer_, 640, 458,
        device.device ? choose("将下方一节电池拖入电池槽", "Drag one battery into the slot") : "NO WEAPON LIGHT INSTALLED", 548, 12);
    for (std::size_t slot = 0; slot < kUiDetailsBatteryPageSize; ++slot) {
        const auto index = deviceBatteryPage_ * kUiDetailsBatteryPageSize + slot;
        const auto bounds = uiItemDetailsBattery(slot);
        uiFinalPanel(renderer_, bounds);
        if (index >= batteries.size()) continue;
        const auto &battery = *profile.assets.find(batteries[index]);
        const auto &batteryDefinition = content.item(battery.definitionId);
        renderBaseSupplyImage(battery.definitionId, {bounds.x + 7, bounds.y + 5, 38, 33});
        uiFinalText(renderer_, uiTextRenderer_, {bounds.x + 48, bounds.y + 8, 50, 23}, fmt::format("×{}", battery.quantity), 12);
        const auto percent = batteryDefinition.maximumCharges ? static_cast<std::uint64_t>(battery.remainingCharges) * 100 / batteryDefinition.maximumCharges : 0;
        uiFinalText(renderer_, uiTextRenderer_, {bounds.x + 7, bounds.y + 40, 90, 24}, fmt::format("{}%", percent), 14);
    }
    uiFinalTextAt(renderer_, uiTextRenderer_, 70, 570,
        batteries.empty() ? choose("没有可用电池", "No accessible batteries") : choose("换电后旧电池按原规则放回；取消拖放不消耗", "Old cells return through the existing rules; cancelling consumes nothing"), 1120, 12);
    renderFoundationButton(21002, uiItemDetailsPrevious(), choose("上一页", "PREV"), deviceBatteryPage_ > 0, false, false, {}, 12);
    renderFoundationButton(21003, uiItemDetailsNext(), choose("下一页", "NEXT"), (deviceBatteryPage_ + 1) * kUiDetailsBatteryPageSize < batteries.size(), false, false, {}, 12);
    uiFinalTextAt(renderer_, uiTextRenderer_, 330, 608,
        fmt::format("{} / {}", deviceBatteryPage_ + 1, std::max<std::size_t>(1, (batteries.size() + kUiDetailsBatteryPageSize - 1) / kUiDetailsBatteryPageSize)), 300, 14);
    renderUiItemDetailsFeedback(renderer_, uiTextRenderer_, itemDetailsInteraction_, model->kind, uiMessage_,
        projectUiAmmoInspectionLines(profile, content, asset, uiTextRenderer_.language()));
    if (deviceBatteryDrag_) {
        const SDL_FRect ghost{deviceBatteryDragPosition_.x - 16, deviceBatteryDragPosition_.y - 12, 32, 24};
        SDL_SetRenderDrawColor(renderer_, 113, 191, 179, 210);
        SDL_RenderFillRect(renderer_, &ghost);
    }
}

namespace
{
SDL_FRect personalInventoryTabRect(int tab)
{
    return {42.0F + tab * 192.0F, 94, 184, 32};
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
    const auto width = personal ? 9 : 8;
    const int page =
        location.origin.y / 8 * ((size.width + width - 1) / width) +
        location.origin.x / width + 1;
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
                external, &profilePresentation_, activeProfileCanvas()));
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
        if (external && contains(SDL_FRect{1004, 64, 136, 24}, point))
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
        if (profilePresentation_.returnContainer &&
            contains(inventoryReturnViewRect(canvas), point))
        {
            profilePresentation_.remember(*profilePresentation_.returnContainer,
                                          profilePresentation_.returnOrigin);
            profilePresentation_.returnContainer.reset();
            refresh();
            return true;
        }
        if (profilePresentation_.locateAsset &&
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
        else
            viewport.pan(navigation->columns, navigation->rows);
        profilePresentation_.remember(selected->container, viewport.origin);
        profilePresentation_.returnContainer.reset();
        refresh();
    }
    return true;
}

void App::updateProfilePresentationHover(float deltaTime)
{
    const bool warehouse = fieldKitPageOpen();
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
        contains(SDL_FRect{1004, 64, 136, 24}, profilePresentationPointer_))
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
        const bool hover = enabled && windowHasInputFocus_ && pointerWorldPosition_ &&
                           uiPointerInside_ && uiContains(rect,*pointerWorldPosition_);
        if (outline) {
            SDL_SetRenderDrawColor(renderer_,hover || active ? 68 : 42,hover || active ? 71 : 47,hover || active ? 75 : 51,255);
            SDL_RenderFillRect(renderer_,&rect);
            SDL_SetRenderDrawColor(renderer_,active ? 230 : 114,active ? 196 : 119,active ? 149 : 122,255);
            SDL_RenderRect(renderer_,&rect);
        }
        SDL_SetRenderDrawColor(renderer_,enabled ? 237 : 155,enabled ? 231 : 159,enabled ? 220 : 161,255);
        const int size=rect.w < 40 ? 17 : 13;
        uiTextRenderer_.renderBox(renderer_,{rect.x+2,rect.y+1,rect.w-4,rect.h-1},
                                  label,{size,UiTextAlign::Center,1});
    };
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
    button(inventoryPageStatusRect(canvas),pageLabel,true,locating,locating);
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
                3111, {1004, 64, 136, 24},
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
    const bool stash = !inRaid && (inventoryOverlayState_.showsExternalContainer() || gameFlow_.activeBaseFacility() == BaseFacilityKind::Storage) && !external;
    const auto hit = profileAssetHitAt(gameSession_.profileForInventoryPresentation(), sourcePoint, stash,
                                     external, &profilePresentation_, activeProfileCanvas());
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
    const bool stash = !raid && (inventoryOverlayState_.showsExternalContainer() || gameFlow_.activeBaseFacility() == BaseFacilityKind::Storage) && !external;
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
                                          external, &profilePresentation_, activeProfileCanvas());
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
    if (!asset) return;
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
