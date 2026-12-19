#include "player_survival.h"
#include "profile_state.h"

#include <algorithm>
#include <cmath>

namespace {
constexpr double sprintCost = 12.0;
constexpr double resumeStamina = 25.0;
constexpr double limitRecoveryPerSecond = 2.0;
constexpr double swingCost(bool heavy) { return heavy ? 25.0 : 12.0; }

void exert(PlayerSurvival &state, double cost) {
    state.stamina = std::max(0.0, state.stamina-cost);
    state.recoveryDelay = 1.0;
    if (state.stamina < 0.00001) {
        state.stamina = 0;
        state.winded = true;
    }
}

int advanceDeprivation(PlayerSurvival &s, double dt, double foodRunsOut, double waterRunsOut) {
    // One clock from the first empty need. Only pulses at or after the second
    // threshold count double, including a threshold crossed mid-frame.
    constexpr double epsilon = 1e-8;
    const auto first=std::min(foodRunsOut,waterRunsOut);
    if (dt<first) return 0;
    const auto elapsed=s.deprivationSeconds+(dt-first);
    const auto second=s.deprivationSeconds+std::abs(foodRunsOut-waterRunsOut);
    constexpr auto period=kTownDeprivationPeriodSeconds;
    const int pulses=static_cast<int>(std::min<double>(kTownFullHealth,(elapsed+epsilon)/period));
    s.deprivationSeconds=std::max(0.0,std::fmod(elapsed+epsilon,period)-epsilon);
    const int singles=std::min(pulses,static_cast<int>((second-epsilon)/period));
    const int damage=std::min(kTownFullHealth,2*pulses-singles);
    s.effectiveHealthLimit=std::max(kTownMinimumHealthLimit,s.effectiveHealthLimit-damage);
    return damage;
}
}

int playerHealthLimit(const ProfileState &profile) noexcept {
    return profile.homeFounding.layoutVersion==kFixedHomeTownLayout
        ? profile.homeFounding.town.survival.effectiveHealthLimit : kTownFullHealth;
}

bool townMealReserved(const ProfileState &profile, const AssetRecord &asset) noexcept {
    const auto &town=profile.homeFounding.town;
    return town.emergencyMealIssued && !town.returnedFood &&
        asset.reliefBatchId=="town.emergency" && asset.definitionId.value()=="item.loot.canned_meal";
}

bool townMealReservationIntact(const ProfileState &owner, const ProfileState &candidate) noexcept {
    // Inventory previews copy only the asset graph. Validate the final root,
    // including enclosing packs and swaps with a container dropped on the ground.
    const auto &town=owner.homeFounding.town;
    if (!town.emergencyMealIssued || town.returnedFood) return true;
    bool found{};
    for (const auto &[id,asset] : candidate.assets.records()) {
        if (!townMealReserved(owner,asset)) continue;
        if (found || asset.quantity!=1 || !assetIsBaseAccessible(candidate,id)) return false;
        found=true;
    }
    return found;
}

TownNutrition townNutrition(std::string_view id) {
    if (id=="item.loot.canned_meal") return {40,0};
    if (id=="item.loot.sealed_water") return {0,45};
    if (id=="item.loot.cola_basic") return {5,25};
    return {};
}

bool townProvisionIsDrink(std::string_view id) {
    return id=="item.loot.sealed_water" || id=="item.loot.cola_basic";
}

void applyTownNutrition(PlayerSurvival &s, double satietyAfter, double waterAfter) {
    s.staminaLimit=townStaminaLimit(s);
    s.satiety=satietyAfter;
    s.water=waterAfter;
    if (s.satiety>0 && s.water>0) s.deprivationSeconds=0;
}

double townStaminaLimit(const PlayerSurvival &s) {
    return std::min(s.staminaLimit,townStaminaTarget(s.satiety));
}
double townStaminaRecovery(const PlayerSurvival &s) {
    return 5.0 + 0.2 * std::min(50.0, s.water);
}

bool validPlayerSurvival(const PlayerSurvival &s) {
    const auto bounded=[](double v, double cap) {
        return std::isfinite(v) && v>=0 && v<=cap;
    };
    return bounded(s.satiety,100) && bounded(s.water,100) &&
        s.staminaLimit>=50 && bounded(s.staminaLimit,townStaminaTarget(s.satiety)) &&
        s.effectiveHealthLimit>=kTownMinimumHealthLimit && s.effectiveHealthLimit<=kTownFullHealth &&
        s.deprivationSeconds>=0 && s.deprivationSeconds<kTownDeprivationPeriodSeconds &&
        (s.deprivationSeconds==0 || s.satiety==0 || s.water==0) &&
        bounded(s.stamina,townStaminaLimit(s)) && bounded(s.recoveryDelay,1) &&
        (!s.winded || s.stamina<resumeStamina);
}
bool townCanSprint(const PlayerSurvival &s) { return !s.winded && s.stamina>0; }
bool townCanSwing(const PlayerSurvival &s, bool heavy) {
    return s.stamina>=swingCost(heavy);
}
void chargeTownSwing(PlayerSurvival &s, bool heavy) { exert(s,swingCost(heavy)); }

int advanceTownSurvival(PlayerSurvival &s, double dt, bool sprintMoved) {
    if (!std::isfinite(dt) || dt<=0) return 0;
    const bool running=sprintMoved && townCanSprint(s);
    const double perMinute=(running ? 1.5 : 1.0)/60.0;
    const double foodRunsOut=s.satiety/(3.0*perMinute);
    const double waterRunsOut=s.water/(4.0*perMinute);
    s.satiety=dt>=foodRunsOut ? 0.0 : s.satiety-3.0*perMinute*dt;
    s.water=dt>=waterRunsOut ? 0.0 : s.water-4.0*perMinute*dt;
    s.staminaLimit=std::min(townStaminaTarget(s.satiety),s.staminaLimit+limitRecoveryPerSecond*dt);
    if (running) {
        exert(s,sprintCost*dt);
    } else {
        const double wait=std::min(s.recoveryDelay,dt);
        s.recoveryDelay-=wait;
        s.stamina+=townStaminaRecovery(s)*(dt-wait);
        if (s.stamina>=resumeStamina) s.winded=false;
    }
    s.stamina=std::min(s.stamina,townStaminaLimit(s));
    return advanceDeprivation(s,dt,foodRunsOut,waterRunsOut);
}
