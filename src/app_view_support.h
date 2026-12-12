#pragma once

#include "rect.h"
#include "inventory_interaction.h"
#include "sound_event.h"
#include "ui_visibility_field.h"
#include <SDL3/SDL_rect.h>
#include <cstdint>
#include <optional>
#include <span>

enum class RaidOutdoorPropKind : std::uint8_t;
struct DeveloperWeaponTuningSnapshot;
struct ProfileState;
struct RaidLostWeaponPursuitSnapshot;
struct WeaponLightProjection;

namespace raidline::view {
SoundEventId weaponShotSound(const std::optional<DeveloperWeaponTuningSnapshot> &tuning);
inline constexpr int kWindowWidth{1280};
inline constexpr int kWindowHeight{720};
inline constexpr std::size_t kBaseBuildCardsPerPage{4U};
inline constexpr float kEnemySpriteWidth{64.0f};
inline constexpr float kEnemySpriteHeight{80.0f};
inline constexpr float kEnemyMoveSourceFrameWidth{256.0f};
inline constexpr float kEnemyMoveSourceFrameHeight{320.0f};
inline constexpr float kEnemyMoveLeftRowY{0.0f};
inline constexpr float kEnemyMoveRightRowY{320.0f};
inline constexpr std::size_t kEnemyMoveFrameCount{6};
SDL_FRect baseActionButton(std::size_t index) noexcept;
SDL_FRect baseBuildBarBounds() noexcept;
SDL_FRect baseFacilityInspectorBounds() noexcept;
SDL_FRect baseOperationsOverviewBounds() noexcept;
const char *raidOutdoorPropLabel(RaidOutdoorPropKind kind) noexcept;
const RaidLostWeaponPursuitSnapshot *lostWeaponPursuit(const ProfileState &profile) noexcept;
UiVisibilityField playerVisibilityField(Vec2 center, Vec2 aim, Vec2 facing, float brightness,
                                        float reach, std::span<const Rect> walls);
const char *lightStateLabel(const WeaponLightProjection &light);
} // namespace raidline::view
