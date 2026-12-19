#pragma once

#include "content_registry.h"
#include "player_survival.h"
#include <array>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

inline constexpr std::uint32_t kLegacyHomeSurveyLayout = 2U;
inline constexpr std::uint32_t kFixedHomeTownLayout = 3U;
inline constexpr Vec2 kHomePlayerSize{40.F, 52.F};

struct HomeTownEnemyState {
  std::uint32_t localId{};
  Vec2 position{};
  int health{};
  friend bool operator==(const HomeTownEnemyState& a,const HomeTownEnemyState& b) {
    return a.localId==b.localId && a.position.x==b.position.x && a.position.y==b.position.y && a.health==b.health;
  }
};

inline constexpr int kTownSupplyDoorHealth = 100;
// The initial drop stays at (0,0) for compatibility. Deposits are
// already identified and never create a second roll of the initial loot.
struct TownDeposit {
    std::string item;
    int x{}, y{};
    std::uint32_t quantity{1};
    friend bool operator==(const TownDeposit &,const TownDeposit &)=default;
};

// The last three records describe one physical safe, searched in this order.
inline constexpr int kTownPoliceNote = 12;
inline constexpr int kTownPoliceGun = 13;
inline constexpr int kTownPoliceMagazine = 14;
inline constexpr int kTownPoliceAmmo = 15;
inline constexpr int kTownPoliceRounds = 6;
inline constexpr std::size_t kTownSupplyCount = kTownPoliceAmmo + 1;

struct HomeTownSupply {
    std::array<std::vector<TownDeposit>,kTownSupplyCount> deposits{};
    [[nodiscard]] bool empty(std::size_t i) const {
        if (i==kTownPoliceGun)
            return !remaining[i] && !remaining[kTownPoliceMagazine] && !remaining[kTownPoliceAmmo];
        return !remaining[i] && deposits[i].empty();
    }

  // Indices 0..5 are the store. 6 remains reserved for the door gesture. Saves use names.
  std::array<bool, kTownSupplyCount> opened{};
  std::array<bool, kTownSupplyCount> known{};
  std::array<int, kTownSupplyCount> remaining{1,1,1,1,1,1,0,1,1,1,1,1,1,1,1,kTownPoliceRounds};
  bool radioContact{};
  bool doorOpen{};
  bool doorBroken{};
  int doorDamage{};
  std::uint32_t attempts{};
  friend bool operator==(const HomeTownSupply &, const HomeTownSupply &) = default;
};

struct HomeTownProgress {
  std::string roomId;
  Vec2 playerPosition{};
  bool hasPlayerPosition{};
  std::set<std::string> openedDoors;
  std::map<std::string,std::vector<HomeTownEnemyState>> roomEnemies;
  std::set<std::string> depletedRooms;
  HomeTownSupply supply{};
  PlayerSurvival survival{};
  bool emergencyMealIssued{};
  bool returnedFood{};
  bool freightRoomRestored{};
  bool deviceRepaired{};
  Vec2 devicePosition{};
  float clearanceSeconds{};
  friend bool operator==(const HomeTownProgress& a,const HomeTownProgress& b) {
    return a.roomId==b.roomId && a.playerPosition.x==b.playerPosition.x && a.playerPosition.y==b.playerPosition.y &&
      a.hasPlayerPosition==b.hasPlayerPosition && a.openedDoors==b.openedDoors && a.roomEnemies==b.roomEnemies &&
      a.depletedRooms==b.depletedRooms && a.supply==b.supply && a.survival==b.survival && a.emergencyMealIssued==b.emergencyMealIssued && a.returnedFood==b.returnedFood && a.freightRoomRestored==b.freightRoomRestored && a.deviceRepaired==b.deviceRepaired &&
      a.devicePosition.x==b.devicePosition.x && a.devicePosition.y==b.devicePosition.y && a.clearanceSeconds==b.clearanceSeconds;
  }
};

struct HomeTownActionResult {
  bool succeeded{};
  std::string message;
};

// Local plots are not regional route nodes. Empty map means legacy layout.
struct HomeFoundingState {
  bool established{true};
  bool hintsDismissed{true};
  std::map<RegionalBaseSiteDefinitionId, std::string> plots;
  // Versions 1 and 2 retain the old site geometry. Version 3 is the fixed town.
  std::uint32_t layoutVersion{1};
  HomeTownProgress town{};
  friend bool operator==(const HomeFoundingState &,
                         const HomeFoundingState &) = default;
};

struct HomePlotDefinition {
  std::string_view id;
  std::string_view name;
  std::string_view description;
  ContentRect bounds;
  Vec2 corePosition;
  std::vector<ContentRect> fixedBlockers;
};

inline const RegionalBaseSiteDefinitionId kFoundingRegion{
    "regional_base_site.greyline_yard"};
inline const ContentRect kFoundingCamp{{2800.0F, 1960.0F}, {320.0F, 300.0F}};
inline constexpr ContentRect kHomeTownSurveyCamp{{112.0F, 3780.0F}, {352.0F, 280.0F}};
[[nodiscard]] const std::array<HomePlotDefinition, 3> &homePlotDefinitions(
    std::uint32_t layoutVersion = kLegacyHomeSurveyLayout);
[[nodiscard]] const HomePlotDefinition *homePlotDefinition(std::string_view id,
    std::uint32_t layoutVersion = kLegacyHomeSurveyLayout);
