#pragma once
#include <filesystem>
#include <memory>
#include <mutex>
#include <span>
#include <string_view>

struct PlayerSurvival;

// One instance per GameAudioOutput. No device, no gameplay mutations.
class TownSurvivalSound {
public:
    TownSurvivalSound();
    ~TownSurvivalSound();
    // Directory containing the eight approved PCM files. Failed reload preserves the live bank.
    [[nodiscard]] bool load(const std::filesystem::path &root) noexcept;
    [[nodiscard]] bool loadRadio(const std::filesystem::path &root) noexcept;
    void update(float dt, const PlayerSurvival &state) noexcept;
    // Call once per committed consumption or actual cabinet motion edge.
    void play(std::string_view event) noexcept;
    void setPaused(bool paused,bool inventoryOnly=false) noexcept;
    void setEnemyActive(bool active) noexcept;
    void clear() noexcept;
    // Additive mono at 48 kHz. The owner clamps once after all layers.
    void mix(std::span<float> output, float masterGain) noexcept;

private:
    friend struct TownSurvivalSoundTestAccess;
    struct State;
    std::unique_ptr<State> state_;
    std::mutex mutex_;
    bool paused_{}, inventoryOnly_{};
};
