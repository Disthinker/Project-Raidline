#pragma once

#include "texture.h"
#include "vec2.h"

#include <array>
#include <filesystem>
#include <functional>
#include <optional>
#include <vector>

struct HomeTownSupply;

// One authored room, one scene origin. Both camera passes read the same
// immutable textures and gameplay snapshot, including through a scope.
class TownSupplyArt
{
public:
    bool load(SDL_Renderer *, const std::filesystem::path &root);
    void clear() noexcept;
    [[nodiscard]] bool drawInterior(SDL_Renderer *, const HomeTownSupply &, Vec2 playerCenter) const;
    // The callback submits only sprite draws. It can run once per visible strip.
    [[nodiscard]] bool clipAvatar(SDL_Renderer *, const HomeTownSupply &, Vec2 center,
                                  const std::function<void()> &drawSprite) const;
    void foreground(SDL_Renderer *, const HomeTownSupply &, Vec2 playerCenter) const;
    [[nodiscard]] bool drawStreet(SDL_Renderer *, Vec2 outdoorDoor) const;

private:
    using Variants = std::array<Texture,3>;
    using Mask = std::vector<SDL_Rect>;
    struct Front
    {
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
