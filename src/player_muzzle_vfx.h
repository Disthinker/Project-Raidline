#pragma once
#include "shot_feedback_presentation.h"
#include "texture.h"
#include "muzzle_smoke_motion.h"
#include <span>
#include <optional>
#include <vector>

struct BallisticBlocker;
class RaidSpaceBlockerIndex;
enum class WeaponRecoilFamily;
struct WeaponUseDefinition;

// A stroke is frozen on successful discharge along with the visual muzzle.
struct WeaponRecoilStroke {
    float backPixels{}, liftDegrees{}, peakSeconds{}, returnSeconds{}, overlap{};
};
struct WeaponRecoilOffset { float backPixels{}, liftDegrees{}; };
[[nodiscard]] WeaponRecoilStroke visualWeaponRecoil(WeaponRecoilFamily, const WeaponUseDefinition &);

// All positions are in the active world's units. Only simulation updates mutate this state.
class PlayerMuzzleVfx {
public:
    struct Shot {
        ShotId id{};
        Vec2 muzzle{}, logical{}, direction{}, observer{};
        float age{}, scale{};
        unsigned shape{};
        std::uint64_t weapon{};
        bool blocked{};
        std::optional<Vec2> impact;
        WeaponRecoilStroke recoil;
    };
    bool load(SDL_Renderer*, const std::filesystem::path&);
    void clear();
    void advance(float dt, float smokeWind = 0.F, const RaidSpaceBlockerIndex *walls = nullptr);
    void trackMovement(Vec2 position, float dt);
    [[nodiscard]] WeaponRecoilOffset recoilOffset(std::uint64_t weapon) const;
    void accept(const ShotFeedbackPresentationSnapshot&, Vec2 muzzle, Vec2 observer, float scale,
                std::uint64_t weapon, std::span<const BallisticBlocker>, WeaponRecoilStroke recoil = {});
    void hit(const HitResult&);
    [[nodiscard]] std::span<const Shot> shots() const { return shots_; }
    [[nodiscard]] const Shot* last() const { return last_ ? &*last_ : nullptr; }
    [[nodiscard]] const Shot* find(ShotId) const;
    [[nodiscard]] size_t particleCount() const { return particles_.size(); }
    [[nodiscard]] size_t trailingSmokeCount() const;
    void draw(SDL_Renderer*, std::span<const BallisticBlocker>) const;
    void tracer(SDL_Renderer*, const ShotPresentationSnapshot&, std::span<const BallisticBlocker>) const;
private:
    std::uint64_t smokeStep_{};
    double smokeRemainder_{};
    struct Particle {
        muzzle_smoke::Motion motion;
        ShotId group{};
        Vec2 muzzle{}, direction{};
        float age{}, life{}, size{}, forward{}, lateral{}, lift{}, phase{}, spin{}, density{};
        float jitter{};
        Vec2 drift{};
        int row{};
        bool lingering{}, highlight{};
    };
    struct Group {
        ShotId id{};
        std::uint64_t weapon{};
        Vec2 at{}, direction{};
        float age{};
        unsigned count{};
    };
    std::optional<Vec2> previousPosition_;
    Vec2 inheritedDrift_{};
    Texture smoke_, flash_;
    mutable Texture smokeComposite_;
    std::optional<Shot> last_;
    std::vector<Shot> shots_;
    std::vector<Group> groups_;
    std::vector<Particle> particles_;
};
