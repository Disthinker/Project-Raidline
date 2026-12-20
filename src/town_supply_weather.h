#pragma once

#include "vec2.h"

#include <cstdint>
#include <filesystem>
#include <memory>

struct SDL_Renderer;

struct TownSupplyWeatherEvents {
    bool knock{};
    bool growl{};
    std::uint64_t id{};
};

// Presentation only. Advance once per simulation update, even outside the
// shop. Both cameras draw the same sample without advancing time or audio.
class TownSupplyWeather {
public:
    TownSupplyWeather();
    ~TownSupplyWeather();
    bool load(SDL_Renderer *, const std::filesystem::path &root);
    void resetTimeline() noexcept;
    void clear();
    TownSupplyWeatherEvents advance(float dt, std::uint64_t worldMinutes, bool inHall);
    [[nodiscard]] float rain() const;
    // Fraction of the window's incoming shaft that survives the dust film.
    [[nodiscard]] float glassTransmission(int window) const;
    [[nodiscard]] int frame() const; // -1 between visits
    void drawIndoor(SDL_Renderer *) const;
    void drawStreet(SDL_Renderer *, Vec2 outdoorDoor) const;

private:
    struct State;
    std::unique_ptr<State> state_;
};
