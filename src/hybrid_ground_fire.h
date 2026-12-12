#pragma once

#include "raid_space_spatial_index.h"
#include "texture.h"

#include <array>
#include <filesystem>
#include <functional>
#include <unordered_set>
#include <vector>

class HybridGroundFire
{
public:
    static constexpr std::size_t kAccentLimit = 16;
    static constexpr float kNearDistance = 420.0F;
    using Visible = std::function<bool(Vec2)>;

    bool load(SDL_Renderer *, const std::filesystem::path &);
    [[nodiscard]] bool ready() const noexcept { return clusters_.valid(); }
    void accept(std::uint64_t explosionId, Vec2 origin);
    void advance(float seconds, Vec2 observer);
    void drawGround(SDL_Renderer *, const RaidSpaceBlockerIndex &, const Visible &) const;
    void draw(SDL_Renderer *, const RaidSpaceBlockerIndex &, const Visible &, bool foreground) const;
    void clear();

    [[nodiscard]] std::size_t activeCount() const noexcept { return fires_.size(); }
    [[nodiscard]] const auto &activeFires() const noexcept { return fires_; }
    [[nodiscard]] std::size_t accentCount() const noexcept;

private:
    friend class VfxFireBottle;
    struct Tile { int width{}, height{}, anchorX{}, anchorY{}, top{}, columns{}; };
    struct Patch
    {
        Vec2 offset;
        float start{}, end{}, ignition{}, release{}, bias{};
        int cycles{}, tile{};
    };
    struct Birth { float time{}; std::size_t patch{}; int turn{}; bool spark{}; };
    struct Accent
    {
        Vec2 offset;
        float z{}, vx{}, vz{}, age{}, life{}, width{};
        int turn{};
        bool spark{};
    };
    struct Ember { Vec2 offset; float starts{}, ends{}, phase{}; };
    struct Fire
    {
        Vec2 origin;
        float age{}, fraction{};
        std::uint32_t rng{};
        std::array<Patch, 13> patches;
        std::array<Ember, 25> embers;
        std::vector<Birth> births;
        std::size_t nextBirth{};
        std::array<Accent, kAccentLimit> accents;
        std::size_t accentCount{};
    };

    static void stepAccents(Fire &, bool near);
    std::array<Tile, 6> tiles_;
    Texture clusters_, accents_;
    std::vector<Fire> fires_;
    std::unordered_set<std::uint64_t> seen_;
    bool forwardDraw(SDL_Renderer *, SDL_Texture *, SDL_FRect source, SDL_FRect dest,
                     Vec2 origin, Vec2 ground, const RaidSpaceBlockerIndex &, const Visible &) const;
};
