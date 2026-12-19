#pragma once

#include "rect.h"
#include "shot_resolution.h"
#include "texture.h"

#include <array>
#include <deque>
#include <filesystem>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>

class UiRaidVisibilityV6;

class RaidBloodVfx {
public:
    bool loadSettledInfected(SDL_Renderer *, const std::filesystem::path &);
    bool loadHeadPools(const std::filesystem::path &);
    void clear();
    void releaseTextures();
    void enterSpace(std::string_view);
    void advance(float seconds);
    void accept(const HitResult &, Vec2 worldSize, std::span<const Rect> walls, std::uint64_t seed = 0);
    void drawGround(SDL_Renderer *, Rect visible, UiRaidVisibilityV6 &);
    [[nodiscard]] bool hasHeadDeath(CombatTargetId id) const noexcept;
    void drawSettledInfected(SDL_Renderer *, UiRaidVisibilityV6 &) const;
    void drawAir(SDL_Renderer *, const UiRaidVisibilityV6 &) const;

private:
    friend struct RaidLightConeVisibilityUiTestAccess;
    static constexpr int tileSize = 64;
    using TileCoord = std::pair<int, int>;
    struct Tile {
        std::array<std::uint8_t, tileSize * tileSize> coverage{}, poolCoverage{};
        int left{tileSize}, top{tileSize}, right{}, bottom{};
        std::uint64_t revision{};
    };
    struct Image {
        Texture texture;
        std::uint64_t revision{}, use{};
    };
    struct Deposit { int x{}, y{}; std::uint8_t coverage{}; };
    struct Particle {
        Vec2 from, direction;
        float travel{}, drag{}, age{}, life{}, height{}, lift{};
        float width{}, detachTime{};
        bool lands{};
        std::vector<Deposit> deposits;
        bool ruptureFragment{};
        [[nodiscard]] Vec2 point(float time) const;
        [[nodiscard]] Vec2 airbornePoint(float time) const;
    };
    struct PoolPixel { int x, y; std::uint8_t opacity, frame; };
    struct Pool {
        double starts{};
        int applied{-1};
        std::vector<PoolPixel> pixels;
    };
    struct SettledInfected {
        Vec2 headAnchor;
        double settlesAt{};
        bool ruptured{}, flipped{};
    };
    struct Space {
        std::map<TileCoord, Tile> ground;
        std::deque<std::pair<ShotId, CombatTargetId>> seen;
        std::map<CombatTargetId, SettledInfected> headDeaths;
        std::vector<Pool> pools;
    };
    void settle(const Particle &);
    void deposit(Deposit, bool pool);
    void addHeadDeath(const HitResult &, Vec2 worldSize, Vec2 incoming,
                      std::span<const Rect> walls, std::uint64_t seed);
    double seconds_{};
    std::uint64_t generation_{};
    std::vector<std::uint8_t> headPoolMasks_;
    Texture settledInfected_;
    std::map<std::string, Space, std::less<>> spaces_;
    std::string spaceId_;
    Space *active_{};
    std::vector<Particle> air_;
    std::map<TileCoord, Image> images_;
    std::uint64_t drawCount_{};
};
