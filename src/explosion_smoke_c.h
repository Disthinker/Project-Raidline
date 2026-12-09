#pragma once

#include "rect.h"
#include "texture.h"
#include <array>
#include <cstdint>
#include <functional>
#include <span>
#include <unordered_set>
#include <vector>

class RaidSpaceBlockerIndex;

class ExplosionSmokeC {
public:
    // Frames are 60 Hz samples of the approved fixed-step 120 Hz simulation.
    bool load(const std::filesystem::path& root);
    [[nodiscard]] bool ready() const noexcept { return !films_[0].frames.empty(); }
    void accept(std::uint64_t id, Vec2 point, float wind, const RaidSpaceBlockerIndex&);
    void advance(float seconds, const RaidSpaceBlockerIndex&);
    void draw(SDL_Renderer*, const std::function<bool(Vec2)>& visible = {}) const;
    void clear();
    [[nodiscard]] std::size_t activeCount() const noexcept { return active_.size(); }

private:
    struct Frame {
        int x{}, y{};
        std::size_t offset{}, length{};
    };
    struct Film {
        int width{};
        std::vector<unsigned char> bytes;
        std::vector<Frame> frames;
    };
    struct Burst {
        Vec2 point{};
        std::size_t film{};
        double seconds{};
        std::vector<Rect> encounteredWalls;
        std::vector<unsigned char> blocked;
        mutable Texture texture;
        mutable int uploadedFrame{-1}, frameWidth{}, frameHeight{};
    };
    static bool readFilm(const std::filesystem::path&, int width, Film&);
    static bool prepareFrame(SDL_Renderer*, const Burst&, const Film&, int index);
    void updateShadow(Burst&, const RaidSpaceBlockerIndex&);
    std::array<Film,3> films_;
    std::vector<Burst> active_;
    std::vector<std::size_t> nearby_;
    std::unordered_set<std::uint64_t> seenBarrels_;
    std::uint64_t lastGrenadeId_{};
};
