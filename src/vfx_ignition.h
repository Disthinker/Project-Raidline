#pragma once

#include "vec2.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <unordered_set>
#include <vector>

class RaidSpaceBlockerIndex;
struct SDL_Renderer;

class VfxIgnition
{
public:
    static constexpr std::size_t kBurstLimit = 16;
    void accept(std::uint64_t id, Vec2 point, bool barrel);
    void advance(float dt);
    void draw(SDL_Renderer *, const RaidSpaceBlockerIndex &,
              const std::function<bool(Vec2)> &visible, bool foreground) const;
    void clear();
    [[nodiscard]] std::size_t activeCount() const noexcept { return bursts_.size(); }
    [[nodiscard]] const auto &activeBursts() const noexcept { return bursts_; }

private:
    struct Burst
    {
        Vec2 origin;
        bool barrel;
        double seconds{};
        [[nodiscard]] int frame() const noexcept { return static_cast<int>(seconds*60.0 + 1.e-5); }
    };
    struct Run
    {
        std::int16_t x, y, width;
        std::uint8_t shade, alpha;
    };
    static constexpr int kFlashFrames = 7;
    static constexpr int kPlumeFrames = 27;
    static int cell(const Burst &);
    void prepare(const Burst &);
    std::vector<Burst> bursts_;
    std::uint64_t lastGrenade_{};
    std::unordered_set<std::uint64_t> barrels_;
    // Shared by simultaneous bursts, both render passes and scope. No SDL handles.
    std::array<std::vector<Run>, kFlashFrames+kPlumeFrames> film_;
};
