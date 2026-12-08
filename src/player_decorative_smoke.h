#pragma once

#include "vec2.h"
#include <memory>
#include <optional>

class RaidSpaceBlockerIndex;
struct SDL_Renderer;

struct DecorativeSmokeSocket {
    Vec2 ground;
    float height{};
    float heading{};
};

struct DecorativeSmokeSockets {
    std::optional<DecorativeSmokeSocket> tip;
    std::optional<DecorativeSmokeSocket> mouth;
};

// The animation supplies the sockets for the current frame and calls these
// events only when the corresponding authored action occurs.
class PlayerDecorativeSmoke {
public:
    PlayerDecorativeSmoke();
    ~PlayerDecorativeSmoke();
    void setTipEnabled(bool);
    [[nodiscard]] bool tipEnabled() const noexcept;
    void exhale(std::optional<DecorativeSmokeSocket> mouth);
    void blowRing(std::optional<DecorativeSmokeSocket> mouth);
    void advance(float seconds, float wind, const DecorativeSmokeSockets&,
                 const RaidSpaceBlockerIndex* geometry = nullptr);
    void draw(SDL_Renderer*, const RaidSpaceBlockerIndex* geometry = nullptr) const;
    void clear();

private:
    struct State;
    State& activate();
    std::unique_ptr<State> state_;
    long long clockTick_{};
    double remainder_{};
};
