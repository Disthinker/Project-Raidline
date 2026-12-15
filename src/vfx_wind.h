#pragma once

#include "rect.h"
#include <cstddef>
#include <functional>
#include <memory>
#include <span>
#include <string_view>

class RaidSpaceBlockerIndex;
struct SDL_Renderer;

// Presentation only. The simulation supplies wind in the same signed world
// units/second as smoke. Camera and lens projections never advance the field.
class VfxWind
{
  public:
    enum class Kind
    {
        Paper,
        Bag,
        Leaf
    };
    struct Seed
    {
        Kind kind{};
        Vec2 ground{};
        unsigned motif{};
    };
    struct Sample
    {
        Kind kind{};
        Vec2 ground{};
        float height{};
        bool caught{};
    };
    static constexpr std::size_t kLimit = 56;
    static constexpr std::size_t kDustLimit = 48;

    VfxWind();
    ~VfxWind();
    VfxWind(VfxWind &&) noexcept;
    VfxWind &operator=(VfxWind &&) noexcept;

    // Optional authored positions. Without reset a bounded population is
    // distributed around the ordinary camera, never around the optic camera.
    void reset(std::string_view space, std::span<const Seed> seeds);
    void clear() noexcept;
    void advance(std::string_view space, float seconds, float meanWind, Rect region,
                 const RaidSpaceBlockerIndex &walls);
    void draw(SDL_Renderer *, Rect view, const RaidSpaceBlockerIndex &walls,
              const std::function<bool(Vec2)> &visible) const;

    [[nodiscard]] std::size_t count() const noexcept;
    [[nodiscard]] std::size_t dustCount() const noexcept;
    [[nodiscard]] Sample sample(std::size_t index) const noexcept;

  private:
    struct State;
    std::unique_ptr<State> state_;
};
