#pragma once
#include <string_view>

struct ProfileState;
struct AssetRecord;
[[nodiscard]] int playerHealthLimit(const ProfileState &) noexcept;
[[nodiscard]] bool townMealReserved(const ProfileState &, const AssetRecord &) noexcept;
[[nodiscard]] bool townMealReservationIntact(const ProfileState &owner, const ProfileState &candidate) noexcept;

inline constexpr double kTownDeprivationPeriodSeconds = 30.0;
inline constexpr int kTownMinimumHealthLimit = 35;
inline constexpr int kTownFullHealth = 100;
constexpr double townStaminaTarget(double satiety) {
    return 50.0 + (satiety < 50.0 ? satiety : 50.0);
}

// Active town seconds only. No real time or offline catch-up.
struct PlayerSurvival {
    double satiety{70.0};
    double water{75.0};
    double stamina{100.0};
    double recoveryDelay{};
    bool winded{};
    double staminaLimit{townStaminaTarget(satiety)};
    double deprivationSeconds{};
    int effectiveHealthLimit{kTownFullHealth};
    friend bool operator==(const PlayerSurvival &, const PlayerSurvival &) = default;
};

struct TownNutrition {
    double food{};
    double water{};
    [[nodiscard]] bool usable() const { return food>0 || water>0; }
};

[[nodiscard]] TownNutrition townNutrition(std::string_view id);
[[nodiscard]] bool townProvisionIsDrink(std::string_view id);
void applyTownNutrition(PlayerSurvival &, double satietyAfter, double waterAfter);
[[nodiscard]] double townStaminaLimit(const PlayerSurvival &);
[[nodiscard]] double townStaminaRecovery(const PlayerSurvival &);
[[nodiscard]] bool validPlayerSurvival(const PlayerSurvival &);
[[nodiscard]] bool townCanSprint(const PlayerSurvival &);
[[nodiscard]] bool townCanSwing(const PlayerSurvival &, bool heavy);
// Stage on a copy. Apply the returned health loss in the same commit as the new limit.
int advanceTownSurvival(PlayerSurvival &, double seconds, bool sprintMoved);
void chargeTownSwing(PlayerSurvival &, bool heavy);
