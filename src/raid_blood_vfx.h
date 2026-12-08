#pragma once

#include "rect.h"
#include "shot_resolution.h"
#include "texture.h"

#include <array>
#include <deque>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>

class UiRaidVisibilityV6;

class RaidBloodVfx {
public:
    void clear();
    void releaseTextures();
    void enterSpace(std::string_view);
    void advance(float seconds);
    void accept(const HitResult &, Vec2 worldSize, std::span<const Rect> walls);
    void drawGround(SDL_Renderer *, Rect visible, UiRaidVisibilityV6 &);
    void drawAir(SDL_Renderer *, const UiRaidVisibilityV6 &) const;

private:
    friend struct RaidLightConeVisibilityUiTestAccess;
    static constexpr int tileSize = 64;
    using TileCoord = std::pair<int, int>;
    struct Tile {
        std::array<std::uint8_t, tileSize * tileSize> coverage{};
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
        [[nodiscard]] Vec2 point(float time) const;
        [[nodiscard]] Vec2 airbornePoint(float time) const;
    };
    struct Space {
        std::map<TileCoord, Tile> ground;
        std::deque<std::pair<ShotId, CombatTargetId>> seen;
    };
    void settle(const Particle &);
    std::map<std::string, Space, std::less<>> spaces_;
    std::string spaceId_;
    Space *active_{};
    std::vector<Particle> air_;
    std::map<TileCoord, Image> images_;
    std::uint64_t drawCount_{};
};
