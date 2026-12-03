#pragma once
#include <algorithm>

#include "tactical_device_domain.h"
#include "ui_foundation.h"

#include <optional>

enum class UiItemDetailsKind { Weapon, Melee, Decoy, Grenade, Helmet, NightVision, FreightKey, Illumination, Smoke, FireZone, Alarm };
struct UiItemDetailsMetric {
    std::string label;
    std::string value;
};
// Read-only presentation of an existing instance. No guessed prices, ownership,
// ammunition or transaction eligibility are added here.
struct UiItemDetailsProjection {
    UiItemDetailsKind kind{UiItemDetailsKind::Weapon};
    AssetInstanceId instanceId{};
    ItemDefinitionId definitionId;
    std::string title, name, status;
    std::vector<UiItemDetailsMetric> metrics;
    std::vector<std::string> notes, components;
    bool warning{};
};
[[nodiscard]] bool supportsUiNightVisionMount(const ContentRegistry &, const ItemDefinition &);
[[nodiscard]] std::optional<UiItemDetailsProjection> projectUiItemDetails(
    const ProfileState &, const ContentRegistry &, AssetInstanceId, UiLanguage);

inline constexpr std::size_t kUiDetailsBatteryPageSize{10};
[[nodiscard]] SDL_FRect uiItemDetailsPanel() noexcept;
[[nodiscard]] SDL_FRect uiItemDetailsBack() noexcept;
[[nodiscard]] SDL_FRect uiItemDetailsImage(UiItemDetailsKind) noexcept;
[[nodiscard]] SDL_FRect uiItemDetailsMetric(UiItemDetailsKind, std::size_t) noexcept;
[[nodiscard]] SDL_FRect uiItemDetailsBattery(std::size_t) noexcept;
[[nodiscard]] SDL_FRect uiItemDetailsBatterySlot() noexcept;
[[nodiscard]] SDL_FRect uiItemDetailsRemoveBattery() noexcept;
[[nodiscard]] SDL_FRect uiItemDetailsHelmetDeviceButton() noexcept;
[[nodiscard]] SDL_FRect uiItemDetailsPrevious() noexcept;
[[nodiscard]] SDL_FRect uiItemDetailsNext() noexcept;
[[nodiscard]] SDL_FRect uiItemDetailsFeedback(UiItemDetailsKind) noexcept;

// A partial charge always leaves at least one filled and one unfilled pixel.
[[nodiscard]] constexpr int uiBatteryFillWidth(std::uint32_t remaining, std::uint32_t capacity) noexcept {
    constexpr int width=28;
    if (!remaining || !capacity) return 0;
    if (remaining>=capacity) return width;
    const int pixels=static_cast<int>((std::uint64_t{remaining}*width+capacity/2)/capacity);
    return std::clamp(pixels,1,width-1);
}

struct ItemDetailsDevice {
    AssetInstanceId device{}, battery{};
    std::uint32_t remaining{}, capacity{};
    std::string_view state;
};

struct UiItemDetailsControls {
    SDL_FRect back, previous, next, remove, drop, firstCell;
    float cellStride{};
    SDL_FRect cell(std::size_t index) const noexcept {
        auto r = firstCell;
        r.x += static_cast<float>(index) * cellStride;
        return r;
    }
};
[[nodiscard]] UiItemDetailsControls classicItemDetailsControls() noexcept;

enum class UiItemDetailsControl { Back, Previous, Next, RemoveBattery, ChangeHelmetDevice, DeviceIcon };
[[nodiscard]] std::optional<UiItemDetailsControl> hitUiItemDetailsControl(
    Vec2, bool hasBatteryTray, std::size_t page, std::size_t batteries,
    bool canRemove, bool canChangeHelmetDevice = false,
    const UiItemDetailsControls &controls = classicItemDetailsControls()) noexcept;

// A press is bound to the exact displayed object and page. Moving out cancels
// the press permanently; a later release cannot revive it or act on a new view.
struct UiItemDetailsIdentity {
    AssetInstanceId item{}, device{};
    ProfileRevision revision{};
    std::size_t page{};
    UiLanguage language{UiLanguage::SimplifiedChinese};
    bool raid{};
    std::optional<AssetInstanceId> fittingCandidate;
    bool operator==(const UiItemDetailsIdentity &) const = default;
};
struct UiItemDetailsInteraction {
    std::optional<UiItemDetailsIdentity> identity;
    std::optional<UiItemDetailsControl> pressed;
    bool held{};
    AssetInstanceId expandedDevice{}, pressedDevice{};
    std::optional<Uint64> diagramOpenedAt;
    int feedbackScroll{}, feedbackMaximum{};
    std::string feedbackKey;
    [[nodiscard]] bool synchronize(const UiItemDetailsIdentity &) noexcept;
    [[nodiscard]] bool down(std::optional<UiItemDetailsControl>) noexcept;
    void move(std::optional<UiItemDetailsControl>) noexcept;
    [[nodiscard]] std::optional<UiItemDetailsControl> up(
        std::optional<UiItemDetailsControl>) noexcept;
};
void renderUiItemDetailsFeedback(SDL_Renderer *, UiTextRenderer &,
    UiItemDetailsInteraction &, UiItemDetailsKind, std::string_view,
    const std::vector<std::string> &detailLines = {},
    std::optional<SDL_FRect> area = {});
