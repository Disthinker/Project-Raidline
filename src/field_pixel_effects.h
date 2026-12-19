#pragma once

#include "player_motion.h"
#include "shot_resolution.h"
#include "texture.h"
#include <filesystem>

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

class RaidSpaceBlockerIndex;
struct SDL_Renderer;

enum class FootfallSurface { Dry, Water, Mud };
struct FieldFootPose {
    Vec2 sole;
    bool onGround{};
};

class FieldPixelEffects
{
public:
    using SurfaceQuery = std::function<FootfallSurface(Vec2)>;
    using Visibility = std::function<bool(Vec2)>;

    bool load(const std::filesystem::path &, SDL_Renderer *);
    void clear();
    void advance(float seconds, const RaidSpaceBlockerIndex &);
    void impact(const HitResult &, const RaidSpaceBlockerIndex &);
    void eject(ShotId, Vec2 port, Vec2 aim, bool left, float length, float height,
               const RaidSpaceBlockerIndex &);
    void sampleFootfall(Vec2 position, PlayerMotionFrame, const std::array<FieldFootPose,2> &feet,
                        float seconds, bool movingInput, const SurfaceQuery &, const RaidSpaceBlockerIndex &);
    void drawGround(SDL_Renderer *, Vec2 observer, const Visibility &, const RaidSpaceBlockerIndex &,
                    const Visibility &surface = {}) const;
    void drawAir(SDL_Renderer *, const Visibility &,const Visibility &surface = {}) const;
    void drawPlayerAir(SDL_Renderer *, bool foreground, Vec2 observer, float ambient, const Visibility &,
                       const RaidSpaceBlockerIndex &) const;

    [[nodiscard]] std::size_t casingCount() const noexcept { return casings_.size(); }
    [[nodiscard]] std::size_t footfallCount() const noexcept { return footfallCount_; }
    [[nodiscard]] std::size_t impactCount() const noexcept { return impactCount_; }

private:
    friend struct RaidLightConeVisibilityUiTestAccess;
    enum class Kind { Metal, Wood, Water, WaterDrop, Mud };
    struct Fleck {
        Vec2 at, velocity;
        Kind kind;
        float age{}, life{}, lift{}, gravity{}, angle{}, spin{}, radius{1.F};
        Vec2 contact{};
        mutable bool observed{}; // belongs to this detached fleck, reset on reuse
        [[nodiscard]] Vec2 ground(float) const;
        [[nodiscard]] Vec2 screen(float) const;
    };
    struct Mark { Vec2 at; Kind kind; float age{}, direction{}, power{}; bool brake{}; float tilt{}; mutable bool observed{}; };
    struct Casing {
        Vec2 origin, velocity, reboundVelocity;
        float age{}, height{}, length{}, lift{}, gravity{}, bounce{}, slide{}, angle{}, spin{}, roll{};
        [[nodiscard]] float firstTouch() const;
        struct Pose { Vec2 ground; float height, angle, roll, rest, dull; bool floor; };
        [[nodiscard]] Pose sample(float seconds) const;
    };
    struct Flash { Vec2 at; Kind kind; float age{}, power{}; bool nearFoot{}; float life{}; };
    void drawCasing(SDL_Renderer *,const Casing &,const Casing::Pose &,std::uint8_t light=255) const;
    struct Dust { Vec2 at; float age; float drift; };
    std::vector<Dust> dust_;
    Texture casingAtlas_;
    std::vector<Fleck> flecks_;
    std::vector<Mark> marks_;
    std::vector<Casing> casings_;
    std::vector<Flash> flashes_;
    ShotId lastCase_{}, lastImpact_{};
    std::optional<Vec2> lastPosition_;
    PlayerMotionFrame lastMotion_;
    std::array<bool,2> lastPlanted_{}, contactReady_{};
    std::optional<std::size_t> supportFoot_;
    Vec2 strideOrigin_{}, lastStep_{};
    float continuousTravel_{}, runTravel_{}, lastSpeed_{};
    std::size_t footfallCount_{}, impactCount_{};
};
