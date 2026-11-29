#pragma once

#include "raid_urban_wildlife_runtime.h"

#include <SDL3/SDL_rect.h>
#include <cstddef>
#include <filesystem>
#include <memory>
#include <optional>

struct SDL_Renderer;

// The authored package contains right-facing source frames. Facing left is a
// render-time mirror so the source pixels and animation timings stay singular.
enum class RaidUrbanBirdArtClip
{
    Peck,
    Alert,
    Hop,
    Takeoff,
    Flight,
    Landing
};

struct RaidUrbanBirdDrawCommand
{
    RaidUrbanBirdSpecies species{RaidUrbanBirdSpecies::Crow};
    RaidUrbanBirdArtClip clip{RaidUrbanBirdArtClip::Peck};
    std::size_t frameIndex{};
    SDL_FRect destination{};
    bool mirrorHorizontally{};
};

// SDL-only presentation adapter. GameplayWorld and the wildlife runtime own
// behavior; this class only turns their immutable projection into cached art.
class RaidUrbanWildlifeArt
{
public:
    RaidUrbanWildlifeArt();
    ~RaidUrbanWildlifeArt();
    RaidUrbanWildlifeArt(const RaidUrbanWildlifeArt &) = delete;
    RaidUrbanWildlifeArt &operator=(const RaidUrbanWildlifeArt &) = delete;
    RaidUrbanWildlifeArt(RaidUrbanWildlifeArt &&) noexcept;
    RaidUrbanWildlifeArt &operator=(RaidUrbanWildlifeArt &&) noexcept;

    // Call lazily when the first urban-wildlife projection becomes visible.
    // Every PNG is decoded once here and retained for subsequent frames.
    [[nodiscard]] bool load(
        SDL_Renderer *, const std::filesystem::path &assetRoot);
    void reset() noexcept;
    [[nodiscard]] bool valid() const noexcept;

    [[nodiscard]] std::size_t frameCount(
        RaidUrbanBirdSpecies, RaidUrbanBirdArtClip) const noexcept;
    [[nodiscard]] float clipDurationSeconds(
        RaidUrbanBirdSpecies, RaidUrbanBirdArtClip) const noexcept;
    [[nodiscard]] std::optional<RaidUrbanBirdDrawCommand> project(
        const RaidUrbanBirdProjection &) const noexcept;
    [[nodiscard]] bool draw(
        SDL_Renderer *, const RaidUrbanBirdProjection &, const Rect *visible = nullptr) const noexcept;

private:
    struct Data;
    std::unique_ptr<Data> data_;
};
