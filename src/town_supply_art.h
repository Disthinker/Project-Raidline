#pragma once

#include "texture.h"
#include "vec2.h"
#include <SDL3/SDL_pixels.h>

#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string_view>
#include <vector>

struct HomeTownSupply;
struct TownReveal;
class UiRaidVisibilityV6;

// One authored room, one scene origin. Both camera passes read the same
// day-specific material textures and gameplay snapshot, including through a scope.
class TownSupplyArt
{
public:
    bool load(SDL_Renderer *, const std::filesystem::path &root);
    void clear() noexcept;
    [[nodiscard]] bool drawInterior(SDL_Renderer *, const HomeTownSupply &, Vec2 playerCenter,
                                    std::uint64_t completedDays = 0) const;
    // The callback submits only sprite draws. It can run once per visible strip.
    [[nodiscard]] bool clipAvatar(SDL_Renderer *, const HomeTownSupply &, Vec2 center,
                                  const std::function<void()> &drawSprite,bool reveal=true,const TownReveal *pose=nullptr) const;
    void revealFloor(SDL_Renderer *,std::string_view,const std::vector<SDL_Rect> &) const;
    void receivers(UiRaidVisibilityV6 &,const HomeTownSupply &,Vec2) const;
    void foreground(SDL_Renderer *, const HomeTownSupply &, Vec2 playerCenter) const;
    [[nodiscard]] bool drawStreet(SDL_Renderer *, Vec2 outdoorDoor) const;

private:
    using Variants = std::array<Texture,3>;
    using Mask = std::vector<SDL_Rect>;
    struct SurfaceLayer {
        SDL_Texture *image{};
        SDL_Rect area{};
        std::vector<SDL_Color> original;
    };
    [[nodiscard]] bool ageSurfaces(std::uint64_t completedDays) const;
    std::vector<SurfaceLayer> surfaces_;
    mutable int appliedDay_{};
    struct Front
    {
        std::size_t receiver{};
        bool stock{};
        float depth{};
        std::optional<std::size_t> container;
        Variants faces;
        std::array<Mask,3> mask;
    };
    SDL_Renderer *owner_{};
    Texture base_, stock_, hide_, street_, cutaway_;
    Variants doors_;
    std::array<Texture,2> doorCaps_, doorSides_;
    std::array<Mask,2> capMasks_, sideMasks_;
    std::array<Variants,6> containers_;
    std::vector<Front> fronts_;
};

// Keep the existing viewport and any scope clip while removing foreground runs.
bool drawTownClipped(SDL_Renderer *,Vec2,const std::function<void()> &,
    const std::function<void(const std::function<void(SDL_Rect)> &)> &,bool reveal=true,const TownReveal *pose=nullptr);
